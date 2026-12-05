#!/usr/bin/env python3
"""Build and collect the ARM64 driver packages in the pinned MuxYang source."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import runpy
import shutil
import struct
import subprocess
import sys
import tempfile
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BT_FIRMWARE = ("msbtfw12.mbn", "msbtfw12.tlv", "msnv12.bin")
TOOLS = ("UkePenBridge.exe", "UkePanelCapture.exe", "UkePenAutoPair.exe", "UkePenProRadio.exe")


def git(source: Path, *args: str) -> str:
    return subprocess.check_output(["git", "-C", str(source), *args], encoding="utf-8").strip()


def inventory(source: Path) -> dict:
    cfg = tomllib.loads((ROOT / "components.toml").read_text(encoding="utf-8"))
    pinned = cfg["components"]["uke-drivers"]["revision"]
    if git(source, "rev-parse", "HEAD") != pinned:
        raise ValueError(f"Expected Uke driver commit {pinned} at {source}")
    if git(source, "status", "--porcelain", "--untracked-files=no"):
        raise ValueError(f"Uke driver source has tracked changes: {source}")
    tracked = git(source, "ls-files", "-z", "--", "drivers").split("\0")
    infs = [name for name in tracked if name.lower().endswith(".inf")]
    entries = json.loads((source / "tools" / "manifest" / "drivers.json").read_text(encoding="utf-8"))
    return {
        "revision": pinned,
        "packages": infs,
        "source_only": [entry["dest"] for entry in entries["drivers"]
                        if not any(path.startswith(entry["dest"] + "/") for path in infs)],
    }


def verify_arm64(path: Path) -> None:
    with path.open("rb") as stream:
        dos = stream.read(64)
        if len(dos) != 64 or dos[:2] != b"MZ":
            raise ValueError(f"Invalid PE file: {path}")
        stream.seek(struct.unpack_from("<I", dos, 60)[0])
        if stream.read(6) != b"PE\0\0\x64\xaa":
            raise ValueError(f"Expected an ARM64 PE file: {path}")


def unique(paths: list[Path], name: str) -> Path:
    if len(paths) != 1:
        raise ValueError(f"Expected one {name}, found {len(paths)}: {paths}")
    return paths[0]


def find_inf_output(source: Path, inf: Path) -> Path:
    root = source / Path(*inf.parts[:2]) / "out"
    return unique(sorted(root.rglob(inf.name)), inf.name).parent


def file_digest(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def collect(source: Path, manifest: dict, output: Path) -> None:
    drivers = output / "drivers"
    drivers.mkdir()
    for relative in manifest["packages"]:
        inf = Path(relative)
        built = find_inf_output(source, inf)
        target = drivers / inf.stem
        target.mkdir()
        text = (built / inf.name).read_text(encoding="utf-8-sig")
        match = re.search(r"^CatalogFile\s*=\s*([\w.-]+\.cat)\s*$", text, re.I | re.M)
        if not match:
            raise ValueError(f"Missing CatalogFile in {inf}")
        catalog = match[1]
        payload = [path for path in built.iterdir()
                   if path.suffix.lower() in (".sys", ".dll", ".bin", ".mbn", ".tlv")]
        if not any(path.suffix.lower() in (".sys", ".dll") for path in payload):
            raise ValueError(f"Missing driver binary for {inf}")
        for path in payload:
            if path.suffix.lower() in (".sys", ".dll"):
                verify_arm64(path)
        for path in [built / inf.name, built / catalog, *payload]:
            shutil.copyfile(path, target / path.name)
    pen = source / "drivers" / "uke-pen" / "out"
    tools = output / "tools"
    tools.mkdir()
    for name in TOOLS:
        path = unique(sorted(path for path in pen.rglob(name) if path.parent.name == "arm64"), name)
        verify_arm64(path)
        shutil.copyfile(path, tools / name)


def build_pen_extras(source: Path, sdk: Path, wdk: Path, version: str) -> None:
    pen = source / "drivers" / "uke-pen"
    upstream = runpy.run_path(str(pen / "build.py"))
    cl = upstream["VC"] / "bin/Hostx64/arm64/cl.exe"
    out = pen / "out" / "extras"
    package = out / "hidfix"
    package.mkdir(parents=True, exist_ok=True)
    (package / "uke_pen_hidfix.cat").unlink(missing_ok=True)
    shutil.copyfile(pen / "hidfix/uke_pen_hidfix.inf", package / "uke_pen_hidfix.inf")
    subprocess.run([
        str(cl), "/nologo", "/TC", "/O2", "/kernel", "/GS", "/Zl",
        "/D_ARM64_", "/DARM64", "/DKMDF_VERSION_MAJOR=1", "/DKMDF_VERSION_MINOR=33",
        "/DKMDF_MINIMUM_VERSION_REQUIRED=33", "/DNTDDI_VERSION=0x0A00000C",
        str(pen / "hidfix/uke_pen_hidfix.c"), "/Fe:uke_pen_hidfix.sys",
        "/link", "/driver", "/subsystem:native", "/entry:FxDriverEntry", "/nodefaultlib",
        "/integritycheck", "bufferoverflowfastfailk.lib", "wdfdriverentry.lib",
        "wdfldr.lib", "libcntpr.lib", "ntoskrnl.lib", "hal.lib",
    ], env=upstream["env_arm64"](), cwd=package, check=True)
    inf2cat = wdk / f"microsoft.windows.wdk.x64/c/bin/{version}/x86/Inf2Cat.exe"
    subprocess.run([str(inf2cat), f"/driver:{package}", "/os:10_VB_ARM64"], check=True)

    tools = out / "arm64"
    tools.mkdir(exist_ok=True)
    for name, sources in (
        ("UkePenAutoPair", ["autopair/src/UkePenAutoPair.cpp", "autopair/portable/autopair_core.cpp"]),
        ("UkePenProRadio", ["pro-radio/UkePenProRadio.cpp"]),
    ):
        subprocess.run([
            str(cl), "/nologo", "/TP", "/std:c++20", "/EHsc", "/O2", "/MT", "/bigobj",
            "/I" + str(sdk / f"Include/{version}/cppwinrt"),
            "/I" + str(pen / "autopair/portable"),
            "/I" + str(pen / "src"),
            *(str(pen / path) for path in sources), f"/Fe:{name}.exe",
            "/link", "windowsapp.lib", "cfgmgr32.lib", "setupapi.lib", "hid.lib",
            "user32.lib", "advapi32.lib", "ole32.lib", "shell32.lib",
        ], env=upstream["env_arm64_user"](), cwd=tools, check=True)


def build_source(source: Path, wdk_cache: Path | None, bt_firmware: Path | None) -> tuple[Path, Path, str]:
    if sys.platform != "win32":
        raise ValueError("Run the Uke driver build on Windows x64 with the upstream MSVC/WDK toolchain")
    upstream = runpy.run_path(str(source / "tools/uke_build.py"))
    vc, (sdk, version) = upstream["find_msvc"](), upstream["find_sdk"]()
    wdk = upstream["find_wdk"](str(wdk_cache) if wdk_cache else "")
    os.environ.update(UKE_MSVC_DIR=str(vc), UKE_SDK_DIR=str(sdk), UKE_WDK_ROOT=str(wdk))
    bt_destination = source / "drivers/uke-bt/firmware"
    bt_destination.mkdir(exist_ok=True)
    if bt_firmware:
        for name in BT_FIRMWARE:
            src, dst = bt_firmware / name, bt_destination / name
            if dst.exists() and file_digest(src) != file_digest(dst):
                raise ValueError(f"Bluetooth firmware already exists with different bytes: {dst}")
            if not dst.exists():
                shutil.copyfile(src, dst)
    if missing := [name for name in BT_FIRMWARE if not (bt_destination / name).is_file()]:
        raise ValueError(f"Bluetooth needs these genuine files to generate its catalog: {', '.join(missing)}")
    subprocess.run([sys.executable, str(source / "tools/uke_build.py"), "--build-all",
                    "--check-ufs-imports", "--check-inf", "--verify-thp-offline"],
                   cwd=source, check=True)
    build_pen_extras(source, sdk, wdk, version)
    return sdk, wdk, version


def sign_pack(pack: Path, sdk: Path, wdk: Path, version: str, thumbprint: str, certificate: Path) -> None:
    signtool = sdk / f"bin/{version}/x64/signtool.exe"
    inf2cat = wdk / f"microsoft.windows.wdk.x64/c/bin/{version}/x86/Inf2Cat.exe"
    if hashlib.sha1(certificate.read_bytes()).hexdigest() != thumbprint.lower():
        raise ValueError("The DER certificate does not match the signing thumbprint")
    sign = [str(signtool), "sign", "/fd", "SHA256", "/sha1", thumbprint]
    for driver in sorted((pack / "drivers").iterdir()):
        for path in sorted(driver.iterdir()):
            if path.suffix.lower() in (".sys", ".dll"):
                subprocess.run([*sign, str(path)], check=True)
            if path.suffix.lower() == ".cat":
                path.unlink()
        subprocess.run([str(inf2cat), f"/driver:{driver}", "/os:10_VB_ARM64"], check=True)
        cat = unique(sorted(driver.glob("*.cat")), "generated catalog")
        subprocess.run([*sign, str(cat)], check=True)
    shutil.copyfile(certificate, pack / "UkeTestRoot.cer")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=ROOT.parent / "uke-woa-repository")
    parser.add_argument("--out", type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--inventory", action="store_true")
    mode.add_argument("--collect-only", action="store_true")
    parser.add_argument("--fetch-wdk", type=Path)
    parser.add_argument("--bt-firmware", type=Path)
    parser.add_argument("--thumbprint")
    parser.add_argument("--certificate", type=Path)
    args = parser.parse_args()

    try:
        source = args.source.resolve(strict=True)
        manifest = inventory(source)
        if args.inventory:
            print(json.dumps(manifest, indent=2))
            return
        if not args.out or args.out.exists():
            raise ValueError("--out must be a new directory")
        if bool(args.thumbprint) != bool(args.certificate) or (args.collect_only and args.thumbprint):
            raise ValueError("Signing requires a Windows build, --thumbprint and --certificate")
        if not args.collect_only:
            sdk, wdk, version = build_source(source, args.fetch_wdk, args.bt_firmware)
        args.out.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=args.out.parent) as temp:
            pack = Path(temp) / "driver-pack"
            pack.mkdir()
            collect(source, manifest, pack)
            if args.thumbprint:
                sign_pack(pack, sdk, wdk, version, args.thumbprint, args.certificate)
            manifest["test_signed"] = bool(args.thumbprint)
            manifest["sha256"] = {path.relative_to(pack).as_posix(): file_digest(path)
                                   for path in sorted(pack.rglob("*")) if path.is_file()}
            (pack / "driver-pack.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
            pack.replace(args.out)
    except (OSError, ValueError, subprocess.CalledProcessError, KeyError) as exc:
        parser.exit(1, f"Uke driver pack failed: {exc}\n")
    print(f"Packaged {len(manifest['packages'])} ARM64 driver packages at {args.out}")


if __name__ == "__main__":
    main()
