# WinShengInit.ps1 - Unattended v2 driver & firmware deployer + PnP installer + telemetry
# Auto-syncs fresh binaries & sheng firmware from WinShengV2 volume (sda28) -> C:\
$ErrorActionPreference = 'Continue'
$LogDir = 'C:\WinSheng\logs'
New-Item -ItemType Directory -Force -Path $LogDir | Out-Null
Start-Transcript -Path "$LogDir\init_$(Get-Date -Format 'yyyyMMdd_HHmmss').log" -Append

Write-Host "=== WinSheng Unattended Init v2 (Xiaomi Pad 6S Pro / SM8550) ==="

# 0. Sync fresh v2 payload from sda28 (\WinShengV2\WinSheng) if present on any drive letter
foreach ($vol in (Get-PSDrive -PSProvider FileSystem)) {
    $src = Join-Path $vol.Root 'WinShengV2\WinSheng'
    if (Test-Path (Join-Path $src 'drivers\WinAdreno740\WinAdreno740.sys')) {
        Write-Host "[SYNC] Found WinShengV2 payload on $($vol.Root) -> syncing to C:\WinSheng"
        New-Item -ItemType Directory -Force -Path 'C:\WinSheng\drivers', 'C:\WinSheng\firmware' | Out-Null
        Copy-Item (Join-Path $src 'drivers\*') 'C:\WinSheng\drivers\' -Recurse -Force
        Copy-Item (Join-Path $src 'firmware\*') 'C:\WinSheng\firmware\' -Recurse -Force
        break
    }
}

# 1. Keep Android UFS LUNs offline (SanPolicy = 4) and test-signing enabled
reg add "HKLM\SYSTEM\CurrentControlSet\Services\partmgr\Parameters" /v SanPolicy /t REG_DWORD /d 4 /f | Out-Null
bcdedit /set testsigning on | Out-Null

# 2. Trust WinSheng test-signing certificate
$cert = 'C:\WinSheng\drivers\WinSM8550Perf\winsheng_test.cer'
if (Test-Path $cert) {
    certutil -addstore -f ROOT $cert | Out-Null
    certutil -addstore -f TrustedPublisher $cert | Out-Null
}

# 3. Deploy sheng firmware to exact kernel driver paths
if (Test-Path 'C:\WinSheng\firmware\s23gpu') {
    New-Item -ItemType Directory -Force -Path 'C:\Windows\System32\drivers\s23gpu' | Out-Null
    Copy-Item 'C:\WinSheng\firmware\s23gpu\*' 'C:\Windows\System32\drivers\s23gpu\' -Force
    Write-Host "[FW] Deployed Adreno 740 sheng firmware -> C:\Windows\System32\drivers\s23gpu\"
}
if (Test-Path 'C:\WinSheng\firmware\s23audio\fw') {
    New-Item -ItemType Directory -Force -Path 'C:\Windows\System32\drivers\s23audio\fw' | Out-Null
    Copy-Item 'C:\WinSheng\firmware\s23audio\fw\*' 'C:\Windows\System32\drivers\s23audio\fw\' -Force
    Write-Host "[FW] Deployed ADSP sheng firmware -> C:\Windows\System32\drivers\s23audio\fw\"
}

# 4. Deploy Mesa Freedreno D3D11 + Native D3D12 + Turnip Vulkan 1.3 ICD directly to System32
$icd = 'C:\Windows\System32\freedreno_icd.aarch64.json'
if (Test-Path 'C:\WinSheng\drivers\WinAdreno740\d3d10umd.dll') {
    Copy-Item 'C:\WinSheng\drivers\WinAdreno740\d3d10umd.dll' 'C:\Windows\System32\' -Force
    Copy-Item 'C:\WinSheng\drivers\WinAdreno740\fd740_d3d12umd.dll' 'C:\Windows\System32\' -Force
    Copy-Item 'C:\WinSheng\drivers\WinAdreno740\vulkan_freedreno.dll' 'C:\Windows\System32\' -Force
    Copy-Item 'C:\WinSheng\drivers\WinAdreno740\freedreno_icd.aarch64.json' $icd -Force
    reg add "HKLM\SOFTWARE\Khronos\Vulkan\Drivers" /v $icd /t REG_DWORD /d 0 /f | Out-Null
    Write-Host "[GPU] Deployed Native D3D11 + D3D12 + Turnip Vulkan 1.3 UMDs"
}

# 5. Install all 10 modular sheng drivers via pnputil
$skipGpu = Test-Path 'C:\WinSheng\gpu.disable'
$shengDrivers = @(
    'WinSM8550Perf', 'WinQcomPower', 'WinQcomSensors', 'WinQcomUsb',
    'WinQcomWcn7850', 'WinQcomCamera', 'WinNovatekTouch', 'WinNanosicKeyboard',
    'WinQcomAudio', 'WinAdreno740'
)
foreach ($name in $shengDrivers) {
    if ($skipGpu -and $name -eq 'WinAdreno740') {
        Write-Host "[GUARD] Skipping WinAdreno740 due to gpu.disable"
        continue
    }
    $dir = Join-Path 'C:\WinSheng\drivers' $name
    if (Test-Path $dir) {
        Get-ChildItem $dir -Filter '*.inf' | ForEach-Object {
            Write-Host "[INF] Installing $($_.FullName)..."
            pnputil /add-driver $_.FullName /install
        }
    }
}

# 6. Trigger PnP rescan & collect full hardware telemetry
pnputil /scan-devices | Out-Null
Start-Sleep -Seconds 4
Get-PnpDevice | Select-Object Status, Class, FriendlyName, InstanceId, Problem | Export-Csv "$LogDir\pnp_devices.csv" -NoTypeInformation
Get-CimInstance Win32_VideoController | Format-List * | Out-File "$LogDir\gpu_info.txt"
Get-CimInstance Win32_SoundDevice | Format-List * | Out-File "$LogDir\audio_info.txt"
if (Test-Path 'C:\Users\Public\s23gpu.log') { Copy-Item 'C:\Users\Public\s23gpu.log' "$LogDir\s23gpu.log" -Force }
if (Test-Path 'C:\Users\Public\s23audio.log') { Copy-Item 'C:\Users\Public\s23audio.log' "$LogDir\s23audio.log" -Force }
Write-Host "=== WinSheng Init v2 Complete ==="
Stop-Transcript
