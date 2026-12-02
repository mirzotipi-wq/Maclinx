"""Availability observations must not become graphics execution claims."""
import importlib.util
from pathlib import Path
import tempfile
import unittest

MODULE = Path(__file__).resolve().parents[3] / "tools/compatibility/diagnostics/graphics.py"
SPEC = importlib.util.spec_from_file_location("maclinx_graphics_environment", MODULE)
graphics = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(graphics)
collect_graphics_environment = graphics.collect_graphics_environment


class GraphicsEnvironment(unittest.TestCase):
    def test_headless_observation_is_not_rendering_success(self):
        with tempfile.TemporaryDirectory() as directory:
            report = collect_graphics_environment(device_directory=Path(directory) / "absent",
                                                  environment={}, search_path=directory)
            self.assertEqual(report["device_directory"]["scan"], "directory-absent")
            self.assertFalse(report["rendering_executed"])
            self.assertEqual(report["gpu_acceleration"], "not_verified")
            self.assertTrue(all(value is None for value in report["tools"].values()))

    def test_regular_files_do_not_count_as_device_nodes(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "renderD128").write_text("not a character device")
            (root / "card0").mkdir()
            report = collect_graphics_environment(device_directory=root, environment={}, search_path=directory)
            self.assertEqual(report["device_directory"]["nodes"], [])
            self.assertEqual(report["device_directory"]["scan"], "observed")

    def test_session_hints_do_not_disclose_values_or_assert_connection(self):
        with tempfile.TemporaryDirectory() as directory:
            report = collect_graphics_environment(device_directory=directory, search_path=directory,
                environment={"DISPLAY": "private-host:7", "WAYLAND_DISPLAY": "", "XDG_RUNTIME_DIR": "/private/session"})
            self.assertEqual(report["session_hints"], {"DISPLAY": True, "WAYLAND_DISPLAY": False, "XDG_RUNTIME_DIR": True})
            self.assertNotIn("private-host", str(report))
            self.assertNotIn("/private/session", str(report))
            self.assertEqual(report["display_connection"], "not_attempted")

    def test_discovered_tool_is_not_executed(self):
        with tempfile.TemporaryDirectory() as directory:
            tool = Path(directory) / "vulkaninfo"
            marker = Path(directory) / "unexpected-execution"
            tool.write_text("#!/bin/sh\ntouch '" + str(marker) + "'\n")
            tool.chmod(0o755)
            report = collect_graphics_environment(device_directory=directory, environment={}, search_path=directory)
            self.assertEqual(report["tools"]["vulkaninfo"], str(tool))
            self.assertFalse(marker.exists())
            self.assertEqual(report["gpu_acceleration"], "not_verified")


if __name__ == "__main__":
    unittest.main()
