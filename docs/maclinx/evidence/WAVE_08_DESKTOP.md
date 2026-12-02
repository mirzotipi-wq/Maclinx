# Wave 08 desktop — original Studio graphics workload

## 1. Investigation

Read AGENTS.md and the Wave 07 handoff, then inspected the existing Studio model,
waveform helper, controller and smoke path. Reviewed the pinned Cocotron AppKit
layer, bounds/frame-notification and backing-coordinate implementations and
QuartzCore public declarations. This assignment owns only the Studio graphics
extension, its portable helper test and documentation. Other workers own
display-link and pixel/media production work; root owns CMake, manifest,
packaging and commits. No proprietary materials or native GUI substitute used.

## 2. Findings

The Wave 05 workload had a compact waveform view but no large document, overview,
signal scope or hosted layer tree. Its existing model, waveform envelopes,
menus, responder checks, panels and file persistence were useful reusable paths.

Pinned `NSView.m:3029` and `:3043` implement layer requests and supplied layers;
`:4298` implements backing conversion. `NSWindow.m:5817` obtains backing scale
from the platform window/screen. Their presence supports writing a real public
API workload, but does not establish rendering in the absent guest/display.
Source inspection also confirmed `NSView setFrame:` forwards size changes
through `setFrameSize:`, supporting the graphics view's existing resize override.

## 3. Implemented

Added a large original tile timeline: 512 repeated waveform previews per model
track, 4,096 at the default eight tracks, 41,108 points wide at zoom 1. Zoom
ranges from 0.25 to 4. A shared visible-interval helper culls columns and rows.
Each tile has three drawn control marks; these are drawing elements, not
thousands of interactive controls or serialized audio clips.

Added a selected-track 128-sample waveform, RMS/peak and 65-bin direct-DFT
preview. A real hosted QuartzCore root contains 67 meter/spectrum layers, uses
explicit opacity and transaction updates, and reports unavailable/exception
state. The AppKit overview draws all tile elements and outlines the actual
timeline viewport. Clip bounds and document-frame notifications synchronize
the views; table selection and the existing model synchronize signal data.

Added smoke assertions for scrolling/notification progress, culling, selected
track, thousands of overview draw elements, real layer model identity/count/
scale, backing-coordinate roundtrip and serializable `MACLINX_GRAPHICS` data.
The existing save/load, controls, menus, panels and watchdog remain. Timeline
bitmap capture now covers only the viewport, not the entire large document.

## 4. Files modified

- `tests/maclinx/appkit/StudioApp.m`: large timeline, shared view integration,
  notifications, layout and bounded smoke checks.
- `StudioGraphics.h/.c`: original app-local geometry and preview calculations.
- `StudioGraphicsView.h/.m`: actual AppKit/QuartzCore workload and observations.
- `tests/maclinx/graphics/studio_graphics_contracts.c`: independent interval and
  signal-equation oracles against the actual shared C implementation.
- `tests/maclinx/appkit/README.md` and `GRAPHICS.md`: controls, architecture,
  reproducible commands and evidence boundaries.

Key source locations: `StudioGraphics.c:7` culling and `:54` analysis;
`StudioGraphicsView.m:62` layer-state checks, `:71` layer updates, `:125` signal
input, `:147` custom drawing and `:194` observations. `StudioApp.m:222` timeline
drawing, `:458` viewport synchronization and `:674` onward graphics assertions.
Root separately registers the five app sources and portable test target.

## 5. Public references and provenance

- Apple [custom NSView drawing](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/CocoaViewsGuide/SubclassingNSView/SubclassingNSView.html).
- Apple [scroll view configuration](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/NSScrollViewGuide/Articles/Creating.html)
  and [scrolling](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/NSScrollViewGuide/Articles/Scrolling.html).
- Apple [layer hosting and scale](https://developer.apple.com/library/archive/documentation/GraphicsAnimation/Conceptual/HighResolutionOSX/CapturingScreenContents/CapturingScreenContents.html).
- Apple [high-resolution coordinate APIs](https://developer.apple.com/library/archive/documentation/GraphicsAnimation/Conceptual/HighResolutionOSX/APIs/APIs.html).

Only documented public contracts and existing repository declarations informed
the native integration. Signal equations, geometry, test vectors and visual
organization are original. No sample implementation was copied; no proprietary
application, binary disassembly or restricted Apple source was accessed.

## 6. Decisions

Reuse the existing validated model and sine/envelope helpers. Keep the fixed
128-point direct DFT application-local; this is not a new framework DSP API.
The previews update on model/selection changes, without an animation timer,
audio capture/output stream or realtime timing claim. AU integration stays in
the separately assigned later wave.

Use a distinct hosting child for Core Animation, with no custom drawing or
NSView children inside it. Missing layer support is visible and fails the
layer-state smoke check. Do not substitute painted bars. Model state, AppKit
bitmap drawing, presented layers and GPU execution are separate evidence.

Observe actual window backing scale and public coordinate conversions; never
force a fictitious scale-2 display. Preserve all existing behavior assertions
and failure markers. Do not measure frame rate from CPU helper execution.

## 7. Commands

```sh
source $CAMPAIGN/env.sh
cmake -S tests/maclinx -B /tmp/maclinx-graphics-host
cmake --build /tmp/maclinx-graphics-host --target studio_graphics --parallel 4
ctest --test-dir /tmp/maclinx-graphics-host -R '^studio_graphics$' --output-on-failure

clang -std=c11 -Wall -Wextra -Werror -Itests/maclinx/appkit \
  tests/maclinx/appkit/StudioGraphics.c \
  tests/maclinx/graphics/studio_graphics_contracts.c -lm \
  -o /tmp/maclinx-studio-graphics
/tmp/maclinx-studio-graphics

python3 tools/compatibility/guest.py --probe studio \
  --build-dir /tmp/maclinx-studio-guest \
  --guest-root /path/to/identified/guest --link
```

Exact executed strict SDK commands and artifact hashes are in
`campaign/wave08-desktop/compile-report.json`; normal/sanitizer commands are in
`native-report.json`. Strict compilation uses x86-64/macOS 11 source SDK,
`-Wall -Wextra -Werror`, blocks, the SDK CoreServices subframework path and
Objective-C exceptions/manual ownership. Sanitizers use
`-fsanitize=address,undefined -fno-omit-frame-pointer -g`, with
`ASAN_OPTIONS=detect_leaks=0:halt_on_error=1` and
`UBSAN_OPTIONS=halt_on_error=1`.

## 8. Passing evidence

The actual shared helper passes **263,726 assertions** normally and under
ASan/UBSan; logs are `campaign/wave08-desktop/native.log` and `asan.log`. Most
assertions are repeated interval comparisons, not independent tests or frames.
The independent oracle enumerates interval intersections. Signal oracles cover
zero/DC, coherent two-tone amplitude/RMS, Parseval, Nyquist and invalid/alias
preservation. Root's full sanitizer CTest lane passes 27 entries, including the
integrated `studio_graphics` target (`campaign/wave08-san-tests.log`).

All four changed/new test translation units compile strictly and have inspected
x86-64 Mach-O object headers. Root then compiled all five actual Studio sources
and linked a real x86-64 Mach-O executable against the identified isolated
library tree. The final source hashes match
`campaign/wave08-studio/report.json`; its executable SHA256 is
`29f68148e790cc426230de6597502c4581d6f792b048c4ff595595b7727a7f4d`.
The report explicitly records `guest_execution: not_performed` and
`behavior_validated: false`. Graphics/Foundation lower dependencies still come
from the identified public Darling release; this is not a complete current
guest build or runtime qualification.

## 9. Failures

Initial strict `StudioGraphicsView.m` compilation found undeclared AppKit text
attribute constants. Importing the actual `AppKit/NSAttributedString.h` public
header resolved it. The original failure remains in
`campaign/wave08-desktop/StudioGraphicsView.m.log` and
`compile-initial-report.json`; final compile logs are separate and empty.

Review reproduced a genuine error in the first culling implementation: count
32, origin 0, pitch 0.1, extent `0.1*0.9`, visible origin 0.19 and extent `0.1/3`
returned indices `[1,2]` while direct endpoint intersections returned `[2]`.
Quotient rounding selected an extra preceding tile. The before binary and
observations are retained as `geometry-before-review.so` and
`geometry-culling-before.json`. Endpoint binary searches fix the case and a
focused regression passes. This is a workload-helper correction, not a claimed
upstream AppKit defect.

## 10. Not executed

No Studio guest assertion, window interaction, cached GUI pixel, visible layer
composition, high-DPI transition, screenshot, font/color comparison, animation
frame, display-link event, Metal/OpenGL/Vulkan call or GPU resource operation
ran. No FPS, CPU/GPU comparison, latency or performance result is claimed.
The root launcher/display setup blocker persists. No host GUI was substituted.

## 11. Review and corrections

Self-review tightened finite/representable geometry, replaced quotient culling,
bounded captures to the viewport, cleared invalid analysis state and checked
the actual layer-root scale. Hosted layer opacity and flipped coordinates are
explicit. Parent reviewed compilation/integration and requested the missing
AppKit header correction. The audio engineer independently reviewed final
geometry/DFT checks, the view and layout call, finding no new actionable issue.
No production framework, dependency or display-link file was modified here.

## 12. Limits

Timeline tiles repeat a short sample window and are not audio clips at ruler
positions. Drawn control marks are not independent input widgets. Meter and
spectrum values describe synthetic sample data, not backend audio. The
rectangular 128-sample DFT is coarse and may show leakage; it does not promise
an audio analyzer's resolution or optimized performance. Zoom is stepped, not
qualified smooth animation. UI work stays on the control thread.

Layer preparation can succeed without a displayed frame; the JSON labels this
`model-state-only`. Coordinate roundtrip at scale 1 cannot qualify scale-2
rendering. Portable helper tests do not exercise Darwin or any framework.
Arbitrary C buffer readability remains a caller precondition. Leak detection
was disabled because the environment is traced; no leak-check pass is claimed.

## 13. Dependencies and cleanup

No new submodule, service, binary download or dependency pin was introduced by
this worker. Root's manifest adds QuartzCore/CoreGraphics to existing AppKit,
Foundation/CoreFoundation/objc linkage. Existing data/helper sources remain
unchanged. GUI observers are removed on controller destruction; manually owned
views/model/layers are released; hosted layers are detached during teardown.
Build artifacts and failure evidence stay under the campaign directory.

Future execution needs a coordinated functional Darling guest with launcher
privileges, real window-system/display configuration and identified graphics
dependencies. The existing smoke fixture retains its exact unique temporary
project directory for diagnosis; follow the README's scoped cleanup guidance.

## 14. Next work

The Wave 08 assigned Studio scope now has actual compiled/linked workload code
and meaningful shared-algorithm tests. Run the existing bounded guest lane when
the launcher/display is usable and preserve all PASS/FAIL and JSON evidence.
Then separately measure frame timing and capture visual output; do not infer
smoothness, GPU execution or high-DPI quality from this wave's build results.
Continue the parent's Wave 09 CoreMedia rational-time assignment.

## 15. Instructions for continuation

Read `tests/maclinx/appkit/GRAPHICS.md` before interpreting observation fields.
Preserve model-backed persistence, strict failures and independent numerical
oracles. Keep preview generation separate from future audio/render scheduling.
Retain source hashes and separate host-helper, SDK-object, executable-link,
package and actual guest/render evidence in capability records.

Final key source SHA256 (full manifest in
`campaign/wave08-desktop/source-hashes.json`):

| File | SHA256 |
| --- | --- |
| `StudioApp.m` | `4acaa497efc9c0839c4b49bed3b11cffe3b3c16912a7faf37f9f4d2488de8e64` |
| `StudioGraphics.c` | `d6b4bf2c9d8d8f0bd64fa5cb18864bcf0a6d40c99d1f159ebaa30a23cf335e77` |
| `StudioGraphics.h` | `f94471d29ed71cefc360a597a39d2a23bec19b1caa3f2df40927c7cf855237e0` |
| `StudioGraphicsView.m` | `0388f3701b51bd40fc6876e5a219b11b128bf76797b2b2c9774de6aacbba9227` |
| `studio_graphics_contracts.c` | `d8ae635dcceec3e640b5175748f127acc18185111732d5301a51fa536b6f8d77` |

No commit or push was made by this worker.
