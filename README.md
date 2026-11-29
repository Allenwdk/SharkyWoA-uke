# Sheng — Windows 11 26H2 ARM64 for Xiaomi Pad 6S Pro 12.4 (`sheng`, SM8550)

Modular open-source UEFI, ACPI, signed ARM64 kernel drivers, native GPU/Video UMDs, and a **one-click Dual-Boot / Single-Boot Windows 11 26H2 ARM64 installer** (`.sh` for macOS/Linux & `.bat` for Windows) for the Xiaomi Pad 6S Pro 12.4 (`sheng`, Qualcomm SM8550 / Adreno 740).

> **Only prerequisite:** bring your own **Windows 11 26H2 ARM64 ISO**.

## One-Click Installer (Dual-Boot or Single-Boot)

- **macOS / Linux**:
  ```bash
  ./installer/install.sh
  ```
- **Windows (Run as Administrator)**:
  ```bat
  installer\install.bat
  ```

The interactive installer prompts for:
1. **Install Mode**:
   - **Dual-Boot**: preserves Android (`super`, shrunk `userdata`, stock `boot_a`/`boot_b`), allows repartitioning and entering a custom Windows partition size (GB).
   - **Single-Boot**: installs full-disk Windows 11 on `userdata` + `rescue` ESP.
2. **Windows Account**: username and password (password may be left empty for automatic login).
3. **Windows 11 26H2 ARM64 ISO**: automatically extracts, splits `install.wim` into FAT32-safe `.swm` chunks, generates `unattend.xml`, injects WinPE automation, bundles all signed drivers + firmware, and enters WinPE to finish partitioning, installation, driver injection, and UEFI BCD setup unattended.

## Multi-Repository Architecture (`components.toml`)

| Component | Repository | Role |
|---|---|---|
| Core Kit | `rponeawa/SM8550Kit` | Shared SM8550 MMIO, RPMh, KLog, local Clang+lld-link+osslsigncode toolchain |
| UEFI & ACPI | `rponeawa/UEFI-sheng` | Mu-Silicium UEFI, dynamic 8/12/16 GB RAM map, UFS 4.0, PCIe0 ECAM, SMMU G735 |
| GPU & Display | `rponeawa/Adreno740` | WDDM 2.7 KMD (3048×2032@120Hz zero-copy DPU9 scanout, dynamic RAM CommitLimit, GMU devfreq DCVS, RBBM 0x0037 IRQ, 4-ring preempt, GpuMmu) + D3D11/D3D12/Vulkan/OpenGL UMDs |
| CPU & Thermal | `rponeawa/SM8550Perf` | Mainline `qcom-cpufreq-hw` + `schedutil` per-cluster EPSS DVFS (L3/Silver/Gold/Prime), TSENS v2 thermal zones, S0ix DRIPS |
| Video Codec | `rponeawa/QcomIris` | SM8550 Iris VPU H.264/HEVC/VP9/AV1 hardware decode/encode + D3D11VA/MFT |
| Wi-Fi 7 & BT | `rponeawa/QcomWcn7850` | Qualcomm WCN7850 PCIe0 Wi-Fi 7 + UART Bluetooth 5.3 |
| Audio | `rponeawa/QcomAudio` | 6× CS35L43 speaker amps + ADSP audio |
| Touch & Pen | `rponeawa/NovatekTouch` | Novatek NT36532E SPI touchscreen + stylus |
| Keyboard | `rponeawa/NanosicKeyboard` | Nanosic WN8030 magnetic keyboard + touchpad |
| Power | `rponeawa/QcomPower` | PMIC/GLINK battery manager + hardware keys |
| Sensors | `rponeawa/QcomSensors` | IMU, ALS, Hall lid sensors, fingerprint |
| Camera | `rponeawa/QcomCamera` | Titan 780 MIPI CSI-2 rear S5KJN1 + front OV32D40 |
| USB-C & DP | `rponeawa/QcomUsb` | DWC3 USB3 + PS5169 DP Alt-Mode |

## Local Toolchains

- **UEFI**: `docker exec winuefi-builder bash /winuefi/scripts/build_local.sh` (~11s, builds both `UEFI-sheng.img` and `UEFI-sheng-test.img`)
- **Adreno 740 KMD**: `bash Adreno740/scripts/build_kmd_local.sh` (~4s, Clang + lld-link + WDK 10.0.26100 + osslsigncode)
- **Modular SM8550 Drivers**: `python3 Sheng/scripts/build_all_drivers.py` (~5s)
