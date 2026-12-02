# Wave 02 — Assignments 14–16: offline diagnostic events and regression observations

## 1. Investigated

Wave 01 desktop report and inherited diagnostic emitters: `src/external/dyld/src/ImageLoader.cpp:820`, `ImageLoaderMachO.cpp:1959`; Objective-C class/selector diagnostics in `src/external/objc4/runtime/{objc-runtime.mm,objc-class.mm,NSObject.mm}` and CoreFoundation `NSObject.m`; `src/include/darling-stub-forwarding.h:67` and `tools/darling-stub-gen` C stub format.

Independent review additionally checked the actual framework-prefixed formats in `src/CoreAudio/CoreAudio/stub.h:6` and `src/CoreAudio/AudioToolbox/stub.h:6`.

## 2. Discovered

The repository already emits useful dyld, Objective-C and stub diagnostics. Offline parsing can use those without production instrumentation. Text logs cannot prove a runtime defect's cause, a deadlock, thread liveness, or framework behavioral correctness. Existing dyld initializer-call logging does not itself supply a duration.

## 3. Implemented

`analyze_events(text)` returns a JSON-ready version 1 captured-log report, with categories, severity, recognition confidence, separately unassessed validation confidence, semantic details, exact one-based evidence lines and stable fingerprints.

Recognizers cover missing libraries/symbols (including dyld continuation lines and Objective-C class symbols), unrecognized selectors, missing/duplicate classes, C/Objective-C stub calls, explicit Mach IPC/thread-operation failures, signal/crash summaries, timeouts, and dyld initializer calls. Generic terms such as “stub”, “SIGSEGV handler”, “thread started” and “deadlock detection” do not become failures.

Original synthetic probes may opt into `MACLINX_EVENT ` followed by versioned JSON for framework duration or paired initialization begin/end, thread start/exit, class registration/selector checks, and timeouts. Records are typed; malformed JSON, duplicate keys, invalid versions/types, duplicate active spans and reversed timestamps produce warnings. A missing end record means completion was not observed, not failure. No arbitrary JSON or executable text is interpreted.

`compare_events(before_report, after_report)` groups events as newly observed, persistent or resolved-in-log, with before/after counts and occurrence deltas. `resolved` explicitly means “not observed after”; it does not assert a fix. Fingerprints omit known volatile IDs/times; parsed pointer fields never enter semantic details. Hexadecimal error codes remain distinct (a final review found that global address normalization would wrongly collapse Mach errors, and corrected it before delivery).

Review corrections: `CoreAudio STUB: ... called` and `AudioToolbox STUB: ... called` now preserve the framework in each event and its semantic identity. Imported comparison events are validated against the version 1 category/detail schema, types, confidence fields and line evidence. Their fingerprints are recomputed and any supplied fingerprint mismatch is rejected; editing a failure's details cannot hide it behind a stale identifier. Unrecognized event/detail fields cannot silently enter a comparison.

## 4. Files modified

* `tools/compatibility/diagnostics/events.py`
* `tests/maclinx/diagnostics/test_events.py`

Only these implementation/test files are owned by this assignment. This coordination report is outside the repository. No framework file was changed.

## 5. Public references

* Apple, [Logging Dynamic Loader Events](https://developer.apple.com/library/archive/documentation/DeveloperTools/Conceptual/DynamicLibraries/100-Articles/LoggingDynamicLoaderEvents.html): documented opt-in loader event categories and initializer logging. Retrieved in this wave; only contracts were used.
* Linux man-pages, [signal(7)](https://man7.org/linux/man-pages/man7/signal.7.html): named signal meanings; bare numeric signals are deliberately not decoded because numbers vary by OS/architecture.
* Local existing emitters listed above supply their own log format. No external implementation or fixture was copied. Every added fixture is independently constructed synthetic text; no proprietary application input or restricted Apple source was used.

## 6. Decisions

Pure Python standard-library offline tooling; no process execution, runtime interposition or production instrumentation. Recognition and validation confidence are separate. No signal is assigned a speculative root cause. A timeout is a possible hang with `deadlock_proven: false`. Timings from explicit records are labeled as probe-reported. API and event record format are documented in the module docstring for the coordinator's CLI integration.

## 7. Commands

```sh
python3 -m unittest discover -s tests/maclinx/diagnostics -p test_events.py -v
python3 -m py_compile tools/compatibility/diagnostics/events.py tests/maclinx/diagnostics/test_events.py
git diff --check
```

## 8–10. Validation

25 original deterministic unittest methods pass; module compilation and whitespace check pass. Tests exercise positive formats, unrelated-text rejection, malformed records, evidence line preservation, concurrent-process span pairing, incomplete spans, invalid clocks/duplicate begins, comparison counts, changed semantic errors and stable volatile identities. Added regressions cover real audio-framework prefixes, JSON round-trip comparisons, changed failure details/categories with stale fingerprints, and malformed imported event details/evidence. No failing test remains. No guest process execution was attempted or required for these parser unit tests; parser success is not guest runtime validation.

## 11. Regressions

No production behavior was modified. Final review prevented hexadecimal error-code fingerprint collision, pinned by a focused test. Independent review identified missing framework-prefixed stub recognition and trust in imported fingerprints; both are corrected and regression-tested. No other introduced regression known.

## 12. Limitations

Only recognized log formats are classified. Unknown messages remain unclassified; absence is not success. Records are trusted observations supplied by the producer, not independent measurements. Correlation is confined to explicit framework spans; an unmatched thread start is not considered a leak/deadlock. Comparison requires version 1 captured-log reports and does not establish equivalent workload completeness across runs.

## 13. Blockers

None for offline host tests. Guest observations need the runtime/toolchain/display/audio conditions documented in Wave 01. No attempt was made to bypass them.

## 14–15. Next tasks and handoff

The coordinator may import `analyze_events` and `compare_events` into the aggregate CLI. Preserve `analysis_kind: captured_log`, `behavioral_validation: not_performed`, raw evidence and per-event `validation_confidence: not_assessed` in aggregate output. Future original probes may emit the documented records for initialization timing/class/selector availability. After real guest workloads run, compare captured reports while recording workload identity and completeness separately; do not promote log disappearance to behavior-validated status.
