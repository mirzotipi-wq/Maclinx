# Studio graphics workload and evidence boundaries

This original extension exercises a large AppKit document, shared selection and
scroll observations, waveform drawing, and a QuartzCore layer tree. The geometry
and signal analysis are actual application code shared with the portable test.
No external application interface, assets, sample implementation or proprietary
binary was used.

## Source responsibilities

| Source | Behavior |
| --- | --- |
| `StudioApp.m` | Window/controller, track table, repeated-preview timeline, mixer, actions, model-backed files and bounded smoke assertions. |
| `StudioProject.m` | Validated project model and property-list persistence; version 2 adds optional external media references. |
| `StudioWaveform.c` | Existing sine generation and min/max envelope bins, reused unchanged. |
| `StudioGraphics.c` | Visible interval selection and fixed-size RMS, peak and spectrum calculations. |
| `StudioGraphicsView.m` | AppKit waveform/overview, hosted QuartzCore meter/spectrum layers, owned audio-buffer previews and backing-coordinate observations. |

These five display/model sources use Foundation, CoreFoundation, AppKit,
QuartzCore and CoreGraphics. The integrated Studio manifest additionally uses
`../integration/StudioAudio.cpp` and the original AU/mixer helper sources, with
their declared audio framework dependencies, Objective-C and libSystem.
There are no new production framework APIs, dependency pins or host GUI adapters.

## Large timeline and synchronized views

The document has 512 original preview tiles per model track. The default eight
tracks produce 4,096 tiles, each with a waveform and three drawn control marks.
Those control marks are drawing elements, not thousands of interactive controls.
At zoom 1 the document is 41,108 points wide. Zoom ranges from 0.25 to 4; it
changes geometry directly and does not promise animated interpolation or a
measured smooth frame rate. Model imports can contain 1–64 tracks.

`MXStudioVisibleIndices` finds the half-open index range intersecting a supplied
dirty rectangle. The timeline uses it for both clip columns and track rows;
only intersecting tiles generate waveform drawing commands. The separate
overview intentionally draws all 512 tiles per track at reduced size. This
gives both bounded viewport drawing and a thousands-of-elements drawing path.
The smoke capture caches only the visible timeline rectangle, never the entire
large document.

The overview receives the clip view's `documentVisibleRect` after actual
`NSViewBoundsDidChangeNotification` events and the timeline's frame-change
notifications. Its highlighted viewport uses the full document dimensions.
Table selection, timeline highlight and signal-analysis selection share the
same validated model and controller. Existing Save, Open and unsaved-change
behavior remains in place; the new preview tiles are not added to project files.

For generated tracks each tile repeats the first 2,048 consecutive synthetic samples.
The ruler maps tile indices over project duration for a scrollable workspace.
The repeated waveform is not an audio segment at that ruler position. It is a
drawing fixture, not an audio-editing model or playback transport.
Tracks with `mediaPath` show media placeholders instead of generated waveforms;
they do not claim to display the decoded file at a timeline position.

## Signal preview and layer tree

Before a current engine buffer exists, a generated track supplies frequency,
gain, mute state and rate to the original sine helper. Its first 128 samples
feed a fixed-size direct DFT, RMS and peak. A media reference has no generated
replacement: its initial source label explicitly says no rendered buffer exists.

The integrated app's 100 ms UI timer copies exactly 128 mono samples from the
actual rendered stereo buffer, or from a frozen recording only after stop and
callback drain. L/R are averaged for this display. `setAudioPreviewSamples:`
copies into view-owned storage immediately; it retains no engine pointer. Its
fixed count, finite input and source-label checks complete before publication;
invalid input preserves the previous preview. The controller clears stale or
blocked audio previews explicitly. Selection/model refreshes still update the
generated view before a subsequent actual-buffer timer update.

An actual mix may exceed the original helper's [-2,2] input bound. The view
computes peak/RMS from the original finite float samples using double arithmetic
and scales only its waveform/DFT input to fit the display range. It reports the
scale factor; spectrum amplitudes displayed in the layers use that same factor.
The audio buffer is unchanged and there is no limiter or audio normalization.
Generated data, rendered mix, stopped captured input and the original amplitude
validation fixture each have distinct source labels. All these calculations
remain on the UI thread; the timer provides no realtime deadline guarantee.

For sample rate `Fs`, spectrum bin `k` represents `k * Fs / 128`, for bins 0
through 64. Amplitudes use `1/128` scaling at DC/Nyquist and `2/128` elsewhere.
The fixture uses a rectangular sample window; frequencies between bins exhibit
ordinary spectral leakage. It is a compact original application calculation,
not a replacement for Accelerate/vDSP. The portable tests use coherent original
signals, orthogonality and Parseval's identity as independent numerical oracles.

The graphic view draws the waveform and overview through `NSBezierPath` and
AppKit text. A separate child `NSView` hosts a real `CALayer` root and 67 child
layers: peak, RMS and 65 spectrum bins. The root is supplied before enabling
`wantsLayer`; the hosting child has no custom `drawRect:` or child NSViews.
`CATransaction` updates frames, colors, opacity and scale with implicit actions
disabled. Signal layers use opacity 0.85, making compositing part of the requested
rendering workload. Original peak values above 1 change peak color. The meter
range is 0–2 before the explicitly reported display scaling. Invalid analysis
hides the signal bars.

If the requested layer APIs cannot prepare the tree, the view reports the
unavailable or exception state and the layer-model smoke assertion fails. It
does not substitute painted bars or report GPU success. A prepared layer tree
only establishes public API model state; it does not prove that a compositor
displayed its pixels or used a GPU.

## Backing scale and observation format

The view reads the real window's `backingScaleFactor` and uses the public
`convertRectToBacking:` / `convertRectFromBacking:` methods for coordinate
observations. It updates each hosted layer's `contentsScale` on attachment,
layout and `windowDidChangeBackingProperties:`. No scale of 2 is forced and no
high-DPI display is invented. A roundtrip at scale 1 is valid API evidence but
does not qualify a scale-2 display transition or raster quality.

Smoke mode emits one `MACLINX_GRAPHICS` JSON record after the graphics assertions.
It records schema/kind, analysis validity, preview RMS/peak, layer state/count,
`layer_evidence: "model-state-only"`, observed backing scale and dimensions,
roundtrip dimensions, drawing counts, viewport updates, document size and tile
counts. It also records the preview source, whether it came from a supplied
audio buffer, copied-buffer update count and display scale. Nonfinite numeric observations serialize as null. The record contains
no FPS, timing deadline, dropped-frame, GPU, display-link or performance metric.

Runtime assertions added to the existing bounded smoke sequence cover:

- A document wider than 10,000 points and at least 4,096 default tiles.
- Scrolling past 1,000 points, actual bounds-notification progress and matching
  overview coordinates.
- A fresh viewport draw with a nonempty proper subset of timeline tiles.
- Selection synchronization and valid shared analysis.
- A fresh overview drawing pass through at least 4,096 tile elements.
- Hosted layer identity, 67 children, nonzero root bounds and actual scale.
- Finite positive backing geometry, coordinate roundtrip and serializable JSON.

These assertions complement the existing menu, responder, mixer, window, panel
and model-backed file checks. The 30-second internal watchdog remains in force;
timeout is an incomplete operation, not proof of deadlock.
Wave 10 preserves every graphics assertion and adds actual rendered-buffer
preview checks plus a clearly labeled original constant-amplitude fixture that
tests display scaling and rejection without overwriting the last copied data.

## Portable checks and strict compilation

From the repository root, with a suitable native compiler and CMake:

```sh
cmake -S tests/maclinx -B /tmp/maclinx-graphics-host
cmake --build /tmp/maclinx-graphics-host --target studio_graphics --parallel 4
ctest --test-dir /tmp/maclinx-graphics-host -R '^studio_graphics$' --output-on-failure

clang -std=c11 -Wall -Wextra -Werror -Itests/maclinx/appkit \
  tests/maclinx/appkit/StudioGraphics.c \
  tests/maclinx/graphics/studio_graphics_contracts.c -lm \
  -o /tmp/maclinx-studio-graphics
/tmp/maclinx-studio-graphics

python3 tools/compatibility/guest.py --probe studio \
  --build-dir /tmp/maclinx-studio-objects
```

The portable driver executes the actual `StudioGraphics.c`. It compares every
candidate interval with an independent linear intersection oracle, including
empty ranges, gaps, endpoints, fractional coordinates and invalid values. A
review regression pins the case where quotient rounding included an extra tile
at an exact fractional boundary. Bounded binary searches now compare actual
interval endpoints. Invalid geometry leaves the caller's output unchanged.

Signal checks cover zero, DC, two coherent tones, RMS, one-sided amplitude
normalization, Parseval, Nyquist, NaN, out-of-range input and alias rejection.
Invalid analysis leaves all outputs unchanged. The API requires readable
128-float input and appropriately sized, disjoint output buffers; C cannot
prove arbitrary caller memory is readable.

Normal and ASan/UBSan runs execute 263,726 assertions, mostly repeated interval
comparisons. This is not a count of independent API tests or rendered frames.
Leak detection is disabled in the traced campaign environment; no successful
leak-check claim is made. The host execution proves these shared C algorithms,
not AppKit, QuartzCore, Darwin ABI or the guest application running.

The changed Objective-C files, shared C file and C driver also compile strictly
through the source SDK as x86-64 Mach-O with `-Wall -Wextra -Werror`, blocks,
manual retain/release and Objective-C exceptions. Real executable linkage and
package signing remain separate stages in the common guest/package reports.

## Public contracts and existing implementation

- Apple [NSView drawing](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/CocoaViewsGuide/SubclassingNSView/SubclassingNSView.html)
  and [scroll view configuration](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/NSScrollViewGuide/Articles/Creating.html)
  describe the existing public view and scrolling APIs.
- Apple [scrolling programmatically](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/NSScrollViewGuide/Articles/Scrolling.html)
  documents clip-view movement and reflecting its scrollers.
- Apple [Core Animation integration and resolution changes](https://developer.apple.com/library/archive/documentation/GraphicsAnimation/Conceptual/HighResolutionOSX/CapturingScreenContents/CapturingScreenContents.html)
  distinguishes layer hosting from backing and documents hosted-layer scale
  responsibility and backing-property notifications.
- Apple [high-resolution conversion APIs](https://developer.apple.com/library/archive/documentation/GraphicsAnimation/Conceptual/HighResolutionOSX/APIs/APIs.html)
  describe conversion between logical and backing coordinates.

The pinned repository already implements the selected public interfaces in
`src/external/cocotron/AppKit/NSView.m` (`setWantsLayer:`, `setLayer:`, frame/bounds
notifications and backing conversion) and `NSWindow.m` (`backingScaleFactor`).
QuartzCore's existing `CALayer` and `CATransaction` declarations are used directly.
This extension preserves those implementations; no runtime API is mocked.

## Remaining execution and performance boundaries

No working guest/display session was available for this wave. No Studio smoke
assertion, cached GUI pixel, layer-composited frame, display scale transition,
font/color comparison or screenshot has therefore been observed. No CPU-versus-
GPU comparison, Metal/Vulkan/OpenGL operation, realtime waveform, animation
cadence, frame rate or latency result is claimed.

A future display run requires a coordinated functional guest with its launcher
privileges, real window server/display configuration and identified graphics
dependencies. Run the registered `studio --smoke` lane and preserve its required
PASS marker and JSON observations. Only then add separate captures and measured
frame timing, retaining the distinction between AppKit bitmap drawing, layer
presentation and GPU execution. The integrated AU/audio paths are now present
in the source; their GUI, service and hardware execution remains separate from
the portable graphics-helper evidence described above.
