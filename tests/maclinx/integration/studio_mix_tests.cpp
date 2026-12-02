/* SPDX-License-Identifier: GPL-3.0-or-later. Original independent application tests. */
#include "StudioMix.h"
#include "../audiounit/OriginalDSP.h"
#include "../audiounit/PCMFile.h"
#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <vector>
#include <unistd.h>

static unsigned long checks, failures;
static const float guard = 12345.5f;
static void check(bool condition, const char *label)
{
    ++checks;
    if (!condition && ++failures <= 20) std::fprintf(stderr, "FAIL %s\n", label);
}
static void nearValue(double actual, long double expected, long double tolerance,
                      const char *label)
{
    check(std::isfinite(actual) && std::isfinite(expected) &&
          std::fabs(static_cast<long double>(actual) - expected) <= tolerance, label);
}

static void handCases()
{
    const float a[] = {1, 2, -1, 3}, b[] = {4, -2, 2, -4};
    MXStudioMixInput inputs[] = {{a, 1, -1, 0}, {b, 0.5f, 1, 0}};
    float output[6] = {guard, guard, guard, guard, guard, guard};
    check(MXStudioMixStereo(inputs, 2, 2, output + 1) == MXStudioMixSuccess, "hand stereo mix");
    const float expected[] = {1, -1, -1, -2};
    for (unsigned i = 0; i < 4; ++i) nearValue(output[i + 1], expected[i], 1e-6L, "hand values");
    check(output[0] == guard && output[5] == guard, "mix guards");
    inputs[1].muted = 1; inputs[1].samples = nullptr;
    check(MXStudioMixStereo(inputs, 2, 2, output + 1) == MXStudioMixSuccess, "null muted source");
    const float muted[] = {1, 0, -1, 0};
    for (unsigned i = 0; i < 4; ++i) nearValue(output[i + 1], muted[i], 1e-6L, "muted values");
    const float ones[] = {1, 1}, pans[] = {-1, -0.5f, 0, 0.5f, 1};
    const long double root2 = std::sqrt(2.0L);
    const long double weights[] = {1, std::sqrt(2 + root2) / 2, root2 / 2,
                                   std::sqrt(2 - root2) / 2, 0};
    for (unsigned i = 0; i < 5; ++i) {
        MXStudioMixInput input = {ones, 1, pans[i], 0}; float mixed[2];
        check(MXStudioMixStereo(&input, 1, 1, mixed) == MXStudioMixSuccess, "pan mix");
        nearValue(mixed[0], weights[i], 8e-8L, "pan radical left oracle");
        nearValue(mixed[1], weights[4 - i], 8e-8L, "pan radical right oracle");
        nearValue(double(mixed[0]) * mixed[0] + double(mixed[1]) * mixed[1], 1, 2e-7L,
                  "constant-power identity");
    }
    std::array<MXStudioMixInput, MXStudioMixMaximumTracks> many;
    for (auto &input : many) input = {ones, 2, -1, 0};
    float summed[2];
    check(MXStudioMixStereo(many.data(), many.size(), 1, summed) == MXStudioMixSuccess,
          "maximum track count");
    check(summed[0] == 128 && summed[1] == 0, "sum is not clipped");
    check(MXStudioMixStereo(nullptr, 0, 3, output) == MXStudioMixSuccess, "zero input mix");
    for (float value : output) check(value == 0, "zero inputs are silence");
    check(MXStudioMixStereo(nullptr, 0, 0, nullptr) == MXStudioMixSuccess, "empty mix");
    const float metered[] = {3, 4, 0, -4, -3, 0}; MXStudioMeter meter;
    check(MXStudioMeasureStereo(metered, 3, &meter) == MXStudioMixSuccess, "hand meter");
    nearValue(meter.rms[0], std::sqrt(6.0L), 1e-15L, "left RMS independent");
    nearValue(meter.rms[1], std::sqrt(32.0L / 3), 1e-15L, "right RMS independent");
    check(meter.peak[0] == 3 && meter.peak[1] == 4, "hand peak");
    check(MXStudioMeasureStereo(nullptr, 0, &meter) == MXStudioMixSuccess, "empty meter");
    check(meter.rms[0] == 0 && meter.rms[1] == 0 && meter.peak[0] == 0 && meter.peak[1] == 0,
          "empty meter values");
}

static void invalidCases()
{
    float samples[18] = {}, output[18]; std::fill(output, output + 18, guard);
    const std::vector<float> original(output, output + 18);
    MXStudioMixInput input = {samples, 1, 0, 0};
    const auto unchanged = [&]() { check(std::memcmp(output, original.data(), sizeof(output)) == 0,
                                         "failure preserves complete output"); };
    check(MXStudioMixStereo(&input, SIZE_MAX, 8, output) == MXStudioMixInvalidArgument, "huge tracks"); unchanged();
    check(MXStudioMixStereo(&input, 1, SIZE_MAX, output) == MXStudioMixInvalidArgument, "huge frames"); unchanged();
    check(MXStudioMixStereo(nullptr, 1, 8, output) == MXStudioMixInvalidArgument, "null descriptor"); unchanged();
    check(MXStudioMixStereo(&input, 1, 8, nullptr) == MXStudioMixInvalidArgument, "null output"); unchanged();
    input.samples = nullptr;
    check(MXStudioMixStereo(&input, 1, 8, output) == MXStudioMixInvalidArgument, "null active source"); unchanged();
    input.samples = samples;
    for (float value : {-0.01f, 2.01f, NAN, INFINITY, -INFINITY}) {
        input.gain = value;
        check(MXStudioMixStereo(&input, 1, 8, output) != MXStudioMixSuccess, "invalid gain"); unchanged();
    }
    input.gain = 1;
    for (float value : {-1.01f, 1.01f, NAN, INFINITY, -INFINITY}) {
        input.pan = value;
        check(MXStudioMixStereo(&input, 1, 8, output) != MXStudioMixSuccess, "invalid pan"); unchanged();
    }
    input.pan = 0; input.muted = 2;
    check(MXStudioMixStereo(&input, 1, 8, output) == MXStudioMixInvalidArgument, "invalid mute"); unchanged();
    input.muted = 0;
    for (float value : {NAN, INFINITY, -INFINITY}) {
        samples[15] = value;
        check(MXStudioMixStereo(&input, 1, 8, output) == MXStudioMixNonFinite, "late nonfinite"); unchanged();
        input.muted = 1;
        check(MXStudioMixStereo(&input, 1, 8, output) == MXStudioMixNonFinite, "muted finite rule"); unchanged();
        input.muted = 0;
    }
    samples[15] = 0; samples[14] = FLT_MAX; input.gain = 2; input.pan = -1;
    check(MXStudioMixStereo(&input, 1, 8, output) == MXStudioMixOverflow, "late result overflow"); unchanged();
    samples[14] = 0; input.gain = 1; input.pan = 0;
    check(MXStudioMixStereo(&input, 1, 8, samples) == MXStudioMixOverlap, "exact sample alias");
    check(MXStudioMixStereo(&input, 1, 8, samples + 1) == MXStudioMixOverlap, "partial sample alias");
    for (float value : samples) check(value == 0, "alias failure preserves source");
    check(MXStudioMixStereo(&input, 1, 1, reinterpret_cast<float *>(&input)) == MXStudioMixOverlap,
          "descriptor alias");
    input.samples = reinterpret_cast<const float *>(UINTPTR_MAX - 3);
    check(MXStudioMixStereo(&input, 1, 8, output) == MXStudioMixInvalidArgument, "sample address wrap"); unchanged();
    input.samples = samples;
    check(MXStudioMixStereo(&input, 1, 8, reinterpret_cast<float *>(UINTPTR_MAX - 3)) ==
          MXStudioMixInvalidArgument, "output address wrap");
    check(MXStudioMixStereo(reinterpret_cast<const MXStudioMixInput *>(UINTPTR_MAX - 3), 1, 8, output) ==
          MXStudioMixInvalidArgument, "descriptor address wrap"); unchanged();
    check(MXStudioMixStereo(&input, 1, 0, nullptr) == MXStudioMixSuccess, "empty valid descriptors");
    MXStudioMeter meter = {{7, 8}, {9, 10}}, prior = meter;
    const auto meterUnchanged = [&]() { check(std::memcmp(&meter, &prior, sizeof(meter)) == 0,
                                             "failure preserves meter"); };
    check(MXStudioMeasureStereo(samples, SIZE_MAX, &meter) == MXStudioMixInvalidArgument, "huge meter count"); meterUnchanged();
    check(MXStudioMeasureStereo(nullptr, 8, &meter) == MXStudioMixInvalidArgument, "null meter input"); meterUnchanged();
    samples[15] = NAN;
    check(MXStudioMeasureStereo(samples, 8, &meter) == MXStudioMixNonFinite, "late meter nonfinite"); meterUnchanged();
    samples[15] = 0;
    check(MXStudioMeasureStereo(samples, 8, nullptr) == MXStudioMixInvalidArgument, "null meter");
    check(MXStudioMeasureStereo(reinterpret_cast<const float *>(&meter), 1, &meter) == MXStudioMixOverlap,
          "meter input alias"); meterUnchanged();
    const float large[] = {FLT_MAX, -FLT_MAX, -FLT_MAX, FLT_MAX};
    check(MXStudioMeasureStereo(large, 2, &meter) == MXStudioMixSuccess, "maximum finite samples");
    check(meter.rms[0] == FLT_MAX && meter.rms[1] == FLT_MAX &&
          meter.peak[0] == FLT_MAX && meter.peak[1] == FLT_MAX, "safe double meter accumulation");
}

static void partitionCases()
{
    const size_t frames = MXStudioMixMaximumFrames;
    std::vector<float> a(frames * 2 + 2, guard), b(a), c(a), whole(a), partitioned(a);
    for (size_t i = 0; i < frames * 2; ++i) {
        a[i + 1] = float(int(i % 29) - 14) / 16;
        b[i + 1] = float(int(i * 7 % 31) - 15) / 8;
        c[i + 1] = float(int(i * 5 % 17) - 8) / 32;
    }
    const auto originalA = a, originalB = b, originalC = c;
    MXStudioMixInput inputs[] = {{a.data() + 1, 0.5f, -0.5f, 0},
        {b.data() + 1, 0.125f, 0.5f, 0}, {c.data() + 1, 2, 0, 1}};
    check(MXStudioMixStereo(inputs, 3, frames, whole.data() + 1) == MXStudioMixSuccess,
          "maximum block frames");
    const size_t chunks[] = {1, 3, 64, 7, 511, 256, 19};
    for (size_t offset = 0, index = 0; offset < frames; ++index) {
        const size_t count = std::min(chunks[index % 7], frames - offset);
        MXStudioMixInput block[] = {inputs[0], inputs[1], inputs[2]};
        for (auto &input : block) input.samples += offset * 2;
        check(MXStudioMixStereo(block, 3, count, partitioned.data() + 1 + offset * 2) ==
              MXStudioMixSuccess, "partition block");
        offset += count;
    }
    check(std::memcmp(whole.data(), partitioned.data(), whole.size() * sizeof(float)) == 0,
          "bit-identical partition invariance");
    check(whole.front() == guard && whole.back() == guard, "maximum block guards");
    check(a == originalA && b == originalB && c == originalC, "inputs immutable");
    const long double high = std::sqrt(2 + std::sqrt(2.0L)) / 2;
    const long double low = std::sqrt(2 - std::sqrt(2.0L)) / 2;
    long double squares[2] = {}, peaks[2] = {};
    for (size_t i = 0; i < frames * 2; ++i) {
        const unsigned channel = unsigned(i % 2);
        const long double expected = a[i + 1] * 0.5L * (channel ? low : high) +
                                     b[i + 1] * 0.125L * (channel ? high : low);
        nearValue(whole[i + 1], expected, 1e-7L, "independent partition mix oracle");
        const long double value = whole[i + 1];
        squares[channel] += value * value;
        peaks[channel] = std::max(peaks[channel], std::fabs(value));
    }
    MXStudioMeter meter;
    check(MXStudioMeasureStereo(whole.data() + 1, frames, &meter) == MXStudioMixSuccess,
          "maximum mix block measured");
    for (unsigned channel = 0; channel < 2; ++channel) {
        nearValue(meter.rms[channel], std::sqrt(squares[channel] / frames), 2e-14L,
                  "independent partition RMS");
        nearValue(meter.peak[channel], peaks[channel], 0, "independent partition peak");
    }
    std::vector<float> maximum(size_t(MXStudioMeasureMaximumFrames) * 2, 0);
    check(MXStudioMeasureStereo(maximum.data(), MXStudioMeasureMaximumFrames, &meter) ==
          MXStudioMixSuccess, "whole render measurement bound");
    check(meter.rms[0] == 0 && meter.rms[1] == 0 && meter.peak[0] == 0 && meter.peak[1] == 0,
          "full silence meter");
}

static void fixture(const char *pcmPath, const char *metadataPath)
{
    const uint32_t rate = 48000, frames = 8192, block = 256;
    mxoriginal::Engine first(MXOriginalSine), second(MXOriginalSine);
    using mxoriginal::Status;
    check(first.initialize(rate, block) == Status::Ok && second.initialize(rate, block) == Status::Ok,
          "original synth initialization");
    check(first.setParameter(1, 0.25f) == Status::Ok && second.setParameter(1, 0.125f) == Status::Ok,
          "original synth amplitudes");
    check(first.midi(0x90, 69, 127, 0) == Status::Ok && second.midi(0x90, 81, 127, 0) == Status::Ok,
          "original synth notes");
    std::vector<float> a(block * 2), b(block * 2), mixed(frames * 2);
    MXStudioMixInput inputs[] = {{a.data(), 0.5f, -0.5f, 0}, {b.data(), 0.25f, 0.5f, 0}};
    for (uint32_t offset = 0; offset < frames; offset += block) {
        check(first.process(nullptr, a.data(), block) == Status::Ok &&
              second.process(nullptr, b.data(), block) == Status::Ok, "original synth blocks");
        check(MXStudioMixStereo(inputs, 2, block, mixed.data() + offset * 2) == MXStudioMixSuccess,
              "fixture shared mix block");
    }
    const long double pi = std::acos(-1.0L), high = std::sqrt(2 + std::sqrt(2.0L)) / 2,
                      low = std::sqrt(2 - std::sqrt(2.0L)) / 2;
    for (uint32_t frame = 0; frame < frames; ++frame) {
        const long double firstValue = std::sin(2 * pi * 440 * frame / rate) * 0.25L;
        const long double secondValue = std::sin(2 * pi * 880 * frame / rate) * 0.125L;
        nearValue(mixed[frame * 2], firstValue * 0.5L * high + secondValue * 0.25L * low,
                  3e-8L, "fixture analytic left");
        nearValue(mixed[frame * 2 + 1], firstValue * 0.5L * low + secondValue * 0.25L * high,
                  3e-8L, "fixture analytic right");
    }
    MXStudioMeter meter;
    check(MXStudioMeasureStereo(mixed.data(), frames, &meter) == MXStudioMixSuccess,
          "fixture whole-buffer meter");
    char temporary[] = "/tmp/maclinx-studio-mix-XXXXXX";
    if (!pcmPath) {
        const int fd = mkstemp(temporary); check(fd >= 0, "temporary PCM path");
        if (fd < 0) return;
        check(close(fd) == 0, "temporary descriptor close"); pcmPath = temporary;
    }
    const bool written = MXWriteOriginalPCM(pcmPath, mixed.data(), frames);
    check(written, "PCM fixture write");
    std::vector<float> readback(frames * 2);
    FILE *file = written ? std::fopen(pcmPath, "rb") : nullptr;
    check(file != nullptr, "PCM reopen");
    if (file) {
        const size_t count = std::fread(readback.data(), sizeof(float), readback.size(), file);
        check(count == readback.size() && std::fgetc(file) == EOF, "exact PCM size");
        check(std::fclose(file) == 0, "PCM close");
        check(std::memcmp(readback.data(), mixed.data(), mixed.size() * sizeof(float)) == 0,
              "exported samples exactly match mix");
        long double squares[2] = {}, peaks[2] = {};
        for (size_t i = 0; i < readback.size(); ++i) {
            check(std::isfinite(readback[i]), "exported sample finite");
            const long double value = readback[i];
            squares[i % 2] += value * value;
            peaks[i % 2] = std::max(peaks[i % 2], std::fabs(value));
        }
        for (unsigned channel = 0; channel < 2; ++channel) {
            nearValue(meter.rms[channel], std::sqrt(squares[channel] / frames), 1e-14L,
                      "exported independent RMS");
            nearValue(meter.peak[channel], peaks[channel], 0, "exported independent peak");
        }
    }
    if (pcmPath == temporary) check(unlink(temporary) == 0, "temporary PCM removed");
    if (metadataPath) {
        FILE *metadata = std::fopen(metadataPath, "w"); check(metadata != nullptr, "metadata open");
        if (metadata) {
            check(std::fprintf(metadata,
                "{\n  \"schema\":\"maclinx.original.studio-mix-pcm.v1\",\n"
                "  \"scope\":\"original-dsp-and-studio-mix-host-only\",\n"
                "  \"audio_unit_framework_executed\":false,\n"
                "  \"guest_execution\":\"not_performed\",\n"
                "  \"encoding\":\"f32le\",\n  \"channels\":2,\n"
                "  \"sample_rate\":%u,\n  \"frames\":%u,\n  \"bytes\":%u,\n"
                "  \"rms\":[%.17g,%.17g],\n  \"peak\":[%.17g,%.17g]\n}\n",
                rate, frames, frames * 8, meter.rms[0], meter.rms[1], meter.peak[0], meter.peak[1]) > 0,
                "metadata write");
            check(std::fclose(metadata) == 0, "metadata close");
        }
    }
}

int main(int argc, char **argv)
{
    const char *pcmPath = nullptr, *metadataPath = nullptr;
    if (argc == 5 && std::strcmp(argv[1], "--pcm") == 0 && std::strcmp(argv[3], "--metadata") == 0) {
        pcmPath = argv[2]; metadataPath = argv[4];
    } else if (argc != 1) {
        std::fprintf(stderr, "usage: %s [--pcm FILE --metadata FILE]\n", argv[0]); return 2;
    }
    try { handCases(); invalidCases(); partitionCases(); fixture(pcmPath, metadataPath); }
    catch (const std::exception &error) {
        std::fprintf(stderr, "%s\n", error.what()); check(false, "unexpected test exception");
    }
    std::printf("%s studio-mix checks=%lu failures=%lu scope=original-application-helper-only "
                "guest_executed=false\n", failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}
