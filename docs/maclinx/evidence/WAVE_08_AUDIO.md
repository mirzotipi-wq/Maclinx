# Wave 08 — CoreVideo display-link lifecycle

## 1. What was investigated

Read the Wave 01 desktop findings, the complete Wave 07 integration report, applicable repository instructions, CVDisplayLink.mm, its public header/result codes and the existing lifecycle/pause tests. Reviewed official Apple contracts for lifecycle, callback installation, running display changes and timing quantities. No proprietary application material, restricted Apple source or external implementation was used. The existing timer and separately reference-counted thread state remain in place.

## 2. What was discovered

Start returned success when already running and when no callback existed; Stop always returned success. Existing tests exercised repeated calls but did not assert their documented errors. Current display ID was read/written without synchronization, so concurrent setters could publish a mismatched display/period pair and getters/descriptions had a data race. Apple explicitly permits display changes while running.

Thread/mutex setup and block-copy failures were unchecked. The public header exposed a block-only function when its block typedef was unavailable and imported unrelated unconditional block syntax through broad framework umbrellas. The implementation lacked the existing project-private declaration for its inherited cglContext call. Independent review also found that definite zero output latency was being returned without any device-latency provider.

## 3. What was implemented

Start checks running state and callback presence under the existing mutex, returning kCVReturnDisplayLinkAlreadyRunning and kCVReturnDisplayLinkCallbacksNotSet respectively. Stop reports kCVReturnDisplayLinkNotRunning when its state transition finds a stopped link. It still drains a callback running on another thread, including one that already stopped itself; self-stop never waits for itself. Finalization retains its previous teardown sequence and ignores the public stop status.

Display ID and calculated timer period are published together under the state mutex. Getters and CF descriptions take synchronized display snapshots. Display queries remain outside the mutex. The existing OpenGL-context route uses the same publication helper and rejects missing required context/format inputs. Reported refresh rates must be finite and keep the nominal CVTime scale representable; otherwise the existing 60 Hz fallback remains.

Mutex/condition initialization and pthread attribute setup now clean up on failure. Failed Block_copy preserves the prior callback and returns allocation failure. An oversized display-array count is rejected before traversal or allocation arithmetic. Output latency now remains kCVTimeIsIndefinite because the software backend has no device-latency information; no measured value is fabricated.

The public header imports the required CGDirectDisplay/CGLTypes declarations directly and guards the block-only function. The implementation includes the existing Cocotron CGWindowPrivate declaration. Exported signatures, ABI layouts, callback selection and thread-generation design are preserved.

## 4. Which files were modified

Production: `src/frameworks/CoreVideo/src/CVDisplayLink.mm` and `src/frameworks/CoreVideo/include/CoreVideo/CVDisplayLink.h`.

Original probe/documentation: `tests/maclinx/graphics/displaylink_contracts.cpp`, `displaylink_contracts_header.c` and `DISPLAYLINK.md`. Root owns build/manifest/link integration and commits. DSP owns pixel-buffer/CoreMedia changes, reviewed read-only. Existing pause implementation and tests were not edited. No submodule was modified.

## 5. Public references used

- Start/already-running error: https://developer.apple.com/documentation/corevideo/cvdisplaylinkstart(_:).md
- Stop/stopped error: https://developer.apple.com/documentation/corevideo/cvdisplaylinkstop(_:).md
- Missing callback: https://developer.apple.com/documentation/corevideo/kcvreturndisplaylinkcallbacksnotset.md
- Nullable function callback/context: https://developer.apple.com/documentation/corevideo/cvdisplaylinksetoutputcallback(_:_:_:).md
- Escaping handler: https://developer.apple.com/documentation/corevideo/cvdisplaylinksetoutputhandler(_:_:).md
- Display changes while running: https://developer.apple.com/documentation/corevideo/cvdisplaylinksetcurrentcgdisplay(_:_:).md
- Callback fields/unused flags: https://developer.apple.com/documentation/corevideo/cvdisplaylinkoutputcallback.md
- Actual refresh-period quantity: https://developer.apple.com/documentation/corevideo/cvdisplaylinkgetactualoutputvideorefreshperiod(_:).md
- Indefinite device latency: https://developer.apple.com/documentation/corevideo/cvdisplaylinkgetoutputvideolatency(_:).md
- Timestamp version requirement: https://developer.apple.com/documentation/corevideo/cvdisplaylinkgetcurrenttime(_:_:).md

Nullable retain/release follows the public source interface. Self-stop, self-release, block snapshot lifetime and callback draining are implementation safety regressions; the brief public Start/Stop descriptions do not establish every concurrency ordering tested. Existing pause-test black-box provenance was not independently reproduced or extended.

## 6. Architectural decisions

Use the existing mutex/state owner rather than adding another lifecycle mechanism. Foreign callbacks, captured-owner destruction and display queries stay outside that mutex. Keep the detached worker, generation check, pause state and software timing behavior. Signal-and-drain still permits self-stop and preserves thread storage after CF object finalization.

The guest probe uses real public CoreVideo APIs and actual active display identifiers. No Linux replacement framework or duplicate thread loop was introduced. A trivial extracted helper would not test the CF/Blocks/thread lifetime contract, so there is no native substitute pass.

## 7. Commands executed

Commands ran from the repository after sourcing `$CAMPAIGN/env.sh`. Exact commands, initial diagnostics, source/object paths and return codes are in `campaign/wave08-displaylink-compile.log`. The production source and C++ probe use:

```sh
clang++ -std=c++17 \
  -isystem $REPO/src/external/libcxx/include \
  -stdlib=libc++ -fblocks -target x86_64-apple-macos11.0 \
  -D__DARWIN_ONLY_UNIX_CONFORMANCE=1 \
  -isysroot $REPO/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk \
  -isystem $REPO/src/frameworks/CoreVideo/include \
  -isystem $REPO/src/frameworks/CoreServices/include \
  -Wall -Wextra -Werror -c SOURCE -o OBJECT
```

The C interface probe uses the same target, SDK, framework includes and strict warnings with `clang -std=c11 -fno-blocks`, omitting C++ flags. `file` identified three Mach-O 64-bit x86_64 objects. `git diff --check` passed for owned tracked changes; new files have no trailing whitespace. Final production/header/probe/document hashes are in `campaign/wave08-audio-sources.sha256`.

## 8. Tests passed

Strict Clang 19.1.7 compilation of production CVDisplayLink.mm, the original C++ lifecycle probe and the C11/no-Blocks interface probe passed. No warning suppression or unresolved-symbol bypass was used. These are compile results, not guest assertions.

The probe covers missing/cleared callbacks, named repeated-call errors, concurrent Start with one winner, independent links, restart cycles, display mutation overlapping queries/descriptions, callback self-stop/restart, external Stop draining a gated callback, block self-replacement with retained captured ownership, reentrant owner destruction, callback final release, oversized array-count rejection and unknown software-backend latency. Timestamp fields are inspected according to validity flags. No callback frequency or latency threshold is asserted.

## 9. Tests failed

Initial production compilation required the CoreServices include path and the existing CGWindowPrivate method declaration. The first probe exposed an AssertMacros check-name collision, resolved by renaming the original helper. Plain-C compilation exposed unrelated block syntax through broad includes, resolved by the scoped header dependency correction. Final strict commands succeed without disabling diagnostics.

No guest assertion failure or pass is reported: the executable did not run. Initial compile blockers remain in the log instead of being hidden.

## 10. Tests that could not be executed / environment

Guest execution remains blocked by the established launcher/install environment. Root's graphics environment report records no DISPLAY/WAYLAND_DISPLAY session and no `/dev/dri`. No callback execution, physical display change, GPU rendering, vblank, presentation or latency measurement occurred here. Actual framework/executable linkage is coordinated by root and is separate from object compilation and execution evidence.

After a successful active-display query returning zero displays, the probe emits `BLOCKED displaylink-contracts no-active-display` and exits 77. Root adds explicit recognition of this blocked result. Display-query errors, unexpected statuses, assertion failures and watchdog expiry fail the probe. It does not use the inherited headless timer fallback to manufacture a display-dependent pass.

## 11. Regressions introduced and independent review

Self-review checked failed-start rollback, generation retirement, old-callback/new-generation exclusion, state ownership after self-release, non-self callback draining and unlocked block destruction. Probe contexts outlive their callbacks. A failed final-release deadline retains its heap context until process exit so a late callback cannot access freed test storage. Callback functions do not invoke the throwing test assertion helper.

DSP's independent read-only review found no new ownership defect in the lifecycle/publication changes. It identified the misleading definite-zero latency, now corrected to the documented indefinite result with an explicit current-backend assertion. It also identified existing timestamp-version and extreme time-conversion limitations, recorded below.

This worker independently reviewed DSP's planar layout/release and CoreMedia video-format changes. Copied plane addresses, release-callback ownership and checked size arithmetic appeared sound. Review found finite clean-aperture inputs overflowing a derived CGRect coordinate (width DBL_MAX and offset -DBL_MAX), and a common-key array cached permanently after allocation failure. DSP reports derived-result/CGFloat bounds and retryable cache creation are corrected and an extreme-input guest vector is added. No CMTime review or edit was performed.

## 12. Remaining limitations

The timer produces software deadlines and smoothed callback intervals; these are not observed hardware refresh or presentation. Unknown device latency is now indefinite. Hardware synchronization, realtime priority, clock drift, hot-plug recovery, Fast User Switching and actual scanout remain unqualified. The OpenGL-context AppKit path and private pause behavior were preserved, not executed.

Callers must own a valid link. Replacing a function callback does not own its userInfo or drain an already selected callback; stop before freeing context when no concurrent caller can restart the link. Concurrent explicit restart can supersede a Stop. Arbitrary invalid opaque pointers, foreign exceptions and callbacks that never return are outside this guarantee; the watchdog bounds only the test process.

The inherited GetCurrentTime implementation does not validate an unsupported caller timestamp version. TranslateTime's large seconds-to-nanoseconds arithmetic can wrap for extreme representable input timestamps. These existing time-conversion defects remain explicit follow-up work; this lifecycle change does not qualify the entire clock API. Compilation targets x86_64 only.

## 13. Dependencies and useful existing tests

No production dependency was added. Objects require the source SDK, pinned libc++ and existing CF/CoreGraphics/Foundation/OpenGL declarations. CGWindowPrivate is project-owned Cocotron integration, not an Apple private header. Actual linking/execution require real framework/runtime dependencies.

Existing `tests/src/cvdisplaylink_lifecycle.c`, `cvdisplaylink_set_paused.c` and `corevideo_host_time.c` remain useful. Their old repeated-call comments are not public-contract evidence. The new probe explicitly asserts the named errors. Root retains build/test registration and final integration hashes.

## 14. Recommended next-wave assignments

Run the new probe against the current framework in a usable guest display session, then execute inherited lifecycle/pause/host-time tests without weakening assertions. Use one and multiple real displays for switching and teardown coverage. Separately repair timestamp version/overflow handling with bounded conversion tests in actual production code. Integrate the Studio drawing workload and verify pixels rather than treating callbacks as rendering.

## 15. How the next wave should perform those tasks

Use the root guest builder with identified dependencies, source/artifact hashes, required final markers and explicit BLOCKED handling. The probe has three-second per-gate waits, a 35-second watchdog and unbuffered output. Preserve absent-display results separately from failures. Qualify real refresh/presentation only with backend/display measurements, distinguishing requested settings from observed behavior. Investigate clock discrepancies in the responsible shared layer. No commits were made by this worker.
