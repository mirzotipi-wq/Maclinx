# Foundation scheduling contracts

`scheduling_contracts.m` is an original guest program using documented Foundation
interfaces. It needs Foundation, the Objective-C runtime and libSystem. It is
compiled without ARC so observer, timer target and operation ownership remain
explicit. It does not modify Foundation or other submodules.

## Contract coverage

| Area | What the probe checks | Interpretation boundary |
| --- | --- | --- |
| Notifications | A private center delivers matching notifications before posting returns; names and sender objects filter registrations; payloads remain accessible when explicitly retained. A worker posts to an observer registered on the main thread. | Delivery must occur on the posting thread. No ordering among different observers is assumed. |
| Observer removal and reentrancy | Filtered removal, complete removal, destruction after removal, removing the current outer registration before a nested post, and synchronous delivery of a distinct nested notification. | The test checks removal against subsequent posts. It does not assert whether removing another observer changes the remaining recipients of an already active post. |
| Run loops and timers | A one-shot timer waits for its registered mode, fires once and invalidates; a repeating timer invalidates from its second callback; a timer invalidated before running never fires. Invalidation stops later callbacks and releases the retained target. | Requested intervals are stimulus, not accuracy or real-time thresholds. No run-loop return-value assumption is made about unrelated internal input sources. |
| Operation dependencies | A dependent operation is enqueued before its prerequisite. A condition gate keeps the prerequisite unfinished while the probe checks the dependency. Operation and queue waits observe finished, nonexecuting states. | The probe relies on the dependency relation, not enqueue order, a particular worker thread or simultaneous execution. |
| Operation cancellation | Cancellation before execution skips `main` and reaches finished state despite an unmet dependency. An already executing operation explicitly observes cancellation and returns. | The probe does not expect cancellation to forcibly interrupt user code or require completion blocks to run before wait returns. |
| Defaults | A generated, initially unused persistent domain accepts a property-list dictionary, returns it through the named-domain API, replaces all old keys and is removed afterward. | This is an in-process API roundtrip. It does not prove disk flush, cross-process propagation or recovery after a crash. |

Operation subclasses override only `main`, preserving Foundation's standard
state transitions. Shared operation fields are protected by `NSCondition`;
all waits recheck their predicates. The posting worker is joined before its
observer and context are released. Timers are created, installed, pumped and
invalidated on the owning thread. Timer observation state has static storage so
a defective delayed target release cannot write into an expired stack frame.

## Bounds and result format

Timer progress and condition waits have three-second deadlines. Each run-loop
iteration uses a short limit date, with a monotonic outer deadline. The APIs
`pthread_join`, `waitUntilFinished` and `waitUntilAllOperationsAreFinished` have
no timeout argument; a 30-second process watchdog bounds the whole probe.
The shared guest runner also applies an outer kill timeout.

Each assertion prints `PASS` or `FAIL` with a stable contract name. The final
summary is shown below. Stdout is configured as unbuffered before tests begin,
so a watchdog exit preserves preceding assertion lines in redirected logs.

```text
PASS foundation-scheduling assertions=<count> failures=0
```

A contract failure or caught exception produces a FAIL summary and exit 1.
A fatal allocation/synchronization precondition exits 1 without a PASS summary.
The watchdog prints a timeout event and FAIL, then exits 124. A timeout reports
incomplete progress; it does not diagnose a deadlock or qualify performance.

## Build and execution

From the repository with the local Clang/Darwin toolchain on `PATH`:

```sh
python3 tools/compatibility/guest.py --probe foundation-scheduling --build-dir /tmp/maclinx-foundation-scheduling
python3 tools/compatibility/guest.py --probe foundation-scheduling --build-dir /tmp/maclinx-foundation-scheduling --link
```

The source SDK supplies headers. Linking needs actual installed guest libraries
at the selected `--guest-root`; source headers do not substitute for them. With
an installed guest, signing tool and launcher available, use the runner's
explicit `--run` option. It closes stdin and captures output without piping it
through a filter. Compile, link and runtime results remain separate in
`report.json`.

Campaign validation: the source compiled to an x86-64 Mach-O object using Clang
19.1.7, the shared runner's `x86_64-apple-macos11.0` target, the source SDK,
Objective-C exceptions, manual reference counting and `-Wall -Wextra -Werror`.
The default installed guest root is absent. Root also tested framework linking
against an explicitly identified public Darling release; that fixture supplies
link evidence only and does not establish current Maclinx runtime behavior.
No contract in this probe has yet been observed executing in the guest.

## Defaults isolation and cleanup

The probe uses a domain beginning `org.maclinx.contract.scheduling.` followed by
a generated UUID. It checks that the domain is unused before writing. It never
sets application-wide or global preferences. `@finally` removes the generated
domain on normal completion and Objective-C exceptions, including a failed
roundtrip assertion.

Before writing, it flushes a `DEFAULTS_DOMAIN <name>` line to stdout. A hard kill
can prevent cleanup. If that occurs, remove only the exact domain printed by
that run using `defaults delete <name>` inside the same guest. Do not delete
other domains or infer a domain from a wildcard. The probe does not claim
synchronous on-disk persistence and does not call `synchronize`.

## Public references and provenance

Implementation structure, identifiers and test data are original. No external
implementation, application material, restricted source, disassembly or
proprietary fixtures were used.

- [Notification delivery and posting-thread behavior](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/Notifications/Articles/NotificationCenters.html)
- [Notification observer removal](https://developer.apple.com/documentation/foundation/notificationcenter/removeobserver(_:name:object:))
- [Timer scheduling, modes and repeating behavior](https://developer.apple.com/documentation/foundation/timer)
- [Timer invalidation and retained-object release](https://developer.apple.com/documentation/foundation/timer/invalidate())
- [Bounded run-loop iteration](https://developer.apple.com/documentation/foundation/runloop/run(mode:before:))
- [Operation dependencies and cancellation](https://developer.apple.com/documentation/foundation/operation)
- [Operation queue lifecycle](https://developer.apple.com/documentation/foundation/operationqueue)
- [Waiting for an operation](https://developer.apple.com/documentation/foundation/operation/waituntilfinished())
- [Waiting for a queue](https://developer.apple.com/documentation/foundation/operationqueue/waituntilalloperationsarefinished())
- [Condition wait deadline and lock requirement](https://developer.apple.com/documentation/foundation/nscondition/wait(until:))
- [Persistent domain replacement](https://developer.apple.com/documentation/foundation/userdefaults/setpersistentdomain(_:forname:))
- [Persistent domain lookup](https://developer.apple.com/documentation/foundation/userdefaults/persistentdomain(forname:))
