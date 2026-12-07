#!/usr/bin/env python3
"""Build offline Windows 11 ARM64 media using SharkyWoA's WIM and FAT packaging."""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import shutil
import struct
import subprocess
import tempfile
import tomllib
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def find_tool(*names: str) -> str:
    for name in names:
        if path := shutil.which(name):
            return path
    raise ValueError(f"Install one of these commands: {', '.join(names)}")


def media_entry(root: Path, *parts: str) -> Path:
    for part in parts:
        matches = [path for path in root.iterdir() if path.name.casefold() == part.casefold()]
        if len(matches) != 1:
            raise ValueError(f"Expected one {part} under {root}")
        root = matches[0]
    return root


def wim_metadata(wimlib: str, wim: Path) -> list[ET.Element]:
    xml = subprocess.check_output([wimlib, "info", str(wim), "--xml"])
    return ET.fromstring(xml).findall("IMAGE")


def choose_image(wimlib: str, image: Path, config: dict, index: int | None) -> ET.Element:
    edition = config["edition"].casefold()
    candidates = []
    for entry in wim_metadata(wimlib, image):
        if index is not None:
            match = entry.attrib["INDEX"] == str(index)
        else:
            match = entry.findtext("WINDOWS/EDITIONID", "").casefold() == edition
        if match:
            candidates.append(entry)
    if len(candidates) != 1:
        raise ValueError(f"Expected one matching install image (edition {edition}, index {index})")
    entry = candidates[0]
    if (
        entry.findtext("WINDOWS/ARCH") != "12"
        or entry.findtext("WINDOWS/VERSION/BUILD") != str(config["build"])
    ):
        raise ValueError(f"Install image must be Windows {config['version']} ARM64 ({config['build']})")
    return entry


def boot_index(wimlib: str, wim: Path) -> str:
    info = subprocess.check_output([wimlib, "info", str(wim)], text=True)
    match = re.search(r"^Boot Index:\s*([1-9]\d*)\s*$", info, re.MULTILINE)
    if not match:
        raise ValueError(f"Missing boot index in {wim}")
    index = match[1]
    if not any(entry.attrib["INDEX"] == index and entry.findtext("WINDOWS/ARCH") == "12"
               for entry in wim_metadata(wimlib, wim)):
        raise ValueError(f"WinPE boot index {index} must be ARM64")
    return index


def verify_bundle(bundle: Path, revision: str, pe_only: bool) -> str:
    manifest = json.loads((bundle / "driver-pack.json").read_text(encoding="utf-8"))
    if manifest["revision"] != revision:
        raise ValueError("Driver pack revision differs from components.toml")
    if not manifest["test_signed"] or not (bundle / "UkeTestRoot.cer").is_file():
        raise ValueError("WinPE packaging requires a signed Uke driver pack")
    profile = manifest.get("profile", "full")
    if profile not in ("full", "ufs-probe") or (profile == "ufs-probe" and not pe_only):
        raise ValueError("The UFS probe pack requires --pe-only")
    files = {path.relative_to(bundle).as_posix(): path for path in bundle.rglob("*")
             if path.is_file() and path != bundle / "driver-pack.json"}
    hashes = manifest["sha256"]
    if files.keys() != hashes.keys():
        raise ValueError("Driver pack files differ from its manifest")
    for name, path in files.items():
        with path.open("rb") as stream:
            if hashlib.file_digest(stream, "sha256").hexdigest() != hashes[name]:
                raise ValueError(f"Driver pack hash mismatch: {name}")
    for package in manifest["packages"]:
        inf = Path(package)
        if f"drivers/{inf.stem}/{inf.name}" not in files:
            raise ValueError(f"Driver pack is missing {inf.name}")
    if "drivers/uke_ufs/uke_ufs.inf" not in files:
        raise ValueError("Driver pack is missing the WinPE storage driver")
    return profile


def extract_iso(iso: Path, media: Path, pe_only: bool) -> None:
    """Extract the boot and installation files from the ISO without mounting it."""
    sevenzip = find_tool("7z", "7zz", "7za")
    files = ["boot", "efi", "bootmgr.efi", "sources/boot.wim"]
    if not pe_only:
        files.extend(("sources/install.wim", "sources/install.esd"))
    subprocess.run([sevenzip, "x", "-y", f"-o{media}", str(iso), *files], check=True)


def export_media(wimlib: str, media: Path, output: Path, config: dict,
                 index: int | None, pe_only: bool) -> dict:
    efi_boot = media_entry(media, "efi", "boot", "bootaa64.efi")
    if not efi_boot.is_file():
        raise ValueError(f"Missing ARM64 EFI fallback loader: {efi_boot}")
    for name in ("boot", "efi"):
        shutil.copytree(media_entry(media, name), output / name)
    try:
        bootmgr = media_entry(media, "bootmgr.efi")
    except ValueError:
        pass
    else:
        shutil.copyfile(bootmgr, output / "bootmgr.efi")

    sources = output / "sources"
    sources.mkdir()
    shutil.copyfile(media_entry(media, "sources", "boot.wim"), sources / "boot.wim")
    if pe_only:
        return {}

    try:
        install = media_entry(media, "sources", "install.wim")
    except ValueError:
        install = media_entry(media, "sources", "install.esd")
    entry = choose_image(wimlib, install, config, index)
    with tempfile.TemporaryDirectory(dir=output.parent) as temp:
        selected = Path(temp) / "install.wim"
        subprocess.run([wimlib, "export", str(install), entry.attrib["INDEX"],
                        str(selected), "--compress=LZX"], check=True)
        subprocess.run([wimlib, "split", str(selected), str(sources / "install.swm"), "3500"],
                       check=True)
    return {"source_index": int(entry.attrib["INDEX"]), "split_index": 1,
            "edition": entry.findtext("WINDOWS/EDITIONID"), "name": entry.findtext("NAME")}


def cert_registry(certificate: Path) -> str:
    der = certificate.read_bytes()
    sha1 = hashlib.sha1(der).hexdigest().upper()
    properties = ((3, bytes.fromhex(sha1)), (4, hashlib.md5(der).digest()),
                  (107, hashlib.sha256(der).digest()), (32, der))
    blob = b"".join(struct.pack("<III", prop, 1, len(data)) + data for prop, data in properties)
    encoded = ",".join(f"{byte:02x}" for byte in blob)
    lines = ["Windows Registry Editor Version 5.00", ""]
    for store in ("ROOT", "TrustedPublisher"):
        lines.extend([
            rf"[HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\SystemCertificates\{store}\Certificates\{sha1}]",
            '"Blob"=hex:' + encoded, "",
        ])
    return "\r\n".join(lines)


def inject_winpe(wimlib: str, output: Path, bundle: Path | None, test_bcd: Path | None) -> None:
    wim = output / "sources" / "boot.wim"
    index = boot_index(wimlib, wim)
    with tempfile.TemporaryDirectory(dir=output.parent) as temp:
        staging = Path(temp)
        probe = staging / "probe"
        probe.mkdir()
        content = (ROOT / "installer" / "WinUkeProbe.cmd").read_text(encoding="ascii")
        (probe / "WinUkeProbe.cmd").write_bytes(content.replace("\n", "\r\n").encode("ascii"))
        config = staging / "winpeshl.ini"
        config.write_bytes(b'[LaunchApps]\r\n%SYSTEMDRIVE%\\Windows\\System32\\cmd.exe, "/c X:\\WinUke\\WinUkeProbe.cmd"\r\n')
        commands = ""
        if bundle is not None:
            shutil.copytree(bundle / "drivers", probe / "drivers")
            ufs = probe / "drivers/uke_ufs/uke_ufs.sys"
            with ufs.open("rb") as stream:
                digest = hashlib.file_digest(stream, "sha256").hexdigest()
            (probe / "UkeUfsBuild.txt").write_bytes(f"UFS driver SHA-256: {digest}\r\n".encode("ascii"))
            certificate = bundle / "UkeTestRoot.cer"
            (probe / "UkeTestRoot.reg").write_bytes(cert_registry(certificate).encode("utf-16"))
            # wimlib merges directories on add. Replace our managed driver tree
            # so a reused boot.wim cannot retain an older or differently laid out package.
            commands = 'delete --force --recursive "/WinUke/drivers"\n'
        commands += f'add "{probe}" "/WinUke"\nadd "{config}" "/Windows/System32/winpeshl.ini"\n'
        subprocess.run([wimlib, "update", str(wim), index], input=commands, text=True, check=True)
        subprocess.run([wimlib, "verify", str(wim)], check=True)
    if test_bcd is not None:
        shutil.copyfile(test_bcd, media_entry(output, "efi", "microsoft", "boot", "bcd"))


def raw_to_android_sparse(src_path: Path, dst_path: Path, blk_sz: int = 4096, max_raw_blks: int = 16384) -> None:
    """Convert raw FAT32 image to Android sparse image (0xED26FF3A) with <=64 MiB chunks (zero external deps)."""
    file_sz = src_path.stat().st_size
    total_blks = (file_sz + blk_sz - 1) // blk_sz
    zero_blk = b"\x00" * blk_sz
    chunks = 0
    zero_run = 0
    raw_buf = bytearray()

    with open(src_path, "rb") as fin, open(dst_path, "wb") as fout:
        fout.write(b"\x00" * 28)

        def flush_raw() -> None:
            nonlocal chunks
            if not raw_buf:
                return
            nblks = len(raw_buf) // blk_sz
            fout.write(struct.pack("<HHII", 0xCAC1, 0, nblks, 12 + len(raw_buf)))
            fout.write(raw_buf)
            raw_buf.clear()
            chunks += 1

        def flush_zero() -> None:
            nonlocal chunks, zero_run
            if not zero_run:
                return
            # MUST use CHUNK_TYPE_FILL (0xCAC2, fill_val=0) instead of DONT_CARE (0xCAC3)!
            # DONT_CARE skips writing blocks on UFS, leaving stale garbage in zero-filled pages
            # of BCD, boot.sdi, boot.wim, and FAT32 tables.
            fout.write(struct.pack("<HHIII", 0xCAC2, 0, zero_run, 16, 0))
            zero_run = 0
            chunks += 1

        slice_sz = 4 * 1024 * 1024
        done = 0
        while done < file_sz:
            data = fin.read(slice_sz)
            if not data:
                break
            if len(data) % blk_sz:
                data += b"\x00" * (blk_sz - (len(data) % blk_sz))
            if data == b"\x00" * len(data):
                flush_raw()
                zero_run += len(data) // blk_sz
            else:
                for off in range(0, len(data), blk_sz):
                    blk = data[off:off + blk_sz]
                    if blk == zero_blk:
                        flush_raw()
                        zero_run += 1
                    else:
                        flush_zero()
                        raw_buf.extend(blk)
                        if len(raw_buf) // blk_sz >= max_raw_blks:
                            flush_raw()
            done += len(data)
        flush_raw()
        flush_zero()

        fout.seek(0)
        fout.write(struct.pack("<IHHHHIIII", 0xED26FF3A, 1, 0, 28, 12, blk_sz, total_blks, chunks, 0))
    print(f"[OK] Built Android sparse staging image: {dst_path} ({dst_path.stat().st_size // (1024*1024)} MiB, chunks={chunks})")


def build_fat32_stage_image(payload: Path, image: Path, sector_size: int, stage_mib: int) -> None:
    mkfs = find_tool("mkfs.fat", "mkfs.vfat")
    mcopy = find_tool("mcopy")
    files = [path for path in payload.rglob("*") if path.is_file()]
    max_fat_file = (1 << 32) - 1
    if oversize := [path for path in files if path.stat().st_size > max_fat_file]:
        raise ValueError(f"FAT32 file exceeds 4 GiB: {oversize[0]}")
    minimum_mib = max(512, sum(path.stat().st_size for path in files) // (1 << 20) + 256)
    if stage_mib and stage_mib < minimum_mib:
        raise ValueError(f"Stage needs at least {minimum_mib} MiB")
    with tempfile.TemporaryDirectory(dir=image.parent) as temp:
        raw = Path(temp) / "winstage.raw"
        with raw.open("wb") as disk:
            disk.truncate((stage_mib or minimum_mib) << 20)
        subprocess.run([mkfs, "-F", "32", "-S", str(sector_size), "-s", "1",
                        "-n", "WINSTAGE", str(raw)], check=True)
        for entry in sorted(payload.iterdir()):
            subprocess.run([mcopy, "-i", str(raw), "-s", str(entry), "::/"], check=True)
        sparse = Path(temp) / "winstage.img"
        raw_to_android_sparse(raw, sparse, blk_sz=sector_size)
        sparse.replace(image)


def main() -> None:
    parser = argparse.ArgumentParser(description="Package Windows 11 26H2 ARM64 media for Uke")
    media_source = parser.add_mutually_exclusive_group(required=True)
    media_source.add_argument("--iso", type=Path)
    media_source.add_argument("--media", type=Path, help="An extracted ARM64 ISO")
    parser.add_argument("--out", type=Path, required=True, help="New output directory")
    parser.add_argument("--bundle", type=Path, help="Uke package produced by build_uke_drivers.py")
    parser.add_argument("--firmware", type=Path, help="Local firmware files laid out relative to Windows/")
    parser.add_argument("--test-bcd", type=Path, help="WinPE BCD with TESTSIGNING enabled")
    parser.add_argument("--index", type=int, help="Source WIM index, otherwise selects Pro by edition ID")
    parser.add_argument("--pe-only", action="store_true", help="Build diagnostic media without the install image")
    parser.add_argument("--stage-img", type=Path, help="Optional Android sparse FAT32 staging image")
    parser.add_argument("--stage-mib", type=int, default=0, help="Size of the staging image, 0 selects automatically")
    args = parser.parse_args()

    try:
        if args.out.exists() or (args.stage_img and args.stage_img.exists()):
            raise ValueError("Use a new output path")
        if args.stage_img and args.stage_img.resolve().is_relative_to(args.out.resolve()):
            raise ValueError("Place --stage-img outside the payload directory")
        if args.stage_mib < 0:
            raise ValueError("--stage-mib must be non-negative")
        if args.bundle and args.test_bcd is None:
            raise ValueError("A test-signed driver pack needs --test-bcd for WinPE")
        if args.test_bcd:
            with args.test_bcd.open("rb") as stream:
                if stream.read(4) != b"regf":
                    raise ValueError("The WinPE BCD is not a registry hive")
        config = tomllib.loads((ROOT / "components.toml").read_text(encoding="utf-8"))
        wimlib = find_tool("wimlib-imagex")
        driver_profile = None
        if args.bundle:
            driver_profile = verify_bundle(args.bundle, config["components"]["uke-drivers"]["revision"],
                                           args.pe_only)
        args.out.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=args.out.parent) as temp:
            work = Path(temp)
            media = args.media
            if args.iso:
                media = work / "iso"
                extract_iso(args.iso.resolve(strict=True), media, args.pe_only)
            payload = work / "payload"
            payload.mkdir()
            image_info = export_media(wimlib, media, payload, config["windows"], args.index, args.pe_only)
            if args.bundle:
                shutil.copytree(args.bundle, payload / "WinUke")
            if args.firmware:
                shutil.copytree(args.firmware, payload / "WinUke" / "firmware")
            inject_winpe(wimlib, payload, args.bundle, args.test_bcd)
            (payload / "winuke-media.json").write_text(
                json.dumps({"board": "uke", "windows": config["windows"], "install": image_info,
                            "read_only_probe": True, "driver_pack": driver_profile}, indent=2) + "\n", encoding="utf-8",
            )
            if args.stage_img:
                args.stage_img.parent.mkdir(parents=True, exist_ok=True)
                build_fat32_stage_image(payload, args.stage_img, config["board"]["logical_sector_size"],
                                        args.stage_mib)
            payload.replace(args.out)
    except (OSError, ValueError, subprocess.CalledProcessError, ET.ParseError, KeyError) as exc:
        parser.exit(1, f"Uke packaging failed: {exc}\n")
    print(f"Uke media packaged at {args.out}")


if __name__ == "__main__":
    main()
