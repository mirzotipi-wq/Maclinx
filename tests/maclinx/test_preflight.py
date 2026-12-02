"""Availability classification using isolated files, tools and Git metadata."""

import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO))
from tools.compatibility import preflight


@unittest.skipUnless(shutil.which("git"), "Git is required for isolated metadata fixtures")
class PreflightClassification(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.repo = self.root / "source"
        self.guest = self.root / "guest"
        self.bin = self.root / "bin"
        self.repo.mkdir()
        self.guest.mkdir()
        self.bin.mkdir()
        self.git = shutil.which("git")
        self.git_command(self.repo, "init", "-q")
        for header in preflight.SDK_HEADERS:
            self.file(self.repo / preflight.SOURCE_SDK / "usr/include" / header)
        for path in preflight.GUEST_PATHS:
            self.file(self.guest / path.lstrip("/"))
        for name in preflight.DEFAULT_TOOLS:
            if name == "git":
                (self.bin / name).symlink_to(self.git)
            else:
                self.executable(name, "import sys\nsys.exit(0)\n")
        self.executable("pkg-config", "import sys\nsys.exit(0 if sys.argv[1:] == ['--exists', 'present-audio'] else 1)\n")
        self.options = {"guest_root": self.guest, "search_path": str(self.bin),
                        "required_submodules": (), "pkg_modules": (("present-audio", "audio", True),)}
        self.platform = mock.patch.object(preflight.platform, "system", return_value="Linux")
        self.platform.start()
        self.addCleanup(self.platform.stop)
        self.arch = mock.patch.object(preflight.platform, "machine", return_value="x86_64")
        self.arch.start()
        self.addCleanup(self.arch.stop)

    def git_command(self, cwd, *arguments):
        environment = os.environ.copy()
        environment.update(GIT_CONFIG_GLOBAL=os.devnull, GIT_CONFIG_NOSYSTEM="1")
        return subprocess.run([self.git, "-C", str(cwd), "-c", "user.name=Original fixture",
                               "-c", "user.email=fixture@example.invalid", *arguments],
                              check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                              text=True, env=environment).stdout.strip()

    def file(self, path, text="original availability fixture\n"):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")

    def executable(self, name, code):
        path = self.bin / name
        path.write_text("#!" + sys.executable + "\n" + code, encoding="utf-8")
        path.chmod(0o755)

    def collect(self, **options):
        return preflight.collect_preflight(self.repo, **{**self.options, **options})

    @staticmethod
    def check(report, identifier):
        return next(row for row in report["checks"] if row["id"] == identifier)

    def test_available_prerequisites_do_not_claim_runtime_validation(self):
        report = self.collect()
        self.assertEqual(report["status"], "PASS")
        self.assertFalse(report["runtime_executed"])
        self.assertEqual(report["scope"], "selected_prerequisite_availability")
        self.assertEqual(report["guest_root"]["selection"], "explicit")
        self.assertEqual(report["required_blockers"], [])
        json.dumps(report, allow_nan=False)

    def test_nonexecutable_tool_and_missing_sdk_are_independent_blockers(self):
        (self.bin / "clang").chmod(0o644)
        (self.repo / preflight.SOURCE_SDK / "usr/include/mach/mach.h").unlink()
        report = self.collect()
        self.assertEqual(report["status"], "BLOCKED")
        self.assertIn("tool:clang", report["required_blockers"])
        self.assertIn("sdk:mach/mach.h", report["required_blockers"])
        self.assertEqual(self.check(report, "guest:/usr/lib/dyld")["status"], "PASS")

    def test_guest_absolute_links_resolve_inside_selected_root(self):
        path = self.guest / "usr/lib/libSystem.B.dylib"
        path.unlink()
        path.symlink_to("/fixtures/system.dylib")
        self.file(self.guest / "fixtures/system.dylib")
        report = self.collect()
        self.assertEqual(self.check(report, "guest:/usr/lib/libSystem.B.dylib")["status"], "PASS")
        path.unlink()
        outside = self.root / "host-only.dylib"
        self.file(outside)
        path.symlink_to(outside)
        report = self.collect()
        self.assertEqual(self.check(report, "guest:/usr/lib/libSystem.B.dylib")["status"], "BLOCKED")

    def test_default_guest_root_is_labeled_as_assumption(self):
        with mock.patch.object(preflight, "DEFAULT_GUEST_ROOT", self.guest):
            report = self.collect(guest_root=None)
        self.assertEqual(report["guest_root"]["selection"], "assumed_default")
        self.assertEqual(report["guest_root"]["path"], str(self.guest))

    def test_optional_missing_package_does_not_hide_required_failure(self):
        report = self.collect(pkg_modules=(("present-audio", "audio", True), ("missing-display", "display", False)))
        self.assertEqual(report["status"], "PASS")
        self.assertEqual(self.check(report, "pkg:missing-display")["status"], "BLOCKED")
        report = self.collect(pkg_modules=(("missing-display", "display", True),))
        self.assertEqual(report["status"], "BLOCKED")
        self.assertIn("pkg:missing-display", report["required_blockers"])

    def test_git_pins_distinguish_uninitialized_matches_and_mismatch(self):
        child = self.repo / "modules/ready"
        child.mkdir(parents=True)
        self.git_command(child, "init", "-q")
        self.file(child / "fixture.txt", "first original revision\n")
        self.git_command(child, "add", "fixture.txt")
        self.git_command(child, "commit", "-qm", "original fixture revision")
        pin = self.git_command(child, "rev-parse", "HEAD")
        self.git_command(self.repo, "update-index", "--add", "--cacheinfo", "160000," + pin + ",modules/ready")
        self.git_command(self.repo, "update-index", "--add", "--cacheinfo", "160000," + "a" * 40 + ",modules/empty")
        report = self.collect(required_submodules=("modules/ready", "modules/empty"))
        entries = {row["path"]: row for row in report["submodules"]}
        self.assertEqual(entries["modules/ready"]["state"], "initialized_at_pin")
        self.assertEqual(entries["modules/ready"]["expected_pin"], pin)
        self.assertEqual(entries["modules/ready"]["observed_revision"], pin)
        self.assertEqual(entries["modules/empty"]["state"], "uninitialized")
        self.assertEqual(entries["modules/empty"]["expected_pin"], "a" * 40)
        self.assertIn("submodule:modules/empty", report["required_blockers"])
        self.file(child / "fixture.txt", "second original revision\n")
        self.git_command(child, "commit", "-qam", "changed fixture revision")
        changed = self.git_command(child, "rev-parse", "HEAD")
        report = self.collect(required_submodules=("modules/ready",))
        entry = next(row for row in report["submodules"] if row["path"] == "modules/ready")
        self.assertEqual(entry["state"], "revision_mismatch")
        self.assertEqual(entry["expected_pin"], pin)
        self.assertEqual(entry["observed_revision"], changed)
        self.assertIn("submodule:modules/ready", report["required_blockers"])

    def test_nested_directory_cannot_borrow_parent_git_metadata(self):
        nested = self.repo / "nested"
        nested.mkdir()
        report = preflight.collect_preflight(nested, **self.options)
        row = self.check(report, "source:gitlinks")
        self.assertEqual(row["status"], "BLOCKED")
        self.assertEqual(row["reason"], "repository_root_mismatch")

    def test_timed_out_tool_is_blocked_and_output_is_not_disclosed(self):
        self.executable("pkg-config", "import time\nprint('SECRET_FIXTURE_DO_NOT_REPORT', flush=True)\ntime.sleep(1)\n")
        report = self.collect(command_timeout=0.05)
        self.assertEqual(self.check(report, "pkg:present-audio")["reason"], "command_timeout")
        self.assertEqual(report["status"], "BLOCKED")
        self.assertNotIn("SECRET_FIXTURE_DO_NOT_REPORT", json.dumps(report))

    def test_unsupported_host_and_invalid_inputs(self):
        with mock.patch.object(preflight.platform, "system", return_value="Darwin"):
            self.assertIn("host:linux", self.collect()["required_blockers"])
        with mock.patch.object(preflight.platform, "machine", return_value="unknown-cpu"):
            self.assertIn("host:architecture", self.collect()["required_blockers"])
        for options in ({"command_timeout": float("nan")}, {"command_timeout": 0},
                        {"command_timeout": True}, {"required_submodules": ["../outside"]},
                        {"tool_names": ["clang;exit"]}, {"pkg_modules": [("--help", "audio", 1)]}):
            with self.subTest(options=options):
                with self.assertRaises(ValueError):
                    self.collect(**options)


if __name__ == "__main__":
    unittest.main()
