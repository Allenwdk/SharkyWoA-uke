#!/usr/bin/env python3
"""Cross-compile the Uke UFS probe package with LLVM and the Windows kits."""
from __future__ import annotations

import argparse
import json
import shutil
import subprocess
import tempfile
from pathlib import Path

from build_uke_drivers import ROOT, file_digest, inventory, verify_arm64


def header_overlay(path: Path, headers: list[Path]) -> None:
    def entry(p: Path) -> dict:
        if p.is_dir():
            return {"type": "directory", "name": p.name, "contents": [entry(child) for child in p.iterdir()]}
        return {"type": "file", "name": p.name, "external-contents": str(p)}

    roots = [dict(entry(root), name=str(root)) for root in headers]
    path.write_text(json.dumps({"version": 0, "case-sensitive": False, "roots": roots}), encoding="utf-8")


def build(args: argparse.Namespace) -> None:
    source = args.source.resolve(strict=True)
    manifest = inventory(source)
    ufs = source / "drivers/uke-ufs"
    sdk = args.sdk.resolve(strict=True) / "Include/10.0.26100.0"
    wdk = args.wdk.resolve(strict=True)
    kernel = wdk / "Include/10.0.26100.0/km"
    headers = [kernel, kernel / "crt", sdk / "shared", sdk / "ucrt"]
    if args.out.exists():
        raise ValueError("Use a new output directory")
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as temporary:
        work = Path(temporary).resolve()
        overlay = work / "windows-hdrs.json"
        header_overlay(overlay, headers)
        objects = []
        for unit in ("uke_ufs_codec", "uke_ufs_hwinit", "uke_ufs_storport"):
            obj = work / f"{unit}.obj"
            subprocess.run([
                "clang-cl", "--target=aarch64-pc-windows-msvc", "/nologo", "/TC",
                "/O2", "/kernel", "/GS-", "/Zl", "/D_ARM64_", "/DARM64",
                "/DUKE_KERNEL_BUILD=1", "/DNTDDI_VERSION=0x0A00000C", "/D_WIN32_WINNT=0x0A00",
                "/I" + str(ufs / "src"), *("/imsvc" + str(path) for path in headers),
                "/clang:-ffreestanding", "/clang:-ivfsoverlay", "/clang:" + str(overlay),
                "/c", str(ufs / "src" / f"{unit}.c"), "/Fo" + str(obj),
            ], cwd=work, check=True)
            objects.append(str(obj))
        # This Clang build only uses relative addressing. Keep one absolute
        # address so the Windows kernel loader has a base relocation entry.
        relocation_source = work / "relocation.c"
        relocation_source.write_text(
            "extern void DriverEntry(void);\n"
            "void (*const UkeUfsRelocationAnchor)(void) = DriverEntry;\n",
            encoding="ascii",
        )
        relocation_object = work / "relocation.obj"
        subprocess.run([
            "clang-cl", "--target=aarch64-pc-windows-msvc", "/nologo", "/c",
            str(relocation_source), "/Fo" + str(relocation_object),
        ], check=True)
        unsigned = work / "uke_ufs.sys"
        subprocess.run([
            "lld-link", "/machine:arm64", "/driver:wdm", "/subsystem:native,10.0",
            "/entry:DriverEntry", "/include:UkeUfsRelocationAnchor", "/fixed:no", "/dynamicbase",
            "/nodefaultlib", "/incremental:no", "/integritycheck", "/out:" + str(unsigned),
            *objects, str(relocation_object), str(wdk / "Lib/10.0.26100.0/km/ARM64/storport.lib"),
        ], check=True)
        verify_arm64(unsigned)
        relocations = subprocess.check_output(["llvm-readobj", "--coff-basereloc", str(unsigned)], text=True)
        if "Type: DIR64" not in relocations:
            raise ValueError("The ARM64 UFS image has no usable base relocation")
        report = subprocess.check_output(["llvm-readobj", "--coff-imports", str(unsigned)], text=True)
        imports = [line.split(":", 1)[1].strip().casefold()
                   for line in report.splitlines() if line.strip().startswith("Name:")]
        if imports != ["storport.sys"]:
            raise ValueError(f"Unexpected UFS imports: {imports}")

        pack = work / "pack"
        target = pack / "drivers" / "uke_ufs"
        target.mkdir(parents=True)
        inf, cat, driver = (target / f"uke_ufs.{ext}" for ext in ("inf", "cat", "sys"))
        shutil.copyfile(ufs / "uke_ufs.inf", inf)
        subprocess.run([
            args.osslsigncode, "sign", "-certs", str(args.cert), "-key", str(args.key),
            "-h", "sha256", "-n", "SharkyWoA Uke UFS probe",
            "-in", str(unsigned), "-out", str(driver),
        ], check=True)
        subprocess.run([
            "python3", str(args.cat_tool), str(target), str(cat), str(args.cert), str(args.key),
        ], check=True)
        for catalog in ([], ["-catalog", str(cat)]):
            subprocess.run([
                args.osslsigncode, "verify", *catalog, "-CAfile", str(args.cert), "-in", str(driver),
            ], check=True, stdout=subprocess.DEVNULL)
        subprocess.run([
            "openssl", "x509", "-in", str(args.cert), "-outform", "DER", "-out", str(pack / "UkeTestRoot.cer"),
        ], check=True)
        report = {
            "revision": manifest["revision"], "profile": "ufs-probe",
            "packages": ["drivers/uke-ufs/uke_ufs.inf"], "test_signed": True,
            "sha256": {path.relative_to(pack).as_posix(): file_digest(path)
                       for path in sorted(pack.rglob("*")) if path.is_file()},
        }
        (pack / "driver-pack.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        pack.replace(args.out)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=ROOT.parent / "uke-woa-repository")
    parser.add_argument("--wdk", type=Path, required=True, help="ARM64 WDK c/ directory")
    parser.add_argument("--sdk", type=Path, required=True, help="SDK directory containing Include/")
    parser.add_argument("--cert", type=Path, required=True, help="Local PEM test certificate")
    parser.add_argument("--key", type=Path, required=True, help="Local PEM test key")
    parser.add_argument("--osslsigncode", default="osslsigncode")
    parser.add_argument("--cat-tool", type=Path, default=ROOT.parent / "SM8550Kit" / "tools" / "make_cat.py")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    try:
        build(args)
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        parser.exit(1, f"Uke UFS probe build failed: {exc}\n")
    print(f"Built test-signed ARM64 UFS probe package at {args.out}")


if __name__ == "__main__":
    main()
