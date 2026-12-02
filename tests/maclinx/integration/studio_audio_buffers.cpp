/* SPDX-License-Identifier: GPL-3.0-or-later. Tests the production copy helpers. */
#include "StudioAudioBuffers.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>

namespace {
unsigned checks = 0, failures = 0;
void check(bool condition, const char* name)
{
    ++checks;
    if (!condition) { ++failures; std::fprintf(stderr, "FAIL %s\n", name); }
}
constexpr float Canary = -12345.5f;

void roundTrip(size_t frames, size_t block)
{
    std::vector<float> input(frames * 2), captured(frames * 2 + 2, Canary), buffer(block * 2 + 2, Canary);
    for (size_t i = 0; i < input.size(); ++i) input[i] = static_cast<float>(static_cast<int>(i % 257) - 128) / 128;
    size_t read = 0, written = 0;
    while (read < frames) {
        std::fill(buffer.begin(), buffer.end(), Canary);
        const size_t before = read;
        size_t bytes = SIZE_MAX, copied = SIZE_MAX;
        check(mxstudio::copyPlayback(input.data(), frames, read, buffer.data() + 1, block * 8, bytes), "playback.valid");
        const size_t expected = frames - before < block ? frames - before : block;
        check(read == before + expected && bytes == expected * 8, "playback.exact_short_tail_count");
        check(std::memcmp(buffer.data() + 1, input.data() + before * 2, bytes) == 0, "playback.original_bytes");
        check(buffer.front() == Canary && buffer[expected * 2 + 1] == Canary && buffer.back() == Canary,
              "playback.destination_canaries");
        check(mxstudio::appendCapture(buffer.data() + 1, bytes, block * 8, captured.data() + 1,
                                      frames, written, copied), "capture.valid");
        check(copied == expected && written == read, "capture.actual_count");
    }
    size_t bytes = SIZE_MAX;
    check(mxstudio::copyPlayback(input.data(), frames, read, buffer.data() + 1, block * 8, bytes)
          && bytes == 0 && read == frames, "playback.exhaustion");
    check(captured.front() == Canary && captured.back() == Canary, "capture.guard_bytes");
    check(std::memcmp(captured.data() + 1, input.data(), input.size() * sizeof(float)) == 0,
          "roundtrip.independent_source");
}

void invalidGeometry()
{
    std::array<float, 20> source{}, output{};
    output.fill(Canary);
    const auto original = output;
    size_t cursor = 0, count = 97;
    check(!mxstudio::copyPlayback(source.data(), 5, cursor, output.data(), 7, count), "playback.reject_partial_frame");
    check(!mxstudio::copyPlayback(nullptr, 5, cursor, output.data(), 8, count), "playback.reject_null_source");
    check(!mxstudio::copyPlayback(source.data(), 5, cursor, nullptr, 8, count), "playback.reject_null_destination");
    check(!mxstudio::copyPlayback(source.data(), SIZE_MAX, cursor, output.data(), 8, count), "playback.reject_frame_overflow");
    check(!mxstudio::copyPlayback(source.data(), 5, cursor, source.data() + 1, 8, count), "playback.reject_overlap");
    check(!mxstudio::copyPlayback(source.data(), 5, cursor,
          reinterpret_cast<void*>(UINTPTR_MAX - 3), 8, count), "playback.reject_address_wrap");
    check(cursor == 0 && count == 97 && output == original, "playback.invalid_preserves_state");
    cursor = 6;
    check(!mxstudio::copyPlayback(source.data(), 5, cursor, output.data(), 8, count)
          && cursor == 6 && count == 97, "playback.reject_bad_cursor");
    cursor = 0;
    check(!mxstudio::appendCapture(source.data(), 7, 8, output.data(), 5, cursor, count), "capture.reject_partial_frame");
    check(!mxstudio::appendCapture(source.data(), 16, 8, output.data(), 5, cursor, count), "capture.reject_overreported_bytes");
    check(!mxstudio::appendCapture(nullptr, 8, 8, output.data(), 5, cursor, count), "capture.reject_null_source");
    check(!mxstudio::appendCapture(source.data(), 8, 8, nullptr, 5, cursor, count), "capture.reject_null_destination");
    check(!mxstudio::appendCapture(source.data(), 8, 8, source.data(), 5, cursor, count), "capture.reject_overlap");
    check(!mxstudio::appendCapture(source.data(), 8, 8, output.data(), SIZE_MAX, cursor, count), "capture.reject_frame_overflow");
    check(!mxstudio::appendCapture(reinterpret_cast<const void*>(UINTPTR_MAX - 3), 8, 8,
          output.data(), 5, cursor, count), "capture.reject_address_wrap");
    check(cursor == 0 && count == 97 && output == original, "capture.invalid_preserves_state");
    check(mxstudio::appendCapture(nullptr, 0, 8, output.data(), 5, cursor, count)
          && cursor == 0 && count == 0 && output == original, "capture.empty_returned_buffer");
}

void captureCap()
{
    const float input[] = {1, 2, 3, 4, 5, 6, 7, 8};
    std::array<float, 8> destination{}; destination.fill(Canary);
    size_t cursor = 0, copied = SIZE_MAX;
    check(mxstudio::appendCapture(input, sizeof(input), sizeof(input), destination.data() + 1,
                                  3, cursor, copied), "capture.cap_copy");
    check(cursor == 3 && copied == 3 && destination.front() == Canary && destination.back() == Canary,
          "capture.cap_counts_and_guards");
    check(std::memcmp(input, destination.data() + 1, 24) == 0, "capture.cap_prefix");
    const auto full = destination;
    check(mxstudio::appendCapture(input, sizeof(input), sizeof(input), destination.data() + 1,
                                  3, cursor, copied) && copied == 0 && destination == full,
          "capture.full_ignores_tail_without_overwrite");
    // Callbacks copy bytes; finite checking belongs to the control-thread meter.
    const std::array<float, 2> nonfinite{{std::numeric_limits<float>::infinity(),
                                       std::numeric_limits<float>::quiet_NaN()}};
    cursor = 0;
    check(mxstudio::appendCapture(nonfinite.data(), 8, 8, destination.data() + 1, 1, cursor, copied)
          && std::memcmp(nonfinite.data(), destination.data() + 1, 8) == 0,
          "capture.defers_sample_interpretation");
}
}

int main()
{
    static_assert(sizeof(float) == 4, "The Studio format uses float32");
    for (size_t frames : {size_t(1), size_t(31), size_t(32), size_t(255), size_t(256), size_t(257),
                          size_t(1024), size_t(1025), size_t(4096)})
        for (size_t block : {size_t(1), size_t(32), size_t(256), size_t(1024)}) roundTrip(frames, block);
    roundTrip(1048576, 1024);
    invalidGeometry(); captureCap();
    std::printf("%s studio-audio-buffers checks=%u failures=%u\n", failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}
