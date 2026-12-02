# SPDX-License-Identifier: GPL-3.0-or-later
"""Read-only graphics prerequisite observations, without starting a renderer.

Linux render nodes: https://docs.kernel.org/gpu/drm-uapi.html#render-nodes
Vulkan tool scope: https://github.com/KhronosGroup/Vulkan-Tools/blob/main/vulkaninfo/vulkaninfo.md
Device nodes, environment variables and tools do not establish a working API.
"""
from __future__ import annotations

import os
from pathlib import Path
import re
import shutil
import stat


def collect_graphics_environment(*, device_directory=Path("/dev/dri"), environment=None,
                                 search_path=None):
    environment = os.environ if environment is None else environment
    directory = Path(device_directory)
    nodes = []
    scan = "observed"
    try:
        candidates = sorted(directory.iterdir())
        for path in candidates:
            if not re.fullmatch(r"(?:card|renderD)[0-9]+", path.name):
                continue
            try:
                metadata = path.stat()
                if not stat.S_ISCHR(metadata.st_mode):
                    continue
                nodes.append({"path": str(path), "kind": "character-device",
                              "major": os.major(metadata.st_rdev),
                              "minor": os.minor(metadata.st_rdev),
                              "filesystem_readable": os.access(path, os.R_OK),
                              "filesystem_writable": os.access(path, os.W_OK)})
            except OSError as error:
                nodes.append({"path": str(path), "kind": "inspection-error", "errno": error.errno})
    except FileNotFoundError:
        scan = "directory-absent"
    except OSError as error:
        scan = "inspection-error"
        nodes.append({"errno": error.errno})
    return {
        "schema_version": 1, "kind": "graphics_environment",
        "scope": "host_prerequisite_observation", "rendering_executed": False,
        "guest_execution": "not_performed", "gpu_acceleration": "not_verified",
        "display_connection": "not_attempted",
        # Report presence only, without disclosing session addresses or paths.
        "session_hints": {name: bool(environment.get(name)) for name in
                          ("DISPLAY", "WAYLAND_DISPLAY", "XDG_RUNTIME_DIR")},
        "device_directory": {"path": str(directory), "scan": scan, "nodes": nodes},
        "tools": {name: shutil.which(name, path=search_path) for name in
                  ("vulkaninfo", "glxinfo", "eglinfo", "xdpyinfo", "Xvfb")},
        "limitations": [
            "No display connection, device open, Vulkan/OpenGL/Metal call or rendering workload is attempted.",
            "Filesystem access checks do not prove driver, device, container or API access.",
            "Absent display variables or device nodes do not rule out headless or software rendering.",
            "Tool presence does not establish its version, functionality, hardware acceleration or guest compatibility.",
        ],
    }
