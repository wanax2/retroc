// helptext.cpp - online help topics.  {text:topic} or {topic} marks a link;
// a line "EXAMPLE:" starts example code that Edit|Copy example copies.
#include "ide.h"

namespace ide {

static const std::map<std::string, std::string>& rawTopics() {
    static const std::map<std::string, std::string> t = {
{"Contents", R"(
 RetroC IDE Help Contents
 ════════════════════════

   {Help on help}                 {Keyboard}
   {Editor commands}              {Block commands}
   {Menus:File menu}                        {Compiler options}
   {Personalities}                {Memory models}
   {Running programs}             {Projects}
   {Debugging}                    {Watches}
   {Assembler}                    {Object files}
   {Message window}               {Search}
   {Environment}                  {About RetroC:About}

 Language
   {C keywords:Keywords}                   {Borland extensions}
   {C++ support}                  {Index}

 Press Tab to move between highlighted topics and Enter to
 select one.  Ctrl+F1 on a word in the editor looks up the
 word: a keyword, or a library function in the headers.
)"},
{"Help on help", R"(
 Help on help
 ════════════

 Help topics contain highlighted keywords that lead to other
 topics.  To select one:

   Tab / Shift+Tab   move to the next / previous keyword
   letter            move to the next keyword starting with it
   Enter             show the selected topic
   mouse click       show the clicked topic

 Other help keys:

   F1                Help contents (in a Help window: this topic)
   Shift+F1          Help index
   Ctrl+F1           Topic search: help on the word at the cursor
   Alt+F1            Previous topic
   Esc               Close the Help window

 Edit|Copy example copies the example code of a topic to the
 Clipboard, ready to paste with Shift+Ins.

 See also {Contents}
)"},
{"Keyboard", R"(
 Keyboard reference
 ══════════════════

 General
   F1        Help                 F2        Save file
   F3        Open file            F5        Zoom window
   F6        Next window          Shift+F6  Previous window
   F9        Make                 Alt+F9    Compile file
   Ctrl+F9   Run                  F10       Menu bar
   Alt+F3    Close window         Alt+F5    User screen
   Alt+F7    Previous error       Alt+F8    Next error
   F7        Trace into           F8        Step over
   F4        Go to cursor         Ctrl+F2   Program reset
   Ctrl+F8   Breakpoint           Ctrl+F7   Add watch
   Ctrl+F4   Evaluate/modify      Ctrl+F3   Call stack
   Alt+F4    Inspect
   Alt+0     Window list          Alt+n     Go to window n
   Alt+X     Exit                 Ctrl+F5   Size/move window
   Alt+F10   Local menu           Alt+letter  Open a menu

 Clipboard
   Shift+Del Cut                  Ctrl+Ins  Copy
   Shift+Ins Paste                Ctrl+Del  Clear
   Alt+BkSp  Undo                 Shift+Alt+BkSp  Redo

 See {Editor commands} and {Block commands}.
)"},
{"Editor commands", R"(
 Editor commands
 ═══════════════

 The editor accepts both the WordStar keys of the classic
 Borland editors and the usual PC keys.

 Cursor movement
   Arrows / Ctrl+S D E X    character left/right, line up/down
   Ctrl+Left / Ctrl+A       word left
   Ctrl+Right / Ctrl+F      word right
   Home / Ctrl+Q S          start of line (again: indentation)
   End / Ctrl+Q D           end of line
   PgUp PgDn / Ctrl+R C     page up / down
   Ctrl+W / Ctrl+Z          scroll up / down
   Ctrl+Home / Ctrl+Q E     top of window
   Ctrl+End / Ctrl+Q X      bottom of window
   Ctrl+PgUp / Ctrl+Q R     beginning of file
   Ctrl+PgDn / Ctrl+Q C     end of file
   Ctrl+Q [  Ctrl+Q ]       matching brace
   Ctrl+K 0-9 / Ctrl+Q 0-9  set / go to place marker

 Insert and delete
   Ins / Ctrl+V             insert / overwrite mode
   Del / Ctrl+G             delete character
   Backspace / Ctrl+H       delete character left
   Ctrl+Y                   delete line
   Ctrl+Q Y                 delete to end of line
   Ctrl+T                   delete word
   Ctrl+N                   insert line
   Ctrl+P                   insert control character

 Search
   Ctrl+Q F                 find
   Ctrl+Q A                 find and replace
   Ctrl+L                   search again

 Files
   Ctrl+K S / F2            save
   Ctrl+K R                 read a file into the text
   Ctrl+K W                 write the block to a file

 See also {Block commands}, {Search}
)"},
{"Block commands", R"(
 Block commands
 ══════════════

 Mark a block with Shift+arrow keys, by dragging the mouse, or
 with Ctrl+K B (begin) and Ctrl+K K (end).

   Ctrl+K B   mark block begin      Ctrl+K K   mark block end
   Ctrl+K T   mark word             Ctrl+K L   mark line
   Ctrl+K C   copy block            Ctrl+K V   move block
   Ctrl+K Y   delete block          Ctrl+K H   hide/show block
   Ctrl+K I   indent block          Ctrl+K U   unindent block
   Ctrl+K R   read block from file  Ctrl+K W   write block to file
   Ctrl+Q B   go to block begin     Ctrl+Q K   go to block end

 With "Persistent blocks" off (Options|Environment|Editor),
 typing replaces the block and Del deletes it.

 Shift+Del, Ctrl+Ins, Shift+Ins and Ctrl+Del cut, copy, paste
 and clear using the Clipboard (shared with Windows).
)"},
{"File menu", R"(
 File menu
 ═════════

   New            open an empty edit window (NONAMEnn.CPP)
   Open (F3)      open a file; Replace loads it into the
                  current window instead of a new one
   Save (F2)      save the active window
   Save as        save under a new name
   Save all       save every modified file
   Change dir     change the current directory
   DOS shell      run the command interpreter; type EXIT to
                  come back
   Exit (Alt+X)   leave the IDE

 The last files opened are listed at the bottom of the menu.

 Other menus: {Edit menu}  {Search menu:Search}  {Run menu:Running programs}
 {Compile menu}  {Project menu:Projects}  {Options menu:Compiler options}
 {Window menu}
)"},
{"Edit menu", R"(
 Edit menu
 ═════════

   Undo / Redo    undo or redo editing operations
   Cut / Copy / Paste / Clear   Clipboard operations
   Select all     mark the whole file as a block
   Copy example   copy the example of the current help topic
   Show clipboard view the Clipboard contents

 See {Block commands}
)"},
{"Compile menu", R"(
 Compile menu
 ════════════

   Compile (Alt+F9)  compile the file in the active editor and
                     report errors; no program is written
   Make (F9)         build the program if a source file (or a
                     header it includes with "...") is newer
                     than the program
   Link / Build all  rebuild the program unconditionally
   Information       statistics of the last compile
   Remove messages   clear the {Message window}

 Without a project the program is built from the file in the
 topmost edit window.  With a {project:Projects}, all files of
 the project are compiled and linked together.

 Modified editor files are saved before compiling.

 The target, memory model and personality are set in
 {Options|Compiler:Compiler options}.
)"},
{"Window menu", R"(
 Window menu
 ═══════════

   Size/Move (Ctrl+F5)  move with the arrows, size with
                        Shift+arrows, Enter when done
   Zoom (F5)            enlarge / restore the window
   Tile / Cascade       arrange the windows
   Next (F6) / Previous (Shift+F6)
   Close (Alt+F3) / Close all
   Message / Project    open these windows
   User screen (Alt+F5) show the output of the last program
   List all (Alt+0)     choose a window from a list

 Windows can also be moved by dragging the title bar, sized by
 dragging the lower right corner, zoomed with the [] icon
 or by double-clicking the title, and closed with [■].
)"},
{"Compiler options", R"(
 Compiler options
 ════════════════

 Options|Compiler

   Target        DOS (16-bit .EXE / .COM) or Windows x64
                 console program
   Model         {memory model:Memory models} for DOS programs
   Int           size of int for Windows programs: the default
                 is 16 bits for Turbo C personalities and 32
                 bits for Borland C++ 4.x and 5.x
   Always C++    compile .C files as C++ too (-P)
   Word align    align structure members (-a)
   Warnings      show warnings (-w / -w-)
   Old for scope variables declared in a for statement stay
                 visible after the loop (-Vd)
   Personality   which compiler to emulate; see {Personalities}
   Defines       macros, separated by ;  e.g.  DEBUG;MAX=10

 Options|Linker:  map file (-M), Windows GUI subsystem (-W)
 Options|Directories: include directories (-I) and the output
 directory for programs.

 Options|Save writes everything to the configuration file
 RCIDE.CFG (and to the project file when a project is open).
)"},
{"Personalities", R"(
 Compiler personalities
 ══════════════════════

 RetroC imitates the language level of each Borland compiler:

   Turbo C 1.0, 1.5, 2.0    K&R and early ANSI C
   Turbo C++ 1.0            C++ 2.0: classes, no templates
   Turbo C++ 3.0            templates
   Borland C++ 2.0          C++ 2.0
   Borland C++ 3.1          templates (default for .CPP files)
   Borland C++ 4.5          exceptions, RTTI, new-style casts,
                            new for-scope rules
   Borland C++ 5.02         bool, namespaces, mutable, explicit,
                            typename

 "Automatic" compiles .C files as C and .CPP files with the
 Borland C++ 3.1 rules.  __TURBOC__ and __BORLANDC__ have the
 values of the chosen compiler.
)"},
{"Memory models", R"(
 Memory models (DOS)
 ═══════════════════

   Model     Code   Data   Pointers   Output
   Tiny      near   near   16-bit     .COM, code+data < 64K
   Small     near   near   16-bit     .EXE
   Medium    far    near   code far   .EXE
   Compact   near   far    data far   .EXE
   Large     far    far    32-bit     .EXE
   Huge      far    far    huge data  .EXE

 The far, near and huge keywords override the default pointer
 size of the model.  Windows programs use the flat model.
)"},
{"Running programs", R"(
 Running programs
 ════════════════

 Run|Run (Ctrl+F9) makes the program if necessary and starts it.

 Windows x64 programs run in the console the IDE was started
 from.  When the program ends you return to the IDE; press
 Alt+F5 (Window|User screen) to see its output again.

 DOS programs need a DOS emulator.  Options|Run sets the command
 used to start them; the default is

      dosbox "%p"

 %p is replaced by the program path, %a by the arguments
 (Run|Arguments), %d by the program directory and %n by the
 file name.  Under Linux, Windows programs are started with
 wine by default.

 With breakpoints set, Run starts the program in the integrated
 {debugger:Debugging} instead and stops at the first breakpoint.
 A DOS program also runs in the built-in DOS machine when no DOS
 launcher is set in Options|Run.
)"},
{"Debugging", R"(
 The integrated debugger
 ═══════════════════════

 The debugger runs your program a line at a time, stops it at
 breakpoints and shows or changes its variables.  It works on
 C, C++ and assembler sources.

   F7          Trace into: run one line, entering function calls
   F8          Step over: run one line, calls run at full speed
   F4          Go to cursor: run to the line with the cursor
   Ctrl+F9     Run: continue to the next {breakpoint:Breakpoints}
   Ctrl+F2     Program reset: end the debugging session
   Ctrl+F8     Toggle a breakpoint on the cursor line
   Ctrl+F7     Add a {watch:Watches}
   Ctrl+F4     {Evaluate and modify:Evaluate}
   Alt+F4      {Inspect} a variable
   Ctrl+F3     {Call stack}
   Alt+F5      User screen (the program's output)
   Ctrl+Break  Stop a running program (Ctrl+\ in a Linux terminal)

 The first F7 or F8 makes the program and stops on the first line
 of main (or the first line of an assembler program).  The
 execution bar marks the line that runs next.

 DOS programs run inside the IDE in a built-in 8086/8087 machine
 with DOS and BIOS services; their screen is shown while they run
 and with Alt+F5.  Windows x64 programs run as real processes
 under the Windows debugging API (on Windows only).

 Source debugging needs debug information: Options|Debugger turns
 it on (the default).  The compiler then writes NAME.RDB next to
 the program.  Code without debug information - the run-time
 library - is always stepped over.

 If you change a source file while debugging, the debugger offers
 to rebuild the program.  See also Window|{Watch:Watches} and
 Window|Register.
)"},
{"Breakpoints", R"(
 Breakpoints
 ═══════════

 Ctrl+F8 sets a breakpoint on the cursor line (shown in red) or
 removes it.  A breakpoint on a line without code applies to the
 next line that has code.

 Debug|Breakpoints lists every breakpoint:

   Delete      remove the selected breakpoint
   View        show its line in the editor
   Clear all   remove all breakpoints

 Breakpoints follow their lines while you edit and are kept when
 a file is closed.

 See also {Debugging}
)"},
{"Watches", R"(
 Watches
 ═══════

 The Watch window shows expressions and their current values
 whenever the program stops.  Ctrl+F7 adds a watch (the word at
 the cursor is suggested).  In the Watch window:

   Ins     add a watch          Del     delete the watch
   Enter   edit the watch

 Expressions use C syntax: variables (locals of the function the
 program stopped in, then globals), constants, + - * / % << >>
 & | ^ ~ ! && || comparisons, * & [] . -> sizeof and casts such
 as (char *)p.  Registers are _AX, _BX ... _FLAGS for DOS programs
 and RAX ... RIP for Windows programs.

 Format specifiers after a comma:

   x   hexadecimal      d   decimal      c   character
   s   string           n   n elements of an array or pointer

 for example  buffer,20  or  flags,x.

 See also {Evaluate}, {Inspect}, {Debugging}
)"},
{"Evaluate", R"(
 Evaluate and Modify
 ═══════════════════

 Debug|Evaluate/modify (Ctrl+F4) evaluates an expression once.
 Type the expression and press Enter (Evaluate).  To change a
 variable, type its new value in New value and choose Modify.
 Only simple values (numbers, characters, pointers) can be
 changed.

 See also {Watches}
)"},
{"Inspect", R"(
 Inspect
 ═══════

 Debug|Inspect (Alt+F4) opens a list of the fields of a structure
 or the elements of an array, with their values.  Inspect item
 (or Enter) inspects the selected field in turn.
)"},
{"Call stack", R"(
 Call stack
 ══════════

 Debug|Call stack (Ctrl+F3) lists the functions that are active,
 the current one first, with the values of their parameters:

      square(2)
      main()

 Go to moves the editor cursor to the line where the selected
 function is executing.
)"},
{"Assembler", R"(
 The assembler
 ═════════════

 Files ending in .ASM are assembled by the built-in assembler,
 which reads TASM / MASM syntax (MASM mode, not IDEAL):

   .MODEL TINY..HUGE [, C | PASCAL]   .CODE .DATA .DATA? .CONST
   .FARDATA .STACK .STARTUP .EXIT     SEGMENT / ENDS / GROUP
   ASSUME   PROC / ENDP (NEAR FAR, USES, arguments)   ARG LOCAL
   DB DW DD DQ DT DUP   STRUC / UNION   RECORD   LABEL   ORG
   EQU = TEXTEQU   MACRO / LOCAL / ENDM   REPT IRP IRPC WHILE
   IF IFE IFDEF IFNDEF IFB IFNB IFIDN IFDIF ELSE ENDIF
   PUBLIC EXTRN GLOBAL COMM   INCLUDE   LOCALS (@@ labels)
   8086/80186/80286 and 8087/80287 instructions (.186 .286 .287)

 A program written only in assembler takes its memory model from
 .MODEL; one that starts with ORG 100h becomes a .COM file.
 Assembler modules can be linked with C: give C functions the C
 language (.MODEL SMALL, C) or an underscore (_name).

 Alt+F9 on an .ASM file writes an .OBJ file.  The compiler option
 -l writes a listing (.LST).  See also {Object files}
)"},
{"Object files", R"(
 Object files and libraries
 ══════════════════════════

 Projects (and the rcc command line) accept .OBJ object files and
 .LIB libraries in the Intel/Microsoft OMF format made by TASM,
 MASM, Turbo C and Borland C++, as well as those RetroC writes.
 From a library, only the modules a program needs are linked.

 RLIB builds libraries with the commands of TLIB:

     rlib mylib +one +two          add ONE.OBJ and TWO.OBJ
     rlib mylib -+one              replace ONE
     rlib mylib -two *three        remove TWO, extract THREE
     rlib mylib , mylib.lst        list the modules and publics

 Floating point emulator fixups (FIDRQQ...) in Microsoft and
 Borland object files are resolved to real 8087 instructions.
)"},
{"Projects", R"(
 Projects
 ════════

 A project builds one program from several source files.

   Project|Open project    load or create a .PRJ file
   Project|Add item        add a file (Ins in the Project window)
   Project|Delete item     remove a file (Del)
   Project|Close project

 When a project is open, Make, Build and Run work on all the
 files of the project.  The program is named after the project
 (HELLO.PRJ builds HELLO.EXE).  Compiler options are saved in
 the project file.

 The Project window lists the files; Enter opens one.
)"},
{"Message window", R"(
 Message window
 ══════════════

 Errors and warnings from the compiler appear in the Message
 window.  Moving through the messages highlights the source
 line in the editor (the file is opened if necessary).

   Enter / double click   edit the source line
   Space                  show the source line
   Del                    remove the message
   Alt+F7 / Alt+F8        previous / next message, from anywhere

 RetroC stops at the first error in a file, so fix it and
 compile again (Alt+F9).
)"},
{"Search", R"(
 Search
 ══════

 Search|Find (Ctrl+Q F) and Search|Replace (Ctrl+Q A):

   Case sensitive       match upper/lower case exactly
   Whole words only     the text must not be part of a word
   Regular expression   ECMAScript regular expression syntax;
                        in Replace, $1 .. $9 insert groups
   Direction            forward or backward from the cursor
   Scope                whole file or the marked block
   Origin               from the cursor or the entire scope
   Prompt on replace    confirm each replacement

 Change all replaces every occurrence.  Search again (Ctrl+L)
 repeats the last Find or Replace.
)"},
{"Environment", R"(
 Environment options
 ═══════════════════

 Options|Environment|Preferences

   Auto save editor files   save modified files before compiling
                            (otherwise you are asked)
   Auto save desktop        remember the open files in RCIDE.DSK
                            in the current directory
   Auto save environment    save the options on exit

 Options|Environment|Editor: insert mode, autoindent, tab
 character, persistent blocks, syntax highlighting, backup
 files (.BAK) and the tab size.
)"},
{"File dialog", R"(
 Open a File
 ═══════════

 Type a file name, or a wildcard such as *.C to change the file
 list.  Directories end with a backslash; choose one (or ..) to
 change directory.  The history list (Down arrow, or click the
 arrow) holds names typed before.

   Open      open the file in a new edit window
   Replace   load it into the current edit window

 A name that does not exist yet opens an empty window that is
 saved under that name.
)"},
{"About", R"(
 About RetroC
 ════════════

 RetroC is a compiler for the C and C++ dialects of Turbo C
 1.0 through Borland C++ 5.02.  It produces 16-bit DOS programs
 (all six memory models, 8087 floating point, inline assembly,
 conio, graphics.h/BGI, dos.h) and Windows x64 console programs
 from the same source.

 The IDE recreates the look and keys of the Borland IDEs of the
 early 1990s.  Turbo C, Turbo C++ and Borland C++ are trademarks
 of their respective owners; RetroC is not affiliated with them.

 See {Contents}
)"},
{"Keywords", R"(
 C and C++ keywords
 ══════════════════

   {asm}        auto       break      case       {catch:try}      char
   {class}      const      continue   default    delete     {do:while}
   double     else       enum       extern     {far}        float
   {for}        friend     goto       {huge:far}       {if}         inline
   int        {interrupt}  long       {near:far}       new        operator
   private    protected  public     register   return     short
   signed     {sizeof}     static     {struct}     {switch}     {template}
   this       {throw:try}      {try}        {typedef}    union      unsigned
   virtual    void       volatile   {while}

 Borland extensions: {Borland extensions}
)"},
{"Borland extensions", R"(
 Borland extensions
 ══════════════════

   near far huge         pointer sizes (DOS); see {far}
   cdecl pascal          calling conventions
   interrupt             interrupt handler functions
   asm                   inline 8086 assembly; see {asm}
   _AX _BX ... _FLAGS    pseudo-registers (DOS)
   _cs _ds _es _ss _seg  segment qualifiers
   #pragma startup/exit  functions run before/after main
   #pragma inline, warn, option, argsused

 Predefined macros: __TURBOC__, __BORLANDC__, __MSDOS__,
 __TINY__ .. __HUGE__, __cplusplus, __WIN64__ (Windows target).
)"},
{"C++ support", R"(
 C++ support
 ═══════════

 Classes, single/multiple/virtual inheritance, virtual
 functions, operator overloading, references, default
 arguments, new/delete, static members, member pointers.

 Turbo C++ 3.0 / Borland C++ 3.1: templates (class and
 function templates).  Borland C++ 4.5: exceptions (try,
 catch, throw), RTTI (typeid, dynamic_cast), new-style casts.
 Borland C++ 5.02: bool, namespaces, mutable, explicit.

 Libraries: iostream.h, fstream.h, strstrea.h, iomanip.h,
 complex.h, new.h, except.h, typeinfo.h.
)"},
{"if", R"(
 if statement
 ════════════

   if ( expression ) statement1
   if ( expression ) statement1 else statement2

 statement1 runs when the expression is non-zero.

 See also {switch}, {while}, {for}
EXAMPLE:
   if (count > 0)
       printf("%d items\n", count);
   else
       printf("empty\n");
)"},
{"while", R"(
 while / do-while
 ════════════════

   while ( expression ) statement
   do statement while ( expression );

 The statement repeats while the expression is non-zero.  A
 do-while loop always runs at least once.

 See also {for}, {if}
EXAMPLE:
   int c;
   while ((c = getchar()) != EOF)
       putchar(c);
)"},
{"for", R"(
 for statement
 ═════════════

   for ( init ; condition ; increment ) statement

 With Borland C++ 4.5 and later, a variable declared in init is
 local to the loop (Options|Compiler "Old for scope" or -Vd
 restores the older rule).

 See also {while}
EXAMPLE:
   int i;
   for (i = 0; i < 10; i++)
       printf("%d\n", i * i);
)"},
{"switch", R"(
 switch statement
 ════════════════

   switch ( expression ) {
       case constant: statements
       default: statements
   }

 Control jumps to the matching case; break leaves the switch.
EXAMPLE:
   switch (ch) {
   case 'y': case 'Y': return 1;
   case 'n': case 'N': return 0;
   default:  return -1;
   }
)"},
{"sizeof", R"(
 sizeof operator
 ═══════════════

   sizeof expression
   sizeof ( type-name )

 The size in bytes.  int is 2 bytes for DOS (and for Windows
 with 16-bit ints), pointers are 2 or 4 bytes for DOS
 depending on the memory model and 8 bytes for Windows.
)"},
{"struct", R"(
 struct
 ══════

   struct tag { member declarations } variables;

 Members are byte aligned unless word alignment (-a) is on.
 In C++ a struct is a class whose members are public by
 default.  See {class}
EXAMPLE:
   struct point { int x, y; };
   struct point p = { 10, 20 };
)"},
{"class", R"(
 class
 ═════

   class name : public base { members };

 Members are private by default.  See {C++ support}
EXAMPLE:
   class Counter {
       int n;
   public:
       Counter() : n(0) {}
       void inc() { n++; }
       int value() const { return n; }
   };
)"},
{"typedef", R"(
 typedef
 ═══════

   typedef type-declaration;

 Declares a new name for a type.
EXAMPLE:
   typedef unsigned char BYTE;
   typedef struct { int x, y; } POINT;
)"},
{"template", R"(
 template
 ════════

 Available with Turbo C++ 3.0, Borland C++ 3.1 and later.

   template <class T> class Stack { ... };
   template <class T> T max(T a, T b) { ... }
EXAMPLE:
   template <class T> T maxof(T a, T b)
   {
       return a > b ? a : b;
   }
)"},
{"try", R"(
 try, catch, throw
 ═════════════════

 Exceptions: Borland C++ 4.5 and later (Options|Compiler,
 Personality).

   try { statements } catch (type name) { handler }
   throw expression;
EXAMPLE:
   try {
       if (n < 0) throw "negative";
   } catch (const char *msg) {
       cout << "error: " << msg << endl;
   }
)"},
{"far", R"(
 far, near, huge
 ═══════════════

 Pointer modifiers for DOS programs:

   near   16-bit offset in the default segment
   far    32-bit segment:offset pointer
   huge   normalized far pointer; arithmetic crosses segments

 MK_FP, FP_SEG and FP_OFF (dos.h) build and split far pointers.
 In Windows programs these keywords are accepted and ignored.
EXAMPLE:
   char far *video = (char far *)MK_FP(0xB800, 0);
   video[0] = 'A';
   video[1] = 0x1E;
)"},
{"interrupt", R"(
 interrupt functions
 ═══════════════════

   void interrupt handler(void) { ... }

 The function saves all registers and returns with IRET; use
 getvect/setvect (dos.h) to install it.  DOS only.
)"},
{"asm", R"(
 asm (inline assembly)
 ═════════════════════

   asm mov ax, 1
   asm { mov ah, 2; mov dl, 'A'; int 21h }

 8086/8087 instructions; C variables and parameters may be used
 by name.  DOS only.
EXAMPLE:
   void beep(void)
   {
       asm {
           mov ah, 2
           mov dl, 7
           int 21h
       }
   }
)"},
    };
    return t;
}

// the topics are written in UTF-8; the screen uses code page 437
const std::map<std::string, std::string>& helpTopics() {
    static std::map<std::string, std::string> t;
    if (t.empty())
        for (auto& kv : rawTopics()) t[kv.first] = utf8ToCp437(kv.second);
    return t;
}

} // namespace ide
