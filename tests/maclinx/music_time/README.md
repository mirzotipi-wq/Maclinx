# Native music sequence time contracts

`audio_music_time` compiles the production
`src/CoreAudio/AudioToolbox/MusicSequenceTime.cpp` as its own translation unit
and calls its four public conversion/type wrappers. It uses the production
`AudioToolbox/MusicPlayer.h` declarations and `MusicSequenceImpl.h` event,
track, sequence and locking definitions. No conversion algorithm is copied
into the test or implemented by a double.

## Explicit boundaries

- `host_fixture.cpp` supplies the sequence constructor solely to prepare owned
  in-memory fixtures. The production creation/disposal implementation is not
  linked. `NewMusicSequence`, track insertion, validation and graph creation
  are not exercised or claimed.
- Test helpers append complete, ordered `ExtendedTempoEvent` values using the
  actual `MusicEvent` storage. Equal-time events are appended in insertion order.
  Invalid or truncated stored events are outside this fixture contract.
- `host_shim` adapts only the CoreFoundation/basic-type declarations and the
  graph/note dependency declarations required to parse the real public header.
  The public music API, its enum values and event declarations are not shadowed.
- CoreFoundation retention/release entry points abort if reached. No fake
  ownership success is accepted; preset events are outside this target.
- This is native Linux execution with platform adapters. It is not a Mach-O
  guest execution, complete framework integration, public creation API test,
  MIDI playback test or audio hardware result.

## Assertions and provenance

Fixtures and expectations are original. They derive from tempo units and the
public [ExtendedTempoEvent documentation](https://developer.apple.com/documentation/audiotoolbox/extendedtempoevent)
and [MusicSequenceGetSecondsForBeats documentation](https://developer.apple.com/documentation/audiotoolbox/musicsequencegetsecondsforbeats(_:_:_:)).
For example, at `b` beats per minute, `b` beats must occupy 60 seconds. Exact
inverse equality is intentional for subnormal inputs, since an ordinary
absolute tolerance would incorrectly accept zero. Piecewise expectations are
explicit cumulative durations and are not computed through a round trip.

The target covers default 120 BPM, a delayed first tempo, ignored non-tempo
events, ordinary piecewise boundaries, duplicate-time ordering, minimum
subnormal/minimum normal/maximum finite tempos, representable extreme outputs,
true overflow, negative and null parameter errors with preserved output, NaN,
infinity, and sequence type changes/rejection. Default/duplicate/type and
nonfinite behavior also preserve the existing contract recorded in
`tests/src/audiotoolbox_music_sequence_time.c` and production comments, which
identify prior macOS 26.7.3 and 10.14.4 observations. This target does not claim
new macOS observations or allocation-failure coverage.

The earlier original A039/A049 scratch harness informed the cases, but its
broad replacement MusicPlayer header was removed: it had placeholder sequence
and error constants. This target gets those declarations from the real header.
No restricted source, Apple implementation, binary inspection, or external
implementation was used.

## Integration and local reproduction

The host suite includes this target with:

```cmake
include("${CMAKE_CURRENT_SOURCE_DIR}/music_time/contracts.cmake")
```

It uses the existing `maclinx_test` and `maclinx_instrument` helpers, so both GCC
and Clang lanes instrument it when `MACLINX_SANITIZERS=ON`. Run the registered
contract with:

```sh
cmake --build BUILD --target audio_music_time
ctest --test-dir BUILD -R '^audio_music_time$' --output-on-failure
```

Only in a local tracing environment where leak scanning is unavailable, prefix
the execution with `ASAN_OPTIONS=detect_leaks=0`; ASan and UBSan remain enabled.
Do not put this local environment override in CI or the CMake target.

A regression comparison can compile `git show
HEAD:src/CoreAudio/AudioToolbox/MusicSequenceTime.cpp` into an external scratch
file and substitute that file for the production source, keeping all test and
adapter files unchanged. During A062 the baseline failed 10 assertions (exit 1),
while the repaired working source passed under GCC and Clang with ASan/UBSan.
Build and run logs are retained in the assignment's external evidence directory;
no generated binaries belong in this directory.
