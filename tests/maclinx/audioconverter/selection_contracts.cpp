// Original regression for AudioConverterNewSpecific's explicit codec request.
// Runs the production C entry points, with the default factory recorded below.
// Does not instantiate a codec, convert samples, or establish a Darwin ABI.
#include <AudioToolbox/AudioConverter.h>
#include "AudioConverterImpl.h"
#include <CarbonCore/MacErrors.h>
#include <cstdio>
#include <initializer_list>

static unsigned checks, failures, factoryCalls;
static const AudioStreamBasicDescription* observedSource;
static const AudioStreamBasicDescription* observedDestination;
static OSStatus factoryStatus = noErr;
static char handleStorage;
#define CHECK(condition, name) do { ++checks; if (!(condition)) { ++failures; std::printf("FAIL converter-selection.%s\n", name); } } while (0)

// A recording boundary, not an implementation of AudioConverter::create.
OSStatus AudioConverter::create(const AudioStreamBasicDescription* source,
    const AudioStreamBasicDescription* destination, AudioConverter** out)
{
    ++factoryCalls;
    observedSource = source;
    observedDestination = destination;
    if (!out) return paramErr;
    *out = nullptr;
    if (!source || !destination) return paramErr;
    if (factoryStatus == noErr)
        *out = reinterpret_cast<AudioConverter*>(&handleStorage);
    return factoryStatus;
}

static AudioConverterRef marker()
{
    return reinterpret_cast<AudioConverterRef>(&handleStorage);
}

int main()
{
    AudioStreamBasicDescription source{}, destination{};
    source.mFormatID = kAudioFormatLinearPCM;
    destination.mFormatID = kAudioFormatMPEG4AAC;
    // Original synthetic identifiers deliberately name no advertised codec.
    AudioClassDescription classes[] = {
        { 'aenc', kAudioFormatMPEG4AAC, 'Mx26' },
        { 'adec', kAudioFormatLinearPCM, 'Mx26' }
    };
    AudioConverterRef converter = marker();
    for (UInt32 count : { 1u, 2u }) {
        const unsigned before = factoryCalls;
        converter = marker();
        CHECK(AudioConverterNewSpecific(&source, &destination, count, classes,
            &converter) == kAudioConverterErr_OperationNotSupported, "explicit-choice-unsupported");
        CHECK(converter == nullptr, "explicit-choice-clears-output");
        CHECK(factoryCalls == before, "explicit-choice-never-substitutes-default");
    }
    converter = marker();
    CHECK(AudioConverterNewSpecific(&source, &destination, 1, nullptr,
        &converter) == paramErr, "missing-class-array");
    CHECK(converter == nullptr, "missing-class-array-clears-output");
    converter = marker();
    CHECK(AudioConverterNewSpecific(nullptr, &destination, 1, classes,
        &converter) == paramErr, "missing-source");
    CHECK(converter == nullptr, "missing-source-clears-output");
    converter = marker();
    CHECK(AudioConverterNewSpecific(&source, nullptr, 1, classes,
        &converter) == paramErr, "missing-destination");
    CHECK(converter == nullptr, "missing-destination-clears-output");
    AudioConverterRef* absentOutput = nullptr;
    CHECK(AudioConverterNewSpecific(&source, &destination, 1, classes,
        absentOutput) == paramErr, "missing-output");

    // Ordinary creation continues to use the existing factory boundary.
    const unsigned before = factoryCalls;
    CHECK(AudioConverterNew(&source, &destination, &converter) == noErr,
        "ordinary-creation-delegates");
    CHECK(factoryCalls == before + 1 && observedSource == &source
        && observedDestination == &destination, "ordinary-formats-forwarded");
    CHECK(converter == marker(), "ordinary-output-forwarded");
    factoryStatus = kAudioConverterErr_FormatNotSupported;
    CHECK(AudioConverterNew(&source, &destination, &converter) == factoryStatus,
        "ordinary-error-forwarded");
    CHECK(converter == nullptr, "ordinary-failure-output-forwarded");
    std::printf("AudioConverter selection: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
