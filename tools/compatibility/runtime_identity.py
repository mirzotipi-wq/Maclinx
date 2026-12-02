#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Bind a clean checkout and CMake installation to selected runtime files.

This is local integrity evidence, not signed build provenance. A CMake cache
and hashes cannot prove that a compiler used this source, that a build was
reproducible, or that a running container uses these files. The caller must
own the installation and container lifecycle and reverify before execution.
Only the listed files are covered; host dependencies, overlays, environment
overrides and unlisted frameworks are outside this identity.

The layout follows src/startup/launcher-mode.c and darling.c: an unprivileged
launcher at <prefix>/bin/darling derives its prefix from /proc/self/exe, while
the privileged launcher uses its compiled CMAKE_INSTALL_PREFIX. Requiring
that exact layout and recording the matching CMake configuration makes both
*expected* paths agree. No installed executable is run or inspected as code.
"""
from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path, PurePosixPath
import re
import shlex
import shutil
import stat
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
MAX_IDENTITY_BYTES = 1024 * 1024
MAX_FILE_BYTES = 512 * 1024 * 1024
MAX_GIT_BYTES = 16 * 1024 * 1024
MAX_GITLINKS = 1024
REQUIRED_SUBMODULES = tuple("src/external/" + name for name in (
    "AvailabilityVersions", "architecture", "darlingserver", "dyld", "libc",
    "libclosure", "libdispatch", "libmalloc", "libplatform", "libpthread",
    "libsystem", "xnu"))
HOST_FILES = ("bin/darling", "bin/darlingserver",
              "libexec/darling/usr/libexec/darling/mldr")
# Startup executable paths are installed beneath the guest root, as recorded
# by CMake's install_manifest.txt (including the retained first runtime run).
GUEST_FILES = ("/sbin/launchd", "/bin/launchctl", "/usr/libexec/shellspawn",
               "/usr/libexec/darling-prefsd",
               "/usr/lib/dyld", "/usr/lib/libSystem.B.dylib",
               "/usr/lib/libobjc.A.dylib", "/usr/lib/system/libdispatch.dylib",
               "/usr/lib/system/libsystem_kernel.dylib",
               "/usr/lib/system/libsystem_pthread.dylib",
               "/System/Library/Frameworks/CoreFoundation.framework/Versions/A/CoreFoundation")
_REVISION = re.compile(r"(?:[0-9a-f]{40}|[0-9a-f]{64})\Z")
_SOURCE_SUFFIXES = {".c", ".h", ".cc", ".cpp", ".cxx", ".hpp", ".m", ".mm",
                    ".py", ".cmake", ".sh", ".s", ".asm", ".inc", ".defs",
                    ".def", ".in", ".y", ".l", ".yy", ".ll", ".m4",
                    ".swift", ".rs", ".metal", ".f", ".f90", ".f95"}
_SPEC = importlib.util.spec_from_file_location("maclinx_identity_macho", Path(__file__).parent / "diagnostics/macho.py")
macho = importlib.util.module_from_spec(_SPEC)
_SPEC.loader.exec_module(macho)


class IdentityError(ValueError):
    """The identity cannot establish its deliberately bounded integrity claim."""


def _absolute(value):
    if not isinstance(value, (str, os.PathLike)):
        raise IdentityError("Expected an absolute filesystem path")
    text = os.fspath(value)
    if not isinstance(text, str) or not text or "\0" in text:
        raise IdentityError("Invalid filesystem path")
    path = Path(text)
    if not path.is_absolute() or str(path) != text or ".." in path.parts:
        raise IdentityError("Paths must be absolute and normalized")
    return path


def _directory(value):
    path = _absolute(value)
    try:
        if path.resolve(strict=True) != path or not path.is_dir():
            raise IdentityError("Directory aliases and symlink escapes are unsupported: " + str(path))
    except (OSError, RuntimeError) as error:
        raise IdentityError("Directory is unavailable: " + str(path)) from error
    return path


def _relative(value):
    if not isinstance(value, str) or not value or "\0" in value:
        raise IdentityError("Invalid repository-relative path")
    path = PurePosixPath(value)
    if path.is_absolute() or str(path) != value or ".." in path.parts or value == ".":
        raise IdentityError("Invalid repository-relative path: " + value)
    return value


def _git(repo, *args, input_bytes=None):
    environment = os.environ.copy()
    # Do not let an inherited Git context redirect these metadata queries.
    for name in tuple(environment):
        if name.startswith("GIT_"):
            del environment[name]
    environment.update(GIT_TERMINAL_PROMPT="0", GIT_OPTIONAL_LOCKS="0",
                       GIT_CONFIG_NOSYSTEM="1", GIT_CONFIG_GLOBAL=os.devnull)
    # Hydrated LFS files must be compared with the index through Git's clean
    # filter even when git-lfs was installed only in the user's global config.
    # Trust the selected host tools as we trust git itself, not configured
    # shell commands. Override both process and clean so a local process
    # command cannot take precedence. Status does not request smudge/download.
    # https://git-scm.com/docs/gitattributes (filter and filter.<driver>.required)
    lfs = shutil.which("git-lfs")
    executable = shlex.quote(str(Path(lfs).resolve())) if lfs else "false"
    command = ["git", "-c", "core.fsmonitor=false",
               "-c", "filter.lfs.process=" + executable + " filter-process",
               "-c", "filter.lfs.clean=" + executable + " clean -- %f",
               "-c", "filter.lfs.required=true", "-C", str(repo), *args]
    try:
        result = subprocess.run(command, input=input_bytes,
                                stdin=subprocess.DEVNULL if input_bytes is None else None,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                timeout=15, env=environment, check=False)
    except (OSError, subprocess.TimeoutExpired) as error:
        raise IdentityError("Git metadata is unavailable") from error
    if result.returncode or len(result.stdout) > MAX_GIT_BYTES:
        if result.returncode and lfs is None and b"filter 'lfs' failed" in result.stderr:
            raise IdentityError("Git metadata command failed; git-lfs is required for LFS source files")
        raise IdentityError("Git metadata command failed or exceeded its output bound")
    try:
        return result.stdout.decode("utf-8")
    except UnicodeError as error:
        raise IdentityError("Git paths must be UTF-8") from error


def source_identity(repo_root, *, required_submodules=REQUIRED_SUBMODULES):
    """Require clean source and initialized required pins using host Git tools.

    Uninitialized, nonrequired gitlinks are recorded explicitly. Ignored source
    files are rejected too; ignored nonsource build outputs are not inputs to
    this claim. Nested initialized submodules must be clean at their pins.
    Git and git-lfs selected on PATH are trusted tools. LFS comparison uses
    its clean filter, which can populate the local LFS object cache; it does
    not download objects or change the index or source files.
    """
    repo = _directory(repo_root)
    if isinstance(required_submodules, (str, bytes)):
        raise IdentityError("required_submodules must be a sequence of paths")
    required = sorted({_relative(path) for path in required_submodules})
    pins = []

    def visit(directory, prefix="", expected=None, depth=0):
        if depth > 16:
            raise IdentityError("Submodule nesting exceeds identity bound")
        metadata = _git(directory, "rev-parse", "--show-toplevel", "HEAD").rstrip("\n").rsplit("\n", 1)
        if len(metadata) != 2 or metadata[0] != str(directory) or not _REVISION.fullmatch(metadata[1]):
            raise IdentityError("Invalid repository metadata")
        commit = metadata[1]
        if expected is not None and commit != expected:
            raise IdentityError("Submodule differs from its recorded pin: " + prefix)
        flags = _git(directory, "ls-files", "-v", "-z")
        if any(entry and (entry[0].islower() or entry[0] == "S") for entry in flags.split("\0")):
            raise IdentityError("Source uses assume-unchanged or skip-worktree flags")
        if shutil.which("git-lfs") is None:
            paths = "".join(entry[2:] + "\0" for entry in flags.split("\0") if entry)
            attributes = _git(directory, "check-attr", "--cached", "-z", "--stdin", "filter",
                              input_bytes=paths.encode("utf-8")).split("\0")
            if "lfs" in attributes[2::3]:
                raise IdentityError("git-lfs is required for LFS source files: " + str(directory))
        if _git(directory, "status", "--porcelain=v1", "-z", "--untracked-files=all", "--ignore-submodules=none"):
            raise IdentityError("Source checkout is dirty: " + str(directory))
        ignored = _git(directory, "ls-files", "--others", "--ignored", "--exclude-standard", "-z")
        for name in ignored.split("\0"):
            if name and (Path(name).suffix.lower() in _SOURCE_SUFFIXES or Path(name).name in {"CMakeLists.txt", "CMakeCache.txt"}):
                raise IdentityError("Ignored source or in-tree configuration is outside the commit: " + name)
        for entry in _git(directory, "ls-files", "--stage", "-z").split("\0"):
            if not entry:
                continue
            try:
                metadata, name = entry.split("\t", 1)
                mode, revision, stage = metadata.split()
            except ValueError as error:
                raise IdentityError("Malformed Git index metadata") from error
            if mode != "160000":
                continue
            _relative(name)
            if stage != "0" or not _REVISION.fullmatch(revision):
                raise IdentityError("Conflicted or malformed submodule pin")
            location = directory / name
            full_name = prefix + name
            if location.exists() or location.is_symlink():
                _directory(location)
            initialized = (location / ".git").exists()
            pins.append({"path": full_name, "commit": revision, "initialized": initialized})
            if len(pins) > MAX_GITLINKS:
                raise IdentityError("Too many submodules for runtime identity")
            if initialized:
                _directory(location)
                visit(location, full_name + "/", revision, depth + 1)
        return commit

    commit = visit(repo)
    present = {pin["path"] for pin in pins if pin["initialized"]}
    missing = set(required) - present
    if missing:
        raise IdentityError("Required submodules are absent or uninitialized: " + ", ".join(sorted(missing)))
    return {"path": str(repo), "commit": commit, "clean": True,
            "required_submodules": required, "gitlinks": sorted(pins, key=lambda pin: pin["path"])}


def _read_document(path):
    """Bound JSON/cache reads and refuse devices, pipes and filesystem aliases."""
    _directory(path.parent)
    try:
        descriptor = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
        with os.fdopen(descriptor, "rb") as handle:
            info = os.fstat(handle.fileno())
            if not stat.S_ISREG(info.st_mode) or info.st_size > MAX_IDENTITY_BYTES:
                raise IdentityError("Identity documents must be bounded regular files")
            content = handle.read(MAX_IDENTITY_BYTES + 1)
            if len(content) > MAX_IDENTITY_BYTES:
                raise IdentityError("Identity document exceeds size bound")
            return content
    except OSError as error:
        raise IdentityError("Missing or unsafe identity document: " + str(path)) from error


def _file(path, boundary):
    """Hash a regular file through no-follow directory descriptors."""
    try:
        relative = path.relative_to(boundary)
        descriptor = os.open(boundary, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW)
        try:
            for part in relative.parts[:-1]:
                child = os.open(part, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW, dir_fd=descriptor)
                os.close(descriptor)
                descriptor = child
            child = os.open(relative.name, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK, dir_fd=descriptor)
        finally:
            os.close(descriptor)
        with os.fdopen(child, "rb") as handle:
            before = os.fstat(handle.fileno())
            if not stat.S_ISREG(before.st_mode) or before.st_size > MAX_FILE_BYTES:
                raise IdentityError("Identity requires a bounded regular file: " + str(path))
            digest = hashlib.sha256()
            size = 0
            while chunk := handle.read(1024 * 1024):
                size += len(chunk)
                if size > MAX_FILE_BYTES:
                    raise IdentityError("File exceeds identity size bound")
                digest.update(chunk)
            after = os.fstat(handle.fileno())
            if (before.st_size, before.st_mtime_ns, before.st_ctime_ns) != (after.st_size, after.st_mtime_ns, after.st_ctime_ns):
                raise IdentityError("File changed while recording identity: " + str(path))
            return {"sha256": digest.hexdigest(), "size": size,
                    "mode": stat.S_IMODE(before.st_mode), "uid": before.st_uid}
    except (OSError, RuntimeError, ValueError) as error:
        if isinstance(error, IdentityError):
            raise
        raise IdentityError("Missing, unsafe or unreadable identity file: " + str(path)) from error


def _configuration(build, repo, prefix):
    if build.is_relative_to(repo) or prefix.is_relative_to(repo):
        raise IdentityError("Build and install directories must be outside the source checkout")
    cache = build / "CMakeCache.txt"
    fingerprint = _file(cache, build)
    if fingerprint["size"] > MAX_IDENTITY_BYTES:
        raise IdentityError("CMake cache exceeds identity bound")
    values = {}
    try:
        for line in _read_document(cache).decode("utf-8").splitlines():
            if line.startswith(("#", "//")) or "=" not in line or ":" not in line.split("=", 1)[0]:
                continue
            key, value = line.split("=", 1)
            name = key.split(":", 1)[0]
            if name in {"CMAKE_HOME_DIRECTORY", "CMAKE_INSTALL_PREFIX", "CMAKE_CACHEFILE_DIR"}:
                if name in values:
                    raise IdentityError("Duplicate CMake identity setting: " + name)
                values[name] = value
    except (OSError, UnicodeError) as error:
        raise IdentityError("Cannot read CMake identity configuration") from error
    expected = {"CMAKE_HOME_DIRECTORY": str(repo), "CMAKE_INSTALL_PREFIX": str(prefix),
                "CMAKE_CACHEFILE_DIR": str(build)}
    if values != expected or fingerprint != _file(cache, build):
        raise IdentityError("CMake source, build or compiled install prefix does not match this installation")
    return {"directory": str(build), "cache": fingerprint, "settings": values}


def generate_identity(repo_root, install_prefix, *, build_dir, required_submodules=REQUIRED_SUBMODULES):
    """Create deterministic integrity evidence after an owned CMake installation.

    Keep the out-of-tree build/cache available for verification. This does not
    validate CMake's execution or the relationship of source code to binaries.
    """
    repo, prefix, build = map(_directory, (repo_root, install_prefix, build_dir))
    source = source_identity(repo, required_submodules=required_submodules)
    configuration = _configuration(build, repo, prefix)
    guest = _directory(prefix / "libexec/darling")
    artifacts = []
    for name in HOST_FILES:
        path = prefix / name
        evidence = _file(path, prefix)
        if not evidence["mode"] & 0o111:
            raise IdentityError("Host runtime file must be executable: " + name)
        artifacts.append({"domain": "host", "path": name, "resolved": name, **evidence})
    for name in GUEST_FILES:
        try:
            resolution = macho.resolve_dependency(name, root=guest, loader_path=name, executable_path=name)
        except macho.MachOError as error:
            raise IdentityError("Invalid guest runtime file: " + name) from error
        if resolution["status"] != "resolved":
            raise IdentityError("Missing or escaping guest runtime file: " + name)
        path = Path(resolution["resolved_path"])
        artifacts.append({"domain": "guest", "path": name,
                          "resolved": resolution["resolved_guest_path"], **_file(path, guest)})
    if source != source_identity(repo, required_submodules=required_submodules):
        raise IdentityError("Source metadata changed while recording identity")
    return {"schema_version": 1, "kind": "maclinx.runtime_identity",
            "scope": "local_selected_file_integrity", "source": source, "build": configuration,
            "installation": {"prefix": str(prefix), "guest_root": str(guest),
                             "launcher": str(prefix / "bin/darling"),
                             "root_resolution": "compiled_prefix_and_canonical_launcher_layout"},
            "artifacts": artifacts}


def _json(value):
    return json.dumps(value, sort_keys=True, indent=2, allow_nan=False) + "\n"


def write_identity(path, identity):
    """Atomically save a generated identity; never follow an output symlink."""
    path = _absolute(path)
    if path.is_symlink():
        raise IdentityError("Identity output cannot be a symlink")
    parent = _directory(path.parent)
    encoded = _json(identity)
    if len(encoded.encode("utf-8")) > MAX_IDENTITY_BYTES:
        raise IdentityError("Identity exceeds size bound")
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", dir=parent, delete=False) as handle:
            temporary = Path(handle.name)
            handle.write(encoded)
        os.replace(temporary, path)
    except OSError as error:
        raise IdentityError("Cannot save runtime identity") from error
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)


def _unique_object(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise IdentityError("Duplicate identity field: " + key)
        result[key] = value
    return result


def _nonfinite(value):
    raise IdentityError("Nonfinite JSON value: " + value)


def verify_identity(identity_path, *, repo_root, guest_root, launcher,
                    required_submodules=REQUIRED_SUBMODULES):
    """Return evidence or raise IdentityError; never start/restart a container.

    launcher must be the concrete path selected by the caller, not a PATH name.
    Callers must execute that returned path and control stale containers and
    runtime environment overrides separately. A check is a point-in-time
    snapshot, not protection against concurrent installation changes.
    """
    path = _absolute(identity_path)
    try:
        encoded = _read_document(path)
        recorded = json.loads(encoded, object_pairs_hook=_unique_object,
                              parse_constant=_nonfinite)
        if not isinstance(recorded, dict) or type(recorded.get("schema_version")) is not int or recorded["schema_version"] != 1:
            raise IdentityError("Unsupported runtime identity schema")
        installation = recorded["installation"]
        prefix = _directory(installation["prefix"])
        guest = _directory(guest_root)
        selected_launcher = _absolute(launcher)
        if guest != prefix / "libexec/darling" or selected_launcher != prefix / "bin/darling":
            raise IdentityError("Launcher and guest root do not identify the same installation")
        actual = generate_identity(repo_root, prefix, build_dir=recorded["build"]["directory"],
                                   required_submodules=required_submodules)
        if _json(recorded) != _json(actual):
            raise IdentityError("Runtime identity differs: source, configuration or installed artifacts changed")
    except IdentityError:
        raise
    except (OSError, UnicodeError, ValueError, RecursionError, KeyError, TypeError) as error:
        raise IdentityError("Missing or malformed runtime identity") from error
    return {"status": "verified", "scope": actual["scope"], "identity_path": str(path),
            "identity_sha256": hashlib.sha256(encoded).hexdigest(), "source": actual["source"],
            "installation": actual["installation"], "artifacts": actual["artifacts"],
            "build_provenance_verified": False, "running_container_verified": False}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="action", required=True)
    create = subparsers.add_parser("create")
    create.add_argument("--repo-root", type=Path, default=ROOT)
    create.add_argument("--install-prefix", type=Path, required=True)
    create.add_argument("--build-dir", type=Path, required=True)
    create.add_argument("--output", type=Path, required=True)
    verify = subparsers.add_parser("verify")
    verify.add_argument("--repo-root", type=Path, default=ROOT)
    verify.add_argument("--identity", type=Path, required=True)
    verify.add_argument("--guest-root", type=Path, required=True)
    verify.add_argument("--launcher", type=Path, required=True)
    args = parser.parse_args(argv)
    try:
        if args.action == "create":
            result = generate_identity(args.repo_root, args.install_prefix, build_dir=args.build_dir)
            write_identity(args.output, result)
        else:
            result = verify_identity(args.identity, repo_root=args.repo_root, guest_root=args.guest_root,
                                     launcher=args.launcher)
        print(_json(result), end="")
        return 0
    except IdentityError as error:
        print(_json({"status": "blocked", "reason": str(error)}), end="")
        return 2


if __name__ == "__main__":
    sys.exit(main())
