# Wave 07 — Audio Unit lifecycle, original processing and local MIDI

## 1. Investigation

Work packages 61–70 consume Wave 06's current CoreAudio link and its explicit
guest/audio limitations. The work covers AUv2 registration, discovery, lifecycle
and selector dispatch; six original processing components; and the documented
MIDI 1 client, packet, port and virtual-endpoint subset. Existing file, converter,
queue and graph implementations were preserved and compiled as part of the
complete AudioToolbox framework.

## 2. Findings

The component manager used incompatible lock ordering, invoked plugin callbacks
while locked, released borrowed CFBundle values, and assumed every CFString had
a directly accessible UTF-8 representation. The managed selector dispatcher
called through a variadic pointer, promoting Float32 arguments to double. Four
MusicDevice APIs were stubs. Enumeration could pass managed integer handles to
Carbon and incorrectly count duplicate components. Validation reported a pass
without performing validation.

CoreMIDI's generic pointer-returning stubs did not provide the public MIDI 1
signatures, packet layout or routing behavior. The old release used for linkage
also lacked availability exports required by current FFmpeg callers.

## 3. Implemented

The manager now holds a single registry mutex for bookkeeping, invokes factory,
Open and Close outside it, retains loaded bundle ownership across instances,
copies Unicode names, and includes the standard global audio-plugin directory.
It reserves an Opening record before invoking the factory. Failed Open rolls
back that record without accessing potentially freed plugin storage. Disposal
detaches the instance before Close; listener bookkeeping cleanup no longer
allocates. Managed dispatch uses typed arguments, including Float32. The four
MusicDevice entry points forward their documented selectors and preserve results.
Unsupported validation/configuration no longer reports invented success.

Six original in-process AUv2 factories implement a sine instrument, gain,
stereo pan, delay, simple two-band equalizer and compressor. Their shared kernels
use bounded storage, original mathematical tests and deterministic PCM. A
reusable C-facing host uses public AudioComponent/AudioUnit/MusicDevice APIs for
registration, configuration, events, reset and rendering. The command-line guest
host exercises those APIs and offers optional CoreAudio IOProc submission.

CoreMIDI now declares the selected public ABI correctly and implements bounded
packet construction plus process-local clients, ports, virtual sources and
destinations. A dedicated worker delivers copied packet lists. Shared owners,
active-callback draining and allocation-free retirement permit disconnect and
disposal, including callback self-removal. Enumeration, endpoint reference
contexts and selected immutable name/integer properties share the same registry.

## 4. Files

Production changes are in `src/CoreAudio/AudioToolbox/` and
`src/frameworks/CoreMIDI/`. Original fixtures and component documentation are in
`tests/maclinx/audiounit/`; packet, routing and ABI tests are in
`tests/maclinx/coremidi/`. The Linux CMake lane and guest manifest register them.
The guest builder accepts explicitly identified system include directories.
Machine-readable evidence is in `../evidence/WAVE_07_BUILD.json` and
`../evidence/WAVE_07_PCM.json`.

## 5. Public references

Apple's public AudioComponent, AudioUnit, MusicDevice and CoreMIDI API contracts,
public interface declarations, and independently derived DSP equations informed
the work. The CoreMIDI README distinguishes official documentation from an
identified mirror of Apple's public SDK declarations used for ABI facts.
The failed-Open ownership review also used the existing licensed
CoreAudioUtilityClasses plugin scaffolding already in this repository.
No external implementation was copied. No restricted source or proprietary
application material was used. Detailed URLs and provenance are in the test
documents and the three specialist reports.

## 6. Architectural decisions

Fix selector typing and lifecycle in the existing common manager. Keep the
original DSP shared between isolated mathematical tests and real AU adapters;
the Linux test path is not a substitute guest framework. Keep CoreMIDI's selected
API state in one registry and callbacks outside its mutex. Unsupported scheduling,
notification and hardware services return errors where the public API permits
them. Preserve the existing native bridge generator and dependency pins.

## 7. Commands and build inputs

```sh
cmake -S tests/maclinx -B /tmp/maclinx-contracts
cmake --build /tmp/maclinx-contracts --parallel 4
ctest --test-dir /tmp/maclinx-contracts --output-on-failure
python3 tools/compatibility/guest.py --probe component-contracts \
  --build-dir /tmp/mx-component --guest-root /path/to/identified/guest --link
python3 tools/compatibility/guest.py --probe original-au-host \
  --build-dir /tmp/mx-original-au --guest-root /path/to/identified/guest --link
python3 tools/compatibility/guest.py --probe coremidi-contracts \
  --build-dir /tmp/mx-midi --guest-root /path/to/identified/guest --link
```

Strict changed-unit/probe checks use Clang 19, the real source SDK and pinned
libc++, `-Wall -Wextra -Werror`. The coordinator compiled all 32 AudioToolbox and
all 10 CoreMIDI CMake translation units with `-Wall -Wextra`, retaining warnings
from unchanged sources. Four actual native FFmpeg bridge dylibs were generated
by the current `wrapgen` from host FFmpeg ELF exports and linked to libSystem.
Public FFmpeg 7.1.5 development headers supplied compilation interfaces.
Exact argument arrays and source/artifact hashes are recorded in the build JSON.

## 8. Passing evidence

The integrated Linux lane passes **25 CTest entries**, both normally and with its
ASan/UBSan subset. The production CoreMIDI router executes 3,520 checks using a
test-only CF string adapter; actual Darwin ABI compilation is separate. Original
DSP tests cover equations, state, events, frame bounds and partition invariance.
The generated one-second 48 kHz stereo file contains 48,000 finite samples per
channel, no full-scale/out-of-range samples and no adjacent step above the chosen
0.1 threshold. This is original-kernel execution, not AU guest execution.

Complete current AudioToolbox and CoreMIDI sources link into x86-64 Mach-O
libraries with `MH_NOUNDEFS`. The current CoreAudio library from Wave 06 is the
audio dependency. The AU lifecycle probe, original AU host, CoreMIDI probe and
previously blocked HAL rate-follow probe compile and link against this isolated
combination. Lower-level System/CF/Foundation/CoreServices dependencies still
come from the identified older public Darling release. This is not a full
current package build or runtime qualification.

## 9. Failures and corrections

Independent review rejected an initial Close-after-failed-Open cleanup because
the plugin may already have freed its interface. Bookkeeping now precedes the
factory and rollback never calls Close on unopened storage. Review then found
allocation-dependent listener cleanup could skip Close; cleanup is allocation
free and a guest allocation-failure contract pins it. Typed dispatch repairs
the Float32 promotion error. The original registration helper was reviewed for
recovery after partial registration failure. Strict compilation corrected a
width-dependent size comparison without suppressing warnings.

The first complete AudioToolbox link failed on three native bridge availability
symbols. Building the real current bridges resolved it. This also resolved the
Wave 06 AudioQueue allocation/enqueue link gap; no unresolved-symbol bypass or
success placeholder was introduced.

## 10. Not executed

No guest API assertion, bundle discovery execution, AU host render, CoreMIDI
guest callback, GUI, live sound-server stream, device MIDI, captured audio or
physical latency measurement ran. The launcher/setup blocker remains unchanged.
The optional host IOProc mode counts callback frames filled; it does not prove
drained or audible playback. Future guest execution must satisfy the builder's
exit-code and required-summary checks.

## 11. Independent review

The coordinator reviewed manager ownership, failed-Open handling, packet bounds,
callback retirement, original DSP and host geometry. The audio engineer then
independently reviewed the original AU adapters and host, identifying retryable
registration failure and clarifying scheduling/playback claims. Native packet
tests cover queued disposal, paused callback disconnect, reconnect, self-disposal,
queue capacity and atomic fan-out failure. Existing tests were not weakened.

## 12. Remaining limits

Managed AU dispatch still acquires the registry mutex; the entire public render
path is not qualified for realtime operation. Callers must serialize disposal
with active selectors. Malformed pre-Open plugin storage has no generic cleanup
allocator. Legacy Carbon Float32 argument packing remains unqualified. AUv3,
full graph execution, plugin state serialization and pre-render notification
scheduling remain outside this completed subset.

CoreMIDI is process-local and bounded, not a system MIDI server. Hardware/network
transport, creator-runloop notifications, block receive callbacks, nonzero-time
MIDISend scheduling, property mutation and asynchronous MIDISendSysex are not
implemented. Packet delivery can transport documented MIDI 1 event and SysEx
bytes without implementing every related service. x86-64 ABI is qualified by
compilation; i386 receives additional compile coverage, not execution evidence.

## 13. Dependencies and blockers

Guest execution requires a matching installed, usable Darling runtime with its
launcher privileges. Live audio additionally requires a sound server and actual
capture/drain observations. Hardware MIDI needs a native Linux transport and
device access; absence of `/dev/snd` is an environment limitation, while absence
of that transport is a source implementation gap. Full package qualification
still needs the remaining dependency submodules and existing build gate.

## 14. Work-package outcomes and next wave

| Package | Outcome |
|---|---|
| WP061 | Four MusicDevice selectors implemented and linked; guest sentinel checks pending. |
| WP062 | Six real AUv2 factories and public API host compiled/linked; no guest invocation. |
| WP063 | Lifecycle, reentrancy, ownership and typed dispatch fixes; original guest regressions prepared. |
| WP064 | Six shared original kernels execute numerical/state/partition tests under sanitizers. |
| WP065 | Native shared-kernel PCM produced and independently analyzed; AU-rendered PCM remains pending. |
| WP066 | MIDI packet ABI/builders implemented; strict Darwin C/C++ and native bounds checks pass. |
| WP067 | Bounded production client/port/endpoint registry tested natively; full framework links. |
| WP068 | Virtual routing/timestamp/lifetime tests pass; future scheduling explicitly unsupported. |
| WP069 | Linux hardware transport boundary documented; backend is not implemented. |
| WP070 | Current audio/MIDI framework and host linkage established; guest-to-backend integration blocked. |

Wave 08 can now extend the original desktop workload with graphics stress and
address documented display-link and image-buffer correctness. It must preserve
the distinction between CPU helper tests, Mach-O linkage and a rendered GUI.

## 15. Execution guidance for the next wave

Use separate ownership for display-link lifecycle, CoreVideo/CoreMedia buffer
contracts and Studio graphics. Prefer actual production helper tests only when
they isolate a meaningful contract. Compile original AppKit/CoreVideo probes
against the source SDK and link against identified dependencies. Report absent
display/GPU sessions explicitly; do not infer Metal or rendering success from
exports, compilation or CPU-only geometry tests.
