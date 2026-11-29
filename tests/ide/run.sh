#!/bin/sh
# Scripted tests for the RetroC IDE (rcide --script).  Usage: tests/ide/run.sh [path/to/rcide]
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
RCIDE=${1:-$ROOT/build/rcide}
T=$(mktemp -d)
pass=0; fail=0
check() {   # name, file, expected text
    if grep -qF -- "$3" "$2"; then pass=$((pass+1)); else fail=$((fail+1)); echo "FAIL $1: '$3' not in $2"; fi
}
setup() {
    rm -rf "$T/$1"; mkdir -p "$T/$1"; cd "$T/$1"
    printf 'dosrunner=python3 %s/tests/dosrun.py "%%p" %%a\n' "$ROOT" > rcide.cfg
}

# 1. menus and the editor screen
setup menus
cp "$ROOT/examples/hello.c" .
cat > s.txt <<'X'
shot a.scr
key Alt+F
shot b.scr
key Esc Esc
key Alt+H
key C
shot c.scr
key Alt+X
X
"$RCIDE" --script s.txt hello.c
check menus a.scr.txt "hello.c"
check menus a.scr.txt "F10 Menu"
check menus b.scr.txt "Save all"
check menus c.scr.txt "Help Contents"

# 2. typing, save as, compile and run a DOS program
setup edit
cat > s.txt <<'X'
typeln #include <stdio.h>
typeln int main(void)
typeln {
typeln     printf("typed %d\n", 6 * 7);
typeln return 0;
type }
key F2
typeln typed.c
key Ctrl+F9
shot a.scr
key Alt+X
X
"$RCIDE" --script s.txt
check edit typed.c 'printf("typed %d\n", 6 * 7);'
check edit typed.c '    return 0;'
check edit userscreen.txt "typed 42"

# 3. compile errors go to the message window and jump to the line
setup errors
printf '#include <stdio.h>\nint main(void)\n{\n    int x = 1\n    return x;\n}\n' > bad.c
cat > s.txt <<'X'
key Alt+F9
key Space
shot a.scr
key Enter
key End
type ;
key Alt+F9
shot b.scr
key Space
key F2
key Alt+X
X
"$RCIDE" --script s.txt bad.c
check errors a.scr.txt "Error bad.c 4: Declaration missing ;"
check errors a.scr.txt "Compiling bad.c:"
check errors b.scr.txt "Success: Press any key"
check errors bad.c "int x = 1;"

# 4. find and replace, undo
setup search
printf 'alpha beta alpha\ngamma alpha\n' > t.c
cat > s.txt <<'X'
key Ctrl+Q A
type alpha
key Tab
type omega
key Alt+E
key Alt+P
key Alt+A
shot a.scr
key Enter
key Alt+BS
shot b.scr
key Alt+Shift+BS
key Ctrl+K S
key Alt+X
X
"$RCIDE" --script s.txt t.c
check search a.scr.txt "omega beta omega"
check search a.scr.txt "3 occurrences replaced"
check search b.scr.txt "alpha beta alpha"
check search t.c "gamma omega"

# 5. projects
setup project
printf '#include <stdio.h>\nint twice(int);\nint main(void)\n{\n    printf("%%d\\n", twice(21));\n    return 0;\n}\n' > main.c
printf 'int twice(int x)\n{\n    return x * 2;\n}\n' > util.c
cat > s.txt <<'X'
key Alt+P
key O
typeln demo.prj
key Ins
typeln main.c
key Ins
typeln util.c
key Ctrl+F9
shot a.scr
key Alt+X
X
"$RCIDE" --script s.txt
check project demo.prj "file=util.c"
check project a.scr.txt "Project: demo.prj"
check project userscreen.txt "42"

# 6. block operations
setup blocks
printf 'one\ntwo\nthree\n' > b.c
cat > s.txt <<'X'
key Shift+Down
key Ctrl+K C
key Ctrl+Q C
key Ctrl+K V
key Ctrl+K S
key Alt+X
X
"$RCIDE" --script s.txt b.c
if python3 -c "import sys; sys.exit(open('b.c').read() != 'one\ntwo\nthree\none\n')"; then pass=$((pass+1)); else fail=$((fail+1)); echo "FAIL blocks: b.c is"; cat b.c; fi

# 7. an assembler program (.MODEL TINY: built as a .COM) and an assembler error
setup asm
cat > hi.asm <<'X'
        .model tiny
        .code
        org 100h
start:  mov dx, offset msg
        mov ah, 9
        int 21h
        ret
msg     db 'asm from the IDE', 13, 10, '$'
        end start
X
printf '        .model small\n        .code\n        mvo ax, bx\n        end\n' > bad.asm
cat > s.txt <<'X'
key Ctrl+F9
shot a.scr
key F3
type bad.asm
key Enter
key Alt+F9
key Space
shot b.scr
key Alt+X
X
"$RCIDE" --script s.txt hi.asm
check asm userscreen.txt "asm from the IDE"
check asm b.scr.txt "Illegal instruction: mvo"
[ -f hi.com ] && pass=$((pass+1)) || { fail=$((fail+1)); echo "FAIL asm: hi.com not built"; }

# 8. debugger (built-in DOS machine): step, trace into, watches, call stack, evaluate
setup debug
printf 'dosrunner=\n' > rcide.cfg
cat > dbg.c <<'X'
#include <stdio.h>
struct point { int x, y; char name[8]; };
int counter = 5;
long square(int v)
{
    long r = (long)v * v;
    return r;
}
int main(void)
{
    int i;
    double d = 1.5;
    struct point p;
    p.x = 3;
    p.y = 4;
    for (i = 0; i < 3; i++)
        counter += square(i);
    printf("%d %g\n", counter, d);
    return 0;
}
X
cat > s.txt <<'X'
key F8
key F8 F8 F8 F8 F8
key Ctrl+F7
typeln p.x * 10 + p.y
key Ctrl+F7
typeln d
key Ctrl+F7
typeln counter,x
shot a.scr
key F7 F7
shot b.scr
key Ctrl+F3
shot c.scr
key Esc
key Ctrl+F4
type v
key Enter
key Tab
type 10
key Alt+M
shot d.scr
key Esc
key Ctrl+F9
shot e.scr
key Enter
key Alt+F5
shot f.scr
key Esc
key Alt+X
X
"$RCIDE" --script s.txt dbg.c
check debug a.scr.txt "p.x * 10 + p.y: 34"
check debug a.scr.txt "d: 1.5"
check debug a.scr.txt "counter,x: 0x5"
check debug b.scr.txt " 6:1 "
check debug c.scr.txt "square(0)"
check debug c.scr.txt "main()"
check debug d.scr.txt "  10  "
check debug e.scr.txt "exit code 0"
check debug f.scr.txt "110 1.5"

# 9. breakpoints and a program that reads the keyboard
setup bp
printf 'dosrunner=\n' > rcide.cfg
cat > inp.c <<'X'
#include <stdio.h>
#include <conio.h>
int total;
void add(int v)
{
    total += v;
}
int main(void)
{
    int n, i;
    printf("How many? ");
    scanf("%d", &n);
    for (i = 1; i <= n; i++)
        add(i);
    cprintf("Total %d\r\n", total);
    getch();
    return total;
}
X
cat > s.txt <<'X'
key Down Down Down Down Down
key Ctrl+F8
key Ctrl+F9
typeln 4
key Ctrl+F7
typeln total
shot a.scr
key Ctrl+F9
shot b.scr
key Ctrl+F8
key Ctrl+F9
type x
shot c.scr
key Enter
key Alt+F5
shot d.scr
key Esc
key Alt+X
X
"$RCIDE" --script s.txt inp.c
check bp a.scr.txt "total: 0"
check bp b.scr.txt "total: 1"
check bp c.scr.txt "exit code 10"
check bp d.scr.txt "Total 10"

# 10. stepping through an assembler program
setup asmdebug
printf 'dosrunner=\n' > rcide.cfg
cp "$ROOT/tests/asm/t_tasm1.asm" .
cat > s.txt <<'X'
key F8 F8 F8 F8
key Ctrl+F7
typeln nums
key Ctrl+F7
typeln _AX
shot a.scr
key Alt+X
X
"$RCIDE" --script s.txt t_tasm1.asm
check asmdebug a.scr.txt "nums: {10, 15, 255, 100, 12}"
check asmdebug a.scr.txt "_AX: 10"

cd /
rm -rf "$T"
echo "IDE tests: $pass passed, $fail failed"
[ $fail -eq 0 ]
