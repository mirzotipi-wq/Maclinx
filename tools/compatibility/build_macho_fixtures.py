#!/usr/bin/env python3
"""Cross-build and inspect original SDK-free Mach-O fixtures on Linux.

The JSON report distinguishes compilation, linking and metadata checks from
guest execution. No macOS framework is linked and no Mach-O file is executed.
TLS is compiled to an object; its real runtime dependency is left unresolved.
See tests/maclinx/runtime/fixtures/README.md for provenance and usage.
"""

from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[2]
FIXTURES = ROOT / "tests/maclinx/runtime/fixtures"
TARGET = "x86_64-apple-macosx10.13"
TOOL_NAMES = {"clang": ("clang-19", "clang"), "linker": ("ld64.lld", "ld64.lld-19", "ld64.lld-18"),
              "readobj": ("llvm-readobj", "llvm-readobj-19"), "nm": ("llvm-nm", "llvm-nm-19")}
_SPEC = importlib.util.spec_from_file_location("maclinx_macho", Path(__file__).parent / "diagnostics/macho.py")
macho = importlib.util.module_from_spec(_SPEC)
_SPEC.loader.exec_module(macho)


def find_tools(overrides=None):
    """Find explicit tools or PATH tools; never download a toolchain or SDK."""
    overrides = overrides or {}
    result = {}
    for name, candidates in TOOL_NAMES.items():
        choices = (overrides[name],) if overrides.get(name) else candidates
        result[name] = next((path for item in choices if (path := shutil.which(str(item)))), None)
    return result


def _run(report, name, kind, command):
    stage = {"name": name, "kind": kind, "command": [str(item) for item in command]}
    report["stages"].append(stage)
    try:
        process = subprocess.run(stage["command"], stdin=subprocess.DEVNULL,
                                 capture_output=True, text=True, errors="replace", timeout=60)
        stage.update(returncode=process.returncode, stdout=process.stdout, stderr=process.stderr,
                     status="passed" if process.returncode == 0 else "failed")
    except subprocess.TimeoutExpired:
        stage.update(status="failed", reason="timeout", returncode=None)
    except OSError as error:
        stage.update(status="failed", reason="tool_execution_error", error=str(error), returncode=None)
    if stage["status"] != "passed":
        report["status"] = "failed"
    return stage


def _check(report, name, passed, evidence):
    report["checks"].append({"name": name, "passed": bool(passed), "evidence": evidence})
    if not passed:
        report["status"] = "failed"


def _readobj_blocks(text, kind):
    result = {}
    for block in re.findall(r"\b" + kind + r" \{(.*?)^\s*\}", text, re.MULTILINE | re.DOTALL):
        name = re.search(r"^\s*Name:\s+(\S+)", block, re.MULTILINE)
        if name:
            result[name.group(1)] = block
    return result


def _nm_names(text):
    names = set()
    for line in text.splitlines():
        fields = line.split()
        if len(fields) >= 2 and len(fields[1]) == 1:
            names.add(fields[0])
    return names


def _sections(metadata):
    return {section["name"] for segment in metadata["segments"] for section in segment["sections"]}


def build_fixtures(output_dir, *, tools=None):
    """Build originals, compare metadata with LLVM, and return a stage report.

    All subprocess arguments are structured arrays. The output directory holds
    generated objects/dylibs/executable, LLVM evidence, and build-report.json.
    Existing unrelated files are left intact. A failed stage stops the build.
    """
    output = Path(output_dir).resolve()
    output.mkdir(parents=True, exist_ok=True)
    report = {
        "schema_version": 1, "kind": "maclinx.synthetic_macho_build", "status": "passed",
        "target": TARGET, "output_directory": str(output), "tools": {}, "stages": [],
        "artifacts": {}, "checks": [],
        "execution_scope": "Linux host cross-compilation, linking and metadata inspection only",
        "guest_execution": {"status": "not_performed", "reason": "This builder never invokes a guest runtime."},
        "framework_linking": {"status": "not_attempted", "reason": "Only original synthetic dylibs are linked; no SDK or macOS framework is used."},
        "tls_link": {"status": "not_attempted", "reason": "Darwin TLS requires a real __tlv_bootstrap implementation; no bootstrap stub is supplied."},
        "limitations": ["Constructor execution, weak binding and thread-local isolation are not runtime-tested.",
                        "Mach-O metadata and successful links do not establish framework or application compatibility.",
                        "The analyzer reports classic symbol tables; modern dyld encodings remain explicitly unsupported."],
    }

    def finish():
        (output / "build-report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        return report

    resolved = find_tools(tools)
    missing = [name for name, path in resolved.items() if path is None]
    if missing:
        report.update(status="blocked", missing_tools=missing)
        return finish()
    for name, path in resolved.items():
        version = _run(report, "tool_version:" + name, "tool_probe", [path, "--version"])
        report["tools"][name] = {"path": path, "version": version.get("stdout", "").strip()}
        if version["status"] != "passed":
            return finish()

    for directory in ("objects", "Frameworks", "bin", "metadata"):
        (output / directory).mkdir(exist_ok=True)
    artifacts = {}
    compile_flags = ["-target", TARGET, "-std=c11", "-ffreestanding", "-nostdinc", "-fno-builtin",
                     "-fno-stack-protector", "-fno-common", "-fno-unwind-tables",
                     "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror", "-O0"]
    for name in ("core", "optional", "main", "tls"):
        source = FIXTURES / (name + ".c")
        destination = output / "objects" / (name + ".o")
        stage = _run(report, "compile:" + name, "compile", [resolved["clang"], *compile_flags,
                     "-c", source, "-o", destination])
        stage["source"] = {"path": str(source), "sha256": hashlib.sha256(source.read_bytes()).hexdigest()}
        if stage["status"] != "passed":
            return finish()
        if not destination.is_file():
            report.update(status="failed", error="Compiler returned success without producing " + str(destination))
            return finish()
        artifacts[name + "_object"] = (destination, "object", "compiles")

    link_flags = ["-arch", "x86_64", "-platform_version", "macos", "10.13", "10.13", "-Z",
                  "-undefined", "error", "-fatal_warnings", "-no_adhoc_codesign", "-no_uuid"]
    for name, library in (("core", "libMaclinxFixtureCore.dylib"), ("optional", "libMaclinxFixtureOptional.dylib")):
        destination = output / "Frameworks" / library
        stage = _run(report, "link:" + name, "link", [resolved["linker"], *link_flags, "-dylib",
                     "-install_name", "@rpath/" + library, "-current_version", "1.0.0",
                     "-compatibility_version", "1.0.0", artifacts[name + "_object"][0], "-o", destination])
        if stage["status"] != "passed":
            return finish()
        artifacts[name + "_dylib"] = (destination, "dylib", "links")
    executable = output / "bin/maclinx-metadata-fixture"
    stage = _run(report, "link:executable", "link", [resolved["linker"], *link_flags, "-e", "_main",
                 artifacts["main_object"][0], artifacts["core_dylib"][0],
                 "-weak_library", artifacts["optional_dylib"][0],
                 "-rpath", "@executable_path/../Frameworks", "-o", executable])
    if stage["status"] != "passed":
        return finish()
    artifacts["executable"] = (executable, "executable", "links")

    for name, (path, kind, state) in artifacts.items():
        try:
            metadata = macho.inspect_macho(path)
        except macho.MachOError as error:
            report["stages"].append({"name": "inspect:" + name, "kind": "metadata",
                                     "status": "failed", "error": error.to_dict()})
            report["status"] = "failed"
            return finish()
        readobj = _run(report, "llvm_readobj:" + name, "metadata",
                       [resolved["readobj"], "--file-header", "--sections", "--symbols", "--needed-libs", path])
        if readobj["status"] != "passed":
            return finish()
        nm = _run(report, "llvm_nm:" + name, "metadata",
                  [resolved["nm"], "--format=posix", "--extern-only", "--no-sort", path])
        if nm["status"] != "passed":
            return finish()
        readobj_path = output / "metadata" / (name + ".readobj.txt")
        nm_path = output / "metadata" / (name + ".nm.txt")
        readobj_path.write_text(readobj["stdout"], encoding="utf-8")
        nm_path.write_text(nm["stdout"], encoding="utf-8")
        item = {"path": str(path), "kind": kind, "build_state": state,
                "size": path.stat().st_size, "sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
                "metadata": metadata, "llvm_readobj": str(readobj_path), "llvm_nm": str(nm_path),
                "llvm_sections": sorted(_readobj_blocks(readobj["stdout"], "Section")),
                "llvm_external_symbols": sorted(_nm_names(nm["stdout"]))}
        report["artifacts"][name] = item
        expected_type = {"object": 1, "dylib": 6, "executable": 2}[kind]
        _check(report, name + ":mach_o_x86_64", metadata["header"]["bits"] == 64 and
               metadata["header"]["architecture"] == "x86_64" and metadata["header"]["filetype"] == expected_type and
               re.search(r"\bArch:\s*x86_64\b", readobj["stdout"]) is not None,
               {"parser_header": metadata["header"], "llvm_evidence": str(readobj_path)})
        parser_names = {symbol["name"] for field in ("imports", "exports", "common") for symbol in metadata["symbols"][field]}
        _check(report, name + ":external_symbols_agree", parser_names == set(item["llvm_external_symbols"]),
               {"parser": sorted(parser_names), "llvm_nm": item["llvm_external_symbols"]})
        _check(report, name + ":section_names_agree", _sections(metadata) == set(item["llvm_sections"]),
               {"parser": sorted(_sections(metadata)), "llvm_readobj": item["llvm_sections"]})

    for name in ("core_object", "main_object", "core_dylib", "executable"):
        item = report["artifacts"][name]
        _check(report, name + ":constructor_section", "__mod_init_func" in _sections(item["metadata"])
               and "__mod_init_func" in item["llvm_sections"], "__mod_init_func exists in both metadata readers; execution not tested")

    tls = report["artifacts"]["tls_object"]
    tls_sections = {"__thread_data", "__thread_bss", "__thread_vars"}
    _check(report, "tls_object:tls_sections", tls_sections <= _sections(tls["metadata"])
           and tls_sections <= set(tls["llvm_sections"]), sorted(tls_sections))
    tls_imports = {entry["name"] for entry in tls["metadata"]["symbols"]["imports"]}
    _check(report, "tls_object:real_bootstrap_dependency", "__tlv_bootstrap" in tls_imports
           and "__tlv_bootstrap" in tls["llvm_external_symbols"], sorted(tls_imports))
    report["tls_link"]["unresolved_symbols"] = sorted(tls_imports)

    image = report["artifacts"]["executable"]["metadata"]
    imports = {entry["name"]: entry for entry in image["symbols"]["imports"]}
    llvm_symbols = _readobj_blocks(Path(report["artifacts"]["executable"]["llvm_readobj"]).read_text(), "Symbol")
    optional = imports.get("_maclinx_fixture_optional", {})
    _check(report, "executable:weak_import", optional.get("weak") is True and optional.get("weak_library") is True
           and "WeakRef" in llvm_symbols.get("_maclinx_fixture_optional", ""), optional)
    strong_names = ("_maclinx_fixture_bias", "_maclinx_fixture_library_initialized")
    _check(report, "executable:strong_imports", all(name in imports and not imports[name]["weak"] and
           not imports[name]["weak_library"] and "WeakRef" not in llvm_symbols.get(name, "") for name in strong_names),
           {name: imports.get(name) for name in strong_names})
    expected_libraries = ["@rpath/libMaclinxFixtureCore.dylib", "@rpath/libMaclinxFixtureOptional.dylib"]
    _check(report, "executable:synthetic_dependencies", [d["name"] for d in image["dependencies"]] == expected_libraries
           and [d["weak"] for d in image["dependencies"]] == [False, True], image["dependencies"])
    _check(report, "executable:only_synthetic_imports", bool(imports) and all(name.startswith("_maclinx_fixture_") for name in imports), sorted(imports))
    _check(report, "executable:rpath", image["rpaths"] == ["@executable_path/../Frameworks"], image["rpaths"])
    resolutions = macho.resolve_dependencies(image, root=output, loader_path="/bin/maclinx-metadata-fixture",
                                            executable_path="/bin/maclinx-metadata-fixture")
    _check(report, "executable:rooted_dependencies_present", all(item["status"] == "resolved" for item in resolutions), resolutions)
    report["metadata_validated"] = report["status"] == "passed"
    return finish()


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output-dir", required=True, type=Path)
    for name in TOOL_NAMES:
        parser.add_argument("--" + name, help="Explicit path/name for the " + name + " tool")
    arguments = parser.parse_args(argv)
    try:
        report = build_fixtures(arguments.output_dir, tools={name: getattr(arguments, name) for name in TOOL_NAMES})
    except (OSError, ValueError) as error:
        report = {"kind": "maclinx.synthetic_macho_build", "status": "failed", "error": str(error),
                  "guest_execution": {"status": "not_performed"}}
    print(json.dumps(report, indent=2))
    return 0 if report["status"] == "passed" else 2 if report["status"] == "blocked" else 1


if __name__ == "__main__":
    sys.exit(main())
