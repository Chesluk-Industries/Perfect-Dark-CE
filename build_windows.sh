#!/usr/bin/env bash
# Build the Perfect Dark PC port (ntsc-final) and refresh ../../pd_pc_build
# (or the folder in PD_OUT_DIR). Run from the MSYS2 "MINGW64" shell for the
# 64-bit exe (pd.x86_64.exe), or the "MINGW32" one for the 32-bit exe
# (pd.i686.exe, in ../../pd_pc_build-32bit), not the plain "MSYS" one:
#   cd "<the port folder>"
#   ./build_windows.sh            # incremental build
#   ./build_windows.sh clean      # wipe the build folder first
#   PD_OUT_DIR=../out ./build_windows.sh   # put the exe somewhere else
# The 32-bit build needs MSYS2's i686 packages:
#   pacman -S mingw-w64-i686-toolchain mingw-w64-i686-cmake mingw-w64-i686-SDL2 mingw-w64-i686-zlib
set -e
cd "$(dirname "$0")"

case "$MSYSTEM" in
  MINGW64) ARCH=x86_64; MINGW=/mingw64; GCCDLL=libgcc_s_seh-1.dll; SUFFIX="" ;;
  MINGW32) ARCH=i686;   MINGW=/mingw32; GCCDLL=libgcc_s_dw2-1.dll; SUFFIX="-32bit" ;;
  *)
    echo "Please run this from the MSYS2 MINGW64 (64-bit) or MINGW32 (32-bit) shell (current: ${MSYSTEM:-unknown})."
    exit 1 ;;
esac

BUILD_DIR=build_win$SUFFIX
OUT_DIR="${PD_OUT_DIR:-../../pd_pc_build$SUFFIX}"

if [ "$1" = "clean" ]; then
  rm -rf "$BUILD_DIR"
fi

# MOD: vulkan renderer - glslang (its shader compiler), built once into deps/ (PD_NO_VULKAN=1: skipped,
# an OpenGL-only exe)
if [ "${PD_NO_VULKAN:-0}" != 1 ] && [ ! -f "deps/glslang-$ARCH/lib/libglslang.a" ]; then
  ./tools/build_glslang.sh || echo "(glslang could not be built: this exe is OpenGL only)"
fi

cmake -G"Unix Makefiles" -B "$BUILD_DIR" .
cmake --build "$BUILD_DIR" -j"$(nproc)" -- -O

mkdir -p "$OUT_DIR/data"
cp "$BUILD_DIR/pd.$ARCH.exe" "$OUT_DIR/"
cp "$MINGW"/bin/{SDL2.dll,zlib1.dll,libwinpthread-1.dll,$GCCDLL} "$OUT_DIR/"
if [ -d port/data ]; then
  cp -r port/data/. "$OUT_DIR/data/" # the game's extra data (data/sounds/: the ragdolls' sounds; data/fonts/: HD Text's font)
fi
# MOD: mods - the mods folder, with its README (the mods in it are the player's)
mkdir -p "$OUT_DIR/mods"
cp port/mods/README.txt "$OUT_DIR/mods/"
# MOD: voice packs - the XBLA voice lines (Carnivorous's "Perfect Dark XBLA MP3"), included
if [ -d port/mods/xbla_voices ]; then
  cp -r port/mods/xbla_voices "$OUT_DIR/mods/"
fi
# MOD: data folder mods - Clocktown's mod.ini (the map's own files are the player's)
if [ -d port/mods/PD_Clocktown ]; then
  cp -r port/mods/PD_Clocktown "$OUT_DIR/mods/"
fi

echo
echo "Done: $(cd "$OUT_DIR" && pwd)/pd.$ARCH.exe"
