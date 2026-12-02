# Wave 10 independent model, UI and engine review

Read-only review; source owners made their own corrections. No guest GUI or
public engine runtime ran during this review.

## 1. Project XML expansion could create an unreadable saved project — fixed

Reviewed StudioProject.h/.m and StudioProjectProbe.m. Version 2 permits 64
tracks with 4096-byte media paths. A path consisting of `/` and 4095 ampersands
is valid UTF-8, but its XML escaping expands to more than 20 KiB per track.
The complete serialized file exceeds the reader's 1 MiB bound. Initially the
writer returned success and replaced the destination with a file it could
not subsequently read.

Reported to desktop and root. The owner added a serialized NSData length check
before NSDataWritingAtomic, returning MXStudioProjectFileTooLarge without
touching the destination. The new original probe imports a compact binary
64-track fixture, then checks that oversized XML writing preserves existing
bytes with both a supplied and omitted NSError pointer. Re-read the correction
and regression on disk. They have strict compile evidence, not guest execution.

Other reviewed model paths preserve immutable path/container snapshots, retain
missing references, reject invalid UTF-8/NUL/relative/oversized paths, and
normalize a version-2 document without media to version 1 as documented.

## 2. MIDI receipt could precede application at the render boundary — fixed

Reviewed StudioApp audio controls and StudioGraphicsView actual-buffer preview.
The initial UI sequence queried state, drained MIDI, then queried state again.
An event arriving between the drain and second query could increment receipt
without being applied, yet the post-query count authorized rendering. A note-off
could therefore render the prior note once.

Reported to desktop/root. The owner now tracks midiHandled from the receipt
count observed before a successful drain. Both the timer acknowledgement and
pending-render gate use that applied lower bound, not a newer receipt snapshot.
Re-read both changed conditions. No concurrent guest execution is claimed.

The CLI had the same receipt/drain ordering issue; audio peer review and this
agent independently identified it. Its final order observes receipt, then
drains, then considers that observed count. Its optional receive wait is bounded.

## 3. Engine and graphics ownership/geometry review

Read StudioAudio.cpp/.h and StudioAudioBuffers.h, including callback identities,
entry guards, private copied buffers, stop/dispose error retention, MIDI ring,
finite capture validation after stop, file conversion bounds, one-extra-frame
overflow detection, transactional render/export publication and neutral AU
chain. No additional actionable source defect was found in this bounded review.
Successful AudioQueue stop/dispose and MIDI disposal remain required public
lifetime contracts; no device failure-injection or runtime race qualification
was possible.

Graphics copies exactly 128 finite samples before publishing the new state,
uses double intermediates for stereo averaging and RMS, and scales display
coordinates while retaining unscaled reported levels. UI capture reads occur
only after recording has stopped; active capture storage is not borrowed by
the view. Missing media continues to block rendering rather than selecting a
generated replacement.

One evidence distinction was tightened: playbackFramesCopied includes the
engine's manual control-thread priming of three 1024-frame queue buffers.
The optional CLI now renders 4096 frames, so observed completion requires a
later framework callback beyond priming. It reports copied frames only, never
device drain, physical output, hardware clock position or latency. Audio owner
was asked to state the priming inclusion in the engine documentation.

## Review boundary

These are source review conclusions. Native copy/mixing tests and strict source
SDK compiles strengthen arithmetic and translation evidence but cannot execute
the actual framework/GUI lifecycle. Root owns matching linked artifacts and
guest qualification. The corrected source and explicit residuals are ready for
that integration stage.
