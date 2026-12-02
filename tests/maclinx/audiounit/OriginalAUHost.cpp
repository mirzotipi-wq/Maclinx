#include "OriginalAUHost.h"
#include <AudioToolbox/AudioUnitProperties.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <new>

struct MXAUHost {
    struct Input { const float* samples = nullptr; uint32_t frames = 0; } inputs[MXOriginalCount];
    AudioUnit units[MXOriginalCount]{};
    uint32_t maximumFrames = 0;
    std::array<float, mxoriginal::MaximumFrames * 2> a{}, b{};
};

namespace {
bool validKind(MXOriginalKind kind) { return kind >= MXOriginalSine && kind < MXOriginalCount; }

OSStatus input(void* context, AudioUnitRenderActionFlags*, const AudioTimeStamp*,
               UInt32 bus, UInt32 frames, AudioBufferList* output)
{
    const auto* source = static_cast<const MXAUHost::Input*>(context);
    if (!source || bus || !output || output->mNumberBuffers != 1 || output->mBuffers[0].mNumberChannels != 2
        || source->frames != frames || (frames && (!source->samples || !output->mBuffers[0].mData))
        || output->mBuffers[0].mDataByteSize < frames * 8) return kAudio_ParamError;
    if (frames) std::memcpy(output->mBuffers[0].mData, source->samples, size_t(frames) * 8);
    output->mBuffers[0].mDataByteSize = frames * 8;
    return noErr;
}

OSStatus closeUnits(MXAUHost& host)
{
    OSStatus first = noErr;
    for (auto& unit : host.units) {
        if (!unit) continue;
        const OSStatus uninitialize = AudioUnitUninitialize(unit);
        if (first == noErr && uninitialize != noErr) first = uninitialize;
        const OSStatus dispose = AudioComponentInstanceDispose(unit);
        if (first == noErr && dispose != noErr) first = dispose;
        unit = nullptr;
    }
    return first;
}
}

extern "C" MXAUHost* MXAUHostCreate(double sampleRate, uint32_t maximumFrames, OSStatus* error)
{
    if (error) *error = kAudio_ParamError;
    if (!mxoriginal::validSampleRate(sampleRate) || !maximumFrames || maximumFrames > mxoriginal::MaximumFrames)
        return nullptr;
    auto* host = new(std::nothrow) MXAUHost;
    if (!host) { if (error) *error = kAudioUnitErr_FailedInitialization; return nullptr; }
    host->maximumFrames = maximumFrames;
    AudioComponent components[MXOriginalCount]{};
    OSStatus result = MXAURegisterOriginals(components);
    AudioStreamBasicDescription format{};
    format.mSampleRate = sampleRate; format.mFormatID = kAudioFormatLinearPCM;
    format.mFormatFlags = kAudioFormatFlagsNativeFloatPacked;
    format.mFramesPerPacket = 1; format.mBytesPerFrame = format.mBytesPerPacket = 8;
    format.mChannelsPerFrame = 2; format.mBitsPerChannel = 32;
    for (unsigned kind = 0; kind < MXOriginalCount && result == noErr; ++kind) {
        result = AudioComponentInstanceNew(components[kind], &host->units[kind]);
        if (result != noErr) break;
        if (!host->units[kind]) { result = kAudioUnitErr_FailedInitialization; break; }
        auto unit = host->units[kind];
        result = AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0, &format, sizeof(format));
        if (result == noErr && kind != MXOriginalSine)
            result = AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &format, sizeof(format));
        if (result == noErr)
            result = AudioUnitSetProperty(unit, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0,
                                           &maximumFrames, sizeof(maximumFrames));
        if (result == noErr && kind != MXOriginalSine) {
            const AURenderCallbackStruct callback = {input, &host->inputs[kind]};
            result = AudioUnitSetProperty(unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0,
                                           &callback, sizeof(callback));
        }
        if (result == noErr) result = AudioUnitInitialize(unit);
    }
    if (result != noErr) { closeUnits(*host); delete host; host = nullptr; }
    if (error) *error = result;
    return host;
}

extern "C" OSStatus MXAUHostDestroy(MXAUHost* host)
{
    if (!host) return kAudio_ParamError;
    const OSStatus result = closeUnits(*host);
    delete host;
    return result;
}

extern "C" AudioUnit MXAUHostUnit(MXAUHost* host, MXOriginalKind kind)
{
    return host && validKind(kind) ? host->units[kind] : nullptr;
}

extern "C" OSStatus MXAUHostSet(MXAUHost* host, MXOriginalKind kind, uint32_t parameter, float value)
{
    const AudioUnit unit = MXAUHostUnit(host, kind);
    return unit ? AudioUnitSetParameter(unit, parameter, kAudioUnitScope_Global, 0, value, 0) : kAudio_ParamError;
}

extern "C" OSStatus MXAUHostSchedule(MXAUHost* host, MXOriginalKind kind, uint32_t parameter, float value, uint32_t offset)
{
    const AudioUnit unit = MXAUHostUnit(host, kind);
    if (!unit) return kAudio_ParamError;
    AudioUnitParameterEvent event{};
    event.scope = kAudioUnitScope_Global; event.element = 0; event.parameter = parameter;
    event.eventType = kParameterEvent_Immediate;
    event.eventValues.immediate.bufferOffset = offset; event.eventValues.immediate.value = value;
    return AudioUnitScheduleParameters(unit, &event, 1);
}

extern "C" OSStatus MXAUHostMIDI(MXAUHost* host, uint32_t status, uint32_t note, uint32_t velocity, uint32_t offset)
{
    return host ? MusicDeviceMIDIEvent(host->units[MXOriginalSine], status, note, velocity, offset) : kAudio_ParamError;
}

extern "C" OSStatus MXAUHostReset(MXAUHost* host)
{
    if (!host) return kAudio_ParamError;
    for (auto unit : host->units) {
        const OSStatus result = AudioUnitReset(unit, kAudioUnitScope_Global, 0);
        if (result != noErr) return result;
    }
    return noErr;
}

extern "C" OSStatus MXAUHostRender(MXAUHost* host, MXOriginalKind kind, const float* stereoInput,
                                   float* stereoOutput, uint32_t frames, uint64_t sampleTime)
{
    const AudioUnit unit = MXAUHostUnit(host, kind);
    if (!unit || (frames && (!stereoOutput || (kind != MXOriginalSine && !stereoInput)))
        || sampleTime > UINT64_C(9007199254740992)) return kAudio_ParamError;
    if (frames > host->maximumFrames) return kAudioUnitErr_TooManyFramesToProcess;
    AudioTimeStamp stamp{}; stamp.mSampleTime = static_cast<Float64>(sampleTime); stamp.mFlags = kAudioTimeStampSampleTimeValid;
    AudioBufferList output{}; output.mNumberBuffers = 1;
    output.mBuffers[0] = {2, frames * 8, stereoOutput};
    host->inputs[kind] = {stereoInput, frames};
    AudioUnitRenderActionFlags flags = 0;
    const OSStatus result = AudioUnitRender(unit, &flags, &stamp, 0, frames, &output);
    host->inputs[kind] = {};
    if (result != noErr) return result;
    return output.mNumberBuffers == 1 && output.mBuffers[0].mNumberChannels == 2
        && output.mBuffers[0].mData == stereoOutput && output.mBuffers[0].mDataByteSize == frames * 8
        ? noErr : kAudio_ParamError;
}

extern "C" OSStatus MXAUHostRenderChain(MXAUHost* host, float* stereoOutput, uint32_t frames, uint64_t sampleTime)
{
    if (!host || (frames && !stereoOutput)) return kAudio_ParamError;
    if (frames > host->maximumFrames) return kAudioUnitErr_TooManyFramesToProcess;
    OSStatus result = MXAUHostRender(host, MXOriginalSine, nullptr, host->a.data(), frames, sampleTime);
    float* source = host->a.data(); float* destination = host->b.data();
    for (unsigned kind = 1; kind < MXOriginalCount && result == noErr; ++kind) {
        result = MXAUHostRender(host, static_cast<MXOriginalKind>(kind), source, destination, frames, sampleTime);
        std::swap(source, destination);
    }
    if (result == noErr && frames) std::memcpy(stereoOutput, source, size_t(frames) * 8);
    return result;
}
