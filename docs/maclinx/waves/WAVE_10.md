# Wave 10 — Studio integration and release engineering

This wave consumes the current AudioToolbox/CoreAudio/CoreMIDI links, corrected
numerical/media contracts and explicit runtime blockers from Waves 6–9. Three
reusable independent workers owned application audio, desktop/model and
mixing/integration probes; the coordinator owned builds, review, inventory,
reconciliation and publication. All 100 packages have individual outcomes.

## 1. What was investigated

Reviewed the existing original Studio model and AppKit/graphics workload, the
original AUv2 plugins and host, public file/queue/MIDI interfaces, callback
ownership, external media persistence, bounded audio storage and release gates.
Rechecked every earlier package against its actual evidence before closeout.

## 2. What was discovered

The previous Studio workload exercised desktop/graphics APIs but did not connect
its tracks to the public audio pipeline. A larger valid project model could not
be silently mapped into a compact audio engine. Queue priming could populate a
short render without any asynchronous callback, so copied-frame counts needed
precise labels. MIDI receipt and control-thread application are distinct events.
XML escaping could expand individually valid media paths beyond the project's
readable file-size limit.

## 3. What was implemented

An application-local C interface connects Studio to a C++ engine using public
AudioUnit, AudioToolbox and CoreMIDI APIs. Each offline render creates fresh
original hosts, renders sine or imported media through original gain/delay/EQ/
compressor units, applies gain/pan once with the shared stereo mixer, measures
finite PCM and publishes the buffer transactionally. File import checks actual
returned PCM geometry and capacity. Float32 WAV export uses public file APIs,
checks writes/closes and atomically publishes a sibling temporary file.

Render-ahead playback and bounded recording use preallocated application
buffers. Control work stops/drains/disposes queues; failed teardown retains
callback ownership for retry. MIDI callbacks enqueue bounded note messages;
serialized control work applies them to the next render. The UI exposes
load/render/export/play/stop/record/capture-save and virtual MIDI actions, actual
errors and owned previews of rendered or stopped capture data.

Version 1 projects remain unchanged when no media reference exists. Version 2
adds optional immutable absolute media paths, including missing references.
Unavailable media blocks rendering until repaired or explicitly cleared. The
writer rejects serialized XML exceeding the reader's limit before replacing a
destination. Original GUI/model assertions remain and new integration assertions
cover media persistence, failure preservation and actual-buffer previews.

## 4. Which files were modified

New engine, mix helper, buffer helper and genuine framework CLI sources live in
`tests/maclinx/integration`. The existing Studio AppKit/model/graphics sources
were extended. The native CMake suite and guest manifest register the real
sources. Root documentation, the capability/dependency inventory and all 100
package outcomes were reconciled. No production framework shortcut, submodule
pin, crypto component or proprietary application input was added.

## 5. Which public references were used

The specialist reports and integration documentation link public Apple
AudioQueue, AudioFile/ExtAudioFile, AudioUnit, CoreMIDI, Foundation property-list,
AppKit and graphics contracts. The mix oracle uses the public sine definition
and constant-power pan equations. Existing licensed original AU/DSP sources
are reused. No external implementation was transcribed.

## 6. Which architectural decisions were made

Keep this an original API workload, with lower framework behavior reached
through its public interfaces. The engine supports at most eight tracks,
1,048,576 stereo frames per buffer and 64 MiB input files; unsupported project
sizes remain valid documents and produce a visible audio limitation.
All file I/O, AU rendering and allocation are serialized control work.
Application callbacks only validate/copy preallocated bytes, enqueue and update
lock-free counters; no claim is made about hard real-time framework internals.
Playback and recording are exclusive. MIDI affects a later offline render.

## 7. Which commands were executed

[WAVE_10_BUILD.json](../evidence/WAVE_10_BUILD.json) records actual command arrays,
source/artifact hashes, native logs, fixture identities and stage results.
The standard paths are reproducible with:

```sh
cmake -S tests/maclinx -B /tmp/maclinx-contracts -DMACLINX_SANITIZERS=ON
cmake --build /tmp/maclinx-contracts --parallel 4
ctest --test-dir /tmp/maclinx-contracts --output-on-failure
python3 tools/compatibility/guest.py --probe studio-integration --build-dir /tmp/mx-integration --guest-root "$LINK_ROOT" --link
python3 tools/compatibility/guest.py --probe studio-project --build-dir /tmp/mx-project --guest-root "$LINK_ROOT" --link
python3 tools/compatibility/studio.py --build-dir /tmp/mx-studio --guest-root "$LINK_ROOT" --signer "$SIGNER" --signature-checker "$CHECKER"
python3 tools/compatibility/compat.py --output /tmp/mx-inventory.json inventory --rank
```

Local sanitizer evidence disables only the unavailable LeakSanitizer tracing
prerequisite. CI keeps its normal leak settings. The local Python suite uses
the actual built signer and page-signature checker.

## 8. Which tests passed

All **32 integrated Linux CTest entries** pass, including **151 Python tests**
with the actual signature regression enabled. New native tests execute the
same application helpers: **41,216 mix/meter checks** and **49,735 bounded-copy
checks**, each in normal and ASan/UBSan builds. The inherited and prior-wave
contracts remain enabled.

The ten-source Studio app, six-source genuine engine CLI and two-source project
probe all strictly compile against the source Darwin SDK and link against real
identified libraries with ordinary undefined-symbol checking. Studio is packaged
as a genuine x86-64 Mach-O application, ad hoc signed and verified with the
actual code-directory/page checker. No guest assertion is implied.

The original Mach-O fixture builder passes its 25 stages and 33 metadata checks.
All eight current vDSP source units additionally compile strictly for i386;
this resolves a concrete retained fat-build concern without claiming i386
execution. The preceding published Wave 9 source passes the complete GitHub
Linux workflow, run 46791377563. Final-source CI is observable on the published
commit; it is separate from local execution and the full package workflow.

A native original-DSP-plus-StudioMix artifact contains 8,192 stereo float32
frames at 48 kHz: 65,536 bytes, SHA256
`4e3ed1a1fd32d0a983cfc2a37e8faccff24dbde5c42c9fe3cdcd67b74455c0ec`.
Independent sample analysis observes maximum absolute error approximately
`7.05e-9` for these vectors. This is shared-helper PCM, not guest AU rendering
or audible device output.

## 9. Which tests failed

No final native, strict application compile, link or package check failed.
Review found and corrected temporary-file ownership, oversized serialized XML
and MIDI receipt/application races before the final build. Earlier guest setup
and complete graphics-link failures remain recorded rather than erased.

## 10. Which tests could not be executed

No guest API assertion, Studio window/control assertion, real AU engine render,
file export/reopen assertion, virtual MIDI guest assertion or device playback/
capture test ran. The matching guest installation, display and sound-device/
server prerequisites remain unavailable. The full Darling DEB workflow had not
completed at the recorded observation; the fast Linux result is not its result.

## 11. Which regressions were introduced and resolved

Independent review corrected a temporary-file destructor that could unlink a
path before ownership was established. A new project fixture pins XML escaping
beyond the 1 MiB reader cap and preservation of the prior destination. Both CLI
and UI now acknowledge only a MIDI receipt observed before successful queue
processing. Release/acquire publication connects that observation to queued
message storage.

The copied-playback label includes initial priming of up to 3,072 frames.
Optional playback probing uses 4,096 frames so priming alone cannot satisfy its
copy-count observation. Even that observation does not establish physical drain,
audibility or latency. Prior smoke assertions were retained.
See [WAVE_10_REVIEW.md](../evidence/WAVE_10_REVIEW.md).

## 12. Which technical limitations remain

Studio is a compact render-ahead workload, not a production DAW or live MIDI
instrument. Its imported timeline tiles remain labeled placeholders; the scope
preview uses actual rendered/captured samples. Effects are invoked at neutral
settings in this app. The engine has no full-duplex mode, live rerendering,
physical MIDI transport, timestamp scheduler, limiter or automatic source
recovery. Queue copied frames include priming and are not heard frames.

All framework/runtime gaps in [KNOWN_LIMITATIONS.md](../KNOWN_LIMITATIONS.md)
remain explicit, including Foundation undo, split views, wider numerical APIs,
AV discontinuities/layouts and complete graphics dependencies.

## 13. Which dependencies block further progress

A coherent matching launcher/server/loader and current framework installation
must reach an original guest assertion before framework execution can be
qualified. The isolated older-release-plus-current-target link fixture supplies
real symbols, but is not a runnable supported installation. Display, audio
server, device and loopback prerequisites are separately required.

## 14. Which tasks should be assigned to the next wave

The ten-wave implementation campaign is reconciled; acceptance gates requiring
guest execution remain open. The next campaign should complete/install the
matching runtime, execute the prepared runtime/Foundation/AU/media/Studio
probes, publish the owning Foundation dependency fix and qualify real captured
audio and displayed output. Broader API and optimization work follows those
measured results.

## 15. How the next wave should perform those tasks

Begin from [HANDOFF.md](../HANDOFF.md), inspect the exact published commit and
run the fast gate. Follow [ENGINEERING_ROADMAP.md](../ENGINEERING_ROADMAP.md) in
dependency order. Use bounded guest runs, mandatory assertion summaries and
owned cleanup; retain failed/blocked outcomes and exact source identities.
Measure actual PCM, continuity, clock drift and latency under named conditions.
Do not promote helper execution, successful returns, requested geometry or link
success into unsupported framework or proprietary-application claims.
