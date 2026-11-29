/* dos.h - RetroC (Turbo C compatible) */
#ifndef __DOS_H
#define __DOS_H
#include <_defs.h>
#ifdef __cplusplus
extern "C" {
#endif
extern int errno;
extern int _doserrno;
extern unsigned _psp;
extern char **environ;
extern unsigned char _osmajor, _osminor;
extern unsigned _version;
extern int _8087;

#define FA_RDONLY 0x01
#define FA_HIDDEN 0x02
#define FA_SYSTEM 0x04
#define FA_LABEL  0x08
#define FA_DIREC  0x10
#define FA_ARCH   0x20

#if defined(__WIN64__)
struct WORDREGS { unsigned short ax, bx, cx, dx, si, di, cflag, flags; };
#else
struct WORDREGS { unsigned int ax, bx, cx, dx, si, di, cflag, flags; };
#endif
struct BYTEREGS { unsigned char al, ah, bl, bh, cl, ch, dl, dh; };
union REGS { struct WORDREGS x; struct BYTEREGS h; };
struct SREGS { unsigned short es; unsigned short cs; unsigned short ss; unsigned short ds; };
struct REGPACK { unsigned short r_ax, r_bx, r_cx, r_dx; unsigned short r_bp, r_si, r_di, r_ds, r_es, r_flags; };

struct date { int da_year; char da_day; char da_mon; };
struct time { unsigned char ti_min; unsigned char ti_hour; unsigned char ti_hund; unsigned char ti_sec; };
struct dfree { unsigned df_avail; unsigned df_total; unsigned df_bsec; unsigned df_sclus; };
#ifndef _FFBLK_DEF
#define _FFBLK_DEF
struct ffblk { char ff_reserved[21]; char ff_attrib; unsigned short ff_ftime; unsigned short ff_fdate; long ff_fsize; char ff_name[13]; };
#endif
struct country { int co_date; char co_curr[5]; char co_thsep[2]; char co_desep[2]; char co_dtsep[2]; char co_tmsep[2];
                 char co_currstyle; char co_digits; char co_time; long co_case; char co_dasep[2]; char co_fill[10]; };
struct fatinfo { char fi_sclus; char fi_fatid; int fi_nclus; int fi_bysec; };
#ifdef __cplusplus
struct DOSERROR { int exterror; char eclass; char action; char locus; };
#else
struct DOSERROR { int exterror; char class; char action; char locus; };
#endif

int absread(int drive, int nsects, int lsect, void *buffer);
int abswrite(int drive, int nsects, int lsect, void *buffer);
int allocmem(unsigned size, unsigned *segp);
int bdos(int dosfun, unsigned dosdx, unsigned dosal);
int bdosptr(int dosfun, void *argument, unsigned dosal);
void ctrlbrk(int (*handler)(void));
void delay(unsigned milliseconds);
void disable(void);
int dosexterr(struct DOSERROR *eblkp);
long dostounix(struct date *d, struct time *t);
void enable(void);
int freemem(unsigned segx);
int getcbrk(void);
void getdate(struct date *datep);
void getdfree(unsigned char drive, struct dfree *dtable);
char far *getdta(void);
void gettime(struct time *timep);
void interrupt (*getvect(int interruptno))();
int getverify(void);
void harderr(int (*handler)());
void hardresume(int axret);
void hardretn(int retn);
int int86(int intno, union REGS *inregs, union REGS *outregs);
int int86x(int intno, union REGS *inregs, union REGS *outregs, struct SREGS *segregs);
int intdos(union REGS *inregs, union REGS *outregs);
int intdosx(union REGS *inregs, union REGS *outregs, struct SREGS *segregs);
void intr(int intno, struct REGPACK *preg);
void keep(unsigned char status, unsigned size);
void nosound(void);
struct fcb { char fcb_drive; char fcb_name[8], fcb_ext[3]; short fcb_curblk, fcb_recsize; long fcb_filsize; short fcb_date; char fcb_resv[10], fcb_currec; long fcb_random; };
struct xfcb { char xfcb_flag; char xfcb_resv[5]; char xfcb_attr; struct fcb xfcb_fcb; };
char *parsfnm(const char *cmdline, struct fcb *fcb, int opt);
int randbrd(struct fcb *fcb, int rcnt);
int randbwr(struct fcb *fcb, int rcnt);
void segread(struct SREGS *segp);
int setblock(unsigned segx, unsigned newsize);
int setcbrk(int cbrkvalue);
void setdate(struct date *datep);
void setdta(char far *dta);
void settime(struct time *timep);
void setvect(int interruptno, void interrupt (*isr)());
void setverify(int value);
void sleep(unsigned seconds);
void sound(unsigned frequency);
void unixtodos(long time, struct date *d, struct time *t);
int unlink(const char *path);

#if defined(__WIN64__)
/* no real-mode hardware on Windows: ports read as 0xFF and writes are ignored (except the
   PC speaker, which is mapped to sound()/nosound()); far pointers are ordinary pointers */
#define disable()
#define enable()
#define FP_OFF(fp) ((unsigned)(unsigned long long)(void *)(fp))
#define FP_SEG(fp) 0
#define MK_FP(seg, ofs) ((void *)(((unsigned long long)(unsigned short)(seg) << 4) + (unsigned short)(ofs)))
#define peek(a, b) (*((int *)MK_FP((a), (b))))
#define peekb(a, b) (*((char *)MK_FP((a), (b))))
#define poke(a, b, c) (*((int *)MK_FP((a), (b))) = (int)(c))
#define pokeb(a, b, c) (*((char *)MK_FP((a), (b))) = (char)(c))
void geninterrupt(int intno);
unsigned char (inportb)(int port);
int (inport)(int port);
void (outportb)(int port, unsigned char value);
void (outport)(int port, int value);
#else
#define disable() __disable__()
#define enable() __enable__()
#define geninterrupt(i) __int__(i)
#define FP_OFF(fp) ((unsigned)(fp))
#define FP_SEG(fp) ((unsigned)((unsigned long)(void far *)(fp) >> 16))
#define MK_FP(seg, ofs) ((void far *)(((unsigned long)(seg) << 16) | (unsigned)(ofs)))
#define peek(a, b) (*((int far *)MK_FP((a), (b))))
#define peekb(a, b) (*((char far *)MK_FP((a), (b))))
#define poke(a, b, c) (*((int far *)MK_FP((a), (b))) = (int)(c))
#define pokeb(a, b, c) (*((char far *)MK_FP((a), (b))) = (char)(c))
unsigned char (inportb)(int port);
int (inport)(int port);
void (outportb)(int port, unsigned char value);
void (outport)(int port, int value);
#define inportb(p) __inportb__(p)
#define inport(p) __inport__(p)
#define outportb(p, v) __outportb__((p), (v))
#define outport(p, v) __outport__((p), (v))
#endif
#ifdef __cplusplus
}
#endif
#endif
