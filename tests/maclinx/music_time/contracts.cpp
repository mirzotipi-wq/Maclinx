// Original unit-derived expectations; see README.md for scope and provenance.
#include <AudioToolbox/MusicPlayer.h>
#include <CarbonCore/MacErrors.h>
#include "MusicSequenceImpl.h"
#include <cmath>
#include <cstdio>
#include <limits>

namespace {
int failures = 0;
#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition); ++failures; \
} } while (0)

// Caller supplies sorted events, including stable duplicate order. This is
// fixture preparation using real MusicEvent, not an insertion API substitute.
void tempo(OpaqueMusicSequence& sequence, double time, double bpm)
{
    const ExtendedTempoEvent event{bpm};
    sequence.tempoTrack.events.emplace_back(time, kMusicEventType_ExtendedTempo,
        &event, sizeof(event));
}

double seconds(OpaqueMusicSequence& sequence, double value)
{
    double result = -1;
    CHECK(MusicSequenceGetSecondsForBeats(&sequence, value, &result) == noErr);
    return result;
}

double beats(OpaqueMusicSequence& sequence, double value)
{
    double result = -1;
    CHECK(MusicSequenceGetBeatsForSeconds(&sequence, value, &result) == noErr);
    return result;
}

bool near(double actual, double expected)
{
    return std::isfinite(actual) && std::fabs(actual - expected) <=
        1e-12 * std::fmax(1.0, std::fabs(expected));
}

void ordinary_maps()
{
    OpaqueMusicSequence empty;
    CHECK(seconds(empty, 0) == 0);
    CHECK(seconds(empty, 4) == 2);
    CHECK(beats(empty, 3) == 6);
    // Non-tempo events are ignored, through the real MusicEvent storage.
    const MIDIChannelMessage message{0x90, 60, 64, 0};
    empty.tempoTrack.events.emplace_back(0, kMusicEventType_MIDIChannelMessage,
        &message, sizeof(message));
    CHECK(seconds(empty, 4) == 2);
    CHECK(beats(empty, 3) == 6);

    OpaqueMusicSequence delayed;
    tempo(delayed, 4, 60);
    CHECK(seconds(delayed, 2) == 1);
    CHECK(seconds(delayed, 4) == 2);
    CHECK(seconds(delayed, 7) == 5);
    CHECK(beats(delayed, 1) == 2);
    CHECK(beats(delayed, 5) == 7);

    OpaqueMusicSequence piecewise;
    tempo(piecewise, 0, 120);
    tempo(piecewise, 4, 60);
    tempo(piecewise, 6, 240);
    // Independent cumulative durations: 4 beats / 2 + 2 beats / 1 + tail / 4.
    const double positions[][2] = {{0, 0}, {2, 1}, {4, 2}, {5, 3},
        {6, 4}, {8, 4.5}, {10, 5}, {14, 6}};
    for (const auto& position : positions) {
        CHECK(seconds(piecewise, position[0]) == position[1]);
        CHECK(beats(piecewise, position[1]) == position[0]);
    }
    // Stable same-time ordering is inherited behavior pinned by the guest
    // contract's recorded macOS observations, not a new inferred quirk.
    tempo(piecewise, 6, 120);
    CHECK(seconds(piecewise, 10) == 6);
    CHECK(beats(piecewise, 6) == 10);
}

void extreme_scaling()
{
    const double tiny = std::numeric_limits<double>::denorm_min();
    const double maximum = std::numeric_limits<double>::max();
    const double tempos[] = {tiny, 16 * tiny, std::numeric_limits<double>::min(),
        60, 120, maximum};
    for (double bpm : tempos) {
        OpaqueMusicSequence sequence;
        tempo(sequence, 0, bpm);
        // By units, bpm beats take exactly one minute. The inverse checks use
        // strict equality so zero cannot be accepted as a tiny positive beat.
        CHECK(near(seconds(sequence, bpm), 60));
        CHECK(beats(sequence, 60) == bpm);
        CHECK(seconds(sequence, 0) == 0);
        CHECK(beats(sequence, 0) == 0);
        if (bpm == 120) {
            CHECK(seconds(sequence, maximum) == maximum / 2);
            CHECK(std::isinf(beats(sequence, maximum)));
        }
        if (bpm == tiny)
            CHECK(std::isinf(seconds(sequence, 1)));
        if (bpm == maximum)
            CHECK(std::isinf(beats(sequence, 120)));
    }
    OpaqueMusicSequence segments;
    tempo(segments, 0, 16 * tiny);
    tempo(segments, 16 * tiny, 16 * tiny);
    CHECK(near(seconds(segments, 32 * tiny), 120));
    CHECK(beats(segments, 120) == 32 * tiny);
    tempo(segments, 16 * tiny, 120);
    CHECK(near(seconds(segments, 2), 61));
    CHECK(near(beats(segments, 61), 2));
}

void errors_and_types()
{
    OpaqueMusicSequence sequence;
    MusicSequenceType type = 0;
    CHECK(MusicSequenceGetSequenceType(&sequence, &type) == noErr);
    CHECK(type == kMusicSequenceType_Beats);
    CHECK(MusicSequenceSetSequenceType(&sequence, kMusicSequenceType_Seconds) == noErr);
    CHECK(MusicSequenceGetSequenceType(&sequence, &type) == noErr);
    CHECK(type == kMusicSequenceType_Seconds);
    CHECK(seconds(sequence, 4) == 2);
    CHECK(beats(sequence, 2) == 4);
    CHECK(MusicSequenceSetSequenceType(&sequence, kMusicSequenceType_Beats) == noErr);
    tempo(sequence, 0, 60);
    CHECK(MusicSequenceSetSequenceType(&sequence, kMusicSequenceType_Samples) ==
        kAudioToolboxErr_InvalidSequenceType);
    CHECK(MusicSequenceGetSequenceType(&sequence, &type) == noErr);
    CHECK(type == kMusicSequenceType_Beats);

    double output = 37;
    for (double invalid : {-1.0, -std::numeric_limits<double>::infinity()}) {
        CHECK(MusicSequenceGetSecondsForBeats(&sequence, invalid, &output) == kAudio_ParamError);
        CHECK(output == 37);
        CHECK(MusicSequenceGetBeatsForSeconds(&sequence, invalid, &output) == kAudio_ParamError);
        CHECK(output == 37);
    }
    CHECK(MusicSequenceGetSecondsForBeats(nullptr, 1, &output) == kAudio_ParamError);
    CHECK(output == 37);
    CHECK(MusicSequenceGetBeatsForSeconds(nullptr, 1, &output) == kAudio_ParamError);
    CHECK(output == 37);
    CHECK(MusicSequenceGetSecondsForBeats(&sequence, 1, nullptr) == kAudio_ParamError);
    CHECK(MusicSequenceGetBeatsForSeconds(&sequence, 1, nullptr) == kAudio_ParamError);
    CHECK(MusicSequenceSetSequenceType(nullptr, kMusicSequenceType_Beats) == kAudio_ParamError);
    CHECK(MusicSequenceGetSequenceType(&sequence, nullptr) == kAudio_ParamError);
    type = kMusicSequenceType_Samples;
    CHECK(MusicSequenceGetSequenceType(nullptr, &type) == kAudio_ParamError);
    CHECK(type == kMusicSequenceType_Samples);
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double infinity = std::numeric_limits<double>::infinity();
    CHECK(std::isnan(seconds(sequence, nan)));
    CHECK(std::isnan(beats(sequence, nan)));
    CHECK(seconds(sequence, infinity) == infinity);
    CHECK(beats(sequence, infinity) == infinity);
}
}

int main()
{
    ordinary_maps();
    extreme_scaling();
    errors_and_types();
    if (failures) {
        std::fprintf(stderr, "%d music time contract failures\n", failures);
        return 1;
    }
    std::puts("PASS: production MusicSequenceTime public wrappers; native fixture/platform adapters");
    return 0;
}
