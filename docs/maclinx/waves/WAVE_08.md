# Wave 08 — Graphics contracts and original desktop workloads

This wave consumes the verified Wave 07 audio/MIDI framework links and the
established guest-installation blocker. It implements graphics contracts and
an actual AppKit/QuartzCore workload, without treating native arithmetic or
successful links as rendered output. Work was split between the coordinator
and three reusable independent engineering contexts.

## 1. What was investigated

Reviewed CoreVideo display-link lifecycle, pixel storage, attachments and
texture ownership; CoreMedia video descriptions and image matching; the
existing Studio AppKit workload; Cocotron backing coordinates and layer hosting;
and Linux display/GPU prerequisites. Followed the framework build dependencies
through IOSurface, OpenGL and the Darwin kernel service boundary. The existing
Metal/Vulkan, CoreGraphics, CoreText, CoreImage and ImageIO infrastructure was
retained; this wave does not claim broad implementation of those frameworks.

## 2. What was discovered

Display links reported success for invalid lifecycle transitions, exposed a
display-ID data race and reported definite zero latency without a device
measurement. Pixel layout arithmetic could overflow, external planar wrapping
was a stub, and planar base/stride results did not describe their storage
correctly. Video-description matching omitted formatting attachments and row
stride, and extensions were not deeply snapshotted.

Studio lacked a large scrolling document, synchronized overview, hosted layer
model and backing-coordinate observations. The host has neither a display
session nor `/dev/dri`; tool presence alone cannot establish rendering.
Full current graphics links exposed newer lower-runtime APIs missing from the
identified older public Darling fixture. These are concrete fixture/dependency
failures, not missing-current-source conclusions.

## 3. What was implemented

Display-link Start/Stop now return the named documented errors. Display and
period publication share the existing mutex; foreign display calls, callbacks
and captured-owner destruction stay outside it. Setup failures are handled,
oversized display arrays are rejected, and unknown latency remains indefinite.
The public header also supports plain C without Blocks.

CoreVideo gains checked layout arithmetic shared with native tests, external
planar wrapping with copied address arrays and preserved release ownership,
aggregate planar row coverage and correct descriptor-or-NULL base semantics.
CoreMedia compares eleven common formatting keys in either attachment mode,
deep-copies video extension values, checks row stride and implements typed
common-key, clean-aperture and presentation-dimension APIs.

The empty-result distinction between `CVBufferCopyAttachments` and
`CMCopyDictionaryOfAttachments` is preserved. The latter copies the public
CoreVideo attachment view with the requested allocator, so allocation failure
is not turned into empty success. Its borrowed-view copy requires serialized
attachment mutation; no atomic snapshot under concurrent CV writers is claimed.
Existing CoreMedia attachment assertions and its separate store-backed quirk
remain unchanged. Typed enum temporaries/conversions fix the bridge's C type
mismatch.

Studio now has 512 repeated waveform tiles per track, 4,096 at the default
eight tracks, a synchronized overview, selected-track waveform/spectrum/RMS
preview, and 67 actual hosted CALayers. The tiles and their marks are drawing
elements, not thousands of interactive controls or serialized audio clips.
Previews update on model/selection changes; continuous animation and live audio
are later integration work. Smoke checks inspect real layer model state,
scroll notifications, backing-coordinate round trips and bounded bitmap data.

The diagnostic CLI gains `graphics`, a read-only prerequisite observation.
The guest builder recognizes an explicitly declared blocked exit/marker only
when no success/failure assertion contradicts it. It retains required success
markers and failure propagation. Source-specific warning policy and ordinary
linker flags support documented current-source probes without unresolved-symbol
overrides.

## 4. Which files were modified

Production changes are in `CoreVideo/{include,src}` and
`CoreMedia/{include,src}`, principally CVDisplayLink, CVPixelBuffer, CMCore and
CMAttachment. Original probes and native helpers live in
`tests/maclinx/graphics`; the application remains in `tests/maclinx/appkit`.
The coordinator updated `tests/maclinx/CMakeLists.txt`, the guest manifest and
builder, diagnostics, capability evidence and this wave's reports.

Two separate CI fixes already published during integration initialize three
pinned loader-header dependencies and wrap the inherited commpage feature
query for host compilers without changing XNU. The final Mach-O fixture tool
discovery also accepts Ubuntu's versioned `ld64.lld-18` executable. No gitlink
revision or submodule implementation was modified.

## 5. Which public references were used

The specialist notes link the exact Apple display-link, pixel-buffer,
video-description, attachment, AppKit drawing/scrolling, layer-hosting and
high-resolution contracts. All new code, signals and test vectors are original.
No restricted source, proprietary application input or copied external
implementation was used.

Additional coordinator references:

- [Linux DRM render nodes](https://docs.kernel.org/gpu/drm-uapi.html#render-nodes).
- [Khronos Vulkaninfo documentation](https://github.com/KhronosGroup/Vulkan-Tools/blob/main/vulkaninfo/vulkaninfo.md).
- [CoreMedia attachment copies](https://developer.apple.com/documentation/coremedia/cmcopydictionaryofattachments(allocator:target:attachmentmode:)).
- [CoreVideo attachment copies](https://developer.apple.com/documentation/corevideo/cvbuffercopyattachments(_:_:)).
- [Ubuntu LLVM18 package file list](https://packages.ubuntu.com/noble-updates/amd64/lld-18/filelist).

## 6. Which architectural decisions were made

Preserve inherited rendering, timer and ownership mechanisms. Put checked
pixel arithmetic in the actual CoreVideo helper and exercise that same helper
on Linux. Route CoreMedia through CoreVideo's public attachment APIs. Keep
Studio's fixed-size DFT as a small application fixture, not a second vDSP
implementation. Rebuild all CoreVideo units after its private buffer layout
change; mixing old and new CoreVideo objects is not a supported installation.

Full framework links retain ordinary undefined-symbol errors. The pixel/media
executable instead embeds the relevant current production objects and uses
normal dead stripping to omit unused GPU entry points; current texture type
owners are included so the exercised CPU object layout is consistent. Its link
does not establish a complete graphics framework or GPU path.

## 7. Which commands were executed

Exact argument arrays, source hashes, logs and outcomes are in
[WAVE_08_BUILD.json](../evidence/WAVE_08_BUILD.json). Paths are normalized as
`$REPO`, `$CAMPAIGN`, `$LINK_ROOT` and `$HOST_DEPS`. Representative commands:

```sh
cmake -S tests/maclinx -B /tmp/maclinx-contracts -DMACLINX_SANITIZERS=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build /tmp/maclinx-contracts --parallel 4
ctest --test-dir /tmp/maclinx-contracts --output-on-failure
python3 tools/compatibility/compat.py --output /tmp/graphics.json graphics
python3 tools/compatibility/guest.py --probe displaylink-current-source --build-dir /tmp/displaylink --guest-root "$LINK_ROOT" --link
python3 tools/compatibility/guest.py --probe pixelmedia-current-source --build-dir /tmp/pixelmedia --guest-root "$LINK_ROOT" --link
python3 tools/compatibility/guest.py --probe studio --build-dir /tmp/studio --guest-root "$LINK_ROOT" --link
```

Local sanitizer runs use `ASAN_OPTIONS=detect_leaks=0` because LeakSanitizer's
tracing prerequisite is unavailable; ASan/UBSan remain active. CI does not
disable leak checking. The real signing-checker environment was enabled for
the Python package regressions.

## 8. Which tests passed

All **27 integrated CTest entries** pass in the instrumented host build,
including **151 Python tests**. The actual CoreVideo layout helper passes
80,841 assertions, and the actual Studio geometry/analysis helper passes
263,726 assertions, both normally and with ASan/UBSan. These counts include
repeated boundary/matrix cases, not that many separate APIs.

The final five Studio source files compile strictly and link to an x86-64
Mach-O executable. Current-source display-link and pixel/media executables
also link with ordinary unresolved-symbol checking. The latter retains
unused-parameter warnings in two unchanged texture-cache units while keeping
changed units strict. Separate C/no-Blocks display-link header compilation
passes. All seven CoreVideo, seven IOSurface and ten CoreMedia translation
units compile; their full framework links are separately blocked below.

GitHub's Ubuntu run at `856fe179` confirms all 25 then-published host CTest
entries pass with its compiler and sanitizer configuration. Its following
Mach-O fixture stage was blocked by tool-name discovery, not a test assertion.
The versioned-tool discovery correction passes the full original fixture
build locally with 33 independent metadata checks using an isolated PATH;
that local tool is LLVM19 under a versioned alias, not an LLVM18 execution claim.

## 9. Which tests failed

Initial compile attempts exposed missing source SDK IOKit/libtrace headers,
an omitted AppKit attributed-string import, a host-test include path and
different enum-pointer types in the CoreMedia bridge. These were resolved
using the actual pinned headers and scoped source/build corrections.

Discovery of the new Python graphics test initially polluted import search
paths and broke two discovery modules. Loading its exact module by file path
resolved both; all 151 tests subsequently pass.

Complete CoreVideo linking fails on newer IOSurface/OpenGL symbols absent from
the older fixture. Complete IOSurface linking fails on newer Darwin IOSurface
service entry points and logging exports. Complete CoreMedia linking then
lacks the current CoreVideo API. Three of four unchanged OpenGL units compile;
the remaining unit needs the pinned IOKit HID header dependency. These failures
are retained in the evidence and are not hidden by dynamic symbol lookup.

## 10. Which tests could not be executed

No guest API assertion, AppKit screenshot, presented CALayer, display callback,
GPU shader, vblank, physical frame or latency measurement ran. The established
guest launch/install blocker remains. The read-only host report records no
display variables or DRM nodes and makes no claim that software/headless
rendering is impossible. A valid no-display result in the display-link probe
is exit 77 plus its exact blocked marker; unexpected query errors still fail.

## 11. Which regressions were introduced and resolved

Independent review caught finite clean-aperture operands overflowing their
derived coordinates, a permanently cached allocation failure and unjustified
zero latency. All were corrected, with scoped regression probes.

Studio review caught floating-point quotient rounding including a nonintersecting
tile. Bounded endpoint searches replace that calculation and the original
fractional-boundary regression passes. Audio review found no further actionable
issue in the final helper/view.

Cross-layer review caught the different empty CoreMedia/CoreVideo attachment
contracts. The bridge now preserves CoreMedia's empty dictionary, allocator
and later-mutation independence; its inherited assertions were not weakened.

## 12. Which technical limitations remain

Display timing remains software scheduling; timestamp-version validation and
extreme TranslateTime overflow are still open. Pixel/attachment runtime
ownership probes are linked but unexecuted. Borrowed CoreMedia copies require
serialized mutation. Existing broader attachment setter/alias/OOM behavior,
IOSurface sharing, hardware refresh and graphics concurrency remain unqualified.

Studio has event-driven synthetic previews and layer models, not validated
continuous animation, live spectrum analysis or measured drawing performance.
Metal and Vulkan execution remain unverified. No compatibility percentage or
Logic Pro launch claim follows from these results.

## 13. Which dependencies block further progress

A coherent current guest runtime is required, including current kernel
IOSurface service exports, IOSurface/OpenGL frameworks and their native
bridges. A runnable guest, display session and suitable backend are needed
before graphics assertions can run. Source SDK prerequisites are exact pinned
IOKitUser/libtrace dependencies; no declaration was fabricated to avoid them.

## 14. Tasks assigned to the next wave

Wave 09 covers Accelerate umbrella/C++ linkage, vDSP windows and complex
transforms with independent numerical oracles, CoreMedia rational-time
arithmetic and AVFoundation requested-PCM extraction through AudioToolbox.
Wave 10 will integrate original AU/MIDI/PCM behavior into Studio and refresh
the complete evidence/limitations/handoff.

## 15. How the next wave should perform those tasks

Reuse the source SDK, current audio link fixture and original probes. Preserve
lower-layer boundaries, typed ABIs, errors and callback ownership. Keep native
math, current-source links, installed-framework links and actual guest behavior
separate. Repair concrete defects before extending breadth. Record full source
identity and failed stages, and leave hardware/real-time claims pending actual
measurement.

## Work-package reconciliation

| Assignment | Scoped result |
| --- | --- |
| WP071 | Documented display-link lifecycle errors implemented; strict compile and current-source link. |
| WP072 | Ownership/concurrency/state probe linked; guest callbacks unexecuted. |
| WP073 | Original waveform/preview helpers and CPU layout tests pass; AppKit drawing remains unexecuted. |
| WP074 | Large scrolling document, synchronized overview and hosted layer model compiled/linked; continuous animation pending. |
| WP075 | Checked planar layout/wrapping and release contracts implemented; host arithmetic passes, guest ownership pending. |
| WP076 | Image-description matching/geometry/attachment snapshots implemented and linked; API behavior not executed. |
| WP077 | Read-only GPU/display prerequisite reporting tested; no GPU execution claim. |
| WP078 | Actual backing-coordinate/scale smoke checks compiled/linked; no high-DPI display tested. |
| WP079 | 27 host entries and source-specific Mach-O probes integrated; Ubuntu build portability defects corrected. |
| WP080 | Independent review corrections and exact rendering/performance/dependency limits recorded. |

Specialist detail: [display link](../evidence/WAVE_08_AUDIO.md),
[Studio graphics](../evidence/WAVE_08_DESKTOP.md),
[pixel/media](../evidence/WAVE_08_DSP.md), and
[independent reviews](../evidence/WAVE_08_REVIEW.md).
