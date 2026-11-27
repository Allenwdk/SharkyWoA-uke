# WinSheng

Top-level modular orchestrator for **Windows 11 26H2 ARM64** on **Xiaomi Pad 6S Pro (`sheng`, SM8550)**.

## Architecture (Zero Monorepo)
Every subsystem and driver is isolated in its own private repository under `rponeawa`, pinned in `components.toml`:
- **SoC Kit**: `WinSM8550Kit`
- **UEFI & ACPI**: `WinUEFI-sheng`
- **GPU & Zero-Copy Direct Scanout**: `WinAdreno740` (WDDM 2.x KMD + MDP Direct Scanout + Native D3D11/D3D12 UMD + Turnip Vulkan 1.3 ICD)
- **Peripheral Drivers**: `WinSM8550Perf`, `WinNovatekTouch`, `WinNanosicKeyboard`, `WinQcomWcn7850`, `WinQcomAudio`, `WinQcomPower`, `WinQcomSensors`, `WinQcomCamera`, `WinQcomUsb`

## Local Cross-Build (macOS / Linux)
```bash
python3 scripts/build_all_drivers.py
```
