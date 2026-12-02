# Studio mixing and original integration probes

`StudioMix.h/.c` is original application code shared with `StudioAudio.cpp`.
It is not an implementation or substitute for an Apple framework. Native tests
exercise that exact helper and the existing original `OriginalDSP` engines.
The separate `studio_integration_probe.cpp` must execute with the real public
AudioUnit, AudioToolbox and CoreMIDI path before its assertions count as runtime
evidence. A source-SDK object or linked executable establishes no such result.

## Shared C helper

`MXStudioMixStereo(inputs, count, frames, output)` accepts at most 64 tracks and
4096 stereo frames per call. The engine uses its own narrower eight-track,
256-frame-slice limits. Samples are interleaved float L/R. Gain is finite in
`[0,2]`, pan in `[-1,1]`, and mute is exactly zero or one. The pan law matches
the existing original panner:

```
angle = (pan + 1) * pi / 4
left  = sum(input.left  * gain * cos(angle))
right = sum(input.right * gain * sin(angle))
```

Channels are scaled separately, with no crossfeed. Center pan attenuates each
channel by `sqrt(1/2)`; it is not unity-gain stereo balance. The engine skips the
AU panner and applies this gain/pan stage once. The sum is finite unclipped
float, so amplitudes above one or two are permitted. A result beyond `FLT_MAX`
is rejected before any output is changed. There is no implicit limiter.

Track order determines double-precision summation order. The same samples and
parameters yield bit-identical output across different block partitions on the
same build. This is not a cross-libm or cross-architecture bitwise guarantee.

All provided samples must be finite, including a nonnull muted input. A muted
null input contributes silence. Zero tracks produce silence; zero frames need
no sample/output storage but counts and parameters are still validated. Output
must be disjoint from every provided input span and the descriptor array.
Input buffers may overlap one another because they are read-only.

Validation and an overflow preflight precede stores. Failure leaves the entire
destination unchanged. Two summation passes avoid allocating a maximum-sized
scratch buffer. Bounds and numeric address-wrap checks do not prove pointer
capacity, alignment, lifetime or race freedom; the caller supplies valid storage
and keeps descriptors/samples unchanged during each call. There are no helper
allocations, locks, platform calls or I/O.

`MXStudioMeasureStereo(samples, frames, meter)` accepts up to 1,048,576 frames,
matching the prepared-buffer cap. It reports per-channel peak absolute value
and RMS using double sums of squares. Even the maximum finite float squared
and accumulated at this cap fits in double. Empty input produces zero values.
Failure preserves the meter; meter and input storage must be disjoint.

## Native verification and retained fixture

Build the helper as C and link the tests with the existing original DSP:

```sh
gcc -std=c11 -O2 -Wall -Wextra -Werror -pedantic \
  -c tests/maclinx/integration/StudioMix.c -o StudioMix.o
g++ -std=c++11 -O2 -Wall -Wextra -Werror -pedantic \
  tests/maclinx/integration/studio_mix_tests.cpp \
  tests/maclinx/audiounit/OriginalDSP.cpp StudioMix.o -lm -o studio-mix-tests
./studio-mix-tests
./studio-mix-tests --pcm studio-mix.f32le --metadata studio-mix.json
```

Both optimized and ASan/UBSan builds pass **41,216 checks**. Sanitizer flags are
`-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer`; local runs set
`ASAN_OPTIONS=detect_leaks=0` and `UBSAN_OPTIONS=halt_on_error=1`. Counts include
per-sample/repeated assertions. No LeakSanitizer result is claimed.

Tests use hand stereo vectors, radical pan coefficients, the constant-power
identity, 64-track headroom, canaries, zero/empty cases, maximum lengths,
finite/nonfinite/late-overflow rejection, overlapping ranges, address wrap and
unchanged-output contracts. A 4096-frame pattern is mixed whole and partitioned
into irregular chunks; bytes match. Independent long-double sums check meters.

The retained artifact is **raw IEEE float32 little-endian stereo**, not WAV:
8192 frames at 48000 Hz, 65536 bytes. Existing original sine engines render
440 Hz at amplitude 0.25 and 880 Hz at amplitude 0.125. The mixer applies
gain/pan `(0.5,-0.5)` and `(0.25,+0.5)`. No AudioUnit framework executes in this
native path. The existing `PCMFile.h` writer is reused without alteration.
Readback must match every sample byte and have no trailing bytes.

An independent Python reader checks metadata, finite samples, analytic sines,
radical pan coefficients, RMS and peak. Maximum analytic error is
`7.047050012976008e-9`; RMS is `[0.08205899971526685,0.03949817772745363]` and
peak is `[0.11784306913614273,0.06651575118303299]`. PCM SHA256:
`4e3ed1a1fd32d0a983cfc2a37e8faccff24dbde5c42c9fe3cdcd67b74455c0ec`.

## Actual public-API CLI

`studio_integration_probe.cpp` includes `StudioAudio.h` and the public
`ExtendedAudioFile.h`. Default execution is offline and creates an original
temporary WAV. It checks invalid engine configuration, a non-block-multiple
1025-frame render, independent sine/pan/RMS/peak expectations, invalid mutation
preserving PCM and revision, repeat-render reset, mute and stale revision,
missing-media failure without tone substitution, explicit recovery, public
WAV reload and exact EOF silence padding. A separate eight-track render reaches
approximately four in amplitude and verifies exact float-WAV sample preservation.

Export verification obtains the public ASBD and frame-length property, sets a
stereo float client format, reads in 257-frame requests with bounded actual
counts, checks EOF and guards, and compares every decoded sample exactly.
It uses no private decoder or replacement framework. It operates on one thread.

```
studio-integration-probe [--wav FILE] [--play] [--midi]
```

`--wav FILE` retains the original default two-track export at the requested
path; otherwise temporary files are removed. `--play` renders 4096 frames so
progress must exceed the engine's three 1024-frame primed buffers. The control
poll has at most 300 ten-millisecond delays and then calls Stop. The reported
`callback_frames_copied` includes priming and proves neither device drain,
audibility, hardware position nor latency. A start failure retains its OSStatus
and is labeled `start_failed`, without assuming the reason is a missing device.
Blocking public calls still need the external guest-runner deadline.

`--midi` injects note-on/off into the actual process-local CoreMIDI endpoint,
observes receipt before draining on the control thread, and verifies subsequent
rendered tone/silence. Each wait allows at most 200 ten-millisecond delays.
It does not claim physical MIDI or sample-accurate live scheduling. Capture is
an explicit untested CLI path; the engine/GUI contain the actual input route.

The CLI emits a `maclinx.studio.integration.runtime.v1` JSON result. Exit zero
with `stage=runtime,result=passed` is the success marker. Exit one means assertion
or teardown failure, two means usage error, and three means an explicitly
requested optional path was blocked. The default manifest must not add live
device flags. Compiling this program must never generate a runtime PASS record.

## Public contracts and evidence limits

Original mixing math and tests are independently authored. No proprietary
assets/binaries, restricted implementation source, CoreCrypto or disassembly
were used. The public contracts consulted for the real file probe are:

- [Extended Audio File Services](https://developer.apple.com/documentation/audiotoolbox/extended-audio-file-services).
- [ExtAudioFileRead](https://developer.apple.com/documentation/audiotoolbox/extaudiofileread(_:_:_:)): requested/returned frame counts, zero-frame EOF, client conversion and single-thread use.
- [FileLengthFrames](https://developer.apple.com/documentation/audiotoolbox/kextaudiofileproperty_filelengthframes): SInt64 frame count.
- [FileDataFormat](https://developer.apple.com/documentation/audiotoolbox/kextaudiofileproperty_filedataformat): AudioStreamBasicDescription.

Local stage evidence is under `campaign/wave10-mix/`: native.json, compile.json,
integration-compile.json, studio-mix.json and artifact-analysis.json. All four
owned/reused translation units compile as strict x86_64 source-SDK Mach-O
objects. Full executable links are root's separate integration evidence.
No guest CLI, GUI, AudioUnit framework execution, device playback/capture,
physical MIDI, Apple behavioral comparison or realtime qualification ran here.
