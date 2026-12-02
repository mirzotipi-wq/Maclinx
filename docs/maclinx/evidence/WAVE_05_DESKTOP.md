# Wave 05 — Original AppKit Studio reference workload

Completed 2026-12-02 UTC. Owned repository files: `tests/maclinx/appkit/StudioApp.m`
and `tests/maclinx/appkit/README.md`. Prior Wave 04 reviewer corrections were
completed before this wave; their separate source hashes are in the Wave 04 notes.

## 1. Investigation

Read `docs/maclinx/waves/WAVE_04.md`, the verified Wave 04 desktop notes,
repository `AGENTS.md` and the campaign's upstream Darling guest-testing guide.
Inspected the public source-SDK declarations for AppKit application/window
lifecycle, views, controls, panels, tables, menus, key events, drawing and bitmap
caching. Coordinated exact model and waveform helper interfaces before calling
them. No upstream framework implementation was modified.

## 2. Findings

The existing Cocotron-based AppKit declarations support the complete bounded
workload's source: all three integrated sources compile with `-Werror` and link
against the selected public Darling release. That proves the tested declarations
and required link symbols are available, not that the corresponding APIs work
at runtime. No new AppKit behavioral defect is claimed from these results.

The Foundation umbrella's public-header closure initially required missing
Security, libxpc and CFNetwork dependencies. The coordinator fetched their exact
already-pinned revisions, after which the unmodified source SDK compiled this
application. No fabricated headers or declarations were introduced.

## 3. Implemented

`StudioApp.m` is an original native AppKit workload with an interactive default
and a bounded `--smoke` mode. It contains a resizable main window, a cell-based
track table in a scroll view, a multi-track waveform view with a millisecond time
ruler and horizontal zoom, a scrolling mixer, standard gain sliders, custom pan
knobs, file panels, a separate information panel, menus, shortcuts, context
actions, focus handling, dirty-state prompts and real project Save/Open actions.

The application uses `MXStudioProject` for all document state and persistence and
`MXStudioSampleAt`/`MXStudioWaveformBins` for signal previews. It does not duplicate
the model parser or helper math. All GUI mutation is on the application thread.
The waveform ruler describes the actual first 2,048 samples, rather than labeling
a short signal preview as the full project duration. No audio playback is claimed.

Smoke mode contains 20 normal-path assertions, with a 30-second watchdog and
unbuffered PASS/FAIL records. It exercises actual target/action delivery, window
key dispatch, responder-chain actions, key equivalents, resize notifications,
cached custom drawing, panel configuration and saved-model restoration. The
watchdog emits a structured timeout event; it never calls the outcome a proven
deadlock. The smoke assertions have not run in a guest.

## 4. Files modified

- `tests/maclinx/appkit/StudioApp.m`: application, original views/controller,
  interactive lifecycle and smoke assertions.
- `tests/maclinx/appkit/README.md`: controls, public contracts, build/run process,
  fixture handling, provenance and scope limits.

The audio agent owns `StudioProject.h/.m`, its probe and `PROJECT.md`. The DSP
agent owns `StudioWaveform.h/.c`, its host test and `WAVEFORM.md`. The coordinator
owns the manifest, guest builder and `tools/compatibility/studio.py` packager.
This report and build artifacts are outside the repository.

## 5. Public references and provenance

Official public contracts were retrieved and read; no example implementation was
copied:

- [Custom NSView drawing and events](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/CocoaViewsGuide/SubclassingNSView/SubclassingNSView.html).
- [Cell-based table data sources](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/TableView/PopulatingCellTables/PopulatingCellTables.html).
- [Key-event dispatch and handling](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/EventOverview/HandlingKeyEvents/HandlingKeyEvents.html).
- [NSWindow first-responder changes](https://developer.apple.com/documentation/appkit/nswindow/makefirstresponder(_:)).
- [Menu key equivalents](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/MenuList/Articles/SettingMenuKeyEquiv.html).
- [NSView bitmap caching](https://developer.apple.com/documentation/appkit/nsview/cachedisplay(in:to:)).
- [Open and Save panels](https://developer.apple.com/library/archive/documentation/FileManagement/Conceptual/FileSystemProgrammingGuide/UsingtheOpenandSavePanels/UsingtheOpenandSavePanels.html).

Declarations are in `src/external/cocotron/AppKit/include/AppKit/` and the
Foundation headers exposed through the source SDK. Visual design, source,
fixtures, identifiers and the project format are original. No proprietary
application, restricted Apple source, disassembly, private symbol or external
application asset was used. Security/libxpc/CFNetwork were header dependencies
only, not implementation research.

## 6. Decisions

Reuse AppKit controls and established Foundation/CF model operations. Keep the
application small enough to audit while exercising public dispatch paths. Use
a plain controller for this wave's save/open scope; do not advertise
`NSDocument`, autosave or version-browser coverage. The preview's eight default
tracks are synthetic; loading a validated model rebuilds controls from its real
track count and resets selection.

Do not add a Linux GUI substitute, guessed selector declaration, framework
fallback or application-specific implementation hack. Preserve source tests
when a guest defect eventually appears. Compile, link, signing, packaging and
guest execution remain distinct validation stages.

## 7. Commands

The coordinator's common builder records exact compiler/linker commands in
`campaign/release-link/studio/report.json`; these sources used Clang/LLD 19.1.7,
`x86_64-apple-macos11.0`, source-SDK headers, `-Wall -Wextra -Werror`, Objective-C
exceptions and manual reference counting.

```sh
source /workspace/scratch/e9123e96c05b/campaign/env.sh
python3 tools/compatibility/guest.py --probe studio \
  --build-dir /workspace/scratch/e9123e96c05b/campaign/release-link/studio \
  --guest-root /workspace/scratch/e9123e96c05b/campaign/runtime-base/root/usr/libexec/darling --link
python3 tools/compatibility/studio.py \
  --build-dir /workspace/scratch/e9123e96c05b/campaign/studio-package \
  --guest-root /workspace/scratch/e9123e96c05b/campaign/runtime-base/root/usr/libexec/darling
```

The direct initial compiler invocation and exact missing-header diagnostics are
in `campaign/wave05-studio/compile-initial.log` and `compile-security.log`.
The integrated builder then compiled all three sources and linked them with
`libSystem`, `objc`, Foundation, CoreFoundation and AppKit. Root's registered
runtime arguments are `["--smoke"]`; no runtime invocation was performed here.

## 8. Passing evidence

`campaign/release-link/studio/report.json` records all three compilation stages
and the link stage passed, with empty compiler/linker logs. The following source
and object hashes identify the final application source in that report:

| Artifact | SHA-256 |
| --- | --- |
| `StudioApp.m` | `4c9e1d22c15c73bffe53917f77e64b09603aa774f472df703b57492c8545664c` |
| `release-link/studio/0-StudioApp.o` | `4c9d306f2de7fcbbc23fae8b4b0a703a23135b4605ef4b6027fcf2130fa19653` |
| Linked `release-link/studio/studio` | `759cd9abff30f868c214f2c53d627bbe23cfb404ca333228892f903db697a8fe` |
| Signed packaged executable | `1787038eca601be33392f1de3305689651ceaf6828bac9e83a6fe14ebaaeed09` |

`campaign/studio-package/studio-report.json` records `status: passed`, all compile
and link stages, signing, and verification by Darling server's existing
code-directory/page checker. The actual bundle is
`campaign/studio-package/MaclinxStudioReference.app`. It contains the Mach-O
executable, Info.plist document metadata and provenance text. Its report explicitly
records `guest_execution: not_performed` and `behavior_validated: false`.

Link inputs are the coordinator's extracted official public Darling
`v0.1.20260608` release, asset `debs_20260608.zip`, verified SHA-256
`27469ef3932da2e91dd7fb34b70e3628a3e54b7af9fb5480051f44af35eca1fd`.
These are **older-release link results**, not runtime results for the current
Maclinx checkout. No system-wide package installation was performed.

## 9. Failures

The initial compile failed at `NSURLCredential.h` importing `Security/Security.h`.
After Security was fetched, `SecCode.h:35` required `xpc/xpc.h`. The coordinator's
next attempt reached `NSURLError.h` importing `CFNetwork/CFNetwork.h`. All three
header blockers are now resolved by exact-pin materialization, without code edits
to the dependencies. They are historical build failures, not unresolved ones.

## 10. Not executed

No AppKit application launch, smoke assertion, interactive input, screenshot,
display scaling, file-panel interaction, audio output or guest file roundtrip was
observed. The prior Wave 04 operational guest blocker persists: the public
launcher requires setuid installation; the locally built rootless launcher with
the older release server failed to temporarily drop group privileges and then
timed out. That mixed-version experiment does not identify an AppKit defect.

## 11. Review and corrections

Self-review fixed two application lifecycle issues before the final build:
accepting Discard before an Open panel no longer clears dirty state when the panel
is canceled, and interactive application exceptions now also return failure.
Opening a replacement model moves focus to the surviving track table before
rebuilding controls.

Smoke assertions were tightened so `makeFirstResponder:` must produce the actual
requested responder, and cached drawing must cause a fresh draw invocation and
an opaque bitmap pixel. The watchdog's output uses only a fixed `write` followed
by `_exit`; stdout is made unbuffered at startup. `git diff --check` passed for
the owned paths. No temporary framework logging or implementation workaround
remains; app logging is intentional documented test behavior.

## 12. Limits

This is a source-built original reference workload, not a validated professional
audio application. It provides no playback engine and covers no audio latency or
dropout claim. `NSDocument`/`NSDocumentController`, autosave, undo, pasteboard,
drag-and-drop, accessibility, Auto Layout, layer backing and high-DPI quality
remain outside this compact implementation. Declaring the bundle high-resolution
capable is metadata, not a high-DPI validation result. A bitmap smoke assertion is
not visual inspection. No new AppKit capability should be labeled behavior-passed
on the basis of this compile/link evidence.

## 13. Dependencies and cleanup

Resolved exact header dependencies, fetched by the coordinator:

- Security `e4a73231c0b12ea89661e3f463ab2cdc946b3d5c`.
- libxpc `5bb660c49b03d8436e7fcbbdd5182f9603a6dea4`.
- CFNetwork `5eab10f18d0e5e26ea24acfb3d33b6ae4d8608b0`.

Runtime needs a matching operational guest launcher/server/runtime and display
environment. No Studio fixture currently exists because smoke never ran. A later
run prints its unique `/tmp/maclinx-studio-XXXXXX` directory for host cleanup
after guest shutdown. No dependency gitlink or framework source was changed by
this assignment. No commit or push was made.

## 14. Next work

Use the packaged application and strict smoke assertions once the execution
environment is operational. Capture exact public-call failures rather than
relaxing assertions. Keep runtime-version identity alongside each result. Wave 06
can address lower-layer CoreAudio lifecycle/listener behavior independently of
this GUI blocker; the Studio model and numeric helper are already integrated.

## 15. Instructions for continuation

The final app source hash is the one listed in section 8 and matches both
integrated reports. Root can register AppKit compile/link/package evidence using
`StudioApp.m`'s `applicationDidFinishLaunching:`, `runSmoke`, `openURL:`,
`saveToURL:`, `MXPanKnob` and `MXTimelineView` as source anchors. Mark behavioral
state untested/blocked. Use the model's declared API and existing waveform helper
for further integration, preserve all ownership boundaries, and review this
README and the wave report before extending scope.

## Coordinator final integration after model review

The application source above is unchanged. The model's regular-file review fix
was integrated afterward. The final Wave05 packaged executable SHA-256 is
`876dcb8d8c36ee6dd3ccdc87d34925056b6334e3482593aac3cfa95d146d4911`.
The common packager recompiled all three sources, linked them, signed the result
and passed the existing signature/page verifier. The standalone project probe
also relinked successfully. No guest execution occurred. The older package hash
in section 8 identifies the earlier observation, not this final artifact.
