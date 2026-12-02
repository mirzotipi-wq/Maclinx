// Original AUv2 registration/lifecycle/dispatch contracts. No hardware required.
#include <AudioToolbox/AudioComponent.h>
#include <AudioToolbox/AUComponent.h>
#include <AudioToolbox/AudioUnitProperties.h>
#include <AudioToolbox/AudioUnitUtilities.h>
#include <AudioToolbox/MusicDevice.h>
#include <CoreFoundation/CoreFoundation.h>
#include <CarbonCore/MacErrors.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <thread>
#include <unistd.h>

// Fault injection is confined to the thread disposing the original fixture.
// Close disarms it before the plugin itself performs any allocation.
static thread_local bool failNextNew = false, expectAllocationFreeClose = false, closeSawArmed = false;
void* operator new(std::size_t size)
{
    if (failNextNew) { failNextNew = false; throw std::bad_alloc(); }
    if (void* value = std::malloc(size ? size : 1)) return value;
    throw std::bad_alloc();
}
void operator delete(void* value) noexcept { std::free(value); }
void operator delete(void* value, std::size_t) noexcept { std::free(value); }

static unsigned checks, failures;
static void check(bool value, const char* name)
{
    ++checks;
    if (!value) { ++failures; std::printf("FAIL component-contracts.%s\n", name); }
}
static constexpr OSStatus kOpenFailure = -23101, kCloseFailure = -23102;
static std::atomic<unsigned> opens{0}, closes{0}, destroyed{0}, reentries{0};
static AudioComponentDescription description(OSType subtype)
{
    AudioComponentDescription d = {};
    d.componentType = kAudioUnitType_MusicDevice;
    d.componentSubType = subtype;
    d.componentManufacturer = 'T7mx';
    return d;
}
static AudioComponentPlugInInterface* nullFactory(const AudioComponentDescription*) { return nullptr; }
static unsigned malformedCalls;
static OSStatus malformedOpen(void*, AudioComponentInstance) { ++malformedCalls; return noErr; }
static OSStatus malformedClose(void*) { ++malformedCalls; return noErr; }
static AudioComponentPlugInInterface* malformedFactory(const AudioComponentDescription*)
{
    static AudioComponentPlugInInterface iface = {malformedOpen, malformedClose, nullptr, nullptr};
    return &iface;
}

static bool crossThreadRegistry(AudioComponentInstance handle, bool opening)
{
    struct Gate { std::mutex mutex; std::condition_variable condition; bool done = false, ok = false; };
    auto gate = std::make_shared<Gate>();
    std::thread worker([gate, handle, opening] {
        const auto d = description('aux7');
        AudioComponent c = AudioComponentRegister(&d, CFSTR("Original reentrant fixture"), 1, nullFactory);
        AudioComponentDescription copy = {};
        bool ok = c && AudioComponentGetDescription(c, &copy) == noErr
            && copy.componentSubType == d.componentSubType && AudioComponentCount(&d) > 0;
        if (handle)
            ok = ok && (AudioComponentInstanceGetComponent(handle) != nullptr) == opening;
        std::lock_guard<std::mutex> lock(gate->mutex);
        gate->ok = ok; gate->done = true; gate->condition.notify_one();
    });
    std::unique_lock<std::mutex> lock(gate->mutex);
    if (!gate->condition.wait_for(lock, std::chrono::seconds(3), [&] { return gate->done; }))
    {
        lock.unlock(); worker.detach();
        std::puts("FAIL component-contracts.registry-callback-deadlock");
        _exit(1);
    }
    bool ok = gate->ok;
    lock.unlock(); worker.join(); ++reentries;
    return ok;
}

struct Plugin
{
    AudioComponentPlugInInterface iface;
    AudioComponentInstance instance = nullptr;
    OSType mode;
    ~Plugin() { ++destroyed; }
};
static struct
{
    UInt32 status, data1, data2, offset, group, note, instrument;
    const UInt8* sysex = nullptr;
    UInt32 length = 0;
    const MusicDeviceNoteParams* params = nullptr;
    float parameter = 0;
    void* self = nullptr;
} observed;

static OSStatus openPlugin(void* self, AudioComponentInstance instance)
{
    auto* p = static_cast<Plugin*>(self);
    p->instance = instance; ++opens;
    if (!crossThreadRegistry(instance, true)) { delete p; return -23103; }
    if (p->mode == 'fail')
    {
        // The failed Open owns its rollback. The host must not access this
        // interface again or call Close on unconstructed plugin storage.
        delete p;
        return kOpenFailure;
    }
    return noErr;
}
static OSStatus closePlugin(void* self)
{
    if (expectAllocationFreeClose)
    {
        closeSawArmed = failNextNew;
        failNextNew = false;
        expectAllocationFreeClose = false;
    }
    auto* p = static_cast<Plugin*>(self);
    ++closes;
    bool ok = crossThreadRegistry(p->instance, false);
    // A closing instance has detached, so a second disposal cannot close twice.
    if (p->instance)
        ok = ok && AudioComponentInstanceDispose(p->instance) == badComponentInstance;
    OSStatus result = p->mode == 'cerr' ? kCloseFailure : noErr;
    delete p;
    return ok ? result : -23104;
}
static OSStatus midi(void* self, UInt32 status, UInt32 data1, UInt32 data2, UInt32 offset)
{
    observed.self = self; observed.status = status; observed.data1 = data1;
    observed.data2 = data2; observed.offset = offset;
    return -23201;
}
static OSStatus sysex(void* self, const UInt8* data, UInt32 length)
{
    observed.self = self; observed.sysex = data; observed.length = length;
    return data ? -23202 : -23203;
}
static OSStatus startNote(void* self, MusicDeviceInstrumentID instrument, MusicDeviceGroupID group,
    NoteInstanceID* note, UInt32 offset, const MusicDeviceNoteParams* params)
{
    observed.self = self; observed.instrument = instrument; observed.group = group;
    observed.offset = offset; observed.params = params;
    if (!note || !params) return -23204;
    *note = 0x730123;
    return -23205;
}
static OSStatus stopNote(void* self, MusicDeviceGroupID group, NoteInstanceID note, UInt32 offset)
{
    observed.self = self; observed.group = group; observed.note = note; observed.offset = offset;
    return -23206;
}
static OSStatus initialize(void* self) { observed.self = self; return -23207; }
static OSStatus parameter(void* self, AudioUnitParameterID id, AudioUnitScope scope,
    AudioUnitElement element, AudioUnitParameterValue value, UInt32 offset)
{
    observed.self = self; observed.parameter = value; observed.data1 = id;
    observed.data2 = scope; observed.group = element; observed.offset = offset;
    return -23208;
}
static OSStatus addPropertyListener(void*, AudioUnitPropertyID, AudioUnitPropertyListenerProc, void*)
{
    return noErr; // The fixture emits no property changes during this contract.
}
static AudioComponentMethod lookup(SInt16 selector)
{
    switch (selector)
    {
        case kMusicDeviceMIDIEventSelect: return reinterpret_cast<AudioComponentMethod>(midi);
        case kMusicDeviceSysExSelect: return reinterpret_cast<AudioComponentMethod>(sysex);
        case kMusicDeviceStartNoteSelect: return reinterpret_cast<AudioComponentMethod>(startNote);
        case kMusicDeviceStopNoteSelect: return reinterpret_cast<AudioComponentMethod>(stopNote);
        case kAudioUnitInitializeSelect: return reinterpret_cast<AudioComponentMethod>(initialize);
        case kAudioUnitSetParameterSelect: return reinterpret_cast<AudioComponentMethod>(parameter);
        case kAudioUnitAddPropertyListenerSelect: return reinterpret_cast<AudioComponentMethod>(addPropertyListener);
        default: return nullptr;
    }
}
static AudioComponentPlugInInterface* factory(const AudioComponentDescription* d)
{
    if (!crossThreadRegistry(nullptr, false)) return nullptr;
    auto* p = new (std::nothrow) Plugin;
    if (!p) return nullptr;
    p->mode = d->componentSubType;
    p->iface = {openPlugin, closePlugin, lookup, nullptr};
    return &p->iface;
}

int main()
{
    if (setvbuf(stdout, nullptr, _IONBF, 0) != 0) return 2;
    alarm(30);
    const auto d = description('main');
    const UniChar characters[] = {'M', 0x03a9, 0, 0x4e2d};
    CFMutableStringRef name = CFStringCreateMutable(nullptr, 0);
    CFStringAppendCharacters(name, characters, 4);
    CFStringRef originalName = CFStringCreateCopy(nullptr, name);
    AudioComponent unit = AudioComponentRegister(&d, name, 1, factory);
    CFStringAppend(name, CFSTR(" changed"));
    CFStringRef copied = nullptr;
    check(unit && AudioComponentCopyName(unit, &copied) == noErr && copied
        && CFEqual(copied, originalName), "unicode-owned-name");
    if (copied) CFRelease(copied);
    CFRelease(originalName); CFRelease(name);
    auto high = AudioComponentRegister(&d, CFSTR("higher version"), 3, factory);
    auto equal = AudioComponentRegister(&d, CFSTR("equal version"), 3, factory);
    check(AudioComponentCount(&d) == 3, "count-exact-description");
    check(AudioComponentFindNext(nullptr, &d) == high, "newest-version-first");
    check(AudioComponentFindNext(high, &d) == equal, "equal-version-registration-order");
    check(AudioComponentFindNext(equal, &d) == unit, "older-version-after-newer");
    check(AudioComponentFindNext(unit, &d) == nullptr, "managed-cursor-exhaustion");
    UInt32 version = 0;
    check(AudioComponentGetVersion(high, &version) == noErr && version == 3, "version");
    check(AudioComponentRegister(nullptr, CFSTR("invalid"), 1, factory) == nullptr, "null-description");
    check(AudioComponentRegister(&d, CFSTR("invalid"), 1, nullptr) == nullptr, "null-factory-registration");
    check(AudioComponentCopyName(unit, nullptr) == paramErr, "null-name-output");
    check(AudioComponentGetVersion(unit, nullptr) == paramErr, "null-version-output");
    check(AudioComponentGetDescription(unit, nullptr) == paramErr, "null-description-output");
    check(AudioComponentInstanceNew(unit, nullptr) == paramErr, "null-instance-output");

    auto nullDesc = description('null');
    auto nullComponent = AudioComponentRegister(&nullDesc, CFSTR("null factory result"), 1, nullFactory);
    AudioComponentInstance instance = reinterpret_cast<AudioComponentInstance>(uintptr_t(1));
    check(AudioComponentInstanceNew(nullComponent, &instance) != noErr && instance == nullptr, "null-factory-rollback");
    auto failedDesc = description('fail');
    auto failed = AudioComponentRegister(&failedDesc, CFSTR("failed Open"), 1, factory);
    unsigned before = closes.load();
    unsigned destroyedBefore = destroyed.load();
    for (unsigned i = 0; i < 3; ++i)
    {
        instance = reinterpret_cast<AudioComponentInstance>(uintptr_t(1));
        check(AudioComponentInstanceNew(failed, &instance) == kOpenFailure && instance == nullptr, "open-error-preserved");
    }
    check(closes.load() == before && destroyed.load() == destroyedBefore + 3,
        "failed-open-self-freed-without-close");
    const auto malformedDesc = description('badl');
    AudioComponent malformed = AudioComponentRegister(&malformedDesc, CFSTR("malformed static fixture"), 1, malformedFactory);
    check(AudioComponentInstanceNew(malformed, &instance) != noErr && !instance
        && malformedCalls == 0, "malformed-interface-no-unsafe-cleanup");

    check(AudioComponentInstanceNew(unit, &instance) == noErr && instance, "instance-created");
    if (!instance) return 1;
    check(AudioComponentInstanceGetComponent(instance) == unit, "instance-component");
    check(AudioComponentInstanceCanDo(instance, kMusicDeviceStartNoteSelect), "selector-available");
    check(!AudioComponentInstanceCanDo(instance, 0x7777), "selector-unavailable");
    check(AudioUnitReset(instance, kAudioUnitScope_Global, 0) == badComponentSelector, "missing-selector-status");
    check(AudioUnitInitialize(instance) == -23207, "au-result-forwarded");
    void* expectedSelf = observed.self;
    check(AudioUnitSetParameter(instance, 17, kAudioUnitScope_Output, 2, 0.125f, 11) == -23208
        && observed.parameter == 0.125f && observed.data1 == 17 && observed.group == 2
        && observed.offset == 11, "float32-typed-dispatch");
    check(MusicDeviceMIDIEvent(instance, 0x93, 67, 110, 37) == -23201
        && observed.self == expectedSelf && observed.status == 0x93 && observed.data1 == 67
        && observed.data2 == 110 && observed.offset == 37, "midi-arguments-result");
    const UInt8 bytes[] = {0xf0, 0x7d, 1, 2, 0xf7};
    check(MusicDeviceSysEx(instance, bytes, sizeof(bytes)) == -23202
        && observed.sysex == bytes && observed.length == sizeof(bytes), "sysex-pointer-length-result");
    check(MusicDeviceSysEx(instance, nullptr, 0) == -23203, "plugin-error-forwarded");
    MusicDeviceNoteParams params = {};
    params.argCount = 3; params.mPitch = 64.25f; params.mVelocity = 91.5f;
    NoteInstanceID note = 0;
    check(MusicDeviceStartNote(instance, 5, 7, &note, 13, &params) == -23205
        && note == 0x730123 && observed.params == &params && observed.instrument == 5
        && observed.group == 7 && observed.offset == 13, "start-note-arguments-output-result");
    check(MusicDeviceStopNote(instance, 7, note, 29) == -23206
        && observed.group == 7 && observed.note == note && observed.offset == 29, "stop-note-arguments-result");
    AUEventListenerRef eventListener = nullptr;
    check(AUEventListenerCreateWithDispatchQueue(&eventListener, 0, 0,
        dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0),
        ^(void*, const AudioUnitEvent*, UInt64, AudioUnitParameterValue) {}) == noErr,
        "disposal-listener-created");
    AudioUnitEvent propertyEvent = {};
    propertyEvent.mEventType = kAudioUnitEvent_PropertyChange;
    propertyEvent.mArgument.mProperty.mAudioUnit = instance;
    propertyEvent.mArgument.mProperty.mPropertyID = 67;
    check(eventListener && AUEventListenerAddEventType(eventListener, nullptr, &propertyEvent) == noErr,
        "disposal-listener-hook-registered");
    before = closes.load();
    OSStatus disposeStatus = -23999;
    bool threw = false;
    expectAllocationFreeClose = true;
    failNextNew = true;
    try { disposeStatus = AudioComponentInstanceDispose(instance); }
    catch (const std::bad_alloc&) { threw = true; }
    failNextNew = false; expectAllocationFreeClose = false;
    check(!threw && closeSawArmed && disposeStatus == noErr && closes.load() == before + 1,
        "dispose-hook-cleanup-needs-no-allocation");
    if (eventListener) check(AUListenerDispose(eventListener) == noErr, "disposal-listener-released");
    check(AudioComponentInstanceDispose(instance) == badComponentInstance, "double-dispose");
    check(AudioUnitInitialize(instance) == badComponentInstance, "stale-au-handle");
    check(MusicDeviceMIDIEvent(instance, 0, 0, 0, 0) == badComponentInstance, "stale-music-handle");
    check(!AudioComponentInstanceCanDo(instance, kMusicDeviceMIDIEventSelect), "stale-cando");
    check(AudioComponentInstanceGetComponent(instance) == nullptr, "stale-component-query");
    check(AudioComponentInstanceDispose(nullptr) == badComponentInstance, "null-dispose");
    auto closeDesc = description('cerr');
    auto closeError = AudioComponentRegister(&closeDesc, CFSTR("Close error"), 1, factory);
    check(AudioComponentInstanceNew(closeError, &instance) == noErr && instance, "close-error-instance");
    check(AudioComponentInstanceDispose(instance) == kCloseFailure, "close-status-forwarded");
    check(AudioComponentInstanceDispose(instance) == badComponentInstance, "close-error-detached");
    check(reentries.load() >= 12, "factory-open-close-cross-thread-reentrancy");
    AudioComponentValidationResult validation = kAudioComponentValidationResult_Passed;
    check(AudioComponentValidate(unit, nullptr, &validation) == unimpErr
        && validation == kAudioComponentValidationResult_Unknown, "no-invented-validation");
    std::printf("%s component-contracts assertions=%u failures=%u\n", failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}
