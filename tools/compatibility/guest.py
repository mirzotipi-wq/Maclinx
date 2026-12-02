#!/usr/bin/env python3
"""Build original guest probes, recording compile/link/run evidence separately.

The source SDK supplies headers. Linking requires actual installed guest
libraries; no host framework, guessed declarations, or success stubs are used.
"""
from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
SDK = ROOT / "Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk"
MANIFEST = Path(__file__).with_name("guest-probes.json")
_SPEC = importlib.util.spec_from_file_location("maclinx_guest_macho", Path(__file__).parent / "diagnostics/macho.py")
macho = importlib.util.module_from_spec(_SPEC)
_SPEC.loader.exec_module(macho)


def installed_library(guest_root, path):
    """Resolve guest-absolute links within the supplied installation root."""
    try:
        return macho.resolve_dependency(path, root=guest_root, loader_path=path, executable_path=path)
    except macho.MachOError as error:
        return {"status": "unresolved", "error": error.to_dict()}


def record_artifact(report, path, kind, filetype):
    """A successful tool exit alone is not a successful compilation/link."""
    try:
        metadata = macho.inspect_macho(path)
        header = metadata["header"]
        if header["architecture"] != "x86_64" or header["bits"] != 64 or header["filetype"] != filetype:
            raise ValueError("Output is not the required x86-64 Mach-O image type")
        artifact = {"kind": kind, "path": str(path), "header": header,
                    "sha256": hashlib.sha256(path.read_bytes()).hexdigest()}
        report["artifacts"].append(artifact)
        return artifact
    except (OSError, ValueError, macho.MachOError) as error:
        report["stages"].append({"stage": "verify-" + kind, "status": "failed", "reason": str(error)})
        report.update(status="failed")
        return None


def run_stage(report, name, command, directory, timeout=120):
    """Capture complete command output; never pipe guest output to a filter."""
    log = directory / (name + ".log")
    stage = {"stage": name, "command": [str(x) for x in command], "log": str(log)}
    report["stages"].append(stage)
    try:
        with log.open("w", encoding="utf-8") as output:
            result = subprocess.run(stage["command"], stdin=subprocess.DEVNULL,
                                    stdout=output, stderr=subprocess.STDOUT, timeout=timeout)
        stage.update(status="passed" if result.returncode == 0 else "failed",
                     returncode=result.returncode)
    except subprocess.TimeoutExpired:
        stage.update(status="failed", reason="timeout; possible hang, not proof of deadlock")
    except OSError as error:
        stage.update(status="blocked", reason=str(error))
    if stage["status"] != "passed":
        report["status"] = stage["status"]
    return stage


def classify_guest_result(probe, stage, captured):
    """A declared missing prerequisite is distinct from failure or a pass."""
    marker = probe["success_marker"]
    failed_line = any(line.lstrip().startswith("FAIL ") for line in captured.splitlines())
    if stage.get("returncode") == 0:
        if marker not in captured or failed_line:
            return "failed", "Successful exit without a clean required contract summary"
        return "passed", None
    blocked_code = probe.get("blocked_exit_code")
    blocked_marker = probe.get("blocked_marker")
    if (type(blocked_code) is int and blocked_code != 0 and blocked_marker
            and stage.get("returncode") == blocked_code
            and blocked_marker in (line.strip() for line in captured.splitlines())
            and marker not in captured and not failed_line):
        return "blocked", "Probe reported its declared missing prerequisite"
    return stage["status"], stage.get("reason")


def build_probe(name, output, *, clang="clang", linker="ld64.lld",
                guest_root=Path("/usr/local/libexec/darling"), link=False, run=False,
                signer="adhoc-sign", launcher="darling", signature_checker="adhoc-sign-check"):
    manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
    probe = manifest["probes"][name]
    output = Path(output).resolve()
    output.mkdir(parents=True, exist_ok=True)
    guest_root = Path(guest_root).resolve()
    report = {"schema_version": 1, "kind": "maclinx.guest_probe", "probe": name,
              "status": "passed", "target": "x86_64-apple-macos11.0", "stages": [],
              "sdk": str(SDK), "guest_root": str(guest_root), "artifacts": [],
              "guest_execution": "not_performed", "behavior_validated": False,
              "source_sha256": {}, "limitations": [
                  "Object compilation does not establish successful framework linking.",
                  "A linked probe does not establish guest execution or hardware behavior."]}

    def finish():
        (output / "report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        return report

    compiler = shutil.which(clang)
    if compiler is None:
        report.update(status="blocked", reason="Clang is unavailable: " + clang)
        return finish()
    objects = []
    for index, source in enumerate(probe["sources"]):
        path = ROOT / source
        report["source_sha256"][source] = hashlib.sha256(path.read_bytes()).hexdigest()
        obj = output / (str(index) + "-" + path.stem + ".o")
        # Only remove this builder's known output name. A previous compiler's
        # artifact must never supply evidence for a failed/no-output invocation.
        obj.unlink(missing_ok=True)
        is_cxx = path.suffix in (".cc", ".cpp", ".cxx", ".mm")
        command = [compiler, "-target", report["target"], "-isysroot", str(SDK),
                   "-D__DARWIN_ONLY_UNIX_CONFORMANCE=1", "-fblocks", "-Wall", "-Wextra",
                   "-Werror", "-std=c++17" if is_cxx else "-std=gnu11"]
        if is_cxx:
            command += ["-stdlib=libc++", "-isystem", str(ROOT / "src/external/libcxx/include")]
        if path.suffix in (".m", ".mm"):
            command += ["-fobjc-exceptions", "-fno-objc-arc"]
        for framework in sorted((SDK / "System/Library/Frameworks").glob("*.framework/Frameworks")):
            command += ["-iframework", str(framework)]
        for include in probe.get("include_dirs", []):
            command += ["-I", str(ROOT / include)]
        for include in probe.get("system_include_dirs", []):
            command += ["-isystem", str(ROOT / include)]
        command += probe.get("cflags", []) + probe.get("source_cflags", {}).get(source, [])
        command += ["-c", str(path), "-o", str(obj)]
        if run_stage(report, "compile-" + str(index), command, output)["status"] != "passed":
            return finish()
        objects.append(obj)
        if record_artifact(report, obj, "mach-o-object", 1) is None:
            return finish()
    if not (link or run):
        return finish()

    ld = shutil.which(linker)
    libsystem = "/usr/lib/libSystem.B.dylib"
    resolution = installed_library(guest_root, libsystem)
    library_present = resolution["status"] == "resolved"
    if ld is None or not library_present:
        report.update(status="blocked", reason="Linking needs a Darwin linker and installed guest libSystem.B.dylib")
        report["stages"].append({"stage": "link", "status": "blocked", "linker": ld,
                                 "required_library": libsystem, "resolution": resolution,
                                 "library_present": library_present})
        return finish()
    binary = output / name
    binary.unlink(missing_ok=True)
    command = [ld, "-arch", "x86_64", "-platform_version", "macos", "11.0", "11.0",
               "-syslibroot", str(guest_root), "-L" + str(guest_root / "usr/lib"),
               "-F" + str(guest_root / "System/Library/Frameworks"), "-o", str(binary)]
    command += [str(obj) for obj in objects] + ["-lSystem"]
    for library in probe.get("libraries", []):
        command += ["-l" + library]
    for framework in probe.get("frameworks", []):
        command += ["-framework", framework]
    command += probe.get("link_flags", [])
    if run_stage(report, "link", command, output)["status"] != "passed":
        return finish()
    artifact = record_artifact(report, binary, "mach-o-executable", 2)
    if artifact is None:
        return finish()
    if not run:
        return finish()
    signing_tool, darling, timeout_tool = shutil.which(signer), shutil.which(launcher), shutil.which("timeout")
    checker = shutil.which(signature_checker)
    if not all((signing_tool, darling, timeout_tool, checker)):
        report.update(status="blocked", reason="Guest execution requires adhoc-sign, adhoc-sign-check, darling and timeout on PATH")
        report["stages"].append({"stage": "guest-run", "status": "blocked"})
        return finish()
    if run_stage(report, "sign", [signing_tool, str(binary)], output)["status"] != "passed":
        return finish()
    if run_stage(report, "verify-signature", [checker, str(binary)], output)["status"] != "passed":
        return finish()
    artifact["pre_sign_sha256"] = artifact["sha256"]
    artifact["sha256"] = hashlib.sha256(binary.read_bytes()).hexdigest()
    artifact["signed"] = True
    # Only the caller's original probe is run; the tool never installs or restarts
    # a shared guest. timeout -s KILL and closed stdin follow the guest test guide.
    command = [timeout_tool, "-s", "KILL", "120", darling, "shell",
               "/Volumes/SystemRoot" + str(binary)] + probe.get("arguments", [])
    stage = run_stage(report, "guest-run", command, output, timeout=130)
    try:
        captured = (output / "guest-run.log").read_text(encoding="utf-8", errors="replace")
    except OSError:
        captured = ""
    status, reason = classify_guest_result(probe, stage, captured)
    stage["status"] = status
    if reason:
        stage["reason"] = reason
    report.update(status=status, guest_execution=status, behavior_validated=status == "passed")
    return finish()


def main(argv=None):
    manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--probe", choices=sorted(manifest["probes"]))
    parser.add_argument("--build-dir", type=Path)
    parser.add_argument("--clang", default="clang")
    parser.add_argument("--linker", default="ld64.lld")
    parser.add_argument("--guest-root", type=Path, default=Path("/usr/local/libexec/darling"))
    parser.add_argument("--link", action="store_true")
    parser.add_argument("--run", action="store_true", help="Link, sign and run through an already installed guest")
    parser.add_argument("--signer", default="adhoc-sign")
    parser.add_argument("--signature-checker", default="adhoc-sign-check")
    parser.add_argument("--launcher", default="darling")
    args = parser.parse_args(argv)
    if args.list:
        print(json.dumps(manifest, indent=2))
        return 0
    if not args.probe or not args.build_dir:
        parser.error("--probe and --build-dir are required unless --list is used")
    report = build_probe(args.probe, args.build_dir, clang=args.clang, linker=args.linker,
                         guest_root=args.guest_root, link=args.link, run=args.run,
                         signer=args.signer, launcher=args.launcher, signature_checker=args.signature_checker)
    print(json.dumps(report, indent=2))
    return 0 if report["status"] == "passed" else 2 if report["status"] == "blocked" else 1


if __name__ == "__main__":
    sys.exit(main())
