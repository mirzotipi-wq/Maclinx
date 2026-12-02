"""Original host fixtures cover runner cleanup and runtime evidence continuity."""
import importlib.util
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import time
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[3]
SPEC = importlib.util.spec_from_file_location(
    "maclinx_guest_execution", ROOT / "tools/compatibility/guest.py")
guest = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(guest)


class GuestStageExecution(unittest.TestCase):
    def test_missing_command_remains_blocked(self):
        with tempfile.TemporaryDirectory() as directory:
            directory = Path(directory)
            report = {"status": "passed", "stages": []}
            stage = guest.run_stage(report, "missing", [directory / "absent-tool"], directory)
            self.assertEqual(stage["status"], "blocked")
            self.assertEqual(report["status"], "blocked")
            self.assertNotIn("returncode", stage)
            self.assertTrue(Path(stage["log"]).is_file())

    def test_exit_status_combined_output_and_closed_stdin(self):
        with tempfile.TemporaryDirectory() as directory:
            for code in (0, 7):
                report = {"status": "passed", "stages": []}
                command = [sys.executable, "-c",
                           "import sys; assert sys.stdin.read() == ''; "
                           "print('stdout', flush=True); print('stderr', file=sys.stderr); "
                           "sys.exit(" + str(code) + ")"]
                stage = guest.run_stage(report, "exit", command, Path(directory))
                self.assertEqual(stage["command"], command)
                self.assertEqual(stage["returncode"], code)
                self.assertEqual(stage["status"], "passed" if code == 0 else "failed")
                self.assertEqual(report["status"], stage["status"])
                self.assertEqual(Path(stage["log"]).read_text(), "stdout\nstderr\n")

    @unittest.skipUnless(os.name == "posix", "requires POSIX process groups")
    def test_timeout_stops_descendants_and_preserves_unrelated_process(self):
        with tempfile.TemporaryDirectory() as directory:
            directory = Path(directory)
            fixture = directory / "descendants.py"
            fixture.write_text(
                "import os, pathlib, signal, sys, time\n"
                "root = pathlib.Path(sys.argv[1])\n"
                "(root / 'parent.pid').write_text(str(os.getpid()))\n"
                "if os.fork() == 0:\n"
                "    (root / 'child.pid').write_text(str(os.getpid()))\n"
                "    if os.fork() == 0:\n"
                "        (root / 'grandchild.pid').write_text(str(os.getpid()))\n"
                "        signal.signal(signal.SIGTERM, signal.SIG_IGN)\n"
                "        while True:\n"
                "            print('grandchild output', flush=True)\n"
                "            time.sleep(0.02)\n"
                "    os.wait()\n"
                "else:\n"
                "    print('group=' + str(os.getpgrp()), flush=True)\n"
                "    os.wait()\n")
            unrelated = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(30)"],
                                         stdin=subprocess.DEVNULL, start_new_session=True)
            try:
                report = {"status": "passed", "stages": []}
                started = time.monotonic()
                stage = guest.run_stage(report, "timeout", [sys.executable, fixture, directory],
                                        directory, timeout=0.5)
                self.assertLess(time.monotonic() - started, 7)
                self.assertEqual(stage["status"], "failed")
                self.assertEqual(report["status"], "failed")
                self.assertIn("timeout", stage["reason"])
                self.assertNotIn("returncode", stage)
                captured = Path(stage["log"]).read_bytes()
                self.assertIn(b"grandchild output", captured)
                time.sleep(0.15)
                self.assertEqual(Path(stage["log"]).read_bytes(), captured)
                parent = int((directory / "parent.pid").read_text())
                self.assertIn(("group=" + str(parent)).encode(), captured)
                self.assertNotEqual(parent, os.getpgrp())
                with self.assertRaises(ChildProcessError):
                    os.waitpid(parent, os.WNOHANG)
                self.assertIsNone(unrelated.poll())
            finally:
                # Exact fixture PIDs also clean up a failing pre-fix run.
                for pidfile in directory.glob("*.pid"):
                    try:
                        os.kill(int(pidfile.read_text()), signal.SIGKILL)
                    except ProcessLookupError:
                        pass
                unrelated.kill()
                unrelated.wait(timeout=5)


class GuestIdentityContinuity(unittest.TestCase):
    def exercise(self, after):
        with tempfile.TemporaryDirectory() as directory:
            directory = Path(directory)
            source = directory / "probe.c"
            source.write_text("int main(void) { return 0; }\n")
            manifest = directory / "probes.json"
            manifest.write_text(json.dumps({"probes": {"fixture": {
                "sources": ["probe.c"], "success_marker": "PASS fixture",
                "result_contract": {"format": "line", "pattern": "PASS fixture"}}}}))
            before = {"status": "verified", "identity_sha256": "a" * 64}
            calls = []

            def verify(*args, **kwargs):
                calls.append("identity")
                if calls.count("identity") == 1:
                    return dict(before)
                if isinstance(after, Exception):
                    raise after
                return dict(after)

            def run_stage(report, name, command, output, timeout=120):
                calls.append(name)
                if name.startswith("compile-") or name == "link":
                    Path(command[command.index("-o") + 1]).write_bytes(b"original fixture")
                log = output / (name + ".log")
                log.write_text("PASS fixture\n" if name == "guest-run" else "")
                stage = {"stage": name, "command": command, "log": str(log),
                         "status": "passed", "returncode": 0}
                report["stages"].append(stage)
                return stage

            with mock.patch.object(guest, "ROOT", directory), \
                    mock.patch.object(guest, "SDK", directory), \
                    mock.patch.object(guest, "MANIFEST", manifest), \
                    mock.patch.object(guest.shutil, "which", side_effect=lambda name: "/bin/" + name), \
                    mock.patch.object(guest, "installed_library", return_value={"status": "resolved"}), \
                    mock.patch.object(guest, "record_artifact", return_value={"sha256": "unsigned"}), \
                    mock.patch.object(guest, "run_stage", side_effect=run_stage), \
                    mock.patch.object(guest.runtime_identity, "verify_identity", side_effect=verify):
                report = guest.build_probe("fixture", directory / "output", run=True,
                                           guest_root=directory / "guest",
                                           identity_path=directory / "identity.json")
            self.assertEqual(calls, ["compile-0", "link", "identity", "sign",
                                     "verify-signature", "guest-run", "identity"])
            self.assertEqual(report["runtime_identity"], before)
            self.assertEqual(report, json.loads((directory / "output/report.json").read_text()))
            return report

    def test_matching_identity_snapshots_allow_validated_result(self):
        report = self.exercise({"status": "verified", "identity_sha256": "a" * 64})
        self.assertEqual(report["status"], "passed")
        self.assertTrue(report["behavior_validated"])

    def test_independently_valid_replacement_identity_rejects_result(self):
        report = self.exercise({"status": "verified", "identity_sha256": "b" * 64})
        self.assertEqual(report["status"], "failed")
        self.assertEqual(report["guest_execution"], "failed")
        self.assertFalse(report["behavior_validated"])
        self.assertIn("Runtime identity changed", report["stages"][-1]["reason"])

    def test_failed_post_execution_identity_rejects_result(self):
        report = self.exercise(guest.runtime_identity.IdentityError("fixture changed"))
        self.assertEqual(report["status"], "failed")
        self.assertFalse(report["behavior_validated"])


if __name__ == "__main__":
    unittest.main()
