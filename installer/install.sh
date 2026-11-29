#!/usr/bin/env bash
# WinSheng One-Click Installer for Xiaomi Pad 6S Pro 12.4 (sheng, SM8550)
# Supports macOS & Linux | Dual-Boot (preserve Android + userdata) or Single-Boot
# Only requires a Windows 11 26H2 ARM64 ISO!
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
UEFI_IMG="${UEFI_IMG:-$REPO_ROOT/dist/UEFI-sheng.img}"
DEBUG_LINUX_IMG="${DEBUG_LINUX_IMG:-$REPO_ROOT/dist/sheng-debug-linux-v2.img}"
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
    --non-interactive) NON_INTERACTIVE=1; shift ;;
    --dry-run) SKIP_FLASH=1; shift ;;
    -h|--help) usage; exit 0 ;;
    *) echo "Unknown option: $1"; usage; exit 1 ;;
  esac
done

echo "========================================================================"
echo "  WinSheng One-Click Windows 11 26H2 ARM64 Installer (Xiaomi Pad 6S Pro)"
echo "========================================================================"

for tool in python3 fastboot wimlib-imagex; do
  if ! command -v "$tool" >/dev/null 2>&1; then
    if [[ "$SKIP_FLASH" == "1" && "$tool" == "fastboot" ]]; then continue; fi
    echo "[ERROR] Missing required tool: $tool"
    echo "  macOS: brew install android-platform-tools wimlib"
    echo "  Linux: sudo apt install android-tools-fastboot wimtools"
    exit 1
  fi
done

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
[[ "$MODE" == "dual" ]] && echo "  Repartition : $REPARTITION (Windows = ${WIN_GB} GB, ESP = 256 MiB)"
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
if [[ ! -f "$DEBUG_LINUX_IMG" ]]; then
  echo "[ERROR] Missing staging Linux kernel: $DEBUG_LINUX_IMG"
  exit 1
fi

if [[ "$MODE" == "dual" && "$REPARTITION" == "yes" ]]; then
  echo "[STEP 2/4] Booting WinSheng staging Linux for safe Dual-Boot GPT shrink/create..."
  echo "  Protected partitions 1..28 (xbl/abl/persist/modemst/super) will NEVER be touched."
  fastboot -s "$SERIAL" boot "$DEBUG_LINUX_IMG"
  for _ in $(seq 1 40); do
    [[ -e /dev/cu.usbmodemshenglog1 || -e /dev/ttyACM0 ]] && break
    sleep 0.5
  done
  SERIAL_DEV="/dev/cu.usbmodemshenglog1"
  [[ ! -e "$SERIAL_DEV" && -e /dev/ttyACM0 ]] && SERIAL_DEV="/dev/ttyACM0"
  if [[ ! -e "$SERIAL_DEV" ]]; then
    echo "[ERROR] Staging Linux USB serial did not appear!"
    exit 1
  fi
  echo "[OK] Connected to staging Linux on $SERIAL_DEV"

  python3 - "$SERIAL_DEV" "$WIN_GB" << 'PY'
import os, re, select, sys, termios, time

dev, win_gb = sys.argv[1], int(sys.argv[2])
fd = os.open(dev, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
attrs = termios.tcgetattr(fd)
attrs[0] = 0; attrs[1] = 0; attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL; attrs[3] = 0
termios.tcsetattr(fd, termios.TCSANOW, attrs)

def run(cmd, marker, timeout=120.0):
    os.write(fd, (cmd + f"\necho {marker}_$?\n").encode())
    buf = ""
    end = time.time() + timeout
    while time.time() < end:
        r, _, _ = select.select([fd], [], [], 0.1)
        if r:
            try: buf += os.read(fd, 65536).decode("utf-8", errors="replace")
            except BlockingIOError: pass
        if marker + "_" in buf: break
    return buf

os.write(fd, b"\x03\n")
time.sleep(0.3)
run("stty -echo && for i in $(seq 1 20); do mdev -s 2>/dev/null || true; [ -b /dev/sda29 ] && break; sleep 0.5; done", "S0", 15)
info = run("cat /sys/block/sda/sda29/start /sys/block/sda/sda29/size /sys/block/sda/queue/logical_block_size", "I0", 10)
nums = [int(x) for x in re.findall(r"\b\d+\b", info) if int(x) >= 512]
assert len(nums) >= 3, f"Could not read sda29 geometry: {info}"
u_start_512, u_size_512, lbs = nums[0], nums[1], nums[2]
total_bytes = u_size_512 * 512
esp_bytes   = 256 * 1024 * 1024
stage_bytes = 9 * 1024 * 1024 * 1024
win_bytes   = win_gb * 1024 * 1024 * 1024
need_bytes  = esp_bytes + stage_bytes + win_bytes
min_android = 16 * 1024 * 1024 * 1024
assert total_bytes >= need_bytes + min_android, f"userdata too small ({total_bytes // (1024**3)} GiB) for {win_gb} GiB Windows + 16 GiB Android!"

new_u_bytes = (total_bytes - need_bytes) & ~((1024 * 1024) - 1)
new_u_mb = new_u_bytes // (1024 * 1024)
print(f"[INFO] Shrinking Android userdata to {new_u_mb // 1024} GiB; creating winesp(256M) + winstage(6G) + win11({win_gb}G)...")

# If userdata is ext4, shrink filesystem safely before resizing GPT
fstype = run("blkid /dev/sda29 2>&1 || true", "FS", 10)
if "ext4" in fstype:
    print(run(f"e2fsck -fy /dev/sda29 && resize2fs /dev/sda29 {new_u_mb}M", "R2", 120).strip())

# Repartition ONLY partitions >= 29 (never touch 1..28!)
part_cmd = (
    f"sgdisk -d 32 -d 31 -d 30 /dev/sda 2>/dev/null || true; "
    f"sgdisk -d 29 /dev/sda && "
    f"sgdisk -n 29:{u_start_512 * 512 // lbs}:+{new_u_mb}M -c 29:userdata /dev/sda && "
    f"sgdisk -n 30:0:+256M -t 30:EF00 -c 30:winesp /dev/sda && "
    f"sgdisk -n 31:0:+9216M -t 31:0700 -c 31:winstage /dev/sda && "
    f"sgdisk -n 32:0:+{win_gb}G -t 32:0700 -c 32:win11 /dev/sda && "
    f"sgdisk -p /dev/sda | tail -n 8 && sync"
)
out = run(part_cmd, "PT", 30)
print(out.strip())
assert "PT_0" in out, f"GPT repartition failed: {out}"
print("[OK] Dual-Boot GPT updated cleanly! Rebooting to Fastboot so ABL refreshes GPT...")
os.write(fd, b"reboot bootloader\n")
time.sleep(0.5)
os.close(fd)
PY

  until fastboot -s "$SERIAL" getvar product 2>&1 | grep -q "product:"; do
    sleep 1
  done
else
  echo "[STEP 2/4] Skipping GPT repartition (mode=$MODE, repartition=$REPARTITION)."
fi

TARGET_STAGE_PART="winstage"
[[ "$MODE" == "single" ]] && TARGET_STAGE_PART="super"
echo "[STEP 3/4] Flashing sparse FAT32 WinPE staging image to '$TARGET_STAGE_PART' via Fastboot (USB 3.0)..."
fastboot -s "$SERIAL" flash -S 512M "$TARGET_STAGE_PART" "$STAGE_IMG"

echo "[STEP 4/4] Booting WinSheng UEFI into unattended WinPE installer..."
echo "  WinPE will automatically format target partitions, apply Windows 11 26H2,"
echo "  inject all 12 signed SM8550 ARM64 drivers + UMDs + firmware, configure UEFI BCD,"
echo "  and reboot directly into Windows 11 desktop!"
fastboot -s "$SERIAL" boot "$UEFI_IMG"
echo ""
echo "[OK] Handed off to WinPE! Do not disconnect power until Windows 11 desktop appears."
echo "     Dual-Boot tip: reboot normally for Android, or run 'fastboot boot UEFI-sheng.img' for Windows 11."
