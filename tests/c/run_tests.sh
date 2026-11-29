#!/bin/bash
# Compile each test with rcc, run under the DOS emulator, compare with .expected or gcc output
cd "$(dirname "$0")"
RCC=../../build/rcc
pass=0; fail=0
for src in ${@:-t_*.c}; do
  base=${src%.c}
  [ -f "$base.skip.dos" ] && { echo "skip $src"; continue; }
  srcs="$src"; [ -f "$base.srcs" ] && srcs="$src $(cat $base.srcs)"
  ext=exe; [ "$MODEL" = "-mt" ] && ext=com
  if ! $RCC -q -w- $MODEL $srcs -e"$base.$ext" > "$base.cerr" 2>&1; then
    echo "FAIL(compile) $src"; cat "$base.cerr" | head -5; fail=$((fail+1)); continue
  fi
  input=""
  [ -f "$base.in" ] && input="--stdin $base.in"
  args=""; [ -f "$base.args" ] && args=$(cat "$base.args"); dopts=""; [ -f "$base.dosrun" ] && dopts=$(cat "$base.dosrun"); timeout 600 ${EMU:-python3 ../dosrun.py} $dopts "$base.$ext" $args $input > "$base.out" 2>&1
  m=${MODEL#-}
  if [ -n "$m" ] && [ -f "$base.expected.$m" ]; then exp="$base.expected.$m"
  elif [ -f "$base.expected" ]; then exp="$base.expected"
  else
    gcc -w -std=gnu89 -o "/tmp/$base.native" "$src" -lm 2>/dev/null || { echo "FAIL(no reference) $src"; fail=$((fail+1)); continue; }
    if [ -f "$base.in" ]; then "/tmp/$base.native" < "$base.in" > "$base.ref" 2>&1; else "/tmp/$base.native" > "$base.ref" 2>&1; fi
    exp="$base.ref"
  fi
  if diff <(tr -d '\r' < "$base.out") "$exp" > "$base.diff"; then pass=$((pass+1)); echo "ok   $src"
  else fail=$((fail+1)); echo "FAIL $src"; head -20 "$base.diff"; fi
done
echo "passed $pass, failed $fail"
