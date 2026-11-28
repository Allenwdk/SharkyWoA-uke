#!/usr/bin/env python3
"""
build_all_drivers.py - Cross-compile, PE-verify, and Authenticode-sign all modular
Windows 11 ARM64 drivers locally on macOS/Linux into dist/drivers/.
"""
import os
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
    ("WinNovatekTouch",    ["src/WinNovatekTouch.c", "src/NvtTouchCore.c", "src/NvtProtocol.c", "src/GeniSpi.c"], ["hidclass.sys:HidRegisterMinidriver"]),
    ("WinNanosicKeyboard", ["src/WinNanosicKeyboard.c", "src/GeniI2c.c", "src/QcomRpmh.c", "src/Wn8030.c"], ["hidclass.sys:HidRegisterMinidriver"]),
    ("WinQcomPower",       ["src/WinQcomPower.c"], []),
    ("WinQcomWcn7850",     ["src/WinQcomWcn7850.c"], []),
    ("WinQcomAudio",       ["src/WinQcomAudio.c"], []),
    ("WinQcomSensors",     ["src/WinQcomSensors.c"], []),
    ("WinQcomCamera",      ["src/WinQcomCamera.c"], []),
    ("WinQcomUsb",         ["src/WinQcomUsb.c"], []),
]

PROVEN_SM8550_DRIVERS = [
    ("WinQcomPower",   "ref_s23batt",    "s23batt"),
    ("WinQcomPower",   "ref_s23keys",    "s23keys"),
    ("WinQcomWcn7850", "ref_s23bthx",    "s23bthx"),
    ("WinQcomSensors", "ref_s23sensors", "s23sensors"),
    ("WinQcomUsb",     "ref_s23usbc",    "s23usbc"),
]

def sign_sys(sys_path: Path, out_path: Path) -> None:
    cert_dir = Path.home() / ".winsheng_test_cert"
    key = cert_dir / "winsheng_test.key"
    pem = cert_dir / "winsheng_test.pem"
    if out_path.exists():
        out_path.unlink()
    subprocess.check_call([
        "osslsigncode", "sign", "-certs", str(pem), "-key", str(key),
        "-n", sys_path.stem, "-h", "sha256",
        "-in", str(sys_path), "-out", str(out_path),
    ], stdout=subprocess.DEVNULL)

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

    env = os.environ.copy()
    env.setdefault("S23_CC", "/opt/homebrew/opt/llvm/bin/clang")
    env.setdefault("S23_LLD", "/opt/homebrew/bin/lld-link")
    env.setdefault("S23_DLLTOOL", "/opt/homebrew/opt/llvm/bin/llvm-dlltool")
    for repo, sub, drv in PROVEN_SM8550_DRIVERS:
        sub_dir = WORKSPACE / repo / sub
        subprocess.check_call([sys.executable, str(sub_dir / "build_wsl.py")], env=env, stdout=subprocess.DEVNULL)
        target = DIST / drv
        target.mkdir(parents=True, exist_ok=True)
        sign_sys(sub_dir / "out" / f"{drv}.sys", target / f"{drv}.sys")
        inf = sub_dir / f"{drv}.inf"
        if inf.is_file():
            shutil.copy2(inf, target / f"{drv}.inf")
        print(f"[OK] Signed proven SM8550 driver packaged at {target / (drv + '.sys')}")

    print(f"\n[OK] All {len(DRIVERS) + len(PROVEN_SM8550_DRIVERS)} modular drivers packaged into {DIST}")
    return 0

if __name__ == "__main__":
    sys.exit(main())
