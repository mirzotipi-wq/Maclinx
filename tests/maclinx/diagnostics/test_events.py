# SPDX-License-Identifier: GPL-3.0-or-later
"""Original deterministic log fixtures; no proprietary binaries or captured data."""

import importlib.util
import copy
import json
from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[3]
SPEC = importlib.util.spec_from_file_location("compatibility_events", ROOT / "tools/compatibility/diagnostics/events.py")
events = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(events)


def record(event, **fields):
    return events.EVENT_PREFIX + json.dumps({"version": 1, "event": event, **fields})


class EventAnalysisTests(unittest.TestCase):
    def analyze(self, *lines):
        return events.analyze_events("\n".join(lines))

    def test_missing_library_keeps_contiguous_evidence(self):
        report = self.analyze(
            "probe begins", "dyld[43]: Library not loaded: @rpath/Studio.framework/Studio",
            "  Referenced from: /tmp/reference-probe", "  Reason: image not found", "not part of dyld",
        )
        event = report["events"][0]
        self.assertEqual(event["category"], "loader.missing_library")
        self.assertEqual(event["details"]["library"], "@rpath/Studio.framework/Studio")
        self.assertEqual(event["details"]["referenced_from"], "/tmp/reference-probe")
        self.assertEqual([item["line"] for item in event["evidence"]], [2, 3, 4])
        self.assertEqual(event["evidence"][1]["text"], "  Referenced from: /tmp/reference-probe")
        self.assertEqual(report["line_count"], 5)

    def test_missing_symbol_identifies_objc_class_without_proving_registration(self):
        report = self.analyze("Symbol not found: _OBJC_CLASS_$_StudioProbe", "  Expected in: /framework/Foundation")
        event = report["events"][0]
        self.assertEqual(event["category"], "loader.missing_symbol")
        self.assertEqual(event["details"]["objc_class"], "StudioProbe")
        self.assertEqual(event["validation_confidence"], "not_assessed")

    def test_selector_and_class_diagnostics(self):
        report = self.analyze(
            "probe[1:2] -[StudioProbe renderFrames:]: unrecognized selector sent to instance 0xabc",
            "objc[4]: class `MissingProbe' not linked into application",
            "objc[4]: Class DuplicateProbe is implemented in both /a (0xaaa) and /b (0xbbb).",
        )
        self.assertEqual([item["category"] for item in report["events"]],
                         ["objc.unrecognized_selector", "objc.class_unavailable", "objc.duplicate_class"])
        self.assertEqual(report["events"][0]["details"],
                         {"dispatch": "-", "class": "StudioProbe", "selector": "renderFrames:"})

    def test_c_and_objc_stub_formats(self):
        report = self.analyze("STUB: StudioCreate called", "2026-12-01 12:00:00.001 Probe[9:4] Stub called: render: in StudioProbe")
        self.assertEqual(report["summary"]["categories"], {"stub.invocation": 2})
        self.assertEqual(report["events"][1]["details"]["selector"], "render:")

    def test_audio_framework_stub_prefixes_preserve_framework_identity(self):
        report = self.analyze("CoreAudio STUB: ProbeFunction called", "AudioToolbox STUB: ProbeFunction called",
                              "CoreAudio documentation mentions STUB: ProbeFunction called")
        self.assertEqual(report["summary"]["categories"], {"stub.invocation": 2})
        self.assertEqual([event["details"]["framework"] for event in report["events"]], ["CoreAudio", "AudioToolbox"])
        self.assertNotEqual(report["events"][0]["fingerprint"], report["events"][1]["fingerprint"])

    def test_ipc_and_thread_errors_require_failure_phrasing(self):
        report = self.analyze("mach_msg failed: MACH_SEND_INVALID_DEST", "pthread_create failed with EAGAIN",
                              "mach_msg returned 0", "pthread_create returned success")
        self.assertEqual([event["category"] for event in report["events"]], ["mach.ipc_error", "thread.operation_error"])
        self.assertEqual(report["events"][0]["confidence"], "medium")

    def test_crashes_are_observations_not_root_causes(self):
        report = self.analyze("Segmentation fault (core dumped)", "Process terminated by signal 11",
                              "Exception Type: EXC_BAD_ACCESS (SIGSEGV)")
        self.assertEqual(len(report["events"]), 3)
        self.assertEqual(report["events"][1]["details"], {"signal_number": "11"})
        self.assertEqual(report["behavioral_validation"], "not_performed")

    def test_timeout_is_possible_hang_without_deadlock_claim(self):
        report = self.analyze("timeout: sending signal TERM to command './reference'",
                              record("timeout", scope="initialization", timeout_ns=5000000))
        self.assertEqual(len(report["events"]), 2)
        for event in report["events"]:
            self.assertEqual(event["category"], "execution.timeout")
            self.assertFalse(event["details"]["deadlock_proven"])
            self.assertEqual(event["details"]["interpretation"], "possible_hang")

    def test_plain_initializer_does_not_invent_duration(self):
        report = self.analyze("dyld: calling initializer function 0x1240 in /framework/Foundation")
        self.assertEqual(report["events"][0]["category"], "framework.initializer_called")
        self.assertNotIn("duration_ns", report["events"][0]["details"])

    def test_unrelated_words_and_source_snippets_are_not_failures(self):
        report = self.analyze("A stub exists in this source", "unrecognized selector tests passed", "SIGSEGV handler installed",
                              "deadlock detection enabled", "timeout=5", "image not found in documentation",
                              "puts(\"STUB: Reference called\");", "no errors in mach_msg", "thread started normally")
        self.assertEqual(report["events"], [])

    def test_empty_log_is_not_behavior_validation(self):
        report = events.analyze_events("")
        self.assertEqual(report["summary"]["total_events"], 0)
        self.assertEqual(report["behavioral_validation"], "not_performed")
        self.assertEqual(json.loads(json.dumps(report)), report)
        with self.assertRaises(TypeError):
            events.analyze_events(b"log")

    def test_framework_span_pairing_uses_process_thread_and_span(self):
        report = self.analyze(
            record("framework_init_begin", framework="Foundation", span_id="s", process_id=1, thread_id=2, timestamp_ns=50),
            record("framework_init_begin", framework="Foundation", span_id="s", process_id=3, thread_id=2, timestamp_ns=60),
            record("framework_init_end", framework="Foundation", span_id="s", process_id=1, thread_id=2, timestamp_ns=75),
            record("framework_init_end", framework="Foundation", span_id="s", process_id=3, thread_id=2, timestamp_ns=100),
        )
        self.assertEqual([event["details"]["duration_ns"] for event in report["events"]], [25, 40])
        self.assertEqual([item["line"] for item in report["events"][0]["evidence"]], [1, 3])

    def test_unmatched_span_is_not_a_failed_framework(self):
        report = self.analyze(record("framework_init_begin", framework="AppKit", span_id="one", timestamp_ns=1),
                              record("framework_init_end", framework="AppKit", span_id="two", timestamp_ns=5))
        self.assertEqual([event["category"] for event in report["events"]],
                         ["framework.initialization_incomplete", "framework.initialization_end"])
        self.assertTrue(all(event["severity"] == "info" for event in report["events"]))

    def test_invalid_time_and_duplicate_begin_preserve_pending_span(self):
        begin = record("framework_init_begin", framework="CoreVideo", span_id="s", timestamp_ns=9)
        report = self.analyze(begin, begin,
                              record("framework_init_end", framework="CoreVideo", span_id="s", timestamp_ns=2),
                              record("framework_init_end", framework="CoreVideo", span_id="s", timestamp_ns=19))
        self.assertEqual(report["summary"]["categories"], {"framework.initialization": 1, "parser.invalid_record": 2})
        self.assertEqual(report["events"][0]["details"]["duration_ns"], 10)

    def test_explicit_thread_class_selector_and_duration_records(self):
        report = self.analyze(record("thread_start", thread_id=3, name="render"),
                              record("thread_exit", thread_id=3, name="render"),
                              record("objc_class", name="StudioProbe", registered=True),
                              record("objc_selector", **{"class": "StudioProbe", "selector": "draw:", "available": False}),
                              record("framework_init", framework="CoreGraphics", duration_ns=0))
        self.assertEqual(len(report["events"]), 5)
        self.assertEqual(report["events"][0]["details"]["action"], "start")
        self.assertEqual(report["events"][3]["severity"], "error")
        self.assertEqual(report["events"][4]["details"]["timing_source"], "probe_reported")

    def test_malformed_records_become_warnings(self):
        examples = ["{", "[]", '{"version":2,"event":"thread_start"}',
                    '{"version":1,"version":1,"event":"thread_start"}',
                    '{"version":1,"event":"framework_init","framework":"F","duration_ns":NaN}',
                    '{"version":1,"event":"future_kind"}', "x" * 65537]
        for example in examples:
            with self.subTest(example=example[:100]):
                report = self.analyze(events.EVENT_PREFIX + example)
                self.assertEqual(report["events"][0]["category"], "parser.invalid_record")

    def test_structured_field_types_are_checked(self):
        examples = [record("framework_init", framework="F", duration_ns=True),
                    record("thread_start", thread_id=-1), record("thread_exit", thread_id=[]),
                    record("objc_class", name="P", registered=1),
                    record("objc_selector", **{"class": "P", "selector": "", "available": True})]
        for example in examples:
            with self.subTest(example=example):
                self.assertEqual(self.analyze(example)["events"][0]["category"], "parser.invalid_record")


class EventComparisonTests(unittest.TestCase):
    def test_stale_fingerprint_cannot_hide_changed_failure(self):
        before = events.analyze_events("Library not loaded: /Original")
        after = copy.deepcopy(before)
        after["events"][0]["details"]["library"] = "/Different"
        with self.assertRaisesRegex(ValueError, "fingerprint"):
            events.compare_events(before, after)
        after = copy.deepcopy(before)
        after["events"][0]["category"] = "loader.missing_symbol"
        after["events"][0]["details"] = {"symbol": "_different"}
        with self.assertRaisesRegex(ValueError, "fingerprint"):
            events.compare_events(before, after)

    def test_imported_event_details_and_evidence_are_validated(self):
        original = events.analyze_events("STUB: Original called")
        for changes in ({"details": None}, {"details": {"symbol": ["nested"]}},
                        {"details": {"symbol": "Original", "undefined_field": "value"}},
                        {"category": "invented.category"}, {"evidence": []},
                        {"evidence": [{"line": True, "text": "wrong line type"}]},
                        {"validation_confidence": "behavior-validated"}):
            after = copy.deepcopy(original)
            after["events"][0].update(changes)
            with self.subTest(changes=changes), self.assertRaises(ValueError):
                events.compare_events(original, after)

    def test_framework_prefixed_stub_reports_compare_after_json_roundtrip(self):
        report = events.analyze_events("CoreAudio STUB: ProbeFunction called\nAudioToolbox STUB: OtherProbe called")
        restored = json.loads(json.dumps(report))
        comparison = events.compare_events(report, restored)
        self.assertEqual(len(comparison["persistent"]), 2)
        self.assertEqual(comparison["newly_observed"], [])

    def test_occurrences_and_missing_observation_are_distinct_from_fixes(self):
        before = events.analyze_events("STUB: Kept called\nSTUB: Kept called\nSTUB: Old called")
        after = events.analyze_events("STUB: Kept called\nSTUB: New called")
        comparison = events.compare_events(before, after)
        self.assertEqual(len(comparison["newly_observed"]), 1)
        self.assertEqual(comparison["persistent"][0]["occurrence_delta"], -1)
        self.assertEqual(comparison["resolved"][0]["presence"], "not_observed_after")
        self.assertEqual(comparison["resolved"][0]["validation_confidence"], "not_assessed")
        self.assertIn("not established", comparison["resolved_meaning"])

    def test_volatile_ids_addresses_and_times_do_not_change_fingerprints(self):
        before = events.analyze_events("-[P draw:]: unrecognized selector sent to instance 0x123\n"
                                      + record("framework_init", framework="Foundation", duration_ns=10, process_id=1))
        after = events.analyze_events("prefix\n-[P draw:]: unrecognized selector sent to instance 0x999\n"
                                     + record("framework_init", framework="Foundation", duration_ns=50, process_id=2))
        comparison = events.compare_events(before, after)
        self.assertEqual(len(comparison["persistent"]), 2)
        self.assertEqual(comparison["newly_observed"], [])

    def test_semantically_different_missing_libraries_remain_distinct(self):
        comparison = events.compare_events(events.analyze_events("Library not loaded: /A"),
                                           events.analyze_events("Library not loaded: /B"))
        self.assertEqual(len(comparison["newly_observed"]), 1)
        self.assertEqual(len(comparison["resolved"]), 1)

    def test_hexadecimal_mach_errors_are_not_normalized_as_pointer_addresses(self):
        comparison = events.compare_events(events.analyze_events("mach_msg failed: 0x10000003"),
                                           events.analyze_events("mach_msg failed: 0x10004003"))
        self.assertEqual(len(comparison["newly_observed"]), 1)
        self.assertEqual(len(comparison["resolved"]), 1)

    def test_report_shape_is_required(self):
        for report in ({}, {"schema_version": 2, "analysis_kind": "captured_log", "events": []},
                       {"schema_version": True, "analysis_kind": "captured_log", "events": []},
                       {"schema_version": 1, "analysis_kind": "captured_log", "events": [None]}):
            with self.subTest(report=report), self.assertRaises(ValueError):
                events.compare_events(report, events.analyze_events(""))


if __name__ == "__main__":
    unittest.main()
