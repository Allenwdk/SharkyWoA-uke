#!/usr/bin/env python3
"""Build, test-sign and package SM7675 Iris, its transforms, firmware and diagnostics."""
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
    "kmd/QcomIris.c",
    "src/IrisCore.c",
    "src/IrisSession.c",
    "src/IrisBuffers.c",
    "src/IrisHfi.c",
    "src/IrisIova.c",
    "src/IrisMmu.c",
    "src/IrisSystem.c",
    "src/IrisVpu.c",
    "src/iris_vpu_buffer.c",
    "kits/sm7675/Sm7675VideoCc.c",
    "kits/sm8550/QcomMdt.c",
    "kits/ArmSmmu4K/ArmSmmu4K.c",
    "kits/ArmSmmu4K/ArmSmmu4KContext.c",
    "kits/ArmSmmu4K/ArmSmmu4KTableMemory.c",
    "kits/ArmSmmu4K/ArmSmmu4KProgram.c",
    "kits/ArmSmmu4K/ArmSmmu4KAudit.c",
    "kits/ArmSmmu4K/ArmSmmu4KLive.c",
)


def build_mft(root: Path, pack: Path) -> None:
    """Build both SM7675 transforms with the same codec set as QcomIris.sys."""
    for target, suffix, flags in (
        ("aarch64", "", ["-marm64x"]),
        ("i686", "_x86", ["-Wl,--kill-at", "-Wl,--enable-stdcall-fixup"]),
    ):
        subprocess.run([
            f"{target}-w64-mingw32-clang", "-shared", "-O2", "-fno-stack-protector",
            "-Wall", "-Wextra", "-Werror", "-DQCOM_IRIS_NO_AV1", *flags,
            "-Ikmd", "-Imft", "-Iinclude", "mft/WinQcomIrisMft.c", "mft/WinQcomIrisMft.def",
            "-static-libgcc", "-Wl,--subsystem,windows", "-lkernel32",
            "-o", str(pack / f"WinQcomIrisMft{suffix}.dll"),
        ], cwd=root, check=True)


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
    iris_root = args.iris.resolve(strict=True)
    kit_inc = args.kit.resolve(strict=True)
    wdk_lib = args.wdk_arm64.resolve(strict=True) / "Lib/10.0.26100.0/km/ARM64"
    sdk_lib = args.sdk_arm64.resolve(strict=True) / "um/arm64"
    fw_src = args.fw.resolve(strict=True)

    out_dir = args.out.resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    tools_out = out_dir / "tools"
    fw_out = out_dir / "fw_video"
    fw_out.mkdir(exist_ok=True)

    clang_res = Path(subprocess.check_output([args.clang, "-print-resource-dir"], text=True).strip()) / "include"

    with tempfile.TemporaryDirectory(dir=out_dir.parent) as tmp:
        work = Path(tmp).resolve()
        cflags = [
            "--target=aarch64-pc-windows-msvc",
            "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-mno-stack-arg-probe",
            "-O2", "-Wall", "-Wextra", "-Werror",
            f"-I{kit_inc}",
            f"-I{iris_root / 'kmd/kmd_inc'}",
            f"-I{iris_root / 'kmd'}",
            f"-I{iris_root / 'include'}",
            f"-I{iris_root / 'kits/sm7675'}",
            f"-I{iris_root / 'kits/sm8550'}",
            f"-I{iris_root / 'kits/ArmSmmu4K'}",
            f"-I{iris_root / 'shim'}",
            "-include", str(iris_root / "shim/linux/types.h"),
            "-isystem", str(clang_res),
        ]

        objs = []
        for rel in KMD_SOURCES:
            src = iris_root / rel
            obj = work / (src.stem + ".obj")
            subprocess.run([args.clang, *cflags, "-c", str(src), "-o", str(obj)], check=True)
            objs.append(str(obj))

        unsigned_sys = work / "QcomIris_unsigned.sys"
        subprocess.run([
            args.lld_link, "/NOLOGO", "/DRIVER", "/SUBSYSTEM:NATIVE,10.00", "/OSVERSION:10.0",
            "/BASE:0x1C0000000", "/DYNAMICBASE", "/HIGHENTROPYVA", "/FIXED:NO", "/NXCOMPAT",
            "/TSAWARE:NO", "/INTEGRITYCHECK", "/INCREMENTAL:NO", "/MERGE:.rdata=.text",
            "/ENTRY:DriverEntry", f"/OUT:{unsigned_sys}", *objs,
            str(wdk_lib / "ntoskrnl.lib"),
            str(wdk_lib / "hal.lib"),
            str(wdk_lib / "libcntpr.lib"),
        ], check=True)

        signed_sys = work / "QcomIris.sys"
        subprocess.run([
            args.osslsigncode, "sign", "-certs", str(args.cert), "-key", str(args.key),
            "-h", "sha256", "-n", "Uke SM7675 QcomIris Iris v3 VPU KMD",
            "-in", str(unsigned_sys), "-out", str(signed_sys),
        ], check=True, stdout=subprocess.DEVNULL)
        check_kmd_pe(signed_sys)

        pack = work / "pack"
        pack.mkdir()
        shutil.copyfile(iris_root / "kmd/QcomIris.inf", pack / "QcomIris.inf")
        shutil.copyfile(signed_sys, pack / "QcomIris.sys")

        build_mft(iris_root, pack)

        cat_dst = pack / "QcomIris.cat"
        subprocess.run([
            sys.executable, str(args.cat_tool), str(pack), str(cat_dst), str(args.cert), str(args.key),
        ], check=True)
        for catalog in ([], ["-catalog", str(cat_dst)]):
            subprocess.run([
                args.osslsigncode, "verify", *catalog, "-CAfile", str(args.cert), "-in", str(pack / "QcomIris.sys"),
            ], check=True, stdout=subprocess.DEVNULL)

        # Cross-compile iris_verify.exe (ARM64 freestanding kernel32-only tool)
        v_obj = work / "iris_verify.obj"
        v_exe = work / "iris_verify.exe"
        subprocess.run([
            args.clang, "--target=aarch64-pc-windows-msvc", "-ffreestanding", "-fno-builtin",
            "-O2", "-Wall", "-Wextra", "-Werror",
            "-I", str(clang_res), "-I", str(iris_root / "kmd"), "-I", str(iris_root / "tools"),
            "-c", str(iris_root / "tools/iris_verify.c"), "-o", str(v_obj),
        ], check=True)
        subprocess.run([
            args.lld_link, "/NOLOGO", "/SUBSYSTEM:CONSOLE", "/ENTRY:mainCRTStartup",
            "/NODEFAULTLIB", "/DYNAMICBASE", "/NXCOMPAT",
            f"/OUT:{v_exe}", str(v_obj), str(sdk_lib / "kernel32.Lib"),
        ], check=True)

        diagnostics = work / "tools"
        diagnostics.mkdir()
        shutil.copyfile(v_exe, diagnostics / v_exe.name)
        subprocess.run([
            "aarch64-w64-mingw32-clang", "-Wall", "-Wextra", "-Werror", "-O2",
            "-I", str(iris_root / "kmd"), str(iris_root / "tools/iris_readback.c"),
            "-o", str(diagnostics / "iris_readback.exe"),
        ], check=True)
        subprocess.run([
            sys.executable, str(ROOT / "scripts/uke_video_samples.py"), str(diagnostics),
        ], check=True)
        for arch in ("aarch64", "i686"):
            subprocess.run([
                f"{arch}-w64-mingw32-clang++", "-std=c++17", "-O2", "-static",
                "-Wall", "-Wextra", "-Werror", str(ROOT / "scripts/uke_d3d11va_verify.cpp"),
                "-ld3d11", "-ldxguid", "-o", str(diagnostics / f"d3d11va-{arch}.exe"),
            ], check=True)

        for item in out_dir.iterdir():
            if item.name == "fw_video":
                continue
            if item.is_dir():
                shutil.rmtree(item)
            else:
                item.unlink()
        for item in pack.iterdir():
            shutil.copyfile(item, out_dir / item.name)
        shutil.copytree(diagnostics, tools_out)
        fw_dst = fw_out / "vpu30_2v.mbn"
        if fw_src != fw_dst.resolve():
            shutil.copyfile(fw_src, fw_dst)

        manifest = {
            "target": "uke-qcomiris-vpu30_2v",
            "acpi_hid": "ACPI\\QCOM0733",
            "sha256": {
                p.relative_to(out_dir).as_posix(): file_digest(p)
                for p in sorted(out_dir.rglob("*"))
                if p.is_file() and p.name != "pack-manifest.json"
            },
        }
        (out_dir / "pack-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
        print(f"Packaged QcomIris VPU pack + fw + tools at {out_dir}")


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    host = ROOT / "dist/host-tools"
    p.add_argument("--iris", type=Path, default=WS_ROOT / "QcomIris")
    p.add_argument("--kit", type=Path, default=WS_ROOT / "SM8550Kit/include")
    p.add_argument("--wdk-arm64", type=Path, default=host / "wdk/microsoft.windows.wdk.arm64/c")
    p.add_argument("--sdk-arm64", type=Path, default=host / "sdk/microsoft.windows.sdk.cpp.arm64/c")
    p.add_argument("--fw", type=Path, default=ROOT / "dist/qcomiris-pack/fw_video/vpu30_2v.mbn",
                   help="Stock uke vpu30_2v.mbn extracted locally")
    p.add_argument("--cert", type=Path, default=host / "uke-gpu-signing/uke-gpu-test.pem")
    p.add_argument("--key", type=Path, default=host / "uke-gpu-signing/uke-gpu-test.key")
    p.add_argument("--clang", default="/usr/bin/clang")
    p.add_argument("--lld-link", default="/usr/bin/lld-link")
    p.add_argument("--osslsigncode", default=str(host / "osslsigncode-build/osslsigncode"))
    p.add_argument("--cat-tool", type=Path, default=WS_ROOT / "SM8550Kit/tools/make_cat.py")
    p.add_argument("--out", type=Path, default=ROOT / "dist/qcomiris-pack")
    args = p.parse_args()
    build(args)


if __name__ == "__main__":
    main()
