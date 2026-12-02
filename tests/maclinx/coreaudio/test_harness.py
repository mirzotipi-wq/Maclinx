"""Exercise the actual inherited runners with isolated command doubles.

Only shell orchestration is under test. The commands cannot connect to a sound
server or launch a guest, and generated PCM is not CoreAudio execution evidence.
"""
from __future__ import annotations

import json
import math
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[3]
SCRIPTS = ROOT / "tests/coreaudio"

PACTL = r'''
import json, os, pathlib, sys
root = pathlib.Path(os.environ['FAKE_ROOT'])
args = sys.argv[1:]
with (root / 'pactl.jsonl').open('a') as stream:
    stream.write(json.dumps(args) + '\n')
if args[0] == 'load-module':
    counter = root / 'module-counter'
    value = int(counter.read_text()) + 1 if counter.exists() else 1
    counter.write_text(str(value))
    if str(value) == os.environ.get('FAKE_LOAD_FAIL_AT'):
        sys.exit(1)
    print(value)
elif args[0] == 'unload-module':
    if args[1] == os.environ.get('FAKE_UNLOAD_FAIL_ID'):
        sys.exit(1)
elif args[0] == 'get-default-sink':
    print('original-sink')
elif args[0] == 'get-default-source':
    print('original-source')
elif args[:2] == ['set-default-sink', 'darling-hal-48k'] and os.environ.get('FAKE_DEFAULT_FAIL'):
    sys.exit(1)
'''

DARLING = r'''
import os, pathlib, sys, time
if len(sys.argv) < 3 or sys.argv[1] != 'shell':
    sys.exit(9)
name = pathlib.Path(sys.argv[2]).name.removesuffix('_x86_64')
mode = os.environ.get('FAKE_GUEST_MODE', 'pass')
if name == 'test_hal_rate_follow':
    root = pathlib.Path(os.environ['FAKE_ROOT'])
    calls = root / 'guest-counter'
    needed = int(calls.read_text()) + 1 if calls.exists() else 1
    calls.write_text(str(needed))
    ready = root / 'capture-counter'
    deadline = time.monotonic() + 3
    while not ready.exists() or int(ready.read_text() or '0') < needed:
        if time.monotonic() > deadline:
            sys.exit(8)
        time.sleep(0.005)
    print('DEVICE_RATE 48000\nSTARTED')
    if mode != 'missing-drain':
        print('PLAYED')
if mode == 'empty':
    sys.exit(0)
if mode == 'skip':
    print('SKIP: synthetic unavailable prerequisite')
    sys.exit(0)
if mode == 'failure-record':
    print('FAIL: synthetic assertion')
print('PASS' if name == 'test_device_list_notifications' else name + ': OK')
sys.exit(17 if mode == 'nonzero' else 0)
'''

PAREC = r'''
import os, pathlib, signal, sys
root = pathlib.Path(os.environ['FAKE_ROOT'])
rate = next(arg.split('=', 1)[1] for arg in sys.argv if arg.startswith('--rate='))
sys.stdout.buffer.write((root / ('tone-' + rate + '.raw')).read_bytes())
sys.stdout.buffer.flush()
counter = root / 'capture-counter'
value = int(counter.read_text()) + 1 if counter.exists() else 1
temporary = root / 'capture-counter-next'
temporary.write_text(str(value))
temporary.replace(counter)
signal.alarm(10)  # Bound the command double even if its parent runner is interrupted.
while True:
    signal.pause()
'''


@unittest.skipUnless(shutil.which("bash") and shutil.which("flock") and shutil.which("timeout"),
                     "Shell harness regressions require bash, flock and timeout")
class HarnessTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="maclinx-audio-harness-")
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.bin = self.root / "bin"
        self.bin.mkdir()
        for name, source in (("pactl", PACTL), ("darling", DARLING), ("parec", PAREC),
                             ("sleep", "import time\ntime.sleep(0.01)\n")):
            path = self.bin / name
            path.write_text("#!" + sys.executable + "\n" + source)
            path.chmod(0o755)
        for directory in ("runtime", "tmp"):
            (self.root / directory).mkdir()
        self.env = dict(os.environ, PATH=str(self.bin) + os.pathsep + os.defpath,
                        XDG_RUNTIME_DIR=str(self.root / "runtime"), TMPDIR=str(self.root / "tmp"),
                        FAKE_ROOT=str(self.root), PULSE_SERVER="unix:/nonexistent-maclinx-test-server")
        for key in tuple(self.env):
            if key.startswith("FAKE_") and key != "FAKE_ROOT":
                del self.env[key]

    def run_script(self, name, *args, **environment):
        return subprocess.run(["bash", str(SCRIPTS / name), *map(str, args)],
                              env=dict(self.env, **environment), capture_output=True,
                              text=True, timeout=15)

    def runner(self, mode, test="test_device_uid", **environment):
        return self.run_script("run-hal-tests.sh", self.bin, "x86_64", test,
                               FAKE_GUEST_MODE=mode, **environment)

    def calls(self):
        path = self.root / "pactl.jsonl"
        return [json.loads(line) for line in path.read_text().splitlines()] if path.exists() else []

    def test_empty_zero_exit_is_rejected(self):
        result = self.runner("empty")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("without required completion marker", result.stdout)

    def test_failure_record_overrides_success_marker(self):
        result = self.runner("failure-record")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("0 passed, 0 skipped, 1 failed", result.stdout)

    def test_valid_completion_passes_and_defaults_are_restored(self):
        result = self.runner("pass")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("1 passed, 0 skipped, 0 failed", result.stdout)
        self.assertIn(["set-default-sink", "original-sink"], self.calls())
        self.assertIn(["set-default-source", "original-source"], self.calls())

    def test_skip_is_not_a_pass(self):
        result = self.runner("skip", "test_device_list_notifications")
        self.assertEqual(result.returncode, 77, result.stdout + result.stderr)
        self.assertIn("0 passed, 1 skipped, 0 failed", result.stdout)

    def test_plain_pass_marker_is_supported(self):
        result = self.runner("pass", "test_device_list_notifications")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_nonzero_exit_overrides_success_marker(self):
        self.assertEqual(self.runner("nonzero").returncode, 1)

    def test_failed_default_change_fails_and_cleans_owned_fixture(self):
        result = self.runner("pass", FAKE_DEFAULT_FAIL="1")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(sum(call[0] == "unload-module" for call in self.calls()), 7)
        self.assertIn(["set-default-sink", "original-sink"], self.calls())

    def test_foreign_owner_and_runner_cannot_unload_active_fixture(self):
        setup = self.run_script("fixture-hal.sh", "up", "owner-a")
        self.assertEqual(setup.returncode, 0, setup.stderr)
        foreign = self.run_script("fixture-hal.sh", "down", "owner-b")
        self.assertNotEqual(foreign.returncode, 0)
        self.assertEqual(self.runner("pass").returncode, 1)
        self.assertFalse(any(call[0] == "unload-module" for call in self.calls()))
        owner = self.root / "runtime/darling-hal-fixture.modules.owner"
        self.assertEqual(owner.read_text().strip(), "owner-a")
        self.assertEqual(self.run_script("fixture-hal.sh", "down", "owner-a").returncode, 0)

    def test_partial_setup_rolls_back_only_loaded_modules(self):
        result = self.run_script("fixture-hal.sh", "up", "owner-a", FAKE_LOAD_FAIL_AT="3")
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual([call for call in self.calls() if call[0] == "unload-module"],
                         [["unload-module", "1"], ["unload-module", "2"]])
        self.assertFalse((self.root / "runtime/darling-hal-fixture.modules.owner").exists())

    def test_cleanup_keeps_only_failed_module_ids(self):
        self.assertEqual(self.run_script("fixture-hal.sh", "up", "owner-a").returncode, 0)
        result = self.run_script("fixture-hal.sh", "down", "owner-a", FAKE_UNLOAD_FAIL_ID="2")
        self.assertEqual(result.returncode, 1)
        self.assertEqual((self.root / "runtime/darling-hal-fixture.modules").read_text(), "2\n")
        self.assertEqual(self.run_script("fixture-hal.sh", "down", "owner-a").returncode, 0)

    def rate_follow(self, mode):
        for rate in (48000, 44100, 32000):
            samples = [round(16000 * math.sin(2 * math.pi * 1000 * index / rate))
                       for index in range(2 * rate)]
            (self.root / ("tone-" + str(rate) + ".raw")).write_bytes(
                struct.pack("<" + "h" * len(samples), *samples))
        return self.run_script("test_hal_rate_follow.sh", self.bin, "x86_64", FAKE_GUEST_MODE=mode)

    def test_rate_follow_rejects_failed_guest_with_valid_capture(self):
        result = self.rate_follow("nonzero")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("guest exit 17", result.stdout)

    def test_rate_follow_requires_drain_marker(self):
        result = self.rate_follow("missing-drain")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("missing drain result", result.stdout)

    def test_rate_follow_accepts_completed_guest_and_valid_capture(self):
        result = self.rate_follow("pass")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(result.stdout.count("PASS: monitor tone"), 9)


if __name__ == "__main__":
    unittest.main()
