// Original vectors derived from the public Core Audio fraction flags.
#include "PCMConverter.h"
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

static int failures;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

static AudioStreamBasicDescription format(unsigned bits, unsigned fraction, unsigned bytes, bool big, bool high)
{
    AudioStreamBasicDescription f{};
    f.mSampleRate = 48000;
    f.mFormatID = kAudioFormatLinearPCM;
    f.mFormatFlags = kAudioFormatFlagIsSignedInteger | (fraction << kLinearPCMFormatFlagsSampleFractionShift)
        | (big ? kAudioFormatFlagIsBigEndian : 0) | (high ? kAudioFormatFlagIsAlignedHigh : 0)
        | (bits == bytes * 8 ? kAudioFormatFlagIsPacked : 0);
    f.mBitsPerChannel = bits;
    f.mChannelsPerFrame = f.mFramesPerPacket = 1;
    f.mBytesPerFrame = f.mBytesPerPacket = bytes;
    return f;
}

static void encode(uint8_t* p, int64_t value, unsigned bits, unsigned bytes, bool big, bool high)
{
    uint64_t word = uint64_t(value) & ((uint64_t(1) << bits) - 1);
    if (high) word <<= bytes * 8 - bits;
    for (unsigned i = 0; i < bytes; ++i) p[big ? bytes - i - 1 : i] = uint8_t(word >> (8 * i));
}

static void convert(const AudioStreamBasicDescription& src, const AudioStreamBasicDescription& dst,
                    const void* input, unsigned count, void* output)
{
    CHECK(PCMConverter::validate(&src, &dst) == 0);
    PCMConverter converter(&src, &dst);
    UInt32 size = count * dst.mBytesPerFrame;
    CHECK(converter.convertBuffer(count * src.mBytesPerFrame, input, &size, output) == 0);
    CHECK(size == count * dst.mBytesPerFrame);
}

int main()
{
    auto floating = format(64, 0, 8, __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__, false);
    floating.mFormatFlags &= ~kAudioFormatFlagIsSignedInteger;
    floating.mFormatFlags |= kAudioFormatFlagIsFloat;
    unsigned formats = 0;
    for (unsigned bits : {8u, 16u, 24u, 32u})
    for (unsigned fraction : {1u, bits - 1, bits == 32 ? 24u : bits / 2})
    for (unsigned bytes = bits / 8; bytes <= 4; ++bytes)
    for (bool big : {false, true})
    for (bool high : {false, true})
    {
        auto fixed = format(bits, fraction, bytes, big, high);
        const int64_t lo = -(int64_t(1) << (bits - 1)), hi = -lo - 1;
        const int64_t values[] = {lo, lo + 1, -3, -1, 0, 1, 3, hi - 1, hi};
        const unsigned count = sizeof(values) / sizeof(values[0]);
        std::vector<uint8_t> input(count * bytes), output(count * bytes);
        double decoded[count]{};
        for (unsigned i = 0; i < count; ++i) encode(input.data() + i * bytes, values[i], bits, bytes, big, high);
        convert(fixed, floating, input.data(), count, decoded);
        for (unsigned i = 0; i < count; ++i) CHECK(decoded[i] == std::ldexp(double(values[i]), -int(fraction)));
        convert(floating, fixed, decoded, count, output.data());
        CHECK(input == output);
        // Signed clipping includes all significant bits, including 32-bit extrema.
        const double limits[] = {std::ldexp(double(lo), -int(fraction)) - 1,
                                 std::ldexp(double(hi), -int(fraction)) + 1};
        convert(floating, fixed, limits, 2, output.data());
        uint8_t expected[8]{};
        encode(expected, lo, bits, bytes, big, high);
        encode(expected + bytes, hi, bits, bytes, big, high);
        CHECK(std::memcmp(output.data(), expected, 2 * bytes) == 0);
        // Nearest, ties upward: adjacent float64 values around positive and
        // negative half steps, including the edges of the signed range.
        for (int64_t base : {lo, int64_t(-4), int64_t(-2), int64_t(-1),
                             int64_t(0), int64_t(1), int64_t(3), hi - 1})
        {
            const double half = std::ldexp(double(base) + 0.5, -int(fraction));
            const double adjacent[] = {
                std::nextafter(half, -std::numeric_limits<double>::infinity()),
                half,
                std::nextafter(half, std::numeric_limits<double>::infinity())
            };
            convert(floating, fixed, adjacent, 3, output.data());
            uint8_t rounded[12]{};
            encode(rounded, base, bits, bytes, big, high);
            encode(rounded + bytes, base + 1, bits, bytes, big, high);
            encode(rounded + 2 * bytes, base + 1, bits, bytes, big, high);
            CHECK(std::memcmp(output.data(), rounded, 3 * bytes) == 0);
        }
        const double nonfinite[] = {
            -std::numeric_limits<double>::infinity(),
            std::numeric_limits<double>::infinity(),
            std::numeric_limits<double>::quiet_NaN(),
            -std::numeric_limits<double>::max(),
            std::numeric_limits<double>::max()
        };
        convert(floating, fixed, nonfinite, 5, output.data());
        uint8_t saturated[20]{};
        const int64_t saturatedValues[] = {lo, hi, lo, lo, hi};
        for (unsigned i = 0; i < 5; ++i)
            encode(saturated + i * bytes, saturatedValues[i], bits, bytes, big, high);
        CHECK(std::memcmp(output.data(), saturated, 5 * bytes) == 0);
        ++formats;
    }
    auto fixed = format(32, 24, 4, __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__, false);
    auto integer = format(16, 0, 2, __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__, false);
    const int16_t ordinary[] = {-32768, -16384, 0, 16384, 32767};
    int32_t scaled[5]{};
    convert(integer, fixed, ordinary, 5, scaled);
    for (unsigned i = 0; i < 5; ++i) CHECK(scaled[i] == int32_t(ordinary[i]) * 512);
    int16_t back[5]{};
    convert(fixed, integer, scaled, 5, back);
    CHECK(std::memcmp(back, ordinary, sizeof(back)) == 0);
    // An integer fixed-point source must not acquire the float-input 32-bit cap.
    auto fractional31 = format(32, 31, 4, __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__, false);
    auto integer32 = format(32, 0, 4, __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__, false);
    const int32_t extrema[] = {INT32_MIN, INT32_MAX};
    int32_t exact[2]{};
    convert(fractional31, integer32, extrema, 2, exact);
    CHECK(std::memcmp(extrema, exact, sizeof(exact)) == 0);
    auto lower = format(32, 16, 4, __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__, false);
    const int32_t headroom[] = {-33554432, -16777216, -8388608, 0, 8388608, 16777216, 33554432};
    int32_t reframed[7]{};
    convert(fixed, lower, headroom, 7, reframed);
    for (unsigned i = 0; i < 7; ++i) CHECK(reframed[i] == headroom[i] / 256);
    auto invalid = fixed;
    invalid.mFormatFlags &= ~kAudioFormatFlagIsSignedInteger;
    CHECK(PCMConverter::validate(&invalid, &floating) == kAudioConverterErr_FormatNotSupported);
    invalid = fixed;
    invalid.mFormatFlags |= kAudioFormatFlagIsFloat;
    CHECK(PCMConverter::validate(&invalid, &floating) == kAudioConverterErr_FormatNotSupported);
    invalid = fixed;
    invalid.mFormatFlags = kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked | (32 << kLinearPCMFormatFlagsSampleFractionShift);
    CHECK(PCMConverter::validate(&invalid, &floating) == kAudioConverterErr_FormatNotSupported);
    std::printf("pcm_fixedpoint: %u format layouts, %d failures\n", formats, failures);
    return failures ? 1 : 0;
}
