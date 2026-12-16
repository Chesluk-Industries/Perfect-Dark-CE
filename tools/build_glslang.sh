#!/usr/bin/env bash
# MOD: vulkan renderer - builds glslang (Khronos, the GLSL to SPIR-V compiler the Vulkan renderer
# uses at run time) as static libraries into deps/glslang-<arch>, where CMakeLists.txt finds it.
# Once per machine (and per architecture); needs git, cmake and a C++ compiler:
#   Windows: the MSYS2 MINGW64 shell (MINGW32 for the 32-bit build)
#   Linux:   any shell; macOS: Xcode's command line tools and cmake
#   ./tools/build_glslang.sh          # then build the game as usual
set -e
cd "$(dirname "$0")/.."

VERSION=15.0.0
case "$MSYSTEM" in
  MINGW64) ARCH=x86_64 ;;
  MINGW32) ARCH=i686 ;;
  *)
    case "$(uname -m)" in
      x86_64|amd64) ARCH=x86_64 ;;
      i386|i686) ARCH=i686 ;;
      arm64|aarch64) ARCH=arm64 ;;
      *) ARCH="$(uname -m)" ;;
    esac ;;
esac

PREFIX="$PWD/deps/glslang-$ARCH"
SRC="$PWD/deps/src/glslang-$VERSION"
BUILD="$PWD/deps/build/glslang-$ARCH"

if [ -f "$PREFIX/lib/libglslang.a" ]; then
  echo "glslang is already built: $PREFIX"
  exit 0
fi

mkdir -p deps/src
if [ ! -d "$SRC" ]; then
  if command -v git >/dev/null 2>&1; then
    git clone --depth 1 --branch "$VERSION" https://github.com/KhronosGroup/glslang.git "$SRC"
  else
    curl -L -o deps/src/glslang.tar.gz "https://github.com/KhronosGroup/glslang/archive/refs/tags/$VERSION.tar.gz"
    tar -xzf deps/src/glslang.tar.gz -C deps/src
    rm deps/src/glslang.tar.gz
  fi
fi

GEN=()
if [ -n "$MSYSTEM" ]; then
  GEN=(-G "Unix Makefiles")
fi
cmake "${GEN[@]}" -S "$SRC" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PREFIX" \
  -DBUILD_SHARED_LIBS=OFF -DENABLE_OPT=OFF -DENABLE_HLSL=OFF -DENABLE_GLSLANG_BINARIES=OFF \
  -DGLSLANG_TESTS=OFF -DGLSLANG_ENABLE_INSTALL=ON -DCMAKE_POSITION_INDEPENDENT_CODE=ON
cmake --build "$BUILD" -j"$(nproc 2>/dev/null || sysctl -n hw.ncpu)"
cmake --install "$BUILD"
echo
echo "Done: $PREFIX (the next build of the game has the Vulkan renderer)"
