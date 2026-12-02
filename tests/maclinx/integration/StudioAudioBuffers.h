/* SPDX-License-Identifier: GPL-3.0-or-later. Original application-local helper. */
#ifndef MACLINX_STUDIO_AUDIO_BUFFERS_H
#define MACLINX_STUDIO_AUDIO_BUFFERS_H
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace mxstudio {
constexpr size_t StereoFrameBytes = sizeof(float) * 2;

inline bool disjoint(const void* first, size_t firstBytes, const void* second, size_t secondBytes)
{
    if (!firstBytes || !secondBytes) return true;
    if (!first || !second) return false;
    const uintptr_t a = reinterpret_cast<uintptr_t>(first);
    const uintptr_t b = reinterpret_cast<uintptr_t>(second);
    return a <= UINTPTR_MAX - firstBytes && b <= UINTPTR_MAX - secondBytes
        && (a + firstBytes <= b || b + secondBytes <= a);
}

/* Caller serializes cursor access. No allocation, sample interpretation or
 * platform calls. Failure preserves cursor, copiedBytes and destination. */
inline bool copyPlayback(const float* source, size_t frames, size_t& cursor,
                         void* destination, size_t capacity, size_t& copiedBytes)
{
    if (frames > SIZE_MAX / StereoFrameBytes || cursor > frames
        || !capacity || capacity % StereoFrameBytes || !destination
        || !disjoint(source, frames * StereoFrameBytes, destination, capacity)) return false;
    const size_t remaining = frames - cursor;
    const size_t count = remaining < capacity / StereoFrameBytes ? remaining : capacity / StereoFrameBytes;
    if (count) std::memcpy(destination, source + cursor * 2, count * StereoFrameBytes);
    cursor += count;
    copiedBytes = count * StereoFrameBytes;
    return true;
}

/* Capture may fill only the remaining capacity; that truncation is reported by
 * cursor == maximumFrames. A partial input frame is invalid, never rounded. */
inline bool appendCapture(const void* source, size_t bytes, size_t capacity,
                          float* destination, size_t maximumFrames, size_t& cursor,
                          size_t& copiedFrames)
{
    if (maximumFrames > SIZE_MAX / StereoFrameBytes || cursor > maximumFrames
        || bytes > capacity || bytes % StereoFrameBytes
        || !disjoint(source, bytes, destination, maximumFrames * StereoFrameBytes)) return false;
    const size_t available = maximumFrames - cursor;
    const size_t count = bytes / StereoFrameBytes < available ? bytes / StereoFrameBytes : available;
    if (count) std::memcpy(destination + cursor * 2, source, count * StereoFrameBytes);
    cursor += count;
    copiedFrames = count;
    return true;
}
} // namespace mxstudio
#endif
