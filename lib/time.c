/* time.c - date and time */
#include <time.h>
#include <dos.h>
#include <stdio.h>
#include <string.h>

int daylight = 0;
long timezone = 0L;
char *tzname[2] = { "EST", "EDT" };

static int _mdays[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

static int _isleap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }

time_t time(time_t *t)
{
    struct date d;
    struct time tm;
    time_t r;
    getdate(&d);
    gettime(&tm);
    /* make sure the date didn't roll over between the two calls */
    r = dostounix(&d, &tm);
    if (t) *t = r;
    return r;
}

clock_t clock(void) { return (clock_t)biostime(0, 0L); }
double difftime(time_t a, time_t b) { return (double)(a - b); }

static struct tm _tmbuf;

struct tm *gmtime(const time_t *timer)
{
    long t = *timer, days, rem;
    int y = 1970, m;
    if (t < 0) t = 0;
    days = t / 86400L;
    rem = t % 86400L;
    _tmbuf.tm_hour = (int)(rem / 3600);
    rem %= 3600;
    _tmbuf.tm_min = (int)(rem / 60);
    _tmbuf.tm_sec = (int)(rem % 60);
    _tmbuf.tm_wday = (int)((days + 4) % 7);
    for (;;) {
        int yd = _isleap(y) ? 366 : 365;
        if (days < yd) break;
        days -= yd;
        y++;
    }
    _tmbuf.tm_year = y - 1900;
    _tmbuf.tm_yday = (int)days;
    for (m = 0; m < 12; m++) {
        int md = _mdays[m] + (m == 1 && _isleap(y));
        if (days < md) break;
        days -= md;
    }
    _tmbuf.tm_mon = m;
    _tmbuf.tm_mday = (int)days + 1;
    _tmbuf.tm_isdst = 0;
    return &_tmbuf;
}

struct tm *localtime(const time_t *timer)
{
    time_t t = *timer - timezone;
    return gmtime(&t);
}

time_t mktime(struct tm *t)
{
    long days = 0;
    int y, m;
    while (t->tm_mon < 0) { t->tm_mon += 12; t->tm_year--; }
    while (t->tm_mon > 11) { t->tm_mon -= 12; t->tm_year++; }
    for (y = 1970; y < t->tm_year + 1900; y++) days += _isleap(y) ? 366 : 365;
    for (m = 0; m < t->tm_mon; m++) days += _mdays[m] + (m == 1 && _isleap(t->tm_year + 1900));
    days += t->tm_mday - 1;
    {
        time_t r = ((days * 24L + t->tm_hour) * 60L + t->tm_min) * 60L + t->tm_sec + timezone;
        struct tm *n = localtime(&r);
        *t = *n;
        return r;
    }
}

static char *_wday[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
static char *_mon[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };

char *asctime(const struct tm *t)
{
    static char buf[26];
    sprintf(buf, "%s %s %2d %02d:%02d:%02d %d\n", _wday[t->tm_wday], _mon[t->tm_mon], t->tm_mday,
            t->tm_hour, t->tm_min, t->tm_sec, t->tm_year + 1900);
    return buf;
}

char *ctime(const time_t *t) { return asctime(localtime(t)); }

int stime(time_t *tp)
{
    struct date d;
    struct time t;
    unixtodos(*tp, &d, &t);
    setdate(&d);
    settime(&t);
    return 0;
}

void tzset(void) { }

size_t strftime(char *s, size_t max, const char *fmt, const struct tm *t)
{
    static char *wdays[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
    static char *months[] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
    char buf[64];
    size_t n = 0;
    while (*fmt && n < max) {
        if (*fmt != '%') { s[n++] = *fmt++; continue; }
        fmt++;
        buf[0] = 0;
        switch (*fmt) {
        case 'a': strcpy(buf, _wday[t->tm_wday]); break;
        case 'A': strcpy(buf, wdays[t->tm_wday]); break;
        case 'b': strcpy(buf, _mon[t->tm_mon]); break;
        case 'B': strcpy(buf, months[t->tm_mon]); break;
        case 'c': sprintf(buf, "%s %s %02d %02d:%02d:%02d %d", _wday[t->tm_wday], _mon[t->tm_mon], t->tm_mday, t->tm_hour, t->tm_min, t->tm_sec, t->tm_year + 1900); break;
        case 'd': sprintf(buf, "%02d", t->tm_mday); break;
        case 'H': sprintf(buf, "%02d", t->tm_hour); break;
        case 'I': sprintf(buf, "%02d", t->tm_hour % 12 ? t->tm_hour % 12 : 12); break;
        case 'j': sprintf(buf, "%03d", t->tm_yday + 1); break;
        case 'm': sprintf(buf, "%02d", t->tm_mon + 1); break;
        case 'M': sprintf(buf, "%02d", t->tm_min); break;
        case 'p': strcpy(buf, t->tm_hour < 12 ? "AM" : "PM"); break;
        case 'S': sprintf(buf, "%02d", t->tm_sec); break;
        case 'w': sprintf(buf, "%d", t->tm_wday); break;
        case 'x': sprintf(buf, "%02d/%02d/%02d", t->tm_mon + 1, t->tm_mday, t->tm_year % 100); break;
        case 'X': sprintf(buf, "%02d:%02d:%02d", t->tm_hour, t->tm_min, t->tm_sec); break;
        case 'y': sprintf(buf, "%02d", t->tm_year % 100); break;
        case 'Y': sprintf(buf, "%d", t->tm_year + 1900); break;
        case 'Z': strcpy(buf, tzname[0]); break;
        case '%': strcpy(buf, "%"); break;
        default: buf[0] = '%'; buf[1] = *fmt; buf[2] = 0; break;
        }
        if (*fmt) fmt++;
        {
            char *p = buf;
            while (*p && n < max) s[n++] = *p++;
        }
    }
    if (n >= max) return 0;
    s[n] = 0;
    return n;
}
