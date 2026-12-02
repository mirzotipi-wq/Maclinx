# Wave 04 — Foundation scheduling contracts (WP035–037)

## 1. What was investigated

Read `docs/maclinx/waves/WAVE_03.md`, the existing Objective-C runtime probe, shared guest-builder manifest and applicable root AGENTS.md instructions. No nested instruction file was found in the owned tests/tools paths. Used the already-read Darling guest-testing guide. Checked source SDK public header availability and public Foundation documentation. No Foundation implementation or submodule was edited.

## 2. What was discovered

The source SDK provides the public scheduling interfaces needed by an original Objective-C probe. `NSOperationQueue` is declared through the existing `NSOperation.h`; a separate `NSOperationQueue.h` is not present and was not fabricated. Strict object compilation succeeds. The ordinary installed guest root remains absent, so its link request is BLOCKED.

Root independently obtained and tested an explicit public Darling v0.1.20260608 binary fixture for framework linkage. That is older-release link evidence, not current Maclinx runtime evidence. Root reported no executed guest assertions. Root will relink the final stdout-reporting correction against its fixture.

## 3. What was implemented

**WP035 — Notifications:** Private notification-center instance; exact/name-only/sender-only filters; nil sender; retained payload; synchronous delivery; worker-thread posting to an observer registered on the main thread; filtered and complete removal; destruction after removal; self-removal before a nested post; and a distinct synchronous nested notification. No ordering between different observers or current-dispatch removal semantics is assumed.

**WP036 — Run loops/timers:** A private-mode one-shot timer, repeating timer invalidated by its second callback, and timer invalidated before the loop runs. Checks validity, mode isolation, target retention/release, payload, owning-thread delivery and absence of later firing. All invalidations occur on the installation thread. Static observation state avoids writes to expired stack storage if an implementation releases a target late.

**WP037 — Operations/defaults:** A main-only NSOperation subclass preserves standard lifecycle handling. NSCondition gates establish a prerequisite/dependent relationship independent of enqueue order, exercise suspended startup and wait/finished state, and support cooperative cancellation. A separately queued operation canceled before start must skip main and finish despite an unmet dependency. Shared operation state is always inspected under its condition lock. Named persistent-defaults API roundtrip/replacement/removal uses an initially unused UUID domain and @finally cleanup.

Progress waits are bounded by three-second deadlines; the process has a 30-second watchdog for APIs without timeout arguments. Stable PASS/FAIL assertion lines and a final summary distinguish completion from failure. Checked unbuffered stdout preserves preceding diagnostic context when the watchdog exits through `_exit`.

## 4. Which files were modified

- `tests/maclinx/foundation/scheduling_contracts.m`
- `tests/maclinx/foundation/SCHEDULING.md`

This temporary handoff note is outside the project checkout. Root owns manifest registration/build integration and commits. No submodule, framework implementation or CMake file was changed by this worker.

## 5. Public references used

All source, test state, identifiers and data are original. No proprietary application material, external implementation, restricted source or disassembly was used.

- Notification delivery/thread contract: https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/Notifications/Articles/NotificationCenters.html
- Observer removal: https://developer.apple.com/documentation/foundation/notificationcenter/removeobserver(_:name:object:)
- Timer modes, repeat/single-shot behavior: https://developer.apple.com/documentation/foundation/timer
- Timer invalidation/lifetime: https://developer.apple.com/documentation/foundation/timer/invalidate()
- Run-loop iteration: https://developer.apple.com/documentation/foundation/runloop/run(mode:before:)
- Operations/dependencies/cancellation: https://developer.apple.com/documentation/foundation/operation
- Operation queue lifecycle: https://developer.apple.com/documentation/foundation/operationqueue
- Operation wait: https://developer.apple.com/documentation/foundation/operation/waituntilfinished()
- Queue wait: https://developer.apple.com/documentation/foundation/operationqueue/waituntilalloperationsarefinished()
- Locked condition waits: https://developer.apple.com/documentation/foundation/nscondition/wait(until:)
- Domain replacement: https://developer.apple.com/documentation/foundation/userdefaults/setpersistentdomain(_:forname:)
- Domain lookup: https://developer.apple.com/documentation/foundation/userdefaults/persistentdomain(forname:)

## 6. Architectural decisions

Test the mature Foundation layer before speculating about implementation changes. The operation subclass overrides only main; Foundation owns readiness/executing/finished transitions. Observe cancellation cooperatively and do not assume it interrupts running work. Use documented selector observers and a private center, not app-specific filtering. Keep the defaults domain separate from application/global domains. Avoid assertions about notification observer order, dispatch worker identity, precise timer timing, completion-block order or disk durability.

## 7. Commands executed

From the repository, after sourcing `/workspace/scratch/e9123e96c05b/campaign/env.sh` for toolchain commands:

```sh
clang -target x86_64-apple-macos10.15 -D__DARWIN_ONLY_UNIX_CONFORMANCE=1 -isysroot Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk -std=gnu11 -fblocks -fobjc-exceptions -fno-objc-arc -Wall -Wextra -Werror -c tests/maclinx/foundation/scheduling_contracts.m -o /workspace/scratch/e9123e96c05b/campaign/runtime/scheduling_contracts.o
python3 tools/compatibility/guest.py --probe foundation-scheduling --build-dir /workspace/scratch/e9123e96c05b/campaign/wave04-scheduling --link
git diff --check -- tests/maclinx/foundation/scheduling_contracts.m tests/maclinx/foundation/SCHEDULING.md
```

The initial direct compile used macOS10.15. Root subsequently updated the shared runner's deployment target to macOS11.0. The final source, including checked unbuffered stdout, was recompiled through that runner at `x86_64-apple-macos11.0` with all strict flags retained. The runner recorded the complete command and source/object hashes.

## 8. Tests passed

Initial direct Clang19.1.7 compilation passed, exit0. Final shared-runner compilation passed, exit0 for the compile stage, producing a verified x86-64 Mach-O object. Diff checks passed. These are compile/format results; no Foundation behavioral assertion was run by this worker.

Final source SHA256: `b4b35df412bbeed0e009997063d617b0e05619bee08860ec52d39852310c17bf`.
Final object SHA256: `6cb9a7edec5d44b03bd422d28eab54dc9a1cce57730923fc5bc28189e7bb3433`.

## 9. Tests failed

No compile failed, and no warning was suppressed. No guest contract PASS/FAIL result exists. The runner's overall BLOCKED result is a missing prerequisite outcome, not a behavioral failure.

## 10. Tests that could not be executed / environment

The shared runner's default-root link request stopped before linker invocation. `ld64.lld` is available; `/usr/local/libexec/darling` is not a directory, so rooted resolution of `/usr/lib/libSystem.B.dylib` returns `invalid_root`. The report records `guest_execution=not_performed`, `behavior_validated=false`, overall `status=blocked`, CLI exit2.

Evidence: `campaign/wave04-scheduling/report.json` and `campaign/wave04-scheduling/compile-0.log`. Root separately owns explicit public-release fixture linking and the exact guest-runtime blocker. Do not replace either distinction with a synthetic framework success stub.

## 11. Regressions introduced and resolved

No production behavior was changed. Peer review found that stdio buffering could discard recent assertion context when a redirected test hit the watchdog; checked `setvbuf(stdout, NULL, _IONBF, 0)` resolves that diagnostics loss before tests start. Recompilation passed. A failed timer target-retention assertion exits before scheduling a callback to the already destroyed target.

## 12. Remaining limitations

Compilation and public-release linkage do not validate Maclinx Foundation scheduling, current implementation semantics, runtime thread safety or performance. Deadlines identify missing progress and do not diagnose its cause. The defaults check is an in-process named-domain roundtrip without synchronize, disk-flush or cross-process persistence assertions. A forced process kill can bypass @finally; the exact generated domain is flushed to stdout before writing to permit narrowly scoped cleanup.

## 13. Dependencies and useful existing tests

Source SDK, Darwin-target Clang, Foundation, objc, libSystem, and the shared guest runner. Existing runtime ObjC/Mach/dispatch probes provide related lower-layer test programs. Root is registering the scheduling probe alongside Foundation value and CoreFoundation contracts. No dependency was added.

## 14. Recommended next-wave assignments

Retain this probe as a behavioral baseline while continuing the planned independent implementation work. Once guest execution becomes possible, run it before altering Foundation scheduling. A source/compiler declaration or linked selector reference is not evidence that the corresponding method behaves correctly.

## 15. How the next wave should perform those tasks

Use `guest.py --probe foundation-scheduling` for staged builds, an explicit real guest root for linking, and `--run` only with an installed, runnable guest. Keep redirected logs intact, closed stdin and the outer kill timeout. Require exit0 and the final `PASS foundation-scheduling assertions=` marker for a completed behavioral result. Fix any demonstrated failure at the responsible Foundation/lower layer without weakening the contract. After an interrupted defaults test, remove only the exact UUID domain printed by that test inside the same guest.
