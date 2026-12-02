#!/usr/bin/env python3
"""Cross-build and package the original Maclinx Studio Reference Workload.

This creates a genuine Mach-O .app using source SDK headers and explicitly
selected guest libraries. Packaging is not GUI or audio execution evidence.
"""
from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import plistlib
import shutil
import sys
import tempfile

SPEC = importlib.util.spec_from_file_location("maclinx_studio_guest", Path(__file__).with_name("guest.py"))
guest = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(guest)


def package(output, guest_root, *, clang="clang", linker="ld64.lld", signer="adhoc-sign",
            signature_checker="adhoc-sign-check"):
    output = Path(output).resolve()
    try:
        report = guest.build_probe("studio", output / "build", clang=clang, linker=linker,
                                   guest_root=guest_root, link=True)
    except (OSError, ValueError) as error:
        report = {"status": "failed", "stages": [{"stage": "build", "status": "failed", "reason": str(error)}],
                  "artifacts": [], "guest_execution": "not_performed", "behavior_validated": False}
    report["kind"] = "maclinx.studio_package"
    report["scope"] = "Original application compilation, linking and packaging only"
    report["link_input_scope"] = "Caller-selected guest libraries; not necessarily built from this checkout"

    def finish():
        try:
            output.mkdir(parents=True, exist_ok=True)
            (output / "studio-report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        except OSError as error:
            report.update(status="failed", report_write_error=str(error))
        return report

    if report["status"] != "passed":
        return finish()
    signing_tool = shutil.which(signer)
    checker = shutil.which(signature_checker)
    if signing_tool is None or checker is None:
        report.update(status="blocked", reason="adhoc-sign and adhoc-sign-check are required to package the executable")
        return finish()
    bundle = output / "MaclinxStudioReference.app"
    binary = bundle / "Contents/MacOS/MaclinxStudioReference"
    info = {
        "CFBundleDevelopmentRegion": "en", "CFBundleExecutable": binary.name,
        "CFBundleIdentifier": "org.maclinx.studio-reference-workload",
        "CFBundleInfoDictionaryVersion": "6.0", "CFBundleName": "Maclinx Studio Reference Workload",
        "CFBundlePackageType": "APPL", "CFBundleShortVersionString": "0.1.0", "CFBundleVersion": "1",
        "LSMinimumSystemVersion": "11.0", "NSHighResolutionCapable": True,
        "NSPrincipalClass": "NSApplication",
        "CFBundleDocumentTypes": [{"CFBundleTypeName": "Maclinx Studio Project",
                                    "CFBundleTypeRole": "Editor", "CFBundleTypeExtensions": ["mxstudio"]}],
    }
    try:
        # A complete fresh tree prevents old resources from becoming an
        # accidental part of a newly reported package.
        with tempfile.TemporaryDirectory(prefix="studio-stage-", dir=output) as temporary:
            staged = Path(temporary) / bundle.name
            staged_binary = staged / "Contents/MacOS" / binary.name
            resources = staged / "Contents/Resources"
            staged_binary.parent.mkdir(parents=True)
            resources.mkdir(parents=True)
            shutil.copy2(output / "build/studio", staged_binary)
            if guest.run_stage(report, "sign-bundle-executable", [signing_tool, str(staged_binary)], output)["status"] != "passed":
                return finish()
            if guest.run_stage(report, "verify-bundle-signature", [checker, str(staged_binary)], output)["status"] != "passed":
                return finish()
            with (staged / "Contents/Info.plist").open("wb") as stream:
                plistlib.dump(info, stream, fmt=plistlib.FMT_XML, sort_keys=True)
            (resources / "Provenance.txt").write_text(
                "Maclinx Studio Reference Workload\n\n"
                "Original API validation application. Source: https://github.com/mirzotipi-wq/Maclinx\n"
                "No proprietary application code, assets, instruments or effects are included.\n"
                "Building this bundle does not establish successful GUI, audio or guest execution.\n",
                encoding="utf-8")
            shutil.copy2(guest.ROOT / "LICENSE", resources / "COPYING")
            if bundle.is_symlink() or bundle.is_file():
                bundle.unlink()
            elif bundle.exists():
                shutil.rmtree(bundle)
            staged.rename(bundle)
    except OSError as error:
        report["stages"].append({"stage": "package", "status": "failed", "reason": str(error)})
        report.update(status="failed")
        return finish()
    artifact = guest.record_artifact(report, binary, "signed-bundle-executable", 2)
    if artifact is None:
        return finish()
    report["bundle"] = {"path": str(bundle), "executable": str(binary),
                         "executable_sha256": hashlib.sha256(binary.read_bytes()).hexdigest(),
                         "info_plist": info, "signature_scope": "Ad hoc signature verified by darlingserver's code-directory/page checker; not notarization"}
    report["guest_execution"] = "not_performed"
    report["behavior_validated"] = False
    return finish()


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--guest-root", type=Path, default=Path("/usr/local/libexec/darling"))
    parser.add_argument("--clang", default="clang")
    parser.add_argument("--linker", default="ld64.lld")
    parser.add_argument("--signer", default="adhoc-sign")
    parser.add_argument("--signature-checker", default="adhoc-sign-check")
    args = parser.parse_args(argv)
    report = package(args.build_dir, args.guest_root, clang=args.clang, linker=args.linker,
                     signer=args.signer, signature_checker=args.signature_checker)
    print(json.dumps(report, indent=2))
    return 0 if report["status"] == "passed" else 2 if report["status"] == "blocked" else 1


if __name__ == "__main__":
    sys.exit(main())
