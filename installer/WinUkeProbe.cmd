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
if exist X:\WinUke\drivers\uke_ufs.inf (
    drvload X:\WinUke\drivers\uke_ufs.inf
    if errorlevel 1 echo Uke UFS driver did not load. Check signing and ACPI enumeration.
)
(
    echo list disk
    echo list volume
) > X:\WinUkeProbe.txt
diskpart /s X:\WinUkeProbe.txt
echo.
echo WinUke diagnostics. Setup can be run separately after provisioning the target volumes.
:shell
cmd /k
