# Maclinx Studio Reference Workload

Maclinx Studio is an original, compact AppKit application for exercising general
desktop and audio APIs. It presents eight original tracks in a resizable signal workspace:
a track table, a large scrollable grid of repeated waveform previews, a waveform
scope, meters and spectrum, a scrolling mixer, gain sliders, keyboard-adjustable
pan knobs, menus, an information panel, project files and bounded audio controls.
The slate, teal, amber and blue presentation was created for this test; it does
not reproduce a proprietary application's interface, assets or document format.

`StudioApp.m` supplies the AppKit views and controller. `StudioProject.m` supplies
the Foundation model and serialization described in [PROJECT.md](PROJECT.md).
`StudioWaveform.c` supplies the original signal and envelope functions described
in [WAVEFORM.md](WAVEFORM.md). `StudioGraphics.c` and `StudioGraphicsView.m` add
shared geometry and analysis plus the AppKit/QuartzCore view described in
[GRAPHICS.md](GRAPHICS.md). Their host C tests validate actual shared numerical
helpers; they are not evidence that AppKit or the guest application runs.
The agreed application-local `../integration/StudioAudio.h` API connects the
controller to the original AU host, public audio file APIs, AudioQueue playback
and recording, and the process-local virtual CoreMIDI router. The controller
does not replace those lower-layer operations with private decoding or DSP.

## Workload and controls

The track table uses `NSTableView`'s public data source callbacks inside an
`NSScrollView`. Selecting a row highlights its waveform lane and overview row
and changes the signal-analysis preview. Each track has 512 synthetic tiles;
the default eight-track project therefore has 4,096 tiles in a document about
41,000 points wide. Zoom changes the horizontal scale from 0.25 to 4. Scroll
bars reveal the rest of the timeline, track list and mixer. The overview outlines
the timeline's actual visible rectangle and follows clip-view notifications.

For a generated track, each tile repeats its first 2,048 samples as a drawing fixture.
At the default 48 kHz those samples span about 42.65 ms. The ruler maps the grid
to project duration, but tiles are not serialized audio clips or accurate signal
segments at the ruler position. Tracks with an external media reference instead
show labeled media placeholders, without a fabricated waveform. A separate
128-sample scope drives waveform, peak, RMS and spectrum displays. Before audio
rendering, a generated track has a clearly labeled generated preview; a media
reference has no sample preview until an actual buffer is available.

A 100 ms Foundation timer on the UI run loop queries actual engine state and
copies 128 frames from a current rendered buffer, or a frozen capture after
recording has stopped and drained. It converts stereo to the arithmetic mean
of L/R for this small display; it does not alter the engine buffer. During
playback the sampled window follows the queue copy cursor, which is not a
hardware playhead. Otherwise it shows the first 128 frames. Buffers shorter
than 128 frames have no audio scope. Signals larger than 2 scale only the view
and its displayed spectrum; the visible scale factor and unscaled peak/RMS are
reported. This is a preview timer, not a display-link or realtime deadline test.

Each mixer strip has a gain slider in the model's range of 0 to 2, a pan knob
from -1 to 1, and numeric readouts. Drag a knob vertically, or focus it and use
the arrow keys to change pan in steps of 0.05. The custom knob is an ordinary
`NSView` that participates in the responder chain; model updates still go
through the shared model's validated mutation method.

| Action | Entry points |
| --- | --- |
| Open a project | Open button, File menu, Command-O |
| Save a project | Save button, File menu, Command-S |
| Save under another name | File menu, Command-Shift-S |
| Load audio into the selected track | Load Audio button, File menu, Command-L, track context menu |
| Clear the selected media reference | Audio menu or track context menu; explicitly restores the generated source |
| Render the project offline | Render button, Audio menu, Command-R |
| Export the rendered stereo WAV | Export WAV button, File menu, Command-E |
| Play a prepared buffer / stop | Play and Stop buttons, Audio menu; Command-. stops |
| Record input / save the frozen capture | Record and Save Capture buttons, Audio menu |
| Send a virtual MIDI note on/off | MIDI button or Audio menu; track 1, channel 1, note 60, velocity 100 for note-on |
| Project information | Project Info button, application menu, Command-I, track context menu |
| Zoom in / out | View menu, Command-= / Command-- |
| Reset timeline scale | View menu, Command-0 |
| Center selected track's pan | Track context menu |
| Quit | Application menu, Command-Q, main-window close |

Save and Open use `NSSavePanel` and `NSOpenPanel`, then call the same model-backed
helpers used by smoke mode. Failed reads preserve the current project. The
controller tracks unsaved changes and asks before replacing or closing a dirty
project. Canceling a file panel preserves the existing state. The information
panel is a separate `NSPanel` and can be shown and closed repeatedly.

## Audio behavior and limits

The project format accepts more data than this bounded engine. Audio operations
require 1–8 tracks, an integral rate from 8000 through 192000 Hz, and
`ceil(duration * sampleRate)` no greater than 1,048,576 frames. An over-limit
project still opens and retains its full model; its audio action reports the
limit instead of truncating tracks or duration. Loaded files also have the
engine's 64 MiB encoded-byte and 1,048,576 decoded-frame limits. File I/O and
offline rendering run on the serialized control thread and can block it; no
elapsed-time or responsive-rendering guarantee is claimed.

Load Audio passes the chosen WAV/AIFF file through the engine's public file
APIs. Successful loading then adds the absolute `mediaPath` to the selected
track. Invalid or unsupported audio is reported with the operation and actual
OSStatus. A failed load blocks rendering, playback and export until a successful
load or explicit Clear Media action. It never silently recreates the engine to
restore a generated tone. A project with a missing saved path keeps that path
and displays the load failure. Parameter edits preserve paths, stop/drain active
transport, update the engine and require a fresh render.

Render prepares a complete bounded stereo buffer through the original Audio
Units and shared mixer. Playback copies this prepared buffer into AudioQueue
buffers; synthesis is not performed inside the playback callback. Frame-copy
counters include initial control-thread buffer priming as well as callback
copies. They indicate submitted/copied data, not sound heard, hardware latency or
uninterrupted realtime delivery. Start, stop and drain errors remain visible.
There is no undocumented rate conversion or limiter hidden in the controller.

Recording uses preallocated bounded capture storage. The UI reads counters
while recording, never the live sample pointer. Stop drains callbacks before
publishing the frozen recording; reaching capacity asks the control path to
stop as well. Save Capture writes a WAV through the engine, loads that file into
the selected track, and persists its path in the project. Before this save the
capture is transient; replacing it or leaving the project requires an explicit
discard choice. Saving a project alone does not embed an unsaved recording.
Timer invalidation and engine teardown occur on the UI thread; a failed engine
teardown retains it for a retry instead of freeing callback-owned state.

The MIDI button alternates note-on and note-off through the process-local
CoreMIDI path. The UI observes callback counts and applies queued events on the
control thread for the **next render**. It does not claim cross-process input,
physical MIDI devices, future scheduling or live synthesis during playback.
The state row shows readiness, render freshness, actual copied/captured counts,
MIDI received/dropped counts and the engine's last status. A message from a
failed action survives subsequent ordinary model refreshes.

This workload uses a compact controller and the shared model. It does not cover
`NSDocument`, `NSDocumentController`, autosave, versions, undo, drag-and-drop or
accessibility. A child view hosts a real QuartzCore layer tree for the meters and
spectrum, with explicit unavailable/error state. Its model-state checks do not
prove visible compositing or GPU execution. Playback and recording are real
requested API paths whose service/device behavior still needs a working guest
audio environment. The source and linked application alone do not establish
that either operation works on a device.

## Bounded smoke mode

Without arguments the app runs interactively. `--smoke` creates the real AppKit
application and window, schedules assertions on its event loop, then stops the
application and returns zero only if the sequence completed without a failure.
A 30-second signal watchdog writes a structured `MACLINX_EVENT` timeout record
and exits with status 124. A timeout means the smoke operation did not finish;
it does not prove a deadlock. Output is unbuffered so earlier assertions survive
the watchdog's `_exit`.

The assertions cover these independent public paths:

- Main-window visibility, attachment and resizable style; table and mixer counts.
- Slider target/action dispatch and resulting model gain.
- Actual first-responder identity, a synthetic arrow-key event delivered through
  `NSWindow`, and resulting pan mutation.
- Context-menu action dispatch, a nil-target responder-chain action, and a menu
  keyboard equivalent.
- A resize notification and the controller's resulting layout change.
- A bitmap suitable for view caching, a fresh custom draw invocation, valid
  waveform envelopes and an opaque cached pixel. This is a functional drawing
  check, not a visual golden image or a high-DPI quality claim.
- Large-document scrolling, visible-range culling, notification-driven overview
  synchronization and shared selection across views. Captures cover only the
  visible timeline rectangle, avoiding a bitmap of the entire large document.
- A fresh overview drawing pass through at least 4,096 synthetic tiles, valid
  preview analysis, actual layer-tree identity/count/scale, and a roundtrip
  through AppKit backing-coordinate conversion. A `MACLINX_GRAPHICS` JSON record
  explicitly labels layer observations as model state.
- Showing and hiding the information panel; configuring native file panels
  without presenting a blocking modal dialog during smoke execution.
- Actual model-backed Save and Open helpers using a unique temporary project,
  with a mutation between operations and exact restoration of the saved model.
- All eight audio action bindings, a real timer callback, a bounded 4096-frame
  offline AU render, actual rendered-buffer scope input and large-amplitude
  display scaling with invalid-input preservation.
- Export of that original render to WAV, loading it into a track, version-2
  project save/reload, a failed new load that must block rather than synthesize,
  explicit successful-load recovery, and missing saved-media error retention.
- Virtual MIDI note-on/off callback progress with a bounded worker wait, control
  processing before another offline render, and engine/timer teardown.

The audio smoke path uses the generated original WAV in its own fixture
directory. It does not call playback or recording start, and checks their
states/counters remain inactive. Its `MACLINX_AUDIO` JSON explicitly labels the
evidence as offline API state with `device_io_requested: false`. Record/play
buttons are bound to real operations for interactive service testing; the smoke
does not fabricate capture or hardware success. No existing graphics assertion
was removed or relaxed to add these checks.

The smoke path prints each `PASS studio-app.<name>` or `FAIL studio-app.<name>`
and a final `PASS studio-app assertions=<count> failures=0` only when all checks
pass. Exceptions and incomplete smoke execution return failure. A successful
compiler, linker, or packager exit is separate evidence and never produces this
runtime success record.

The project roundtrip creates `/tmp/maclinx-studio-XXXXXX` in the guest and prints
its exact `FIXTURE_ROOT`. It intentionally preserves that fixture for diagnosis.
After the guest has shut down, remove only that printed directory through the
host's known guest-prefix mapping. Do not use a wildcard or delete through a
running guest shell.

## Build, package and execute

Use the source-tree SDK and a Darwin-capable compiler. The repository's common
builder records commands, source hashes, stage results and checked Mach-O
artifacts. From the repository root:

```sh
python3 tools/compatibility/guest.py --probe studio --build-dir /tmp/mx-studio-objects
python3 tools/compatibility/studio.py --build-dir /tmp/mx-studio-bundle \
  --guest-root /path/to/installed/guest
```

The package consists of a real `MaclinxStudioReference.app`, its Mach-O executable,
Info.plist and provenance text. It requires AppKit, Foundation, CoreFoundation,
QuartzCore, CoreGraphics and the engine's AudioToolbox, AudioUnit, CoreAudio and
CoreMIDI paths, plus Objective-C and libSystem, from the explicitly selected
guest library tree. The manifest also includes the original AU/helper sources
declared by the audio and DSP integration. An ad hoc signature does not constitute notarization or
evidence of successful launch.

For an already operational, coordinated guest with its display environment set
up, the registered runner passes `--smoke`, closes standard input, captures the
log, and applies an external timeout as well:

```sh
python3 tools/compatibility/guest.py --probe studio --build-dir /tmp/mx-studio-run \
  --guest-root /path/to/installed/guest --run
```

To launch interactively through the established guest workflow, invoke the
packaged `Contents/MacOS/MaclinxStudioReference` executable without `--smoke`.
Do not run the Mach-O executable as a Linux binary or replace AppKit with host
GUI libraries. Coordinate prefix ownership before launching or shutting down a
shared guest. Follow the upstream Darling guest-testing guide used by this
campaign for display, launcher and fixture-cleanup procedures.

The standalone compilation command for the application source is:

```sh
clang -target x86_64-apple-macos11.0 \
  -isysroot "$PWD/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk" \
  -iframework "$PWD/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk/System/Library/Frameworks/CoreServices.framework/Frameworks" \
  -D__DARWIN_ONLY_UNIX_CONFORMANCE=1 -fblocks -fobjc-exceptions -fno-objc-arc \
  -std=gnu11 -Wall -Wextra -Werror -c tests/maclinx/appkit/StudioApp.m \
  -o /tmp/StudioApp.o
```

## Public contracts and provenance

The application and fixtures were independently written using the repository's
public AppKit/Foundation declarations and these public Apple contracts. No
external sample implementation, proprietary program, restricted Apple source,
binary disassembly or application assets informed the code.

- [Custom NSView drawing and event handling](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/CocoaViewsGuide/SubclassingNSView/SubclassingNSView.html):
  custom initialization, drawing invalidation and input handling.
- [Cell-based table data sources](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/TableView/PopulatingCellTables/PopulatingCellTables.html):
  row counts and values supplied by the application's model.
- [Key-event handling](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/EventOverview/HandlingKeyEvents/HandlingKeyEvents.html):
  window dispatch to the first responder and custom key handling.
- [NSWindow first-responder changes](https://developer.apple.com/documentation/appkit/nswindow/makefirstresponder(_:)):
  both the result and resulting first-responder identity are checked.
- [Menu key equivalents](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/MenuList/Articles/SettingMenuKeyEquiv.html):
  key strings and modifier masks are set independently.
- [NSView bitmap caching](https://developer.apple.com/documentation/appkit/nsview/cachedisplay(in:to:)):
  capture the custom view into the compatible bitmap returned by AppKit.
- [Open and Save panels](https://developer.apple.com/library/archive/documentation/FileManagement/Conceptual/FileSystemProgrammingGuide/UsingtheOpenandSavePanels/UsingtheOpenandSavePanels.html):
  user-selected document URLs feed the model's actual file operations.
- [Timer invalidation](https://developer.apple.com/documentation/foundation/timer/invalidate()):
  invalidate on the installing thread and release the timer's retained target.
- [Lossless string encoding](https://developer.apple.com/documentation/foundation/nsstring/data(using:allowlossyconversion:)):
  strict media-path encoding; the schema and size limits are original workload choices.

Declarations used are in `src/external/cocotron/AppKit/include/AppKit/` and the
Foundation headers exposed through the source SDK. This code adds no framework
API, implementation workaround, bundle-ID exception or production diagnostic.
Its logging and watchdog are intentional behavior of this documented test app.
