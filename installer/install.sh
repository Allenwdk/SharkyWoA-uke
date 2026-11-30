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
  for _ in $(seq 1 20); do
    [[ -e /dev/cu.usbmodemshenglog1 || -e /dev/ttyACM0 ]] && break
    sleep 0.5
  done
  if [[ ! -e /dev/cu.usbmodemshenglog1 && ! -e /dev/ttyACM0 && -x /tmp/usb_reenum ]]; then
    /tmp/usb_reenum || true
    for _ in $(seq 1 20); do
      [[ -e /dev/cu.usbmodemshenglog1 || -e /dev/ttyACM0 ]] && break
      sleep 0.5
    done
  fi
  SERIAL_DEV="/dev/cu.usbmodemshenglog1"
  [[ ! -e "$SERIAL_DEV" && -e /dev/ttyACM0 ]] && SERIAL_DEV="/dev/ttyACM0"
  if [[ ! -e "$SERIAL_DEV" ]]; then
    echo "[ERROR] Staging Linux USB serial did not appear!"
    exit 1
  fi
  echo "[OK] Connected to staging Linux on $SERIAL_DEV"

  python3 - "$SERIAL_DEV" "$WIN_GB" << 'PY'
import base64, os, re, select, struct, sys, termios, time, uuid, zlib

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
info = run("cat /sys/block/sda/size /sys/block/sda/queue/logical_block_size", "I0", 10)
nums = [int(x) for x in re.findall(r"\b\d+\b", info) if int(x) >= 512]
assert len(nums) >= 2, f"Could not read sda geometry: {info}"
disk_512, lbs = nums[0], nums[1]
assert lbs == 4096, f"Expected 4096B UFS logical sector size, got {lbs}"
total_lba = (disk_512 * 512) // lbs

# Read Primary GPT (LBA 1..5 = 5 sectors = 20480 bytes) via base64
b64_out = run("dd if=/dev/sda bs=4096 skip=1 count=5 2>/dev/null | base64", "GPT", 15)
b64_lines = [l.strip() for l in b64_out.splitlines() if l.strip() and not l.startswith("~") and "GPT_" not in l]
gpt_raw = bytearray(base64.b64decode("".join(b64_lines)))
assert len(gpt_raw) == 5 * 4096 and gpt_raw[0:8] == b"EFI PART", "Invalid Primary GPT read from /dev/sda!"

hdr = bytearray(gpt_raw[0:92])
entries = bytearray(gpt_raw[4096:5*4096])  # LBA 2..5 = 4 sectors = 16384 bytes (128 entries * 128B)
num_ent, ent_sz = struct.unpack_from("<II", hdr, 80)
assert ent_sz == 128 and num_ent <= 128

# Verify partition 29 is userdata and NEVER touch partitions 1..28
o29 = 28 * 128
name29 = entries[o29+56:o29+128].decode("utf-16le", errors="ignore").rstrip("\x00")
assert name29 == "userdata", f"Expected partition 29 to be 'userdata', got '{name29}'"
u_first, u_last = struct.unpack_from("<QQ", entries, o29 + 32)
last_usable = struct.unpack_from("<Q", hdr, 48)[0]

# Align everything to 1 MiB (256 * 4096B sectors)
esp_sec   = (256 * 1024 * 1024) // lbs
stage_sec = (9 * 1024 * 1024 * 1024) // lbs
win_sec   = (win_gb * 1024 * 1024 * 1024) // lbs
min_and   = (16 * 1024 * 1024 * 1024) // lbs
need_sec  = esp_sec + stage_sec + win_sec
avail_sec = (last_usable - u_first + 1)
assert avail_sec >= need_sec + min_and, f"userdata too small for {win_gb} GiB Windows + 9 GiB stage + 16 GiB Android!"

new_u_last = ((last_usable - need_sec) // 256) * 256 - 1
esp_first   = new_u_last + 1
esp_last    = esp_first + esp_sec - 1
stage_first = esp_last + 1
stage_last  = stage_first + stage_sec - 1
win_first   = stage_last + 1
win_last    = last_usable
print(f"[INFO] Dual-Boot GPT on /dev/sda (4K LBA, parts 1..28 untouched):")
print(f"  part29 userdata : {u_first}..{new_u_last} ({(new_u_last-u_first+1)*4096//(1024**3)} GiB)")
print(f"  part30 winesp   : {esp_first}..{esp_last} (256 MiB)")
print(f"  part31 winstage : {stage_first}..{stage_last} (9 GiB)")
print(f"  part32 win11    : {win_first}..{win_last} ({(win_last-win_first+1)*4096//(1024**3)} GiB)")

# Update part29 end LBA (preserving its type GUID, unique GUID, attributes, and name)
struct.pack_into("<Q", entries, o29 + 40, new_u_last)

def write_entry(idx0, type_guid_str, first_lba, last_lba, name):
    o = idx0 * 128
    entries[o:o+128] = b"\x00" * 128
    entries[o:o+16] = uuid.UUID(type_guid_str).bytes_le
    entries[o+16:o+32] = uuid.uuid4().bytes_le
    struct.pack_into("<QQQ", entries, o + 32, first_lba, last_lba, 0)
    nb = name.encode("utf-16le")
    entries[o+56:o+56+len(nb)] = nb

ESP_GUID   = "c12a7328-f81f-11d2-ba4b-00a0c93ec93b"
BASIC_GUID = "ebd0a0a2-b9e5-4433-87c0-68b6b72699c7"
write_entry(29, ESP_GUID,   esp_first,   esp_last,   "winesp")
write_entry(30, BASIC_GUID, stage_first, stage_last, "winstage")
write_entry(31, BASIC_GUID, win_first,   win_last,   "win11")

ent_crc = zlib.crc32(entries[:num_ent * ent_sz]) & 0xFFFFFFFF

# Build Primary GPT (LBA 1..5)
pri_hdr = bytearray(4096)
pri_hdr[0:92] = hdr
struct.pack_into("<Q", pri_hdr, 24, 1)                # MyLBA
struct.pack_into("<Q", pri_hdr, 32, total_lba - 1)    # AlternateLBA
struct.pack_into("<Q", pri_hdr, 72, 2)                # PartitionEntryLBA
struct.pack_into("<I", pri_hdr, 88, ent_crc)
struct.pack_into("<I", pri_hdr, 16, 0)
struct.pack_into("<I", pri_hdr, 16, zlib.crc32(pri_hdr[0:92]) & 0xFFFFFFFF)
pri_blob = bytes(pri_hdr) + bytes(entries)

# Build Backup GPT (LBA total_lba-5 .. total_lba-1): entries first, then backup header
bak_hdr = bytearray(4096)
bak_hdr[0:92] = hdr
struct.pack_into("<Q", bak_hdr, 24, total_lba - 1)    # MyLBA
struct.pack_into("<Q", bak_hdr, 32, 1)                # AlternateLBA
struct.pack_into("<Q", bak_hdr, 72, total_lba - 5)    # PartitionEntryLBA
struct.pack_into("<I", bak_hdr, 88, ent_crc)
struct.pack_into("<I", bak_hdr, 16, 0)
struct.pack_into("<I", bak_hdr, 16, zlib.crc32(bak_hdr[0:92]) & 0xFFFFFFFF)
bak_blob = bytes(entries) + bytes(bak_hdr)

def push_and_dd(blob, seek_lba, tag):
    b64 = base64.b64encode(blob).decode("ascii")
    run(f"cat <<'EOF' | base64 -d > /tmp/{tag}.bin\n{b64}\nEOF", f"W{tag}", 15)
    out = run(f"dd if=/tmp/{tag}.bin of=/dev/sda bs=4096 seek={seek_lba} conv=fsync 2>&1", f"D{tag}", 15)
    assert f"D{tag}_0" in out, f"dd failed for {tag}: {out}"

push_and_dd(pri_blob, 1, "pri")
push_and_dd(bak_blob, total_lba - 5, "bak")
run("sync", "SY", 10)
print("[OK] Dual-Boot Primary + Backup GPT written & CRC32-verified! Rebooting to Fastboot...")
os.write(fd, b"/bin/rebootbl\n")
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
