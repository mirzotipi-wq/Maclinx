"""Classify original AudioQueue summaries; these tests do not execute guest APIs."""
import importlib.util
import json
from pathlib import Path
import re
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[3]
SPEC = importlib.util.spec_from_file_location(
    "maclinx_audioqueue_guest", ROOT / "tools/compatibility/guest.py")
guest = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(guest)


class AudioQueueProbe(unittest.TestCase):
    def setUp(self):
        self.probe = json.loads(guest.MANIFEST.read_text())["probes"]["audioqueue-reset"]
        self.summary = {"schema_version": 1, "probe": "audioqueue_reset",
                        "status": "PASS", "checks": 6, "failures": 0,
                        "blocked": False}

    def classify(self, output, stage=None):
        if stage is None:
            stage = {"status": "passed", "returncode": 0}
        return guest.classify_guest_result(self.probe, stage, output)[0]

    def test_manifest_links_original_fixture_to_real_frameworks(self):
        self.assertEqual(self.probe["sources"], ["tests/maclinx/audioqueue/reset_contracts.c"])
        self.assertEqual(self.probe["frameworks"], ["AudioToolbox", "CoreFoundation"])
        for field in ("include_dirs", "system_include_dirs", "link_flags", "cflags",
                      "source_cflags", "libraries", "blocked_exit_code", "blocked_marker"):
            self.assertFalse(self.probe.get(field), field)
        script = (ROOT / "tools/compatibility/runtime_ci.sh").read_text()
        self.assertEqual(re.findall(r"for probe in ([^;]+); do", script),
                         ["runtime-mach runtime-dispatch runtime-objc-core corefoundation"])

    def test_exact_complete_summary(self):
        for separators in ((",", ":"), (", ", ": ")):
            output = json.dumps(self.summary, separators=separators)
            self.assertEqual(self.classify(output + "\n"), "passed")
            self.assertEqual(self.classify("reset callback enqueue OSStatus=-66632\n" + output),
                             "passed")

    def test_missing_wrong_or_mistyped_fields_fail(self):
        for field in self.summary:
            missing = dict(self.summary)
            del missing[field]
            with self.subTest(missing=field):
                self.assertEqual(self.classify(json.dumps(missing)), "failed")
        invalid = {"schema_version": [2, True, "1"],
                   "probe": ["samplebuffer_contracts", "audioqueue_reset_other"],
                   "status": ["FAIL", "BLOCKED", "passed"],
                   "checks": [0, -1, True, "6", 1.5, None],
                   "failures": [1, False, "0", None],
                   "blocked": [True, 0, "false", None]}
        for field, values in invalid.items():
            for value in values:
                with self.subTest(field=field, value=value):
                    self.assertEqual(self.classify(json.dumps(dict(self.summary, **{field: value}))),
                                     "failed")

    def test_missing_prerequisite_and_out_of_window_callback_cannot_pass(self):
        summary = json.dumps(dict(self.summary, status="FAIL", failures=1, blocked=True))
        for diagnostic in ("PCM output queue creation", "buffer allocation", "initial enqueue",
                           "callback enqueue wholly observed during reset"):
            output = "BLOCKED " + diagnostic + ": OSStatus=0\n" + summary
            for stage in ({"status": "failed", "returncode": 77},
                          {"status": "passed", "returncode": 0}):
                with self.subTest(diagnostic=diagnostic, stage=stage):
                    self.assertEqual(self.classify(output, stage), "failed")
        self.assertEqual(self.classify(json.dumps(dict(self.summary, blocked=True))), "failed")

    def test_incomplete_failed_ambiguous_or_malformed_output_fails(self):
        valid = json.dumps(self.summary, separators=(",", ":"))
        failed = json.dumps(dict(self.summary, status="FAIL", failures=1))
        for output in ("", "PASS audioqueue-reset", "reset callback enqueue OSStatus=-66632",
                       failed, "FAIL line 127: enqueue rejection\n" + valid,
                       failed + "\n" + valid, valid + "\n" + failed,
                       valid + "\n" + valid, "prefix " + valid, valid + " trailing",
                       valid.replace('"checks":6', '"checks":0,"checks":6'),
                       valid.replace('"failures":0', '"failures":1,"failures":0'),
                       valid.replace('"checks":6', '"checks":NaN'),
                       '{"status":"FAIL"\n' + valid):
            with self.subTest(output=output):
                self.assertEqual(self.classify(output), "failed")

    def test_summary_cannot_override_unsuccessful_execution_or_identity_gate(self):
        for stage in ({"status": "failed", "returncode": 1},
                      {"status": "failed", "returncode": 0},
                      {"status": "failed", "returncode": 77},
                      {"status": "failed", "returncode": 124, "reason": "timeout"},
                      {"status": "failed", "returncode": -9, "reason": "timeout"},
                      {"status": "blocked", "returncode": None},
                      {"status": "passed", "returncode": False},
                      {"status": "passed"}):
            with self.subTest(stage=stage):
                self.assertNotEqual(self.classify(json.dumps(self.summary), stage), "passed")
        with tempfile.TemporaryDirectory() as output:
            report = guest.build_probe("audioqueue-reset", output, run=True)
        self.assertEqual(report["status"], "blocked")
        self.assertIn("--runtime-identity", report["reason"])
        self.assertEqual(report["guest_execution"], "not_performed")
        self.assertFalse(report["behavior_validated"])
        self.assertEqual(report["stages"], [])


if __name__ == "__main__":
    unittest.main()
