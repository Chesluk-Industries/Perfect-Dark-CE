#!/usr/bin/env bash
# MOD: ci package - copies the MinGW DLLs an exe needs (and the ones they need)
# next to it, by reading its imports, so a renamed DLL (zlib1.dll is now
# libz-1.dll in MSYS2) is never missed. Windows' own DLLs are left out.
# Usage (MSYS2 MINGW64 or MINGW32 shell): tools/copy_dlls.sh <exe> <outdir>
set -e
BIN="${MINGW_PREFIX:?run this from the MSYS2 MINGW64 or MINGW32 shell}/bin"
OUT="$2"
todo=("$1")
declare -A seen
while [ ${#todo[@]} -gt 0 ]; do
  f="${todo[0]}"
  todo=("${todo[@]:1}")
  for dll in $(objdump -p "$f" | sed -n 's/^\s*DLL Name: //p' | tr -d '\r'); do
    key="${dll,,}"
    [ -n "${seen[$key]}" ] && continue
    seen[$key]=1
    if [ -f "$BIN/$dll" ]; then
      cp "$BIN/$dll" "$OUT/"
      echo "  $dll"
      todo+=("$BIN/$dll")
    fi
  done
done
