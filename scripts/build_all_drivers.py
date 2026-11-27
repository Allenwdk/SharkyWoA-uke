#!/usr/bin/env python3
"""
build_all_drivers.py - Cross-compile, PE-verify, and Authenticode-sign all modular
Windows 11 ARM64 drivers locally on macOS/Linux into dist/drivers/.
"""
import shutil
import subprocess
import sys
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WORKSPACE = ROOT.parent
KIT = WORKSPACE / "WinSM8550Kit"
DIST = ROOT / "dist" / "drivers"

DRIVERS = [
    ("WinSM8550Perf",      ["src/WinSM8550Perf.c"], []),
    ("WinNovatekTouch",    ["src/WinNovatekTouch.c", "src/NvtTouchCore.c", "src/NvtProtocol.c"], ["hidclass.sys:HidRegisterMinidriver"]),
    ("WinNanosicKeyboard", ["src/WinNanosicKeyboard.c"], ["hidclass.sys:HidRegisterMinidriver"]),
    ("WinQcomPower",       ["src/WinQcomPower.c"], []),
    ("WinQcomWcn7850",     ["src/WinQcomWcn7850.c"], []),
    ("WinQcomAudio",       ["src/WinQcomAudio.c"], []),
    ("WinQcomSensors",     ["src/WinQcomSensors.c"], []),
    ("WinQcomCamera",      ["src/WinQcomCamera.c"], []),
    ("WinQcomUsb",         ["src/WinQcomUsb.c"], []),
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
    print(f"\n[OK] All {len(DRIVERS)} modular drivers packaged into {DIST}")
    return 0

if __name__ == "__main__":
    sys.exit(main())
