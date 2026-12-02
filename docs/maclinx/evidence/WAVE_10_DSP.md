# Wave 10 — shared Studio mixing and actual API integration probe

## 1. Investigated

Read WAVE_09.md, original DSP/AUv2 host, PCM writer, model limits and the new
StudioAudio C interface. Coordinated eight-track engine limits, 256-frame AU
slices, finite unclipped stereo data and revision semantics. Verified public
Extended Audio File read/format/length contracts and independently reviewed the
model, UI and engine source.

## 2. Discovered

The application needed one shared gain/pan/mix/meter implementation so native
arithmetic tests and the real engine exercise identical application code. The
existing panner uses constant-power cosine/sine gains, so center pan attenuates
each channel by sqrt(1/2). Applying the AU panner and helper pan would apply it
twice. Review also found XML escaping could produce an unreadable project and
MIDI receipt could authorize rendering before event application; both owners
corrected those issues.

## 3. Implemented

Original C StudioMix helper with bounded stereo summation, finite gain/pan/mute
validation, double intermediates, unclipped float output, overlap/address-wrap
checks, overflow preflight and complete destination preservation on failure.
The helper allocates nothing and takes no locks. Metering reports per-channel
RMS/peak over full prepared buffers. Block partitioning preserves output bytes.

Added independent native hand/math/guard/failure tests and a deterministic raw
PCM fixture through the existing OriginalDSP and PCMFile writer. No new synth
or codec was introduced. Added a separate genuine public-engine CLI with
offline render/revision/reset/mute/file/reload/headroom assertions and optional
bounded playback/MIDI paths. Compilation does not execute those assertions.

## 4. Files modified

New repository files under tests/maclinx/integration: StudioMix.h/.c,
studio_mix_tests.cpp, studio_integration_probe.cpp and MIXING.md. StudioAudio,
model/UI, OriginalDSP/AUv2, top CMake, manifest and packaging stay with their
owners. No framework source or shared synth was changed by this work; no
commits made by this agent. Detailed review: WAVE_10_DSP_REVIEW.md.

## 5. Public references and provenance

Original implementation/tests use application requirements and elementary
constant-power/RMS mathematics. Existing original project DSP/PCM code is
reused. No restricted Apple source, CoreCrypto, proprietary binary/asset,
instruction inspection or external implementation was used. ABI declarations
come from the actual source SDK; primary documentation consulted:

- [Extended Audio File Services](https://developer.apple.com/documentation/audiotoolbox/extended-audio-file-services).
- [ExtAudioFileRead](https://developer.apple.com/documentation/audiotoolbox/extaudiofileread(_:_:_:)): actual frame counts, zero-frame EOF, client conversion and single-thread use.
- [FileLengthFrames](https://developer.apple.com/documentation/audiotoolbox/kextaudiofileproperty_filelengthframes): SInt64 frame count.
- [FileDataFormat](https://developer.apple.com/documentation/audiotoolbox/kextaudiofileproperty_filedataformat): public ASBD property.

## 6. Architectural decisions

The helper accepts 64 tracks/4096 frames; the engine uses eight tracks/256-frame
slices. Measurement supports 1,048,576 frames. The engine applies gain/pan once
in StudioMix and skips its AU panner. No limiting or normalization is implied;
amplitudes above one/two are valid until float overflow.

Two bounded summation passes validate every output before writing, avoiding heap
allocation and a large stack temporary. Caller-owned buffers/descriptors stay
stable during the call. Native helper tests remain separate from actual public
AudioUnit/AudioToolbox integration. No new library dependency was needed.

## 7. Commands executed

Exact arguments, logs, eight source/doc hashes and four object hashes are in
campaign/wave10-mix/report.json. From repository root:

```sh
gcc -std=c11 -O2 -Wall -Wextra -Werror -pedantic \
  -c tests/maclinx/integration/StudioMix.c -o StudioMix.o
g++ -std=c++11 -O2 -Wall -Wextra -Werror -pedantic \
  tests/maclinx/integration/studio_mix_tests.cpp \
  tests/maclinx/audiounit/OriginalDSP.cpp StudioMix.o -lm -o studio-mix-tests
./studio-mix-tests
./studio-mix-tests --pcm studio-mix.f32le --metadata studio-mix.json
```

ASan/UBSan replaces optimization with -O1 -g and adds
-fsanitize=address,undefined -fno-omit-frame-pointer. Runs set
ASAN_OPTIONS=detect_leaks=0 and UBSAN_OPTIONS=halt_on_error=1. Command deadlines
are 90 seconds, fixture generation 30 seconds. No warnings suppressed.

After sourcing campaign/env.sh, strict Clang19 source-SDK builds use:

```sh
clang -target x86_64-apple-macos11.0 -isysroot <source-SDK> \
  -std=c11 -O2 -Wall -Wextra -Werror -pedantic \
  -D__DARWIN_ONLY_UNIX_CONFORMANCE=1 -c <source> -o <object>
```

C++ uses clang++, -std=c++11, -isystem src/external/libcxx/include and
-stdlib=libc++; the CLI adds -fblocks. The separately owned engine requires
C++17. LLVM --file-header confirms an x86_64 Mach-O relocatable CLI object.
Metadata is not instruction inspection. Root owns final executable links.

## 8. Tests passed

Optimized GCC and ASan/UBSan each pass **41,216 checks**: hand stereo vectors,
five radical pan coefficients, power identity, 64-track amplitude 128,
zero/empty cases, 4096-frame irregular partition invariance, immutable inputs,
complete output preservation for late nonfinite/overflow failures, invalid
counts/parameters, range overlap/address wrap and finite FLT_MAX metering.
Full 1,048,576-frame silence measurement also passes.

Native original DSP/helper output has **8192 stereo frames at 48000 Hz, 65536
raw f32le bytes**. Readback matches all mixed bytes. Independent Python
unpack/math.fsum analysis passes metadata and sample checks:

| Measure | Left | Right |
| --- | ---: | ---: |
| Maximum analytic absolute error | 7.047050012976008e-9 | 5.297523447689301e-9 |
| RMS | 0.08205899971526685 | 0.03949817772745363 |
| Peak | 0.11784306913614273 | 0.06651575118303299 |

PCM SHA256: `4e3ed1a1fd32d0a983cfc2a37e8faccff24dbde5c42c9fe3cdcd67b74455c0ec`.
This is native original DSP/helper output, **not AudioUnit guest output**.

All four strict source-SDK objects pass:

| Source | Object bytes | SHA256 |
| --- | ---: | --- |
| StudioMix.c | 2912 | `9633df2f6fe88b91d31bb3ec4e4eddf6f34914f1ac8ab470f02e0b66f0d5b7c7` |
| studio_mix_tests.cpp | 32960 | `41c7d76b16e9fe15edb87e8698621d06dc7b827e04499b4336c855f6a9304854` |
| OriginalDSP.cpp (reused unchanged) | 10448 | `cacf2115adc29433c50552754aceed96b94014afe3c254e5cea776bbe66e3cd5` |
| studio_integration_probe.cpp | 29216 | `b712b09fbe3c94062e7e60fec5a5b4b505b73f6bdf03d0f8a82d06d3bd623288` |

Root's six-source actual engine CLI also compiled/linked successfully against
the current link root; its report explicitly says guest_execution=not_performed
and behavior_validated=false. Linked executable SHA256:
`1fec2216f0e3e81d3d116815369c1f1f48d9892d11352d4a495865576aec4cc9`.
Source hashes in that build include this final CLI and mixer. Root separately
reports 32 integrated native targets and 151 Python tests passing.

## 9. Tests failed

No final numerical, sanitizer or strict compile failure. Initial optimized
GCC rejected potentially uninitialized span bookkeeping under -Werror; explicit
zero initialization resolved it without suppression. The initial diagnostic is
retained in native-initial.json. No ASan/UBSan findings; LeakSanitizer was
disabled locally and is not claimed.

## 10. Tests not executed

No guest CLI/GUI ran. No actual AudioUnit framework render, WAV public-API
runtime round trip, queue playback, captured device input or physical MIDI ran
here. Genuine CLI assertions remain executable test code, not runtime PASS
evidence. No realtime/latency/throughput, 32-bit, cross-libm bitwise or allocation
fault qualification was attempted.

## 11. Regressions resolved and independent review

Root reviewed StudioMix range/numerical behavior without an actionable finding.
Audio peer review confirmed engine expectations and caught the same CLI MIDI
receipt/drain race found during this agent's engine review. Final CLI observes
receipt before control processing.

This agent found the model's oversized XML publication and UI's post-drain MIDI
receipt race. Desktop implemented a bounded serialized write plus an original
regression, and an applied-receipt lower bound for render/timer gates. Both
fixes were re-read. Engine/graphics lifetime review found no additional
actionable source defect. Details: WAVE_10_DSP_REVIEW.md.

Playback copy counts include initial manual buffer priming. The optional CLI
renders 4096 frames to exceed three 1024-frame initial buffers, requiring later
framework callback work for its copy-progress assertion. It still makes no
physical playback or drain claim.

## 12. Remaining limitations

The helper is stereo application math, not a mixer AudioUnit or framework
compatibility implementation. Input/output spans must be disjoint. Numeric
address checks cannot prove capacity/alignment/lifetime; callers own valid
storage and serialization. No smoothing, automation timeline, resampling,
limiter, speaker routing or arbitrary channel layout was added.

Native PCM proves original math and serialization only. CLI runtime must be
executed separately. Optional MIDI is process-local note on/off for the next
offline render. Optional play reports copied frames including priming, not
audible frames, hardware clocks or latency. The real capture route is in the
separate engine/GUI lane and remains unexecuted. Blocking public APIs still
require an external deadline.

## 13. Dependencies blocking further progress

No owned source/native/object/link blocker remains. Root has linked the actual
engine CLI and signed/page-verified full Studio; these are separate build stages.
A coherent runnable guest and working display/audio session remain necessary
for runtime qualification. Existing launcher/lower-runtime constraints are not
resolved by host arithmetic, a valid signature or symbol availability.

## 14. Integration assignments

Root owns native studio_mix CMake (registered), genuine CLI manifest (registered),
final framework/application links, packaging, evidence integration and commits.
Default CLI has no arguments and requires exit zero plus this marker prefix:

```text
{"schema":"maclinx.studio.integration.runtime.v1","stage":"runtime","result":"passed"
```

Exit one means failure, two usage error, three an explicitly requested optional
capability blocked. Keep --play/--midi out of the default manifest. Never
synthesize a runtime marker from successful compilation/linking.

## 15. How to continue

Owned helper/test/CLI sources are frozen. Final CLI source SHA256:
`b5fe1b2e4aec11906fb6b6fdb17d1a19ea6664211d42e7f6c817c7f5fdf95064`.
Other hashes/commands are in campaign/wave10-mix/report.json. Refresh only
affected evidence if a concrete source correction occurs. When the guest runs,
execute the default CLI first with a bounded runner, retain real failure stages,
then separately opt into virtual MIDI/device work. Keep native, compile, link,
load, runtime assertions and physical I/O evidence distinct in the final report.
