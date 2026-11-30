#!/usr/bin/env python3
"""
gen_dual_gpt.py - Generate Qualcomm ABL-compatible Dual-Boot gpt_both0.bin
for Xiaomi Pad 6S Pro 12.4 (sheng, SM8550, UFS 4.0 4096-byte logical sectors).

Preserves official partitions 1..28 (including super, devinfo, misc, frp, etc.)
bit-for-bit (matching official OS3.0.303.0 gpt_both0.bin Type GUIDs, Unique
GUIDs, Disk GUID, attributes, and npe=32), shrinks ONLY partition 29
(userdata), and appends:
  - part 30: winesp   (300 MiB, EFI System Partition)
  - part 31: winstage (9 GiB,   Microsoft Basic Data, WinPE staging)
  - part 32: win11    (N GiB,   Microsoft Basic Data, Windows 11 NTFS)

Flashed directly via `fastboot flash partition:0 gpt_both0.bin` in 0.05s on
macOS, Linux, and Windows (HyperOS 1/2/3 compatible, no staging Linux needed!).
"""
from __future__ import annotations

import argparse
import struct
import uuid
import zlib
from pathlib import Path

LBS = 4096

# Official sheng LUN 0 (sda) Disk GUID & partitions 1..28 from OS3.0.303.0 gpt_both0.bin
# Tuple: (name, type_guid_le_hex, unique_guid_le_hex, first_lba, last_lba, attrs)
OFFICIAL_DISK_GUID = "203a5f99a46dd84974f081102ac5646e"

OFFICIAL_PARTS_1_28 = [
    ("switch",          "f7fe4a6a3f0d3a458a486373f67ffff0", "ad679f6c46e9f9a4e88905045768c1c7",      6,       7, 0x0000000000000000),
    ("ssd",             "42e7862c5e74dd4fbfd8b6a7ac638772", "829adb03a099f5cd0012bda0a1b20e74",      8,      15, 0x0000000000000000),
    ("dbg",             "3bb6007b10db444ab54414d344f55dac", "eb5240a995528e0f7f086f86ee787b26",     16,      23, 0x0000000000000000),
    ("bk01",            "9010cc60f11f29439fba7aa104f27f2b", "40cec445cff9385ea1891b4f2c7a2a1c",     24,      31, 0x0000000000000000),
    ("bk02",            "3096c6a2b18b8c4a9d9f38ab1d15c06c", "4aa2e3393d7506914f8bce0aba0505d4",     32,      63, 0x0000000000000000),
    ("bk03",            "deb8e553a6c66747875f6b72ecbed0b0", "cc0ffce7aec70fb24414951aa5544208",     64,     127, 0x0000000000000000),
    ("bk04",            "41bfae30dbc0614fb467c454efbe20c4", "0f45c772e027ae7eb8d0e9a4e5d1751f",    128,     255, 0x0000000000000000),
    ("keystore",        "29407dde5b0fc841ae7ef6c023a02b33", "85b47a47fea4836938ca34d1081a816d",    256,     383, 0x0000000000000000),
    ("frp",             "4d2db791e071bf4c9b8e236381cff17a", "581c952f9f3e5a62de250432253e6c06",    384,     511, 0x0000000000000000),
    ("countrycode",     "4ea974aed5a7734a87c72a624e5c2733", "63a12d2ad160afc1130fd14e05ca441b",    512,    1023, 0x0000000000000000),
    ("misc",            "1fc9ac827c35684a9c8f689e1b1a23a1", "ec9a04cd7167bca82be0062e03fb2e04",   1024,    2047, 0x0000000000000000),
    ("bk05",            "7d568a142fd9054eb2d0d425171c07db", "4d0776a39a1ce41ef1a37a0709268a4b",   2048,    4095, 0x0000000000000000),
    ("logfs",           "eb3003bc10345149a61703898dbe3372", "8e3138c7bf95ac78305e1d32c4875e96",   4096,    6143, 0x0000000000000000),
    ("ffu",             "252b7e7c2cd52948ba6e76408df1b3cf", "b1d251cc877789ec987f471307068b53",   6144,    8191, 0x0000000000000000),
    ("devinfo",         "f4dcad655c0c9a4dac2dd90b5cbfcd03", "444c4b9275278024331d20b0e378f380",   8192,   12287, 0x1000000000000000),
    ("metadata",        "c9988a9810292341aaec1cf6b1bc28f9", "08b3c1dce2dade03bab8ed0ba6907b4d",  12288,   28671, 0x0000000000000000),
    ("mtdblk",          "5e015d7655f0214fa74174914a7a924d", "c4752068ffb6e75bd590d453fb127e17",  28672,   36863, 0x0000000000000000),
    ("blackbox",        "37948e04113cd54ea9c12c3f42e1383a", "a8a1524d83cb2f9dff7156a1fa675af9",  36864,   76287, 0x0000000000000000),
    ("oops",            "1f7549c5510a3443a85e7d3f4fdb3127", "e06264aa1dc86dd2638b65877df15d29",  76288,   80383, 0x0000000000000000),
    ("rawdump",         "23b3c966fcf7b648bf966f32e335a428", "b06b202fc295b2efdd03d0761b6bfd6b",  80384,  157183, 0x0000000000000000),
    ("bk010",           "2fcae51842a68b4882d396e444258252", "2ffb403789b93f4e68c85cc2b8e71759", 157184,  163839, 0x1000000000000000),
    ("vbmeta_system_a", "9d8544136a3a144ca3169e696b3a5400", "3e8087d15d1012583d589672478fd0ec", 163840,  163871, 0x1000000000000000),
    ("vbmeta_system_b", "53b83afe665b4a4dbf858d90af1c2c4a", "a01638b02e00c1f2acb3d8877a8272b8", 163872,  163903, 0x1000000000000000),
    ("mem",             "ed8418427bc8424e8a93dba45eff4f5c", "e61330e1b675ab46334f6f405e6fea92", 163904,  164927, 0x1000000000000000),
    ("opconfig",        "ceb49066e9701748b9f125d64d888357", "0c3563c25c0bc777404d2ee25040b1cd", 164928,  170047, 0x0000000000000000),
    ("mbnconfig",       "fca86ad9973be6d9144795a39ca79ec3", "f3d0ab1d72cf90d06746ad1c8e2cd6f7", 170048,  178239, 0x0000000000000000),
    ("rescue",          "94c6945571c85f4b90b1690a6f68e0f7", "e022a33589fc234053e4e6052bc304ef", 178240,  211007, 0x0000000000000000),
    ("super",           "e12da189415eb34c8b4cb1441eb5da38", "be5a5a11876ac7110aec4cd11ecd4209", 211008, 3094591, 0x0000000000000000),
]

USERDATA_FIRST_LBA  = 3094592
USERDATA_TYPE_HEX   = "e6e7811b0df59b41a7392aeef8da3335"  # Official OS3.0.303.0 userdata Type GUID (LE)
USERDATA_UNIQUE_HEX = "b0bce2c953570955c8b0f265db7e5fff"  # Official OS3.0.303.0 userdata Unique GUID (LE)
ESP_TYPE_HEX        = "28732ac11ff8d211ba4b00a0c93ec93b"  # C12A7328-F81F-11D2-BA4B-00A0C93EC93B
BASIC_TYPE_HEX      = "a2a0d0ebe5b9334487c068b6b72699c7"  # EBD0A0A2-B9E5-4433-87C0-68B6B72699C7


def build_gpt_both0(userdata_bytes: int, win_gb: int, out_path: Path) -> None:
    u_sectors = userdata_bytes // LBS
    last_usable = USERDATA_FIRST_LBA + u_sectors - 1
    total_lba = last_usable + 6  # 1 backup header + 4 backup entry sectors + 1

    esp_sec   = (300 * 1024 * 1024) // LBS        # 300 MiB (>65525 4K clusters for Windows FAT32)
    stage_sec = (9 * 1024 * 1024 * 1024) // LBS   # 9 GiB
    win_sec   = (win_gb * 1024 * 1024 * 1024) // LBS
    min_and   = (16 * 1024 * 1024 * 1024) // LBS
    need_sec  = esp_sec + stage_sec + win_sec
    if u_sectors < need_sec + min_and:
        raise ValueError(f"userdata too small ({u_sectors * LBS // (1024**3)} GiB) for {win_gb} GiB Windows + 9 GiB stage + 16 GiB Android!")

    new_u_last  = ((last_usable - need_sec) // 256) * 256 - 1
    esp_first   = new_u_last + 1
    esp_last    = esp_first + esp_sec - 1
    stage_first = esp_last + 1
    stage_last  = stage_first + stage_sec - 1
    win_first   = stage_last + 1
    win_last    = last_usable

    all_parts = list(OFFICIAL_PARTS_1_28) + [
        ("userdata", USERDATA_TYPE_HEX, USERDATA_UNIQUE_HEX, USERDATA_FIRST_LBA, new_u_last, 0),
        ("winesp",   ESP_TYPE_HEX,      uuid.uuid5(uuid.NAMESPACE_DNS, "sheng.lun0.winesp").bytes_le.hex(),   esp_first,   esp_last,   0),
        ("winstage", BASIC_TYPE_HEX,    uuid.uuid5(uuid.NAMESPACE_DNS, "sheng.lun0.winstage").bytes_le.hex(), stage_first, stage_last, 0),
        ("win11",    BASIC_TYPE_HEX,    uuid.uuid5(uuid.NAMESPACE_DNS, "sheng.lun0.win11").bytes_le.hex(),    win_first,   win_last,   0),
    ]
    assert len(all_parts) == 32

    # Protective MBR (LBA 0)
    mbr = bytearray(LBS)
    mbr[446:462] = struct.pack("<B3sB3sII", 0x00, b"\x00\x02\x00", 0xEE, b"\xFF\xFF\xFF", 1, min(total_lba - 1, 0xFFFFFFFF))
    mbr[510:512] = b"\x55\xAA"

    # Match official OS3.0.303.0 gpt_both0.bin: npe=32 (4096 bytes = 1 sector of entries,
    # padded with 3 zero sectors to 4 sectors = 16384 bytes so gpt_both0.bin = 45056 bytes).
    num_ent = 32
    ent_sz = 128
    entries = bytearray(num_ent * ent_sz)
    for idx, (name, t_hex, u_hex, flba, llba, attrs) in enumerate(all_parts):
        o = idx * ent_sz
        entries[o:o+16] = bytes.fromhex(t_hex)
        entries[o+16:o+32] = bytes.fromhex(u_hex)
        struct.pack_into("<QQQ", entries, o + 32, flba, llba, attrs)
        nb = name.encode("utf-16le")
        entries[o+56:o+56+len(nb)] = nb

    ent_crc = zlib.crc32(entries) & 0xFFFFFFFF
    entries_4sec = bytes(entries) + b"\x00" * (3 * LBS)
    disk_guid = bytes.fromhex(OFFICIAL_DISK_GUID)

    def make_hdr(my_lba: int, alt_lba: int, ent_lba: int) -> bytes:
        h = bytearray(LBS)
        struct.pack_into(
            "<8sIIIIQQQQ16sQIII",
            h, 0,
            b"EFI PART", 0x00010000, 92, 0, 0,
            my_lba, alt_lba, 6, last_usable,
            disk_guid, ent_lba, num_ent, ent_sz, ent_crc,
        )
        struct.pack_into("<I", h, 16, zlib.crc32(h[0:92]) & 0xFFFFFFFF)
        return bytes(h)

    pri_hdr = make_hdr(1, total_lba - 1, 2)
    bak_hdr = make_hdr(total_lba - 1, 1, total_lba - 5)

    # gpt_both0.bin = Protective MBR (1) + Primary Header (1) + Primary Entries (4) + Backup Entries (4) + Backup Header (1) = 11 sectors = 45056 bytes
    blob = bytes(mbr) + pri_hdr + entries_4sec + entries_4sec + bak_hdr
    assert len(blob) == 11 * LBS == 45056
    out_path.write_bytes(blob)
    print(f"[OK] Generated {out_path} (45,056 bytes, 4K LBA, parts 1..28 preserved):")
    print(f"  part29 userdata : {USERDATA_FIRST_LBA}..{new_u_last} ({(new_u_last - USERDATA_FIRST_LBA + 1) * LBS // (1024**3)} GiB)")
    print(f"  part30 winesp   : {esp_first}..{esp_last} (300 MiB)")
    print(f"  part31 winstage : {stage_first}..{stage_last} (9 GiB)")
    print(f"  part32 win11    : {win_first}..{win_last} ({(win_last - win_first + 1) * LBS // (1024**3)} GiB)")


def main() -> int:
    ap = argparse.ArgumentParser(description="Generate Dual-Boot gpt_both0.bin for fastboot flash partition:0")
    ap.add_argument("--userdata-size", required=True, help="Hex or int bytes of current userdata partition (from fastboot getvar partition-size:userdata)")
    ap.add_argument("--win-gb", type=int, default=64, help="Windows 11 partition size in GiB (default 64)")
    ap.add_argument("--out", type=Path, required=True, help="Output gpt_both0.bin path")
    args = ap.parse_args()
    u_bytes = int(args.userdata_size, 0)
    build_gpt_both0(u_bytes, args.win_gb, args.out)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
