#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Read-only availability checks before building or running original guest tests.

PASS means only that the selected prerequisites were found. No program is run
inside Darling, and file presence never establishes ABI, link or API correctness.
Submodule inspection reads Git metadata only, including for excluded components;
this module neither initializes submodules nor reads their implementation files.
Git's public index format: https://git-scm.com/docs/git-ls-files
pkg-config's availability contract: https://www.freedesktop.org/wiki/Software/pkg-config/
"""

from __future__ import annotations

import argparse
import json
import math
import os
from pathlib import Path, PurePosixPath
import platform
import re
import shutil
import subprocess
import sys

if __package__:
    from .diagnostics.macho import MachOError, resolve_dependency
else:
    from diagnostics.macho import MachOError, resolve_dependency


REPO_ROOT = Path(__file__).resolve().parents[2]
DEFAULT_GUEST_ROOT = Path("/usr/local/libexec/darling")
DEFAULT_TOOLS = ("git", "clang", "cmake", "make", "pkg-config", "darling")
SOURCE_SDK = "Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk"
SDK_HEADERS = ("stdio.h", "pthread.h", "mach/mach.h", "mach/mach_port.h", "dispatch/dispatch.h")
GUEST_PATHS = ("/usr/lib/dyld", "/usr/lib/libSystem.B.dylib",
               "/usr/lib/system/libdispatch.dylib", "/usr/lib/system/libsystem_pthread.dylib")
RUNTIME_SUBMODULES = tuple("src/external/" + name for name in (
    "AvailabilityVersions", "architecture", "darlingserver", "dyld", "libc", "libclosure",
    "libdispatch", "libmalloc", "libplatform", "libpthread", "libsystem", "xnu"))

# Selected development metadata, not the complete top-level build dependency set.
# Required baseline: CoreAudio/CMakeLists.txt and cocotron AppKit/Onyx2D CMakeLists.
# Optional backends are reported without making them a baseline requirement.
PKG_MODULES = (
    ("libpulse", "audio", True), ("libavcodec", "audio", True),
    ("libavformat", "audio", True), ("libavutil", "audio", True),
    ("libswresample", "audio", True), ("libswscale", "audio", True),
    ("x11", "display", True), ("xext", "display", True),
    ("xrandr", "display", True), ("xcursor", "display", True),
    ("xfixes", "display", True), ("cairo", "display", True),
    ("fontconfig", "display", True), ("freetype2", "display", True),
    ("dbus-1", "display", True), ("libpipewire-0.3", "audio", False),
    ("wayland-client", "display", False), ("wayland-cursor", "display", False),
    ("wayland-egl", "display", False), ("xkbcommon", "display", False),
)
_REVISION = re.compile(r"[0-9a-f]{40}(?:[0-9a-f]{24})?\Z")


def _command(arguments, timeout, search_path):
    environment = os.environ.copy()
    if search_path is not None:
        environment["PATH"] = search_path
    environment["GIT_TERMINAL_PROMPT"] = "0"
    try:
        result = subprocess.run(arguments, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                stderr=subprocess.DEVNULL, encoding="utf-8", errors="replace",
                                timeout=timeout, env=environment, check=False)
    except subprocess.TimeoutExpired:
        return None, "command_timeout", None
    except OSError as error:
        return None, "command_unavailable", error.errno
    if result.returncode:
        return None, "command_failed", result.returncode
    return result.stdout, None, 0


def _submodules(repo, git, timeout, search_path, required):
    if git is None:
        return [], {"status": "BLOCKED", "reason": "git_unavailable"}
    root, error, code = _command([git, "-C", str(repo), "rev-parse", "--show-toplevel"], timeout, search_path)
    if error:
        return [], {"status": "BLOCKED", "reason": error, "code": code}
    if Path(root.rstrip("\n")).resolve() != repo:
        return [], {"status": "BLOCKED", "reason": "repository_root_mismatch"}
    output, error, code = _command([git, "-C", str(repo), "ls-files", "--stage", "-z"], timeout, search_path)
    if error:
        return [], {"status": "BLOCKED", "reason": error, "code": code}
    pins = {}
    try:
        for record in output.split("\0"):
            if not record:
                continue
            metadata, path = record.split("\t", 1)
            mode, revision, stage = metadata.split()
            if mode != "160000":
                continue
            parts = PurePosixPath(path)
            if parts.is_absolute() or ".." in parts.parts or not _REVISION.fullmatch(revision):
                raise ValueError("invalid Git metadata")
            pins.setdefault(path, {})[int(stage)] = revision
    except (ValueError, TypeError):
        return [], {"status": "BLOCKED", "reason": "invalid_gitlink_metadata"}
    entries = []
    for path in sorted(set(pins) | set(required)):
        stages = pins.get(path, {})
        entry = {"path": path, "required": path in required, "expected_pin": stages.get(0),
                 "observed_revision": None, "status": "BLOCKED"}
        if not stages:
            entry["state"] = "not_in_index"
        elif set(stages) != {0}:
            entry.update(state="index_conflict", index_stages={str(key): value for key, value in stages.items()})
        else:
            location = repo / path
            try:
                location.resolve().relative_to(repo)
                initialized = (location / ".git").exists()
            except (OSError, RuntimeError, ValueError):
                initialized = False
                entry["state"] = "invalid_worktree_path"
            if not initialized:
                entry.setdefault("state", "uninitialized")
            else:
                observed, failure, code = _command(
                    [git, "-C", str(location), "rev-parse", "--show-toplevel", "HEAD"], timeout, search_path)
                if failure:
                    entry.update(state="metadata_unavailable", reason=failure, code=code)
                else:
                    lines = observed.rstrip("\n").rsplit("\n", 1)
                    if len(lines) != 2 or not _REVISION.fullmatch(lines[1]) or Path(lines[0]).resolve() != location.resolve():
                        entry["state"] = "invalid_worktree_metadata"
                    else:
                        entry["observed_revision"] = lines[1]
                        matches = lines[1] == entry["expected_pin"]
                        entry.update(state="initialized_at_pin" if matches else "revision_mismatch",
                                     status="PASS" if matches else "BLOCKED")
        entries.append(entry)
    return entries, {"status": "PASS", "reason": "gitlink_metadata_read"}


def collect_preflight(repo_root=REPO_ROOT, *, guest_root=None, search_path=None,
                      command_timeout=5.0, tool_names=DEFAULT_TOOLS,
                      required_submodules=RUNTIME_SUBMODULES, pkg_modules=PKG_MODULES):
    """Return JSON-safe prerequisite evidence; never initialize, build or launch.

    search_path selects a toolchain without reporting environment contents.
    Optional package/source entries may be BLOCKED while the selected required
    checks PASS. Git pins describe index and HEAD, not uncommitted source edits.
    """
    if isinstance(command_timeout, bool) or not isinstance(command_timeout, (int, float)) or not math.isfinite(command_timeout) or not 0 < command_timeout <= 60:
        raise ValueError("command_timeout must be finite and in (0, 60] seconds")
    if isinstance(tool_names, (str, bytes)):
        raise ValueError("tool_names must contain executable names")
    tool_names = tuple(tool_names)
    if any(not isinstance(name, str) or not re.fullmatch(r"[A-Za-z0-9_.+-]+", name) for name in tool_names):
        raise ValueError("tool_names must contain executable names")
    if isinstance(required_submodules, (str, bytes)):
        raise ValueError("required_submodules must contain repository-relative paths")
    required_submodules = tuple(required_submodules)
    for path in required_submodules:
        if not isinstance(path, str) or not path or "\0" in path or PurePosixPath(path).is_absolute() or ".." in PurePosixPath(path).parts:
            raise ValueError("required_submodules must contain repository-relative paths")
    pkg_modules = tuple(pkg_modules)
    for item in pkg_modules:
        if not isinstance(item, (tuple, list)) or len(item) != 3 or not isinstance(item[0], str) or not re.fullmatch(r"[A-Za-z0-9_.+-]+", item[0]) or not isinstance(item[1], str) or type(item[2]) is not bool:
            raise ValueError("pkg_modules entries must be (module, area, required_boolean)")
    repo = Path(repo_root).resolve()
    guest = Path(guest_root if guest_root is not None else DEFAULT_GUEST_ROOT).resolve()
    checks = []

    def record(identifier, category, present, reason, *, required=True, **fields):
        checks.append({"id": identifier, "category": category, "required": required,
                       "status": "PASS" if present else "BLOCKED", "reason": reason, **fields})

    system, machine = platform.system(), platform.machine()
    record("host:linux", "host", system == "Linux", "host_platform", system=system)
    record("host:architecture", "host", machine.lower() in ("x86_64", "amd64", "aarch64", "arm64"),
           "recognized_host_architecture", machine=machine)
    discovered = {}
    for name in dict.fromkeys(tool_names):
        discovered[name] = shutil.which(name, path=search_path)
        record("tool:" + name, "tool", discovered[name] is not None, "executable_lookup",
               name=name, path=discovered[name])
    for header in SDK_HEADERS:
        path = repo / SOURCE_SDK / "usr/include" / header
        record("sdk:" + header, "source_sdk", path.is_file(), "header_file_presence", path=str(path))
    for path in GUEST_PATHS:
        try:
            resolution = resolve_dependency(path, root=guest, loader_path=path, executable_path=path)
            present = resolution["status"] == "resolved"
            reason = "file_present" if present else resolution["status"]
            resolved = resolution.get("resolved_guest_path")
        except MachOError as error:
            present, reason, resolved = False, error.code, None
        record("guest:" + path, "guest_root", present, reason, guest_path=path, resolved_guest_path=resolved)
    git = discovered.get("git") or shutil.which("git", path=search_path)
    entries, metadata = _submodules(repo, git, command_timeout, search_path, required_submodules)
    record("source:gitlinks", "source_metadata", metadata["status"] == "PASS", metadata["reason"],
           **({"code": metadata["code"]} if "code" in metadata else {}))
    pkg_config = discovered.get("pkg-config") or shutil.which("pkg-config", path=search_path)
    for name, area, required in pkg_modules:
        if pkg_config is None:
            failure, code = "pkg_config_unavailable", None
        else:
            _, failure, code = _command([pkg_config, "--exists", name], command_timeout, search_path)
        record("pkg:" + name, "pkg_config", failure is None, failure or "development_metadata_found",
               required=required, module=name, area=area, code=code)
    blockers = [row["id"] for row in checks if row["required"] and row["status"] == "BLOCKED"]
    blockers += ["submodule:" + row["path"] for row in entries if row["required"] and row["status"] == "BLOCKED"]
    return {
        "schema_version": 1, "kind": "runtime_preflight", "status": "BLOCKED" if blockers else "PASS",
        "scope": "selected_prerequisite_availability", "runtime_executed": False,
        "repository": str(repo), "guest_root": {"path": str(guest), "selection": "explicit" if guest_root is not None else "assumed_default"},
        "checks": checks, "submodules": entries, "required_blockers": blockers,
        "limitations": [
            "PASS proves selected availability checks only, not successful compilation, linking, loading or runtime behavior.",
            "Tool paths are discovered; versions and tool functionality are not validated.",
            "Guest file presence does not validate Mach-O architecture, dependencies or symbols.",
            "Top-level gitlink pins and checked-out HEAD are inspected; dirty files and nested submodule pins are not inspected.",
            "Missing optional submodules and backends are reported without requiring their initialization or installation.",
            "pkg-config checks selected development metadata only; no audio server, display connection or hardware is exercised.",
        ],
    }


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo-root", type=Path, default=REPO_ROOT)
    parser.add_argument("--guest-root", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args(argv)
    try:
        result = collect_preflight(args.repo_root, guest_root=args.guest_root)
        encoded = json.dumps(result, indent=2, sort_keys=True, allow_nan=False) + "\n"
        if args.output:
            args.output.write_text(encoded, encoding="utf-8")
        else:
            sys.stdout.write(encoded)
        return 0 if result["status"] == "PASS" else 1
    except (OSError, ValueError, TypeError) as error:
        sys.stderr.write(json.dumps({"kind": "preflight_error", "message": str(error)}) + "\n")
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
