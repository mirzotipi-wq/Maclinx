#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Opt-in diagnostics for original Maclinx compatibility workloads."""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import sys

from inventory import model


ROOT = Path(__file__).resolve().parents[2]
DEFAULT_INVENTORY = Path(__file__).resolve().parent / "inventory/capabilities.json"


def _json_file(path):
    return json.loads(Path(path).read_text(encoding="utf-8"))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, help="write a JSON report; otherwise print it")
    commands = parser.add_subparsers(dest="command", required=True)
    inventory = commands.add_parser("inventory", help="validate and inspect the evidence inventory")
    inventory.add_argument("--source", type=Path, default=DEFAULT_INVENTORY)
    inventory.add_argument("--check-paths", action="store_true", help="requires the evidence submodules")
    inventory.add_argument("--rank", action="store_true")
    delta = commands.add_parser("compare", help="compare inventory or captured-log JSON reports")
    delta.add_argument("kind", choices=("inventory", "events"))
    delta.add_argument("before", type=Path)
    delta.add_argument("after", type=Path)
    macho = commands.add_parser("macho", help="inspect original thin/universal Mach-O metadata")
    macho.add_argument("file", type=Path)
    macho.add_argument("--arch", default="x86_64")
    macho.add_argument("--root", type=Path, help="explicit guest filesystem root for dependencies")
    macho.add_argument("--guest-path", help="absolute path of this image inside the guest")
    macho.add_argument("--executable-path", help="guest main executable path, defaults to --guest-path")
    events = commands.add_parser("events", help="classify a captured synthetic-workload log")
    events.add_argument("file", type=Path)
    wav = commands.add_parser("audio", help="analyze actual PCM from a WAV file")
    wav.add_argument("file", type=Path)
    wav.add_argument("--tone", type=float, help="known generated tone frequency in Hz")
    wav.add_argument("--reference", type=Path, help="index-aligned reference WAV")
    wav.add_argument("--max-step", type=float, help="caller-selected continuity threshold")
    callbacks = commands.add_parser("callbacks", help="analyze timestamp/frame data from JSON")
    callbacks.add_argument("file", type=Path)
    commands.add_parser("graphics", help="observe host display/GPU prerequisites without rendering")
    args = parser.parse_args(argv)
    try:
        if args.command == "inventory":
            document = model.load(args.source, ROOT if args.check_paths else None)
            result = {"schema_version": 1, "kind": "work_priorities", "priorities": model.prioritize(document)} if args.rank else document
        elif args.command == "compare":
            before, after = _json_file(args.before), _json_file(args.after)
            if args.kind == "inventory":
                result = model.compare(before, after)
            else:
                from diagnostics.events import compare_events
                result = compare_events(before, after)
        elif args.command == "macho":
            from diagnostics.macho import inspect_macho, resolve_dependencies
            result = inspect_macho(args.file, arch=args.arch)
            if args.root:
                if not args.guest_path:
                    raise ValueError("--root requires --guest-path; host path guessing is not permitted")
                result["dependency_resolution"] = resolve_dependencies(
                    result, root=args.root, loader_path=args.guest_path,
                    executable_path=args.executable_path or args.guest_path)
            elif args.guest_path or args.executable_path:
                raise ValueError("guest paths require --root")
        elif args.command == "events":
            from diagnostics.events import analyze_events
            result = analyze_events(args.file.read_text(encoding="utf-8", errors="replace"))
        elif args.command == "audio":
            from diagnostics.audio import analyze_wav
            result = analyze_wav(args.file, expected_tone_hz=args.tone,
                                 reference_path=args.reference, max_step=args.max_step)
        elif args.command == "graphics":
            from diagnostics.graphics import collect_graphics_environment
            result = collect_graphics_environment()
        else:
            from diagnostics.audio import analyze_callbacks
            payload = _json_file(args.file)
            if not isinstance(payload, dict):
                raise ValueError("callback input must be a JSON object")
            permitted = {"timestamps_ns", "frame_counts", "sample_rate", "requested_buffer_frames"}
            if "timestamps_ns" not in payload or set(payload) - permitted:
                raise ValueError("callback JSON needs timestamps_ns and only documented optional fields")
            result = analyze_callbacks(**payload)
        output = json.dumps(result, indent=2, sort_keys=True, allow_nan=False) + "\n"
        if args.output:
            # Refuse implicit directory creation: the caller chooses the report location.
            args.output.write_text(output, encoding="utf-8")
        else:
            sys.stdout.write(output)
        return 0
    except (OSError, ValueError, TypeError, OverflowError, RecursionError) as error:
        detail = error.to_dict() if hasattr(error, "to_dict") else {"message": str(error)}
        sys.stderr.write(json.dumps({"kind": "diagnostic_error", "command": args.command,
                                     "error": detail}, allow_nan=False) + "\n")
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
