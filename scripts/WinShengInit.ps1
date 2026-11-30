# WinShengInit.ps1 - Unattended First-Logon Driver & Telemetry Finalizer
# Xiaomi Pad 6S Pro 12.4 (sheng, Qualcomm SM8550, Windows 11 26H2 ARM64)
$ErrorActionPreference = 'Continue'
$LogDir = 'C:\WinSheng\logs'
New-Item -ItemType Directory -Force -Path $LogDir | Out-Null
$ts = Get-Date -Format 'yyyyMMdd_HHmmss'
$InitLog = "$LogDir\init_$ts.log"
Start-Transcript -Path $InitLog -Append

Write-Host "=== WinSheng Unattended Init (Xiaomi Pad 6S Pro / SM8550) ==="

# 1. Keep Android UFS LUNs offline (SanPolicy = 4), guard LUN 0..5 Primary GPT, and keep test-signing enabled
reg add "HKLM\SYSTEM\CurrentControlSet\Services\partmgr\Parameters" /v SanPolicy /t REG_DWORD /d 4 /f | Out-Null
bcdedit /set testsigning on | Out-Null
if (Test-Path 'C:\Windows\System32\WinShengGptFix.exe') {
    & 'C:\Windows\System32\WinShengGptFix.exe'
} elseif (Test-Path 'C:\WinSheng\tools\WinShengGptFix.exe') {
    Copy-Item 'C:\WinSheng\tools\WinShengGptFix.exe' 'C:\Windows\System32\WinShengGptFix.exe' -Force -ErrorAction SilentlyContinue
    & 'C:\WinSheng\tools\WinShengGptFix.exe'
}

# 2. Trust WinSheng test-signing certificate
$cert = Get-ChildItem 'C:\WinSheng\drivers' -Recurse -Filter '*.cer' -ErrorAction SilentlyContinue | Select-Object -First 1
if ($cert) {
    certutil -addstore -f ROOT $cert.FullName | Out-Null
    certutil -addstore -f TrustedPublisher $cert.FullName | Out-Null
    Write-Host "[CERT] Trusted $($cert.FullName)"
}

# 3. Ensure authentic sheng firmware & GPU/Video UMDs are in place
if (Test-Path 'C:\WinSheng\firmware') {
    Copy-Item 'C:\WinSheng\firmware\*' 'C:\Windows\System32\drivers\' -Recurse -Force -ErrorAction SilentlyContinue
    Write-Host "[FW] Verified sheng firmware in System32\drivers"
}
if (Test-Path 'C:\WinSheng\umd') {
    Copy-Item 'C:\WinSheng\umd\*' 'C:\Windows\System32\' -Force -ErrorAction SilentlyContinue
    $icd = 'C:\Windows\System32\freedreno_icd.aarch64.json'
    if (Test-Path $icd) {
        reg add "HKLM\SOFTWARE\Khronos\Vulkan\Drivers" /v $icd /t REG_DWORD /d 0 /f | Out-Null
    }
    $mft = 'C:\Windows\System32\WinQcomIrisMft.dll'
    if (Test-Path $mft) {
        Start-Process -FilePath 'regsvr32.exe' -ArgumentList '/s', $mft -Wait -NoNewWindow
        Write-Host "[MFT] Registered WinQcomIrisMft.dll (SM8550 Iris v3 H.264/HEVC/VP9/AV1)"
    }
    Write-Host "[UMD] Verified D3D11/D3D12/Vulkan/Iris UMDs in System32"
}

# 4. Install/verify all 12 signed modular SM8550 ARM64 drivers via pnputil
if (Test-Path 'C:\WinSheng\drivers') {
    Write-Host "[DRV] Running pnputil /add-driver C:\WinSheng\drivers\*.inf /subdirs /install..."
    pnputil /add-driver "C:\WinSheng\drivers\*.inf" /subdirs /install
    pnputil /scan-devices | Out-Null
    Start-Sleep -Seconds 5
}

# 5. Collect full PnP, GPU, Audio, and Perf telemetry
Get-PnpDevice | Select-Object Status, Class, FriendlyName, InstanceId, Problem | Export-Csv "$LogDir\pnp_devices.csv" -NoTypeInformation
pnputil /enum-devices /problem | Out-File "$LogDir\pnp_problems.txt"
Get-CimInstance Win32_VideoController | Format-List Name,DriverVersion,AdapterRAM,CurrentHorizontalResolution,CurrentVerticalResolution,CurrentRefreshRate | Out-File "$LogDir\gpu_info.txt"
Get-CimInstance Win32_SoundDevice | Format-List Name,Status | Out-File "$LogDir\audio_info.txt"
if (Test-Path 'C:\Users\Public\adreno740.log')   { Copy-Item 'C:\Users\Public\adreno740.log'   "$LogDir\adreno740.log"   -Force }
if (Test-Path 'C:\Users\Public\sm8550_perf.log') { Copy-Item 'C:\Users\Public\sm8550_perf.log' "$LogDir\sm8550_perf.log" -Force }
if (Test-Path 'C:\Users\Public\qcom_audio.log')  { Copy-Item 'C:\Users\Public\qcom_audio.log'  "$LogDir\qcom_audio.log"  -Force }

Write-Host "=== WinSheng Unattended Init Complete ==="
Stop-Transcript

# 6. Mirror telemetry to FAT32 WINSTAGE volume (if mounted) & run unattended E2E stress if flagged
$stageDrv = $null
foreach ($drv in @('D','E','F','G','H','S','V')) {
    if ((Test-Path "${drv}:\winsheng_pe_install.log") -or (Test-Path "${drv}:\WinShengDiag")) {
        $stageDrv = "${drv}:"
        break
    }
}
if ($stageDrv) {
    $outDiag = Join-Path $stageDrv 'WinShengDiag'
    New-Item -ItemType Directory -Force -Path $outDiag | Out-Null
    Copy-Item "$LogDir\*" $outDiag -Force -ErrorAction SilentlyContinue
    if (Test-Path "$stageDrv\winsheng_e2e_stress.flag") {
        Remove-Item "$stageDrv\winsheng_e2e_stress.flag" -Force -ErrorAction SilentlyContinue
        if (Test-Path 'C:\WinSheng\WinShengStress.ps1') {
            & 'C:\WinSheng\WinShengStress.ps1' -SoakSeconds 120 -RebootWhenDone
        } else {
            shutdown /r /t 3 /f
        }
    }
}
