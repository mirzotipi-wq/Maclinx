// Synthetic creation boundary: this target does not link MusicSequence.cpp or
// test NewMusicSequence, track insertion, disposal, or AUGraph construction.
#include "MusicSequenceImpl.h"
#include <cstdio>
#include <cstdlib>

OpaqueMusicSequence::OpaqueMusicSequence()
{
    tempoTrack.sequence = this;
}

// AUPreset events are outside the fixture. Fail if a future test crosses this
// boundary rather than silently pretending to retain/release platform objects.
extern "C" const void* CFRetain(const void*)
{
    std::fputs("unexpected CoreFoundation retain in tempo fixture\n", stderr);
    std::abort();
}
extern "C" void CFRelease(const void*)
{
    std::fputs("unexpected CoreFoundation release in tempo fixture\n", stderr);
    std::abort();
}
