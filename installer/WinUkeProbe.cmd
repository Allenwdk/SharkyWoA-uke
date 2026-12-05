@echo off
setlocal EnableExtensions
title Uke Windows PE Storage Probe
echo Initializing Windows PE...
wpeinit
if errorlevel 1 echo Wpeinit reported an error. See X:\Windows\System32\wpeinit.log.
if exist X:\WinUke\UkeTestRoot.reg (
    reg import X:\WinUke\UkeTestRoot.reg
    if errorlevel 1 goto :shell
)
set "UFSINF=X:\WinUke\drivers\uke_ufs\uke_ufs.inf"
if not exist "%UFSINF%" set "UFSINF=X:\WinUke\drivers\uke_ufs.inf"
if exist "%UFSINF%" (
    drvload "%UFSINF%"
    if errorlevel 1 echo Uke UFS driver did not load. Check signing and ACPI enumeration.
)
if exist X:\WinUke\drivers\uke_gpio\uke_gpio.inf (
    rem Stage all packages first, then bind the devices described by the firmware.
    echo Installing Uke platform drivers in WinPE...
    pnputil /add-driver X:\WinUke\drivers\*.inf /subdirs /install > X:\WinUkeDriverInstall.log 2>&1
    if errorlevel 1 echo Driver installation needs attention. See X:\WinUkeDriverInstall.log.
)
(
    echo list disk
    echo list volume
) > X:\WinUkeProbe.txt
diskpart /s X:\WinUkeProbe.txt
echo.
if exist "%UFSINF%" (
    echo === UKE0001 device and driver state ===
    pnputil /enum-devices /deviceid "ACPI\UKE0001" /services
    echo === UFS initialization telemetry ===
    reg query HKLM\SYSTEM\CurrentControlSet /s /f UkeUfsTelemetry /e
    if exist X:\WinUke\UkeUfsBuild.txt type X:\WinUke\UkeUfsBuild.txt
    echo === UFS miniport registration ===
    reg query HKLM\SYSTEM\CurrentControlSet\Services\uke_ufs /v ImagePath
)
echo.
echo WinUke diagnostics. Setup can be run separately after provisioning the target volumes.
:shell
cmd /k
