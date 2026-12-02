// Original wrapper-only contracts. The production service and public headers
// are compiled; the seven AudioObject entry points below are recording doubles.
// This does not qualify hardware, the HAL implementation, or listener delivery.
// Public contracts (documentation only; no external implementation copied):
// https://developer.apple.com/documentation/audiotoolbox/audiohardwareservicegetpropertydata(_:_:_:_:_:_:)
// https://developer.apple.com/documentation/audiotoolbox/audiohardwareservicegetpropertydatasize(_:_:_:_:_:)
// https://developer.apple.com/documentation/audiotoolbox/audiohardwareservicesetpropertydata(_:_:_:_:_:_:)
// https://developer.apple.com/documentation/audiotoolbox/audiohardwareserviceaddpropertylistener(_:_:_:_:)
// https://developer.apple.com/documentation/audiotoolbox/audiohardwareserviceremovepropertylistener(_:_:_:_:)
#include <AudioToolbox/AudioHardwareService.h>
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <type_traits>

#define SAME_SIGNATURE(suffix) static_assert(std::is_same< \
    decltype(&AudioHardwareService##suffix), decltype(&AudioObject##suffix)>::value, #suffix)
SAME_SIGNATURE(HasProperty);
SAME_SIGNATURE(IsPropertySettable);
SAME_SIGNATURE(GetPropertyDataSize);
SAME_SIGNATURE(GetPropertyData);
SAME_SIGNATURE(SetPropertyData);
SAME_SIGNATURE(AddPropertyListener);
SAME_SIGNATURE(RemovePropertyListener);
static_assert(kAudioHardwareServiceDeviceProperty_VirtualMainVolume == kAudioHardwareServiceDeviceProperty_VirtualMasterVolume, "volume aliases");
static_assert(kAudioHardwareServiceDeviceProperty_VirtualMainBalance == kAudioHardwareServiceDeviceProperty_VirtualMasterBalance, "balance aliases");

enum class Call { None, Has, Settable, Size, Get, Set, Add, Remove };
static struct Recording {
    Call call = Call::None;
    unsigned count = 0;
    AudioObjectID object = 0;
    const AudioObjectPropertyAddress* address = nullptr;
    UInt32 qualifierSize = 0, inputSize = 0;
    const void* qualifier = nullptr;
    UInt32* size = nullptr;
    void* output = nullptr;
    const void* input = nullptr;
    Boolean* settable = nullptr;
    AudioObjectPropertyListenerProc listener = nullptr;
    void* client = nullptr;
} seen;
static OSStatus lowerStatus;
static Boolean lowerHas;
static bool writeOutputs;
static void record(Call call, AudioObjectID object, const AudioObjectPropertyAddress* address)
{
    ++seen.count; seen.call = call; seen.object = object; seen.address = address;
}
Boolean AudioObjectHasProperty(AudioObjectID object, const AudioObjectPropertyAddress* address)
{
    record(Call::Has, object, address); return lowerHas;
}
OSStatus AudioObjectIsPropertySettable(AudioObjectID object, const AudioObjectPropertyAddress* address, Boolean* output)
{
    record(Call::Settable, object, address); seen.settable = output;
    if (writeOutputs && output) *output = 1;
    return lowerStatus;
}
OSStatus AudioObjectGetPropertyDataSize(AudioObjectID object, const AudioObjectPropertyAddress* address, UInt32 qualifierSize, const void* qualifier, UInt32* size)
{
    record(Call::Size, object, address);
    seen.qualifierSize = qualifierSize; seen.qualifier = qualifier; seen.size = size;
    if (writeOutputs && size) *size = 23;
    return lowerStatus;
}
OSStatus AudioObjectGetPropertyData(AudioObjectID object, const AudioObjectPropertyAddress* address, UInt32 qualifierSize, const void* qualifier, UInt32* size, void* output)
{
    record(Call::Get, object, address);
    seen.qualifierSize = qualifierSize; seen.qualifier = qualifier; seen.size = size;
    seen.inputSize = size ? *size : 0; seen.output = output;
    if (writeOutputs && size) *size = 1;
    if (writeOutputs && output) *static_cast<UInt8*>(output) = 0x7c;
    return lowerStatus;
}
OSStatus AudioObjectSetPropertyData(AudioObjectID object, const AudioObjectPropertyAddress* address, UInt32 qualifierSize, const void* qualifier, UInt32 size, const void* input)
{
    record(Call::Set, object, address);
    seen.qualifierSize = qualifierSize; seen.qualifier = qualifier;
    seen.inputSize = size; seen.input = input;
    return lowerStatus;
}
OSStatus AudioObjectAddPropertyListener(AudioObjectID object, const AudioObjectPropertyAddress* address, AudioObjectPropertyListenerProc listener, void* client)
{
    record(Call::Add, object, address); seen.listener = listener; seen.client = client;
    return lowerStatus;
}
OSStatus AudioObjectRemovePropertyListener(AudioObjectID object, const AudioObjectPropertyAddress* address, AudioObjectPropertyListenerProc listener, void* client)
{
    record(Call::Remove, object, address); seen.listener = listener; seen.client = client;
    return lowerStatus;
}

static unsigned callbacks;
static const AudioObjectPropertyAddress* callbackAddresses;
static void* callbackClient;
static OSStatus callback(AudioObjectID object, UInt32 count, const AudioObjectPropertyAddress* addresses, void* client)
{
    ++callbacks;
    assert(object == 0x13579 && count == 2);
    assert(addresses == callbackAddresses && client == callbackClient);
    return -23197;
}
static void expect(Call call, AudioObjectID object, const AudioObjectPropertyAddress* address)
{
    assert(seen.count == 1 && seen.call == call);
    assert(seen.object == object && seen.address == address);
}

static void forwarding()
{
    const AudioObjectID object = 0x13579;
    AudioObjectPropertyAddress address = {kAudioDevicePropertyNominalSampleRate, kAudioObjectPropertyScopeInput, 7};
    UInt8 qualifier[3] = {2, 9, 7}, data[4] = {0};
    int client = 19;
    const OSStatus statuses[] = {0, kAudioHardwareBadObjectError, kAudioHardwareUnknownPropertyError,
        kAudioHardwareBadPropertySizeError, kAudioHardwareIllegalOperationError, -23198};
    for (OSStatus status : statuses) {
        lowerStatus = status;
        for (bool write : {false, true}) {
            writeOutputs = write;
            seen = {}; Boolean settable = 0;
            assert(AudioHardwareServiceIsPropertySettable(object, &address, &settable) == status);
            expect(Call::Settable, object, &address);
            assert(seen.settable == &settable && settable == (write ? 1 : 0));
            seen = {}; UInt32 size = 87;
            assert(AudioHardwareServiceGetPropertyDataSize(object, &address, 3, qualifier, &size) == status);
            expect(Call::Size, object, &address);
            assert(seen.qualifierSize == 3 && seen.qualifier == qualifier && seen.size == &size);
            assert(size == (write ? 23 : 87));
            seen = {}; size = sizeof(data); data[0] = 0x39;
            assert(AudioHardwareServiceGetPropertyData(object, &address, 3, qualifier, &size, data) == status);
            expect(Call::Get, object, &address);
            assert(seen.qualifierSize == 3 && seen.qualifier == qualifier);
            assert(seen.size == &size && seen.inputSize == sizeof(data) && seen.output == data);
            assert(size == (write ? 1 : sizeof(data)) && data[0] == (write ? 0x7c : 0x39));
        }
        seen = {};
        assert(AudioHardwareServiceSetPropertyData(object, &address, 3, qualifier, sizeof(data), data) == status);
        expect(Call::Set, object, &address);
        assert(seen.qualifierSize == 3 && seen.qualifier == qualifier);
        assert(seen.inputSize == sizeof(data) && seen.input == data);
        seen = {};
        assert(AudioHardwareServiceAddPropertyListener(object, &address, callback, &client) == status);
        expect(Call::Add, object, &address);
        assert(seen.listener == callback && seen.client == &client && callbacks == 0);
        seen = {};
        assert(AudioHardwareServiceRemovePropertyListener(object, &address, callback, &client) == status);
        expect(Call::Remove, object, &address);
        assert(seen.listener == callback && seen.client == &client && callbacks == 0);
    }
    for (Boolean value : {Boolean(0), Boolean(1)}) {
        seen = {}; lowerHas = value;
        assert(AudioHardwareServiceHasProperty(object, &address) == value);
        expect(Call::Has, object, &address);
    }
    // Invoking the recorded callback checks identity only, not HAL delivery.
    seen = {}; lowerStatus = 0;
    assert(AudioHardwareServiceAddPropertyListener(object, &address, callback, &client) == 0);
    AudioObjectPropertyAddress changed[2] = {address, address};
    callbackAddresses = changed; callbackClient = &client;
    assert(seen.listener(object, 2, changed, seen.client) == -23197 && callbacks == 1);
}

static void boundaryArguments()
{
    // The lower layer owns validation. Null arguments and counts are forwarded
    // unchanged, and its failure must not become success or mutate outputs.
    lowerStatus = kAudioHardwareIllegalOperationError; lowerHas = 0; writeOutputs = false;
    seen = {}; assert(!AudioHardwareServiceHasProperty(0, nullptr)); expect(Call::Has, 0, nullptr);
    seen = {}; assert(AudioHardwareServiceIsPropertySettable(0, nullptr, nullptr) == lowerStatus);
    expect(Call::Settable, 0, nullptr); assert(!seen.settable);
    seen = {}; assert(AudioHardwareServiceGetPropertyDataSize(0, nullptr, UINT32_MAX, nullptr, nullptr) == lowerStatus);
    expect(Call::Size, 0, nullptr); assert(seen.qualifierSize == UINT32_MAX && !seen.qualifier && !seen.size);
    seen = {}; assert(AudioHardwareServiceGetPropertyData(0, nullptr, 0, nullptr, nullptr, nullptr) == lowerStatus);
    expect(Call::Get, 0, nullptr); assert(!seen.qualifierSize && !seen.qualifier && !seen.size && !seen.output);
    seen = {}; assert(AudioHardwareServiceSetPropertyData(0, nullptr, 0, nullptr, UINT32_MAX, nullptr) == lowerStatus);
    expect(Call::Set, 0, nullptr); assert(!seen.qualifierSize && !seen.qualifier && seen.inputSize == UINT32_MAX && !seen.input);
    seen = {}; assert(AudioHardwareServiceAddPropertyListener(0, nullptr, nullptr, nullptr) == lowerStatus);
    expect(Call::Add, 0, nullptr); assert(!seen.listener && !seen.client);
    seen = {}; assert(AudioHardwareServiceRemovePropertyListener(0, nullptr, nullptr, nullptr) == lowerStatus);
    expect(Call::Remove, 0, nullptr); assert(!seen.listener && !seen.client);
}

static void unsupportedVirtualControls()
{
    // Bounded implementation policy, not a claim that Apple lacks these
    // controls. Their documented channel aggregation/balance is not implemented.
    // https://developer.apple.com/documentation/audiotoolbox/kaudiohardwareservicedeviceproperty_virtualmastervolume
    // https://developer.apple.com/documentation/audiotoolbox/kaudiohardwareservicedeviceproperty_virtualmasterbalance
    const AudioObjectPropertySelector selectors[] = {
        kAudioHardwareServiceDeviceProperty_VirtualMainVolume,
        kAudioHardwareServiceDeviceProperty_VirtualMasterVolume,
        kAudioHardwareServiceDeviceProperty_VirtualMainBalance,
        kAudioHardwareServiceDeviceProperty_VirtualMasterBalance};
    lowerStatus = 0; lowerHas = 1; writeOutputs = true;
    for (auto selector : selectors) {
        AudioObjectPropertyAddress address = {selector, kAudioObjectPropertyScopeOutput, 0};
        seen = {}; Boolean settable = 0x51; UInt32 size = 13; UInt8 data = 0x72;
        assert(!AudioHardwareServiceHasProperty(7, &address));
        assert(AudioHardwareServiceIsPropertySettable(7, &address, &settable) == kAudioHardwareUnknownPropertyError);
        assert(AudioHardwareServiceGetPropertyDataSize(7, &address, 0, nullptr, &size) == kAudioHardwareUnknownPropertyError);
        assert(AudioHardwareServiceGetPropertyData(7, &address, 0, nullptr, &size, &data) == kAudioHardwareUnknownPropertyError);
        assert(AudioHardwareServiceSetPropertyData(7, &address, 0, nullptr, 1, &data) == kAudioHardwareUnknownPropertyError);
        assert(AudioHardwareServiceAddPropertyListener(7, &address, callback, &data) == kAudioHardwareUnknownPropertyError);
        assert(AudioHardwareServiceRemovePropertyListener(7, &address, callback, &data) == kAudioHardwareUnknownPropertyError);
        assert(seen.count == 0 && settable == 0x51 && size == 13 && data == 0x72);
    }
}
int main()
{
    forwarding(); boundaryArguments(); unsupportedVirtualControls();
    std::puts("PASS AudioHardwareService wrapper-only forwarding contracts (no hardware qualification)");
}
