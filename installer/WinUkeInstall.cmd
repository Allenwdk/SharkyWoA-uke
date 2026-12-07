@echo off
setlocal EnableExtensions EnableDelayedExpansion
title Uke Windows 11 26H2 Installation
set "BIN=X:\WinUke"
set "LOG=X:\WinUkeInstall.log"
set "PHASE=initializing Windows PE"
echo [1/7] Loading the Uke UFS storage driver...
wpeinit
if errorlevel 1 goto :failed
reg import "%BIN%\UkeTestRoot.reg"
if errorlevel 1 goto :failed
drvload "%BIN%\drivers\uke_ufs\uke_ufs.inf"
if errorlevel 1 goto :failed
set "PHASE=verifying the active UFS write window"
reg query HKLM\SYSTEM\CurrentControlSet\Services\uke_ufs /s /f UkeUfsTelemetry /e > X:\WinUkeStoragePolicy.log
set "POLICY_MATCH="
for /f "usebackq tokens=1-3" %%A in ("X:\WinUkeStoragePolicy.log") do (
    if /i "%%A"=="UkeUfsTelemetry" if /i "%%B"=="REG_BINARY" (
        set "TELEMETRY=%%C"
        if /i "!TELEMETRY:~0,24!"=="4B5546530200000080000000" if /i "!TELEMETRY:~248,8!"=="02000000" set "POLICY_MATCH=1"
    )
)
if not defined POLICY_MATCH (
    type X:\WinUkeStoragePolicy.log
    goto :failed
)
set "PHASE=identifying disk and volumes"
(echo rescan)> X:\WinUkeRescan.txt
diskpart /s X:\WinUkeRescan.txt >> "%LOG%" 2>&1
"%BIN%\WinUkeCheckLayout.exe"
if errorlevel 1 goto :failed
if not exist C:\winuke-media.json goto :failed
for %%F in (install.swm install2.swm install3.swm) do if not exist C:\sources\%%F goto :failed
if exist C:\WinUkeInstall.done goto :finished
copy /Y "%LOG%" C:\WinUkeInstall.log >nul
set "LOG=C:\WinUkeInstall.log"
set "PHASE=assigning the verified EFI partition"
(
    echo select disk 0
    echo select partition 33
    echo assign letter=S
) > X:\WinUkeAssignEsp.txt
diskpart /s X:\WinUkeAssignEsp.txt >> "%LOG%" 2>&1
"%BIN%\WinUkeCheckLayout.exe" --assigned
if errorlevel 1 goto :failed

echo [2/7] Formatting the verified Windows and EFI volumes...
set "PHASE=formatting the verified Windows and EFI volumes"
(
    echo select volume D
    echo format fs=ntfs quick label=WIN11
    echo select volume S
    echo format fs=fat32 quick label=WINESP
) > X:\WinUkeFormat.txt
diskpart /s X:\WinUkeFormat.txt >> "%LOG%" 2>&1
if errorlevel 1 goto :failed
"%BIN%\WinUkeCheckLayout.exe" --assigned
if errorlevel 1 goto :failed
md D:\WinUke\Scratch 2>nul
if not exist D:\WinUke\Scratch\NUL goto :failed

echo [3/7] Applying Windows 11 Pro ARM64...
set "PHASE=applying Windows 11"
dism /English /Apply-Image /ImageFile:C:\sources\install.swm /SWMFile:C:\sources\install*.swm /Index:1 /ApplyDir:D:\ /ScratchDir:D:\WinUke\Scratch /LogPath:C:\WinUkeApply.log
if errorlevel 1 goto :failed

echo [4/7] Copying Uke firmware and injecting all Uke driver packages...
set "PHASE=copying firmware"
robocopy C:\WinUke\firmware D:\Windows /e /r:1 /w:1 >> "%LOG%" 2>&1
if errorlevel 8 goto :failed
set "PHASE=injecting driver packages"
dism /English /Image:D:\ /ScratchDir:D:\WinUke\Scratch /LogPath:C:\WinUkeDism.log /Add-Driver /Driver:"%BIN%\system-drivers" /Recurse /ForceUnsigned
if errorlevel 1 goto :failed
dism /English /Image:D:\ /ScratchDir:D:\WinUke\Scratch /Get-Drivers /Format:Table > C:\WinUkeDriverInventory.log 2>&1
if errorlevel 1 goto :failed
for /f "usebackq delims=" %%I in ("%BIN%\ExpectedDrivers.txt") do (
    find /i "%%I" < C:\WinUkeDriverInventory.log >nul
    if errorlevel 1 (
        echo Missing installed package %%I
        goto :failed
    )
)

echo [5/7] Configuring the offline Windows storage driver and certificate trust...
set "PHASE=configuring boot storage"
reg load HKLM\UkeOfflineSystem D:\Windows\System32\config\SYSTEM >> "%LOG%" 2>&1
if errorlevel 1 goto :failed
call :configure_storage
set "REG_STATUS=%ERRORLEVEL%"
reg unload HKLM\UkeOfflineSystem >> "%LOG%" 2>&1
if errorlevel 1 goto :failed
if not "%REG_STATUS%"=="0" goto :failed
set "PHASE=installing offline test certificate"
reg load HKLM\UkeOfflineSoftware D:\Windows\System32\config\SOFTWARE >> "%LOG%" 2>&1
if errorlevel 1 goto :failed
reg import "%BIN%\UkeOfflineRoot.reg" >> "%LOG%" 2>&1
set "REG_STATUS=%ERRORLEVEL%"
reg unload HKLM\UkeOfflineSoftware >> "%LOG%" 2>&1
if errorlevel 1 goto :failed
if not "%REG_STATUS%"=="0" goto :failed

echo [6/7] Writing the Windows EFI boot files...
set "PHASE=writing EFI boot files"
bcdboot D:\Windows /s S: /f UEFI >> "%LOG%" 2>&1
if errorlevel 1 goto :failed
bcdedit /store S:\EFI\Microsoft\Boot\BCD /set {default} testsigning on >> "%LOG%" 2>&1
if errorlevel 1 goto :failed
if not exist S:\EFI\BOOT\BOOTAA64.EFI goto :failed
"%BIN%\WinUkeCheckLayout.exe" --assigned
if errorlevel 1 goto :failed

echo [7/7] Switching from staging to the installed Windows boot loader...
set "PHASE=disabling the staging boot loader"
ren C:\EFI\BOOT\BOOTAA64.EFI BOOTAA64.WINPE
if errorlevel 1 goto :failed
echo DONE > C:\WinUkeInstall.done
:finished
echo Windows files and EFI boot loader are ready.
echo RESULT=OK >> "%LOG%"
cmd /k
exit /b

:configure_storage
set "DEFAULT_CONTROLSET="
for /f "tokens=1-3" %%A in ('reg query HKLM\UkeOfflineSystem\Select /v Default') do (
    if /i "%%A"=="Default" if /i "%%B"=="REG_DWORD" set "DEFAULT_CONTROLSET=%%C"
)
if /i not "%DEFAULT_CONTROLSET%"=="0x1" exit /b 1
set "CCS=HKLM\UkeOfflineSystem\ControlSet001"
reg query "%CCS%\Services\uke_ufs" /v ImagePath >nul
if errorlevel 1 exit /b 1
reg add "%CCS%\Services\uke_ufs" /v Start /t REG_DWORD /d 0 /f >> "%LOG%" 2>&1 || exit /b 1
reg add "%CCS%\Services\storufs" /v Start /t REG_DWORD /d 4 /f >> "%LOG%" 2>&1 || exit /b 1
for %%P in (acpi#uke0001 acpi#qcom24a5) do (
    reg add "%CCS%\Control\CriticalDeviceDatabase\%%P" /v Service /t REG_SZ /d uke_ufs /f >> "%LOG%" 2>&1 || exit /b 1
    reg add "%CCS%\Control\CriticalDeviceDatabase\%%P" /v ClassGUID /t REG_SZ /d "{4D36E97B-E325-11CE-BFC1-08002BE10318}" /f >> "%LOG%" 2>&1 || exit /b 1
)
set "UFS=%CCS%\Services\uke_ufs\Parameters\Device"
reg add "%UFS%" /v ReadOnlyMode /t REG_DWORD /d 0 /f >> "%LOG%" 2>&1 || exit /b 1
reg add "%UFS%" /v WriteAllowLun /t REG_DWORD /d 0 /f >> "%LOG%" 2>&1 || exit /b 1
reg add "%UFS%" /v WriteAllowStartLba /t REG_DWORD /d 34895616 /f >> "%LOG%" 2>&1 || exit /b 1
reg add "%UFS%" /v WriteAllowEndLba /t REG_DWORD /d 61949946 /f >> "%LOG%" 2>&1 || exit /b 1
exit /b 0

:failed
echo [ERROR] Installation stopped while %PHASE%.
echo RESULT=FAILED PHASE=%PHASE% >> "%LOG%"
echo Log: %LOG%
cmd /k
exit /b 1
