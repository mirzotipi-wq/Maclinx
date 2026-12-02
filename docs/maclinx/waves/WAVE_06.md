# Wave 06 — CoreAudio correctness and truthful audio validation

## 1. Investigation

Work packages 51–60 consume the compiled Studio app and Wave 01 audio findings.
Reviewed listener ownership, ASBD geometry, signed PCM conversion, stream startup,
callback buffers, the experimental PipeWire clock/pump, and inherited HAL scripts.

## 2. Findings

The listener registry copied raw contexts into delivery snapshots, while block
removal could free them. An independent ASan reproducer observed the resulting
use-after-free. The older hardware-listener adapter avoided that race by leaking
removed records. Packed 24-bit conversion incorrectly used 32-bit sample access.
Stream connection requests could report success before the server accepted them.
PipeWire sample time used seconds and summed concurrent stream progress.
Several inherited test paths accepted empty successful output or invalid times.

## 3. Implemented

Internal listener owners survive delivery snapshots; removal retires list nodes
without allocation and releases owners outside locks. The public C ABI is
unchanged, and the ownership bridge is hidden in the linked Mach-O image.
Block add/remove races use unique registration identity; legacy listener records
are reclaimed. Base HAL preserves validated physical sample stride, rejects
unimplemented clock/scheduled-start operations, detaches stopped streams before
callbacks, and pairs array allocation with array deletion.

PulseAudio validates integral rates and exact storage before narrowing fields,
converts 8/16/24/32-bit signedness using byte access, and handles packed/padded
24-bit layouts correctly. Immediate and asynchronous start failures propagate;
the readiness wait occurs outside the event queue. Capture conversion reuses one
preallocated block. Both backends clear output before IOProc delivery, preserve
fixed PCM geometry, and avoid submitting more audio after self-stop.

PipeWire validates its supported native interleaved float32 layout, reconciles
the advertised/requested 64–4096-frame interval, rejects active renegotiation,
starts its pump after derived construction, and joins outside the registry lock.
Its software progress uses the furthest stream endpoint in frame units. Clock
queries reject stopped devices and honor requested representation flags.

## 4. Files

Production changes are in `src/CoreAudio/CoreAudio/`, with private PA/PW helpers
and focused tests beside their implementations. The inherited suite remains in
`tests/coreaudio/`; its runner, fixture ownership, three C probes and rate-follow
capture script are hardened. `tests/maclinx/coreaudio/` adds a current-source
base HAL guest driver, actual-script regressions and an evidence matrix.
The shared guest manifest and Linux CMake lane register these tests.

## 5. Public references

Apple's public AudioObject listener, AudioDeviceIOProc, AudioTimeStamp and ASBD
contracts; PulseAudio sample/stream documentation; and PipeWire format/time/thread
documentation informed the changes. Exact references are in the backend test
READMEs and the three Wave 06 evidence reports. All new fixtures and helpers are
original. No proprietary application or restricted source was used.

## 6. Decisions

Retain PulseAudio and `pipewire-pulse`; native PipeWire stays experimental and
disabled by default. Keep ownership in the lowest common listener registry,
preserving backend notification setup through virtual overrides. Do not invent
hardware clocks. Reuse inherited HAL tests and correct their result accounting.
Host helper execution, full framework linkage, guest playback and hardware
measurements remain separate evidence categories.

## 7. Commands

```sh
cmake --build /tmp/maclinx-contracts --parallel 4
ctest --test-dir /tmp/maclinx-contracts --output-on-failure
python3 tools/compatibility/guest.py --probe coreaudio-base \
  --build-dir /tmp/mx-audio-base --guest-root /path/to/guest --link
python3 tools/compatibility/guest.py --probe hal-output-latency \
  --build-dir /tmp/mx-audio-latency --guest-root /path/to/guest --link
python3 -m unittest discover -s tests/maclinx -p 'test_*.py'
```

Changed production units were separately compiled with Darwin Clang 19, the
source SDK/pinned libc++, `-Wall -Wextra -Werror`, and genuine public PA headers.
The coordinator also compiled **all 19 default CoreAudio translation units** from
the CMake source list and linked them with LLD against the identified public
release's libSystem, libc++, Pulse bridge, objc, CoreFoundation and Foundation.
That manual framework build used `-Wall -Wextra` and retained warnings from
unchanged sources; it is distinct from the strict changed-unit checks.

## 8. Passing evidence

The Linux lane passes **23 CTest entries**, both normally and with the configured
ASan/UBSan subset. The PCM helper executes 12,730 checks and the PW helpers 58,606;
these are individual checks, not thousands of independent tests or live devices.
Thirteen isolated script regressions exercise the real shell scripts using fake
external commands; they establish result/ownership handling only.

The complete default CoreAudio source links to a real x86-64 Mach-O shared
library with no unresolved symbols. The current base HAL driver and two inherited
HAL probes compile and link. This is a **current CoreAudio source link using
older-release dependencies**, not a complete current guest installation.
Five optional PW production units also compile strictly; that does not establish
a full native-PipeWire framework link or server execution.

## 9. Failures and corrections

Independent review caught an allocation in the first listener-removal fix.
A fail-next-allocation test reproduced an exception leaving a registration.
List splicing removed that allocation; the committed regression now passes.
Strict compilation exposed unused parameter names/optional static functions and
C++ aggregate warning issues; these were corrected without warning suppressions.
The rate-follow C probe compiles, but its older-release link fixture lacks
`AudioQueueAllocateBuffer` and `AudioQueueEnqueueBuffer`. Current source declares
and defines both; this is a release-fixture link blocker, not proof those current
implementations are missing. No unresolved-symbol workaround was added.

## 10. Not executed

No guest HAL assertion, live audio server, device enumeration, capture, playback,
hotplug, full duplex, scheduling policy, sustained timing, drift or physical
latency measurement ran. The guest setup blocker from Wave 04 remains. Requested
rates/buffer sizes in helper matrices are test inputs, not device qualifications.

## 11. Review and regression controls

The audio worker independently reviewed central listener lifetime and reproduced
the allocation-failure regression. The coordinator reviewed both backends.
Review also moved input allocation out of callbacks and reconciled IOProc return
handling with the documented unused result. The desktop worker fixed NaN/stale
latency observations, atomic publication, UID ownership, missing completion
markers and fixture cleanup ownership. Existing assertions remain strict.

## 12. Limits

The PA ten-second readiness timeout does not bound every preceding connection
operation. PW software position is not a hardware-correlated clock; rate epochs,
xruns and physical delay remain unqualified. Its self-stop reaper still creates
a thread, and teardown/disconnection need live lifecycle testing. The wider HAL
is not certified race-free or realtime-safe by these bounded corrections.

## 13. Dependencies

Live validation needs a matching installed guest and an isolated sound server.
Physical/round-trip claims need appropriate hardware and loopback measurements.
The rate-follow program additionally needs a guest AudioToolbox containing its
declared AudioQueue functions. All original dependency gitlink pins remain intact.

## 14. Next work

Wave 07 builds on this explicit audio boundary: repair AudioComponent lifecycle
and MusicDevice dispatch, add six original AUv2 test plugins/host, implement a
bounded documented CoreMIDI subset, and validate independently generated PCM.

## 15. Continuation instructions

Keep AudioToolbox, original plugins and CoreMIDI ownership separate. Use the
existing component dispatch/layering rather than a private shortcut. Compile
actual guest interfaces and keep portable DSP output distinct from guest AU/HAL
execution. Preserve missing link symbols and runtime blockers in reports instead
of weakening success criteria.
