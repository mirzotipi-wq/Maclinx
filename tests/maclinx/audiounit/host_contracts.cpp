// Original fixtures for public AUv2 processing and component lifecycle contracts.
// Public signatures/selectors: src/CoreAudio/include/AudioToolbox/AUComponent.h.
// https://developer.apple.com/documentation/audiotoolbox/audiounitprocess(_:_:_:_:_:)
// https://developer.apple.com/documentation/audiotoolbox/audiounitprocessmultiple(_:_:_:_:_:_:_:_:)
// This runs production registration/dispatch. See host_platform.cpp for boundaries.
#include "host_platform.h"
#include <AudioToolbox/MusicDevice.h>
#include <CarbonCore/MacErrors.h>
#include <cstdio>
#include <cstring>
#include <thread>
#include <initializer_list>

static unsigned checks, failures, opened, closed, reentries;
#define CHECK(value, name) do { ++checks; if (!(value)) { ++failures; std::printf("FAIL au-host.%s\n", name); } } while (0)
struct Plugin { AudioComponentPlugInInterface iface; AudioComponentInstance instance; OSType mode; };
struct Observed {
    void* self = nullptr;
    AudioUnitRenderActionFlags* flags = nullptr;
    const AudioTimeStamp* timestamp = nullptr;
    UInt32 frames = 0, inputCount = 0, outputCount = 0;
    AudioBufferList* data = nullptr;
    const AudioBufferList** inputs = nullptr;
    AudioBufferList** outputs = nullptr;
    unsigned processCalls = 0, multipleCalls = 0;
    Float32 parameter = 0;
} observed;
static AudioComponentDescription description(OSType mode) {
    AudioComponentDescription result{};
    result.componentType = kAudioUnitType_Effect;
    result.componentSubType = mode;
    result.componentManufacturer = 'MxH8';
    return result;
}
static void reenter(AudioComponentInstance instance, bool live) {
    bool ok = false;
    std::thread worker([&] {
        const auto d = description('host');
        ok = AudioComponentCount(&d) >= 1
            && bool(AudioComponentInstanceGetComponent(instance)) == live;
    });
    worker.join();
    CHECK(ok, "cross-thread-registry-reentry");
    ++reentries;
}
static OSStatus openPlugin(void* self, AudioComponentInstance instance) {
    auto* plugin = static_cast<Plugin*>(self);
    plugin->instance = instance;
    ++opened;
    reenter(instance, true);
    CHECK(AudioUnitInitialize(instance) == badComponentInstance, "opening-handle-not-dispatched");
    if (plugin->mode == 'fail') { delete plugin; return -23701; }
    return noErr;
}
static OSStatus closePlugin(void* self) {
    auto* plugin = static_cast<Plugin*>(self);
    ++closed;
    reenter(plugin->instance, false);
    CHECK(hostPlatform().lastDetached == plugin->instance, "listener-detachment-before-close");
    CHECK(AudioComponentInstanceDispose(plugin->instance) == badComponentInstance, "close-cannot-dispose-again");
    delete plugin;
    return -23702;
}
static OSStatus initialize(void* self) { observed.self = self; return -23703; }
static OSStatus parameter(void* self, AudioUnitParameterID, AudioUnitScope, AudioUnitElement,
    AudioUnitParameterValue value, UInt32) { observed.self = self; observed.parameter = value; return -23704; }
static OSStatus process(void* self, AudioUnitRenderActionFlags* flags, const AudioTimeStamp* timestamp,
    UInt32 frames, AudioBufferList* data) {
    ++observed.processCalls;
    observed.self = self; observed.flags = flags; observed.timestamp = timestamp;
    observed.frames = frames; observed.data = data;
    if (flags) *flags |= kAudioUnitRenderAction_OutputIsSilence;
    // The original caller below supplies this fixed one-buffer Float32 fixture.
    if (frames) static_cast<Float32*>(data->mBuffers[0].mData)[0] = 13.25f;
    return frames ? -23705 : noErr;
}
static OSStatus processMultiple(void* self, AudioUnitRenderActionFlags* flags,
    const AudioTimeStamp* timestamp, UInt32 frames, UInt32 inputCount,
    const AudioBufferList** inputs, UInt32 outputCount, AudioBufferList** outputs) {
    ++observed.multipleCalls;
    observed.self = self; observed.flags = flags; observed.timestamp = timestamp;
    observed.frames = frames; observed.inputCount = inputCount; observed.inputs = inputs;
    observed.outputCount = outputCount; observed.outputs = outputs;
    if (flags) *flags |= kAudioUnitRenderAction_PostRenderError;
    // Only the original caller below invokes this selector, with valid buffers.
    if (frames && outputCount) static_cast<Float32*>(outputs[0]->mBuffers[0].mData)[0] = 21.5f;
    return frames ? -23706 : noErr;
}
static AudioComponentMethod lookup(SInt16 selector) {
    switch (selector) {
        case kAudioUnitInitializeSelect: return reinterpret_cast<AudioComponentMethod>(initialize);
        case kAudioUnitSetParameterSelect: return reinterpret_cast<AudioComponentMethod>(parameter);
        case kAudioUnitProcessSelect: return reinterpret_cast<AudioComponentMethod>(process);
        case kAudioUnitProcessMultipleSelect: return reinterpret_cast<AudioComponentMethod>(processMultiple);
        default: return nullptr;
    }
}
static AudioComponentMethod absent(SInt16) { return nullptr; }
static AudioComponentPlugInInterface* factory(const AudioComponentDescription* desc) {
    reenter(nullptr, false);
    auto* plugin = new Plugin{{openPlugin, closePlugin, desc->componentSubType == 'none' ? absent : lookup, nullptr}, nullptr, desc->componentSubType};
    return &plugin->iface;
}
// ComponentParameters keeps arguments in forward order on LP64 and in
// reverse order on ILP32; the native recorder observes that public boundary.
static long carbonArgument(size_t index) {
    const auto& platform = hostPlatform();
#if __LP64__
    return platform.params[index];
#else
    return platform.params[platform.paramSize / sizeof(long) - index - 1];
#endif
}
int main() {
    const auto d = description('host');
    AudioComponent component = AudioComponentRegister(&d, CFSTR("Original host fixture"), 1, factory);
    CHECK(component != nullptr, "registered");
    CHECK(hostPlatform().scans >= 6, "explicit-empty-discovery-boundary");
    auto newer = AudioComponentRegister(&d, CFSTR("newer"), 3, factory);
    CHECK(AudioComponentCount(&d) == 2, "actual-registry-count");
    CHECK(AudioComponentFindNext(nullptr, &d) == newer
        && AudioComponentFindNext(newer, &d) == component
        && AudioComponentFindNext(component, &d) == nullptr, "actual-registry-version-order");
    AudioComponentDescription copy{};
    CHECK(AudioComponentGetDescription(component, &copy) == noErr
        && copy.componentSubType == d.componentSubType, "actual-registry-description");
    UInt32 version = 0;
    CHECK(AudioComponentGetVersion(component, &version) == noErr && version == 1, "actual-registry-version");
    AudioComponentInstance instance = nullptr;
    CHECK(AudioComponentInstanceNew(component, &instance) == noErr && instance, "created");
    if (!instance) return 1;
    CHECK(AudioComponentInstanceGetComponent(instance) == component, "instance-owned-by-registry");
    CHECK(AudioUnitInitialize(instance) == -23703, "initialize-status");
    void* expectedSelf = observed.self;
    CHECK(AudioUnitSetParameter(instance, 17, 2, 3, 0.125f, 7) == -23704
        && observed.parameter == 0.125f && observed.self == expectedSelf, "float32-typed-dispatch");
    AudioTimeStamp timestamp{};
    timestamp.mSampleTime = 67.25;
    Float32 samples[4]{1, 2, 3, 4};
    AudioBufferList data{};
    data.mNumberBuffers = 1;
    data.mBuffers[0] = {1, sizeof(samples), samples};
    AudioUnitRenderActionFlags flags = kAudioUnitRenderAction_PreRender;
    CHECK(AudioComponentInstanceCanDo(instance, kAudioUnitProcessSelect), "process-cando");
    CHECK(AudioUnitProcess(instance, &flags, &timestamp, 3, &data) == -23705
        && observed.self == expectedSelf && observed.flags == &flags && observed.timestamp == &timestamp
        && observed.frames == 3 && observed.data == &data && observed.processCalls == 1,
        "process-arguments-identity-status");
    CHECK(flags == (kAudioUnitRenderAction_PreRender | kAudioUnitRenderAction_OutputIsSilence)
        && samples[0] == 13.25f && samples[1] == 2, "process-outputs-visible-on-error");
    CHECK(AudioUnitProcess(instance, nullptr, &timestamp, 0, &data) == noErr
        && observed.flags == nullptr && observed.frames == 0 && observed.processCalls == 2,
        "process-null-flags-zero-frames");
    Float32 outSamples[4]{};
    AudioBufferList output{};
    output.mNumberBuffers = 1;
    output.mBuffers[0] = {1, sizeof(outSamples), outSamples};
    const AudioBufferList* inputs[] = {&data, &output};
    AudioBufferList* outputs[] = {&output, &data, &output};
    flags = kAudioUnitRenderAction_PreRender;
    CHECK(AudioComponentInstanceCanDo(instance, kAudioUnitProcessMultipleSelect), "multiple-cando");
    CHECK(AudioUnitProcessMultiple(instance, &flags, &timestamp, 4, 2, inputs, 3, outputs) == -23706
        && observed.self == expectedSelf && observed.flags == &flags && observed.timestamp == &timestamp
        && observed.frames == 4 && observed.inputCount == 2 && observed.inputs == inputs
        && observed.outputCount == 3 && observed.outputs == outputs && observed.multipleCalls == 1,
        "multiple-arguments-identity-status");
    CHECK(flags == (kAudioUnitRenderAction_PreRender | kAudioUnitRenderAction_PostRenderError)
        && outSamples[0] == 21.5f && outSamples[1] == 0, "multiple-outputs-visible-on-error");
    CHECK(AudioUnitProcessMultiple(instance, nullptr, &timestamp, 0, 0, inputs, 0, outputs) == noErr
        && observed.flags == nullptr && observed.frames == 0 && observed.inputCount == 0
        && observed.outputCount == 0 && observed.inputs == inputs && observed.outputs == outputs
        && observed.multipleCalls == 2, "multiple-null-flags-zero-counts");
    const auto missingDesc = description('none');
    auto missingComponent = AudioComponentRegister(&missingDesc, CFSTR("absent selectors"), 1, factory);
    AudioComponentInstance missing = nullptr;
    CHECK(AudioComponentInstanceNew(missingComponent, &missing) == noErr && missing, "absent-created");
    CHECK(!AudioComponentInstanceCanDo(missing, kAudioUnitProcessSelect), "absent-cando");
    CHECK(AudioUnitProcess(missing, &flags, &timestamp, 3, &data) == badComponentSelector, "process-absent-selector");
    CHECK(AudioUnitProcessMultiple(missing, &flags, &timestamp, 4, 2, inputs, 3, outputs)
        == badComponentSelector, "multiple-absent-selector");
    CHECK(AudioComponentInstanceDispose(missing) == -23702, "close-error-preserved");
    for (AudioUnit invalid : {AudioUnit(nullptr), missing}) {
        CHECK(AudioUnitProcess(invalid, nullptr, &timestamp, 0, &data) == badComponentInstance, "process-invalid-instance");
        CHECK(AudioUnitProcessMultiple(invalid, nullptr, &timestamp, 0, 0, inputs, 0, outputs)
            == badComponentInstance, "multiple-invalid-instance");
    }
    CHECK(observed.processCalls == 2 && observed.multipleCalls == 2, "invalid-does-not-invoke-plugin");
    const auto failureDesc = description('fail');
    auto failureComponent = AudioComponentRegister(&failureDesc, CFSTR("failed Open"), 1, factory);
    AudioComponentInstance failureInstance = reinterpret_cast<AudioComponentInstance>(1);
    unsigned oldClosed = closed;
    CHECK(AudioComponentInstanceNew(failureComponent, &failureInstance) == -23701
        && !failureInstance && closed == oldClosed, "failed-open-self-freed-no-close");
    CHECK(AudioComponentInstanceDispose(instance) == -23702, "disposed");
    CHECK(AudioComponentInstanceDispose(instance) == badComponentInstance
        && !AudioComponentInstanceGetComponent(instance), "disposed-detached");
    CHECK(opened == 3 && closed == 2 && reentries == 8, "lifecycle-counts");
    // Legacy packing uses actual ComponentDispatch with a recording lower-level
    // Carbon boundary. This verifies delegation, not Carbon execution itself.
    auto legacy = reinterpret_cast<AudioUnit>(0x1234);
    auto& platform = hostPlatform();
    CHECK(AudioUnitProcess(legacy, &flags, &timestamp, 37, &data) == -23801
        && platform.selector == kAudioUnitProcessSelect && platform.paramSize == 5 * sizeof(long)
        && platform.flags == 0 && carbonArgument(0) == long(legacy)
        && carbonArgument(1) == long(&flags) && carbonArgument(2) == long(&timestamp)
        && carbonArgument(3) == 37 && carbonArgument(4) == long(&data), "process-carbon-delegation");
    CHECK(AudioUnitProcessMultiple(legacy, &flags, &timestamp, 41, 2, inputs, 3, outputs) == -23801
        && platform.selector == kAudioUnitProcessMultipleSelect && platform.paramSize == 8 * sizeof(long)
        && platform.flags == 0 && carbonArgument(0) == long(legacy)
        && carbonArgument(1) == long(&flags) && carbonArgument(2) == long(&timestamp)
        && carbonArgument(3) == 41 && carbonArgument(4) == 2 && carbonArgument(5) == long(inputs)
        && carbonArgument(6) == 3 && carbonArgument(7) == long(outputs), "multiple-carbon-delegation");
    // These values must retain their Float32 representation in the argument
    // slot. In particular, distinct fractional values must not collapse to 0.
    for (Float32 value : {0.125f, 0.875f, -0.0f, -17.25f}) {
        const OSStatus status = AudioUnitSetParameter(legacy, 17, 2, 3, value, 7);
        const long slot = carbonArgument(4);
        Float32 received = 0;
        std::memcpy(&received, &slot, sizeof(received));
        CHECK(status == -23801 && platform.selector == kAudioUnitSetParameterSelect
            && platform.paramSize == 6 * sizeof(long) && platform.flags == 0
            && carbonArgument(0) == long(legacy) && carbonArgument(1) == 17
            && carbonArgument(2) == 2 && carbonArgument(3) == 3
            && carbonArgument(5) == 7, "parameter-carbon-delegation");
        CHECK(std::memcmp(&received, &value, sizeof(value)) == 0,
            "parameter-carbon-float32-representation");
    }
    CHECK(platform.legacyCalls == 6, "recorded-carbon-boundary");
    std::printf("%s au-host assertions=%u failures=%u\n", failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}
