#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Check the bitstreams used for Iris texture readback on the build host."""
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path

from uke_video_samples import generate


def decode(muxer: str, stream: bytes) -> bytes:
    return subprocess.run(
        ["ffmpeg", "-nostdin", "-loglevel", "error", "-xerror", "-hwaccel", "none",
         "-f", muxer, "-i", "-", "-fps_mode", "passthrough", "-pix_fmt", "nv12",
         "-f", "rawvideo", "-"],
        input=stream, stdout=subprocess.PIPE, check=True,
    ).stdout


class VideoSamples(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        work = tempfile.TemporaryDirectory()
        cls.addClassCleanup(work.cleanup)
        cls.root = Path(work.name)
        generate(cls.root)

    def test_decoder_reuse(self):
        for codec in ("h264", "hevc"):
            with self.subTest(codec=codec):
                paths = [self.root / f"{name}.{codec}" for name in ("frame", "frame1", "frame2")]
                inputs = [p.read_bytes() for p in paths]
                frames = [p.with_suffix(f".{codec}.nv12").read_bytes() for p in paths]
                self.assertEqual(len(set(frames)), 3)
                for frame in frames:
                    self.assertEqual(len(frame), 128 * 128 * 3 // 2)
                # Exercise exactly the submission order of --pipeline in one
                # decoder, including the repeated key frame after ring setup.
                order = [0, 0, 1, 2, 1, 2, 0, 2, 0, 1]
                result = decode(codec, b"".join(inputs[i] for i in order))
                self.assertEqual(result, b"".join(frames[i] for i in order))

    def test_vp9_raw_frame(self):
        # The hardware consumes raw VP9. Rebuild IVF only for the host decoder.
        frame = (self.root / "frame.vp9").read_bytes()
        ivf = struct.pack("<4sHH4sHHIIII", b"DKIF", 0, 32, b"VP90", 128, 128, 1, 1, 1, 0)
        actual = decode("ivf", ivf + struct.pack("<IQ", len(frame), 0) + frame)
        self.assertEqual(len(actual), 128 * 128 * 3 // 2)
        self.assertEqual(actual, (self.root / "frame.vp9.nv12").read_bytes())


if __name__ == "__main__":
    unittest.main()
