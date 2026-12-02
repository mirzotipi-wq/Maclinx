#include "PCMConverter.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <vector>

// Original numerical-boundary fixtures. Public API vocabulary and result codes:
// https://developer.apple.com/documentation/coreaudiotypes/audiostreambasicdescription/msamplerate
// https://developer.apple.com/documentation/audiotoolbox/1559930-audio-converter-errors
// These are conservative representation limits, not measured Apple rate limits.
static void require(bool condition, const char* name)
{
    if (!condition) {
        std::fprintf(stderr, "FAIL %s\n", name);
        std::exit(1);
    }
}

static AudioStreamBasicDescription format(double rate)
{
    AudioStreamBasicDescription result{};
    result.mSampleRate = rate;
    result.mFormatID = kAudioFormatLinearPCM;
    result.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
    result.mBytesPerPacket = result.mBytesPerFrame = sizeof(float);
    result.mFramesPerPacket = result.mChannelsPerFrame = 1;
    result.mBitsPerChannel = 32;
    return result;
}

struct Feed {
    std::vector<float> samples;
    size_t offset = 0;
    UInt32 maximumRequest = 0;
};

static OSStatus feed(AudioConverterRef, UInt32* frames, AudioBufferList* list,
    AudioStreamPacketDescription**, void* opaque)
{
    auto& input = *static_cast<Feed*>(opaque);
    input.maximumRequest = std::max(input.maximumRequest, *frames);
    *frames = std::min<size_t>(*frames, input.samples.size() - input.offset);
    list->mNumberBuffers = 1;
    list->mBuffers[0] = {1, *frames * UInt32(sizeof(float)), input.samples.data() + input.offset};
    input.offset += *frames;
    return 0;
}

static OSStatus fill(PCMConverter& converter, Feed& input, std::vector<float>& output, UInt32& frames)
{
    AudioBufferList list{};
    list.mNumberBuffers = 1;
    list.mBuffers[0] = {1, UInt32(output.size() * sizeof(float)), output.data()};
    frames = UInt32(output.size());
    const OSStatus status = converter.fillComplex(nullptr, feed, &input, &frames, &list, nullptr);
    require(frames <= output.size() && list.mBuffers[0].mDataByteSize == frames * sizeof(float), "output accounting");
    return status;
}

static void selectLinear(PCMConverter& converter)
{
    UInt32 algorithm = kAudioConverterSampleRateConverterComplexity_Linear;
    require(converter.setProperty(kAudioConverterSampleRateConverterComplexity, sizeof(algorithm), &algorithm) == 0,
        "select linear");
}

static void checkValidation()
{
    const double infinity = std::numeric_limits<double>::infinity();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    for (double invalid : {infinity, -infinity, nan, -1.0}) {
        auto source = format(invalid), destination = format(48000);
        require(PCMConverter::validate(&source, &destination) == kAudioConverterErr_InputSampleRateOutOfRange,
            "reject invalid input rate");
        source = format(48000);
        destination = format(invalid);
        require(PCMConverter::validate(&source, &destination) == kAudioConverterErr_OutputSampleRateOutOfRange,
            "reject invalid output rate");
    }
    for (double extreme : {1e100, std::numeric_limits<double>::max()}) {
        auto source = format(extreme), destination = format(1);
        require(PCMConverter::validate(&source, &destination) == kAudioConverterErr_InputSampleRateOutOfRange,
            "reject unrepresentable input ratio");
        std::swap(source, destination);
        require(PCMConverter::validate(&source, &destination) == kAudioConverterErr_OutputSampleRateOutOfRange,
            "reject unrepresentable output ratio");
    }
    auto source = format(std::numeric_limits<double>::denorm_min());
    auto destination = format(std::numeric_limits<double>::max());
    require(PCMConverter::validate(&source, &destination) == kAudioConverterErr_OutputSampleRateOutOfRange,
        "reject underflowed step and overflowed ratio");
    std::swap(source, destination);
    require(PCMConverter::validate(&source, &destination) == kAudioConverterErr_InputSampleRateOutOfRange,
        "reject overflowed step and underflowed ratio");

    for (double rate : {0.0, -0.0, 44100.0, 1e300, std::numeric_limits<double>::denorm_min()}) {
        source = format(rate);
        destination = format(rate);
        require(PCMConverter::validate(&source, &destination) == 0, "equal finite rates remain supported");
    }
}

static void checkRequestsAndCounts()
{
    auto source = format(1e12), destination = format(1);
    require(PCMConverter::validate(&source, &destination) == 0, "large representable ratio accepted");
    PCMConverter converter(&source, &destination);
    selectLinear(converter);
    Feed input{{0.5f}};
    std::vector<float> output(1);
    UInt32 frames;
    require(fill(converter, input, output, frames) == 0 && frames == 0, "short strongly downsampled stream");
    require(input.maximumRequest == 4096, "request clamped before integer conversion");

    source = format(1e100);
    PCMConverter rejected(&source, &destination);
    selectLinear(rejected);
    input = Feed{{0.5f}};
    require(fill(rejected, input, output, frames) == kAudioConverterErr_InputSampleRateOutOfRange && frames == 0,
        "original extreme-rate counterexample fails safely");
    require(input.maximumRequest == 0, "unsupported rate rejected before callback");

    source = format(1);
    destination = format(std::ldexp(1.0, 61));
    require(PCMConverter::validate(&source, &destination) == 0, "representable per-frame upsampling ratio");
    for (bool linear : {false, true}) {
        PCMConverter expanding(&source, &destination);
        if (linear) selectLinear(expanding);
        input = Feed{{0.25f, 0.5f, 0.75f, 1.0f}};
        require(fill(expanding, input, output, frames) == kAudioConverterErr_OutputSampleRateOutOfRange && frames == 0,
            "reject cumulative output count outside int64");
    }
}

static void checkZeroAndScaledRates()
{
    for (double sourceRate : {0.0, 48000.0}) {
        auto source = format(sourceRate), destination = format(0);
        PCMConverter converter(&source, &destination);
        Feed input{{0.25f, 0.5f, -0.25f}};
        std::vector<float> output(4);
        UInt32 frames;
        require(fill(converter, input, output, frames) == 0 && frames == 3, "zero destination preserves passthrough");
        require(std::equal(input.samples.begin(), input.samples.end(), output.begin()), "zero-rate samples preserved");
        std::swap(source, destination);
        PCMConverter reverse(&source, &destination);
        input.offset = 0;
        require(fill(reverse, input, output, frames) == 0 && frames == 3, "zero source preserves passthrough");
    }
    auto source = format(1e300), destination = format(2e300);
    require(PCMConverter::validate(&source, &destination) == 0, "no arbitrary absolute rate ceiling");
    PCMConverter converter(&source, &destination);
    selectLinear(converter);
    Feed input{{0.25f, 0.5f, 0.75f}};
    std::vector<float> output(8);
    UInt32 frames;
    require(fill(converter, input, output, frames) == 0 && frames == 6, "large rates with ordinary ratio");
    require(output[0] == 0.25f && output[1] == 0.375f && output[4] == 0.75f, "scaled-rate interpolation");
}

static void checkSizeProperties()
{
    auto source = format(1), destination = format(1e12);
    PCMConverter converter(&source, &destination);
    UInt32 bytes = 4, size = sizeof(bytes);
    require(converter.getProperty(kAudioConverterPropertyCalculateOutputBufferSize, &size, &bytes) ==
        kAudioConverterErr_InvalidOutputSize && bytes == 4, "output byte result cannot exceed UInt32");
    std::swap(source, destination);
    PCMConverter reverse(&source, &destination);
    require(reverse.getProperty(kAudioConverterPropertyCalculateInputBufferSize, &size, &bytes) ==
        kAudioConverterErr_InvalidInputSize && bytes == 4, "input byte result cannot exceed UInt32");

    source = format(1e308);
    destination = format(5e307);
    PCMConverter largeRates(&source, &destination);
    bytes = 32;
    require(largeRates.getProperty(kAudioConverterPropertyCalculateOutputBufferSize, &size, &bytes) == 0 && bytes == 16,
        "output-size ratio avoids intermediate floating overflow");
    require(largeRates.getProperty(kAudioConverterPropertyCalculateInputBufferSize, &size, &bytes) == 0 && bytes == 32,
        "input-size ratio avoids intermediate floating overflow");

    source = format(48000);
    destination = format(96000);
    PCMConverter ordinary(&source, &destination);
    bytes = 0xfffffffc;
    require(ordinary.getProperty(kAudioConverterPropertyCalculateOutputBufferSize, &size, &bytes) ==
        kAudioConverterErr_InvalidOutputSize && bytes == 0xfffffffc, "ordinary-rate byte multiplication cannot wrap");

    destination = format(44100);
    PCMConverter rational(&source, &destination);
    bytes = 160 * sizeof(float);
    require(rational.getProperty(kAudioConverterPropertyCalculateOutputBufferSize, &size, &bytes) == 0 &&
        bytes == 147 * sizeof(float), "ordinary exact rational output size remains exact");
    require(rational.getProperty(kAudioConverterPropertyCalculateInputBufferSize, &size, &bytes) == 0 &&
        bytes == 160 * sizeof(float), "ordinary exact rational input size remains exact");
}

int main()
{
    checkValidation();
    checkRequestsAndCounts();
    checkZeroAndScaledRates();
    checkSizeProperties();
    std::puts("PASS production PCM sample-rate bounds");
}
