# Wave 10 desktop — Studio application integration

## 1. Investigation

Consumed the verified Wave 09 handoff in `docs/maclinx/waves/WAVE_09.md`, the
timing/DSP review notes, and the existing Studio graphics/project contracts.
Read the agreed `tests/maclinx/integration/StudioAudio.h` before writing any
engine calls. Ownership covered StudioApp, StudioProject/header/probe, the
narrow actual-buffer path in StudioGraphicsView/header and their documentation.
The coordinator owns manifests, full links, packaging, signing and publishing;
audio/DSP owners provide the engine and original AU/helper implementation.

AGENTS.md and the guest-testing restrictions remain in force. No proprietary
application, private API, restricted source or external implementation was used.

## 2. Findings

The prior Studio exercised real AppKit APIs but its signal views were generated
drawing fixtures. It had no load/render/export/play/record/MIDI controller and
no media reference in its version-1 project format. Its ordinary refresh also
overwrote an error message with a generic preview status.

Actual engine integration needs different evidence labels: prepared buffers are
not audible output, copied frames include control-thread queue priming, capture
samples are unavailable until stop/drain, and MIDI callback receipt can precede
control-thread application. The model's valid 64-track/600-second inputs exceed
the deliberately smaller engine limits and must remain intact when rejected.

Independent model review found an XML-size expansion case introduced by media
paths: 64 valid 4096-byte paths dominated by ampersands require over 1.31 MiB of
escaped path text alone. Writing without checking serialized size could produce
a file the existing 1 MiB reader refuses. The writer now checks before touching
the destination. This is a source/format counterexample, not a guest observation.

## 3. Implemented

Version 1 is unchanged when there are no media references. Version 2 permits an
optional immutable `mediaPath` per track: an absolute losslessly UTF-8 encodable
string, 1–4096 encoded bytes, without NUL. Invalid edits preserve the whole
project and earlier snapshots. Gain/pan updates retain the path. Removing the
last path normalizes serialization to version 1. Missing files remain stored
references; the model does not open or replace them. XML output beyond 1 MiB is
rejected before the atomic write.

Studio now exposes actual load, offline render, WAV export, prepared-buffer
playback, stop, bounded recording, save-capture and virtual MIDI controls. It
uses the shared engine C API; it implements no private decoder, audio framework
or replacement host GUI. Successful capture export is loaded into the selected
track and its external path persists with the project. Unsaved captures receive
an explicit discard choice before replacement or project exit.

A 100 ms Foundation timer observes actual state and copies rendered samples or
stopped/drained captured samples into a view-owned 128-sample mono preview. L/R
are averaged for this display. Source labels distinguish generated data,
rendered buffers, frozen captures and original validation data. The display
scales large finite signals without changing engine samples or unscaled
peak/RMS; its DFT/layer amplitude scale is explicit. Media timeline tiles are
labeled placeholders instead of fabricated generated waveforms.

Failed loads block rendering until a successful load or explicit Clear Media;
ordinary retry does not recreate the engine and bypass that failure. Existing
project, menu, responder, window, graphics/layer and backing-scale smoke
assertions remain. New bounded smoke checks exercise a 4096-frame offline
render, actual export/load/reload, failure recovery, missing references,
virtual MIDI and teardown without starting live playback or capture.

## 4. Files modified

Six frozen code files are `tests/maclinx/appkit/StudioApp.m`,
`StudioProject.h`, `StudioProject.m`, `StudioProjectProbe.m`,
`StudioGraphicsView.h` and `StudioGraphicsView.m`. Documentation:
`README.md`, `PROJECT.md` and `GRAPHICS.md` in the same directory.

Relevant source locations: project path validation at `StudioProject.m:49`,
path mutation at `:234`, bounded XML writing at `:257`; added media contracts at
`StudioProjectProbe.m:202`; owning/scaled preview at `StudioGraphicsView.m:152`;
engine configuration at `StudioApp.m:647`, timer at `:687`, rendering/MIDI gate
at `:757`, load transaction at `:797`, and audio smoke at `:1047`.
These are source locations for review, not claimed execution coverage.

The actual engine source is `tests/maclinx/integration/StudioAudio.cpp`, not
an Objective-C++ `.mm` file. This worker did not edit it or the DSP/AU sources.

## 5. Public references and provenance

The application-local model, schema, controller and fixtures are original.
Public declarations come from the repository SDK and the separately agreed
original engine header. Existing UI public contracts remain documented in
the app README and GRAPHICS.md. New direct references checked include:

- Apple [lossless NSString encoding](https://developer.apple.com/documentation/foundation/nsstring/data(using:allowlossyconversion:).md):
  unsuccessful lossless conversion returns no data.
- Apple [Timer invalidation](https://developer.apple.com/documentation/foundation/timer/invalidate().md):
  invalidate on the installing thread and release the timer's retained target.
- Apple [property-list serialization](https://developer.apple.com/documentation/foundation/propertylistserialization)
  and [atomic NSData writing](https://developer.apple.com/documentation/foundation/nsdata/writingoptions/atomic).
- Apple [Open and Save panels](https://developer.apple.com/library/archive/documentation/FileManagement/Conceptual/FileSystemProgrammingGuide/UsingtheOpenandSavePanels/UsingtheOpenandSavePanels.html).

Audio framework contract research and the underlying public AudioUnit,
AudioToolbox and CoreMIDI implementation are recorded by their owners. Their
engine is called through the agreed typed interface rather than reproduced in
the UI. No new public framework symbol or application-specific compatibility
workaround was introduced.

## 6. Decisions

Preserve the larger model format while visibly rejecting unsupported engine
dimensions: at most eight tracks, integral 8–192 kHz and 1,048,576 project frames.
No track, duration or loaded file is silently truncated. Only explicit Clear
Media restores a generated source after a failed load. Missing saved media
does not prevent the project model from opening, but blocks its audio render.

All engine control/query calls stay serialized on the UI thread. No AppKit or
model pointer enters an audio callback. Borrowed PCM is copied before another
engine mutation. Live capture storage is never read by the timer. Edits stop
and drain transport before configuring tracks. Timer cleanup breaks its target
retention cycle; an unsuccessful engine teardown retains the object for retry.

Prepared playback remains render-ahead copying, not callback synthesis. Queue
copy counts include initial priming and cannot establish audible progress.
Virtual MIDI affects the next offline render, with no invented host-timestamp
conversion or hardware scheduling. The pending-event gate uses a pre-drain
receipt count as its processed lower bound.

## 7. Commands

From the repository root:

```sh
source /workspace/scratch/e9123e96c05b/campaign/env.sh
python3 tools/compatibility/guest.py --probe studio \
  --build-dir /workspace/scratch/e9123e96c05b/campaign/wave10-studio-ui
python3 tools/compatibility/guest.py --probe studio-project \
  --build-dir /workspace/scratch/e9123e96c05b/campaign/wave10-studio-project
git diff --check -- tests/maclinx/appkit
```

The reports contain exact argument arrays, logs and Mach-O header/artifact
checks. Compilation uses Clang19, the actual source SDK, x86-64/macOS 11,
`-Wall -Wextra -Werror`, blocks and manual Objective-C lifetime rules. The
builder chooses the appropriate C/C++ flags for the integrated sources.
No native substitute or fake Foundation/AppKit runtime was compiled or run.

## 8. Passing evidence

The final expanded Studio manifest strictly compiles **all ten sources**:
StudioApp, StudioProject, StudioWaveform, StudioGraphics, StudioGraphicsView,
StudioAudio.cpp, StudioMix.c, OriginalDSP.cpp, OriginalAU.cpp and
OriginalAUHost.cpp. Evidence: `campaign/wave10-studio-ui/report.json` and its
ten clean compile logs. The standalone project model and expanded probe both
strictly compile in `campaign/wave10-studio-project/report.json`.

Reported source hashes were compared with the actual files after compilation.
`git diff --check` is clean for the owned area. The six frozen source hashes are
in `campaign/wave10-desktop/source-hashes.json`.

The coordinator separately reports all 32 native CTest entries and 151 Python
tests passing with the real signer/checker enabled. Those portable/tooling
results do not execute this Objective-C model or AppKit controller.

The final coordinator reports were also inspected: all ten strict app sources,
real-library linkage, bundle signing and the actual code-directory/page
signature check pass in `campaign/wave10-studio-package/studio-report.json`.
The selected inputs are `campaign/current-link-root`, containing current audio
frameworks and the identified older lower dependencies. The separate project
probe links in `campaign/wave10-project-linked/report.json`. Neither was run.
The signed bundle executable SHA256 is
`795d47e1950c48f7c5074c4bfebfbe2500a5309b34e7b95d3dfeb9f644556b86`.
Ad hoc signing is not notarization, a complete current guest installation or
runtime evidence.

## 9. Failing baseline evidence

There is no executed before/after guest baseline for these UI/model changes.
The new API paths were absent from the prior application source. The XML
expansion failure and MIDI ordering failure were found by concrete code review:

1. A valid compact binary document can expand beyond 1 MiB in XML; a writer
   without a serialized-size guard would accept output its reader rejects.
   The new original probe requires `FileTooLarge` and exact preservation of an
   existing destination, both with and without an NSError output.
2. Sequence `snapshot(old count) → ProcessMIDI(empty) → callback receipt →
   snapshot(new count) → Render` can render before that new event is applied.
   The corrected gate uses only the receipt count observed before successful
   processing. A later receipt remains pending for a subsequent drain.

Neither counterexample is mislabeled as a captured Darwin execution failure.

## 10. Not executed

No Studio/project-probe assertion ran in a guest. No GUI pixel, window,
Foundation serialization operation, timer delivery, actual virtual MIDI event,
AU render, file decode/export, audio queue, capture device or audible output was
observed by this worker. No display/GPU, performance, latency or uninterrupted
realtime result is claimed. The new smoke path intentionally does not request
live playback or recording even when a future guest run becomes available.

## 11. Review and corrections

The DSP engineer independently reviewed model validation and found the escaped
XML expansion case. The writer now checks serialized length before writing;
the probe includes 64 maximum-length escaped paths and preserved-destination
checks. Other reviewed schema/snapshot/missing-reference paths had no additional
actionable finding. The unsupported-version fixture changed from 2 to 99 while
retaining the rejection assertion; all prior tests remain.

DSP and audio reviewers independently identified the same MIDI receipt versus
application race. Both timer acknowledgement and render gating now use
`midiHandled`, updated only from the pre-processing snapshot after successful
drain. Newer post-drain counts cannot authorize a render. Graphics fixed-size
ownership, finite scaling and stopped-capture access review found no additional
issue. The coordinator reviewed ownership, stop/retire/shutdown, modal actions,
actual-buffer preview and failed-media paths with no further actionable issue.

Self-review removed an implicit failed-load retry that could recreate the
engine and restore a generated source, preserved action errors through refresh,
kept capture persistence explicit, and relabeled queue copies to include initial
control-thread priming. Display-only scale is visible in the source label and
observation record. No inherited graphics assertion was weakened.

## 12. Remaining limitations

Media paths are external absolute references, not embedded audio or a portable
asset bundle. Filesystem I/O remains synchronous with no race-free or elapsed
time guarantee. A valid binary project may be too large to save as XML after
escaping; it receives an explicit error instead of an unreadable output file.

The compact engine supports eight tracks and bounded buffers. Playback is
render-ahead, capture is memory-bounded, and MIDI is process-local with events
applied for the next render. The app has no commercial editing model,
NSDocument/autosave/undo, arbitrary plug-in discovery, physical MIDI transport
or proof of hardware availability. Repeated timeline tiles are drawing
fixtures; only the scope consumes actual supplied PCM. A mono mean can cancel
opposite-phase stereo content and is not a per-channel output meter.

The preview DFT remains an original fixed-size application helper, not a
duplicate framework FFT implementation. Its displayed spectrum includes the
reported display scale. Samples shorter than 128 frames have no audio scope.
Layer-tree state still does not prove presented pixels or GPU execution.

## 13. Dependencies and blockers

The agreed engine and original AU/DSP sources are required for final linkage.
The GUI additionally depends on real Foundation/CoreFoundation, AppKit,
QuartzCore and CoreGraphics plus the engine's audio frameworks and lower
runtime. No new external package, submodule pin or production framework edit
was made by this assignment.

A coherent runnable current guest, launcher privileges, display/window server
and actual audio services/devices remain prerequisites for execution. The
identified older public dependency fixture supplies link inputs only; it does
not qualify the current guest's behavior. The source-SDK compilation lane does
not require a live display, audio server or native GUI substitute.

## 14. Next work

The frozen ten-source app is linked, packaged and signed through the identified
current overlay; retain those exact artifact records. Once guest execution is
operational, run the original project probe and Studio smoke with
their required final markers. Preserve both JSON observation records and the
printed unique fixture directory. Only then run interactive playback/capture
against an identified audio service/device and record queue, timing and physical
output evidence separately. Keep optional device lanes distinct from offline
API-state smoke.

## 15. Instructions for continuation

Read appkit README/PROJECT/GRAPHICS and the agreed engine header before changing
state flow. Preserve old graphics/model assertions, missing-media block state,
serialized-size guard, immutable snapshots, stopped-capture access, the MIDI
processed lower bound and teardown retry ownership. Do not infer guest behavior
from strict compilation, package signatures or the portable C/C++ helper tests.

Frozen StudioApp SHA256:
`c85da9dc5d7ebaac321c7be75f2ac1a30d05623262d168ab031e8e2b19a18193`.
All six code hashes are in `campaign/wave10-desktop/source-hashes.json`; build
reports carry their source/artifact hashes. Root owns commits and publishing.
