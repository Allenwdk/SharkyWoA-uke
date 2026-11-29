# ShengInit.ps1 - Unattended v2.1 driver & firmware deployer + PnP installer + telemetry
$ErrorActionPreference = 'Continue'
$LogDir = 'C:\Sheng\logs'
New-Item -ItemType Directory -Force -Path $LogDir | Out-Null
$ts = Get-Date -Format 'yyyyMMdd_HHmmss'
Start-Transcript -Path "$LogDir\init_v2_$ts.log" -Append

Write-Host "=== Sheng Unattended Init v2.1 (Xiaomi Pad 6S Pro / SM8550) ==="

# 0. Sync fresh v2 payload from sda28 (\ShengV2\Sheng) on any mounted drive letter
$synced = $false
foreach ($vol in (Get-PSDrive -PSProvider FileSystem)) {
    $src = Join-Path $vol.Root 'ShengV2\Sheng'
    if (Test-Path (Join-Path $src 'drivers\WinAdreno740\WinAdreno740.sys')) {
        Write-Host "[SYNC] Found ShengV2 payload on $($vol.Root) -> syncing to C:\Sheng"
        New-Item -ItemType Directory -Force -Path 'C:\Sheng\drivers', 'C:\Sheng\firmware' | Out-Null
        Copy-Item (Join-Path $src 'drivers\*') 'C:\Sheng\drivers\' -Recurse -Force
        Copy-Item (Join-Path $src 'firmware\*') 'C:\Sheng\firmware\' -Recurse -Force
        $synced = $true
        break
    }
}
if (-not $synced) {
    Write-Host "[WARN] ShengV2 volume not mounted with drive letter; assigning letter via diskpart..."
    $dp = @"
select disk 0
list partition
"@
    $dpOut = $dp | diskpart
    Write-Host ($dpOut -join "`n")
    # Mount partition 28 (11 GB FAT32 super) as W: if unmounted
    @"
select disk 0
select partition 28
assign letter=W
"@ | diskpart | Out-Null
    Start-Sleep -Seconds 2
    if (Test-Path 'W:\ShengV2\Sheng\drivers\WinAdreno740\WinAdreno740.sys') {
        Write-Host "[SYNC] Mounted sda28 as W: -> syncing ShengV2 to C:\Sheng"
        New-Item -ItemType Directory -Force -Path 'C:\Sheng\drivers', 'C:\Sheng\firmware' | Out-Null
        Copy-Item 'W:\ShengV2\Sheng\drivers\*' 'C:\Sheng\drivers\' -Recurse -Force
        Copy-Item 'W:\ShengV2\Sheng\firmware\*' 'C:\Sheng\firmware\' -Recurse -Force
        $synced = $true
    }
}
Write-Host "[SYNC] synced=$synced"

# 1. Keep Android UFS LUNs offline (SanPolicy = 4) and test-signing enabled
reg add "HKLM\SYSTEM\CurrentControlSet\Services\partmgr\Parameters" /v SanPolicy /t REG_DWORD /d 4 /f | Out-Null
bcdedit /set testsigning on | Out-Null

# 2. Trust Sheng test-signing certificate
$cert = 'C:\Sheng\drivers\WinSM8550Perf\winsheng_test.cer'
if (Test-Path $cert) {
    certutil -addstore -f ROOT $cert | Out-Null
    certutil -addstore -f TrustedPublisher $cert | Out-Null
    Write-Host "[CERT] Trusted Sheng test cert"
}

# 3. Deploy sheng firmware to exact kernel driver paths BEFORE installing GPU & Audio drivers!
if (Test-Path 'C:\Sheng\firmware\adreno740') {
    New-Item -ItemType Directory -Force -Path 'C:\Windows\System32\drivers\adreno740' | Out-Null
    Copy-Item 'C:\Sheng\firmware\adreno740\*' 'C:\Windows\System32\drivers\adreno740\' -Force
    Write-Host "[FW] Deployed Adreno 740 sheng firmware:" (Get-ChildItem 'C:\Windows\System32\drivers\adreno740').Name
}
if (Test-Path 'C:\Sheng\firmware\sheng_adsp') {
    New-Item -ItemType Directory -Force -Path 'C:\Windows\System32\drivers\sheng_adsp' | Out-Null
    Copy-Item 'C:\Sheng\firmware\sheng_adsp\*' 'C:\Windows\System32\drivers\sheng_adsp\' -Force
    Write-Host "[FW] Deployed ADSP sheng firmware count:" (Get-ChildItem 'C:\Windows\System32\drivers\sheng_adsp').Count
}

# 4. Deploy Mesa Freedreno D3D11 + Native D3D12 + Turnip Vulkan 1.3 ICD directly to System32
$icd = 'C:\Windows\System32\freedreno_icd.aarch64.json'
if (Test-Path 'C:\Sheng\drivers\WinAdreno740\d3d10umd.dll') {
    Copy-Item 'C:\Sheng\drivers\WinAdreno740\d3d10umd.dll' 'C:\Windows\System32\' -Force
    Copy-Item 'C:\Sheng\drivers\WinAdreno740\fd740_d3d12umd.dll' 'C:\Windows\System32\' -Force
    Copy-Item 'C:\Sheng\drivers\WinAdreno740\vulkan_freedreno.dll' 'C:\Windows\System32\' -Force
    Copy-Item 'C:\Sheng\drivers\WinAdreno740\freedreno_icd.aarch64.json' $icd -Force
    reg add "HKLM\SOFTWARE\Khronos\Vulkan\Drivers" /v $icd /t REG_DWORD /d 0 /f | Out-Null
    Write-Host "[GPU] Deployed Native D3D11 + D3D12 + Turnip Vulkan 1.3 UMDs"
}

# 5. Install all 10 modular sheng drivers via pnputil
$skipGpu = Test-Path 'C:\Sheng\gpu.disable'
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
    $dir = Join-Path 'C:\Sheng\drivers' $name
    if (Test-Path $dir) {
        Get-ChildItem $dir -Filter '*.inf' | ForEach-Object {
            Write-Host "[INF] Installing $($_.FullName)..."
            pnputil /add-driver $_.FullName /install
        }
    }
}

# 6. Trigger PnP rescan & collect full hardware telemetry
pnputil /scan-devices | Out-Null
Start-Sleep -Seconds 5
Get-PnpDevice | Select-Object Status, Class, FriendlyName, InstanceId, Problem | Export-Csv "$LogDir\pnp_devices.csv" -NoTypeInformation
pnputil /enum-devices /problem | Out-File "$LogDir\pnp_problems.txt"
Get-CimInstance Win32_VideoController | Format-List * | Out-File "$LogDir\gpu_info.txt"
Get-CimInstance Win32_SoundDevice | Format-List * | Out-File "$LogDir\audio_info.txt"
if (Test-Path 'C:\Users\Public\adreno740.log') { Copy-Item 'C:\Users\Public\adreno740.log' "$LogDir\adreno740.log" -Force }
if (Test-Path 'C:\Users\Public\qcom_audio.log') { Copy-Item 'C:\Users\Public\qcom_audio.log' "$LogDir\qcom_audio.log" -Force }
Write-Host "=== Sheng Init v2.1 Complete ==="
Stop-Transcript

# 7. Unattended auto-reboot back to Fastboot if debug capture flag is set!
if (Test-Path 'C:\Sheng\auto_capture.flag') {
    Remove-Item 'C:\Sheng\auto_capture.flag' -Force -ErrorAction SilentlyContinue
    Start-Sleep -Seconds 2
    shutdown /r /t 3 /f
}
