# WinShengInit.ps1 - Unattended first-boot driver installer, crash guard & telemetry collector
# Runs inside Windows 11 26H2 ARM64 on Xiaomi Pad 6S Pro (sheng, SM8550).
$ErrorActionPreference = 'Continue'
$LogDir = 'C:\WinSheng\logs'
New-Item -ItemType Directory -Force -Path $LogDir | Out-Null
Start-Transcript -Path "$LogDir\init_$(Get-Date -Format 'yyyyMMdd_HHmmss').log" -Append

Write-Host "=== WinSheng Unattended Init (Xiaomi Pad 6S Pro / SM8550) ==="

# 1. Keep Android UFS LUNs offline (SanPolicy = 4) and test-signing enabled
reg add "HKLM\SYSTEM\CurrentControlSet\Services\partmgr\Parameters" /v SanPolicy /t REG_DWORD /d 4 /f | Out-Null
bcdedit /set testsigning on | Out-Null

# 2. Trust WinSheng test-signing certificate
$cert = 'C:\WinSheng\drivers\WinSM8550Perf\winsheng_test.cer'
if (Test-Path $cert) {
    certutil -addstore -f ROOT $cert | Out-Null
    certutil -addstore -f TrustedPublisher $cert | Out-Null
}

# 3. Install all modular drivers (respecting C:\WinSheng\gpu.disable crash guard)
$skipGpu = Test-Path 'C:\WinSheng\gpu.disable'
Get-ChildItem 'C:\WinSheng\drivers' -Directory | ForEach-Object {
    if ($skipGpu -and $_.Name -eq 'WinAdreno740') {
        Write-Host "[GUARD] Skipping WinAdreno740 due to gpu.disable"
        return
    }
    Get-ChildItem $_.FullName -Filter '*.inf' | ForEach-Object {
        Write-Host "Installing $($_.FullName)..."
        pnputil /add-driver $_.FullName /install
    }
}

# 4. Collect PnP / Display / Hardware telemetry for unattended inspection
Get-PnpDevice | Select-Object Status, Class, FriendlyName, InstanceId | Export-Csv "$LogDir\pnp_devices.csv" -NoTypeInformation
Get-CimInstance Win32_VideoController | Format-List * | Out-File "$LogDir\gpu_info.txt"
Stop-Transcript
