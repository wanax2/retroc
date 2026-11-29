/* _win64.h - Win32 API declarations used by the RetroC runtime on the Windows target */
#ifndef __WIN64RT_H
#define __WIN64RT_H
#include <_defs.h>
#ifdef __cplusplus
extern "C" {
#endif
#pragma pack(push, 8)
typedef void *HANDLE;
typedef unsigned long DWORD;
typedef long BOOL;          /* 32 bits whatever the int size */
typedef unsigned short WORD;
typedef unsigned char BYTE;
typedef short SHORT;
typedef long LONG;
#define INVALID_HANDLE_VALUE ((HANDLE)(long long)-1)
#define STD_INPUT_HANDLE ((DWORD)-10)
#define STD_OUTPUT_HANDLE ((DWORD)-11)
#define STD_ERROR_HANDLE ((DWORD)-12)
#define GENERIC_READ 0x80000000UL
#define GENERIC_WRITE 0x40000000UL
#define FILE_SHARE_READ 1
#define FILE_SHARE_WRITE 2
#define CREATE_NEW 1
#define CREATE_ALWAYS 2
#define OPEN_EXISTING 3
#define OPEN_ALWAYS 4
#define TRUNCATE_EXISTING 5
#define FILE_ATTRIBUTE_NORMAL 0x80
#define FILE_ATTRIBUTE_READONLY 1
#define FILE_ATTRIBUTE_HIDDEN 2
#define FILE_ATTRIBUTE_SYSTEM 4
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#define FILE_ATTRIBUTE_ARCHIVE 0x20
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)
#define FILE_TYPE_CHAR 2
#define FILE_BEGIN 0
#define FILE_CURRENT 1
#define FILE_END 2
#define KEY_EVENT 1
#define ENABLE_PROCESSED_INPUT 1
#define ENABLE_LINE_INPUT 2
#define ENABLE_ECHO_INPUT 4

typedef struct { SHORT X; SHORT Y; } COORD;
typedef struct { SHORT Left; SHORT Top; SHORT Right; SHORT Bottom; } SMALL_RECT;
typedef struct { COORD dwSize; COORD dwCursorPosition; WORD wAttributes; SMALL_RECT srWindow; COORD dwMaximumWindowSize; } CONSOLE_SCREEN_BUFFER_INFO;
typedef struct { DWORD dwSize; BOOL bVisible; } CONSOLE_CURSOR_INFO;
typedef struct { BOOL bKeyDown; WORD wRepeatCount; WORD wVirtualKeyCode; WORD wVirtualScanCode; union { unsigned short UnicodeChar; char AsciiChar; } uChar; DWORD dwControlKeyState; } KEY_EVENT_RECORD;
typedef struct { WORD EventType; union { KEY_EVENT_RECORD KeyEvent; char pad[16]; } Event; } INPUT_RECORD;
typedef struct { union { unsigned short UnicodeChar; char AsciiChar; } Char; WORD Attributes; } CHAR_INFO;
typedef struct { WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds; } SYSTEMTIME;
typedef struct { DWORD dwLowDateTime, dwHighDateTime; } FILETIME;
typedef struct { DWORD dwFileAttributes; FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime; DWORD nFileSizeHigh, nFileSizeLow, dwReserved0, dwReserved1; char cFileName[260]; char cAlternateFileName[14]; } WIN32_FIND_DATAA;

void ExitProcess(unsigned code);
HANDLE GetStdHandle(DWORD n);
BOOL WriteFile(HANDLE h, const void *buf, DWORD n, DWORD *written, void *ov);
BOOL ReadFile(HANDLE h, void *buf, DWORD n, DWORD *read, void *ov);
HANDLE CreateFileA(const char *name, DWORD access, DWORD share, void *sa, DWORD disp, DWORD flags, HANDLE tmpl);
BOOL CloseHandle(HANDLE h);
DWORD SetFilePointer(HANDLE h, LONG dist, LONG *distHigh, DWORD method);
DWORD GetFileType(HANDLE h);
DWORD GetFileSize(HANDLE h, DWORD *high);
BOOL DeleteFileA(const char *name);
BOOL MoveFileA(const char *from, const char *to);
DWORD GetFileAttributesA(const char *name);
BOOL SetEndOfFile(HANDLE h);
HANDLE GetCurrentProcess(void);
BOOL DuplicateHandle(HANDLE sp, HANDLE s, HANDLE tp, HANDLE *t, DWORD access, BOOL inherit, DWORD opts);
char *GetCommandLineA(void);
char *GetEnvironmentStringsA(void);
DWORD GetModuleFileNameA(HANDLE mod, char *buf, DWORD size);
HANDLE GetProcessHeap(void);
void *HeapAlloc(HANDLE heap, DWORD flags, unsigned long long size);
void *HeapReAlloc(HANDLE heap, DWORD flags, void *p, unsigned long long size);
BOOL HeapFree(HANDLE heap, DWORD flags, void *p);
unsigned long long HeapSize(HANDLE heap, DWORD flags, const void *p);
DWORD GetLastError(void);
void Sleep(DWORD ms);
DWORD GetTickCount(void);
void GetLocalTime(SYSTEMTIME *st);
BOOL SetLocalTime(const SYSTEMTIME *st);
BOOL Beep(DWORD freq, DWORD dur);
BOOL GetConsoleScreenBufferInfo(HANDLE h, CONSOLE_SCREEN_BUFFER_INFO *info);
BOOL SetConsoleCursorPosition(HANDLE h, COORD pos);
BOOL SetConsoleTextAttribute(HANDLE h, WORD attr);
BOOL FillConsoleOutputCharacterA(HANDLE h, char c, DWORD n, COORD at, DWORD *written);
BOOL FillConsoleOutputAttribute(HANDLE h, WORD attr, DWORD n, COORD at, DWORD *written);
BOOL WriteConsoleOutputCharacterA(HANDLE h, const char *s, DWORD n, COORD at, DWORD *written);
BOOL ReadConsoleOutputA(HANDLE h, CHAR_INFO *buf, COORD size, COORD at, SMALL_RECT *rect);
BOOL WriteConsoleOutputA(HANDLE h, const CHAR_INFO *buf, COORD size, COORD at, SMALL_RECT *rect);
BOOL ScrollConsoleScreenBufferA(HANDLE h, const SMALL_RECT *scroll, const SMALL_RECT *clip, COORD dest, const CHAR_INFO *fill);
BOOL ReadConsoleInputA(HANDLE h, INPUT_RECORD *buf, DWORD n, DWORD *read);
BOOL PeekConsoleInputA(HANDLE h, INPUT_RECORD *buf, DWORD n, DWORD *read);
BOOL GetNumberOfConsoleInputEvents(HANDLE h, DWORD *n);
BOOL GetConsoleMode(HANDLE h, DWORD *mode);
BOOL SetConsoleMode(HANDLE h, DWORD mode);
BOOL SetConsoleCursorInfo(HANDLE h, const CONSOLE_CURSOR_INFO *ci);
BOOL SetConsoleTitleA(const char *title);
BOOL SetConsoleOutputCP(unsigned cp);
HANDLE FindFirstFileA(const char *pattern, WIN32_FIND_DATAA *fd);
BOOL FindNextFileA(HANDLE h, WIN32_FIND_DATAA *fd);
BOOL FindClose(HANDLE h);
DWORD GetCurrentDirectoryA(DWORD n, char *buf);
BOOL SetCurrentDirectoryA(const char *path);
BOOL CreateDirectoryA(const char *path, void *sa);
BOOL RemoveDirectoryA(const char *path);
BOOL GetDiskFreeSpaceA(const char *root, DWORD *spc, DWORD *bps, DWORD *freec, DWORD *total);
BOOL FileTimeToLocalFileTime(const FILETIME *ft, FILETIME *lft);
BOOL FileTimeToDosDateTime(const FILETIME *ft, WORD *date, WORD *time);
BOOL QueryPerformanceCounter(long long *c);
BOOL QueryPerformanceFrequency(long long *f);
HANDLE CreateThread(void *sa, unsigned long long stack, DWORD (*fn)(void *), void *arg, DWORD flags, DWORD *tid);
DWORD WaitForSingleObject(HANDLE h, DWORD ms);
HANDLE CreateEventA(void *sa, BOOL manual, BOOL initial, const char *name);
BOOL SetEvent(HANDLE h);
HANDLE GetConsoleWindow(void);

/* ---- user32 / gdi32 (graphics.h window) */
typedef void *HWND;
typedef void *HDC;
typedef void *HINSTANCE;
typedef void *HICON;
typedef void *HCURSOR;
typedef void *HBRUSH;
typedef unsigned long UINT32;
typedef unsigned long long WPARAM;
typedef long long LPARAM;
typedef long long LRESULT;
typedef LRESULT (*WNDPROC)(HWND, UINT32, WPARAM, LPARAM);
typedef struct { LONG left, top, right, bottom; } RECT;
typedef struct { LONG x, y; } POINT;
typedef struct { HWND hwnd; UINT32 message; WPARAM wParam; LPARAM lParam; DWORD time; POINT pt; DWORD lPrivate; } MSG;
typedef struct { UINT32 cbSize, style; WNDPROC lpfnWndProc; LONG cbClsExtra, cbWndExtra; HINSTANCE hInstance; HICON hIcon;
                 HCURSOR hCursor; HBRUSH hbrBackground; const char *lpszMenuName, *lpszClassName; HICON hIconSm; } WNDCLASSEXA;
typedef struct { HDC hdc; BOOL fErase; RECT rcPaint; BOOL fRestore, fIncUpdate; BYTE rgbReserved[32]; } PAINTSTRUCT;
typedef struct { DWORD biSize; LONG biWidth, biHeight; WORD biPlanes, biBitCount; DWORD biCompression, biSizeImage;
                 LONG biXPelsPerMeter, biYPelsPerMeter; DWORD biClrUsed, biClrImportant; } BITMAPINFOHEADER;
typedef struct { BYTE rgbBlue, rgbGreen, rgbRed, rgbReserved; } RGBQUAD;
#define WM_DESTROY 0x0002
#define WM_PAINT 0x000F
#define WM_CLOSE 0x0010
#define WM_ERASEBKGND 0x0014
#define WM_KEYDOWN 0x0100
#define WM_CHAR 0x0102
#define WM_SYSKEYDOWN 0x0104
#define WM_SYSCHAR 0x0106
#define WM_TIMER 0x0113
#define WM_USER 0x0400
#define WS_OVERLAPPED 0x00000000UL
#define WS_CAPTION 0x00C00000UL
#define WS_SYSMENU 0x00080000UL
#define WS_MINIMIZEBOX 0x00020000UL
#define CW_USEDEFAULT ((LONG)0x80000000UL)
#define SW_SHOW 5
#define DIB_RGB_COLORS 0
#define SRCCOPY 0x00CC0020UL
#define COLORONCOLOR 3
HINSTANCE GetModuleHandleA(const char *name);
unsigned short RegisterClassExA(const WNDCLASSEXA *wc);
HWND CreateWindowExA(DWORD ex, const char *cls, const char *title, DWORD style, LONG x, LONG y, LONG w, LONG h,
                     HWND parent, void *menu, HINSTANCE inst, void *param);
LRESULT DefWindowProcA(HWND h, UINT32 msg, WPARAM wp, LPARAM lp);
BOOL GetMessageA(MSG *m, HWND h, UINT32 lo, UINT32 hi);
BOOL TranslateMessage(const MSG *m);
LRESULT DispatchMessageA(const MSG *m);
BOOL PostMessageA(HWND h, UINT32 msg, WPARAM wp, LPARAM lp);
void PostQuitMessage(LONG code);
HDC BeginPaint(HWND h, PAINTSTRUCT *ps);
BOOL EndPaint(HWND h, const PAINTSTRUCT *ps);
LONG StretchDIBits(HDC dc, LONG xd, LONG yd, LONG wd, LONG hd, LONG xs, LONG ys, LONG ws, LONG hs,
                   const void *bits, const void *bmi, UINT32 usage, DWORD rop);
LONG SetStretchBltMode(HDC dc, LONG mode);
unsigned long long SetTimer(HWND h, unsigned long long id, UINT32 ms, void *fn);
BOOL InvalidateRect(HWND h, const RECT *r, BOOL erase);
BOOL ShowWindow(HWND h, LONG cmd);
BOOL UpdateWindow(HWND h);
BOOL AdjustWindowRect(RECT *r, DWORD style, BOOL menu);
HCURSOR LoadCursorA(HINSTANCE inst, const char *name);
BOOL DestroyWindow(HWND h);
BOOL GetClientRect(HWND h, RECT *r);
BOOL SetForegroundWindow(HWND h);
SHORT GetKeyState(LONG vk);
BOOL SetWindowTextA(HWND h, const char *s);
#pragma pack(pop)
#ifdef __cplusplus
}
#endif
#endif
