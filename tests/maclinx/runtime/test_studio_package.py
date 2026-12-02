"""Packaging regressions using a newly compiled, SDK-free original Mach-O.

The build stage is mocked, never framework linking or guest execution. Wrapper
tests inject true/false tools; the optional real-signature test requires the
actual signer/checker through PATH or MACLINX_ADHOC_SIGN[_CHECK].
"""
import contextlib
import hashlib
import importlib.util
import io
import json
import os
from pathlib import Path
import plistlib
import shutil
import subprocess
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[3]
SPEC = importlib.util.spec_from_file_location("maclinx_studio_package", ROOT / "tools/compatibility/studio.py")
studio = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(studio)
FIXTURE_SPEC = importlib.util.spec_from_file_location(
    "maclinx_studio_fixtures", ROOT / "tools/compatibility/build_macho_fixtures.py")
fixtures = importlib.util.module_from_spec(FIXTURE_SPEC)
FIXTURE_SPEC.loader.exec_module(fixtures)


class StudioPackaging(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tools = fixtures.find_tools()
        clang, linker = tools["clang"], tools["linker"]
        if not clang or not linker:
            raise unittest.SkipTest("Original Mach-O package fixture needs clang and ld64.lld")
        cls.fixture_dir = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.fixture_dir.cleanup)
        base = Path(cls.fixture_dir.name)
        source, obj, cls.fixture = base / "original.c", base / "original.o", base / "original"
        source.write_text("int main(void) { return 0; }\n")
        commands = [
            [clang, "-target", "x86_64-apple-macos11.0", "-ffreestanding", "-nostdinc",
             "-fno-stack-protector", "-c", str(source), "-o", str(obj)],
            [linker, "-arch", "x86_64", "-platform_version", "macos", "11.0", "11.0",
             "-Z", "-undefined", "error", "-no_adhoc_codesign", "-e", "_main", str(obj), "-o", str(cls.fixture)],
        ]
        for command in commands:
            result = subprocess.run(command, stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=30)
            if result.returncode:
                raise AssertionError(result.stderr)
        cls.original = cls.fixture.read_bytes()

    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.output = Path(temporary.name)
        self.bundle = self.output / "MaclinxStudioReference.app"
        self.good, self.bad = shutil.which("true"), shutil.which("false")
        if not self.good or not self.bad:
            self.skipTest("Wrapper regressions require POSIX true and false")
        build = patch.object(studio.guest, "build_probe", side_effect=self.fixture_build)
        build.start()
        self.addCleanup(build.stop)

    def fixture_build(self, name, output, **options):
        output.mkdir(parents=True, exist_ok=True)
        (output / "studio").write_bytes(self.original)
        return {"schema_version": 1, "status": "passed", "stages": [], "artifacts": [],
                "guest_execution": "not_performed", "behavior_validated": False}

    def previous_bundle(self):
        marker = self.bundle / "Contents/Resources/old-unrelated-resource.txt"
        marker.parent.mkdir(parents=True)
        marker.write_text("previous package")
        return marker

    def package(self, signer=None, checker=None):
        report = studio.package(self.output, self.output / "unused-guest",
                                signer=signer or self.good, signature_checker=checker or self.good)
        self.assertEqual(json.loads((self.output / "studio-report.json").read_text()), report)
        self.assertEqual(report["guest_execution"], "not_performed")
        self.assertFalse(report["behavior_validated"])
        return report

    def test_fresh_package_removes_stale_payload_and_matches_report(self):
        stale = self.previous_bundle()
        # Formerly this directory caused an uncaught Info.plist write error.
        (self.bundle / "Contents/Info.plist").mkdir()
        report = self.package()
        self.assertEqual(report["status"], "passed")
        self.assertFalse(stale.exists())
        info = plistlib.loads((self.bundle / "Contents/Info.plist").read_bytes())
        self.assertEqual(info, report["bundle"]["info_plist"])
        binary = Path(report["bundle"]["executable"])
        digest = hashlib.sha256(binary.read_bytes()).hexdigest()
        self.assertEqual(digest, report["bundle"]["executable_sha256"])
        self.assertEqual(digest, report["artifacts"][-1]["sha256"])
        self.assertTrue((self.bundle / "Contents/Resources/COPYING").is_file())

    def test_failed_signer_preserves_previous_bundle(self):
        previous = self.previous_bundle()
        report = self.package(signer=self.bad)
        self.assertEqual(report["status"], "failed")
        self.assertNotIn("bundle", report)
        self.assertEqual(previous.read_text(), "previous package")
        self.assertFalse(any(s["stage"] == "verify-bundle-signature" for s in report["stages"]))

    def test_failed_checker_prevents_publication_after_zero_exit_signer(self):
        previous = self.previous_bundle()
        report = self.package(checker=self.bad)
        self.assertEqual(report["status"], "failed")
        stages = {stage["stage"]: stage["status"] for stage in report["stages"]}
        self.assertEqual(stages["sign-bundle-executable"], "passed")
        self.assertEqual(stages["verify-bundle-signature"], "failed")
        self.assertNotIn("bundle", report)
        self.assertEqual(previous.read_text(), "previous package")

    def test_packaging_io_failure_is_structured(self):
        previous = self.previous_bundle()
        with patch.object(studio.shutil, "copy2", side_effect=OSError("synthetic copy failure")):
            report = self.package()
        self.assertEqual(report["status"], "failed")
        self.assertNotIn("bundle", report)
        self.assertTrue(any(s["status"] == "failed" and "synthetic copy failure" in s.get("reason", "")
                            for s in report["stages"]))
        self.assertEqual(previous.read_text(), "previous package")

    def test_missing_checker_cli_returns_blocked_json(self):
        captured = io.StringIO()
        with contextlib.redirect_stdout(captured):
            code = studio.main(["--build-dir", str(self.output), "--signer", self.good,
                                "--signature-checker", str(self.output / "absent-checker")])
        self.assertEqual(code, 2)
        report = json.loads(captured.getvalue())
        self.assertEqual(report["status"], "blocked")
        self.assertEqual(json.loads((self.output / "studio-report.json").read_text()), report)
        self.assertFalse(self.bundle.exists())

    def test_real_checker_rejects_unsigned_and_accepts_actual_signature(self):
        signer = shutil.which(os.environ.get("MACLINX_ADHOC_SIGN", "adhoc-sign"))
        checker = shutil.which(os.environ.get("MACLINX_ADHOC_SIGN_CHECK", "adhoc-sign-check"))
        if not signer or not checker:
            self.skipTest("Real signature verification needs adhoc-sign and adhoc-sign-check via PATH or MACLINX_ADHOC_SIGN[_CHECK]")
        unsigned = subprocess.run([checker, str(self.fixture)], capture_output=True, text=True, timeout=30)
        self.assertNotEqual(unsigned.returncode, 0, unsigned.stdout)
        report = self.package(signer=signer, checker=checker)
        self.assertEqual(report["status"], "passed", report)
        binary = Path(report["bundle"]["executable"])
        self.assertNotEqual(binary.read_bytes(), self.original)
        verified = subprocess.run([checker, str(binary)], capture_output=True, text=True, timeout=30)
        self.assertEqual(verified.returncode, 0, verified.stderr)


if __name__ == "__main__":
    unittest.main()
