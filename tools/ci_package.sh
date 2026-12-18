#!/usr/bin/env bash
# MOD: ci package - puts a build together the way make_release.sh's game folder
# is (the game, its data and mods folders, the guides), for the CI builds.
# Usage: tools/ci_package.sh <exe> <outdir> [symbols dir]
# Windows exes get their MinGW DLLs (tools/copy_dlls.sh) and run_with_log.bat; the others run_with_log.sh.
set -e
EXE="$1"
OUT="$2"
SYM="$3"
NAME="$(basename "$EXE")"

mkdir -p "$OUT/data" "$OUT/mods"
cp "$EXE" "$OUT/"
if [ -n "$SYM" ]; then
  mkdir -p "$SYM"
  cp "$EXE" "$SYM/"
fi

case "$NAME" in
  *.exe)
    strip --strip-debug "$OUT/$NAME" # the symbol table stays (antivirus heuristics)
    bash "$(dirname "$0")/copy_dlls.sh" "$OUT/$NAME" "$OUT"
    printf '@echo off\nrem Starts the game with logging: pd.log is written next to the exe\ncd /d "%%~dp0"\nstart "" %s --log %%*\n' "$NAME" > "$OUT/run_with_log.bat"
    ;;
  *)
    if [ "$(uname)" = Darwin ]; then strip -S "$OUT/$NAME"; else strip --strip-all "$OUT/$NAME"; fi
    cat > "$OUT/run_with_log.sh" <<SH
#!/bin/sh
# Starts the game with logging: pd.log is written next to the game.
# Run it with:  sh run_with_log.sh
cd "\$(dirname "\$0")" || exit 1
chmod +x ./$NAME 2>/dev/null
exec ./$NAME --log "\$@"
SH
    chmod +x "$OUT/run_with_log.sh"
    ;;
esac

# The game's extra data (sounds, fonts) and where the ROM goes
cp -r port/data/. "$OUT/data/"
cat > "$OUT/data/PUT_YOUR_ROM_HERE.txt" <<'TXT'
Put your own Perfect Dark ROM in this folder, named:

    pd.ntsc-final.z64

(NTSC 1.1 / "final", md5 e03b088b6ac9e0080440efed07c1e40f.)
The ROM is not included and can't be shared.
TXT

# The mods folder: its README, the XBLA voice lines and Clocktown's mod.ini
cp port/mods/README.txt "$OUT/mods/"
for d in xbla_voices PD_Clocktown; do
  if [ -d "port/mods/$d" ]; then
    cp -r "port/mods/$d" "$OUT/mods/"
  fi
done

cp PLAYER_GUIDE.txt CHANGELOG.txt "$OUT/"

# Windows line endings for the text files players open
case "$NAME" in
  *.exe)
    for f in "$OUT/run_with_log.bat" "$OUT/PLAYER_GUIDE.txt" "$OUT/CHANGELOG.txt" "$OUT/data/PUT_YOUR_ROM_HERE.txt" "$OUT/mods/README.txt"; do
      sed -i 's/\r*$/\r/' "$f"
    done
    ;;
esac
