"""Classify original WAVE summaries; these tests do not execute guest APIs."""
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[3]
SPEC = importlib.util.spec_from_file_location(
    "maclinx_wave_guest", ROOT / "tools/compatibility/guest.py")
guest = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(guest)


class WaveProbe(unittest.TestCase):
    def setUp(self):
        self.probe = json.loads(guest.MANIFEST.read_text())["probes"]["audiofile-wave-alignment"]
        self.summary = {"schema_version": 1, "probe": "wave_alignment",
                        "status": "PASS", "checks": 300, "failures": 0, "cases": 8}

    def classify(self, output, stage=None):
        if stage is None:
            stage = {"status": "passed", "returncode": 0}
        return guest.classify_guest_result(self.probe, stage, output)[0]

    def test_manifest_links_public_fixture_to_real_frameworks(self):
        self.assertEqual(self.probe["sources"], ["tests/maclinx/audiofile/wave_alignment.c"])
        self.assertEqual(self.probe["frameworks"], ["AudioToolbox", "CoreFoundation"])
        for field in ("include_dirs", "system_include_dirs", "link_flags", "cflags",
                      "source_cflags", "libraries", "blocked_exit_code", "blocked_marker"):
            self.assertFalse(self.probe.get(field), field)

    def test_exact_complete_summary(self):
        for separators in ((",", ":"), (", ", ": ")):
            output = json.dumps(self.summary, separators=separators)
            self.assertEqual(self.classify(output + "\n"), "passed")
            self.assertEqual(self.classify("PASS: WAVE mono 8-bit 1 frames\n" + output), "passed")

    def test_missing_wrong_or_mistyped_fields_fail(self):
        for field in self.summary:
            missing = dict(self.summary)
            del missing[field]
            with self.subTest(missing=field):
                self.assertEqual(self.classify(json.dumps(missing)), "failed")
        invalid = {"schema_version": [2, True, "1"],
                   "probe": ["samplebuffer_contracts", "wave_alignment_other"],
                   "status": ["FAIL", "passed"],
                   "checks": [0, -1, True, "300", 1.5, None],
                   "failures": [1, False, "0", None],
                   "cases": [0, 7, 9, True, 8.0, "8", None]}
        for field, values in invalid.items():
            for value in values:
                with self.subTest(field=field, value=value):
                    self.assertEqual(self.classify(json.dumps(dict(self.summary, **{field: value}))),
                                     "failed")

    def test_incomplete_failed_or_ambiguous_output_fails(self):
        valid = json.dumps(self.summary, separators=(",", ":"))
        failed = json.dumps(dict(self.summary, status="FAIL", failures=1, cases=7))
        outputs = ["", "PASS: WAVE mono 24-bit 4 frames",
                   "PASS: wave_alignment completed all 8 cases", failed,
                   "FAIL: odd chunk payload has a physical padding byte\n" + valid,
                   valid + "\n" + failed, failed + "\n" + valid,
                   valid + "\n" + valid, "prefix " + valid, valid + " trailing",
                   valid.replace('"checks":300', '"checks":0,"checks":300'),
                   valid.replace('"cases":8', '"cases":7,"cases":8'),
                   valid.replace('"failures":0', '"failures":1,"failures":0'),
                   valid.replace('"checks":300', '"checks":NaN'),
                   '{"status":"FAIL"\n' + valid]
        for output in outputs:
            with self.subTest(output=output):
                self.assertEqual(self.classify(output), "failed")

    def test_summary_cannot_override_unsuccessful_execution(self):
        for stage in ({"status": "failed", "returncode": 1},
                      {"status": "failed", "returncode": 0},
                      {"status": "passed", "returncode": False},
                      {"status": "passed"}):
            with self.subTest(stage=stage):
                self.assertEqual(self.classify(json.dumps(self.summary), stage), "failed")

    def test_guest_run_requires_current_installation_identity(self):
        with tempfile.TemporaryDirectory() as output:
            report = guest.build_probe("audiofile-wave-alignment", output, run=True)
        self.assertEqual(report["status"], "blocked")
        self.assertIn("--runtime-identity", report["reason"])
        self.assertEqual(report["guest_execution"], "not_performed")
        self.assertFalse(report["behavior_validated"])
        self.assertEqual(report["stages"], [])


if __name__ == "__main__":
    unittest.main()
