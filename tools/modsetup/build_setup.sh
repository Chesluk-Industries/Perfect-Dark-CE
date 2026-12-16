#!/bin/bash
# MOD: mods - builds a level setup source (written like src/setups/*.c) into a setup
# file for a mod's mods/<name>/ folder. Needs clang and ld.lld (LLVM), no N64 toolchain.
#
#   tools/modsetup/build_setup.sh <setup.c> <out.bin> [romid]
#
# romid defaults to ntsc-final. The output is the raw setup; the game zips it when
# the mod loads. Run it after building the game once (it uses the generated headers).

set -e

SRC="$1"
OUT="$2"
ROMID="${3:-ntsc-final}"

if [ -z "$SRC" ] || [ -z "$OUT" ]; then
	echo "usage: $0 <setup.c> <out.bin> [romid]"
	exit 1
fi

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"

case "$ROMID" in
	ntsc-final) VERSION=2; PAL=0 ;;
	pal-final)  VERSION=4; PAL=1 ;;
	jpn-final)  VERSION=5; PAL=0 ;;
	*) echo "unknown romid $ROMID"; exit 1 ;;
esac

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

# the port's headers expect a libc; a few empty ones are enough for setup data
mkdir -p "$TMP/shim"
for h in stdio.h stdlib.h string.h math.h stdarg.h; do
	printf '#pragma once\n#include <stddef.h>\n' > "$TMP/shim/$h"
done

# generated headers (animations.h, pads) from a normal build; GENDIR=<build dir> picks one
GEN=""
for d in "$GENDIR/src/generated/$ROMID" "$ROOT"/build*/src/generated/"$ROMID"; do
	[ -d "$d" ] && GEN="$d" && break
done

if [ -z "$GEN" ]; then
	echo "no generated headers found: build the game once, or set GENDIR to its build folder"
	exit 1
fi

# big-endian MIPS, 32-bit pointers: the layout the game's setup files have
clang --target=mips-linux-gnu -march=mips2 -mabi=32 -G0 -fno-pic -mno-abicalls \
	-ffreestanding -fno-common -O0 -Wno-shift-negative-value -nostdinc -isystem "$(clang -print-resource-dir)/include" \
	-idirafter "$TMP/shim" -D__i386__ -DVERSION=$VERSION -DPAL=$PAL -DMATCHING=0 -DAVOID_UB=1 -D_LANGUAGE_C=1 \
	-I"$ROOT/include" -I"$ROOT/include/PR" -I"$ROOT/src/include" -I"$GEN" \
	-I"$ROOT/src/lib/ultra/audio" -I"$ROOT/port/include" \
	-c "$SRC" -o "$TMP/setup.o"

# linked at address 0 so pointers become file offsets, as in the game's files
sed "s|__FILE__|$TMP/setup.o|" "$ROOT/ld/zero.ld" > "$TMP/zero.ld"
ld.lld -T "$TMP/zero.ld" "$TMP/setup.o" -o "$TMP/setup.elf" 2>/dev/null
llvm-objcopy -O binary "$TMP/setup.elf" "$OUT"

if ! llvm-nm -n "$TMP/setup.elf" | head -1 | grep -q " setup$"; then
	echo "warning: 'struct stagesetup setup' is not first in the file; define it before everything else"
fi

echo "built $OUT ($(stat -c %s "$OUT") bytes)"
