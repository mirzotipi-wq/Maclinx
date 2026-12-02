/* SPDX-License-Identifier: GPL-3.0-or-later.
 * Original public-framework integration probe. Compile/link do not execute it.
 */
#include "StudioAudio.h"
#include "StudioMix.h"
#include <AudioToolbox/ExtendedAudioFile.h>
#include <CoreFoundation/CFURL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <string>
#include <vector>
#include <unistd.h>

static unsigned checks, failures;
static const uint64_t renderFrames = 1025;
static const double sampleRate = 48000;
static void check(bool condition, const char *label)
{
    ++checks;
    if (!condition && ++failures <= 20) std::fprintf(stderr, "FAIL %s\n", label);
}
static bool ok(OSStatus status, const char *label)
{
    check(status == 0, label);
    if (status) std::fprintf(stderr, "  OSStatus=%d\n", int(status));
    return status == 0;
}
static bool renderCopy(MXStudioAudio *engine, uint64_t frames, std::vector<float> &copy)
{
    if (!ok(MXStudioAudioRender(engine, frames), "engine.render")) return false;
    const float *samples = nullptr; uint64_t count = 0;
    if (!ok(MXStudioAudioGetRenderedPCM(engine, &samples, &count), "engine.rendered_pcm")) return false;
    check(samples && count == frames, "engine.rendered_geometry");
    if (!samples || count != frames) return false;
    copy.assign(samples, samples + size_t(count) * 2);
    return true;
}

static bool exportedSamples(const char *path, const std::vector<float> &expected)
{
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(kCFAllocatorDefault,
        reinterpret_cast<const UInt8 *>(path), CFIndex(std::strlen(path)), false);
    check(url != nullptr, "export.url");
    if (!url) return false;
    ExtAudioFileRef file = nullptr;
    const OSStatus opened = ExtAudioFileOpenURL(url, &file); CFRelease(url);
    if (!ok(opened, "export.public_reopen")) return false;
    check(file != nullptr, "export.file_instance");
    if (!file) return false;
    bool valid = true;
    AudioStreamBasicDescription format = {}; UInt32 size = sizeof(format);
    valid = ok(ExtAudioFileGetProperty(file, kExtAudioFileProperty_FileDataFormat, &size, &format),
               "export.file_format") && valid;
    check(size == sizeof(format) && format.mSampleRate == sampleRate &&
          format.mFormatID == kAudioFormatLinearPCM && format.mChannelsPerFrame == 2 &&
          format.mBitsPerChannel == 32 && format.mBytesPerFrame == 8 &&
          format.mFramesPerPacket == 1 && (format.mFormatFlags & kAudioFormatFlagIsFloat),
          "export.float_stereo_geometry");
    SInt64 length = -1; size = sizeof(length);
    valid = ok(ExtAudioFileGetProperty(file, kExtAudioFileProperty_FileLengthFrames, &size, &length),
               "export.file_length") && valid;
    check(size == sizeof(length) && length == SInt64(expected.size() / 2), "export.frame_count");
    AudioStreamBasicDescription client = {};
    client.mSampleRate = sampleRate; client.mFormatID = kAudioFormatLinearPCM;
    client.mFormatFlags = kAudioFormatFlagsNativeFloatPacked;
    client.mBytesPerPacket = client.mBytesPerFrame = 8; client.mFramesPerPacket = 1;
    client.mChannelsPerFrame = 2; client.mBitsPerChannel = 32;
    valid = ok(ExtAudioFileSetProperty(file, kExtAudioFileProperty_ClientDataFormat,
                                     sizeof(client), &client), "export.client_format") && valid;
    std::vector<float> data(expected.size() + 2, 12345.5f);
    size_t consumed = 0;
    while (valid && consumed < expected.size() / 2) {
        const UInt32 requested = UInt32(std::min(size_t(257), expected.size() / 2 - consumed));
        UInt32 count = requested; AudioBufferList buffers = {};
        buffers.mNumberBuffers = 1; buffers.mBuffers[0].mNumberChannels = 2;
        buffers.mBuffers[0].mDataByteSize = requested * 8;
        buffers.mBuffers[0].mData = data.data() + 1 + consumed * 2;
        valid = ok(ExtAudioFileRead(file, &count, &buffers), "export.public_read");
        const bool geometry = count > 0 && count <= requested && buffers.mNumberBuffers == 1 &&
            buffers.mBuffers[0].mNumberChannels == 2 && buffers.mBuffers[0].mDataByteSize == count * 8 &&
            buffers.mBuffers[0].mData == data.data() + 1 + consumed * 2;
        check(geometry, "export.read_geometry"); valid = valid && geometry;
        if (valid) consumed += count;
    }
    if (valid) {
        float tail[2] = {12345.5f, 12345.5f}; UInt32 count = 1;
        AudioBufferList buffers = {}; buffers.mNumberBuffers = 1;
        buffers.mBuffers[0] = {2, sizeof(tail), tail};
        valid = ok(ExtAudioFileRead(file, &count, &buffers), "export.eof_read");
        check(count == 0 && tail[0] == 12345.5f && tail[1] == 12345.5f, "export.eof_and_canary");
    }
    check(data.front() == 12345.5f && data.back() == 12345.5f, "export.read_guards");
    if (valid) for (size_t i = 0; i < expected.size(); ++i)
        check(std::isfinite(data[i + 1]) && data[i + 1] == expected[i], "export.sample_exact");
    return ok(ExtAudioFileDispose(file), "export.dispose") && valid;
}

static void invalidConfigurations()
{
    const MXStudioAudioConfig cases[] = {{NAN, 2, 4096}, {7999, 2, 4096}, {192001, 2, 4096},
        {48000.5, 2, 4096}, {sampleRate, 0, 4096}, {sampleRate, 9, 4096},
        {sampleRate, 2, 0}, {sampleRate, 2, UINT64_MAX}};
    for (const auto &config : cases) {
        MXStudioAudio *engine = nullptr;
        check(MXStudioAudioCreate(&config, &engine) != 0, "create.invalid_config");
        if (engine) ok(MXStudioAudioDestroy(engine), "create.unexpected_instance_cleanup");
    }
    MXStudioAudio *engine = nullptr;
    check(MXStudioAudioCreate(nullptr, &engine) != 0, "create.null_config");
    if (engine) ok(MXStudioAudioDestroy(engine), "create.null_config_cleanup");
}

static bool offline(MXStudioAudio *engine, const char *wavPath, const char *missingPath)
{
    MXStudioAudioTrack tracks[] = {{440, 0.5, -0.5, false}, {880, 0.25, 0.5, false}};
    for (unsigned i = 0; i < 2; ++i)
        if (!ok(MXStudioAudioSetTrack(engine, i, &tracks[i]), "engine.set_track")) return false;
    std::vector<float> reference;
    if (!renderCopy(engine, renderFrames, reference)) return false;
    const long double pi = std::acos(-1.0L), high = std::sqrt(2 + std::sqrt(2.0L)) / 2,
                      low = std::sqrt(2 - std::sqrt(2.0L)) / 2;
    long double squares[2] = {}, peaks[2] = {};
    for (size_t frame = 0; frame < renderFrames; ++frame) {
        const long double first = std::sin(2 * pi * 440 * frame / sampleRate) * 0.25L;
        const long double second = std::sin(2 * pi * 880 * frame / sampleRate) * 0.25L;
        const long double values[] = {first * 0.5L * high + second * 0.25L * low,
                                      first * 0.5L * low + second * 0.25L * high};
        for (unsigned channel = 0; channel < 2; ++channel) {
            const long double value = reference[frame * 2 + channel];
            check(std::isfinite(value) && std::fabs(value - values[channel]) < 1e-5L,
                  "render.independent_sine_pan_oracle");
            squares[channel] += value * value;
            peaks[channel] = std::max(peaks[channel], std::fabs(value));
        }
    }
    MXStudioAudioSnapshot snapshot = {};
    if (!ok(MXStudioAudioGetSnapshot(engine, &snapshot), "engine.snapshot")) return false;
    check(snapshot.configurationReady && snapshot.renderMatchesConfiguration &&
          snapshot.renderedRevision == snapshot.configurationRevision &&
          snapshot.renderedFrames == renderFrames, "render.current_revision");
    for (unsigned channel = 0; channel < 2; ++channel) {
        check(std::fabs(snapshot.renderRMS[channel] - std::sqrt(squares[channel] / renderFrames)) < 1e-12L,
              "render.snapshot_rms");
        check(snapshot.renderPeak[channel] == peaks[channel], "render.snapshot_peak");
    }
    const uint64_t revision = snapshot.configurationRevision;
    MXStudioAudioTrack invalid = tracks[0]; invalid.gain = NAN;
    check(MXStudioAudioSetTrack(engine, 0, &invalid) != 0, "mutation.rejects_nonfinite");
    check(MXStudioAudioSetTrack(engine, UINT32_MAX, &tracks[0]) != 0, "mutation.rejects_index");
    check(MXStudioAudioRender(engine, UINT64_MAX) != 0, "render.rejects_huge_count");
    check(MXStudioAudioRender(engine, 0) != 0, "render.rejects_zero_count");
    const float *samples = nullptr; uint64_t count = 0;
    if (!ok(MXStudioAudioGetRenderedPCM(engine, &samples, &count), "render.after_invalid")) return false;
    check(samples && count == renderFrames &&
          std::memcmp(samples, reference.data(), reference.size() * sizeof(float)) == 0,
          "mutation.preserves_render");
    ok(MXStudioAudioGetSnapshot(engine, &snapshot), "snapshot.after_invalid");
    check(snapshot.configurationRevision == revision && snapshot.renderMatchesConfiguration,
          "mutation.preserves_revision");
    if (!ok(MXStudioAudioExportWAV(engine, wavPath), "export.engine_wav")) return false;
    exportedSamples(wavPath, reference);
    std::vector<float> repeated;
    if (!renderCopy(engine, renderFrames, repeated)) return false;
    check(repeated == reference, "render.fresh_unit_reset_reproducible");
    tracks[1].mute = true;
    if (!ok(MXStudioAudioSetTrack(engine, 1, &tracks[1]), "mutation.mute")) return false;
    ok(MXStudioAudioGetSnapshot(engine, &snapshot), "snapshot.changed");
    check(!snapshot.renderMatchesConfiguration && snapshot.configurationRevision != revision,
          "mutation.marks_render_stale");
    if (!renderCopy(engine, renderFrames, repeated)) return false;
    for (size_t frame = 0; frame < renderFrames; ++frame) {
        const long double value = std::sin(2 * pi * 440 * frame / sampleRate) * 0.125L;
        check(std::isfinite(repeated[frame * 2]) && std::isfinite(repeated[frame * 2 + 1]) &&
              std::fabs(repeated[frame * 2] - value * high) < 1e-5L &&
              std::fabs(repeated[frame * 2 + 1] - value * low) < 1e-5L, "mutation.mute_output");
    }
    check(MXStudioAudioLoadFile(engine, 0, missingPath) != 0, "media.missing_rejected");
    check(MXStudioAudioRender(engine, renderFrames) != 0, "media.missing_blocks_tone_fallback");
    if (!ok(MXStudioAudioClearFile(engine, 0), "media.clear_recovers")) return false;
    if (!renderCopy(engine, renderFrames, repeated)) return false;
    if (!ok(MXStudioAudioLoadFile(engine, 0, wavPath), "media.public_load_export")) return false;
    tracks[0].gain = 1; tracks[0].pan = 0;
    if (!ok(MXStudioAudioSetTrack(engine, 0, &tracks[0]), "media.set_unity_track")) return false;
    if (!renderCopy(engine, renderFrames + 17, repeated)) return false;
    const long double center = std::sqrt(0.5L);
    for (size_t i = 0; i < reference.size(); ++i)
        check(std::isfinite(repeated[i]) && std::fabs(repeated[i] - reference[i] * center) < 1e-6L,
              "media.loaded_samples_mix_once");
    for (size_t i = reference.size(); i < repeated.size(); ++i)
        check(repeated[i] == 0, "media.eof_pads_requested_interval");
    return true;
}

static void headroom(const char *path)
{
    MXStudioAudio *engine = nullptr;
    const MXStudioAudioConfig config = {sampleRate, 8, 257};
    if (!ok(MXStudioAudioCreate(&config, &engine), "headroom.create") || !engine) {
        check(false, "headroom.instance"); return;
    }
    bool ready = true;
    const MXStudioAudioTrack track = {440, 2, -1, false};
    for (unsigned i = 0; i < 8; ++i)
        ready = ok(MXStudioAudioSetTrack(engine, i, &track), "headroom.track") && ready;
    std::vector<float> samples;
    if (ready && renderCopy(engine, 257, samples)) {
        const long double pi = std::acos(-1.0L);
        double peak = 0;
        for (size_t frame = 0; frame < 257; ++frame) {
            const long double expected = 4 * std::sin(2 * pi * 440 * frame / sampleRate);
            check(std::isfinite(samples[frame * 2]) &&
                  std::fabs(samples[frame * 2] - expected) < 1e-5L &&
                  samples[frame * 2 + 1] == 0, "headroom.finite_unclipped_mix");
            peak = std::max(peak, std::fabs(double(samples[frame * 2])));
        }
        check(peak > 3.9, "headroom.exceeds_two");
        if (ok(MXStudioAudioExportWAV(engine, path), "headroom.float_export"))
            exportedSamples(path, samples);
    }
    ok(MXStudioAudioDestroy(engine), "headroom.destroy");
}

static int playback(MXStudioAudio *engine, uint64_t *copied, OSStatus *startStatus)
{
    /* Exceed the engine's three 1024-frame primed buffers: observed progress
     * must include a later public queue callback, not just control-thread fill.
     */
    if (!ok(MXStudioAudioRender(engine, 4096), "playback.render_beyond_priming")) return 1;
    const OSStatus started = MXStudioAudioStartPlayback(engine);
    *startStatus = started;
    if (started) {
        std::fprintf(stderr, "PLAYBACK start_failed OSStatus=%d\n", int(started));
        return 3;
    }
    bool complete = false;
    for (unsigned attempt = 0; attempt < 300; ++attempt) {
        MXStudioAudioSnapshot snapshot = {};
        if (!ok(MXStudioAudioGetSnapshot(engine, &snapshot), "playback.snapshot")) break;
        *copied = snapshot.playbackFramesCopied;
        if (snapshot.renderedFrames && *copied >= snapshot.renderedFrames) { complete = true; break; }
        usleep(10000);
    }
    check(complete, "playback.bounded_callback_copy_progress");
    const bool stopped = ok(MXStudioAudioStopPlayback(engine), "playback.stop");
    /* Copy progress is not device drain, acoustic output or latency evidence. */
    return complete && stopped ? 0 : 1;
}

static bool drainMIDI(MXStudioAudio *engine, uint64_t target)
{
    for (unsigned attempt = 0; attempt < 200; ++attempt) {
        MXStudioAudioSnapshot snapshot = {};
        if (!ok(MXStudioAudioGetSnapshot(engine, &snapshot), "midi.snapshot")) return false;
        /* Receipt is published after enqueue. Drain after observing it, so a
         * callback between an earlier drain and this query is included.
         */
        if (!ok(MXStudioAudioProcessMIDI(engine), "midi.process_control_queue")) return false;
        if (snapshot.midiReceived >= target) return true;
        usleep(10000);
    }
    check(false, "midi.bounded_receive_deadline"); return false;
}

static int midi(MXStudioAudio *engine)
{
    MXStudioAudioSnapshot snapshot = {};
    if (!ok(MXStudioAudioGetSnapshot(engine, &snapshot), "midi.initial_snapshot")) return 1;
    if (!snapshot.midiReady) {
        std::fprintf(stderr, "MIDI unavailable OSStatus=%d\n", int(snapshot.midiStatus)); return 3;
    }
    if (!ok(MXStudioAudioClearFile(engine, 0), "midi.clear_track_file")) return 1;
    const MXStudioAudioTrack track = {440, 1, 0, false};
    if (!ok(MXStudioAudioSetTrack(engine, 0, &track), "midi.track")) return 1;
    if (!ok(MXStudioAudioInjectMIDI(engine, 0x90, 69, 127), "midi.inject_note_on") ||
        !drainMIDI(engine, snapshot.midiReceived + 1)) return 1;
    std::vector<float> samples;
    if (!renderCopy(engine, renderFrames, samples)) return 1;
    const long double pi = std::acos(-1.0L);
    for (size_t frame = 0; frame < renderFrames; ++frame) {
        const long double expected = std::sin(2 * pi * 440 * frame / sampleRate) * 0.25L * std::sqrt(0.5L);
        check(std::isfinite(samples[frame * 2]) && std::isfinite(samples[frame * 2 + 1]) &&
              std::fabs(samples[frame * 2] - expected) < 1e-5L &&
              std::fabs(samples[frame * 2 + 1] - expected) < 1e-5L, "midi.next_render_note_on");
    }
    if (!ok(MXStudioAudioGetSnapshot(engine, &snapshot), "midi.before_note_off")) return 1;
    if (!ok(MXStudioAudioInjectMIDI(engine, 0x80, 69, 0), "midi.inject_note_off") ||
        !drainMIDI(engine, snapshot.midiReceived + 1)) return 1;
    if (!renderCopy(engine, renderFrames, samples)) return 1;
    for (float sample : samples) check(sample == 0, "midi.next_render_note_off_silence");
    return 0;
}

int main(int argc, char **argv)
{
    const char *requestedPath = nullptr; bool requestPlay = false, requestMIDI = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--play") == 0) requestPlay = true;
        else if (std::strcmp(argv[i], "--midi") == 0) requestMIDI = true;
        else if (std::strcmp(argv[i], "--wav") == 0 && i + 1 < argc) requestedPath = argv[++i];
        else {
            std::fprintf(stderr, "usage: %s [--wav FILE] [--play] [--midi]\n", argv[0]); return 2;
        }
    }
    char directory[] = "/tmp/maclinx-studio-integration-XXXXXX";
    if (!mkdtemp(directory)) { std::perror("mkdtemp"); return 1; }
    const std::string temporaryPath = std::string(directory) + "/render.wav";
    const std::string missingPath = std::string(directory) + "/missing.wav";
    const std::string headroomPath = std::string(directory) + "/headroom.wav";
    const char *wavPath = requestedPath ? requestedPath : temporaryPath.c_str();
    MXStudioAudio *engine = nullptr;
    int playResult = -1, midiResult = -1; uint64_t copied = 0; OSStatus playStatus = 0;
    try {
        invalidConfigurations();
        const MXStudioAudioConfig config = {sampleRate, 2, 4096};
        if (ok(MXStudioAudioCreate(&config, &engine), "engine.create") && engine) {
            const bool ready = offline(engine, wavPath, missingPath.c_str());
            if (ready && !failures) headroom(headroomPath.c_str());
            if (ready && !failures && requestPlay) playResult = playback(engine, &copied, &playStatus);
            if (ready && !failures && requestMIDI) midiResult = midi(engine);
        } else check(false, "engine.instance");
    } catch (const std::exception &error) {
        std::fprintf(stderr, "%s\n", error.what()); check(false, "unexpected_exception");
    }
    if (engine) ok(MXStudioAudioDestroy(engine), "engine.destroy");
    if (!requestedPath) unlink(temporaryPath.c_str());
    unlink(headroomPath.c_str());
    check(rmdir(directory) == 0, "temporary_directory_cleanup");
    const bool blocked = playResult == 3 || midiResult == 3;
    const auto state = [](bool requested, int result, const char *blockedState) {
        return !requested ? "not_requested" : result == -1 ? "not_run" :
               result == 3 ? blockedState : result ? "failed" : "passed";
    };
    std::printf("{\"schema\":\"maclinx.studio.integration.runtime.v1\",\"stage\":\"runtime\","
                "\"result\":\"%s\",\"checks\":%u,\"failures\":%u,"
                "\"playback\":\"%s\",\"playback_start_status\":%d,\"midi\":\"%s\","
                "\"callback_frames_copied\":%llu,"
                "\"capture\":\"not_requested\",\"physical_output_verified\":false}\n",
                failures ? "failed" : blocked ? "blocked" : "passed", checks, failures,
                state(requestPlay, playResult, "start_failed"), int(playStatus),
                state(requestMIDI, midiResult, "unavailable"), static_cast<unsigned long long>(copied));
    return failures ? 1 : blocked ? 3 : 0;
}
