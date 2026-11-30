@echo off
setlocal EnableExtensions EnableDelayedExpansion
title WinSheng One-Click Windows 11 26H2 ARM64 Installer (Xiaomi Pad 6S Pro)

echo ========================================================================
echo   WinSheng One-Click Windows 11 26H2 ARM64 Installer (Xiaomi Pad 6S Pro)
echo   Windows Host Edition (Dual-Boot or Single-Boot, 26H2 ISO only)
echo ========================================================================
echo.

set "SCRIPT_DIR=%~dp0"
set "REPO_ROOT=%SCRIPT_DIR%.."
set "WORK_DIR=%REPO_ROOT%\out_installer"

echo Select installation mode:
echo   1) Dual-Boot  (Keep Android ^& existing userdata, shrink userdata for Windows)
echo   2) Single-Boot (Full-disk Windows 11 on userdata)
set /p "MODE_CHOICE=Enter choice [1/2] (default 1): "
if "%MODE_CHOICE%"=="" set "MODE_CHOICE=1"
if "%MODE_CHOICE%"=="1" (
    set "MODE=dual"
    set "ESP_PART=30"
    set "WIN_PART=32"
    set "STAGE_PART=winstage"
    set "ESP_NAME=winesp"
) else (
    set "MODE=single"
    set "ESP_PART=27"
    set "WIN_PART=29"
    set "STAGE_PART=super"
    set "ESP_NAME=rescue"
)

set "WIN_GB=64"
if "%MODE%"=="dual" (
    set /p "REPART=Repartition / shrink userdata for Windows? [Y/n] (default Y): "
    if /i not "%REPART%"=="n" (
        set /p "WIN_GB=Enter Windows partition size in GB (min 32, default 64): "
        if "!WIN_GB!"=="" set "WIN_GB=64"
    )
)

set /p "WIN_USER=Enter Windows username (default sheng): "
if "%WIN_USER%"=="" set "WIN_USER=sheng"

set /p "WIN_PASS=Enter Windows password (leave empty for passwordless auto-logon): "

set /p "ISO_PATH=Enter full path to Windows 11 26H2 ARM64 ISO: "
if not exist "%ISO_PATH%" (
    echo [ERROR] ISO file not found: "%ISO_PATH%"
    pause
    exit /b 1
)

echo.
echo [1/4] Generating unattend.xml and WinPE scripts via PowerShell...
powershell -NoProfile -ExecutionPolicy Bypass -Command ^
  "$ErrorActionPreference='Stop';" ^
  "$work='%WORK_DIR%'; New-Item -ItemType Directory -Force -Path $work | Out-Null;" ^
  "$repo='%REPO_ROOT%';" ^
  "if (Get-Command python -ErrorAction SilentlyContinue) {" ^
  "  python '%SCRIPT_DIR%generate_payload.py' --mode '%MODE%' --win-gb %WIN_GB% --esp-part %ESP_PART% --win-part %WIN_PART% --username '%WIN_USER%' --password '%WIN_PASS%' --out $work --skip-iso" ^
  "} else {" ^
  "  $u=[System.Security.SecurityElement]::Escape('%WIN_USER%');" ^
  "  $p=[System.Security.SecurityElement]::Escape('%WIN_PASS%');" ^
  "  $xml = Get-Content -Raw (Join-Path $repo 'scripts\unattend.xml');" ^
  "  $xml = $xml -replace '<Name>sheng</Name>', ('<Name>'+$u+'</Name>') -replace '<DisplayName>sheng</DisplayName>', ('<DisplayName>'+$u+'</DisplayName>') -replace '<Username>sheng</Username>', ('<Username>'+$u+'</Username>') -replace '<Value></Value>', ('<Value>'+$p+'</Value>');" ^
  "  Set-Content -Encoding UTF8 -Path (Join-Path $work 'unattend.xml') -Value $xml;" ^
  "}"
if errorlevel 1 (
    echo [ERROR] Payload generation failed!
    pause
    exit /b 1
)

echo [2/4] Mounting ISO, splitting install.wim for FAT32, and injecting WinPE automation...
powershell -NoProfile -ExecutionPolicy Bypass -Command ^
  "$ErrorActionPreference='Stop';" ^
  "$work='%WORK_DIR%'; $src=Join-Path $work 'sources'; New-Item -ItemType Directory -Force -Path $src | Out-Null;" ^
  "$img=Mount-DiskImage -ImagePath '%ISO_PATH%' -PassThru;" ^
  "try {" ^
  "  $drv=(Get-Volume -DiskImage $img).DriveLetter + ':';" ^
  "  Copy-Item -Recurse -Force (Join-Path $drv 'boot') $work;" ^
  "  Copy-Item -Recurse -Force (Join-Path $drv 'efi') $work;" ^
  "  Copy-Item -Force (Join-Path $drv 'bootmgr.efi') $work;" ^
  "  Copy-Item -Force (Join-Path $drv 'sources\boot.wim') (Join-Path $src 'boot.wim');" ^
  "  Set-ItemProperty (Join-Path $src 'boot.wim') -Name IsReadOnly -Value $false;" ^
  "  $wim = Join-Path $drv 'sources\install.wim'; if (!(Test-Path $wim)) { $wim = Join-Path $drv 'sources\install.esd' };" ^
  "  & dism /Split-Image /ImageFile:$wim /SWMFile:(Join-Path $src 'install.swm') /FileSize:3500;" ^
  "  $mnt = Join-Path $work 'wim_mnt'; New-Item -ItemType Directory -Force -Path $mnt | Out-Null;" ^
  "  & dism /Mount-Wim /WimFile:(Join-Path $src 'boot.wim') /Index:2 /MountDir:$mnt;" ^
  "  Copy-Item -Force (Join-Path $work 'WinShengPeInstall.cmd') (Join-Path $mnt 'WinShengPeInstall.cmd');" ^
  "  Copy-Item -Force (Join-Path $work 'winpeshl.ini') (Join-Path $mnt 'Windows\System32\winpeshl.ini');" ^
  "  & dism /Unmount-Wim /MountDir:$mnt /Commit;" ^
  "} finally { Dismount-DiskImage -ImagePath '%ISO_PATH%' | Out-Null }"
if errorlevel 1 (
    echo [ERROR] ISO extraction / WinPE injection failed! Run as Administrator for DISM mount.
    pause
    exit /b 1
)

echo [3/4] Waiting for Xiaomi Pad 6S Pro in Fastboot mode...
where fastboot >nul 2>&1
if errorlevel 1 (
    echo [ERROR] fastboot.exe not found in PATH! Install Android Platform Tools.
    pause
    exit /b 1
)
:wait_fb
fastboot devices | findstr /i "fastboot" >nul
if errorlevel 1 (
    timeout /t 1 /nobreak >nul
    goto :wait_fb
)
echo [OK] Fastboot device detected!

if "%MODE%"=="dual" if /i not "%REPART%"=="n" (
    echo [3b/4] Updating LUN 0 Dual-Boot GPT via native Fastboot ^(0.25s, HyperOS 1/2/3 compatible^)...
    for /f "tokens=3" %%S in ('fastboot getvar partition-size:userdata 2^>^&1 ^| findstr /i "partition-size:userdata"') do set "UDATA_SZ=%%S"
    python "%SCRIPT_DIR%gen_dual_gpt.py" --userdata-size !UDATA_SZ! --win-gb %WIN_GB% --out "%WORK_DIR%\gpt_both0_dual.bin"
    if errorlevel 1 ( echo [ERROR] Dual-Boot GPT generation failed! & pause & exit /b 1 )
    fastboot flash partition:0 "%WORK_DIR%\gpt_both0_dual.bin"
    fastboot reboot bootloader
    timeout /t 5 /nobreak >nul
)

echo [3c/4] Clearing previous ESP ('%ESP_NAME%') ^& flashing 4K-sector FAT32 staging image to '%STAGE_PART%'...
fastboot erase "%ESP_NAME%"
if exist "%WORK_DIR%\winstage.img" del /f /q "%WORK_DIR%\winstage.img"
where python >nul 2>&1
if not errorlevel 1 (
    python "%SCRIPT_DIR%generate_payload.py" --mode "%MODE%" --win-gb %WIN_GB% --esp-part %ESP_PART% --win-part %WIN_PART% --username "%WIN_USER%" --password "%WIN_PASS%" --out "%WORK_DIR%" --skip-iso --build-stage-img "%WORK_DIR%\winstage.img" --stage-mb 0
    if not errorlevel 1 (
        python "%SCRIPT_DIR%flash_raw_sparse.py" --partition "%STAGE_PART%" --image "%WORK_DIR%\winstage.img"
        if errorlevel 1 ( echo [ERROR] Failed to flash '%STAGE_PART%'! & pause & exit /b 1 )
        del /f /q "%WORK_DIR%\winstage.img"
        fastboot reboot bootloader
        timeout /t 5 /nobreak >nul
    )
)

echo [4/4] Booting WinSheng UEFI into unattended WinPE installer...
fastboot boot "%REPO_ROOT%\dist\UEFI-sheng.img"
echo.
echo [OK] WinPE installer launched! Windows 11 26H2 ARM64 will install automatically.
echo      Dual-Boot tip: reboot normally for Android, or 'fastboot boot UEFI-sheng.img' for Windows 11.
pause
exit /b 0
