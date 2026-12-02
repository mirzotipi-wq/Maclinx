# Wave 06 — Inherited CoreAudio tests and truthful harness evidence

## 1. Investigation

Read `docs/maclinx/waves/WAVE_05.md` and the repository instructions. Reviewed
`test_output_latency.c`, the HAL runner, both fixture helpers, rate-follow and
external-change scripts, and the related property/callback/file tests. Root
reassigned production listener/base-object implementation to itself; this worker's
completed implementation is test and harness code only.

## 2. Findings

Pre-fix latency predicates accepted NaN: an in-memory evaluation of the existing
negative/range comparisons printed `Inherited latency predicate accepts NaN: True`.
The test shared volatile callback state without synchronization, reused one old
valid timestamp while counting later invalid callbacks, ignored returned property
sizes, and ignored Stop/Destroy status. These are source/predicate findings, not
injected guest failures.

The object-ID test overwrote the output UID with the input UID and consequently
compared the wrong roles, leaking the original result. The HAL runner accepted
zero exit without a completion marker and counted zero-exit skips as successes.
Rate-follow ignored the guest exit and accepted a run-loop deadline without a
drain result. Shared fixture state and unconditional pre-run teardown could unload
another invocation's devices.

## 3. Implemented

The latency test now uses lock-free-checked C11 atomics, checks validity flags
before reading timestamps, requires finite/nonnegative leads, records valid and
invalid callback counts, validates exact property sizes and nonzero buffer size,
checks cleanup results, and destroys the IOProc after a failed Start. It requires
30 valid observations and no invalid observations. Summing latency/safety values
converts before addition to avoid UInt32 wraparound.

The ID test owns, validates and releases three distinct UID results and compares
the intended output roles. The rate-follow C test checks setup/callback/cleanup
errors, publishes completion/error state atomically and emits `PLAYED` plus its OK
summary only after a successful drain and disposal.

The HAL script now gates success on the actual known completion marker and exit
status, rejects failure records, distinguishes skips, and checks setup/default
restoration. Rate-follow also requires successful guest completion and a healthy
recorder, rejects partial PCM samples and labels its existing measurement scope.

The HAL fixture accepts a unique owner token, serializes metadata operations with
`flock`, refuses foreign or unowned cleanup, rolls back partial setup, and retains
only failed unload IDs for retry. Three callers now pass their own unique tokens
and do not tear down an unknown fixture before starting.

## 4. Files modified

- `tests/coreaudio/test_output_latency.c`
- `tests/coreaudio/test_object_ids.c`
- `tests/coreaudio/test_hal_rate_follow.c`
- `tests/coreaudio/run-hal-tests.sh`
- `tests/coreaudio/test_hal_rate_follow.sh`
- `tests/coreaudio/fixture-hal.sh`
- `tests/coreaudio/test_hal_external.sh` (ownership integration only)
- `tests/maclinx/coreaudio/{__init__.py,test_harness.py,README.md}`

Root owns production registry/base/wrapper changes, guest manifest and CMake
integration. Other workers own PA/PW implementation changes. No production source
edit, dependency edit, commit or push was made by this worker in this assignment.

## 5. Public references and provenance

Existing public CoreAudio/AudioToolbox/CoreFoundation source-SDK declarations and
the original inherited test sources determine API signatures. Previously read
public Apple contracts include
[AudioObjectPropertyListenerBlock](https://developer.apple.com/documentation/coreaudio/audioobjectpropertylistenerblock),
[AudioObjectAddPropertyListenerBlock](https://developer.apple.com/documentation/coreaudio/audioobjectaddpropertylistenerblock(_:_:_:_:)),
[AudioDeviceGetCurrentTime](https://developer.apple.com/documentation/coreaudio/audiodevicegetcurrenttime(_:_:)),
and [AudioDeviceTranslateTime](https://developer.apple.com/documentation/coreaudio/audiodevicetranslatetime(_:_:_:)).
Timestamp validity is not inferred from a successful return alone.

The orchestration regressions and their tone data are independently written.
Generated PCM is a local test input to the capture analyzer, not recorded guest
output. No proprietary program, restricted Apple implementation, binary
disassembly or external media was used. No new external operation was needed for
the inherited-test implementation.

## 6. Decisions

Preserve existing tone/duration and latency tolerances and strengthen their input,
completion and result checks. Document the accepted startup loss rather than
calling it dropout-free playback. Keep missing prerequisites, skips, compile,
link, host harness behavior and live service behavior distinct.

Use a contained ownership extension to `fixture-hal.sh`; do not rewrite the older
null-source `fixture.sh` or claim all inherited tests are fully hardened. Changing
the fixture CLI to `up|down <owner-token>` is deliberate: callers cannot silently
adopt or delete legacy state with no ownership metadata.

## 7. Commands

```sh
source /workspace/scratch/e9123e96c05b/campaign/env.sh
python3 -m unittest discover -s tests/maclinx/coreaudio -p 'test_*.py' -v
bash -n tests/coreaudio/run-hal-tests.sh tests/coreaudio/fixture-hal.sh \
  tests/coreaudio/test_hal_rate_follow.sh tests/coreaudio/test_hal_external.sh
git diff --check -- tests/coreaudio tests/maclinx/coreaudio
```

Each C source was compiled with Clang 19.1.7, `-target x86_64-apple-macos11.0`,
the real source SDK and CoreServices umbrella search path,
`-D__DARWIN_ONLY_UNIX_CONFORMANCE=1 -fblocks -std=gnu11 -Wall -Wextra -Werror`.
Full commands are in `campaign/wave06-desktop/compile-report.json`; LLVM file-header
reports confirm real Mach-O object output without disassembly.

## 8. Passing evidence

All **13 actual-script regressions passed** using isolated `pactl`, launcher and
capture command doubles. Covered cases: empty zero exit, explicit failure record,
valid completion, plain PASS marker, skip, nonzero exit, failed default change,
foreign-owner refusal and new-run cleanup protection, partial setup rollback,
failed-unload retention, successful rate-follow capture, guest failure despite
valid capture, and missing drain marker despite valid capture.

All three final C sources compile cleanly with strict warnings. Exact hashes:

| Source | Source SHA-256 | Mach-O object SHA-256 |
| --- | --- | --- |
| `test_output_latency.c` | `420766b80ff318e9600d2eeacb99099bce2f0af39ccdde755c89405df92c70fc` | `8c04c6181682da97a80af0c21bc8f5fa134ed7af620aa1964b65a5e908078f85` |
| `test_object_ids.c` | `d0e4f3678329fe22c0be861d5c53506e03b2b23b38bd5cc748a63df2bf69a1cd` | `1add2418b7b3a84da076a8788592f941c0e224296c6090525d8adfff1decaebf` |
| `test_hal_rate_follow.c` | `155b822009630a414a0f2c4a8eeb69d04194ecef592e859284f15ca471af7fee` | `c0fd42c3f084387301bb3fe42db50fddb30c764d6b1d05215c4e129d722fdbea` |

Evidence is `campaign/wave06-desktop/harness-tests.log`, `compile-report.json`,
empty `compile-*.log` files and `*-headers.txt`. Shell syntax and whitespace checks
passed. Root reports the integrated normal/sanitizer host lanes pass 23 entries,
including these script regressions; root owns the aggregate reports.

Root's `campaign/wave06-probes/hal-output-latency/report.json` and
`hal-object-ids/report.json` record successful compile/link against the identified
older public Darling release dependencies. Exact source hashes in those reports
must be matched when citing them; root was notified of the final source revisions.

## 9. Failures

Before correction, strict compilation failed on named unused callback parameters
in latency/rate-follow; explicit unused-parameter handling resolved those errors
without disabling warnings. The original ID test compiled, illustrating that its
wrong-object comparison was a logical defect rather than a build failure.

Root's rate-follow link attempt failed on `_AudioQueueAllocateBuffer` and
`_AudioQueueEnqueueBuffer` in the selected older public release fixture. The exact
linker evidence is `campaign/wave06-probes/hal-rate-follow/link.log`. Its source
compilation passes. Missing symbols in that fixture are not a current-checkout
runtime failure and were not replaced with invented definitions.

## 10. Not executed

No changed C test executed inside a guest. No live PulseAudio/PipeWire service,
real module, default device, capture stream or physical device was accessed by the
regression harness. No latency, throughput, dropout, clock-drift or audio-quality
result is claimed. The operational guest blocker from prior waves remains.

## 11. Review and corrections

Self-review ensured timestamp fields are read only after validity checks, checked
callback error state again after queue disposal, and bounded the fake recorder
itself with a ten-second alarm even if its parent is interrupted. Harness script
invocations have a 15-second external bound. Marker gating and owner refusal were
verified against the actual scripts, not separate copies of their logic.

The earlier reassigned listener investigation's original pre-fix raw-snapshot
ASan reproducer remains in `campaign/wave06-desktop/raw_snapshot_reproducer.cpp`
and `baseline-asan.log`. It demonstrated the captured-context lifetime pattern;
root owns the production ownership fix and its post-fix implementation evidence.

## 12. Limits

Latency compares values reported by the same backend. Rate-follow checks a server
monitor's frequency and coarse duration while allowing substantial startup loss.
The requested capture rate is not an independently measured hardware clock.
Fixtures use fixed device names, and owner tokens do not authenticate module IDs
across server restarts. Preserve a private service and do not reuse stale state.

Remaining inherited concerns are documented: immediate notification assumptions
and volatile counters in other HAL tests, unchecked operations in `test_io_race`,
older external-script readiness behavior, unowned `fixture.sh` state, and guest
shell cleanup in the AudioFile test. This wave does not label those fully fixed.

## 13. Dependencies and cleanup

Host regressions need Python, Bash, `flock` and `timeout`; all command doubles and
state live under temporary directories and are removed after each case. The fake
recorder is deliberately terminated and waited for by the actual runner. No
real audio cleanup or guest shutdown occurred. A live lane needs an operational
guest, private audio service, linked test binaries and `parec` for rate-follow.

## 14. Next work

Root can integrate the registered guest probes `hal-output-latency`, `hal-object-ids`
and `hal-rate-follow` without claiming execution. Run the corrected tests once a
matching guest/backend is available and keep the public-release library identity
in link evidence. Use the README's lane matrix to separate property/callback,
captured digital signal and physical hardware qualification. Proceed to CoreMIDI
Wave 07 while these service-dependent tests remain explicitly blocked.

## 15. Instructions for continuation

Review the README and this report before interpreting a test result. Preserve
PASS/SKIP/FAIL distinctions, require the program-specific completion marker and
successful cleanup, and pair any live run with exact backend/guest/service
identity. Never reinterpret generated host tone data, strict object compilation
or an older-release link as guest or hardware behavior. No production file owned
by root or the PA/PW workers was modified by this assignment.
