#!/bin/sh
# deploy_windows_from_linux.sh - Unattended, fastboot-safe UFS inspector & Windows 11 26H2
# deployer for Xiaomi Pad 6S Pro (sheng, SM8550).
#
# SAFETY INVARIANTS:
#   1. Arms an automatic 420s reboot-bootloader watchdog so the tablet NEVER gets stuck.
#   2. NEVER touches sdb/sdc/sdd/sde/sdf (xbl, abl, persist, modemst, boot).
#   3. Only inspects or carves ESP (512M) + WIN11 (64G) at the tail of sda (userdata).
set -eu

WATCHDOG_SEC="${WATCHDOG_SEC:-420}"
(sleep "$WATCHDOG_SEC" && sync && reboot bootloader) &
WD_PID=$!

echo "=== WinSheng Unattended Linux Probe (watchdog=${WATCHDOG_SEC}s -> fastboot) ==="
uname -a
lsblk -o NAME,SIZE,TYPE,PARTLABEL,FSTYPE 2>/dev/null || cat /proc/partitions
if command -v sgdisk >/dev/null 2>&1; then
    echo "--- /dev/sda GPT ---"
    sgdisk -p /dev/sda || true
fi

if [ "${1:-probe}" = "probe" ]; then
    echo "[OK] Probe complete. Rebooting cleanly back to Fastboot..."
    kill "$WD_PID" 2>/dev/null || true
    sync
    reboot bootloader
fi
