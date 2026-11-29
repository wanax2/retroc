#!/bin/bash
# C++ tests: compile with rcc (DOS, or Windows with TARGET=w64), compare with g++ output or .expected
cd "$(dirname "$0")"
RCC=../../build/rcc
pass=0; fail=0
export WINEDEBUG=-all WINEPREFIX=${WINEPREFIX:-/tmp/wineprefix} RETROC_BGI_NOWINDOW=1
for src in ${@:-*.cpp}; do
  base=${src%.cpp}
  if [ "$TARGET" = "w64" ]; then exe=$base.w.exe; opts="-twin64 $INT"; else exe=$base.exe; opts="$MODEL"; fi
  [ -f $base.opts ] && opts="$opts $(cat $base.opts)"
  if ! $RCC -q -w- $opts $src -e$exe > $base.cerr 2>&1; then echo "FAIL(compile) $src"; head -5 $base.cerr; fail=$((fail+1)); continue; fi
  args=""; [ -f $base.args ] && args=$(cat $base.args)
  if [ "$TARGET" = "w64" ]; then timeout 120 /usr/lib/wine/wine64 $exe $args > $base.out 2>&1 < /dev/null
  else timeout 600 ${EMU:-python3 ../dosrun.py} $exe $args > $base.out 2>&1; fi
  if [ -f $base.expected ]; then exp=$base.expected
  else
    g++ -w -fpermissive -std=gnu++98 -I gcc_compat -o /tmp/$base.native $src 2>/tmp/$base.gccerr || { echo "FAIL(no reference) $src"; head -3 /tmp/$base.gccerr; fail=$((fail+1)); continue; }
    /tmp/$base.native $args > $base.ref 2>&1; exp=$base.ref
  fi
  if diff <(tr -d '\r' < $base.out) $exp > $base.diff; then pass=$((pass+1)); echo "ok   $src"
  else fail=$((fail+1)); echo "FAIL $src"; head -20 $base.diff; fi
done
echo "passed $pass, failed $fail"
