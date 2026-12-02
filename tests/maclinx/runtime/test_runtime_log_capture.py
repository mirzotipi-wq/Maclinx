"""Execute the CI shell's log capture and lifecycle with an owned host fixture."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[3]
SCRIPT = ROOT / "tools/compatibility/runtime_ci.sh"


class RuntimeLogCapture(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.base = Path(self.temporary.name)
        self.work = self.base / "owned"
        self.prefix = self.work / "prefix"
        self.evidence = self.work / "evidence"
        self.install = self.base / "installation"
        self.bin = self.base / "bin"
        for path in (self.prefix, self.evidence, self.install / "bin", self.bin):
            path.mkdir(parents=True)
        (self.work / "owner").write_text("original-fixture-owner\n")
        (self.install / ".maclinx-ci-owner").write_text("original-fixture-owner\n")
        self.executable(self.bin / "python3", r'''#!/usr/bin/env bash
set -eu
while [[ $1 != --probe ]]; do shift; done
probe=$2
printf '%s\n' "$probe" > "$work/current"
printf 'probe:%s\n' "$probe" >> "$work/events"
for tree in private/var/log var/log; do
    mkdir -p -- "$DPREFIX/$tree"
    printf '%s:%s\n' "$probe" "$tree" > "$DPREFIX/$tree/state.log"
done
printf '{}\n'
exit "${FIXTURE_PROBE_STATUS:-0}"
''')
        self.launcher = self.install / "bin/darling"
        self.executable(self.launcher, r'''#!/usr/bin/env bash
set -eu
[[ $1 == shutdown ]]
printf 'shutdown\n' >> "$work/events"
for tree in private/var/log var/log; do
    if [[ -d $DPREFIX/$tree ]]; then
        printf 'after-shutdown\n' > "$DPREFIX/$tree/state.log"
    fi
done
exit "${FIXTURE_SHUTDOWN_STATUS:-0}"
''')
        source = SCRIPT.read_text()
        self.functions = next(line for line in source.splitlines() if line.startswith("fail() {")) + "\n"
        self.functions += source[source.index("check_owner() {"):
                                 source.index("if [[ $phase == prepare ]]; then")]
        self.phases = 'case "$phase" in\n' + source.split('case "$phase" in\n', 1)[1]

    def executable(self, path, contents):
        path.write_text(contents)
        path.chmod(0o755)

    def run_shell(self, phase=None, extra="", **overrides):
        environment = {**os.environ, "PATH": f"{self.bin}:{os.environ['PATH']}",
                       "work": str(self.work), "DPREFIX": str(self.prefix),
                       "evidence": str(self.evidence), "install": str(self.install),
                       "build": str(self.work / "build"), "repo": str(ROOT),
                       "identity": str(self.evidence / "identity.json"),
                       "launcher": str(self.launcher), "owner": "original-fixture-owner",
                       "phase": phase or "capture", **overrides}
        # Only replace privileged command execution; all production functions,
        # copies, status handling and phase ordering execute unchanged.
        script = "set -euo pipefail\nsudo() { [[ $1 == -n ]]; shift; command \"$@\"; }\n"
        script += self.functions + extra + "\n"
        script += self.phases if phase else 'capture_guest_logs "$evidence"\n'
        return subprocess.run(["bash", "-c", script], env=environment,
                              capture_output=True, text=True, timeout=15)

    def populate(self):
        for tree in ("private/var/log", "var/log"):
            path = self.prefix / tree
            path.mkdir(parents=True, exist_ok=True)
            (path / "state.log").write_text(tree + "\n")

    def test_both_trees_are_copied_before_each_shutdown_and_next_probe(self):
        result = self.run_shell("probe")
        self.assertEqual(result.returncode, 0, result.stderr)
        probes = ("runtime-mach", "runtime-dispatch", "runtime-objc-core", "corefoundation")
        for probe in probes:
            for tree in ("private/var/log", "var/log"):
                capture = self.evidence / probe / ("guest-logs-" + tree.replace("/", "-"))
                self.assertEqual((capture / "state.log").read_text(), f"{probe}:{tree}\n")
        self.assertEqual((self.work / "events").read_text().splitlines(),
                         [event for probe in probes for event in ("probe:" + probe, "shutdown")])

    def test_failed_and_blocked_probes_remain_failures_with_all_evidence(self):
        for status in (1, 2):
            with self.subTest(status=status):
                result = self.run_shell("probe", FIXTURE_PROBE_STATUS=str(status))
                self.assertEqual(result.returncode, 1)
                self.assertEqual(len(list(self.evidence.glob("*/guest-logs-var-log/state.log"))), 4)
                # A fresh invocation must use fresh per-probe directories.
                for directory in self.evidence.iterdir():
                    if directory.is_dir():
                        shutil.rmtree(directory)

    def test_cleanup_captures_before_shutdown_and_removal(self):
        self.populate()
        (self.work / "guest-attempted").touch()
        result = self.run_shell("cleanup")
        self.assertEqual(result.returncode, 0, result.stderr)
        for tree in ("private/var/log", "var/log"):
            path = self.evidence / ("guest-logs-" + tree.replace("/", "-")) / "state.log"
            self.assertEqual(path.read_text(), tree + "\n")
        self.assertFalse(self.prefix.exists())
        self.assertFalse(self.install.exists())

    def test_shutdown_error_retains_prefix_and_captured_logs(self):
        self.populate()
        (self.work / "guest-attempted").touch()
        result = self.run_shell("cleanup", FIXTURE_SHUTDOWN_STATUS="9")
        self.assertNotEqual(result.returncode, 0)
        self.assertTrue(self.prefix.exists())
        self.assertTrue(self.install.exists())
        self.assertEqual((self.evidence / "guest-logs-var-log/state.log").read_text(), "var/log\n")

    def test_symlinked_source_components_cannot_read_another_prefix(self):
        outside = self.base / "foreign"
        (outside / "var/log").mkdir(parents=True)
        (outside / "log").mkdir()
        for path in (outside, outside / "var/log", outside / "log"):
            (path / "secret.log").write_text("foreign-prefix-content\n")
        for relative in ("private", "private/var", "private/var/log", "var", "var/log"):
            with self.subTest(relative=relative):
                path = self.prefix / relative
                path.parent.mkdir(parents=True, exist_ok=True)
                path.symlink_to(outside, target_is_directory=True)
                result = self.run_shell()
                self.assertNotEqual(result.returncode, 0)
                self.assertFalse(list(self.evidence.rglob("secret.log")))
                path.unlink()

    def test_prefix_symlink_and_wrong_owner_are_refused(self):
        self.prefix.rmdir()
        self.prefix.symlink_to(self.base, target_is_directory=True)
        self.assertNotEqual(self.run_shell().returncode, 0)
        self.prefix.unlink()
        self.prefix.mkdir()
        self.populate()
        (self.work / "owner").write_text("another-run\n")
        self.assertNotEqual(self.run_shell().returncode, 0)
        self.assertFalse(list(self.evidence.iterdir()))

    def test_copy_error_fails_and_retains_cleanup_state(self):
        self.populate()
        result = self.run_shell("cleanup", extra="cp() { return 29; }")
        self.assertNotEqual(result.returncode, 0)
        self.assertTrue(self.prefix.exists())
        self.assertTrue(self.install.exists())

    def test_capture_or_shutdown_error_prevents_another_probe(self):
        for capture_error in (True, False):
            with self.subTest(capture_error=capture_error):
                result = self.run_shell("probe", extra="cp() { return 29; }" if capture_error else "",
                                        FIXTURE_SHUTDOWN_STATUS="0" if capture_error else "9")
                self.assertEqual(result.returncode, 1)
                self.assertEqual((self.work / "events").read_text().splitlines(),
                                 ["probe:runtime-mach", "shutdown"])
                self.assertTrue(self.prefix.exists())
                self.assertTrue(self.install.exists())
                (self.work / "events").unlink()
                shutil.rmtree(self.evidence / "runtime-mach")

    def test_missing_logs_are_allowed_and_internal_links_are_not_dereferenced(self):
        self.assertEqual(self.run_shell().returncode, 0)
        self.populate()
        outside = self.base / "foreign.log"
        outside.write_text("foreign-prefix-content\n")
        (self.prefix / "var/log/link.log").symlink_to(outside)
        self.assertEqual(self.run_shell().returncode, 0)
        copied = self.evidence / "guest-logs-var-log/link.log"
        self.assertTrue(copied.is_symlink())
        self.assertEqual(os.readlink(copied), str(outside))


if __name__ == "__main__":
    unittest.main()
