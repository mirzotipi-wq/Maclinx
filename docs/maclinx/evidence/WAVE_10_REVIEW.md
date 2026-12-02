# Wave 10 independent integration review

## Ownership and review

The audio worker owned StudioAudio and its shared callback-copy helper. The
desktop worker owned the project model, UI and graphics-buffer preview. The DSP
worker owned StudioMix, its independent native oracle and the genuine engine
CLI. The coordinator owned build/manifest/inventory/docs integration. Workers
reviewed neighboring changes without concurrently editing their files.

## Findings corrected before source freeze

| Finding | Correction | Evidence boundary |
| --- | --- | --- |
| Temporary-file cleanup could unlink a candidate path after failed creation. | Track successful creation immediately after mkstemp; only unlink owned unpublished output. | Coordinator source review; actual engine strict compile/link. Filesystem failure behavior has no guest execution yet. |
| Valid long media paths could expand beyond the 1 MiB project reader limit when XML escaped. | Check serialized byte count before atomic write; add a many-track escaped-path regression that preserves the existing file. | DSP independent review; expanded actual project probe compiles/links. Its Foundation assertions are unexecuted. |
| A MIDI callback could arrive between processing and a later receipt snapshot, causing premature render acknowledgement. | Use only the receipt count observed before successful ProcessMIDI as the processed lower bound; publish receipt with release/acquire ordering. | Audio and DSP independent UI/CLI review; frozen public-engine sources compile/link. Guest scheduling assertions remain pending. |
| A short playback buffer can be completely filled by initial control-thread priming. | UI/header/docs label counts as including priming; optional probe renders 4,096 frames, beyond three 1,024-frame buffers. | Source and probe review. No audible or drain claim is made even for a future copied-frame pass. |

## Reviewed boundaries

The coordinator reviewed the complete engine control and queue lifecycle,
temporary/export file ownership, native shared copy helper and host destruction.
Queue callback contexts remain owned after failed stop/disposal. Capture becomes
readable only after successful stop/dispose, finite validation and publication.
A failed render preserves the previous buffer, and revisions distinguish stale
data. No additional actionable defect was found in that review.

The coordinator independently checked StudioMix span arithmetic, aliases,
preflight finite/sum validation, bounded double intermediates, meter output
ownership and zero-sized behavior. DSP independently reviewed engine teardown,
finite samples and buffer geometry. Desktop preview copies actual owned samples,
does not read live capture storage and separates drawing scale from real meters.
The UI timer is invalidated on shutdown and failed engine teardown remains
available for retry. These source reviews do not substitute for guest tests.

## Verification and preserved limitations

All 32 native CTest entries and 151 Python tests pass after integration. The
normal/sanitized mix and callback-copy checks execute actual shared helper code.
The ten-source app, six-source engine CLI and two-source project probe strictly
compile/link; the app's actual ad hoc page signature verifies. Original tests
were retained. Production framework paths contain no new debugging probes.

All source/header hashes and real library replacements are recorded in
WAVE_10_BUILD.json. No submodule revision was changed. No proprietary input or
restricted implementation source was used. The first coherent guest execution,
displayed GUI, actual AU engine output and audio capture remain open gates.

Final independent evidence review verified all 33 recorded source/header hashes,
all four final executable hashes, eight replacement libraries and the stated
native/build counts. It narrowed WP039 to the CF APIs actually present in its
probe: callback collections/ownership, Unicode, data, property lists and time.
The source publication and exact-head CI results are separate final gates.
