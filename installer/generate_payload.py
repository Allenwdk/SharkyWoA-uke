#!/usr/bin/env python3
"""
generate_payload.py - Generate WinSheng Unattended Windows 11 26H2 ARM64 Installer Payload
for Xiaomi Pad 6S Pro 12.4 (sheng, Qualcomm SM8550).

Supports:
  - Dual-Boot mode: preserves Android (super + shrunk userdata + stock boot_a/b) and
    creates dedicated WINESP (256 MiB FAT32) + WIN11 (user-chosen size GB, NTFS) partitions.
  - Single-Boot mode: uses rescue (WINESP) + userdata (WIN11) for full-disk Windows 11.
  - Custom Windows username & password (password may be empty for auto-logon).
  - Automatic ISO extraction, FAT32-safe SWM splitting (<3.8 GB), WinPE boot.wim
    injection, and bundling of all latest signed ARM64 drivers + firmware + UMDs.
"""
from __future__ import annotations

import argparse
import hashlib
import html
import os
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path


def _build_windows_cert_reg_blob(cer_path: Path) -> tuple[str, str]:
    """Build exact Windows CryptoAPI CertSerializeCertificateStoreElement REG_BINARY blob
    for offline injection into HKLM\\SOFTWARE\\Microsoft\\SystemCertificates\\{ROOT,TrustedPublisher}."""
    der = cer_path.read_bytes()
    sha1 = hashlib.sha1(der).digest()
    md5 = hashlib.md5(der).digest()
    sha256 = hashlib.sha256(der).digest()
    blob = bytearray()
    for prop_id, data in ((3, sha1), (4, md5), (107, sha256), (32, der)):
        blob.extend(struct.pack("<III", prop_id, 1, len(data)))
        blob.extend(data)
    return sha1.hex().upper(), blob.hex().upper()


def _ignore_macos_junk(_dir: str, names: list[str]) -> set[str]:
    return {n for n in names if n.startswith("._") or n == ".DS_Store"}


def generate_unattend_xml(username: str, password: str, computer_name: str = "WIN-SHENG") -> str:
    u_esc = html.escape(username, quote=True)
    p_esc = html.escape(password, quote=True)
    c_esc = html.escape(computer_name, quote=True)
    return f"""<?xml version="1.0" encoding="utf-8"?>
<unattend xmlns="urn:schemas-microsoft-com:unattend">
  <settings pass="specialize">
    <component name="Microsoft-Windows-Deployment" processorArchitecture="arm64" publicKeyToken="31bf3856ad364e35" language="neutral" versionScope="nonSxS" xmlns:wcm="http://schemas.microsoft.com/WMIConfig/2002/State">
      <RunSynchronous>
        <RunSynchronousCommand wcm:action="add">
          <Order>1</Order>
          <Path>reg add HKLM\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\OOBE /v BypassNRO /t REG_DWORD /d 1 /f</Path>
        </RunSynchronousCommand>
        <RunSynchronousCommand wcm:action="add">
          <Order>2</Order>
          <Path>reg add HKLM\\SYSTEM\\CurrentControlSet\\Services\\partmgr\\Parameters /v SanPolicy /t REG_DWORD /d 4 /f</Path>
        </RunSynchronousCommand>
        <RunSynchronousCommand wcm:action="add">
          <Order>3</Order>
          <Path>certutil -addstore -f ROOT C:\\WinSheng\\drivers\\SM8550Perf\\winsheng_test.cer</Path>
        </RunSynchronousCommand>
        <RunSynchronousCommand wcm:action="add">
          <Order>4</Order>
          <Path>certutil -addstore -f TrustedPublisher C:\\WinSheng\\drivers\\SM8550Perf\\winsheng_test.cer</Path>
        </RunSynchronousCommand>
      </RunSynchronous>
    </component>
    <component name="Microsoft-Windows-Shell-Setup" processorArchitecture="arm64" publicKeyToken="31bf3856ad364e35" language="neutral" versionScope="nonSxS">
      <ComputerName>{c_esc}</ComputerName>
      <TimeZone>China Standard Time</TimeZone>
    </component>
  </settings>
  <settings pass="oobeSystem">
    <component name="Microsoft-Windows-International-Core" processorArchitecture="arm64" publicKeyToken="31bf3856ad364e35" language="neutral" versionScope="nonSxS">
      <InputLocale>en-US</InputLocale>
      <SystemLocale>en-US</SystemLocale>
      <UILanguage>en-US</UILanguage>
      <UserLocale>en-US</UserLocale>
    </component>
    <component name="Microsoft-Windows-Shell-Setup" processorArchitecture="arm64" publicKeyToken="31bf3856ad364e35" language="neutral" versionScope="nonSxS" xmlns:wcm="http://schemas.microsoft.com/WMIConfig/2002/State">
      <OOBE>
        <HideEULAPage>true</HideEULAPage>
        <HideLocalAccountScreen>true</HideLocalAccountScreen>
        <HideOEMRegistrationScreen>true</HideOEMRegistrationScreen>
        <HideOnlineAccountScreens>true</HideOnlineAccountScreens>
        <HideWirelessSetupInOOBE>true</HideWirelessSetupInOOBE>
        <ProtectYourPC>3</ProtectYourPC>
        <SkipMachineOOBE>true</SkipMachineOOBE>
        <SkipUserOOBE>true</SkipUserOOBE>
      </OOBE>
      <UserAccounts>
        <LocalAccounts>
          <LocalAccount wcm:action="add">
            <Name>{u_esc}</Name>
            <DisplayName>{u_esc}</DisplayName>
            <Group>Administrators</Group>
            <Password>
              <Value>{p_esc}</Value>
              <PlainText>true</PlainText>
            </Password>
          </LocalAccount>
        </LocalAccounts>
      </UserAccounts>
      <AutoLogon>
        <Enabled>true</Enabled>
        <Username>{u_esc}</Username>
        <Password>
          <Value>{p_esc}</Value>
          <PlainText>true</PlainText>
        </Password>
      </AutoLogon>
      <FirstLogonCommands>
        <SynchronousCommand wcm:action="add">
          <Order>1</Order>
          <CommandLine>powershell.exe -NoProfile -ExecutionPolicy Bypass -File C:\\WinSheng\\WinShengInit.ps1</CommandLine>
          <Description>WinSheng unattended driver install and hardware telemetry</Description>
        </SynchronousCommand>
      </FirstLogonCommands>
    </component>
  </settings>
</unattend>
"""


def generate_pe_install_cmd(
    mode: str,
    esp_part: int,
    stage_part: int,
    win_part: int,
    image_index: int,
    cert_sha1: str = "",
    cert_blob_hex: str = "",
) -> str:
    mode_label = "DUAL-BOOT (Android + userdata preserved)" if mode == "dual" else "SINGLE-BOOT (Full Disk Windows 11)"
    esp_format_cmd = (
        "  echo format fs=fat32 quick label=WINESP\n"
        if mode == "dual"
        else "  echo format fs=fat quick label=WINESP\n"
    )
    cert_reg_cmds = ""
    if cert_sha1 and cert_blob_hex:
        cert_reg_cmds = (
            f'    reg add "HKLM\\OFF_SOFT\\Microsoft\\SystemCertificates\\ROOT\\Certificates\\{cert_sha1}" /v Blob /t REG_BINARY /d {cert_blob_hex} /f >> "%LOG%" 2>&1\n'
            f'    reg add "HKLM\\OFF_SOFT\\Microsoft\\SystemCertificates\\TrustedPublisher\\Certificates\\{cert_sha1}" /v Blob /t REG_BINARY /d {cert_blob_hex} /f >> "%LOG%" 2>&1\n'
        )
    script = f"""@echo off
setlocal EnableExtensions
title WinSheng Unattended Windows 11 26H2 ARM64 Installer [{mode_label}]
echo ========================================================================
echo   WinSheng Unattended Installer - Xiaomi Pad 6S Pro (SM8550 sheng)
echo   Mode: {mode_label}
echo   Target ESP=Part {esp_part}  Stage=Part {stage_part}  Windows=Part {win_part}  Index={image_index}
echo ========================================================================

set "UFS_DISK="
for %%T in (1 2 3 4 5 6 7 8 9 10) do (
    if not defined UFS_DISK (
        echo list disk | diskpart > X:\\dp_disks.txt
        for /f "tokens=1,2,4,5" %%A in (X:\\dp_disks.txt) do (
            if /I "%%A"=="Disk" if /I "%%D"=="GB" if %%C GEQ 50 set "UFS_DISK=%%B"
        )
        if not defined UFS_DISK ping -n 3 127.0.0.1 >nul
    )
)
if not defined UFS_DISK (
    echo [FATAL] Could not safely detect UFS LUN0 above 50 GB. Refusing to guess Disk 0!
    type X:\\dp_disks.txt
    ping -n 11 127.0.0.1 >nul
    wpeutil reboot
    goto :eof
)
echo [INFO] Detected UFS LUN0 above 50 GB as Disk %UFS_DISK%

set "SRC="
for %%D in (C D E F G H I J K L M N O P Q R S T U V W Y Z) do (
    if exist "%%D:\\WinShengPeDrivers.cmd" if exist "%%D:\\WinShengPeDrivers.id" (
        call "%%D:\\WinShengPeDrivers.cmd"
        goto :eof
    )
)
for %%D in (C D E F G H I J K L M N O P Q R S T U V W Y Z) do (
    if exist "%%D:\\sources\\install.swm" set "SRC=%%D:"
    if exist "%%D:\\sources\\install.wim" set "SRC=%%D:"
)
if not defined SRC (
    echo [INFO] Staging partition {stage_part} on Disk %UFS_DISK% has no drive letter yet; setting GPT Basic Data GUID and assigning R:...
    (
      echo select disk %UFS_DISK%
      echo select partition {stage_part}
      echo set id=ebd0a0a2-b9e5-4433-87c0-68b6b72699c7 override
      echo rescan
      echo select disk %UFS_DISK%
      echo select partition {stage_part}
      echo assign letter=R
    ) > X:\\dp_stage.txt
    diskpart /s X:\\dp_stage.txt
    ping -n 3 127.0.0.1 >nul
    for %%D in (R C D E F G H I J K L M N O P Q S T U V W Y Z) do (
        if exist "%%D:\\sources\\install.swm" set "SRC=%%D:"
        if exist "%%D:\\sources\\install.wim" set "SRC=%%D:"
    )
)
if not defined SRC goto :no_src
echo [OK] Found installer media on %SRC%
set "LOG=%SRC%\\winsheng_pe_install.log"
echo === WinSheng PE Install Start (%TIME%) === > "%LOG%"
echo MODE={mode} UFS_DISK=%UFS_DISK% SRC=%SRC% ESP_PART={esp_part} STAGE_PART={stage_part} WIN_PART={win_part} >> "%LOG%"
type X:\\dp_disks.txt >> "%LOG%" 2>&1

echo [0/6] Formatting Disk %UFS_DISK% Part {win_part} (WIN11 NTFS) and Part {esp_part} (WINESP FAT32)...
(
  echo select disk %UFS_DISK%
  echo select partition {win_part}
  echo set id=ebd0a0a2-b9e5-4433-87c0-68b6b72699c7 override
  echo select partition {esp_part}
  echo set id=c12a7328-f81f-11d2-ba4b-00a0c93ec93b override
  echo rescan
  echo select disk %UFS_DISK%
  echo select partition {win_part}
  echo format fs=ntfs quick label=WIN11
  echo assign letter=W
  echo select partition {esp_part}
{esp_format_cmd}  echo assign letter=S
  echo list volume
) > X:\\dp_prep.txt
diskpart /s X:\\dp_prep.txt >> "%LOG%" 2>&1
if exist X:\\Windows\\System32\\WinShengGptFix.exe X:\\Windows\\System32\\WinShengGptFix.exe >> "%LOG%" 2>&1
if not exist W:\\ goto :no_w
set "ESP=S:"
if not exist S:\\ set "ESP=%SRC%"
echo [OK] W: (WIN11 NTFS) and %ESP% (WINESP FAT32) ready. >> "%LOG%"

echo [1/6] Applying Windows 11 26H2 ARM64 (Index {image_index}) to W:\\...
if exist "%SRC%\\sources\\install.swm" (
    dism /English /Apply-Image /ImageFile:"%SRC%\\sources\\install.swm" /SWMFile:"%SRC%\\sources\\install*.swm" /Index:{image_index} /ApplyDir:W:\\ /LogPath:"%SRC%\\dism_apply.log"
) else (
    dism /English /Apply-Image /ImageFile:"%SRC%\\sources\\install.wim" /Index:{image_index} /ApplyDir:W:\\ /LogPath:"%SRC%\\dism_apply.log"
)
if errorlevel 1 goto :dism_fail
echo [OK] DISM Apply-Image succeeded. >> "%LOG%"

echo [2/6] Copying authentic sheng firmware and 64-bit/32-bit GPU+Video UMDs...
if exist "%SRC%\\WinSheng\\firmware\\" (
    robocopy "%SRC%\\WinSheng\\firmware" "W:\\Windows\\System32\\drivers" /e /r:1 /w:1 >> "%LOG%" 2>&1
)
if exist "%SRC%\\WinSheng\\umd\\" (
    robocopy "%SRC%\\WinSheng\\umd" "W:\\Windows\\System32" /e /r:1 /w:1 >> "%LOG%" 2>&1
)
if exist "%SRC%\\WinSheng\\umd_x86\\" (
    robocopy "%SRC%\\WinSheng\\umd_x86" "W:\\Windows\\SysWOW64" /e /r:1 /w:1 >> "%LOG%" 2>&1
)

echo [3/6] Injecting all signed modular SM8550 ARM64 drivers offline...
mkdir "W:\\WinSheng\\PeScratch" 2>nul
dism /English /Image:W:\\ /ScratchDir:"W:\\WinSheng\\PeScratch" /Add-Driver /Driver:"%SRC%\\WinSheng\\drivers" /Recurse /ForceUnsigned >> "%LOG%" 2>&1
echo [OK] Offline driver injection finished. >> "%LOG%"

echo [4/6] Staging unattend.xml, WinShengInit.ps1, and offline Cert/Vulkan/TestSign registry...
mkdir "W:\\Windows\\Panther" 2>nul
copy /Y "%SRC%\\unattend.xml" "W:\\Windows\\Panther\\unattend.xml" >> "%LOG%" 2>&1
xcopy /E /I /Y "%SRC%\\WinSheng" "W:\\WinSheng" >> "%LOG%" 2>&1
reg load HKLM\\OFF_SOFT "W:\\Windows\\System32\\config\\SOFTWARE" >> "%LOG%" 2>&1
if not errorlevel 1 (
{cert_reg_cmds}    reg add "HKLM\\OFF_SOFT\\Khronos\\Vulkan\\Drivers" /v "C:\\Windows\\System32\\freedreno_icd.aarch64.json" /t REG_DWORD /d 0 /f >> "%LOG%" 2>&1
    reg add "HKLM\\OFF_SOFT\\WOW6432Node\\Khronos\\Vulkan\\Drivers" /v "C:\\Windows\\SysWOW64\\freedreno_icd.x86.json" /t REG_DWORD /d 0 /f >> "%LOG%" 2>&1
    reg add "HKLM\\OFF_SOFT\\Microsoft\\Windows\\CurrentVersion\\Policies\\System" /v EnableLUA /t REG_DWORD /d 0 /f >> "%LOG%" 2>&1
    reg add "HKLM\\OFF_SOFT\\Microsoft\\Windows\\CurrentVersion\\Policies\\System" /v ConsentPromptBehaviorAdmin /t REG_DWORD /d 0 /f >> "%LOG%" 2>&1
    reg unload HKLM\\OFF_SOFT >> "%LOG%" 2>&1
)

echo [5/6] Configuring UEFI Boot Manager (bcdboot) on %ESP%...
bcdboot W:\\Windows /s %ESP% /f UEFI >> "%LOG%" 2>&1
bcdedit /store %ESP%\\EFI\\Microsoft\\Boot\\BCD /set {{default}} testsigning on >> "%LOG%" 2>&1
bcdedit /store %ESP%\\EFI\\Microsoft\\Boot\\BCD /set {{default}} nointegritychecks on >> "%LOG%" 2>&1
bcdedit /store %ESP%\\EFI\\Microsoft\\Boot\\BCD /set {{default}} recoveryenabled no >> "%LOG%" 2>&1
bcdedit /store %ESP%\\EFI\\Microsoft\\Boot\\BCD /set {{default}} bootstatuspolicy ignoreallfailures >> "%LOG%" 2>&1
bcdedit /store %ESP%\\EFI\\Microsoft\\Boot\\BCD /set {{default}} bootlog no >> "%LOG%" 2>&1
bcdedit /store %ESP%\\EFI\\Microsoft\\Boot\\BCD /set {{default}} sos off >> "%LOG%" 2>&1
bcdedit /store %ESP%\\EFI\\Microsoft\\Boot\\BCD /set {{default}} debug off >> "%LOG%" 2>&1
bcdedit /store %ESP%\\EFI\\Microsoft\\Boot\\BCD /set {{default}} bootdebug off >> "%LOG%" 2>&1
bcdedit /store %ESP%\\EFI\\Microsoft\\Boot\\BCD /set {{bootmgr}} timeout 3 >> "%LOG%" 2>&1
xcopy /E /I /H /Y "%ESP%\\EFI" "W:\\WinSheng\\esp_backup\\EFI" >> "%LOG%" 2>&1

if exist "%SRC%\\WinSheng\\tools\\WinShengGptFix.exe" (
    copy /Y "%SRC%\\WinSheng\\tools\\WinShengGptFix.exe" "W:\\Windows\\System32\\WinShengGptFix.exe" >> "%LOG%" 2>&1
)
echo [6/6] Disabling WinPE auto-boot & verifying UFS LUN 0..5 Primary GPT...
if exist "%SRC%\\efi\\boot\\bootaa64.efi" (
    move /Y "%SRC%\\efi\\boot\\bootaa64.efi" "%SRC%\\efi\\boot\\WinShengPe.efi" >> "%LOG%" 2>&1
)
if exist X:\\Windows\\System32\\WinShengGptFix.exe X:\\Windows\\System32\\WinShengGptFix.exe >> "%LOG%" 2>&1
echo DONE > "W:\\WinSheng\\pe_install_done.txt"
copy /Y "%LOG%" "W:\\WinSheng\\pe_install.log" >nul 2>&1
echo ========================================================================
echo [OK] Windows 11 26H2 ARM64 installation COMPLETE! Rebooting in 5s...
echo ========================================================================
ping -n 6 127.0.0.1 >nul
wpeutil reboot
exit 0

:no_src
echo [ERROR] Could not locate install.swm or install.wim on any volume!
echo list volume | diskpart
if exist X:\\Windows\\System32\\WinShengGptFix.exe X:\\Windows\\System32\\WinShengGptFix.exe
ping -n 11 127.0.0.1 >nul
wpeutil reboot
goto :eof

:no_w
echo [ERROR] Failed to prepare W: (WIN11 NTFS) partition {win_part}!
type "%LOG%"
if exist X:\\Windows\\System32\\WinShengGptFix.exe X:\\Windows\\System32\\WinShengGptFix.exe >> "%LOG%" 2>&1
ping -n 11 127.0.0.1 >nul
wpeutil reboot
goto :eof

:dism_fail
echo [ERROR] DISM Apply-Image failed!
type "%LOG%"
if exist X:\\Windows\\System32\\WinShengGptFix.exe X:\\Windows\\System32\\WinShengGptFix.exe >> "%LOG%" 2>&1
ping -n 11 127.0.0.1 >nul
wpeutil reboot
goto :eof
"""
    return script.replace("\r\n", "\n").replace("\n", "\r\n")


def inject_winpe_scripts(boot_wim: Path, pe_cmd_path: Path, winpeshl_path: Path, gptfix_exe: Path | None = None) -> None:
    wimlib = shutil.which("wimlib-imagex")
    if not wimlib:
        raise FileNotFoundError("wimlib-imagex not found! Install via 'brew install wimlib' (macOS) or 'apt install wimtools' (Linux).")
    # Update boot index (index 2 = Windows Setup PE, matching Microsoft boot.wim Boot Index)
    info = subprocess.check_output([wimlib, "info", str(boot_wim)], text=True)
    indices = [2] if "Image Count:            2" in info or "Index:                  2" in info else [1]
    for idx in indices:
        cmds = (
            f"add {pe_cmd_path} /WinShengPeInstall.cmd\n"
            f"add {winpeshl_path} /Windows/System32/winpeshl.ini\n"
        )
        if gptfix_exe and gptfix_exe.is_file():
            cmds += f"add {gptfix_exe} /Windows/System32/WinShengGptFix.exe\n"
        subprocess.run([wimlib, "update", str(boot_wim), str(idx)], input=cmds, text=True, check=True)
        print(f"[OK] Injected WinShengPeInstall.cmd + winpeshl.ini + WinShengGptFix.exe into boot.wim index {idx}")


def extract_and_split_iso(iso_path: Path, out_dir: Path) -> None:
    wimlib = shutil.which("wimlib-imagex")
    if not wimlib:
        raise FileNotFoundError("wimlib-imagex not found!")
    src_dir = out_dir / "sources"
    src_dir.mkdir(parents=True, exist_ok=True)

    temp_mount_dir = Path(tempfile.mkdtemp(prefix="winsheng_iso_"))
    mount_dir = temp_mount_dir
    mounted = False
    try:
        if sys.platform == "darwin":
            # Reuse existing mountpoint if the user already has this ISO mounted in macOS Finder
            import plistlib
            existing_mp = None
            try:
                p_out = subprocess.check_output(["hdiutil", "info", "-plist"])
                info = plistlib.loads(p_out)
                iso_real = str(iso_path.resolve())
                for img in info.get("images", []):
                    if str(Path(img.get("image-path", "")).resolve()) == iso_real:
                        for ent in img.get("system-entities", []):
                            if ent.get("mount-point"):
                                existing_mp = Path(ent["mount-point"])
                                break
            except Exception:
                pass
            if existing_mp and existing_mp.is_dir():
                print(f"[INFO] Reusing already-mounted ISO at {existing_mp}")
                mount_dir = existing_mp
            else:
                subprocess.check_call(["hdiutil", "attach", "-readonly", "-nobrowse", "-mountpoint", str(mount_dir), str(iso_path)])
                mounted = True
        else:
            subprocess.check_call(["mount", "-o", "loop,ro", str(iso_path), str(mount_dir)])
            mounted = True

        # Copy UEFI boot files (boot/, efi/, bootmgr.efi) and make them writable
        for name in ("boot", "efi"):
            s = mount_dir / name
            if s.is_dir():
                dst = out_dir / name
                shutil.copytree(s, dst, dirs_exist_ok=True, ignore=_ignore_macos_junk)
                for p in [dst, *dst.rglob("*")]:
                    try:
                        os.chmod(p, 0o755 if p.is_dir() else 0o644)
                    except OSError:
                        pass
        for name in ("bootmgr.efi",):
            s = mount_dir / name
            if s.is_file():
                shutil.copy2(s, out_dir / name)
                os.chmod(out_dir / name, 0o644)

        # Copy boot.wim
        iso_boot_wim = mount_dir / "sources" / "boot.wim"
        if not iso_boot_wim.is_file():
            raise FileNotFoundError(f"Missing sources/boot.wim inside {iso_path}")
        shutil.copy2(iso_boot_wim, src_dir / "boot.wim")
        os.chmod(src_dir / "boot.wim", 0o644)

        # Split install.wim / install.esd into FAT32-safe 3500 MiB SWM files
        iso_install = mount_dir / "sources" / "install.wim"
        if not iso_install.is_file():
            iso_install = mount_dir / "sources" / "install.esd"
        if not iso_install.is_file():
            raise FileNotFoundError(f"Missing sources/install.wim or install.esd inside {iso_path}")
        print(f"[INFO] Splitting {iso_install.name} into FAT32-safe 3500 MiB .swm chunks...")
        subprocess.check_call([wimlib, "split", str(iso_install), str(src_dir / "install.swm"), "3500"])
        print("[OK] ISO extraction & SWM split complete.")
    finally:
        if mounted:
            if sys.platform == "darwin":
                subprocess.run(["hdiutil", "detach", str(mount_dir)], check=False)
            else:
                subprocess.run(["umount", str(mount_dir)], check=False)
        shutil.rmtree(temp_mount_dir, ignore_errors=True)


def raw_to_android_sparse(src_path: Path, dst_path: Path, blk_sz: int = 4096, max_raw_blks: int = 16384) -> None:
    """Convert raw FAT32 image to Android sparse image (0xED26FF3A) with <=64 MiB chunks (zero external deps)."""
    import struct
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


def build_fat32_stage_image(payload_dir: Path, stage_img: Path, size_mb: int = 0) -> None:
    """Create a 4096-byte-sector FAT32 Android-sparse image (matching UFS 4.0 LUN0) for `fastboot flash -S 512M`."""
    raw_img = stage_img.with_suffix(".raw.img")
    for p in (stage_img, raw_img):
        if p.exists():
            p.unlink()
    total_bytes = sum(p.stat().st_size for p in payload_dir.rglob("*") if p.is_file())
    # FAT32 with 4096B sectors & 32 KiB clusters needs >=300 MiB minimum and ~512 MiB headroom
    auto_mb = max(320, (total_bytes // (1024 * 1024)) + 512)
    if size_mb <= 0 or size_mb < auto_mb:
        size_mb = auto_mb
    mkfs = (
        shutil.which("mkfs.vfat")
        or shutil.which("mkfs.fat")
        or ("/opt/homebrew/sbin/mkfs.vfat" if Path("/opt/homebrew/sbin/mkfs.vfat").is_file() else None)
        or ("/usr/local/sbin/mkfs.vfat" if Path("/usr/local/sbin/mkfs.vfat").is_file() else None)
    )
    mcopy = shutil.which("mcopy") or ("/opt/homebrew/bin/mcopy" if Path("/opt/homebrew/bin/mcopy").is_file() else None)
    if not mkfs or not mcopy:
        raise FileNotFoundError(
            "Install dosfstools and mtools (`brew install dosfstools mtools` on macOS or "
            "`sudo apt install dosfstools mtools` on Linux) to build 4K-sector UFS FAT32 winstage.img."
        )
    print(f"[INFO] Building {size_mb} MiB 4K-sector FAT32 staging image (payload={total_bytes // (1024 * 1024)} MiB)...")
    with open(raw_img, "wb") as f:
        f.truncate(size_mb * 1024 * 1024)
    # UFS 4.0 on sheng has 4096-byte logical sectors (-S 4096) — required for UEFI FatDxe & Linux vfat!
    subprocess.check_call([mkfs, "-F", "32", "-S", "4096", "-s", "8", "-n", "WINSTAGE", str(raw_img)])
    env = os.environ.copy()
    env["MTOOLS_SKIP_CHECK"] = "1"
    clean_src = os.environ.get("WINSHENG_CLEAN_PAYLOAD_BEFORE_SPARSE") == "1"
    mmd = shutil.which("mmd") or ("/opt/homebrew/bin/mmd" if Path("/opt/homebrew/bin/mmd").is_file() else None)
    # Strip any macOS AppleDouble / .DS_Store files before mcopy onto FAT32
    for junk in list(payload_dir.rglob("._*")) + list(payload_dir.rglob(".DS_Store")):
        if junk.is_file():
            junk.unlink(missing_ok=True)
    for item in sorted(payload_dir.iterdir()):
        if item.name.startswith("._") or item.name == ".DS_Store":
            continue
        if clean_src and item.is_dir() and item.name.lower() == "sources" and mmd:
            # Copy large WIM/SWM files one-by-one and delete each source file immediately to halve peak disk usage
            subprocess.check_call([mmd, "-i", str(raw_img), "::/sources"], env=env)
            for f in sorted(item.iterdir()):
                subprocess.check_call([mcopy, "-i", str(raw_img), "-s", str(f), "::/sources/"], env=env)
                if f.is_file():
                    f.unlink(missing_ok=True)
        else:
            subprocess.check_call([mcopy, "-i", str(raw_img), "-s", str(item), "::/"], env=env)
    with open(raw_img, "rb") as f:
        bpb = f.read(512)
    bps = int.from_bytes(bpb[11:13], "little")
    if bps != 4096:
        raise RuntimeError(f"Expected 4096-byte FAT32 sectors for UFS 4.0, got {bps}")
    if clean_src:
        shutil.rmtree(payload_dir, ignore_errors=True)
    free_bytes = shutil.disk_usage(stage_img.parent).free
    if free_bytes < raw_img.stat().st_size + (1024 * 1024 * 1024):
        print(f"[INFO] Low host disk space ({free_bytes // (1024**3)} GiB free); keeping 4K-sector raw FAT32 for 'fastboot flash -S 512M'.")
        raw_img.replace(stage_img)
    else:
        raw_to_android_sparse(raw_img, stage_img)
        raw_img.unlink(missing_ok=True)


def main() -> int:
    ap = argparse.ArgumentParser(description="Generate WinSheng unattended Windows 11 26H2 ARM64 installer payload")
    ap.add_argument("--mode", choices=["dual", "single"], required=True, help="dual (preserve Android+userdata) or single")
    ap.add_argument("--win-gb", type=int, default=64, help="Windows partition size in GB (dual-boot mode)")
    ap.add_argument("--esp-part", type=int, default=0, help="GPT partition number for WINESP (0=auto: 30 dual / 27 single)")
    ap.add_argument("--stage-part", type=int, default=0, help="GPT partition number for WINSTAGE (0=auto: 31 dual / 28 single)")
    ap.add_argument("--win-part", type=int, default=0, help="GPT partition number for WIN11 (0=auto: 32 dual / 29 single)")
    ap.add_argument("--username", default="sheng", help="Windows local administrator username")
    ap.add_argument("--password", default="", help="Windows password (empty allowed for auto-logon)")
    ap.add_argument("--index", type=int, default=3, help="WIM image index (default 3 = Windows 11 Pro)")
    ap.add_argument("--iso", type=Path, default=None, help="Path to Windows 11 26H2 ARM64 ISO")
    ap.add_argument("--out", type=Path, required=True, help="Output payload directory")
    ap.add_argument("--skip-iso", action="store_true", help="Only generate scripts/unattend/driver bundle (dry-run or pre-extracted ISO)")
    ap.add_argument("--build-stage-img", type=Path, default=None, help="Optional path to build FAT32 winstage.img for fastboot flash")
    ap.add_argument("--stage-mb", type=int, default=6144, help="Size of winstage.img in MiB (default 6144)")
    args = ap.parse_args()

    esp_part = args.esp_part or (30 if args.mode == "dual" else 27)
    stage_part = args.stage_part or (31 if args.mode == "dual" else 28)
    win_part = args.win_part or (32 if args.mode == "dual" else 29)

    repo_root = Path(__file__).resolve().parents[1]
    out_dir = args.out.resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    # 1. Generate unattend.xml
    unattend_path = out_dir / "unattend.xml"
    unattend_path.write_text(generate_unattend_xml(args.username, args.password), encoding="utf-8")
    print(f"[OK] Generated {unattend_path} (user='{args.username}', password={'<empty>' if not args.password else '***'})")

    # 2. Discover canonical test-signing cert for offline ROOT + TrustedPublisher trust injection
    cert_sha1, cert_blob_hex = "", ""
    cert_candidates = sorted((repo_root / "dist").rglob("winsheng_test.cer"))
    if cert_candidates:
        cert_sha1, cert_blob_hex = _build_windows_cert_reg_blob(cert_candidates[0])
        print(f"[OK] Offline cert trust prepared: {cert_candidates[0].name} (SHA1={cert_sha1})")

    # 2b. Generate WinShengPeInstall.cmd & winpeshl.ini
    pe_cmd_path = out_dir / "WinShengPeInstall.cmd"
    pe_cmd_path.write_bytes(
        generate_pe_install_cmd(
            args.mode, esp_part, stage_part, win_part, args.index, cert_sha1, cert_blob_hex
        ).encode("ascii")
    )
    winpeshl_path = out_dir / "winpeshl.ini"
    winpeshl_path.write_bytes(b"[LaunchApps]\r\n%SYSTEMDRIVE%\\Windows\\System32\\cmd.exe, \"/c X:\\WinShengPeInstall.cmd\"\r\n")
    print(f"[OK] Generated {pe_cmd_path} (mode={args.mode}, ESP=part{esp_part}, STAGE=part{stage_part}, WIN=part{win_part})")

    # 3. Copy WinSheng drivers, firmware, 64-bit & 32-bit x86 WOW64 UMDs, tools, and WinShengInit.ps1
    ws_dir = out_dir / "WinSheng"
    ws_dir.mkdir(parents=True, exist_ok=True)
    init_ps1 = repo_root / "scripts" / "WinShengInit.ps1"
    if init_ps1.is_file():
        shutil.copy2(init_ps1, ws_dir / "WinShengInit.ps1")
    for sub in ("drivers", "firmware", "umd", "umd_x86", "tools"):
        src_sub = repo_root / "dist" / sub
        if src_sub.is_dir():
            shutil.copytree(src_sub, ws_dir / sub, dirs_exist_ok=True, ignore=_ignore_macos_junk)
            print(f"[OK] Bundled {sub}/ from {src_sub}")
    stress_ps1 = repo_root / "scripts" / "WinShengStress.ps1"
    if stress_ps1.is_file():
        shutil.copy2(stress_ps1, ws_dir / "WinShengStress.ps1")
    if os.environ.get("WINSHENG_E2E_STRESS_FLAG") == "1":
        (out_dir / "winsheng_e2e_stress.flag").write_text("1\n", encoding="ascii")
        (ws_dir / "winsheng_e2e_stress.flag").write_text("1\n", encoding="ascii")
        print("[OK] Enabled unattended E2E stress soak flag (winsheng_e2e_stress.flag)")

    # 4. Extract ISO + split SWM + inject WinPE scripts if ISO provided
    if not args.skip_iso:
        if not args.iso or not args.iso.is_file():
            raise FileNotFoundError(f"Windows 11 26H2 ARM64 ISO not found: {args.iso}")
        extract_and_split_iso(args.iso, out_dir)
        gptfix_exe = repo_root / "dist" / "tools" / "WinShengGptFix.exe"
        inject_winpe_scripts(out_dir / "sources" / "boot.wim", pe_cmd_path, winpeshl_path, gptfix_exe)

    if args.build_stage_img:
        build_fat32_stage_image(out_dir, args.build_stage_img.resolve(), args.stage_mb)

    print(f"\n[OK] WinSheng payload ready at: {out_dir}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
