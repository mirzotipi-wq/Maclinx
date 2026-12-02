# Wave 01 — Desktop framework reconnaissance (assignments 07–08)

Base: `54f6d47bbcee71b7682c62b6492aa1faf10a6960`, inspected 2026-12-01. Scope: read-only inspection and existing host tests. No source modification, commit, push, proprietary application input, disassembly, or restricted Apple source. The repository `AGENTS.md` was read; no nested `AGENTS.md` was found in the four desktop submodules after the coordinator fetched them.

## 1. Investigated

07: Foundation/CoreFoundation composition, NSOperationQueue, NSNotificationCenter, NSUndoManager, Cocotron/AppKit, implementation-versus-stub build selection, existing guest tests. 08: CoreGraphics/Onyx2D, QuartzCore, CoreVideo pixel buffers/display links, ImageIO, CPU CoreImage, OpenGL/native display plumbing, Metal build dependencies, existing graphics tests.

## 2. Findings and capability entries

All source-only statuses below mean **partially implemented, inspected**, not compiled, linked, or behavior-validated in this campaign. No whole framework is asserted complete. `rg --files` alone hides many tracked tests in this checkout; use `git ls-files` or targeted `rg --no-ignore` to inventory them. The parent repository has 1,525 tracked paths under `tests` at the inspected base, including source and binary fixtures; this is not a count of executable tests.

| Framework/subsystem | State and source evidence | Existing tests | Missing verification; dependencies; next strategy |
|---|---|---|---|
| Foundation / CoreFoundation object graph | Substantive implementation split across the two frameworks. `src/external/corefoundation/CMakeLists.txt:133–184` includes NSArray, NSDictionary, NSString, NSData, NSError, NSRunLoop, NSTimer, NSURL, NSUserDefaults bridges. `src/external/foundation/CMakeLists.txt:313–329` links/reexports CoreFoundation/objc and links CoreAutoLayout first pass. | `tests/src/cfbridge.m`, `cfbridge_strequals.m`, `cfurl_fm_basic.c`; Foundation `test/header-shapes/` | Runtime not executed. Add a compact public-contract startup test covering CF/NS object identity, mutable collections, Unicode and plist round trip. High importance; medium complexity; depends on libobjc, libSystem, CoreFoundation, Foundation. |
| Foundation run loop / timers / undo | Preserve existing split: `corefoundation/NSRunLoop.m` declares the class; `foundation/src/NSRunLoop.m` supplies category methods. CoreFoundation supplies timer bridging and Foundation timer API methods. `foundation/src/NSUndoManager.m:55–504` has event grouping, undo/redo, invocation forwarding and action naming. | Existing Foundation/CF tests and main-tree notification tests; focused campaign run-loop/undo tests not yet present | Test timer invalidation, repeated timer lifecycle, run-loop mode isolation, nested undo grouping and redo lifetime before changing implementation. High importance; medium complexity. |
| Foundation operation queue | Existing scheduler, dependencies and synchronization in `foundation/src/NSOperation.m`; `qualityOfService` only synthesized at lines 97–98 and 704–705; thread-priority setter stores but does not apply priority at 210–219. | No focused operation-queue contract test found in inspected main-tree names | Validate dependencies, cancellation, completion, maximum concurrency, KVO and wait behavior first; distinguish QoS property storage from actual scheduling. Medium/high importance and medium complexity; libdispatch/pthreads. |
| Foundation notifications | Existing observer lifetime handling and block/selector delivery in `foundation/src/NSNotificationCenter.m:49–115`. Queue delivery constructs a different notification at 91–100; source explicitly flags the identity issue. | `tests/src/distributed_notifications.m`; other subsystem notification tests | Public notification identity/order and removal-during-delivery tests. Do not implement undocumented identity quirks from the source comment alone. High importance; medium complexity; objc weak references and operation queue. |
| AppKit | Real implementations are in Cocotron. `AppKit/NSApplication.m`, `NSWindow.m`, `NSView.m`; CMake links CoreAutoLayout, CoreText, CollectionViewCore, QuartzCore, CoreGraphics, ImageIO, CoreAudio and UIFoundation. Source also retains explicit stubs: `NSView.m:916–941` (`frameCenterRotation`, `isRotatedFromBase`, `isRotatedOrScaledFromBase`, `translateOriginToPoint:`); `NSWindow.m:760–765` (`minFrameWidthWithTitle:styleMask:`). | `tests/src/appkit_window_view_api.m`, `appkit_window_init_overrides.m`, `appkit_document_close_unsaved.m`, `appkit_menu_key_equivalents.m`; many Cocotron tests including close-once, table selection, split-view autosave and layer lifecycle | Run existing tests first, then original studio workload with scroll/list/split/mixer/multiple windows and document round trip. Validate public NSView transforms as a bounded fix. High importance; high integration complexity; display backend, fonts, run loop, lower graphics. |
| CoreGraphics / Onyx2D / CoreText | Cocotron `CoreGraphics/CMakeLists.txt:185–207` links Onyx2D, Foundation/CF, GL, IOKit, IOSurface and ColorSync; conditional PipeWire capture integration exists. Onyx2D supplies CPU drawing/image machinery. `cocotron/CMakeLists.txt:3–7` explicitly describes CPU drawing/text/view display. | `tests/src/coregraphics_arc_fill_stroke.c`, `coregraphics_pdf_fill_alpha.c`, `coregraphics_platform_colorspace.c`, `coretext_family_matching.c`; Cocotron bitmap, data-provider, glyph-path and PDF tests | Preserve existing CPU renderer. Deterministic pixel checksum/geometry and font metrics tests precede optimization. High importance; medium/high complexity; fonts, native codec wrappers, CF/Foundation. |
| QuartzCore / CoreAnimation | `cocotron/QuartzCore/CALayer.m`, renderer and transaction code; `QuartzCore/CMakeLists.txt:114–132` links OpenGL, CG, IOSurface, CoreText, ImageIO, Metal_private and reexports CoreImage/CoreVideo. | `tests/src/quartzcore_{autoresizing,contents_rect,contents_center,transformed_frame,sublayers_nil}.m`; Cocotron transaction, off-thread layer context and nested bounds tests | Existing tests may skip rendering when no GPU context; retain explicit skip state. Test sublayer ordering and clipping with measured pixels, then animated meter workload. High importance; high complexity. |
| CoreVideo display link | Real per-link thread/state/lifecycle implementation in `src/frameworks/CoreVideo/src/CVDisplayLink.mm`. Confirmed public-contract mismatches: repeated Start returns success at 541–545; Stop always returns success at 582–588. Missing callback precondition also needs a test; constants exist in `include/CoreVideo/CVReturn.h:14–17`. Timing is a software schedule based on reported refresh/default 60 Hz, not proof of physical presentation. | `tests/src/cvdisplaylink_lifecycle.c`, `cvdisplaylink_set_paused.c`, `corevideo_host_time.c` | Existing lifecycle test at lines 81,87 incorrectly calls repeated-call return values unspecified and does not check them. Add named-error assertions and no-callback case; preserve self-stop/self-release/concurrent lifecycle behavior. High importance; low/medium complexity; CF, Mach clock, pthreads, CG. |
| CoreVideo pixel buffers | Formats, allocation, IOSurface ownership, locking, attachments and pool thresholds are real code in `src/frameworks/CoreVideo/src/CVPixelBuffer.c`. `CVPixelBufferCreateWithPlanarBytes` at 359–368 is an unconditional `kCVReturnInvalidPixelFormat` stub. Pool intentionally does not recycle buffers (`1026–1032`). | `tests/src/corevideo_pixel_buffer.c`, `corevideo_iosurface_pixel_buffer.c`, `corevideo_attachment_value_release.c`, cross-process/texture cache tests | Add original external-planar-memory ownership tests: contiguous and discontiguous planes, row stride, format geometry, release callback exactly once after final release, invalid plane count/stride, overflow. Audit pool attribute type checking and 32-bit `CFNumberGetValue(...SInt64..., size_t*)` writes at 1081–1088; primary target remains x86-64. High importance; medium complexity; CF/IOSurface. |
| CoreVideo GPU texture sharing | `CVMetalTexture.m` creates an actual Metal texture from IOSurface and retains source image; errors if no surface or device cannot create texture. Flush is empty. OpenGL/GLES caches exist. | `tests/src/corevideo_metal_texture_cache.m`, `corevideo_opengl_texture_cache.c`, `corevideo_gles_texture_cache.m` | Metal test explicitly skips device portion when no device. Report that separately from API checks. Readback original pixel data to establish sharing; never equate allocation with GPU execution. Medium importance; medium complexity; Metal/OpenGL/IOSurface. |
| CoreImage | Limited CPU image path is real: `CIImage.m` supports BGRA import and orientation, `CIContext.m` cropping/rendering; unsupported selectors forward through `darling-stub-forwarding.h`. Only BGRA pixel buffers handled. Options/colour attachments ignored in inspected paths. | `tests/src/coreimage_cpu_pipeline.m`, crop/coding/value tests | Cover lock failure propagation, colour-space/alpha behavior, all eight orientations. No claim that arbitrary filters or GPU graph execution work. Medium importance; medium/high complexity; CG/CV/Foundation. |
| ImageIO | `CGImageSource.m` delegates decoding to Onyx2D or ASTC codec, supports incremental sources/thumbnail transforms. `CGImageDestination.m` delegates output and scales. Metadata APIs at 146–166 are placeholders: tags reduced to retained values and AddImageAndMetadata discards metadata. | `tests/src/imageio_{incremental_source,source_queries,astc_source,orientation_values}.c`; `tests/imageio-destination-max-pixel-size.c` | Keep codec/source functionality; do not claim metadata preservation. Test corrupt/truncated input and image round trip with original deterministic fixtures. Medium importance; medium complexity; Onyx2D and codec libraries. |
| OpenGL / display backends | Existing EGL bridge in `src/frameworks/OpenGL/OpenGL.c` includes platform registration, surfaceless fallback and pacing; native wrappers in `src/native/CMakeLists.txt:20–55` include X11, EGL, codecs, FreeType/fontconfig and optional complete Wayland stack. Cocotron has X11 and Wayland backends. | `src/frameworks/OpenGL/swap_pacing_test.c`; CGL draw/context/IOSurface tests in main suite | Host pacing passed ASan/UBSan here. No EGL rendering executed. Test software Mesa/Xvfb path and record compositor/display availability. High importance; high integration complexity. |
| Metal | Substantive wrapper implementation at exact pin; `src/external/metal/CMakeLists.txt:10–54` uses mslc for MSL-to-SPIR-V and Indium backend. `deps/mslc/sources.cmake` included even with `BUILD_METAL=OFF`. Top-level CMake auto enables on Vulkan+llvm-config. | `metal/test/guest/` includes command buffers, texture upload, buffers without copying, source compute/graphics and device tests | Nested deps uninitialized at audit: Indium `63759d0e…`, mslc `efeecf20…`. No compile/link/GPU execution claim. Preserve backend; prioritize desktop correctness over expanding GPU API declarations. Medium importance for CPU GUI baseline; high complexity. |

### Exact top-level desktop pins

* Foundation: `bc7f2710e891270738013dd4828239a577944a73`.
* CoreFoundation: `11bb3fc281fb9bc223bba4e0f9532e081a8165e6`.
* Cocotron: `542b44ab9bbb83bf513522dd603f0e8c5953823a`.
* Metal: `0a130a6329b091cf824e0acf5eb0b3c0330a8721`.

They were initially empty; coordinator fetched these exact pins during inspection. Foundation license file is LGPL-2.1; Cocotron root license is MIT-style; Metal CMake source identifies MPL-2.0. Preserve per-file license notices. No external implementation was copied.

## 3. Implemented

No implementation changes assigned in this reconnaissance wave. Existing host tests were compiled/executed. Concrete defects above are carried forward rather than silently modified during concurrent discovery.

## 4. Files modified

Only this scratch coordination report. Host test artifacts are outside the repository in `campaign/wave01-texturecodec-san/` and `/tmp/maclinx-swap-pacing-wave01`. Coordinator-owned submodule initialization is not this assignment's modification.

## 5. Public references used

* Apple, [CVDisplayLinkStart](https://developer.apple.com/documentation/corevideo/cvdisplaylinkstart(_:)): an already running display link must return an error.
* Apple, [CVDisplayLinkStop](https://developer.apple.com/documentation/corevideo/cvdisplaylinkstop(_:)): an already stopped display link must return an error.
* Apple, [CoreVideo result codes](https://developer.apple.com/documentation/corevideo/result-codes): named already-running/not-running/callbacks-not-set results.
* Apple, [CVPixelBufferCreateWithPlanarBytes](https://developer.apple.com/documentation/corevideo/cvpixelbuffercreatewithplanarbytes(_:_:_:_:_:_:_:_:_:_:_:_:_:_:_:)): caller-provided plane buffers, per-plane dimensions/stride, and ownership.
* Apple, [CVPixelBufferReleasePlanarBytesCallback](https://developer.apple.com/documentation/corevideo/cvpixelbufferreleaseplanarbytescallback): callback receives the original context, data pointer/size, plane count/addresses when buffer is released.

These official pages were retrieved during this wave. Existing repository comments reporting observations on particular macOS versions were treated as inherited provenance claims, not observations independently performed in this campaign.

## 6. Architectural decisions

Use inherited CF/Foundation and Cocotron; no replacement runtime/GUI. Distinguish GUI component builds from `src/frameworks/dev-stubs/` used by CLI development. Preserve original API contracts and lower-level interposition. Model API availability, compilation, guest execution, measured pixels and GPU execution as separate evidence. Run original Mach-O tests through Maclinx when runtime is usable; host math/pacing/codec tests are useful but not substitutes.

Dependency order: libSystem/objc/dispatch → CoreFoundation → Foundation → CoreGraphics/Onyx2D/CoreText plus display backends → AppKit/QuartzCore → reference workload. Existing CoreAutoLayout first-pass/reexport arrangement is established build machinery, not an invitation to create new cycles. IOSurface feeds CV/GL/Metal sharing; Metal additionally needs Indium/mslc/Vulkan/LLVM. CoreFoundation's URL components need nested `submodules/swift-corelibs-foundation` (`bec43f6507ca3f8373b51e97b1cfb80b58ce8845`), not yet materialized at audit.

## 7. Commands executed

Repository/source inspection used `cat AGENTS.md`, targeted `rg`/`sed`, `git status --short`, `git submodule status`, `git ls-tree HEAD` for pins, `git ls-files tests`, and per-submodule `git rev-parse HEAD`. No submodule initialization by this agent.

Executed from repository root:

```sh
python3 tests/app-api-compat.py
cc -std=gnu11 -Wall -Wextra -fsanitize=address,undefined \
  -o /tmp/maclinx-swap-pacing-wave01 src/frameworks/OpenGL/swap_pacing_test.c
/tmp/maclinx-swap-pacing-wave01
ASAN_OPTIONS=detect_leaks=0 /tmp/maclinx-swap-pacing-wave01
```

Executed from `src/libtexturecodec`:

```sh
ASAN_OPTIONS=detect_leaks=0 make BUILD=../../../campaign/wave01-texturecodec-san \
  CFLAGS='-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer' test
```

## 8. Tests passed

* Swap pacing host program: PASS with ASan/UBSan and leak detection disabled for the environment limitation below.
* Nine texturecodec host programs: block, decode, endpoint, file, image, integer-sequence encoding, partition, fuzz, vectors; all returned success with zero failed assertions under ASan/UBSan. These exercise the existing ASTC decoder, not ImageIO's Mach-O bridge.

## 9. Tests failed / environment restriction

Default swap-pacing sanitizer execution exited 1 because LeakSanitizer reports it cannot work under ptrace in this environment. Rerun disabled only leak detection; AddressSanitizer and UndefinedBehaviorSanitizer remained enabled. This is an instrumentation restriction, not a passing leak check and not a discovered pacing defect.

## 10. Tests not executed or skipped

`tests/app-api-compat.py`: 7 tests skipped for unavailable clang/SDK headers; process exit 0 is **not** API verification. No Foundation, AppKit, CoreGraphics, QuartzCore, CoreVideo, ImageIO, or Metal guest framework test was compiled/linked/run in this wave. No Maclinx GUI, physical display timing or GPU output was measured.

## 11. Regressions

No code changes; no introduced or resolved code regression. Existing display-link test gap was identified against the public contract.

## 12. Remaining limitations

Inspection is broad but not exhaustive. Submodule source availability does not establish complete dependency/toolchain availability. Public API headers/stubs and tests alone do not prove behavior. CoreVideo timing is software-paced; ImageIO metadata is incomplete; CoreImage implements a limited CPU subset; multiple AppKit methods remain stubs. Runtime behavior must be measured before assigning validated states.

## 13. Blockers

Guest SDK/toolchain/prefix unavailable during test attempt; missing nested CoreFoundation URL-components and Metal backend/compiler submodules; display/GL/Vulkan availability unverified. Coordinator found relative top-level submodule remotes resolve to missing fork repositories and is handling durable URL repair. Do not initialize all submodules blindly or fetch/read prohibited components.

## 14. Prioritized next assignments

1. Wave 2: diagnostics inventory must keep skip reasons and evidence level; capture guest framework failures separately from host utility success.
2. Wave 4: compile original Foundation smoke/contract test (collections/Unicode/plist/run-loop/notifications/undo) and target a demonstrated general defect; preserve CF/NS bridge identity.
3. Wave 5: validate public NSView translation/rotation methods that are explicit stubs; create the original studio GUI and run existing event/window/layer tests if a display runtime is available.
4. Wave 8: fix display-link repeated-call errors with a failing regression; test missing callbacks; retain lifecycle race/self-release coverage. Implement planar external-memory buffers with final-release ownership tests if dependency build permits.
5. Wave 8/10: deterministic CPU bitmap/waveform checks, then layer/GL/Metal readback; preserve explicit blocked and skipped states.

## 15. How to proceed

For display links, update existing lifecycle assertions and add focused no-callback/initial-stop cases, then keep state checks and transitions under the same mutex. A stop helper can return whether it transitioned the state; finalization must still safely drain callbacks without treating already-stopped cleanup as a public API failure. Public return codes belong in the CoreVideo layer. For planar buffers, extend the shared CV buffer internals with independently written plane ownership/address handling, not fake contiguous offsets or a success stub; use the original supplied plane addresses and callback arguments, validate geometry/overflow before accepting ownership, and never call the release callback on rejected creation. Integration tests must preserve existing CF retain/release behavior.
