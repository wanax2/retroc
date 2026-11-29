#!/bin/bash
# Assembler tests:
#   enc*.asm  - encodings compared byte for byte with reference binaries made by JWasm (MASM compatible)
#   t_*.asm   - programs run under the DOS emulator, output compared with .expected
#   m_*.c     - C + assembler programs, built in every memory model
cd "$(dirname "$0")"
RCC=../../build/rcc
RLIB=$(pwd)/../../build/rlib
T=${TMPDIR:-/tmp}/rcc_asmtest
mkdir -p $T
pass=0; fail=0
for src in enc*.asm; do
  b=${src%.asm}
  if $RCC -q $src -e$T/$b.com > $T/$b.err 2>&1 && cmp -s $T/$b.com ref/$b.bin; then pass=$((pass+1)); echo "ok   $src"
  else fail=$((fail+1)); echo "FAIL $src"; head -5 $T/$b.err; cmp -l $T/$b.com ref/$b.bin | head -5; fi
done
for src in t_*.asm; do
  b=${src%.asm}
  if ! $RCC -q $src -e$T/$b.exe > $T/$b.err 2>&1; then fail=$((fail+1)); echo "FAIL(assemble) $src"; head -5 $T/$b.err; continue; fi
  if ${EMU:-python3 ../dosrun.py} $T/$b.exe 2>&1 | tr -d '\r' | diff - $b.expected > $T/$b.diff; then pass=$((pass+1)); echo "ok   $src"
  else fail=$((fail+1)); echo "FAIL $src"; head -10 $T/$b.diff; fi
done
for src in m_*.c; do
  b=${src%.c}
  for m in t s m c l h; do
    case $m in t) mdl=tiny; ext=com;; s) mdl=small; ext=exe;; m) mdl=medium; ext=exe;; c) mdl=compact; ext=exe;; l) mdl=large; ext=exe;; h) mdl=huge; ext=exe;; esac
    if ! $RCC -q -m$m -DMDL=$mdl $src $b.asm -e$T/$b$m.$ext > $T/$b.err 2>&1; then fail=$((fail+1)); echo "FAIL(build -m$m) $src"; head -5 $T/$b.err; continue; fi
    if ${EMU:-python3 ../dosrun.py} $T/$b$m.$ext 2>&1 | tr -d '\r' | diff - $b.expected > $T/$b.diff; then pass=$((pass+1)); echo "ok   $src -m$m"
    else fail=$((fail+1)); echo "FAIL $src -m$m"; head -10 $T/$b.diff; fi
  done
done
# OMF: our .OBJ output read back, and a library where only the needed module is linked
if $RCC -q -c -n$T t_tasm1.asm > $T/obj.err 2>&1 && $RCC -q $T/t_tasm1.obj -e$T/objrt.exe >> $T/obj.err 2>&1 &&
   ${EMU:-python3 ../dosrun.py} $T/objrt.exe | tr -d '\r' | diff -q - t_tasm1.expected > /dev/null; then pass=$((pass+1)); echo "ok   OBJ round trip"
else fail=$((fail+1)); echo "FAIL OBJ round trip"; head -5 $T/obj.err; fi
rm -f $T/t.lib
if $RCC -q -c -n$T l_lib1.asm > $T/lib.err 2>&1 && $RCC -q -c -n$T l_lib2.asm >> $T/lib.err 2>&1 &&
   (cd $T && $RLIB t.lib +l_lib1 +l_lib2) >> $T/lib.err 2>&1 &&
   $RCC -q -M l_main.c $T/t.lib -e$T/libt.exe >> $T/lib.err 2>&1 &&
   [ "$(${EMU:-python3 ../dosrun.py} $T/libt.exe | tr -d '\r')" = "libsum 42" ] && grep -q _libsum $T/libt.map && ! grep -q _libmax $T/libt.map
then pass=$((pass+1)); echo "ok   library"
else fail=$((fail+1)); echo "FAIL library"; head -5 $T/lib.err; fi
echo "passed $pass, failed $fail"
