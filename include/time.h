/* time.h - RetroC (Turbo C compatible) */
#ifndef __TIME_H
#define __TIME_H
#include <_defs.h>
#ifdef __cplusplus
extern "C" {
#endif
#ifndef _TIME_T
#define _TIME_T
typedef long time_t;
#endif
#ifndef _CLOCK_T
#define _CLOCK_T
typedef long clock_t;
#endif
#ifndef _SIZE_T
#define _SIZE_T
typedef __SIZE_TYPE__ size_t;
#endif
#ifndef NULL
#if defined(__WIN64__)
#define NULL 0LL
#elif defined(__TINY__) || defined(__SMALL__) || defined(__MEDIUM__)
#define NULL 0
#else
#define NULL 0L
#endif
#endif
#define CLK_TCK 18.2
#define CLOCKS_PER_SEC 18.2
struct tm { int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst; };
char *asctime(const struct tm *tblock);
clock_t clock(void);
char *ctime(const time_t *time);
double difftime(time_t time2, time_t time1);
struct tm *gmtime(const time_t *timer);
struct tm *localtime(const time_t *timer);
time_t mktime(struct tm *t);
int stime(time_t *tp);
size_t strftime(char *s, size_t maxsize, const char *fmt, const struct tm *t);
time_t time(time_t *timer);
void tzset(void);
extern int daylight;
extern long timezone;
extern char *tzname[2];
#ifdef __cplusplus
}
#endif
#endif
