#!/usr/bin/env python3
"""Cross-compile, test-sign, and package the Adreno 732 KMD, UMDs and diagnostics."""
from __future__ import annotations

import argparse
import hashlib
import json
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WS_ROOT = ROOT.parent

KMD_SOURCES = (
    "a740_sched.c",
    "ddi.c",
    "disp.c",
    "disp_mpo.c",
    "dp.c",
    "eng.c",
    "hw.c",
    "log.c",
    "msm.c",
)

UMD_FILES = (
    "adreno740_d3d11umd.dll",
    "adreno740_d3d12umd.dll",
    "vulkan_freedreno.dll",
    "adreno740_ogl.dll",
    "adreno740_ogl_zink.dll",
    "adreno740_ogl_freedreno.dll",
    "freedreno_icd.aarch64.json",
    "adreno740_opencl.dll",
    "OpenCL.dll",
    "adreno740_d3d11umd_x86.dll",
    "adreno740_d3d12umd_x86.dll",
    "vulkan_freedreno_x86.dll",
    "adreno740_ogl_x86.dll",
    "adreno740_ogl_zink_x86.dll",
    "adreno740_ogl_freedreno_x86.dll",
    "freedreno_icd.x86.json",
    "adreno740_opencl_x86.dll",
    "OpenCL_x86.dll",
)


def header_overlay(path: Path, headers: list[Path]) -> None:
    def entry(p: Path) -> dict:
        if p.is_dir():
            return {"type": "directory", "name": p.name, "contents": [entry(c) for c in p.iterdir()]}
        return {"type": "file", "name": p.name, "external-contents": str(p)}

    roots = [dict(entry(root), name=str(root)) for root in headers]
    path.write_text(json.dumps({"version": 0, "case-sensitive": False, "roots": roots}), encoding="utf-8")


def file_digest(path: Path) -> str:
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def check_kmd_pe(path: Path) -> None:
    d = path.read_bytes()
    pe = struct.unpack_from("<I", d, 0x3C)[0]
    mach = struct.unpack_from("<H", d, pe + 4)[0]
    sub = struct.unpack_from("<H", d, pe + 24 + 68)[0]
    dllc = struct.unpack_from("<H", d, pe + 24 + 70)[0]
    if mach != 0xAA64 or sub != 1 or dllc != 0x01E0:
        raise ValueError(f"Unexpected PE headers in {path}: mach=0x{mach:04x} sub={sub} dllc=0x{dllc:04x}")
    print(f"[OK] {path.name}: {len(d):,} B | mach=0x{mach:04x} sub={sub} dllc=0x{dllc:04x} | sha256={file_digest(path)}")


def build(args: argparse.Namespace) -> None:
    kmd_root = args.kmd.resolve(strict=True)
    kmd_src = kmd_root / "src"
    wdk_inc = args.wdk_x64.resolve(strict=True) / "Include/10.0.26100.0"
    sdk_inc = args.sdk_inc.resolve(strict=True) / "Include/10.0.26100.0"
    wdk_lib = args.wdk_arm64.resolve(strict=True) / "Lib/10.0.26100.0/km/ARM64"
    headers = [
        wdk_inc / "km",
        wdk_inc / "km/crt",
        sdk_inc / "shared",
        wdk_inc / "shared",
        sdk_inc / "ucrt",
    ]

    out_dir = (args.sys_only.parent if args.sys_only else args.out).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    tools_out = out_dir / "tools"

    clang_res = Path(subprocess.check_output([args.clang, "-print-resource-dir"], text=True).strip()) / "include"

    with tempfile.TemporaryDirectory(dir=out_dir.parent) as tmp:
        work = Path(tmp).resolve()
        overlay = work / "windows-hdrs.json"
        header_overlay(overlay, headers)

        cflags = [
            "--target=aarch64-pc-windows-msvc",
            "-fms-extensions", "-fms-compatibility", "-fms-compatibility-version=19.38",
            "-D_ARM64_", "-DARM64", "-D_WIN64", "-D_KERNEL_MODE", "-DNTDDI_VERSION=0x0A00000F",
            "-DPOOL_ZERO_DOWN_LEVEL_SUPPORT=1", "-DADRENO_TARGET_UKE=1",
            "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-mno-stack-arg-probe",
            "-O2", "-Wall", "-Wextra", "-Werror",
            f"-I{kmd_src}", f"-I{kmd_root}",
            *(arg for p in headers for arg in ("-isystem", str(p))),
            "-ivfsoverlay", str(overlay),
        ]

        objs = []
        for src in KMD_SOURCES:
            obj = work / (Path(src).stem + ".obj")
            subprocess.run([args.clang, *cflags, "-c", str(kmd_src / src), "-o", str(obj)], check=True)
            objs.append(str(obj))

        version = work / "adreno732.res"
        subprocess.run([args.llvm_rc, "/fo", str(version), str(kmd_src / "adreno732.rc")], check=True)
        objs.append(str(version))

        asm_obj = work / "smc_arm64.obj"
        subprocess.run([
            args.clang, "--target=aarch64-pc-windows-msvc", "-c", str(kmd_src / "smc_arm64.S"), "-o", str(asm_obj)
        ], check=True)
        objs.append(str(asm_obj))

        unsigned_sys = work / "Adreno732_unsigned.sys"
        subprocess.run([
            args.lld_link, "/NOLOGO", "/DRIVER", "/SUBSYSTEM:NATIVE,10.00", "/OSVERSION:10.0",
            "/BASE:0x1C0000000", "/DYNAMICBASE", "/HIGHENTROPYVA", "/FIXED:NO", "/NXCOMPAT",
            "/TSAWARE:NO", "/INTEGRITYCHECK", "/INCREMENTAL:NO", "/MERGE:.rdata=.text",
            "/ENTRY:GsDriverEntry", f"/OUT:{unsigned_sys}", *objs,
            str(wdk_lib / "ntoskrnl.lib"),
            str(wdk_lib / "hal.lib"),
            str(wdk_lib / "displib.lib"),
            str(wdk_lib / "libcntpr.lib"),
            str(wdk_lib / "bufferoverflowfastfailk.lib"),
        ], check=True)

        signed_sys = work / "Adreno732.sys"
        subprocess.run([
            args.osslsigncode, "sign", "-certs", str(args.cert), "-key", str(args.key),
            "-h", "sha256", "-n", "Uke Adreno732 WDDM 2.7 KMD",
            "-in", str(unsigned_sys), "-out", str(signed_sys),
        ], check=True, stdout=subprocess.DEVNULL)
        check_kmd_pe(signed_sys)

        if args.sys_only:
            shutil.copyfile(signed_sys, args.sys_only)
            return

        umd_dir = args.umd.resolve(strict=True)
        sdk_lib = args.sdk_arm64.resolve(strict=True) / "um/arm64"
        pack = work / "pack"
        pack.mkdir()
        inf_dst = pack / "Adreno732.inf"
        shutil.copyfile(kmd_root / "Adreno732.inf", inf_dst)
        shutil.copyfile(signed_sys, pack / "Adreno732.sys")

        for name in UMD_FILES:
            src = umd_dir / name
            if not src.is_file():
                raise FileNotFoundError(f"Missing UMD file: {src}")
            shutil.copyfile(src, pack / name)

        cat_dst = pack / "Adreno732.cat"
        subprocess.run([
            sys.executable, str(args.cat_tool), str(pack), str(cat_dst), str(args.cert), str(args.key),
        ], check=True)
        for catalog in ([], ["-catalog", str(cat_dst)]):
            subprocess.run([
                args.osslsigncode, "verify", *catalog, "-CAfile", str(args.cert), "-in", str(pack / "Adreno732.sys"),
            ], check=True, stdout=subprocess.DEVNULL)

        # Build WinShengGpuVerify.exe & WinUkeStage3Verify.exe (ARM64 minimal user-mode GPU verifiers)
        built_tools = []
        for exe_name, src_path in (
            ("WinShengGpuVerify.exe", WS_ROOT / "SharkyWoA-sheng/tools/WinShengGpuVerify.c"),
            ("WinUkeStage3Verify.exe", ROOT / "scripts/uke_stage3_verify.c"),
        ):
            obj_p = work / f"{Path(exe_name).stem}.obj"
            exe_p = work / exe_name
            subprocess.run([
                args.clang, "--target=aarch64-pc-windows-msvc", "-ffreestanding", "-fno-builtin",
                "-O2", "-I", str(clang_res), "-c", str(src_path), "-o", str(obj_p),
            ], check=True)
            subprocess.run([
                args.lld_link, "/NOLOGO", "/SUBSYSTEM:CONSOLE", "/ENTRY:mainCRTStartup",
                "/NODEFAULTLIB", "/DYNAMICBASE", "/NXCOMPAT",
                f"/OUT:{exe_p}", str(obj_p), str(sdk_lib / "kernel32.Lib"),
            ], check=True)
            built_tools.append((exe_name, exe_p))

        mingw_flags = ["-Wall", "-Wextra", "-Werror", "-O2"]
        panel = work / "panel.exe"
        subprocess.run([
            "aarch64-w64-mingw32-clang", *mingw_flags, "-I", str(kmd_src),
            "-idirafter", str(sdk_inc / "shared"), str(ROOT / "scripts/uke_panel_verify.c"),
            "-lgdi32", "-ldwmapi", "-o", str(panel),
        ], check=True)
        built_tools.append((panel.name, panel))
        for arch in ("aarch64", "i686"):
            ogl = work / f"ogl-{arch}.exe"
            subprocess.run([
                f"{arch}-w64-mingw32-clang", *mingw_flags,
                str(ROOT / "scripts/uke_opengl_verify.c"), "-lopengl32", "-lgdi32", "-o", str(ogl),
            ], check=True)
            built_tools.append((ogl.name, ogl))
            for name, source, libs in (
                ("shared", "uke_shared_texture_verify.cpp", ["-ld3d11"]),
                ("exit", "uke_exit_verify.cpp", ["-lgdi32", "-ldxgi", "-ld3d11"]),
                ("d3d12", "uke_d3d12_verify.cpp", ["-ldxgi", "-ld3d12"]),
            ):
                exe = work / f"{name}-{arch}.exe"
                subprocess.run([
                    f"{arch}-w64-mingw32-clang++", *mingw_flags, "-std=c++17", "-static",
                    "-I", str(kmd_src), "-idirafter", str(sdk_inc / "shared"),
                    str(ROOT / "scripts" / source), *libs, "-ldxguid", "-o", str(exe),
                ], check=True)
                built_tools.append((exe.name, exe))

        # Sync staged output cleanly
        for item in out_dir.iterdir():
            if item.is_dir():
                shutil.rmtree(item)
            else:
                item.unlink()
        for item in pack.iterdir():
            shutil.copyfile(item, out_dir / item.name)
        tools_out.mkdir()
        for exe_name, exe_p in built_tools:
            shutil.copyfile(exe_p, tools_out / exe_name)

        manifest = {
            "target": "uke-adreno732",
            "chip_id": "0x43030B00",
            "sha256": {p.relative_to(out_dir).as_posix(): file_digest(p)
                       for p in sorted(out_dir.rglob("*")) if p.is_file() and p.name != "pack-manifest.json"},
        }
        (out_dir / "pack-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
        print(f"Packaged Adreno732 driver pack + tools at {out_dir}")


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    host = ROOT / "dist/host-tools"
    p.add_argument("--kmd", type=Path, default=WS_ROOT / "Adreno740-KMD")
    p.add_argument("--umd", type=Path, default=ROOT / "dist/adreno-upstream/umd")
    p.add_argument("--wdk-x64", type=Path, default=host / "wdk/microsoft.windows.wdk.x64/c")
    p.add_argument("--wdk-arm64", type=Path, default=host / "wdk/microsoft.windows.wdk.arm64/c")
    p.add_argument("--sdk-inc", type=Path, default=host / "sdk/microsoft.windows.sdk.cpp/c")
    p.add_argument("--sdk-arm64", type=Path, default=host / "sdk/microsoft.windows.sdk.cpp.arm64/c")
    p.add_argument("--cert", type=Path, default=host / "uke-gpu-signing/uke-gpu-test.pem")
    p.add_argument("--key", type=Path, default=host / "uke-gpu-signing/uke-gpu-test.key")
    p.add_argument("--clang", default="/usr/bin/clang")
    p.add_argument("--llvm-rc", default="llvm-rc")
    p.add_argument("--lld-link", default="/usr/bin/lld-link")
    p.add_argument("--osslsigncode", default=str(host / "osslsigncode-build/osslsigncode"))
    p.add_argument("--cat-tool", type=Path, default=WS_ROOT / "SM8550Kit/tools/make_cat.py")
    output = p.add_mutually_exclusive_group()
    output.add_argument("--out", type=Path, default=ROOT / "dist/adreno732-pack")
    output.add_argument("--sys-only", type=Path, metavar="FILE",
                        help="Build only the test-signed kernel driver without UMD or package inputs")
    args = p.parse_args()
    build(args)


if __name__ == "__main__":
    main()
