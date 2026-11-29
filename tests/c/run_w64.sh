#!/bin/bash
# Compile each test for Windows x64 (rcc -twin64) and run it under Wine.
# INT=-i32 compares against gcc / .expected.w64i32, default (-i16) against the DOS .expected files.
cd "$(dirname "$0")"
RCC=../../build/rcc
WINE=${WINE:-/usr/lib/wine/wine64}
export WINEDEBUG=-all WINEPREFIX=${WINEPREFIX:-/tmp/wineprefix}
pass=0; fail=0
INT=${INT:--i16}
export RETROC_BGI_NOWINDOW=1
tag=w64${INT#-}
for src in ${@:-t_*.c}; do
  base=${src%.c}
  [ -f "$base.skip.$tag" ] && { echo "skip $src"; continue; }
  srcs="$src"; [ -f "$base.srcs" ] && srcs="$src $(cat $base.srcs)"
  exe="$base.$tag.exe"
  if ! $RCC -q -w- -twin64 $INT $srcs -e"$exe" > "$base.cerr" 2>&1; then
    echo "FAIL(compile) $src"; head -5 "$base.cerr"; fail=$((fail+1)); continue
  fi
  args=""; [ -f "$base.args" ] && args=$(cat "$base.args")
  if [ -f "$base.in" ]; then timeout 120 $WINE "$exe" $args < "$base.in" > "$base.$tag.out" 2>&1
  else timeout 120 $WINE "$exe" $args < /dev/null > "$base.$tag.out" 2>&1; fi
  echo "exit=$?" >> "$base.$tag.out"
  exp=""
  if [ -f "$base.expected.$tag" ]; then exp="$base.expected.$tag"
  elif [ "$INT" = "-i16" ] && [ -f "$base.expected" ]; then exp="$base.expected"
  elif gcc -w -std=gnu89 -o "/tmp/$base.native" "$src" -lm 2>/dev/null; then
    if [ -f "$base.in" ]; then "/tmp/$base.native" $args < "$base.in" > "$base.ref" 2>&1; else "/tmp/$base.native" $args > "$base.ref" 2>&1; fi
    exp="$base.ref"
  elif [ -f "$base.expected" ]; then exp="$base.expected"
  else echo "FAIL(no reference) $src"; fail=$((fail+1)); continue
  fi
  if diff <(tr -d '\r' < "$base.$tag.out" | grep -v '^exit=') "$exp" > "$base.$tag.diff"; then pass=$((pass+1)); echo "ok   $src"
  else fail=$((fail+1)); echo "FAIL $src ($(grep '^exit=' $base.$tag.out))"; head -20 "$base.$tag.diff"; fi
done
echo "passed $pass, failed $fail"
