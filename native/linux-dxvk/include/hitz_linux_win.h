/* Linux (DXVK-native): the Win32 window, GDI and system calls the renderer (backend_d3d11.c) makes,
 * implemented over SDL3 in hitz_linux_win.c. Included by hitz_linux.h.
 *
 * The main window's HWND is its SDL_Window* (DXVK-native's SDL3 WSI takes exactly that). A layered
 * WS_EX_LAYERED popup (the quit / settings overlays) is a virtual window: UpdateLayeredWindow keeps its
 * pixels, and the renderer draws them over the frame (hitz_lx_overlay). GDI drawing is a CPU bitmap;
 * text drawing is a no-op (the overlays use hm_draw, which needs no GDI text). */
#pragma once
#include <stdint.h>

typedef void *HGDIOBJ, *HFONT, *HBRUSH, *HPEN;
typedef WORD ATOM;
typedef LRESULT (*WNDPROC)(HWND, UINT, WPARAM, LPARAM);

typedef struct { UINT style; WNDPROC lpfnWndProc; int cbClsExtra, cbWndExtra; HINSTANCE hInstance;
                 HICON hIcon; HCURSOR hCursor; HBRUSH hbrBackground; LPCSTR lpszMenuName, lpszClassName; } WNDCLASSA;
typedef struct { DWORD cbSize; RECT rcMonitor, rcWork; DWORD dwFlags; } MONITORINFO;
typedef struct { HWND hwnd, hwndInsertAfter; int x, y, cx, cy; UINT flags; } WINDOWPOS;
typedef struct { POINT ptReserved, ptMaxSize, ptMaxPosition, ptMinTrackSize, ptMaxTrackSize; } MINMAXINFO;
typedef struct { UINT length, flags, showCmd; POINT ptMinPosition, ptMaxPosition; RECT rcNormalPosition; } WINDOWPLACEMENT;
typedef struct { BYTE BlendOp, BlendFlags, SourceConstantAlpha, AlphaFormat; } BLENDFUNCTION;
#pragma pack(push, 2)
typedef struct { WORD bfType; DWORD bfSize; WORD bfReserved1, bfReserved2; DWORD bfOffBits; } BITMAPFILEHEADER;
#pragma pack(pop)
typedef struct { DWORD biSize; LONG biWidth, biHeight; WORD biPlanes, biBitCount; DWORD biCompression, biSizeImage;
                 LONG biXPelsPerMeter, biYPelsPerMeter; DWORD biClrUsed, biClrImportant; } BITMAPINFOHEADER;
typedef struct { BYTE rgbBlue, rgbGreen, rgbRed, rgbReserved; } RGBQUAD;
typedef struct { BITMAPINFOHEADER bmiHeader; RGBQUAD bmiColors[1]; } BITMAPINFO;
typedef struct { WORD wProcessorArchitecture, wReserved; DWORD dwPageSize; LPVOID lpMinimumApplicationAddress,
                 lpMaximumApplicationAddress; DWORD_PTR dwActiveProcessorMask; DWORD dwNumberOfProcessors,
                 dwProcessorType, dwAllocationGranularity; WORD wProcessorLevel, wProcessorRevision; } SYSTEM_INFO;
typedef struct { DWORD dwFileAttributes; FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime;
                 DWORD nFileSizeHigh, nFileSizeLow, dwReserved0, dwReserved1; CHAR cFileName[260], cAlternateFileName[14]; } WIN32_FIND_DATAA;

/* window styles, messages, hit tests */
#define WS_OVERLAPPEDWINDOW 0x00CF0000L
#define WS_POPUP            0x80000000L
#define WS_VISIBLE          0x10000000L
#define WS_EX_LAYERED       0x00080000L
#define WS_EX_TRANSPARENT   0x00000020L
#define WS_EX_TOOLWINDOW    0x00000080L
#define WS_EX_NOACTIVATE    0x08000000L
#define GWL_STYLE           (-16)
#define GWL_EXSTYLE         (-20)
#define SW_HIDE             0
#define SW_SHOWNOACTIVATE   4
#define SWP_NOSIZE          0x0001
#define SWP_NOMOVE          0x0002
#define SWP_NOZORDER        0x0004
#define SWP_NOACTIVATE      0x0010
#define SWP_FRAMECHANGED    0x0020
#define SWP_SHOWWINDOW      0x0040
#define SWP_NOOWNERZORDER   0x0200
#define HWND_TOP            ((HWND)0)
#define MONITOR_DEFAULTTOPRIMARY 1
#define MONITOR_DEFAULTTONEAREST 2
#define WM_DESTROY          0x0002
#define WM_SIZE             0x0005
#define WM_KILLFOCUS        0x0008
#define WM_CLOSE            0x0010
#define WM_SETCURSOR        0x0020
#define WM_MOUSEACTIVATE    0x0021
#define WM_GETMINMAXINFO    0x0024
#define WM_WINDOWPOSCHANGING 0x0046
#define WM_NCHITTEST        0x0084
#define WM_SYSKEYDOWN       0x0104
#define WM_SYSKEYUP         0x0105
#define WM_SIZING           0x0214
#define SIZE_MINIMIZED      1
#define WMSZ_LEFT 1
#define WMSZ_RIGHT 2
#define WMSZ_TOP 3
#define WMSZ_TOPLEFT 4
#define WMSZ_TOPRIGHT 5
#define WMSZ_BOTTOM 6
#define WMSZ_BOTTOMLEFT 7
#define WMSZ_BOTTOMRIGHT 8
#define HTTRANSPARENT       (-1)
#define HTCLIENT            1
#define MA_NOACTIVATE       3
#define SM_CXMAXTRACK       59
#define SM_CYMAXTRACK       60
#define IDC_ARROW           ((LPCSTR)32512)
#define MAKEINTRESOURCEA(i) ((LPCSTR)(ULONG_PTR)(WORD)(i))
#define ASFW_ANY            ((DWORD)-1)
#ifndef VK_F6
#define VK_F6  0x75
#define VK_F7  0x76
#define VK_F8  0x77
#define VK_F9  0x78
#define VK_F10 0x79
#define VK_F11 0x7A
#endif

/* GDI */
#define DIB_RGB_COLORS 0
#define BI_RGB 0
#define AC_SRC_OVER 0
#define AC_SRC_ALPHA 1
#define ULW_ALPHA 2
#define TRANSPARENT 1
#define DEFAULT_CHARSET 1
#define ANTIALIASED_QUALITY 4
#define CLEARTYPE_QUALITY 5
#define FW_NORMAL 400
#define FW_MEDIUM 500
#define FW_BOLD 700
#define DT_LEFT 0x0
#define DT_CENTER 0x1
#define DT_RIGHT 0x2
#define DT_VCENTER 0x4
#define DT_WORDBREAK 0x10
#define DT_SINGLELINE 0x20

/* system */
#define ES_SYSTEM_REQUIRED  0x00000001
#define ES_DISPLAY_REQUIRED 0x00000002
#define ES_CONTINUOUS       0x80000000
#define WT_EXECUTELONGFUNCTION 0x00000010
#ifndef PAGE_GUARD
#define PAGE_GUARD 0x100
#endif
#ifndef MAKEFOURCC
#define MAKEFOURCC(a, b, c, d) ((DWORD)(BYTE)(a) | ((DWORD)(BYTE)(b) << 8) | ((DWORD)(BYTE)(c) << 16) | ((DWORD)(BYTE)(d) << 24))
#endif
#define MemoryBarrier() __sync_synchronize()
#define YieldProcessor() __builtin_ia32_pause()
#define InterlockedExchange64(p, v) __atomic_exchange_n((volatile long long *)(p), (long long)(v), __ATOMIC_SEQ_CST)
#define _strtoui64 strtoull

/* windows */
ATOM    RegisterClassA(const WNDCLASSA *wc);
HWND    CreateWindowExA(DWORD ex, LPCSTR cls, LPCSTR title, DWORD style, int x, int y, int w, int h,
                        HWND parent, HMENU menu, HINSTANCE inst, LPVOID param);
LRESULT DefWindowProcA(HWND h, UINT m, WPARAM w, LPARAM l);
BOOL    ShowWindow(HWND h, int cmd);
BOOL    IsWindowVisible(HWND h);
BOOL    IsIconic(HWND h);
BOOL    IsZoomed(HWND h);
BOOL    SetWindowPos(HWND h, HWND after, int x, int y, int cx, int cy, UINT flags);
BOOL    GetClientRect(HWND h, RECT *r);
BOOL    ClientToScreen(HWND h, POINT *p);
BOOL    AdjustWindowRect(RECT *r, DWORD style, BOOL menu);
BOOL    AdjustWindowRectEx(RECT *r, DWORD style, BOOL menu, DWORD ex);
LONG    GetWindowLongA(HWND h, int idx);
LONG    SetWindowLongA(HWND h, int idx, LONG v);
BOOL    GetWindowPlacement(HWND h, WINDOWPLACEMENT *wp);
BOOL    SetWindowPlacement(HWND h, const WINDOWPLACEMENT *wp);
BOOL    SetForegroundWindow(HWND h);
BOOL    AllowSetForegroundWindow(DWORD pid);
BOOL    SetWindowTextA(HWND h, LPCSTR s);
HCURSOR SetCursor(HCURSOR c);
HCURSOR LoadCursorA(HINSTANCE i, LPCSTR name);
HICON   LoadIconA(HINSTANCE i, LPCSTR name);
HMONITOR MonitorFromWindow(HWND h, DWORD flags);
HMONITOR MonitorFromPoint(POINT p, DWORD flags);
BOOL    GetMonitorInfoA(HMONITOR m, MONITORINFO *mi);
int     GetSystemMetrics(int idx);
BOOL    PeekMessageA(MSG *m, HWND h, UINT a, UINT b, UINT remove);
BOOL    TranslateMessage(const MSG *m);
LRESULT DispatchMessageA(const MSG *m);

/* GDI (a CPU bitmap; text is not drawn) */
HDC     GetDC(HWND h);
int     ReleaseDC(HWND h, HDC dc);
HDC     CreateCompatibleDC(HDC dc);
BOOL    DeleteDC(HDC dc);
HBITMAP CreateDIBSection(HDC dc, const BITMAPINFO *bi, UINT usage, void **bits, HANDLE sec, DWORD off);
HGDIOBJ SelectObject(HDC dc, HGDIOBJ o);
BOOL    DeleteObject(HGDIOBJ o);
BOOL    GdiFlush(void);
HBRUSH  CreateSolidBrush(COLORREF c);
int     FillRect(HDC dc, const RECT *r, HBRUSH b);
HFONT   CreateFontA(int h, int w, int esc, int ori, int weight, DWORD it, DWORD ul, DWORD so, DWORD cs, DWORD op,
                    DWORD cp, DWORD q, DWORD pf, LPCSTR face);
int     SetBkMode(HDC dc, int mode);
COLORREF SetTextColor(HDC dc, COLORREF c);
int     DrawTextA(HDC dc, LPCSTR s, int n, RECT *r, UINT fmt);
BOOL    SetRect(RECT *r, int l, int t, int rr, int b);
BOOL    InflateRect(RECT *r, int dx, int dy);
BOOL    UpdateLayeredWindow(HWND h, HDC dst, POINT *pos, SIZE *size, HDC src, POINT *srcpos, COLORREF key,
                            BLENDFUNCTION *bf, DWORD flags);

/* system */
DWORD   SetThreadExecutionState(DWORD flags);
void    GetSystemInfo(SYSTEM_INFO *si);
BOOL    GetProcessTimes(HANDLE p, FILETIME *c, FILETIME *e, FILETIME *k, FILETIME *u);
BOOL    QueueUserWorkItem(DWORD (*fn)(LPVOID), LPVOID arg, ULONG flags);
HANDLE  FindFirstFileA(LPCSTR pattern, WIN32_FIND_DATAA *fd);
BOOL    FindNextFileA(HANDLE h, WIN32_FIND_DATAA *fd);
short   GetKeyState(int vk);   /* modifier keys only (Shift, Control, Alt): the capture hotkeys */

/* The overlay the renderer draws over the frame: straight BGRA 0xAARRGGBB with premultiplied colour
 * (UpdateLayeredWindow's AC_SRC_ALPHA). Returns 1 while one is shown; serial changes when it is redrawn. */
int hitz_lx_overlay(const uint32_t **px, int *w, int *h, unsigned *serial);
