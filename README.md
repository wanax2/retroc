# RetroC — a Turbo C / Borland C++ compatible compiler

RetroC compiles old Turbo C source code into real 16-bit DOS `.EXE` files
(8086 + 8087, all six memory models, plus `.COM` files) that run in DOSBox or on real DOS,
or into native 64-bit Windows `.exe` files from the same source.
The compiler runs on modern Windows or Linux.

**Status**: the Turbo C 2.0 C dialect, all six DOS memory
models, a Borland-compatible `graphics.h`, a Windows x64 back end with the same
library, a C++ front end covering Turbo C++ 1.0 through Borland C++ 5
(classes, templates, exceptions, RTTI, namespaces) with the classic `iostream` library,
`rcide`, the blue Turbo C++ / Borland C++ 3.1 style IDE with an integrated debugger,
a TASM/MASM compatible assembler, and OMF `.OBJ`/`.LIB` support with a TLIB-style librarian.

> RetroC is an independent project. It is not affiliated with, endorsed by or
> derived from Borland, Inprise, CodeGear, Embarcadero or Microsoft. Turbo C,
> Turbo C++ and Borland C++ are trademarks of their owners and are used here
> only to describe compatibility. No Borland code, headers, libraries or help
> files are included.

## Quick start (Windows)

```
rcc hello.c            -> hello.exe (DOS program)
rcc shapes.cpp         -> shapes.exe (C++: .cpp/.cxx/.cc files, or -P for any file)
rcc -M prog.c util.c   -> prog.exe + prog.map, several modules linked
rcc -eGAME main.c      -> GAME.EXE
rcc prog.c fast.asm    -> C and assembler together
rcc tsr.asm            -> tsr.com (assembler program with ORG 100h)
rcc main.c gfx.lib     -> links the modules of an OMF library that the program needs
```

```
rcc -twin64 hello.c    -> hello.exe (64-bit Windows console program)
rcc -W game.c          -> game.exe (64-bit Windows GUI program, no console window)
```

Keep `include\` and `lib\` next to `bin\rcc.exe` (or set `RCC_HOME`). `rcide.exe` goes in the same folder.
Run the result in DOSBox: `mount c c:\mystuff`, `c:`, `hello`.

## The IDE

`rcide` (`rcide.exe` on Windows) is a text-mode IDE in the style of Turbo C++ 3.0 and
Borland C++ 3.1: the blue desktop, the menu bar and status line, overlapping windows,
dialogs with the familiar buttons and shadows, and the WordStar editor keys.

```
rcide                  -> empty desktop (or the files of the last session)
rcide hello.c util.c   -> opens the files
rcide game.prj         -> opens a project
```

Put `rcide.exe` next to `rcc.exe`. It runs in the Windows console (Windows Terminal or the
classic console) and in any xterm-compatible terminal on Linux, with mouse support in both.

* **Editor**: syntax highlighting, undo/redo, WordStar block commands (`Ctrl+K B/K/C/V/Y/I/U/R/W`),
  `Ctrl+Q` commands, Shift+arrow / mouse selection, Windows clipboard (`Shift+Del`, `Ctrl+Ins`,
  `Shift+Ins`), auto-indent, find/replace with regular expressions, place markers, matching
  braces, tabs kept as tabs, CR/LF and `^Z` preserved.
* **Compile**: `Alt+F9` compile, `F9` make, `Ctrl+F9` run. The progress box, the Message
  window (Enter jumps to the line, moving through messages tracks the source),
  `Alt+F7`/`Alt+F8` previous/next error.
* **Running**: Windows x64 programs run in the console; `Alt+F5` shows the user screen.
  DOS programs are started with DOSBox (`Options|Run` sets the command, `dosbox "%p"` by default),
  or in the built-in DOS machine when no launcher is set or breakpoints are set.
* **Debugger** (see below): `F7` trace into, `F8` step over, `F4` go to cursor, `Ctrl+F8`
  breakpoints, `Ctrl+F7` watches, `Ctrl+F4` evaluate/modify, `Alt+F4` inspect, `Ctrl+F3` call stack,
  `Ctrl+F2` program reset, Window|Watch and Window|Register.
* **Assembler files**: `.ASM` files open with assembler highlighting; `Alt+F9` assembles to `.OBJ`;
  projects may contain `.ASM`, `.OBJ` and `.LIB` files.
* **Options|Compiler**: target (DOS or Windows x64), memory model, `int` size, personality
  (Turbo C 1.0 … Borland C++ 5.02), defines; `Options|Directories`, `Options|Environment`.
  Settings are saved in `RCIDE.CFG`, open files in `RCIDE.DSK`.
* **Projects** (`.PRJ`): several source files built into one program.
* **Help**: `F1` contents, `Ctrl+F1` on a word shows the keyword topic or the library
  declaration from the headers, `Shift+F1` index.

## The integrated debugger

The IDE debugs at source level, like Turbo C++ / Borland C++:

* **DOS programs** run inside the IDE in a built-in 8086/80186 + 8087 machine with the DOS and
  BIOS services programs use (files, console, keyboard, memory blocks, interrupt vectors,
  the timer). The program's text screen appears while it runs and with `Alt+F5`; keystrokes
  go to the program. `Ctrl+Break` (`Ctrl+\` in a Linux terminal) stops it. Graphics modes run
  but their picture is not shown in the IDE.
* **Windows x64 programs** run as real processes under the Win32 debugging API (Windows only),
  in the console the IDE was started from.
* **C, C++ and assembler** sources: the execution bar follows the source lines; watches show
  locals, parameters, globals, structure members, array elements, pointers (`*p`, `p->x`,
  `a[i]`), registers (`_AX` … / `RAX` …) and C expressions, with `,x` `,d` `,c` `,s` `,n`
  format specifiers. Evaluate/Modify changes variables; Inspect lists structures and arrays;
  the call stack shows each function with its arguments.

Debug information comes from `rcc -v` (on by default in the IDE, Options|Debugger), which writes
`NAME.RDB` next to the program. The run-time library has no debug information and is stepped
over. `rcide --dosrun PROG.EXE [args]` runs a DOS program in the built-in machine from the
command line.

## The assembler

`.ASM` files are assembled by the built-in TASM/MASM compatible assembler (MASM mode; TASM's
IDEAL mode is not supported):

* Simplified segments (`.MODEL` tiny … huge with a language, `.CODE` `.DATA` `.DATA?` `.CONST`
  `.FARDATA` `.STACK` `.STARTUP` `.EXIT`, and TASM's `CODESEG` `DATASEG` `STARTUPCODE` …) and full
  `SEGMENT`/`ENDS`/`GROUP`/`ASSUME` with automatic segment overrides; `SEGMENT AT`.
* `PROC`/`ENDP` with `NEAR`/`FAR`, a language, `USES` and arguments; TASM's `ARG`, `LOCAL` and
  `USES`; `RET` generates the epilogue (and `RET n` for Pascal).
* Data: `DB DW DD DF DQ DT` (and `BYTE` … `REAL10`) with `DUP`, strings, reals, `?`;
  `STRUC`/`UNION`/`RECORD` with initialisers; `LABEL`, `THIS`, `ORG`, `EVEN`, `ALIGN`.
* Expressions with the MASM operators (`OFFSET SEG TYPE SIZE LENGTH SIZEOF LENGTHOF PTR SHORT
  HIGH LOW MASK WIDTH`, `SHL` `MOD` `EQ` …), `$`, structure fields, `seg:` overrides, forward
  references (several passes, jumps get the shortest form).
* Macros (`MACRO` with defaults/`REQ`/`VARARG`, `LOCAL`, `&` `%` `<>` `!`, `EXITM`), `REPT`,
  `IRP`/`FOR`, `IRPC`/`FORC`, `WHILE`, conditional assembly (`IF IFE IFDEF IFB IFIDN` …,
  `ELSEIF`, `.ERR…`), text macros (`EQU <…>`, `TEXTEQU`, `CATSTR`, `SUBSTR`, `INSTR`, `SIZESTR`),
  `INCLUDE`, `INCLUDELIB`, `COMMENT`, `%OUT`, `@@` local labels and `@@:`/`@F`/`@B`.
* 8086, 80186 and 80286 instructions, 8087/80287 with `ST(i)` forms (`.186` `.286` `.287` …);
  out-of-range conditional jumps are extended automatically (`JUMPS`).
* `PUBLIC`/`EXTRN`/`GLOBAL`/`COMM` with C/Pascal name decoration; `END start` gives the entry point.

A program written only in assembler takes its memory model from `.MODEL`; one that starts with
`ORG 100h` becomes a `.COM` file. `rcc -c file.asm` writes `file.obj`, `-l` writes a listing.
The encodings are checked byte for byte against JWasm.

## Object files and libraries

`rcc` links Intel/Microsoft OMF `.OBJ` files and `.LIB` libraries made by TASM, MASM, Turbo C and
Borland C++ (only the library modules a program needs are linked). The Turbo C helper routines
(`LXMUL@`, `LDIV@`, `SCOPY@` …) are in the run-time library, and floating point emulator fixups
(`FIDRQQ` …) turn into real 8087 instructions.

`rlib` manages libraries with TLIB's commands: `rlib mylib +one +two`, `-+one` (replace),
`-two` (remove), `*three` (extract), `, mylib.lst` (list), `@response` files, `/C`, `/P<n>`.

## Options

| Option | Meaning |
|---|---|
| `-e<name>` / `-o <name>` | output file name |
| `-I<dir>` | include directory (`;` separated, like TCC) |
| `-D<name>[=val]` / `-U<name>` | define / undefine macro |
| `-a` | word-align structures (default byte alignment, like TC) |
| `-w-` | suppress warnings |
| `-M` | write a link map (`.MAP`) |
| `-E` | preprocess only |
| `-c` | compile only: check the source, do not link (the IDE's Alt+F9); `.ASM` files are written as `.OBJ` |
| `-mt -ms -mm -mc -ml -mh` | memory model: tiny (builds a `.COM`), small (default), medium, compact, large, huge |
| `-V<ver>` | personality: `tc1 tc15 tc2 tcpp1 tcpp3 bc2 bc3 bc4 bc5` (sets `__TURBOC__`/`__BORLANDC__`) |
| `-twin64` (`-W64`, `-WC`) | build a 64-bit Windows console program |
| `-W` | build a 64-bit Windows GUI program (no console) |
| `-tdos` | build a DOS program (default) |
| `-P` | compile every file as C++ (default: `.cpp`, `.cxx`, `.cc` files are C++) |
| `-Vd` | old (Turbo C++ / BC 3.x) scoping of `for`-statement variables with `-Vbc4`/`-Vbc5` |
| `-i16` / `-i32` | size of `int` on Windows: 16 bits (default for the Turbo C personalities, behaves like the DOS compiler) or 32 bits (default for `-Vbc4`/`-Vbc5`) |
| `-v` | debug information for the IDE's debugger (`NAME.RDB`) |
| `-l` | assembler listing (`.LST`) for `.ASM` files |
| `-n<dir>` | directory for the `.OBJ` files written by `-c` |

## What is supported

Language (Turbo C 2.0 dialect):

* The full C89 language: K&R-style function definitions, implicit `int`,
  implicit function declarations, bit-fields, unions, enums, typedefs,
  struct passing and return by value, initialisers, `switch` (jump tables),
  `goto`, variadic functions, `setjmp`/`longjmp`.
* 16-bit data model: `int` = 16 bits, `long` = 32, `char` signed, near pointers 16 bits.
* Borland extensions: `near`, `far`, `huge`, `cdecl`, `pascal`, `interrupt` functions,
  pseudo-registers (`_AX`, `_AH`, `_DS`, `_FLAGS`, …), `geninterrupt()`/`__int__()`,
  `__emit__()`, `inportb`/`outportb`, two-character constants like `'AB'`.
* Inline assembly: `asm mov ax, x` and `asm { ... }` blocks, with access to locals and
  globals, labels, 8086 and 8087 instructions.
* `float`/`double`/`long double` on the 8087.

Memory models:

| Model | Code | Data | Notes |
|---|---|---|---|
| tiny `-mt` | near | near | `.COM` file, CS=DS=SS, 64K total |
| small `-ms` | near | near | default |
| medium `-mm` | far | near | one code segment per source file |
| compact `-mc` | near | far | separate stack segment, `malloc` uses the far heap |
| large `-ml` | far | far | |
| huge `-mh` | far | far | as large; `huge` pointers normalise across segments in every model |

`near`/`far`/`huge` pointers and `near`/`far` functions can be mixed in any model.
`_stklen` sets the stack size, as in Turbo C.

Graphics (`graphics.h`, Borland BGI): the drivers are built in, so no `.BGI` files are needed.
CGA (C0–C3, HI), MCGA, EGA (LO/HI, 2–4 pages), EGA64, EGAMONO and VGA (LO/MED/HI) work,
and `installuserdriver("SVGA256", ...)` gives a 320×200 256-colour mode. All drawing,
fill-pattern, flood-fill, polygon, arc/pie/sector, image (`getimage`/`putimage` with
COPY/XOR/OR/AND/NOT), palette, page and viewport functions are implemented, with the
8×8 default font and Borland `.CHR` stroked fonts (copy your own `TRIP.CHR`, `LITT.CHR`,
etc. into the directory given to `initgraph`).

Library (Turbo C compatible headers):
`stdio stdlib string mem ctype conio dos io fcntl alloc math time setjmp stdarg
assert errno limits float values bios dir process signal sys/stat graphics`, including
the far-heap functions (`farmalloc`, `farcoreleft`, …), the `_fstr*`/`_fmem*` far string functions,
`int86`/`int86x`/`intdos`, `getvect`/`setvect`, `MK_FP`/`FP_SEG`/`peek`/`poke`,
`farmalloc`, text-mode file I/O with CR/LF translation, and the classic
"Null pointer assignment" check at exit.

## C++

C++ source files are compiled with the Borland C++ 3.1 dialect unless another personality is
chosen with `-V`:

| Personality | Language level |
|---|---|
| `-Vtcpp1`, `-Vbc2` | C++ 2.0 (AT&T cfront 2.0 level): no templates |
| `-Vtcpp3`, `-Vbc3` (default) | adds templates |
| `-Vbc4` | adds exceptions (`try`/`catch`/`throw`), RTTI (`typeid`, `dynamic_cast`), new-style casts, loop-scoped `for` variables |
| `-Vbc5` | adds `bool`/`true`/`false`, namespaces and `using`, `mutable`, `explicit`, `typename` |

What works: classes with access sections, single, multiple and virtual inheritance, virtual
functions (pure virtual, virtual destructors), constructors with member initializer lists,
destructors run at the end of each scope (also on `return`, `break`, `continue` and while
unwinding an exception), copy constructors and assignment (generated memberwise when not
declared), conversion functions and converting constructors, references, function and operator
overloading (including `new`/`delete`, `[]`, `()`, `->`, `++`/`--` prefix and postfix), default
arguments, `inline`, `static` members, `const` member functions, `friend`, nested classes,
enums and typedefs, local classes, pointers to data members and member functions, temporaries
with destructors, global and static objects (constructed before `main`, destroyed at exit), arrays
of objects, `new T[n]`/`delete[]`, class and function templates (with default and non-type
arguments, member functions defined outside the class, static data members), `extern "C"`,
Borland-style name mangling, and `#pragma startup`/`#pragma exit` (also in C).

Library: `iostream.h` (`cin`, `cout`, `cerr`, `clog`, all the formatting flags and
manipulators, `get`/`getline`/`read`/`ignore`/`putback`...), `iomanip.h`, `fstream.h`
(`ifstream`, `ofstream`, `fstream`), `strstrea.h` (`istrstream`, `ostrstream`, `strstream`),
`complex.h`, `new.h` (`set_new_handler`), `typeinfo.h`, `except.h` (`xmsg`, `xalloc`,
`set_terminate`). `cout` shares its buffer with `stdout`, so `printf` and `cout` output stay in
order. Everything also works with `-twin64`.

Not supported yet: member templates, explicit template arguments in calls
(`f<int>(x)`), template specializations, exception specifications (accepted and ignored),
access checking (`private` members are accessible everywhere), the Borland container class
library (`classlib`), `bcd.h` and `constrea.h`.

## The Windows x64 target

`-twin64` compiles the same source into a native x86-64 Windows executable (PE32+, no
DLLs besides `KERNEL32`, `USER32` and `GDI32`). Programs keep their Turbo C semantics:

* `int` stays 16 bits by default (`-i32` for 32-bit `int`), `long` is 32 bits,
  `long long`/`__int64` are 64 bits, pointers are 64 bits. `near`, `far`, `huge`,
  `cdecl`, `pascal` are accepted and ignored. Structures are byte-packed by default as in TC
  (`-a`, `#pragma pack` and `#pragma option -a` work).
* Floating point uses SSE2 (`long double` is the same as `double`).
* `printf` supports `%lld`/`%I64d`, `%p` prints 16 hex digits.
* `conio.h` runs on the Windows console: colours, `window()`, `gotoxy`, `gettext`/`puttext`,
  `getch` with extended keys (0 followed by the BIOS scan code, including Shift/Ctrl/Alt
  F-keys), `kbhit`.
* `dos.h`/`dir.h`/`bios.h`: `findfirst`/`findnext`, `getdate`/`gettime`, `delay`, `sleep`,
  `biostime`, `bioskey`, `getcwd`/`chdir`/`mkdir`, `getdfree`, …. `int86`/`intdos` emulate the
  common BIOS video/keyboard services and DOS functions (character I/O, date/time, version).
  `inportb`/`outportb` are harmless no-ops.
* `graphics.h`: all drivers and modes draw into a framebuffer shown in a 640×480 window
  (keyboard input in that window goes to `getch`/`kbhit`/`bioskey`). The output is
  pixel-identical to the DOS version, palettes included (`setpalette`, `setrgbpalette`,
  CGA palettes, the standard VGA 256-colour palette), and the built-in 8×8 font is the PC ROM font.
  `RETROC_BGI_DUMP=file.bmp` saves the screen when `closegraph()` is called.

Not available on Windows: inline assembly, pseudo-registers (`_AX` …), `interrupt`
handlers (they compile but are never called), `MK_FP`/`peek`/`poke` and direct video
memory access.

## Not yet supported

* Hercules and IBM 8514 BGI drivers
* Huge model: static data still shares one 64K data group (as in the large model)
* TASM's IDEAL mode, 32-bit (`.386`) code, MASM 6 `INVOKE` / `.IF` and macro functions
* OMF `COMDAT` records (some Borland C++ 4.x/5.x objects)
* Showing graphics modes on the IDE's user screen while debugging DOS programs

## Building from source

```
cmake -S . -B build && cmake --build build      # Linux / MSVC / MinGW
```

## Tests

`tests/asm/run.sh` checks the assembler: instruction encodings against reference binaries
made with JWasm, programs in TASM and MASM syntax, C and assembler linked together in every
memory model, `.OBJ` round trips and libraries. `EMU="build/rcide --dosrun"` runs any of the
DOS test suites in the IDE's built-in machine instead of `tests/dosrun.py`.

`tests/ide/run.sh` drives the IDE with scripts (`rcide --script FILE`: keys, typing, mouse
clicks and screen dumps; `tests/ide/scr2png.py` renders a dump as a VGA-font PNG) and checks
editing, compiling, error navigation, find/replace, block commands, projects, running,
assembler files and the debugger (stepping, watches, breakpoints, evaluate/modify, keyboard input).

`tests/cpp/run.sh` compiles the C++ tests and compares them with g++ (or `.expected` files);
`MODEL=`, `TARGET=w64` and `INT=` select the memory model / target as for the C tests.
`tests/c/run_w64.sh` runs the suite as Windows x64 programs under Wine
(`INT=-i32 tests/c/run_w64.sh` for 32-bit `int`).
`tests/c/run_tests.sh` compiles every `t_*.c` with RetroC and runs it in
`tests/dosrun.py`, a small DOS environment built on an 8086 emulator with EGA/VGA/CGA
video emulation (`--shots DIR` saves screenshots). `MODEL=-ml tests/c/run_tests.sh`
runs the suite in another memory model. Output is
compared with GCC's output for portable programs, or with `.expected` files where
16-bit behaviour differs. The same executables were also checked under DOSBox.

## Building WWIV 4.x

`examples/wwiv` has a build script, an IDE project and notes for compiling the
WWIV 4.1x/4.2x BBS source with RetroC. The WWIV source is not included: get
it separately. WWIV's licence lets you compile it for your own system but not
distribute the compiled programs.

## License

MIT - see [LICENSE](LICENSE).

