#include "OriginalDSP.h"
#include "PCMFile.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <vector>

static bool rejectNew = false;
void* operator new(std::size_t bytes) {
    if (rejectNew) throw std::bad_alloc();
    if (void* value = std::malloc(bytes ? bytes : 1)) return value;
    throw std::bad_alloc();
}
void* operator new[](std::size_t bytes) { return ::operator new(bytes); }
void operator delete(void* value) noexcept { std::free(value); }
void operator delete[](void* value) noexcept { std::free(value); }
void operator delete(void* value, std::size_t) noexcept { std::free(value); }
void operator delete[](void* value, std::size_t) noexcept { std::free(value); }

using mxoriginal::Engine;
using mxoriginal::Status;
static unsigned checks = 0;
#define CHECK(condition) do { ++checks; if (!(condition)) { \
    std::fprintf(stderr, "FAIL line=%d: %s\n", __LINE__, #condition); std::exit(1); } } while (0)
static void near(float actual, double expected, double tolerance = 1e-6) {
    CHECK(std::isfinite(actual) && std::fabs(double(actual) - expected) <= tolerance);
}

static void sineAndEvents()
{
    Engine sine(MXOriginalSine);
    CHECK(sine.initialize(48000, 16) == Status::Ok);
    CHECK(sine.setParameter(1, 1) == Status::Ok);
    CHECK(sine.midi(0x90, 69, 127, 2) == Status::Ok);
    CHECK(sine.scheduleParameter(0, 12000, 2) == Status::Ok);
    CHECK(sine.midi(0x80, 69, 0, 6) == Status::Ok);
    float output[16];
    CHECK(sine.process(nullptr, output, 8) == Status::Ok);
    const double expected[] = {0, 0, 0, 1, 0, -1, 0, 0};
    for (unsigned frame = 0; frame < 8; ++frame) {
        near(output[frame * 2], expected[frame]); near(output[frame * 2 + 1], expected[frame]);
    }
    CHECK(sine.reset() == Status::Ok);
    CHECK(sine.parameter(1) == 1);
    CHECK(sine.process(nullptr, output, 8) == Status::Ok);
    for (float sample : output) near(sample, 0);
    CHECK(sine.midi(0x90, 69, 64, 0) == Status::Ok);
    CHECK(sine.process(nullptr, output, 8) == Status::Ok);
    for (unsigned frame = 0; frame < 8; ++frame)
        near(output[frame * 2], std::sin(frame * 2 * 3.14159265358979323846 * 440 / 48000) * 64 / 127);
    CHECK(sine.midi(0x90, 69, 0, 0) == Status::Ok);
    CHECK(sine.process(nullptr, output, 8) == Status::Ok);
    for (float sample : output) near(sample, 0);

    Engine gain(MXOriginalGain);
    CHECK(gain.initialize(48000, 8) == Status::Ok);
    CHECK(gain.setParameter(0, 0.5f) == Status::Ok);
    CHECK(gain.scheduleParameter(0, 0.25f, 2) == Status::Ok);
    CHECK(gain.scheduleParameter(0, 0.75f, 2) == Status::Ok);
    const float input[] = {1, -1, 0.5f, -0.5f, 1, -1, 0.5f, -0.5f};
    CHECK(gain.process(input, output, 4) == Status::Ok);
    const double scaled[] = {0.5, -0.5, 0.25, -0.25, 0.75, -0.75, 0.375, -0.375};
    for (unsigned i = 0; i < 8; ++i) near(output[i], scaled[i]);
    CHECK(gain.scheduleParameter(0, 1, 4) == Status::Ok);
    std::fill(std::begin(output), std::end(output), 9);
    CHECK(gain.process(input, output, 4) == Status::Argument); // Offset must fit this render.
    for (float sample : output) near(sample, 9);
    CHECK(gain.parameter(0) == 0.75f);
    CHECK(gain.reset() == Status::Ok);
    for (unsigned i = 0; i < mxoriginal::MaximumEvents; ++i)
        CHECK(gain.scheduleParameter(0, 0.5f, 0) == Status::Ok);
    CHECK(gain.scheduleParameter(0, 1, 0) == Status::QueueFull);
    CHECK(gain.reset() == Status::Ok);
    CHECK(gain.availableEvents() == mxoriginal::MaximumEvents);
}

static void handVectors()
{
    Engine pan(MXOriginalPan);
    CHECK(pan.initialize(48000, 16) == Status::Ok);
    const float input[] = {1, 1, 0.5f, -0.25f};
    float output[32]{};
    for (float setting : {-1.0f, 0.0f, 1.0f}) {
        CHECK(pan.setParameter(0, setting) == Status::Ok);
        CHECK(pan.process(input, output, 2) == Status::Ok);
        const double left = setting == -1 ? 1 : setting == 1 ? 0 : std::sqrt(0.5);
        const double right = setting == -1 ? 0 : setting == 1 ? 1 : std::sqrt(0.5);
        near(output[0], left); near(output[1], right);
        near(output[2], 0.5 * left); near(output[3], -0.25 * right);
        near(output[0] * output[0] + output[1] * output[1], 1);
    }

    Engine delay(MXOriginalDelay);
    CHECK(delay.initialize(48000, 16) == Status::Ok);
    CHECK(delay.setParameter(0, 2) == Status::Ok);
    CHECK(delay.setParameter(1, 1) == Status::Ok);
    CHECK(delay.setParameter(2, 0.5f) == Status::Ok);
    const float impulse[16] = {1, -0.5f};
    CHECK(delay.process(impulse, output, 3) == Status::Ok);
    CHECK(delay.process(impulse + 6, output + 6, 5) == Status::Ok);
    const double echoes[] = {0, 0, 1, 0, 0.5, 0, 0.25, 0};
    for (unsigned frame = 0; frame < 8; ++frame) {
        near(output[frame * 2], echoes[frame]); near(output[frame * 2 + 1], -0.5 * echoes[frame]);
    }
    CHECK(delay.reset() == Status::Ok);
    CHECK(delay.parameter(0) == 2 && delay.parameter(1) == 1 && delay.parameter(2) == 0.5f);
    const float zeros[32]{};
    CHECK(delay.process(zeros, output, 16) == Status::Ok);
    for (float sample : output) near(sample, 0);

    Engine eq(MXOriginalEQ);
    CHECK(eq.initialize(48000, 16) == Status::Ok);
    CHECK(eq.setParameter(0, 0.5f) == Status::Ok);
    CHECK(eq.setParameter(2, 0) == Status::Ok);
    CHECK(eq.process(impulse, output, 8) == Status::Ok);
    for (unsigned frame = 0; frame < 8; ++frame) {
        near(output[frame * 2], std::ldexp(1.0, -int(frame + 1)));
        near(output[frame * 2 + 1], std::ldexp(-0.5, -int(frame + 1)));
    }
    CHECK(eq.reset() == Status::Ok);
    CHECK(eq.setParameter(2, 1) == Status::Ok);
    CHECK(eq.process(impulse, output, 8) == Status::Ok);
    for (unsigned i = 0; i < 16; ++i) near(output[i], impulse[i]);

    Engine compressor(MXOriginalCompressor);
    CHECK(compressor.initialize(48000, 16) == Status::Ok);
    CHECK(compressor.setParameter(1, 2) == Status::Ok);
    const float dynamics[] = {0.25f, -0.25f, 1, -1, -1, 0.5f, 0, 0};
    const double compressed[] = {0.25, -0.25, 0.75, -0.75, -0.75, 0.375, 0, 0};
    CHECK(compressor.process(dynamics, output, 4) == Status::Ok);
    for (unsigned i = 0; i < 8; ++i) near(output[i], compressed[i]);
}

static void boundsAndLifecycle()
{
    Engine gain(MXOriginalGain);
    float output[16]; std::fill(std::begin(output), std::end(output), 7);
    float input[16]{};
    CHECK(gain.process(input, output, 8) == Status::Uninitialized);
    CHECK(gain.reset() == Status::Uninitialized);
    for (double rate : {0.0, -1.0, 7999.0, 192001.0, std::numeric_limits<double>::quiet_NaN(),
                        std::numeric_limits<double>::infinity()})
        CHECK(gain.initialize(rate, 8) == Status::Argument);
    CHECK(gain.initialize(48000, 0) == Status::Argument);
    CHECK(gain.initialize(48000, 4097) == Status::Argument);
    CHECK(gain.initialize(48000, 8) == Status::Ok);
    CHECK(gain.initialize(48000, 8) == Status::Ok);
    CHECK(gain.initialize(44100, 8) == Status::Initialized);
    CHECK(gain.process(input, output, 9) == Status::TooManyFrames);
    CHECK(gain.process(nullptr, output, 1) == Status::Argument);
    CHECK(gain.process(input, nullptr, 1) == Status::Argument);
    CHECK(gain.process(nullptr, nullptr, 0) == Status::Ok);
    CHECK(gain.process(input, input + 1, 4) == Status::Argument);
    input[15] = std::numeric_limits<float>::quiet_NaN();
    CHECK(gain.process(input, output, 8) == Status::Argument);
    for (float sample : output) near(sample, 7);
    for (float value : {-1.0f, 4.01f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()})
        CHECK(gain.setParameter(0, value) == Status::Argument);
    CHECK(gain.setParameter(1, 1) == Status::Argument);
    CHECK(gain.scheduleParameter(0, 1, 8) == Status::Argument);
    CHECK(gain.scheduleParameter(0, 1, UINT32_MAX) == Status::Argument);
    CHECK(gain.setParameter(0, 0.5f) == Status::Ok);
    gain.uninitialize();
    CHECK(gain.parameter(0) == 0.5f);
    CHECK(gain.process(input, output, 1) == Status::Uninitialized);
    CHECK(gain.initialize(44100, 8) == Status::Ok);
    CHECK(gain.parameter(0) == 0.5f);
    input[15] = 0;
    input[0] = std::numeric_limits<float>::max();
    CHECK(gain.setParameter(0, 4) == Status::Ok);
    CHECK(gain.process(input, output, 8) == Status::Ok);
    CHECK(output[0] == std::numeric_limits<float>::max());
    CHECK(gain.process(input, input, 8) == Status::Ok);

    Engine sine(MXOriginalSine);
    CHECK(sine.midi(0x90, 69, 127, 0) == Status::Uninitialized);
    CHECK(sine.initialize(8000, 8) == Status::Ok);
    CHECK(sine.midi(0x90, 127, 127, 0) == Status::Argument); // Above Nyquist.
    CHECK(sine.midi(0x190, 69, 1, 0) == Status::Argument);
    CHECK(sine.midi(0xb0, 123, 0, 0) == Status::Argument);
    CHECK(sine.midi(0x90, 128, 1, 0) == Status::Argument);
    CHECK(sine.midi(0x90, 69, 128, 0) == Status::Argument);
    CHECK(sine.midi(0x90, 69, 1, 8) == Status::Argument);
    sine.uninitialize();
    CHECK(sine.setParameter(0, 10000) == Status::Ok);
    CHECK(sine.initialize(8000, 8) == Status::Argument);
    CHECK(sine.initialize(48000, 8) == Status::Ok);
    CHECK(gain.midi(0x90, 69, 127, 0) == Status::Argument);
    Engine delay(MXOriginalDelay);
    CHECK(delay.setParameter(0, 1.5f) == Status::Argument);
}

static void rateMatrixAndNoNew()
{
    std::array<float, mxoriginal::MaximumFrames * 2> input{}, output{};
    for (size_t i = 0; i < input.size(); ++i) input[i] = float(int(i % 17) - 8) / 16;
    for (double rate : {44100.0, 48000.0, 88200.0, 96000.0})
        for (unsigned kind = 0; kind < MXOriginalCount; ++kind) {
            Engine engine(static_cast<MXOriginalKind>(kind));
            CHECK(engine.initialize(rate, 1024) == Status::Ok);
            for (uint32_t frames : {32u, 64u, 128u, 256u, 512u, 1024u}) {
                rejectNew = true;
                const Status result = engine.process(kind == MXOriginalSine ? nullptr : input.data(), output.data(), frames);
                rejectNew = false;
                CHECK(result == Status::Ok);
                for (uint32_t i = 0; i < frames * 2; ++i) CHECK(std::isfinite(output[i]));
            }
        }
    Engine delay(MXOriginalDelay);
    CHECK(delay.initialize(48000, mxoriginal::MaximumFrames) == Status::Ok);
    CHECK(delay.setParameter(0, 4096) == Status::Ok);
    CHECK(delay.setParameter(1, 1) == Status::Ok);
    CHECK(delay.setParameter(2, 0) == Status::Ok);
    input.fill(0); input[0] = 1;
    CHECK(delay.process(input.data(), output.data(), 4096) == Status::Ok);
    for (float sample : output) near(sample, 0);
    input.fill(0);
    CHECK(delay.process(input.data(), output.data(), 1) == Status::Ok);
    near(output[0], 1); near(output[1], 0);
}

static bool writeFixture(const char* path)
{
    std::array<Engine, MXOriginalCount> units = {Engine(MXOriginalSine), Engine(MXOriginalGain),
        Engine(MXOriginalPan), Engine(MXOriginalDelay), Engine(MXOriginalEQ), Engine(MXOriginalCompressor)};
    for (auto& unit : units) if (unit.initialize(48000, 256) != Status::Ok) return false;
    units[MXOriginalGain].setParameter(0, 0.8f);
    units[MXOriginalPan].setParameter(0, -0.25f);
    units[MXOriginalDelay].setParameter(1, 0.2f);
    units[MXOriginalEQ].setParameter(0, 0.15f);
    units[MXOriginalEQ].setParameter(1, 1.2f);
    units[MXOriginalEQ].setParameter(2, 0.8f);
    units[MXOriginalCompressor].setParameter(0, 0.25f);
    units[MXOriginalCompressor].setParameter(1, 3);
    std::vector<float> pcm(48000 * 2);
    std::array<float, 512> a{}, b{};
    for (uint32_t start = 0; start < 48000; start += 256) {
        const uint32_t frames = std::min(256u, 48000 - start);
        if (!start && units[0].midi(0x90, 69, 100, 0) != Status::Ok) return false;
        if (start <= 36000 && start + frames > 36000
            && units[0].midi(0x80, 69, 0, 36000 - start) != Status::Ok) return false;
        if (units[0].process(nullptr, a.data(), frames) != Status::Ok) return false;
        float* source = a.data(); float* destination = b.data();
        for (unsigned kind = 1; kind < MXOriginalCount; ++kind) {
            if (units[kind].process(source, destination, frames) != Status::Ok) return false;
            std::swap(source, destination);
        }
        std::copy(source, source + frames * 2, pcm.data() + start * 2);
    }
    return MXWriteOriginalPCM(path, pcm.data(), 48000);
}

int main(int argc, char** argv)
{
    if (argc != 1 && !(argc == 3 && std::strcmp(argv[1], "--output") == 0)) {
        std::fprintf(stderr, "usage: dsp-tests [--output file.f32le]\n"); return 2;
    }
    sineAndEvents(); handVectors(); boundsAndLifecycle(); rateMatrixAndNoNew();
    if (argc == 3 && !writeFixture(argv[2])) { std::fprintf(stderr, "PCM write failed\n"); return 1; }
    std::printf("PASS original-dsp checks=%u scope=original-dsp-only\n", checks);
    if (argc == 3) std::printf("PCM format=f32le channels=2 rate=48000 frames=48000\n");
    return 0;
}
