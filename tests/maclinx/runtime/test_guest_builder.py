"""Evidence must describe fresh valid artifacts, not a tool's exit code alone."""
import importlib.util
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[3]
SCRIPT = ROOT / "tools/compatibility/guest.py"
SPEC = importlib.util.spec_from_file_location("maclinx_guest_builder", SCRIPT)
guest = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(guest)


class GuestEvidence(unittest.TestCase):
    def classify(self, name, output):
        probe = json.loads(guest.MANIFEST.read_text())["probes"][name]
        return guest.classify_guest_result(probe, {"status": "passed", "returncode": 0}, output)[0]

    def test_json_summary_requires_exact_probe_schema_and_positive_checks(self):
        for name, identity in (("runtime-mach", "mach_ipc"),
                               ("runtime-dispatch", "dispatch_contracts"),
                               ("corefoundation", "corefoundation_contracts")):
            summary = {"schema_version": 1, "probe": identity, "status": "PASS", "checks": 3}
            with self.subTest(name=name, case="valid formatting"):
                self.assertEqual(self.classify(name, json.dumps(summary)), "passed")
            for field, values in (("probe", ["unrelated", identity + "-other"]),
                                  ("schema_version", [2, True, "1"]),
                                  ("checks", [0, -1, True, "3", 1.5, None])):
                for value in values:
                    with self.subTest(name=name, field=field, value=value):
                        altered = dict(summary, **{field: value})
                        self.assertEqual(self.classify(name, json.dumps(altered, separators=(",", ":"))), "failed")
            for field in summary:
                with self.subTest(name=name, missing=field):
                    altered = {key: value for key, value in summary.items() if key != field}
                    self.assertEqual(self.classify(name, json.dumps(altered, separators=(",", ":"))), "failed")

    def test_json_failure_or_ambiguous_summary_cannot_be_overridden(self):
        summary = '{"schema_version":1,"probe":"mach_ipc","status":"PASS","checks":3}'
        failure = '{"schema_version":1,"probe":"mach_ipc","status":"FAIL","check":"watchdog_timeout"}'
        for output in (failure + "\n" + summary, summary + "\n" + failure,
                       summary + "\n" + summary, "FAIL: assertion\n" + summary,
                       summary.replace('"checks":3', '"checks":3,"failures":1'),
                       summary.replace('"status":"PASS"', '"status":"FAIL","status":"PASS"'),
                       summary.replace('"checks":3', '"checks":0,"checks":3'),
                       summary.replace('"checks":3', '"checks":NaN'),
                       summary.replace('"checks":3', '"checks":Infinity'),
                       "prefix " + summary, summary + " trailing text",
                       '{"status":"FAIL"\n' + summary):
            with self.subTest(output=output):
                self.assertEqual(self.classify("runtime-mach", output), "failed")

    def test_core_objc_requires_its_own_summary_and_zero_failures(self):
        summary = {"schema_version": 1, "probe": "objc_core_contracts",
                   "status": "PASS", "checks": 40, "failures": 0}
        valid = json.dumps(summary)
        self.assertEqual(self.classify("runtime-objc-core", valid), "passed")
        for field, values in (("schema_version", [2, True, "1"]),
                              ("probe", ["objc_contracts", "mach_ipc"]),
                              ("status", ["FAIL", "PASS_WITH_WARNINGS"]),
                              ("checks", [0, -1, True, "40", 1.5]),
                              ("failures", [1, False, "0"])):
            for value in values:
                with self.subTest(field=field, value=value):
                    self.assertEqual(self.classify("runtime-objc-core",
                        json.dumps(dict(summary, **{field: value}))), "failed")
        for field in summary:
            with self.subTest(missing=field):
                self.assertEqual(self.classify("runtime-objc-core", json.dumps(
                    {key: value for key, value in summary.items() if key != field})), "failed")
        for output in (valid + "\n" + valid, "FAIL objc-core.dispatch\n" + valid,
                       "prefix " + valid, valid + " trailing text",
                       "PASS runtime-objc assertions=40 failures=0"):
            with self.subTest(output=output):
                self.assertEqual(self.classify("runtime-objc-core", output), "failed")

    def test_core_objc_declares_no_foundation_dependency(self):
        probe = json.loads(guest.MANIFEST.read_text())["probes"]["runtime-objc-core"]
        self.assertEqual(probe["sources"], ["tests/maclinx/runtime/objc_core_contracts.m"])
        self.assertEqual(probe["libraries"], ["objc"])
        self.assertFalse(probe.get("frameworks"))

    def test_text_summary_requires_full_line_and_real_checks(self):
        valid = "PASS runtime-objc assertions=3 failures=0"
        self.assertEqual(self.classify("runtime-objc", "PASS objc.contract\n" + valid + "\n"), "passed")
        for output in ("prefix " + valid, valid + " trailing text", valid + "\n" + valid,
                       valid.replace("assertions=3", "assertions=0"),
                       valid.replace("assertions=3", "assertions=-1"),
                       valid.replace("assertions=3", "assertions=3.5"),
                       valid.replace("failures=0", "failures=1"),
                       "PASS runtime-objc assertions=", "FAIL: assertion\n" + valid,
                       '{"status":"FAIL"}\n' + valid):
            with self.subTest(output=output):
                self.assertEqual(self.classify("runtime-objc", output), "failed")

    def test_studio_json_requires_runtime_schema_and_zero_failures(self):
        summary = {"schema": "maclinx.studio.integration.runtime.v1", "stage": "runtime",
                   "result": "passed", "checks": 8, "failures": 0,
                   "playback": "not_requested", "midi": "not_requested",
                   "capture": "not_requested", "physical_output_verified": False}
        self.assertEqual(self.classify("studio-integration", json.dumps(summary)), "passed")
        for field, value in (("schema", "unrelated"), ("stage", "compile"),
                             ("result", "failed"), ("checks", 0), ("failures", 1),
                             ("failures", False)):
            with self.subTest(field=field, value=value):
                self.assertEqual(self.classify("studio-integration", json.dumps(dict(summary, **{field: value}), separators=(",", ":"))), "failed")

    def test_existing_text_probe_summaries_remain_valid(self):
        # Formats come from the original probe sources listed in guest-probes.json.
        summaries = {
            "runtime-objc": "PASS runtime-objc assertions=3 failures=0",
            "foundation-values": "PASS foundation-values assertions=3 failures=0",
            "foundation-scheduling": "PASS foundation-scheduling assertions=3 failures=0",
            "studio-project": "PASS studio-project assertions=3 failures=0",
            "studio": "PASS studio-app assertions=3 failures=0",
            "coreaudio-base": "PASS coreaudio-base assertions=3 failures=0",
            "component-contracts": "PASS component-contracts assertions=3 failures=0",
            "component-current-source": "PASS component-contracts assertions=3 failures=0",
            "hal-output-latency": "test_output_latency: OK (reported 0 frames, IOProc 128 frames ahead, buffer 256)",
            "hal-object-ids": "test_object_ids: OK",
            "hal-rate-follow": "test_hal_rate_follow: OK",
            "original-au-host": "PASS original-au-host checks=3 scope=public-au-api-execution",
            "coremidi-contracts": "PASS coremidi.contracts checks=3",
            "displaylink-contracts": "PASS displaylink-contracts checks=3 scope=guest-callback-lifecycle",
            "displaylink-current-source": "PASS displaylink-contracts checks=3 scope=guest-callback-lifecycle",
            "pixelmedia-contracts": "PASS pixelmedia-contracts checks=3 failures=0 scope=guest-public-api",
            "pixelmedia-current-source": "PASS pixelmedia-contracts checks=3 failures=0 scope=guest-public-api",
            "accelerate-umbrella-c": "PASS accelerate-umbrella",
            "accelerate-umbrella-cpp": "PASS accelerate-umbrella",
            "coremedia-time-current-source": "PASS coremedia-time assertions=3 failures=0",
            "av-reader-pcm": "PASS reader-pcm-contracts checks=3 failures=0 scope=public-guest-apis",
        }
        probes = json.loads(guest.MANIFEST.read_text())["probes"]
        self.assertEqual(set(summaries), {name for name, probe in probes.items()
                                        if probe["result_contract"]["format"] == "line"})
        for name, output in summaries.items():
            with self.subTest(name=name):
                self.assertEqual(self.classify(name, "diagnostic output\n" + output + "\n"), "passed")
                self.assertEqual(self.classify(name, "prefix " + output), "failed")
                self.assertEqual(self.classify(name, output + " trailing text"), "failed")
                if "=3" in output:
                    self.assertEqual(self.classify(name, output.replace("=3", "=0")), "failed")

    def test_pass_requires_successful_stage_and_declared_contract(self):
        probe = json.loads(guest.MANIFEST.read_text())["probes"]["accelerate-umbrella-c"]
        output = "PASS accelerate-umbrella"
        for stage in ({"status": "failed", "returncode": 0},
                      {"status": "passed", "returncode": 1},
                      {"status": "passed", "returncode": False},
                      {"status": "passed"}):
            with self.subTest(stage=stage):
                self.assertEqual(guest.classify_guest_result(probe, stage, output)[0], "failed")
        probe.pop("result_contract")
        self.assertEqual(guest.classify_guest_result(probe, {"status": "passed", "returncode": 0}, output)[0], "failed")

    def test_declared_block_needs_its_exact_marker_and_nonzero_code(self):
        probe = {"success_marker": "PASS example", "blocked_exit_code": 77,
                 "blocked_marker": "BLOCKED example no-display"}
        self.assertEqual(guest.classify_guest_result(probe, {"status": "failed", "returncode": 77},
                         "BLOCKED example no-display\n")[0], "blocked")
        for output in ("", "prefix BLOCKED example no-display", "PASS example\nBLOCKED example no-display",
                       "FAIL example\nBLOCKED example no-display"):
            self.assertEqual(guest.classify_guest_result(probe, {"status": "failed", "returncode": 77}, output)[0], "failed")
        self.assertEqual(guest.classify_guest_result(probe, {"status": "passed", "returncode": 0},
                         "BLOCKED example no-display")[0], "failed")

    def test_unknown_block_code_and_failed_assertion_cannot_pass(self):
        probe = {"success_marker": "PASS example", "result_contract": {
            "format": "line", "pattern": r"PASS example assertions=[1-9][0-9]*"}}
        self.assertEqual(guest.classify_guest_result(probe, {"status": "failed", "returncode": 77},
                         "BLOCKED example no-display")[0], "failed")
        self.assertEqual(guest.classify_guest_result(probe, {"status": "failed", "returncode": 1},
                         "PASS example")[0], "failed")
        self.assertEqual(guest.classify_guest_result(probe, {"status": "passed", "returncode": 0},
                         "FAIL example\nPASS example")[0], "failed")
        self.assertEqual(guest.classify_guest_result(probe, {"status": "passed", "returncode": 0},
                         "PASS example assertions=3")[0], "passed")

    def test_guest_absolute_symlink_resolves_inside_installation(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "usr/lib").mkdir(parents=True)
            (root / "usr/lib/real.dylib").write_bytes(b"existence fixture")
            (root / "usr/lib/libSystem.B.dylib").symlink_to("/usr/lib/real.dylib")
            result = guest.installed_library(root, "/usr/lib/libSystem.B.dylib")
            self.assertEqual(result["status"], "resolved")
            self.assertEqual(result["resolved_guest_path"], "/usr/lib/real.dylib")

    def test_absent_installation_is_reported_as_unresolved(self):
        with tempfile.TemporaryDirectory() as directory:
            result = guest.installed_library(Path(directory) / "absent", "/usr/lib/libSystem.B.dylib")
            self.assertEqual(result["status"], "unresolved")

    def invoke(self, directory, compiler):
        result = subprocess.run([sys.executable, str(SCRIPT), "--probe", "runtime-mach",
                                 "--build-dir", directory, "--clang", compiler],
                                capture_output=True, text=True, timeout=15)
        report = json.loads(result.stdout)
        self.assertEqual(report, json.loads((Path(directory) / "report.json").read_text()))
        return result, report

    def test_zero_exit_without_output_is_failed_evidence(self):
        with tempfile.TemporaryDirectory() as directory:
            process, report = self.invoke(directory, "/bin/true")
            self.assertEqual(process.returncode, 1)
            self.assertEqual(report["status"], "failed")
            self.assertEqual(report["artifacts"], [])
            self.assertFalse(report["behavior_validated"])

    def test_old_output_cannot_supply_new_compilation_evidence(self):
        with tempfile.TemporaryDirectory() as directory:
            stale = Path(directory) / "0-mach_ipc.o"
            stale.write_text("old non-Mach-O artifact")
            process, report = self.invoke(directory, "/bin/true")
            self.assertEqual(process.returncode, 1)
            self.assertFalse(stale.exists())
            self.assertEqual(report["artifacts"], [])

    def test_invalid_output_is_not_a_compiled_macho(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "invalid.o"
            path.write_text("not Mach-O")
            report = {"status": "passed", "stages": [], "artifacts": []}
            self.assertIsNone(guest.record_artifact(report, path, "mach-o-object", 1))
            self.assertEqual(report["status"], "failed")

    def test_missing_compiler_is_blocked_not_passed(self):
        with tempfile.TemporaryDirectory() as directory:
            process, report = self.invoke(directory, directory + "/missing-clang")
            self.assertEqual(process.returncode, 2)
            self.assertEqual(report["status"], "blocked")
            self.assertEqual(report["guest_execution"], "not_performed")

    def test_nonzero_compiler_exit_remains_failure(self):
        with tempfile.TemporaryDirectory() as directory:
            process, report = self.invoke(directory, "/bin/false")
            self.assertEqual(process.returncode, 1)
            self.assertEqual(report["stages"][0]["returncode"], 1)
            self.assertEqual(report["artifacts"], [])


if __name__ == "__main__":
    unittest.main()
