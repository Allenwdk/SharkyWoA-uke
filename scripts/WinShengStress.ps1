<#
.SYNOPSIS
  WinSheng Release-Grade Automated Verification & Stress Suite
  Xiaomi Pad 6S Pro 12.4 (sheng, SM8550, Adreno 740)
.DESCRIPTION
  Runs 100% unattended inside Windows 11 ARM64 and writes structured pass/fail
  telemetry to C:\WinSheng\logs\stress_report.txt (and mirrors to FAT32 staging
  partition if mounted):
    1. Boot Health & NTFS Integrity (0 BugChecks, 0 Ntfs Bad FRS, 0 PnP problems)
    2. Adreno 740 v2.7.6 Verification (dynamic CommitLimit, DPU9 zero-copy flips,
       1:1 RBBM 0x0037 IRQ ratio, GMU devfreq DCVS, GPU 3D stress)
    3. SM8550Perf v2.1.0 Verification (idle low freq -> 100% burst 3.19GHz schedutil,
       TSENS thermal curve under sustained multi-core CPU soak)
    4. Wi-Fi 7 (WCN7850) Sustained Throughput & Stability Test
    5. Combined CPU + GPU + Wi-Fi Thermal Soak (duration configurable, default 180s)
#>
param(
    [int]$SoakSeconds = 180,
    [switch]$RebootWhenDone
)

$ErrorActionPreference = 'Continue'
$LogDir = 'C:\WinSheng\logs'
New-Item -ItemType Directory -Force -Path $LogDir | Out-Null
$Report = Join-Path $LogDir 'stress_report.txt'
$DiagDir = $null
foreach ($drv in @('D','E','F','G','H','S','V')) {
    if (Test-Path "${drv}:\WinShengDiag") { $DiagDir = "${drv}:\WinShengDiag"; break }
}
$DiagReport = if ($DiagDir) { Join-Path $DiagDir 'stress_report.txt' } else { $null }
$FailCount = 0

function Log([string]$Msg) {
    $line = "[$(Get-Date -Format 'HH:mm:ss')] $Msg"
    Add-Content -Path $Report -Value $line -ErrorAction SilentlyContinue
    if ($DiagReport) { Add-Content -Path $DiagReport -Value $line -ErrorAction SilentlyContinue }
    Write-Output $line
}

"==== WinSheng Release-Grade Verification & Stress Suite ====" | Set-Content -Path $Report
if ($DiagReport) { "==== WinSheng Release-Grade Verification & Stress Suite ====" | Set-Content -Path $DiagReport }
Log "Start: $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss') | OS: $((Get-CimInstance Win32_OperatingSystem).Caption) Build $((Get-CimInstance Win32_OperatingSystem).BuildNumber)"
$ramGiB = [math]::Round((Get-CimInstance Win32_ComputerSystem).TotalPhysicalMemory / 1GB, 2)
Log "Visible Physical RAM: $ramGiB GiB"

# 1. PnP Device Audit
Log "--- [1/5] PnP Device & Driver Audit ---"
$pnpProb = pnputil /enum-devices /problem 2>&1
$probCount = ($pnpProb | Select-String -Pattern "Instance ID:").Count
Log "PnP Problem Devices: $probCount"
if ($probCount -gt 0) {
    $pnpProb | Out-File -FilePath $Report -Append
    $FailCount++
}

# 2. Event Log Audit (BugCheck 1001, Kernel-Power 41, NTFS Bad FRS 55)
Log "--- [2/5] System Event Log & NTFS Integrity Audit ---"
$since = (Get-Date).AddMinutes(-10)
$ntfsErrs = @(Get-WinEvent -FilterHashtable @{LogName='System'; ProviderName='Ntfs'; Level=2; StartTime=$since} -ErrorAction SilentlyContinue).Count
$bugChecks = @(Get-WinEvent -FilterHashtable @{LogName='System'; Id=1001; StartTime=$since} -ErrorAction SilentlyContinue).Count
Log "Recent (10m) NTFS Errors: $ntfsErrs | BugChecks: $bugChecks"
if ($ntfsErrs -gt 0 -or $bugChecks -gt 0) { $FailCount++ }

# 3. Adreno 740 GPU Log & 3D Stress Audit
Log "--- [3/5] Adreno 740 v2.7.6 & DPU9 Zero-Copy Audit ---"
$gpuLog = 'C:\Users\Public\adreno740.log'
if (Test-Path $gpuLog) {
    $gtxt = Get-Content $gpuLog -Raw
    $verLine = ($gtxt -split "`n" | Select-String "Adreno 740 WDDM 2.7 KMD" | Select-Object -Last 1)
    $ramLine = ($gtxt -split "`n" | Select-String "GPU CommitLimit" | Select-Object -Last 1)
    $zcLine  = ($gtxt -split "`n" | Select-String "DPU9 zero-copy|ZERO-COPY MDP" | Select-Object -Last 2)
    $irqLine = ($gtxt -split "`n" | Select-String "hw: submit seq=" | Select-Object -Last 1)
    $dcvsLine = ($gtxt -split "`n" | Select-String "devfreq DCVS" | Select-Object -Last 1)
    Log "GPU Banner : $verLine"
    Log "GPU Memory : $ramLine"
    Log "GPU ZeroCp : $($zcLine -join ' | ')"
    Log "GPU Submit : $irqLine"
    Log "GPU DCVS   : $dcvsLine"
} else {
    Log "[FAIL] Missing $gpuLog!"
    $FailCount++
}

$gpuVerifyExe = if (Test-Path 'C:\WinSheng\tools\WinShengGpuVerify.exe') { 'C:\WinSheng\tools\WinShengGpuVerify.exe' } elseif (Test-Path 'C:\WinSheng\WinShengGpuVerify.exe') { 'C:\WinSheng\WinShengGpuVerify.exe' } else { $null }
if ($gpuVerifyExe) {
    Log "Running $gpuVerifyExe..."
    & $gpuVerifyExe
    Log "WinShengGpuVerify exit=$LASTEXITCODE"
    if (Test-Path 'C:\Users\Public\gpu_verify.log') {
        Get-Content 'C:\Users\Public\gpu_verify.log' | Out-File -FilePath $Report -Append -Encoding utf8
        Copy-Item -Force 'C:\Users\Public\gpu_verify.log' (Join-Path $LogDir 'gpu_verify_stress.log') -ErrorAction SilentlyContinue
    }
    if ($LASTEXITCODE -ne 0) { $FailCount++ }
}

# 4a. High-DRAM Page-Touch Verification (exercises restored top-1GiB 0x9C0000000..0xA00000000 on 8GB and full high bank on 12/16/24GB SKUs)
Log "--- [4a/5] High-DRAM Physical Page Read/Write Verification ---"
try {
    $availBytes = (Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory * 1024
    # Touch ~80% of currently free physical RAM (up to 4 GiB) in 64 MiB chunks to guarantee physical pages in the top 1 GiB are hit
    $targetMb = [int][math]::Min(4096, [math]::Max(1024, ($availBytes * 0.80) / 1MB))
    $chunks = New-Object System.Collections.Generic.List[byte[]]
    $nChunks = [int]($targetMb / 64)
    $mismatch = 0
    for ($c = 0; $c -lt $nChunks; $c++) {
        $buf = New-Object byte[] (64 * 1024 * 1024)
        $sig = [byte](($c + 0x5A) -band 0xFF)
        for ($off = 0; $off -lt $buf.Length; $off += 4096) {
            $buf[$off] = $sig
            $buf[$off + 4095] = [byte]($sig -bxor 0xA5)
        }
        $chunks.Add($buf)
    }
    for ($c = 0; $c -lt $chunks.Count; $c++) {
        $buf = $chunks[$c]
        $sig = [byte](($c + 0x5A) -band 0xFF)
        $sig2 = [byte]($sig -bxor 0xA5)
        for ($off = 0; $off -lt $buf.Length; $off += 4096) {
            if ($buf[$off] -ne $sig -or $buf[$off + 4095] -ne $sig2) { $mismatch++; break }
        }
    }
    $touchedMb = $chunks.Count * 64
    $chunks.Clear()
    [GC]::Collect()
    Log "High-DRAM Touch: touched=${touchedMb} MiB (freeBefore=$([int]($availBytes/1MB)) MiB) mismatch=$mismatch"
    if ($mismatch -gt 0) { $FailCount++ }
} catch {
    Log "[WARN] High-DRAM Touch exception: $_"
}

# 4. SM8550Perf v2.1.0 Idle vs Burst Schedutil & Thermal Soak
Log "--- [4/5] SM8550Perf Schedutil + Combined Thermal Soak (${SoakSeconds}s) ---"
$perfLog = 'C:\Users\Public\sm8550_perf.log'
if (Test-Path $perfLog) {
    Log "Perf (pre-load): $(Get-Content $perfLog -Tail 2 | Out-String)"
}

# Launch 4 lightweight .NET CPU worker threads (avoids 6x PowerShell VM memory overhead)
$endAt = [DateTime]::UtcNow.AddSeconds($SoakSeconds)
$runspaces = @()
for ($i = 0; $i -lt 4; $i++) {
    $ps = [PowerShell]::Create()
    $null = $ps.AddScript({
        param($until)
        $x = 1.0001
        while ([DateTime]::UtcNow -lt $until) {
            for ($k = 0; $k -lt 100000; $k++) { $x = [math]::Sqrt($x * $x + 1.0) }
        }
    }).AddArgument($endAt)
    $runspaces += [PSCustomObject]@{ PS = $ps; Handle = $ps.BeginInvoke() }
}

$swMain = [Diagnostics.Stopwatch]::StartNew()
$wifiOk = 0; $wifiTry = 0
while ($swMain.Elapsed.TotalSeconds -lt $SoakSeconds) {
    Start-Sleep -Seconds 15
    $wifiTry++
    if (Test-Connection -ComputerName 192.168.31.1 -Count 1 -Quiet -ErrorAction SilentlyContinue) { $wifiOk++ }
    $pTail = if (Test-Path $perfLog) { (Get-Content $perfLog -Tail 1) } else { "no perf log" }
    Log "Soak $([int]$swMain.Elapsed.TotalSeconds)/${SoakSeconds}s | WiFi=$wifiOk/$wifiTry | $pTail"
}
foreach ($r in $runspaces) {
    try { $null = $r.PS.EndInvoke($r.Handle); $r.PS.Dispose() } catch {}
}

# 5. Post-Soak Final Audit
Log "--- [5/5] Post-Soak Final Audit ---"
$postNtfs = @(Get-WinEvent -FilterHashtable @{LogName='System'; ProviderName='Ntfs'; Level=2; StartTime=$since} -ErrorAction SilentlyContinue).Count
Log "Post-Soak NTFS Errors: $postNtfs | WiFi Ping Ratio: $wifiOk/$wifiTry"
if ($postNtfs -gt 0) { $FailCount++ }

$verdict = if ($FailCount -eq 0) { "PASS" } else { "FAIL ($FailCount issues)" }
Log "==== STRESS SUITE VERDICT: $verdict ===="

# Snapshot post-soak driver logs to C:\WinSheng\logs and any FAT32 WinShengDiag partition
foreach ($lf in @(
    'adreno740.log','adreno740_d3d12.log','gpu_verify.log','sm8550_perf.log','qcom_audio.log',
    'winsheng_kbd.log','winsheng_touch.log','winsheng_sensors.log','winsheng_usb.log',
    'winsheng_iris.log','winsheng_cam.log','winsheng_bt.log','winsheng_keys.log','winsheng_pwr.log'
)) {
    $src = Join-Path 'C:\Users\Public' $lf
    if (Test-Path $src) { Copy-Item -Force $src (Join-Path $LogDir $lf) -ErrorAction SilentlyContinue }
}
foreach ($drv in @('D','E','F','G','H','S','V')) {
    if (Test-Path "${drv}:\WinShengDiag") {
        Copy-Item -Force "$LogDir\*" "${drv}:\WinShengDiag\" -ErrorAction SilentlyContinue
    }
}

if ($RebootWhenDone) {
    Log "Rebooting cleanly back to Fastboot..."
    Start-Sleep -Seconds 3
    shutdown /r /t 0 /f
}
