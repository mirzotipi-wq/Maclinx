#ifndef MACLINX_ORIGINAL_PCM_FILE_H
#define MACLINX_ORIGINAL_PCM_FILE_H
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>

// Original fixture file, IEEE float32 little endian, stereo interleaved. The
// caller reports rate/frames separately; this is deliberately not a WAV writer.
inline bool MXWriteOriginalPCM(const char* path, const float* samples, uint32_t frames)
{
    const uint16_t endian = 1;
    if (!path || (!samples && frames) || sizeof(float) != 4 || !std::numeric_limits<float>::is_iec559
        || *reinterpret_cast<const unsigned char*>(&endian) != 1) return false;
    const size_t byteCount = size_t(frames) * 8;
    if (byteCount / 8 != frames) return false;
    const size_t count = byteCount / sizeof(float);
    for (size_t i = 0; i < count; ++i) if (!std::isfinite(samples[i])) return false;
    FILE* file = std::fopen(path, "wb");
    if (!file) return false;
    const bool written = !count || std::fwrite(samples, sizeof(float), count, file) == count;
    const bool closed = std::fclose(file) == 0;
    return written && closed;
}
#endif
