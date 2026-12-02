# Wave 06 — PulseAudio PCM and stream-start correctness

## 1. What was investigated

Read `docs/maclinx/waves/WAVE_05.md`, root AGENTS.md, the existing PulseAudio device/context/stream implementations, the shared HAL stream creation path and public PulseAudio/Core Audio documentation. No nested instructions apply under CoreAudio. The mature PulseAudio backend and the existing `pipewire-pulse` fallback remain in place. No restricted Apple or proprietary application material was consulted; no submodule implementation was edited.

## 2. What was discovered

Packed unsigned 24-bit samples were processed as four-byte words: the loop used the wrong stride and toggled bit 31 before masking it away instead of toggling the sample's bit 23. Existing 16/32-bit typed loads also assumed buffer alignment. Float ASBDs always selected float32, regardless of declared bit width; rates and channels narrowed before validation; planar/packet/stride inconsistencies could be accepted. The shared HAL setter also overwrote a validated 24-in-32 stride with a three-byte stride; root corrected that shared-layer defect after coordination.

`pa_stream_new` and connect failures left a C++ stream pointer that the HAL interpreted as success. PulseAudio connection acceptance is asynchronous: waiting inside the factory would deadlock its event queue. The existing serial queue and deferred destruction for an IOProc that stops itself provide the correct boundary for an independent readiness token.

## 3. What was implemented

A private standard-library-only production helper validates physical PCM layouts and converts signedness using single-byte sign-bit changes. It supports packed integer 8/16/24/32, low-aligned 24-in-32, both endiannesses, and float32 layout validation. No typed sample dereference, aliasing cast, signed arithmetic overflow, allocation or platform byte-order assumption is used. Conversion checks layout/null/partial-sample inputs before changing bytes. The unused high byte of 24-in-32 is preserved.

The ASBD-to-PA adapter now checks linearPCM, finite integral rate within PA_RATE_MAX, channels 1..PA_CHANNELS_MAX, one frame per packet, coherent nonzero frame/packet bytes, zero reserved field and supported flags before narrowing. It rejects float64, planar/fractional/high-aligned layouts and contradictory signed/float or packed/padded descriptions. Omitted packed flags are accepted when physical stride implies packing, matching the public Core Audio rule. Device refresh preserves sample container width.

Factories now reject immediate stream creation/connect failure. Accepted asynchronous connections install a state callback: only PA_STREAM_READY enables the stream. `AudioDeviceStart` waits outside the PA queue for a shared readiness token, up to ten seconds for that wait. Failure, cancellation or expiry returns kAudioHardwareNotRunningError and removes only the stream with that token; a concurrent replacement using the same IOProcID is preserved. Immediate factory failure reaches the existing kAudioHardwareBadStreamError path. Same-PA-queue start returns kAudioHardwareIllegalOperationError instead of blocking its own completion source. Stop completes pending tokens as failed, detaches object callbacks, and retains the existing creating-stream cleanup and deferred self-stop deletion behavior.

Input rejects incomplete server frames and preallocates exactly one validated block of scratch storage before connecting. Each captured piece is copied or filled as a transport-format hole into that existing block before signedness conversion; callback processing never resizes the vector or allocates scratch for the server backlog. Allocation failure during start becomes a failed stream creation. The production PAPCMCopyInputBlock helper enforces scratch capacity before copying/filling.

Output zeroes its borrowed block before invoking AudioDeviceIOProc and ignores the callback's documented unused return value. It checks the borrowed block pointer, exact block length, buffer count and channels before conversion/submission, and never submits after self-stop. Buffer-attribute multiplications are checked for overflow. Existing cork operations now release their returned operation references. The internal fourth shared_ptr listener-owner argument is forwarded in the PADevice override, coordinated with root's listener fix; no public C signature changed.

## 4. Which files were modified

Under `src/CoreAudio/CoreAudio/pulse/`:

- New: `PAPCM.h`, `PAPCM.cpp`, `PAStreamStart.h`, `tests/PAPCMTest.cpp`, `tests/PAStreamStartTest.cpp`.
- Modified: `AudioHardwareImplPA.cpp`, `AudioHardwareImplPADevice.h/.cpp`, `AudioHardwareStreamPA.h/.cpp`, `AudioHardwareStreamPAInput.h/.cpp`, `AudioHardwareStreamPAOutput.h/.cpp`, `PADispatchMainLoop.h`.

Root owns production/host-test CMake registration, the base HAL/listener edits and commits. This worker did not edit CMake or the PipeWire backend. Existing unused parameter names and C++ zero aggregate initializers were adjusted only as needed for strict compilation without warning suppression.

## 5. Public references used

- PulseAudio sample formats, packed 24-bit and24-in-32: https://www.freedesktop.org/software/pulseaudio/doxygen/sample.html
- PulseAudio's ignored upper byte of 24-in-32: https://www.freedesktop.org/projects/pulseaudio/Documentation/User/SupportedAudioFormats/
- PulseAudio limits/sample definitions: https://www.freedesktop.org/software/pulseaudio/doxygen/sample_8h.html
- PulseAudio stream creation, asynchronous state callbacks, connect result, borrowed write buffer and frame alignment: https://www.freedesktop.org/software/pulseaudio/doxygen/stream_8h.html
- PulseAudio READY/FAILED/TERMINATED definitions: https://www.freedesktop.org/software/pulseaudio/doxygen/def_8h.html
- Apple AudioDeviceIOProc fixed-PCM metadata, zeroed output storage and unused return value: https://developer.apple.com/documentation/coreaudio/audiodeviceioproc.md
- Apple ASBD fields and packet/frame meaning: https://developer.apple.com/documentation/coreaudiotypes/audiostreambasicdescription
- Apple implied packed layout: https://developer.apple.com/documentation/coreaudiotypes/kaudioformatflagispacked
- Apple high/low-aligned sample placement: https://developer.apple.com/documentation/coreaudiotypes/kaudioformatflagisalignedhigh
- Apple reserved-field requirement: https://developer.apple.com/documentation/coreaudiotypes/audiostreambasicdescription/mreserved
- Apple PCM frames per packet: https://developer.apple.com/documentation/coreaudiotypes/audiostreambasicdescription/mframesperpacket

These are public contracts, not copied implementation material. Fixtures and helper implementations are original.

## 6. Architectural decisions

Keep transport/context/device policy in the existing PA backend. Put byte-layout logic in a small private portable helper called by actual production paths, making host tests meaningful without pretending to run a CoreAudio framework. Keep connection readiness separate from C++ object lifetime with a shared completion token; do not hold a stream pointer while the caller waits. Queue-serialized identity comparison during rollback prevents an expired attempt from deleting a retry. All stream operations remain on the existing PA queue; condition-variable waiting is outside it. No backend selection, default device routing or PulseAudio-versus-PipeWire fallback was changed.

## 7. Commands executed

All commands below ran from the repository after `source /workspace/scratch/e9123e96c05b/campaign/env.sh`.

```sh
clang++ -std=c++17 -Wall -Wextra -Werror -O2 src/CoreAudio/CoreAudio/pulse/tests/PAPCMTest.cpp src/CoreAudio/CoreAudio/pulse/PAPCM.cpp -o /workspace/scratch/e9123e96c05b/campaign/runtime/PAPCMTest
/workspace/scratch/e9123e96c05b/campaign/runtime/PAPCMTest
clang++ -std=c++17 -Wall -Wextra -Werror -g -O1 -fno-omit-frame-pointer -fsanitize=address,undefined src/CoreAudio/CoreAudio/pulse/tests/PAPCMTest.cpp src/CoreAudio/CoreAudio/pulse/PAPCM.cpp -o /workspace/scratch/e9123e96c05b/campaign/runtime/PAPCMTest-sanitized
ASAN_OPTIONS=detect_leaks=0 /workspace/scratch/e9123e96c05b/campaign/runtime/PAPCMTest-sanitized
clang++ -std=c++17 -pthread -Wall -Wextra -Werror -O2 src/CoreAudio/CoreAudio/pulse/tests/PAStreamStartTest.cpp -o /workspace/scratch/e9123e96c05b/campaign/runtime/PAStreamStartTest
/workspace/scratch/e9123e96c05b/campaign/runtime/PAStreamStartTest
clang++ -std=c++17 -pthread -Wall -Wextra -Werror -g -O1 -fno-omit-frame-pointer -fsanitize=address,undefined src/CoreAudio/CoreAudio/pulse/tests/PAStreamStartTest.cpp -o /workspace/scratch/e9123e96c05b/campaign/runtime/PAStreamStartTest-sanitized
ASAN_OPTIONS=detect_leaks=0 /workspace/scratch/e9123e96c05b/campaign/runtime/PAStreamStartTest-sanitized
```

Each of `PAPCM`, `AudioHardwareStreamPA`, `AudioHardwareStreamPAInput`, `AudioHardwareStreamPAOutput`, `AudioHardwareImplPA`, and `AudioHardwareImplPADevice` was compiled with this exact flag set, replacing NAME with that unit:

```sh
clang++ -std=c++17 -target x86_64-apple-macos11.0 -D__DARWIN_ONLY_UNIX_CONFORMANCE=1 -isysroot Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk -isystem src/external/libcxx/include -stdlib=libc++ -I/workspace/scratch/e9123e96c05b/toolchain/native/usr/include -Isrc/CoreAudio/include -Isrc/frameworks/CoreServices/include -fblocks -Wall -Wextra -Werror -c src/CoreAudio/CoreAudio/pulse/NAME.cpp -o /workspace/scratch/e9123e96c05b/campaign/runtime/NAME-wave06.o
```

`file` independently identified all six outputs as Mach-O 64-bit x86_64 objects. `git diff --check` and direct new-file whitespace checks were performed. Final strict compilation contains no `-Wno-*` flags.

## 8. Tests passed

PAPCM optimized and ASan/UBSan runs each passed 12,730 checks. Explicit fixed byte patterns cover extrema, midpoint, odd packed 24-bit sample counts, both endiannesses and nonzero padded 24-bit canaries. Independent arithmetic signed/unsigned encoding of generated sine fixtures agrees with production conversion.480 combinations cover 44.1/48/88.2/96 kHz fixture generation, mono/stereo, five integer storage layouts, both endiannesses and 32/64/128/256/512/1024-frame partitions. Whole-buffer and partitioned results agree, and inverse conversion restores the original including surrounding/padding bytes. Rejection tests prove malformed layouts, null nonempty buffers and partial samples do not modify data. Additional production input-copy tests reuse one bounded scratch block across a larger fragment, preserve source bytes and surrounding canaries, reject insufficient capacity without modification, and verify U8/integer/float hole initialization and subsequent signedness conversion. These test the actual portable copy/conversion helpers; they do not execute a real PulseAudio callback.

PAStreamStart optimized and ASan/UBSan runs passed completion, timeout-status, first-terminal-result, multiple waiter, cancellation and token-lifetime tests. These tests explicitly distinguish timeout from cancellation. They test the production token only, not a fabricated sound server or the entire HAL cleanup path.

Six current-source production units compiled to actual Mach-O objects under Clang 19.1.7 with -Wall -Wextra -Werror. No warning was suppressed in the final result.

## 9. Tests failed

Initial strict compile attempts failed on existing unused argument names and missing-field aggregate warnings; these were corrected using unnamed parameters and equivalent empty C++ aggregate initialization. Intermediate PADevice compilation was blocked while its coordinated fourth listener parameter preceded root's base-header update, and by a missing explicit CoreServices include path. Both resolved before the final strict compile. No helper test assertion failed. No guest/device test ran, so there is no runtime audio PASS/FAIL observation.

## 10. Tests that could not be executed / environment

Current CoreAudio framework linkage/execution and an actual PA server session were unavailable in this work. The standard installed guest root remains unavailable; earlier public-release fixture linkage does not validate these new current-source framework changes. Actual device formats, immediate/asynchronous server rejection, self-stop and concurrent retry at the HAL boundary, pipewire-pulse fallback, capture/playback and listener behavior remain pending executable integration checks. LeakSanitizer is disabled in the sanitizer runs because root had already established the environment's ptrace restriction; AddressSanitizer and UndefinedBehaviorSanitizer are enabled.

## 11. Regressions introduced and resolved

Inspection during implementation found that insisting on an already frame-aligned stored default byte buffer would reject otherwise valid packed 24-bit after a format change. The existing floor-to-whole-frame behavior was retained, with zero-frame and multiplication-overflow rejection, rather than changing default buffer policy. The base ASBD stride recomputation defect was handed to root for correction at its shared layer. New tests exercise malformed lengths and partition boundaries without relaxing any inherited assertions.

Independent review of root's listener patch identified a new allocation during removal: retained.reserve() could throw after the block wrapper had already erased its bookkeeping. A fail-next-operator-new harness linked to the actual registry reproduced `bad_alloc=1 still_registered=1`. Root changed storage to lists and spliced retired entries under the mutex, releasing them afterward. The same independent harness then reported `bad_alloc=0 still_registered=0`, exit0. Root is retaining that regression in committed host coverage. No additional blocking ownership/ABI issue was found in the reviewed normal snapshot, self-removal, pending add/remove race, queued-block or PA forwarding paths.

Root/DSP cross-review also identified callback scratch growth and inherited handling of IOProc return status. Scratch preallocation and the public unused-status/zeroed-output contract are now implemented; all six production units were recompiled after these changes and root's final listener header update. Touched dump/debug remnants were removed.

## 12. Remaining limitations

The ten-second deadline applies to the readiness condition wait, not the entire AudioDeviceStart call: context connection has its own existing wait and queue synchronization can still be delayed by a client IOProc. Same-queue start is explicitly unsupported instead of synchronously deadlocking. No reconnect/recovery system was added for server loss after establishment; existing running-state/listener reconciliation after later server failures still requires live integration work. Input scratch is now preallocated before connection, but this does not qualify the entire callback stack as allocation-free or realtime safe. PulseAudio internals, realtime scheduling, callback timing guarantees and format mutation concurrent with active I/O remain unqualified.

PCM fixtures use several sample rates to verify byte/frame partition invariance; they do not measure a device, resampling quality, physical latency, jitter or end-to-end audio quality. Float64, planar, high-aligned and fractional fixed-point formats remain unsupported by this direct PA path and now fail validation. The portable token tests do not prove the complete real event-loop lifecycle under failure. No full professional audio compatibility claim is made.

## 13. Dependencies and useful existing tests

The new helpers/tests require only the standard C++ library and threads. Actual framework objects require the source SDK, pinned libc++ headers and public PulseAudio headers from the locally extracted development package. No third-party library was added. Root integrates PAPCM.cpp into the production source list and registers both host tests. Existing PADeviceInfo/PADeviceRegistry/AURingBuffer/MixerSum tests remain useful independent regressions.

## 14. Recommended next-wave assignments

Use the preserved PulseAudio backend and later AU host workload to run controlled callback/PCM tests on a real session when available. Cover immediate connect failure, missing sink/source asynchronous rejection, cancellation before READY, timeout then retry with the same IOProcID, self-stop, input holes and format changes. Verify playback/capture through both a PulseAudio server and pipewire-pulse. Keep native PipeWire qualification separate. Obtain actual timing data before making scheduling or latency claims.

## 15. How the next wave should perform those tasks

Build and install current CoreAudio through the coordinated guest workflow, preserving current-source object evidence separately from older-release link fixtures. Use original deterministic input and capture output to the existing diagnostics tooling with explicit requested-versus-measured rates/buffers. Run each failure/lifecycle scenario with a process watchdog and retain logs showing the actual status and final marker. Require device/server evidence before upgrading capability inventory confidence. Investigate any discrepancy at the responsible HAL/transport layer; do not mask it in the Studio application or introduce app-specific behavior.
