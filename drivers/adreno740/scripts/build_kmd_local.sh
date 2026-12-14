#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
project="$(cd "$ROOT/../.." && pwd)"
case "${ADRENO_TARGET:-uke}" in
  uke)
    # Share the strict Linux WDK build with the full Pad 7 driver pack.
    kmd="${KMD_ROOT:-$ROOT/kmd}"
    if [[ ! -f "$kmd/Adreno732.inf" && -z "${KMD_ROOT:-}" ]]; then
      kmd="$project/../Adreno740-KMD"
    fi
    args=()
    if [[ -n "${WIN_CC:-}" ]]; then args+=(--clang "$WIN_CC"); fi
    if [[ -n "${WIN_LLD:-}" ]]; then args+=(--lld-link "$WIN_LLD"); fi
    if [[ -n "${WIN_RC:-}" ]]; then args+=(--llvm-rc "$WIN_RC"); fi
    if [[ -n "${OSSLSIGNCODE:-}" ]]; then args+=(--osslsigncode "$OSSLSIGNCODE"); fi
    exec python3 "$project/scripts/build_uke_gpu_pack.py" --kmd "$kmd" \
      --sys-only "${1:-$ROOT/build_local/uke}/Adreno732.sys" "${args[@]}"
    ;;
  sheng) ;;
  *) echo "ADRENO_TARGET must be uke or sheng" >&2; exit 2 ;;
esac

WDK="${WDK_ROOT:-$HOME/.winsheng_wdk/c}"
VER="$(ls "$WDK/Include" | head -n 1)"
CC="${WIN_CC:-/opt/homebrew/opt/llvm/bin/clang}"
LLD="${WIN_LLD:-/opt/homebrew/bin/lld-link}"
RC="${WIN_RC:-/opt/homebrew/opt/llvm/bin/llvm-rc}"
OSSL="${OSSLSIGNCODE:-/opt/homebrew/bin/osslsigncode}"
SRC="${KMD_ROOT:-$ROOT/kmd}/src"
OUT="${1:-$ROOT/build_local/v278}"
if [ -z "${CERT_DIR:-}" ]; then
  if [ -d "$ROOT/../../kit/SM8550Kit/certs" ]; then
    CERT_DIR="$ROOT/../../kit/SM8550Kit/certs"
  elif [ -d "$ROOT/../../../SM8550Kit/certs" ]; then
    CERT_DIR="$ROOT/../../../SM8550Kit/certs"
  else
    CERT_DIR="$ROOT/../SM8550Kit/certs"
  fi
fi
mkdir -p "$OUT"
# Never link stale objects from previous builds or remove unrelated files.
OBJS=()

CFLAGS=(
  --target=aarch64-pc-windows-msvc
  -fms-extensions -fms-compatibility -fms-compatibility-version=19.38
  -D_ARM64_ -DARM64 -D_WIN64 -D_KERNEL_MODE -DNTDDI_VERSION=0x0A00000F
  -DPOOL_ZERO_DOWN_LEVEL_SUPPORT=1
  -ffreestanding -fno-builtin -fno-stack-protector -mno-stack-arg-probe
  -O2 -Wall -Wextra -Werror
  -I"$SRC"
  -I"$SRC/.."
  -isystem "$WDK/Include/$VER/km"
  -isystem "$WDK/Include/$VER/shared"
  -isystem "$WDK/Include/$VER/km/crt"
)

# Microsoft headers include each other with inconsistent case. Use the same
# Clang VFS overlay as the uke build on case-sensitive hosts.
python3 - "$project/scripts" "$OUT/windows-hdrs.json" "$WDK/Include/$VER" <<'PYTHON'
from pathlib import Path
import sys

sys.path.insert(0, sys.argv[1])
from build_uke_gpu_pack import header_overlay

base = Path(sys.argv[3]).resolve(strict=True)
header_overlay(Path(sys.argv[2]), [base / "km", base / "shared"])
PYTHON
CFLAGS+=(-ivfsoverlay "$OUT/windows-hdrs.json")

for f in a740_sched.c ddi.c disp.c disp_mpo.c dp.c eng.c hw.c log.c msm.c; do
  "$CC" "${CFLAGS[@]}" -c "$SRC/$f" -o "$OUT/${f%.c}.obj"
  OBJS+=("$OUT/${f%.c}.obj")
done
"$CC" --target=aarch64-pc-windows-msvc -c "$SRC/smc_arm64.S" -o "$OUT/smc_arm64.obj"
RES_ARGS=()
if [ -f "$SRC/adreno740.rc" ]; then
  "$RC" -FO "$OUT/adreno740.res" -- "$SRC/adreno740.rc"
  RES_ARGS=("$OUT/adreno740.res")
fi

"$LLD" /NOLOGO /DRIVER /SUBSYSTEM:NATIVE,10.00 /OSVERSION:10.0 \
  /BASE:0x1C0000000 /DYNAMICBASE /HIGHENTROPYVA /FIXED:NO /NXCOMPAT \
  /TSAWARE:NO /INTEGRITYCHECK /INCREMENTAL:NO /MERGE:.rdata=.text \
  /ENTRY:GsDriverEntry \
  /OUT:"$OUT/Adreno740_unsigned.sys" \
  "${OBJS[@]}" "$OUT/smc_arm64.obj" \
  "${RES_ARGS[@]}" \
  "$WDK/Lib/$VER/km/arm64/ntoskrnl.lib" \
  "$WDK/Lib/$VER/km/arm64/hal.lib" \
  "$WDK/Lib/$VER/km/arm64/displib.lib" \
  "$WDK/Lib/$VER/km/arm64/libcntpr.lib" \
  "$WDK/Lib/$VER/km/arm64/bufferoverflowfastfailk.lib"

rm -f "$OUT/Adreno740.sys"
"$OSSL" sign -certs "$CERT_DIR/winsheng_test.pem" -key "$CERT_DIR/winsheng_test.key" \
  -h sha256 -n "WinSheng Adreno740 WDDM 2.7 KMD" \
  -in "$OUT/Adreno740_unsigned.sys" -out "$OUT/Adreno740.sys"

python3 - "$OUT/Adreno740.sys" << 'PY'
import sys, struct, hashlib
p = sys.argv[1]
d = open(p, "rb").read()
pe = struct.unpack_from("<I", d, 0x3c)[0]
mach = struct.unpack_from("<H", d, pe+4)[0]
sub = struct.unpack_from("<H", d, pe+24+68)[0]
dllc = struct.unpack_from("<H", d, pe+24+70)[0]
print(f"[OK] {p}: {len(d):,} B | mach=0x{mach:04x} sub={sub} dllc=0x{dllc:04x} | sha256={hashlib.sha256(d).hexdigest()}")
assert mach == 0xaa64 and sub == 1 and dllc == 0x01e0
PY
