/* conio.h - RetroC (Turbo C compatible) */
#ifndef __CONIO_H
#define __CONIO_H
#include <_defs.h>
#ifdef __cplusplus
extern "C" {
#endif
struct text_info {
    unsigned char winleft, wintop, winright, winbottom;
    unsigned char attribute, normattr;
    unsigned char currmode;
    unsigned char screenheight, screenwidth;
    unsigned char curx, cury;
};
enum text_modes { LASTMODE = -1, BW40 = 0, C40, BW80, C80, MONO = 7, C4350 = 64 };
#if !defined(__COLORS)
#define __COLORS
enum COLORS { BLACK, BLUE, GREEN, CYAN, RED, MAGENTA, BROWN, LIGHTGRAY, DARKGRAY, LIGHTBLUE,
              LIGHTGREEN, LIGHTCYAN, LIGHTRED, LIGHTMAGENTA, YELLOW, WHITE };
#endif
#define BLINK 128
#define _NOCURSOR 0
#define _SOLIDCURSOR 1
#define _NORMALCURSOR 2
extern int directvideo;
extern int _wscroll;
void clreol(void);
void clrscr(void);
void delline(void);
int gettext(int left, int top, int right, int bottom, void *destin);
void gettextinfo(struct text_info *r);
void gotoxy(int x, int y);
void highvideo(void);
void insline(void);
void lowvideo(void);
int movetext(int left, int top, int right, int bottom, int destleft, int desttop);
void normvideo(void);
int puttext(int left, int top, int right, int bottom, void *source);
void textattr(int newattr);
void textbackground(int newcolor);
void textcolor(int newcolor);
void textmode(int newmode);
int wherex(void);
int wherey(void);
void window(int left, int top, int right, int bottom);
void _setcursortype(int cur_t);
char *cgets(char *str);
int cprintf(const char *format, ...);
int cputs(const char *str);
int cscanf(const char *format, ...);
int getch(void);
int getche(void);
char *getpass(const char *prompt);
int kbhit(void);
int putch(int c);
int ungetch(int ch);
unsigned char (inportb)(int port);
int (inport)(int port);
void (outportb)(int port, unsigned char value);
void (outport)(int port, int value);
#if defined(__WIN64__)
#define inp(p) inportb(p)
#define outp(p, v) (outportb((p), (v)), (v))
#else
#define inportb(p) __inportb__(p)
#define inport(p) __inport__(p)
#define outportb(p, v) __outportb__((p), (v))
#define outport(p, v) __outport__((p), (v))
#define inp(p) __inportb__(p)
#define outp(p, v) (__outportb__((p), (v)), (v))
#endif
#ifdef __cplusplus
}
#endif
#endif
