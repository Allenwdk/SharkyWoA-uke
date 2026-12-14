#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Produce a single key frame per SM7675 codec and a software-decoded NV12 reference."""
import argparse
from pathlib import Path
import struct
import subprocess


def ffmpeg(*args: str) -> bytes:
    return subprocess.check_output(["ffmpeg", "-nostdin", "-loglevel", "error", *args])


def generate(directory: Path) -> None:
    directory.mkdir(parents=True, exist_ok=True)
    for name, encoder, muxer, flags in (
        ("h264", "libx264", "h264", ["-x264-params", "keyint=1:bframes=0"]),
        ("hevc", "libx265", "hevc", ["-x265-params", "keyint=1:bframes=0:pools=none:log-level=error"]),
        ("vp9", "libvpx-vp9", "ivf", ["-lossless", "1", "-lag-in-frames", "0"]),
    ):
        encoded = ffmpeg("-f", "lavfi", "-i", "testsrc2=size=128x128:rate=1",
                         "-pix_fmt", "yuv420p", "-frames:v", "1", "-threads", "1",
                         "-c:v", encoder, *flags, "-f", muxer, "-")
        path = directory / f"frame.{name}"
        # Use the original IVF stream for libavcodec. Iris takes the raw VP9 frame.
        if name == "vp9":
            if (len(encoded) <= 44 or encoded[:4] != b"DKIF" or encoded[8:12] != b"VP90"
                    or struct.unpack_from("<H", encoded, 6)[0] != 32
                    or struct.unpack_from("<I", encoded, 32)[0] != len(encoded) - 44):
                raise ValueError("Expected an IVF stream containing one VP9 frame")
            path.write_bytes(encoded[44:])
        else:
            path.write_bytes(encoded)
        reference = subprocess.run(
            ["ffmpeg", "-nostdin", "-loglevel", "error", "-hwaccel", "none", "-f", muxer,
             "-i", "-", "-frames:v", "1", "-pix_fmt", "nv12", "-f", "rawvideo", "-"],
            input=encoded, stdout=subprocess.PIPE, check=True,
        ).stdout
        if len(reference) != 128 * 128 * 3 // 2:
            raise ValueError(f"Unexpected {name} software decode size {len(reference)}")
        path.with_suffix(f".{name}.nv12").write_bytes(reference)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    generate(parser.parse_args().output)
