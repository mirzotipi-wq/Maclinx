#include "OriginalAU.h"
#include <AudioToolbox/AudioUnitProperties.h>
#include <AudioToolbox/MusicDevice.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <new>
#include <system_error>
#include <type_traits>

namespace {
using mxoriginal::Status;

constexpr OSType fourcc(char a, char b, char c, char d)
{
    return uint32_t(uint8_t(a)) << 24 | uint32_t(uint8_t(b)) << 16 | uint32_t(uint8_t(c)) << 8 | uint8_t(d);
}
constexpr OSType Manufacturer = fourcc('M', 'x', 'L', 'x');
constexpr OSType Subtypes[MXOriginalCount] = {
    fourcc('M','x','S','n'), fourcc('M','x','G','n'), fourcc('M','x','P','n'),
    fourcc('M','x','D','l'), fourcc('M','x','E','q'), fourcc('M','x','C','p')};

AudioStreamBasicDescription format(double rate)
{
    AudioStreamBasicDescription result{};
    result.mSampleRate = rate;
    result.mFormatID = kAudioFormatLinearPCM;
    result.mFormatFlags = kAudioFormatFlagsNativeFloatPacked;
    result.mBytesPerPacket = result.mBytesPerFrame = 8;
    result.mFramesPerPacket = 1;
    result.mChannelsPerFrame = 2;
    result.mBitsPerChannel = 32;
    return result;
}

bool validFormat(const AudioStreamBasicDescription& value)
{
    const UInt32 allowed = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked | kAudioFormatFlagIsBigEndian;
    return mxoriginal::validSampleRate(value.mSampleRate) && value.mFormatID == kAudioFormatLinearPCM
        && (value.mFormatFlags & kAudioFormatFlagIsFloat) && !(value.mFormatFlags & ~allowed)
        && (value.mFormatFlags & kAudioFormatFlagIsBigEndian) == kAudioFormatFlagsNativeEndian
        && value.mBytesPerPacket == 8 && value.mBytesPerFrame == 8 && value.mFramesPerPacket == 1
        && value.mChannelsPerFrame == 2 && value.mBitsPerChannel == 32 && value.mReserved == 0;
}

OSStatus statusCode(Status value)
{
    switch (value) {
        case Status::Ok: return noErr;
        case Status::Uninitialized: return kAudioUnitErr_Uninitialized;
        case Status::Initialized: return kAudioUnitErr_Initialized;
        case Status::TooManyFrames: return kAudioUnitErr_TooManyFramesToProcess;
        case Status::QueueFull: return kAudioUnitErr_CannotDoInCurrentContext;
        default: return kAudio_ParamError;
    }
}

OSStatus open(void*, AudioComponentInstance);
OSStatus close(void*);
AudioComponentMethod lookup(SInt16);
AudioComponentMethod sineLookup(SInt16);

struct Plugin {
    AudioComponentPlugInInterface interface;
    mxoriginal::Engine engine;
    AudioComponentInstance instance = nullptr;
    AudioStreamBasicDescription inputFormat = format(48000), outputFormat = format(48000);
    AURenderCallbackStruct input{};
    UInt32 maximumFrames = 1024;
    std::array<float, mxoriginal::MaximumFrames * 2> scratch{};
    std::atomic_flag entered = ATOMIC_FLAG_INIT;
    explicit Plugin(MXOriginalKind kind)
        : interface{open, close, kind == MXOriginalSine ? sineLookup : lookup, nullptr}, engine(kind) {}
};
static_assert(std::is_standard_layout<Plugin>::value, "factory self begins with the public interface");

// No spinning or blocking. Overlapping/reentrant instance calls fail explicitly.
// This protects the bounded test component's state without locks in its kernels.
struct Entry {
    Plugin* plugin;
    bool acquired;
    explicit Entry(void* self) : plugin(static_cast<Plugin*>(self)),
        acquired(plugin && !plugin->entered.test_and_set(std::memory_order_acquire)) {}
    ~Entry() { if (acquired) plugin->entered.clear(std::memory_order_release); }
};
#define MX_ENTRY(self) Entry entry(self); if (!entry.acquired) return kAudioUnitErr_CannotDoInCurrentContext; Plugin& p = *entry.plugin

OSStatus open(void* self, AudioComponentInstance instance)
{
    MX_ENTRY(self);
    if (!instance || p.instance) return kAudio_ParamError;
    p.instance = instance;
    return noErr;
}

OSStatus close(void* self)
{
    auto* p = static_cast<Plugin*>(self);
    if (!p) return kAudio_ParamError;
    // Hosts must serialize disposal with all calls, as with instance ownership.
    delete p;
    return noErr;
}

OSStatus initialize(void* self)
{
    MX_ENTRY(self);
    if (!p.instance) return kAudioUnitErr_FailedInitialization;
    if (p.engine.kind() != MXOriginalSine && p.inputFormat.mSampleRate != p.outputFormat.mSampleRate)
        return kAudioUnitErr_FormatNotSupported;
    return statusCode(p.engine.initialize(p.outputFormat.mSampleRate, p.maximumFrames));
}

OSStatus uninitialize(void* self)
{
    MX_ENTRY(self); p.engine.uninitialize(); return noErr;
}

OSStatus propertyShape(Plugin& p, AudioUnitPropertyID id, AudioUnitScope scope,
                       AudioUnitElement element, UInt32& size, Boolean& writable)
{
    writable = false;
    if (id == kAudioUnitProperty_StreamFormat || id == kAudioUnitProperty_SampleRate) {
        if (scope != kAudioUnitScope_Output && (scope != kAudioUnitScope_Input || p.engine.kind() == MXOriginalSine))
            return kAudioUnitErr_InvalidScope;
        if (element) return kAudioUnitErr_InvalidElement;
        size = id == kAudioUnitProperty_StreamFormat ? sizeof(AudioStreamBasicDescription) : sizeof(Float64);
        writable = true; return noErr;
    }
    if (id == kAudioUnitProperty_SetRenderCallback) {
        if (scope != kAudioUnitScope_Input || p.engine.kind() == MXOriginalSine) return kAudioUnitErr_InvalidScope;
        if (element) return kAudioUnitErr_InvalidElement;
        size = sizeof(AURenderCallbackStruct); writable = true; return noErr;
    }
    if (id == kAudioUnitProperty_ElementCount) {
        if (scope != kAudioUnitScope_Input && scope != kAudioUnitScope_Output) return kAudioUnitErr_InvalidScope;
        if (element) return kAudioUnitErr_InvalidElement;
        size = sizeof(UInt32); return noErr;
    }
    if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
    if (id == kAudioUnitProperty_ParameterInfo) {
        if (element >= mxoriginal::parameterCount(p.engine.kind())) return kAudioUnitErr_InvalidParameter;
        size = sizeof(AudioUnitParameterInfo); return noErr;
    }
    if (element) return kAudioUnitErr_InvalidElement;
    if (id == kAudioUnitProperty_MaximumFramesPerSlice) { size = sizeof(UInt32); writable = true; return noErr; }
    if (id == kAudioUnitProperty_ParameterList) { size = mxoriginal::parameterCount(p.engine.kind()) * sizeof(AudioUnitParameterID); return noErr; }
    return kAudioUnitErr_InvalidProperty;
}

OSStatus getPropertyInfo(void* self, AudioUnitPropertyID id, AudioUnitScope scope,
                         AudioUnitElement element, UInt32* size, Boolean* writable)
{
    MX_ENTRY(self);
    UInt32 actual = 0; Boolean canWrite = false;
    OSStatus result = propertyShape(p, id, scope, element, actual, canWrite);
    if (result != noErr) return result;
    if (size) *size = actual;
    if (writable) *writable = canWrite;
    return noErr;
}

OSStatus getProperty(void* self, AudioUnitPropertyID id, AudioUnitScope scope,
                     AudioUnitElement element, void* output, UInt32* size)
{
    MX_ENTRY(self);
    if (!size || !output) return kAudio_ParamError;
    UInt32 actual = 0; Boolean writable = false;
    OSStatus result = propertyShape(p, id, scope, element, actual, writable);
    if (result != noErr) return result;
    if (*size < actual) { *size = actual; return kAudio_ParamError; }
    const auto& streamFormat = scope == kAudioUnitScope_Input ? p.inputFormat : p.outputFormat;
    switch (id) {
        case kAudioUnitProperty_StreamFormat: std::memcpy(output, &streamFormat, actual); break;
        case kAudioUnitProperty_SampleRate: std::memcpy(output, &streamFormat.mSampleRate, actual); break;
        case kAudioUnitProperty_SetRenderCallback: std::memcpy(output, &p.input, actual); break;
        case kAudioUnitProperty_MaximumFramesPerSlice: std::memcpy(output, &p.maximumFrames, actual); break;
        case kAudioUnitProperty_ElementCount: {
            const UInt32 count = scope == kAudioUnitScope_Input && p.engine.kind() == MXOriginalSine ? 0 : 1;
            std::memcpy(output, &count, actual); break;
        }
        case kAudioUnitProperty_ParameterList:
            for (UInt32 index = 0; index < mxoriginal::parameterCount(p.engine.kind()); ++index)
                static_cast<AudioUnitParameterID*>(output)[index] = index;
            break;
        case kAudioUnitProperty_ParameterInfo: {
            mxoriginal::ParameterSpec spec{};
            mxoriginal::parameterSpec(p.engine.kind(), element, p.outputFormat.mSampleRate, spec);
            AudioUnitParameterInfo info{};
            std::strncpy(info.name, spec.name, sizeof(info.name) - 1);
            info.minValue = spec.minimum; info.maxValue = spec.maximum; info.defaultValue = spec.initial;
            info.flags = kAudioUnitParameterFlag_IsReadable | kAudioUnitParameterFlag_IsWritable;
            switch (spec.unit) {
                case mxoriginal::Unit::Hertz: info.unit = kAudioUnitParameterUnit_Hertz; break;
                case mxoriginal::Unit::Gain: info.unit = kAudioUnitParameterUnit_LinearGain; break;
                case mxoriginal::Unit::Pan: info.unit = kAudioUnitParameterUnit_Pan; break;
                case mxoriginal::Unit::Frames: info.unit = kAudioUnitParameterUnit_SampleFrames; break;
                case mxoriginal::Unit::Ratio: info.unit = kAudioUnitParameterUnit_Ratio; break;
                default: info.unit = kAudioUnitParameterUnit_Generic; break;
            }
            std::memcpy(output, &info, actual); break;
        }
        default: return kAudioUnitErr_InvalidProperty;
    }
    *size = actual;
    return noErr;
}

OSStatus setProperty(void* self, AudioUnitPropertyID id, AudioUnitScope scope,
                     AudioUnitElement element, const void* input, UInt32 size)
{
    MX_ENTRY(self);
    UInt32 actual = 0; Boolean writable = false;
    OSStatus result = propertyShape(p, id, scope, element, actual, writable);
    if (result != noErr) return result;
    if (!writable) return kAudioUnitErr_PropertyNotWritable;
    if (!input || size != actual) return kAudio_ParamError;
    if (id == kAudioUnitProperty_SetRenderCallback) { std::memcpy(&p.input, input, size); return noErr; }
    if (p.engine.initialized()) return kAudioUnitErr_Initialized;
    if (id == kAudioUnitProperty_MaximumFramesPerSlice) {
        const UInt32 frames = *static_cast<const UInt32*>(input);
        if (!frames || frames > mxoriginal::MaximumFrames) return kAudioUnitErr_InvalidPropertyValue;
        p.maximumFrames = frames; return noErr;
    }
    auto candidate = scope == kAudioUnitScope_Input ? p.inputFormat : p.outputFormat;
    if (id == kAudioUnitProperty_StreamFormat) std::memcpy(&candidate, input, size);
    else if (id == kAudioUnitProperty_SampleRate) candidate.mSampleRate = *static_cast<const Float64*>(input);
    else return kAudioUnitErr_InvalidProperty;
    if (!validFormat(candidate)) return kAudioUnitErr_FormatNotSupported;
    (scope == kAudioUnitScope_Input ? p.inputFormat : p.outputFormat) = candidate;
    return noErr;
}

OSStatus parameterAddress(Plugin& p, AudioUnitParameterID id, AudioUnitScope scope, AudioUnitElement element)
{
    if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
    if (element) return kAudioUnitErr_InvalidElement;
    if (id >= mxoriginal::parameterCount(p.engine.kind())) return kAudioUnitErr_InvalidParameter;
    return noErr;
}

OSStatus getParameter(void* self, AudioUnitParameterID id, AudioUnitScope scope,
                      AudioUnitElement element, AudioUnitParameterValue* value)
{
    MX_ENTRY(self);
    if (!value) return kAudio_ParamError;
    const OSStatus result = parameterAddress(p, id, scope, element);
    if (result != noErr) return result;
    *value = p.engine.parameter(id); return noErr;
}

OSStatus setParameter(void* self, AudioUnitParameterID id, AudioUnitScope scope,
                      AudioUnitElement element, AudioUnitParameterValue value, UInt32 offset)
{
    MX_ENTRY(self);
    const OSStatus result = parameterAddress(p, id, scope, element);
    if (result != noErr) return result;
    if (offset) return kAudio_ParamError; // Scheduling has its own public selector.
    mxoriginal::ParameterSpec spec{};
    if (!mxoriginal::parameterSpec(p.engine.kind(), id, p.outputFormat.mSampleRate, spec)
        || !std::isfinite(value) || value < spec.minimum || value > spec.maximum) return kAudio_ParamError;
    return statusCode(p.engine.setParameter(id, value));
}

OSStatus schedule(void* self, const AudioUnitParameterEvent* events, UInt32 count)
{
    MX_ENTRY(self);
    if (!events && count) return kAudio_ParamError;
    if (count > p.engine.availableEvents()) return kAudioUnitErr_CannotDoInCurrentContext;
    for (UInt32 index = 0; index < count; ++index) {
        const auto& event = events[index];
        const OSStatus address = parameterAddress(p, event.parameter, event.scope, event.element);
        if (address != noErr) return address;
        if (event.eventType != kParameterEvent_Immediate) return kAudioUnitErr_InvalidParameter;
        const auto& immediate = event.eventValues.immediate;
        const OSStatus status = statusCode(p.engine.validateScheduledParameter(event.parameter, immediate.value, immediate.bufferOffset));
        if (status != noErr) return status;
    }
    for (UInt32 index = 0; index < count; ++index) {
        const auto& event = events[index];
        p.engine.scheduleParameter(event.parameter, event.eventValues.immediate.value, event.eventValues.immediate.bufferOffset);
    }
    return noErr;
}

OSStatus reset(void* self, AudioUnitScope scope, AudioUnitElement element)
{
    MX_ENTRY(self);
    if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
    if (element) return kAudioUnitErr_InvalidElement;
    return statusCode(p.engine.reset());
}

OSStatus midi(void* self, UInt32 status, UInt32 data1, UInt32 data2, UInt32 offset)
{
    MX_ENTRY(self); return statusCode(p.engine.midi(status, data1, data2, offset));
}

OSStatus render(void* self, AudioUnitRenderActionFlags* flags, const AudioTimeStamp* time,
                UInt32 bus, UInt32 frames, AudioBufferList* output)
{
    MX_ENTRY(self);
    if (!p.engine.initialized()) return kAudioUnitErr_Uninitialized;
    if (bus) return kAudioUnitErr_InvalidElement;
    if (frames > p.maximumFrames) return kAudioUnitErr_TooManyFramesToProcess;
    if (!time || !(time->mFlags & kAudioTimeStampSampleTimeValid) || !std::isfinite(time->mSampleTime)
        || !output || output->mNumberBuffers != 1 || output->mBuffers[0].mNumberChannels != 2
        || output->mBuffers[0].mDataByteSize < frames * 8 || (frames && !output->mBuffers[0].mData))
        return kAudio_ParamError;
    const float* input = nullptr;
    if (p.engine.kind() != MXOriginalSine && frames) {
        if (!p.input.inputProc) return kAudioUnitErr_NoConnection;
        AudioBufferList pulled{};
        pulled.mNumberBuffers = 1;
        pulled.mBuffers[0] = {2, frames * 8, p.scratch.data()};
        std::fill_n(p.scratch.data(), frames * 2, 0);
        AudioUnitRenderActionFlags inputFlags = 0;
        const OSStatus result = p.input.inputProc(p.input.inputProcRefCon, &inputFlags, time, 0, frames, &pulled);
        if (result != noErr) return result;
        if (pulled.mNumberBuffers != 1 || pulled.mBuffers[0].mNumberChannels != 2
            || pulled.mBuffers[0].mDataByteSize != frames * 8 || pulled.mBuffers[0].mData != p.scratch.data())
            return kAudio_ParamError;
        if (inputFlags & kAudioUnitRenderAction_OutputIsSilence) p.scratch.fill(0);
        input = p.scratch.data();
    }
    auto* samples = static_cast<float*>(output->mBuffers[0].mData);
    const OSStatus result = statusCode(p.engine.process(input, samples, frames));
    if (result != noErr) return result;
    output->mBuffers[0].mDataByteSize = frames * 8;
    if (flags) {
        bool silent = true;
        for (UInt32 index = 0; index < frames * 2; ++index) silent = silent && samples[index] == 0;
        *flags &= ~kAudioUnitRenderAction_OutputIsSilence;
        if (silent) *flags |= kAudioUnitRenderAction_OutputIsSilence;
    }
    return noErr;
}

AudioComponentMethod lookup(SInt16 selector)
{
    switch (selector) {
        case kAudioUnitInitializeSelect: return reinterpret_cast<AudioComponentMethod>(initialize);
        case kAudioUnitUninitializeSelect: return reinterpret_cast<AudioComponentMethod>(uninitialize);
        case kAudioUnitGetPropertyInfoSelect: return reinterpret_cast<AudioComponentMethod>(getPropertyInfo);
        case kAudioUnitGetPropertySelect: return reinterpret_cast<AudioComponentMethod>(getProperty);
        case kAudioUnitSetPropertySelect: return reinterpret_cast<AudioComponentMethod>(setProperty);
        case kAudioUnitGetParameterSelect: return reinterpret_cast<AudioComponentMethod>(getParameter);
        case kAudioUnitSetParameterSelect: return reinterpret_cast<AudioComponentMethod>(setParameter);
        case kAudioUnitScheduleParametersSelect: return reinterpret_cast<AudioComponentMethod>(schedule);
        case kAudioUnitRenderSelect: return reinterpret_cast<AudioComponentMethod>(render);
        case kAudioUnitResetSelect: return reinterpret_cast<AudioComponentMethod>(reset);
        default: return nullptr;
    }
}

AudioComponentMethod sineLookup(SInt16 selector)
{
    return selector == kMusicDeviceMIDIEventSelect ? reinterpret_cast<AudioComponentMethod>(midi) : lookup(selector);
}

AudioComponentPlugInInterface* factory(MXOriginalKind kind, const AudioComponentDescription* description)
{
    AudioComponentDescription expected{};
    if (!description || MXAUOriginalDescription(kind, &expected) != noErr
        || description->componentType != expected.componentType || description->componentSubType != expected.componentSubType
        || description->componentManufacturer != expected.componentManufacturer) return nullptr;
    auto* plugin = new(std::nothrow) Plugin(kind);
    return plugin ? &plugin->interface : nullptr;
}
}

extern "C" OSStatus MXAUOriginalDescription(MXOriginalKind kind, AudioComponentDescription* description)
{
    if (!description || kind < MXOriginalSine || kind >= MXOriginalCount) return kAudio_ParamError;
    *description = {};
    description->componentType = kind == MXOriginalSine ? kAudioUnitType_MusicDevice
        : kind == MXOriginalPan ? kAudioUnitType_Panner : kAudioUnitType_Effect;
    description->componentSubType = Subtypes[kind]; description->componentManufacturer = Manufacturer;
    return noErr;
}

extern "C" AudioComponentPlugInInterface* MXSineFactory(const AudioComponentDescription* description) { return factory(MXOriginalSine, description); }
extern "C" AudioComponentPlugInInterface* MXGainFactory(const AudioComponentDescription* description) { return factory(MXOriginalGain, description); }
extern "C" AudioComponentPlugInInterface* MXPanFactory(const AudioComponentDescription* description) { return factory(MXOriginalPan, description); }
extern "C" AudioComponentPlugInInterface* MXDelayFactory(const AudioComponentDescription* description) { return factory(MXOriginalDelay, description); }
extern "C" AudioComponentPlugInInterface* MXEQFactory(const AudioComponentDescription* description) { return factory(MXOriginalEQ, description); }
extern "C" AudioComponentPlugInInterface* MXCompressorFactory(const AudioComponentDescription* description) { return factory(MXOriginalCompressor, description); }

extern "C" OSStatus MXAURegisterOriginals(AudioComponent components[MXOriginalCount])
{
    if (!components) return kAudio_ParamError;
    std::fill_n(components, MXOriginalCount, nullptr);
    static std::mutex registrationMutex;
    static AudioComponent registered[MXOriginalCount]{};
    try {
        // Setup only, never the render path. Preserve existing registrations
        // and retry missing entries after a transient registration failure.
        std::lock_guard<std::mutex> lock(registrationMutex);
        const CFStringRef names[] = {CFSTR("Maclinx Original: Sine"), CFSTR("Maclinx Original: Gain"),
            CFSTR("Maclinx Original: Stereo Pan"), CFSTR("Maclinx Original: Delay"),
            CFSTR("Maclinx Original: Simple EQ"), CFSTR("Maclinx Original: Compressor")};
        const AudioComponentFactoryFunction factories[] = {MXSineFactory, MXGainFactory, MXPanFactory,
            MXDelayFactory, MXEQFactory, MXCompressorFactory};
        for (unsigned kind = 0; kind < MXOriginalCount; ++kind) {
            if (registered[kind]) continue;
            AudioComponentDescription description{};
            MXAUOriginalDescription(static_cast<MXOriginalKind>(kind), &description);
            registered[kind] = AudioComponentRegister(&description, names[kind], 0x00010000, factories[kind]);
        }
        bool complete = true;
        for (unsigned kind = 0; kind < MXOriginalCount; ++kind) {
            components[kind] = registered[kind];
            complete = complete && components[kind] != nullptr;
        }
        return complete ? noErr : kAudioUnitErr_FailedInitialization;
    } catch (const std::bad_alloc&) {
        return kAudioUnitErr_FailedInitialization;
    } catch (const std::system_error&) {
        return kAudioUnitErr_CannotDoInCurrentContext;
    }
}
