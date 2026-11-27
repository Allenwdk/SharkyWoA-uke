#!/usr/bin/env python3
"""
build_debug_linux_v2.py - Repack a minimal unattended Linux deploy/debug boot image
with Android Boot Image header_version=2 so Xiaomi Pad 6S Pro (sheng) ABL accepts
`fastboot boot` reliably without Load Error.
"""
import argparse
import struct
from pathlib import Path

def repack_v0_to_v2(src_img: Path, out_img: Path, extra_cmdline: str = "") -> None:
    blob = src_img.read_bytes()
    if blob[:8] != b"ANDROID!":
        raise ValueError("Input is not an Android boot image")
    ksize, kaddr, rsize, raddr, ssize, saddr, tags, page, ver, os_ver = struct.unpack_from("<10I", blob, 8)
    align = lambda n: (n + page - 1) // page * page
    k_off = page
    r_off = k_off + align(ksize)
    kernel = blob[k_off:k_off + ksize]
    ramdisk = blob[r_off:r_off + rsize] if rsize else b""

    # Fix ramdisk overlap (put ramdisk at 0x02000000) & set header_version = 2 + valid os_version
    new_raddr = 0x02000000
    new_os_ver = os_ver if os_ver else 0x1C00018B  # Android 14 / 2024-03 patch level
    orig_cmd = blob[64:576].rstrip(b"\x00").decode("ascii", errors="ignore")
    cmd = (orig_cmd + " " + extra_cmdline).strip().encode("ascii")
    if len(cmd) >= 512:
        raise ValueError("cmdline too long")

    hdr = bytearray(page)
    hdr[0:8] = b"ANDROID!"
    struct.pack_into(
        "<10I", hdr, 8,
        ksize, kaddr, rsize, new_raddr, 0, 0, tags, page, 2, new_os_ver
    )
    hdr[64:64 + len(cmd)] = cmd
    # v2 header_size = 1660 bytes at offset 1632, dtb_size = 0 (appended to kernel)
    struct.pack_into("<I", hdr, 1632, 1660)

    out = bytearray(hdr)
    out += kernel + b"\x00" * (align(ksize) - ksize)
    if rsize:
        out += ramdisk + b"\x00" * (align(rsize) - rsize)
    out_img.parent.mkdir(parents=True, exist_ok=True)
    out_img.write_bytes(out)
    print(f"[OK] Built header_version=2 boot image: {out_img} ({len(out):,} bytes, ksize=0x{ksize:x}, rsize=0x{rsize:x})")

if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--src", required=True, type=Path)
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("--append", default="")
    args = ap.parse_args()
    repack_v0_to_v2(args.src, args.out, args.append)
