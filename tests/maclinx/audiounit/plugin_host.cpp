#include "OriginalAUHost.h"
#include "PCMFile.h"
#include <AudioToolbox/AudioUnitProperties.h>
#include <CoreAudio/AudioHardware.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {
unsigned checks = 0;
void check(bool condition, const char* reason) {
    ++checks;
    if (!condition) throw std::runtime_error(reason);
}
void must(OSStatus status, const char* operation) {
    ++checks;
    if (status != noErr) {
        std::fprintf(stderr, "API failure: %s status=%d\n", operation, int(status));
        throw std::runtime_error(operation);
    }
}
void near(float actual, double expected) {
    check(std::isfinite(actual) && std::fabs(double(actual) - expected) < 2e-6, "PCM numerical mismatch");
}

void lifecycleAndProperties(MXAUHost* host)
{
    AudioComponent components[MXOriginalCount]{};
    must(MXAURegisterOriginals(components), "register originals");
    for (unsigned index = 0; index < MXOriginalCount; ++index) {
        const auto kind = static_cast<MXOriginalKind>(index);
        const AudioUnit unit = MXAUHostUnit(host, kind);
        check(unit != nullptr, "missing instance");
        check(AudioComponentInstanceGetComponent(unit) == components[index], "instance component identity");
        AudioComponentDescription expected{}, actual{};
        must(MXAUOriginalDescription(kind, &expected), "original description");
        must(AudioComponentGetDescription(components[index], &actual), "registered description");
        check(actual.componentType == expected.componentType && actual.componentSubType == expected.componentSubType
            && actual.componentManufacturer == expected.componentManufacturer, "component description mismatch");
        check(AudioComponentInstanceCanDo(unit, kAudioUnitRenderSelect), "render selector absent");
        check(bool(AudioComponentInstanceCanDo(unit, kMusicDeviceMIDIEventSelect)) == (kind == MXOriginalSine), "MIDI selector classification");
        check(!AudioComponentInstanceCanDo(unit, 0x7fff), "unknown selector reported supported");
        UInt32 bytes = 0; Boolean writable = false;
        must(AudioUnitGetPropertyInfo(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0, &bytes, &writable), "format property info");
        check(bytes == sizeof(AudioStreamBasicDescription) && writable, "format shape");
        AudioStreamBasicDescription format{};
        must(AudioUnitGetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0, &format, &bytes), "get output format");
        check(format.mChannelsPerFrame == 2 && format.mBytesPerFrame == 8 && format.mSampleRate == 48000, "configured stereo format");
        bytes = sizeof(UInt32); UInt32 count = 99;
        must(AudioUnitGetProperty(unit, kAudioUnitProperty_ElementCount, kAudioUnitScope_Input, 0, &count, &bytes), "input element count");
        check(count == (kind == MXOriginalSine ? 0u : 1u), "input bus count");
        check(AudioUnitSetProperty(unit, kAudioUnitProperty_ElementCount, kAudioUnitScope_Input, 0, &count, sizeof(count))
            == kAudioUnitErr_PropertyNotWritable, "readonly element count");
        count = 128;
        check(AudioUnitSetProperty(unit, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0, &count, sizeof(count))
            == kAudioUnitErr_Initialized, "live format change must fail");
        bytes = sizeof(AudioUnitParameterInfo); AudioUnitParameterInfo info{};
        must(AudioUnitGetProperty(unit, kAudioUnitProperty_ParameterInfo, kAudioUnitScope_Global, 0, &info, &bytes), "parameter info");
        check(info.name[0] != 0 && std::isfinite(info.minValue) && info.maxValue >= info.minValue, "parameter metadata");
    }

    const AudioUnit gain = MXAUHostUnit(host, MXOriginalGain);
    must(AudioUnitUninitialize(gain), "uninitialize");
    float input[8]{}, output[8]{};
    check(MXAUHostRender(host, MXOriginalGain, input, output, 4, 0) == kAudioUnitErr_Uninitialized, "render while uninitialized");
    must(MXAUHostSet(host, MXOriginalGain, 0, 0.5f), "parameter before initialize");
    AudioStreamBasicDescription bad{}; UInt32 bytes = sizeof(bad);
    must(AudioUnitGetProperty(gain, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0, &bad, &bytes), "format before invalid set");
    bad.mChannelsPerFrame = 1;
    check(AudioUnitSetProperty(gain, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0, &bad, sizeof(bad))
        == kAudioUnitErr_FormatNotSupported, "mono format accepted");
    must(AudioUnitInitialize(gain), "reinitialize");
    Float32 value = 0;
    must(AudioUnitGetParameter(gain, 0, kAudioUnitScope_Global, 0, &value), "parameter after reinitialize");
    near(value, 0.5);
    check(AudioUnitSetParameter(gain, 0, kAudioUnitScope_Global, 0, 1, 1) != noErr, "SetParameter nonzero offset accepted");
    check(MXAUHostSet(host, MXOriginalGain, 0, std::numeric_limits<float>::quiet_NaN()) != noErr, "NaN parameter accepted");
    check(MXAUHostMIDI(host, 0x90, 128, 100, 0) != noErr, "invalid MIDI note accepted");
    check(MXAUHostMIDI(host, 0x90, 69, 100, 256) != noErr, "MIDI offset outside maximum accepted");
    check(MXAUHostRender(host, MXOriginalGain, input, output, 257, 0) == kAudioUnitErr_TooManyFramesToProcess, "frame bound");

    AudioUnitParameterEvent events[2]{};
    for (auto& event : events) {
        event.scope = kAudioUnitScope_Global; event.parameter = 0; event.eventType = kParameterEvent_Immediate;
        event.eventValues.immediate.bufferOffset = 1;
    }
    events[0].eventValues.immediate.value = 0.25f;
    events[1].eventValues.immediate.value = std::numeric_limits<float>::quiet_NaN();
    check(AudioUnitScheduleParameters(gain, events, 2) != noErr, "invalid schedule batch accepted");
    std::fill(std::begin(input), std::end(input), 1);
    must(MXAUHostRender(host, MXOriginalGain, input, output, 4, 0), "render after rejected schedule");
    for (float sample : output) near(sample, 0.5); // Batch rejection must not schedule its first item.
    events[0].eventType = kParameterEvent_Ramped;
    check(AudioUnitScheduleParameters(gain, events, 1) != noErr, "unsupported ramp accepted");
    must(MXAUHostSchedule(host, MXOriginalGain, 0, 0.25f, 2), "schedule immediate parameter");
    must(MXAUHostRender(host, MXOriginalGain, input, output, 4, 4), "scheduled gain render");
    for (unsigned frame = 0; frame < 4; ++frame) { near(output[frame * 2], frame < 2 ? 0.5 : 0.25); near(output[frame * 2 + 1], frame < 2 ? 0.5 : 0.25); }
    must(MXAUHostSchedule(host, MXOriginalGain, 0, 1, 4), "pending schedule");
    must(AudioUnitReset(gain, kAudioUnitScope_Global, 0), "reset pending schedule");
    must(MXAUHostRender(host, MXOriginalGain, input, output, 4, 0), "render after reset");
    for (float sample : output) near(sample, 0.25);
}

void numericalContracts(MXAUHost* host)
{
    must(MXAUHostReset(host), "reset before vectors");
    const float input[16] = {1, -1, 0.5f, -0.5f};
    float output[16]{};
    must(MXAUHostSet(host, MXOriginalGain, 0, 0.25f), "set gain");
    must(MXAUHostRender(host, MXOriginalGain, input, output, 4, 0), "gain vector");
    for (unsigned i = 0; i < 8; ++i) near(output[i], input[i] * 0.25);
    must(MXAUHostSet(host, MXOriginalPan, 0, -1), "set left pan");
    must(MXAUHostRender(host, MXOriginalPan, input, output, 4, 0), "pan vector");
    for (unsigned i = 0; i < 4; ++i) { near(output[i * 2], input[i * 2]); near(output[i * 2 + 1], 0); }
    must(MXAUHostSet(host, MXOriginalDelay, 0, 2), "set delay frames");
    must(MXAUHostSet(host, MXOriginalDelay, 1, 1), "set delay wet");
    must(MXAUHostSet(host, MXOriginalDelay, 2, 0), "set delay feedback");
    const float impulse[16] = {1, -0.5f};
    must(MXAUHostRender(host, MXOriginalDelay, impulse, output, 8, 0), "delay vector");
    for (unsigned frame = 0; frame < 8; ++frame) { near(output[frame * 2], frame == 2 ? 1 : 0); near(output[frame * 2 + 1], frame == 2 ? -0.5 : 0); }
    must(MXAUHostSet(host, MXOriginalEQ, 0, 0.5f), "set EQ coefficient");
    must(MXAUHostSet(host, MXOriginalEQ, 1, 1), "set EQ low gain");
    must(MXAUHostSet(host, MXOriginalEQ, 2, 0), "set EQ high gain");
    must(MXAUHostRender(host, MXOriginalEQ, impulse, output, 8, 0), "EQ vector");
    for (unsigned frame = 0; frame < 8; ++frame) { near(output[frame * 2], std::ldexp(1.0, -int(frame + 1))); near(output[frame * 2 + 1], std::ldexp(-0.5, -int(frame + 1))); }
    must(MXAUHostSet(host, MXOriginalCompressor, 0, 0.5f), "set threshold");
    must(MXAUHostSet(host, MXOriginalCompressor, 1, 2), "set ratio");
    must(MXAUHostRender(host, MXOriginalCompressor, input, output, 4, 0), "compressor vector");
    near(output[0], 0.75); near(output[1], -0.75); near(output[2], 0.5); near(output[3], -0.5);
    must(MXAUHostSet(host, MXOriginalSine, 1, 1), "set sine amplitude");
    must(MXAUHostMIDI(host, 0x90, 69, 127, 2), "MIDI note on");
    must(MXAUHostSchedule(host, MXOriginalSine, 0, 12000, 2), "sine quarter-cycle frequency");
    must(MXAUHostMIDI(host, 0x80, 69, 0, 6), "MIDI note off");
    must(MXAUHostRender(host, MXOriginalSine, nullptr, output, 8, 0), "instrument MIDI offset vector");
    const double wave[] = {0, 0, 0, 1, 0, -1, 0, 0};
    for (unsigned frame = 0; frame < 8; ++frame) { near(output[frame * 2], wave[frame]); near(output[frame * 2 + 1], wave[frame]); }
    must(MXAUHostReset(host), "reset all histories");
    float zeros[16]{};
    must(MXAUHostRender(host, MXOriginalDelay, zeros, output, 8, 0), "reset clears delay state");
    for (float sample : output) near(sample, 0);
}

std::vector<float> renderFixture(MXAUHost* host)
{
    must(MXAUHostReset(host), "fixture reset");
    must(MXAUHostSet(host, MXOriginalSine, 1, 0.25f), "fixture amplitude");
    must(MXAUHostSet(host, MXOriginalGain, 0, 0.8f), "fixture gain");
    must(MXAUHostSet(host, MXOriginalPan, 0, -0.25f), "fixture pan");
    must(MXAUHostSet(host, MXOriginalDelay, 0, 240), "fixture delay");
    must(MXAUHostSet(host, MXOriginalDelay, 1, 0.2f), "fixture wet");
    must(MXAUHostSet(host, MXOriginalDelay, 2, 0.25f), "fixture feedback");
    must(MXAUHostSet(host, MXOriginalEQ, 0, 0.15f), "fixture tone");
    must(MXAUHostSet(host, MXOriginalEQ, 1, 1.2f), "fixture low gain");
    must(MXAUHostSet(host, MXOriginalEQ, 2, 0.8f), "fixture high gain");
    must(MXAUHostSet(host, MXOriginalCompressor, 0, 0.25f), "fixture threshold");
    must(MXAUHostSet(host, MXOriginalCompressor, 1, 3), "fixture ratio");
    std::vector<float> pcm(48000 * 2);
    for (uint32_t start = 0; start < 48000; start += 256) {
        const uint32_t frames = std::min(256u, 48000 - start);
        if (!start) must(MXAUHostMIDI(host, 0x90, 69, 100, 0), "fixture note on");
        if (start <= 36000 && start + frames > 36000)
            must(MXAUHostMIDI(host, 0x80, 69, 0, 36000 - start), "fixture note off");
        must(MXAUHostRenderChain(host, pcm.data() + start * 2, frames, start), "public AU chain render");
    }
    double peak = 0, sum = 0;
    for (float sample : pcm) { check(std::isfinite(sample), "nonfinite fixture PCM"); peak = std::max(peak, std::fabs(double(sample))); sum += double(sample) * sample; }
    check(peak > 0.01 && peak < 1 && sum > 1, "silent or clipped fixture");
    return pcm;
}

struct Playback {
    std::vector<float> pcm;
    std::atomic<uint32_t> copied{0};
    std::atomic<OSStatus> error{noErr};
    explicit Playback(const std::vector<float>& samples) : pcm(samples) {}
};

OSStatus playCallback(AudioDeviceID, const AudioTimeStamp*, const AudioBufferList*, const AudioTimeStamp*,
                       AudioBufferList* output, const AudioTimeStamp*, void* context)
{
    auto& play = *static_cast<Playback*>(context);
    if (!output || output->mNumberBuffers != 1 || output->mBuffers[0].mNumberChannels != 2
        || !output->mBuffers[0].mData || output->mBuffers[0].mDataByteSize % 8) {
        play.error.store(kAudio_ParamError); return noErr;
    }
    auto& buffer = output->mBuffers[0];
    const uint32_t before = play.copied.load(std::memory_order_relaxed);
    const uint32_t total = static_cast<uint32_t>(play.pcm.size() / 2);
    const uint32_t count = std::min(buffer.mDataByteSize / 8, total - before);
    std::memset(buffer.mData, 0, buffer.mDataByteSize);
    if (count) std::memcpy(buffer.mData, play.pcm.data() + before * 2, size_t(count) * 8);
    play.copied.store(before + count, std::memory_order_release);
    return noErr;
}

OSStatus playPCM(const std::vector<float>& pcm)
{
    AudioObjectPropertyAddress address = {kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal, 0};
    AudioDeviceID device = kAudioObjectUnknown; UInt32 bytes = sizeof(device);
    OSStatus result = AudioObjectGetPropertyData(kAudioObjectSystemObject, &address, 0, nullptr, &bytes, &device);
    if (result != noErr) return result;
    if (bytes != sizeof(device) || device == kAudioObjectUnknown) return kAudioHardwareBadDeviceError;
    address = {kAudioDevicePropertyStreamFormat, kAudioObjectPropertyScopeOutput, 0};
    AudioStreamBasicDescription format{}; bytes = sizeof(format);
    result = AudioObjectGetPropertyData(device, &address, 0, nullptr, &bytes, &format);
    if (result != noErr) return result;
    if (bytes != sizeof(format) || format.mFormatID != kAudioFormatLinearPCM || format.mSampleRate != 48000
        || !(format.mFormatFlags & kAudioFormatFlagIsFloat) || (format.mFormatFlags & kAudioFormatFlagIsNonInterleaved)
        || (format.mFormatFlags & kAudioFormatFlagIsBigEndian) != kAudioFormatFlagsNativeEndian
        || format.mChannelsPerFrame != 2 || format.mBitsPerChannel != 32 || format.mBytesPerFrame != 8
        || format.mFramesPerPacket != 1 || format.mBytesPerPacket != 8) return kAudioDeviceUnsupportedFormatError;
    auto context = std::make_unique<Playback>(pcm);
    AudioDeviceIOProcID procedure = nullptr;
    result = AudioDeviceCreateIOProcID(device, playCallback, context.get(), &procedure);
    if (result != noErr) return result;
    if (!procedure) return kAudioHardwareBadStreamError;
    result = AudioDeviceStart(device, procedure);
    const bool started = result == noErr;
    if (started) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (context->copied.load(std::memory_order_acquire) < pcm.size() / 2 && context->error.load() == noErr
            && std::chrono::steady_clock::now() < deadline) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        if (context->error.load() != noErr) result = context->error.load();
        else if (context->copied.load() != pcm.size() / 2) result = kAudioHardwareNotRunningError;
    }
    const OSStatus stopped = started ? AudioDeviceStop(device, procedure) : noErr;
    const OSStatus disposed = AudioDeviceDestroyIOProcID(device, procedure);
    if (stopped != noErr || disposed != noErr) {
        // An unsuccessful stop cannot justify freeing live callback storage.
        // This bounded command retains it until process exit and reports failure.
        context.release();
        return stopped != noErr ? stopped : disposed;
    }
    return result;
}
}

int main(int argc, char** argv)
{
    const char* output = "maclinx-au-originals.f32le";
    bool play = false;
    for (int index = 1; index < argc; ++index) {
        if (std::strcmp(argv[index], "--play") == 0) play = true;
        else if (std::strcmp(argv[index], "--output") == 0 && index + 1 < argc) output = argv[++index];
        else { std::fprintf(stderr, "usage: original-au-host [--output file.f32le] [--play]\n"); return 2; }
    }
    MXAUHost* host = nullptr;
    try {
        OSStatus status = noErr;
        host = MXAUHostCreate(48000, 256, &status);
        must(status, "create public AU host"); check(host != nullptr, "successful create returned null");
        lifecycleAndProperties(host); numericalContracts(host);
        const auto pcm = renderFixture(host);
        check(MXWriteOriginalPCM(output, pcm.data(), 48000), "offline PCM write failed");
        const OSStatus disposed = MXAUHostDestroy(host); host = nullptr;
        must(disposed, "uninitialize/dispose all originals");
        if (play) must(playPCM(pcm), "optional CoreAudio HAL submission");
        std::printf("PASS original-au-host checks=%u scope=public-au-api-execution\n", checks);
        std::printf("PCM format=f32le channels=2 rate=48000 frames=48000 hal_requested=%u callback_frames_filled=%u\n",
            play ? 1u : 0u, play ? 48000u : 0u);
        return 0;
    } catch (const std::exception& error) {
        if (host) MXAUHostDestroy(host);
        std::fprintf(stderr, "FAIL original-au-host: %s\n", error.what());
        return 1;
    }
}
