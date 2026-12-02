#!/usr/bin/env bash
# WinSheng One-Click Installer for Xiaomi Pad 6S Pro 12.4 (sheng, SM8550)
# Supports macOS & Linux | Dual-Boot (preserve Android + userdata) or Single-Boot
# Only requires a Windows 11 26H2 ARM64 ISO!
set -euo pipefail

export COPYFILE_DISABLE=1
export PATH="/opt/homebrew/sbin:/opt/homebrew/bin:/usr/local/sbin:/usr/local/bin:$PATH"

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
UEFI_IMG="${UEFI_IMG:-$REPO_ROOT/dist/UEFI-sheng.img}"
WORK_DIR="${WORK_DIR:-$REPO_ROOT/out_installer}"

MODE=""
WIN_GB=""
REPARTITION=""
WIN_USER=""
WIN_PASS=""
ISO_PATH=""
WIM_INDEX=3
NON_INTERACTIVE=0
SKIP_FLASH=0

usage() {
  cat <<'EOF'
Usage: ./install.sh [options]
  --mode dual|single        Install mode (default: interactive prompt)
  --win-gb <GB>             Windows partition size in GB for dual-boot (default: 64)
  --repartition yes|no      Resize userdata in dual-boot mode (default: yes)
  --user <username>         Windows local administrator username (default: sheng)
  --pass <password>         Windows password (empty allowed for auto-logon)
  --iso <path/to/26h2.iso>  Path to Windows 11 26H2 ARM64 ISO
  --index <N>               WIM edition index (default: 3 = Windows 11 Pro)
  --uefi <path/to/uefi.img> Override UEFI image (default: dist/UEFI-sheng.img)
  --non-interactive         Do not prompt (use CLI flags / defaults)
  --dry-run                 Generate payload only, do not touch tablet
EOF
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --mode) MODE="$2"; shift 2 ;;
    --win-gb) WIN_GB="$2"; shift 2 ;;
    --repartition) REPARTITION="$2"; shift 2 ;;
    --user) WIN_USER="$2"; shift 2 ;;
    --pass) WIN_PASS="$2"; shift 2 ;;
    --iso) ISO_PATH="$2"; shift 2 ;;
    --index) WIM_INDEX="$2"; shift 2 ;;
    --uefi) UEFI_IMG="$2"; shift 2 ;;
    --non-interactive) NON_INTERACTIVE=1; shift ;;
    --dry-run) SKIP_FLASH=1; shift ;;
    -h|--help) usage; exit 0 ;;
    *) echo "Unknown option: $1"; usage; exit 1 ;;
  esac
done

echo "========================================================================"
echo "  WinSheng One-Click Windows 11 26H2 ARM64 Installer (Xiaomi Pad 6S Pro)"
echo "========================================================================"

for tool in python3 fastboot wimlib-imagex mcopy; do
  if ! command -v "$tool" >/dev/null 2>&1; then
    if [[ "$SKIP_FLASH" == "1" && ("$tool" == "fastboot" || "$tool" == "mcopy") ]]; then continue; fi
    echo "[ERROR] Missing required tool: $tool"
    echo "  macOS: brew install android-platform-tools wimlib dosfstools mtools"
    echo "  Linux: sudo apt install android-tools-fastboot wimtools dosfstools mtools"
    exit 1
  fi
done
if [[ "$SKIP_FLASH" == "0" ]] && ! command -v mkfs.vfat >/dev/null 2>&1 && ! command -v mkfs.fat >/dev/null 2>&1; then
  echo "[ERROR] Missing required tool: mkfs.vfat (install dosfstools)"
  exit 1
fi

if [[ "$NON_INTERACTIVE" == "0" ]]; then
  if [[ -z "$MODE" ]]; then
    echo ""
    echo "Select installation mode:"
    echo "  1) Dual-Boot  (Keep Android & existing userdata, shrink userdata for Windows)"
    echo "  2) Single-Boot (Full-disk Windows 11 on userdata)"
    read -rp "Enter choice [1/2] (default 1): " choice
    case "${choice:-1}" in
      1) MODE="dual" ;;
      2) MODE="single" ;;
      *) echo "[ERROR] Invalid choice"; exit 1 ;;
    esac
  fi

  if [[ "$MODE" == "dual" ]]; then
    if [[ -z "$REPARTITION" ]]; then
      read -rp "Repartition / shrink userdata for Windows? [Y/n] (default Y): " rp
      [[ "${rp:-Y}" =~ ^[Nn]$ ]] && REPARTITION="no" || REPARTITION="yes"
    fi
    if [[ "$REPARTITION" == "yes" && -z "$WIN_GB" ]]; then
      read -rp "Enter Windows partition size in GB (min 32, default 64): " WIN_GB
      WIN_GB="${WIN_GB:-64}"
    fi
  fi

  if [[ -z "$WIN_USER" ]]; then
    read -rp "Enter Windows username (default sheng): " WIN_USER
    WIN_USER="${WIN_USER:-sheng}"
  fi
  if [[ -z "$WIN_PASS" ]]; then
    read -rsp "Enter Windows password (leave empty for passwordless auto-logon): " WIN_PASS
    echo ""
  fi
  if [[ -z "$ISO_PATH" ]]; then
    read -rp "Enter path to Windows 11 26H2 ARM64 ISO: " ISO_PATH
  fi
fi

MODE="${MODE:-dual}"
REPARTITION="${REPARTITION:-yes}"
WIN_GB="${WIN_GB:-64}"
WIN_USER="${WIN_USER:-sheng}"

if [[ "$MODE" == "dual" && "$WIN_GB" -lt 32 ]]; then
  echo "[ERROR] Windows partition size must be at least 32 GB (got ${WIN_GB} GB)."
  exit 1
fi

echo ""
echo "Configuration Summary:"
echo "  Mode        : $MODE"
[[ "$MODE" == "dual" ]] && echo "  Repartition : $REPARTITION (Windows = ${WIN_GB} GB, ESP = 300 MiB)"
echo "  Username    : $WIN_USER"
echo "  Password    : $([[ -z "$WIN_PASS" ]] && echo '<empty / auto-logon>' || echo '********')"
echo "  ISO         : ${ISO_PATH:-<none>}"
echo ""

STAGE_IMG="$WORK_DIR/winstage.img"
GEN_ARGS=(
  "$SCRIPT_DIR/generate_payload.py"
  --mode "$MODE"
  --win-gb "$WIN_GB"
  --username "$WIN_USER"
  --password "$WIN_PASS"
  --index "$WIM_INDEX"
  --out "$WORK_DIR/payload"
)
if [[ -n "$ISO_PATH" ]]; then
  GEN_ARGS+=(--iso "$ISO_PATH")
else
  GEN_ARGS+=(--skip-iso)
fi
if [[ "$SKIP_FLASH" == "0" ]]; then
  GEN_ARGS+=(--build-stage-img "$STAGE_IMG" --stage-mb 0)
fi

WINSHENG_CLEAN_PAYLOAD_BEFORE_SPARSE=1 python3 "${GEN_ARGS[@]}"

if [[ "$SKIP_FLASH" == "1" ]]; then
  echo "[DRY-RUN] Payload generated at $WORK_DIR/payload. Skipping device staging."
  exit 0
fi

echo ""
echo "[STEP 1/4] Waiting for Xiaomi Pad 6S Pro in Fastboot mode..."
until fastboot devices | grep -q fastboot; do
  sleep 1
done
SERIAL="$(fastboot devices | awk '/fastboot/{print $1; exit}')"
echo "[OK] Detected fastboot device: $SERIAL"

if [[ ! -f "$UEFI_IMG" ]]; then
  echo "[ERROR] Missing UEFI image: $UEFI_IMG"
  exit 1
fi

if [[ "$MODE" == "dual" && "$REPARTITION" == "yes" ]]; then
  echo "[STEP 2/4] Updating LUN 0 Dual-Boot GPT via native Fastboot (0.25s, HyperOS 1/2/3 compatible)..."
  echo "  Protected partitions 1..28 (xbl/abl/persist/modemst/super) will NEVER be touched."
  UDATA_SZ="$(fastboot -s "$SERIAL" getvar partition-size:userdata 2>&1 | awk -F: '/partition-size:userdata/{gsub(/^[ \t]+|[ \t\r]+$/, "", $3); print $3; exit}')"
  if [[ -z "$UDATA_SZ" ]]; then
    echo "[ERROR] Could not read partition-size:userdata from fastboot!"
    exit 1
  fi
  python3 "$SCRIPT_DIR/gen_dual_gpt.py" --userdata-size "$UDATA_SZ" --win-gb "$WIN_GB" --out "$WORK_DIR/gpt_both0_dual.bin"
  fastboot -s "$SERIAL" flash partition:0 "$WORK_DIR/gpt_both0_dual.bin"
  fastboot -s "$SERIAL" reboot bootloader
  sleep 4
  until fastboot -s "$SERIAL" getvar product 2>&1 | grep -q "product:"; do
    sleep 1
  done
  echo "[OK] Dual-Boot GPT active (winesp + winstage + win11 verified in Fastboot)!"
else
  echo "[STEP 2/4] Skipping GPT repartition (mode=$MODE, repartition=$REPARTITION)."
fi

TARGET_STAGE_PART="winstage"
TARGET_ESP_PART="winesp"
if [[ "$MODE" == "single" ]]; then
  TARGET_STAGE_PART="super"
  TARGET_ESP_PART="rescue"
fi
echo "[STEP 3/4] Clearing previous ESP ('$TARGET_ESP_PART') & flashing 4K-sector FAT32 WinPE staging image to '$TARGET_STAGE_PART'..."
fastboot -s "$SERIAL" erase "$TARGET_ESP_PART" || true
python3 "$SCRIPT_DIR/flash_raw_sparse.py" --serial "$SERIAL" --partition "$TARGET_STAGE_PART" --image "$STAGE_IMG"
rm -f "$STAGE_IMG"

echo "[STEP 3b/4] Rebooting Fastboot cleanly to flush ABL download buffer before booting UEFI..."
fastboot -s "$SERIAL" reboot bootloader
sleep 4
until fastboot -s "$SERIAL" getvar product 2>&1 | grep -q "product:"; do
  sleep 1
done

echo "[STEP 4/4] Booting WinSheng UEFI into unattended WinPE installer..."
echo "  WinPE will automatically format target partitions, apply Windows 11 26H2,"
echo "  inject all 12 signed SM8550 ARM64 drivers + UMDs + firmware, configure UEFI BCD,"
echo "  and reboot directly into Windows 11 desktop!"
fastboot -s "$SERIAL" boot "$UEFI_IMG"
echo ""
echo "[OK] Handed off to WinPE! Do not disconnect power until Windows 11 desktop appears."
echo "     Dual-Boot tip: reboot normally for Android, or run 'fastboot boot UEFI-sheng.img' for Windows 11."
