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
call :list_storage
if exist "%UFSINF%" (
    echo === UKE0001 device and driver state ===
    pnputil /enum-devices /deviceid "ACPI\UKE0001" /services
    reg query HKLM\SYSTEM\CurrentControlSet\Services\uke_ufs /s > X:\WinUkeUfs.log 2>&1
    if exist X:\WinUke\UkeUfsBuild.txt type X:\WinUke\UkeUfsBuild.txt
)
if exist X:\WinUke\drivers\uke_gpio\uke_gpio.inf call :probe_input
echo.
echo WinUke storage and input diagnostics complete.
:shell
cmd /k
exit /b

:list_storage
echo === Detected disks and volumes ===
(
    echo list disk
    echo list volume
) > X:\WinUkeProbe.txt
diskpart /s X:\WinUkeProbe.txt
echo.
exit /b

:probe_input
for %%P in (uke_gpio uke_qup_spi uke_qup_i2c uke_touch_hid uke_kbd) do call :load_input_driver %%P
echo === Touchscreen ^(ACPI\UKET0001^) ===
pnputil /enum-devices /deviceid "ACPI\UKET0001" /services
echo === Pogo keyboard ^(ACPI\UKEK0001^) ===
pnputil /enum-devices /deviceid "ACPI\UKEK0001" /services
echo Input driver log: X:\WinUkeDriverInstall.log
exit /b

:load_input_driver
echo Loading input driver %~1...
>> X:\WinUkeDriverInstall.log echo === %~1 ===
drvload "X:\WinUke\drivers\%~1\%~1.inf" >> X:\WinUkeDriverInstall.log 2>&1
echo %~1 returned %ERRORLEVEL%.
exit /b
