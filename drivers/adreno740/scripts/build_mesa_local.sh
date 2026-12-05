#!/usr/bin/env bash
set -euo pipefail
export PATH="/opt/llvm-mingw/bin:$PATH"

# Build authentic sheng Adreno 740 WDDM D3D10/11 UMD (d3d10umd.dll)
# using gitlab.freedesktop.org/max8rr8/mesa (branch viogpu_win, with gdikmt WDDM layer)
# + WinAdreno740/umd/mesa_overlay/overlay/* (topaz_wddm.cpp + freedreno/drm/wddm)
# + Adreno740/umd/mesa_overlay/final-tracked.patch

if [ ! -d /work/mesa_viogpu ]; then
  git clone --depth 1 --branch viogpu_win https://gitlab.freedesktop.org/max8rr8/mesa.git /work/mesa_viogpu
fi

cd /work/mesa_viogpu
if [ ! -d build-arm64 ] || [ "${RECONFIGURE:-0}" = "1" ]; then
  rm -rf build-arm64
  git checkout -- .
  cp -r /src/umd/mesa_overlay/overlay/* /work/mesa_viogpu/
  git apply --whitespace=nowarn /src/umd/mesa_overlay/final-tracked.patch
  python3 /src/umd/mesa_overlay/apply_d3d11_1_video.py /work/mesa_viogpu

  python3 - << 'PATCH_PY'
import glob
from pathlib import Path

wdk_inc = sorted(glob.glob("/tmp/wdk/c/Include/*"))[0]
p = Path("meson.build")
t = p.read_text()
extra = (
    "\n  pre_args += [\n"
    "    '-I/tmp/DirectX-Headers/include',\n"
    f"    '-idirafter{wdk_inc}/um',\n"
    f"    '-idirafter{wdk_inc}/shared',\n"
    f"    '-idirafter{wdk_inc}/km',\n"
    "    '-idirafter/tmp/wdk_shims',\n"
    "    '-Wno-error=int-conversion',\n"
    "    '-Wno-error=incompatible-pointer-types',\n"
    "  ]\n"
)
t = t.replace("               '-DFD_WDDM']\nendif", "               '-DFD_WDDM']\n" + extra + "endif", 1)
p.write_text(t)

dbg = Path("src/gallium/frontends/d3d10umd/Debug.cpp")
if dbg.is_file():
    dbg.write_text(dbg.read_text().replace('"int3"', '"brk #0xf000"').replace("'int3'", "'brk #0xf000'"))

sn = Path("src/util/strndup.h")
if sn.is_file() and "defined(strndup)" not in sn.read_text():
    sn.write_text(sn.read_text().replace("#if defined(_WIN32)", "#if defined(_WIN32) && !defined(strndup)"))

ir3h = Path("src/freedreno/ir3/ir3.h")
if ir3h.is_file():
    ir3h.write_text(ir3h.read_text().replace("(unsigned long)block", "(uintptr_t)block"))

f1 = Path("src/freedreno/drm/wddm/fd_wddm.c")
t1 = f1.read_text()
if "int fd_wddm_clock_gettime(int clk, struct timespec *ts);" not in t1:
    t1 = t1.replace("int fd_wddm_clock_gettime(int clk, struct timespec *ts)", "int fd_wddm_clock_gettime(int clk, struct timespec *ts);\nint fd_wddm_clock_gettime(int clk, struct timespec *ts)", 1)
if "int clock_gettime(" not in t1:
    t1 += "\nint clock_gettime(int clk, struct timespec *ts);\nint clock_gettime(int clk, struct timespec *ts) { return fd_wddm_clock_gettime(clk, ts); }\n"
f1.write_text(t1)

f2 = Path("src/gallium/frontends/d3d10umd/DxgiFns.cpp")
f2.write_text(f2.read_text().replace("(D3DKMT_HANDLE)handle.handle", "(D3DKMT_HANDLE)(uintptr_t)handle.handle"))
PATCH_PY

  cat > /tmp/cross-arm64-viogpu.ini << 'INI'
[binaries]
c = 'aarch64-w64-mingw32-clang'
cpp = 'aarch64-w64-mingw32-clang++'
ar = 'aarch64-w64-mingw32-ar'
strip = 'aarch64-w64-mingw32-strip'
windres = 'aarch64-w64-mingw32-windres'
pkg-config = 'pkg-config'

[host_machine]
system = 'windows'
cpu_family = 'aarch64'
cpu = 'aarch64'
endian = 'little'
INI

  meson setup build-arm64 --cross-file /tmp/cross-arm64-viogpu.ini \
    -Dbuildtype=release -Dplatforms=windows \
    -Dgallium-drivers=freedreno -Dvulkan-drivers= \
    -Dgallium-d3d10umd=true \
    -Dopengl=true -Dgles1=disabled -Dgles2=disabled -Degl=disabled \
    -Dglx=disabled -Dllvm=disabled -Dshared-glapi=enabled \
    -Dmicrosoft-clc=disabled -Dvideo-codecs= -Dzstd=disabled \
    -Dzlib=disabled -Dexpat=disabled -Dxmlconfig=disabled \
    -Dbuild-tests=false -Dshader-cache=disabled
fi

ninja -C build-arm64 -j6 src/freedreno/drm/libfreedreno_drm.a src/gallium/frontends/d3d10umd/libd3d10umd.a
(cd build-arm64 && CMD=$(ninja -t commands src/gallium/targets/d3d10umd/libgallium_d3d10.dll | tail -n 1) && eval "$CMD -Wl,--allow-multiple-definition")
mkdir -p /src/out/mesa_arm64
cp -v build-arm64/src/gallium/targets/d3d10umd/libgallium_d3d10.dll /src/out/mesa_arm64/d3d10umd.dll
ls -lh /src/out/mesa_arm64/d3d10umd.dll
