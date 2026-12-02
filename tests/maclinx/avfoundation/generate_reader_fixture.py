#!/usr/bin/env python3
"""Regenerate an original 513-frame lossless fixture; requires the FFmpeg CLI.

This checks the generated file by decoding with that tool, not with Maclinx.
The resulting bytes contain only arithmetic samples created here.
"""
import hashlib
from pathlib import Path
import shlex
import struct
import subprocess
import tempfile


def main():
    frames = 513
    samples = b"".join(
        struct.pack("<hh", (i % 257 - 128) * 128, ((i * 3) % 251 - 125) * 192)
        for i in range(frames)
    )
    with tempfile.TemporaryDirectory(prefix="maclinx-reader-fixture-") as directory:
        destination = Path(directory) / "arithmetic.flac"
        command = [
            "ffmpeg", "-hide_banner", "-loglevel", "error", "-f", "s16le",
            "-ar", "48000", "-ac", "2", "-i", "pipe:0", "-map_metadata", "-1",
            "-fflags", "+bitexact", "-flags:a", "+bitexact", "-c:a", "flac",
            "-compression_level", "8", "-metadata_header_padding", "0",
            str(destination),
        ]
        subprocess.run(command, input=samples, check=True, timeout=30)
        compressed = destination.read_bytes()
        decoded = subprocess.run(
            ["ffmpeg", "-hide_banner", "-loglevel", "error", "-i", str(destination),
             "-f", "s16le", "-acodec", "pcm_s16le", "pipe:1"],
            check=True, capture_output=True, timeout=30,
        ).stdout
        if decoded != samples:
            raise RuntimeError("Generated lossless fixture does not preserve its original samples")
    target = Path(__file__).with_name("reader_flac_fixture.h")
    lines = [
        "/* Original arithmetic samples encoded losslessly by generate_reader_fixture.py.",
        " * No external recording or application data. SPDX-License-Identifier: GPL-3.0-or-later */",
        "enum { ReaderFLACFrames = 513 };",
        "static const unsigned char readerFLAC[] = {",
    ]
    for offset in range(0, len(compressed), 16):
        lines.append("    " + ", ".join(f"0x{x:02x}" for x in compressed[offset:offset+16]) + ",")
    lines.append("};")
    target.write_text("\n".join(lines) + "\n")
    print("command:", shlex.join(command))
    print("fixture_bytes:", len(compressed))
    print("fixture_sha256:", hashlib.sha256(compressed).hexdigest())
    print("original_pcm_sha256:", hashlib.sha256(samples).hexdigest())
    print("PASS original fixture roundtrip through host FFmpeg only")


if __name__ == "__main__":
    main()
