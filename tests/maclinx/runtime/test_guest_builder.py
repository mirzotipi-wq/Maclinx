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
        probe = {"success_marker": "PASS example"}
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
