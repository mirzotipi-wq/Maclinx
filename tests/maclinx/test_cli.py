import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]
CLI = ROOT / "tools/compatibility/compat.py"


class CommandLineTests(unittest.TestCase):
    def run_cli(self, *args):
        return subprocess.run([sys.executable, str(CLI), *map(str, args)],
                              text=True, capture_output=True, timeout=20)

    def test_default_inventory_and_priorities(self):
        result = self.run_cli("inventory")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertGreater(len(json.loads(result.stdout)["capabilities"]), 20)
        ranked = self.run_cli("inventory", "--rank")
        self.assertEqual(ranked.returncode, 0, ranked.stderr)
        rows = json.loads(ranked.stdout)["priorities"]
        self.assertEqual(rows, sorted(rows, key=lambda row: (-row["score"], row["id"])))

    def test_missing_file_returns_structured_error(self):
        with tempfile.TemporaryDirectory() as directory:
            result = self.run_cli("events", Path(directory) / "absent.log")
        self.assertEqual(result.returncode, 2)
        self.assertEqual(json.loads(result.stderr)["kind"], "diagnostic_error")
        self.assertEqual(result.stdout, "")

    def test_event_report_and_comparison(self):
        with tempfile.TemporaryDirectory() as directory:
            directory = Path(directory)
            source, report = directory / "input.log", directory / "report.json"
            source.write_text("dyld: Symbol not found: _original_test_symbol\n")
            result = self.run_cli("--output", report, "events", source)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(result.stdout, "")
            comparison = self.run_cli("compare", "events", report, report)
            self.assertEqual(comparison.returncode, 0, comparison.stderr)
            self.assertEqual(len(json.loads(comparison.stdout)["persistent"]), 1)

    def test_callback_requested_size_cannot_fill_missing_measurements(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "callbacks.json"
            path.write_text(json.dumps({"timestamps_ns": [0, 2000000, 4000000],
                                        "requested_buffer_frames": 32}))
            result = self.run_cli("callbacks", path)
            self.assertEqual(result.returncode, 0, result.stderr)
            report = json.loads(result.stdout)
            self.assertIn("requested", json.dumps(report))
            path.write_text('{"timestamps_ns": [], "invented": true}')
            self.assertEqual(self.run_cli("callbacks", path).returncode, 2)


if __name__ == "__main__":
    unittest.main()
