#!/usr/bin/env python3
"""
build_all_drivers.py - Cross-compile, PE-verify, and Authenticode-sign all modular
Windows 11 ARM64 drivers for Xiaomi Pad 6S Pro (sheng, SM8550).
"""
import shutil
import subprocess
import sys
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WORKSPACE = ROOT.parent
KIT = WORKSPACE / "SM8550Kit"
DIST = ROOT / "dist" / "drivers"

DRIVERS = [
    ("SM8550Perf",      ["src/SM8550Perf.c"], []),
    ("NovatekTouch",    ["src/NovatekTouch.c", "src/NvtTouchCore.c", "src/NvtProtocol.c", "src/GeniSpi.c"], ["hidclass.sys:HidRegisterMinidriver"]),
    ("NanosicKeyboard", ["src/NanosicKeyboard.c", "src/GeniI2c.c", "src/QcomRpmh.c", "src/Wn8030.c", "src/QcomDevAuth.c"], ["hidclass.sys:HidRegisterMinidriver"]),
    ("QcomPower",       ["src/QcomPower.c", "src/QcomSmem.c", "src/QcomGlink.c", "src/ShengBattmgr.c"], ["battc.sys:BatteryClassInitializeDevice,BatteryClassIoctl,BatteryClassStatusNotify,BatteryClassSystemControl,BatteryClassQueryWmiDataBlock,BatteryClassUnload", "wmilib.sys:WmiCompleteRequest"]),
    ("QcomWcn7850",     ["src/QcomWcn7850.c", "src/QcomRpmh.c", "src/MhiBoot.c"], []),
    ("QcomUsb",         ["src/QcomUsb.c"], []),
]

def main() -> int:
    manifest = tomllib.loads((ROOT / "components.toml").read_text())
    print(f"Building modular drivers for {manifest['board']['model']} ({manifest['board']['soc']})")
    DIST.mkdir(parents=True, exist_ok=True)
    for name, srcs, imports in DRIVERS:
        drv_dir = WORKSPACE / name
        cmd = [
            sys.executable, str(KIT / "tools" / "win_arm64_build.py"),
            "--name", name,
            "--include", str(drv_dir / "src"),
            "--inf", str(drv_dir / f"{name}.inf"),
            "--out-dir", str(drv_dir / "out"),
        ]
        for s in srcs:
            cmd += ["--src", str(drv_dir / s)]
        for imp in imports:
            cmd += ["--import-lib", imp]
        subprocess.check_call(cmd)
        target = DIST / name
        if target.exists():
            shutil.rmtree(target)
        shutil.copytree(drv_dir / "out" / "pkg", target)
    print(f"\n[OK] Packaged modular drivers into {DIST}")
    return 0

if __name__ == "__main__":
    sys.exit(main())
