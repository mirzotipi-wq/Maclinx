"""Original result strings test classification, without pretending to run CoreMedia."""
import importlib.util
import json
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[3]
SPEC = importlib.util.spec_from_file_location(
    "maclinx_samplebuffer_guest", ROOT / "tools/compatibility/guest.py")
guest = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(guest)


class SampleBufferProbe(unittest.TestCase):
    def setUp(self):
        self.probe = json.loads(guest.MANIFEST.read_text())["probes"]["coremedia-samplebuffer"]
        self.summary = {"schema_version": 1, "probe": "samplebuffer_contracts",
                        "status": "PASS", "checks": 37, "failures": 0}

    def classify(self, output, stage=None):
        if stage is None:
            stage = {"status": "passed", "returncode": 0}
        return guest.classify_guest_result(self.probe, stage, output)[0]

    def test_manifest_requires_installed_frameworks_and_original_fixture(self):
        self.assertEqual(self.probe["sources"], ["tests/maclinx/coremedia/samplebuffer_contracts.c"])
        self.assertEqual(self.probe["frameworks"], ["CoreMedia", "CoreFoundation"])
        self.assertFalse(self.probe.get("include_dirs"))
        self.assertFalse(self.probe.get("system_include_dirs"))
        self.assertFalse(self.probe.get("link_flags"))

    def test_core_runtime_required_probes_remain_four(self):
        script = (ROOT / "tools/compatibility/runtime_ci.sh").read_text()
        loops = re.findall(r"for probe in ([^;]+); do", script)
        self.assertEqual(loops, ["runtime-mach runtime-dispatch runtime-objc-core corefoundation"])

    def test_original_success_summary(self):
        for separators in ((",", ":"), (", ", ": ")):
            with self.subTest(separators=separators):
                self.assertEqual(self.classify(json.dumps(self.summary, separators=separators) + "\n"), "passed")

    def test_fields_are_required_and_typed(self):
        for field in self.summary:
            with self.subTest(missing=field):
                self.assertEqual(self.classify(json.dumps({key: value for key, value in self.summary.items()
                                                          if key != field})), "failed")
        for field, values in (("schema_version", [2, True, "1"]),
                              ("probe", ["corefoundation_contracts", "samplebuffer_contracts_other"]),
                              ("status", ["FAIL", "passed"]),
                              ("checks", [0, -1, True, "37", 1.5, None]),
                              ("failures", [1, False, "0", None])):
            for value in values:
                with self.subTest(field=field, value=value):
                    self.assertEqual(self.classify(json.dumps(dict(self.summary, **{field: value}))), "failed")

    def test_failure_empty_ambiguous_and_malformed_output_cannot_pass(self):
        valid = json.dumps(self.summary, separators=(",", ":"))
        failed = json.dumps(dict(self.summary, status="FAIL", failures=1))
        for output in ("", "PASS sample-buffer timestamp and iteration contracts", failed,
                       "FAIL line 53: timestamp equality\n" + valid,
                       failed + "\n" + valid, valid + "\n" + failed, valid + "\n" + valid,
                       "prefix " + valid, valid + " trailing text",
                       valid.replace('"checks":37', '"checks":0,"checks":37'),
                       valid.replace('"failures":0', '"failures":1,"failures":0'),
                       valid.replace('"checks":37', '"checks":NaN'),
                       '{"status":"FAIL"\n' + valid):
            with self.subTest(output=output):
                self.assertEqual(self.classify(output), "failed")

    def test_unsuccessful_stage_cannot_be_overridden(self):
        for stage in ({"status": "failed", "returncode": 1},
                      {"status": "failed", "returncode": 0},
                      {"status": "passed", "returncode": False},
                      {"status": "passed"}):
            with self.subTest(stage=stage):
                self.assertEqual(self.classify(json.dumps(self.summary), stage), "failed")


if __name__ == "__main__":
    unittest.main()
