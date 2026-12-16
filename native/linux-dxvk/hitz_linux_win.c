/* Linux (DXVK-native): the renderer's Win32 window, message, GDI and system calls over SDL3.
 * Declarations and the design notes are in include/hitz_linux_win.h.
 *
 * - The main window is an SDL_Window created with SDL_WINDOW_VULKAN, and its HWND IS the SDL_Window*,
 *   which is what DXVK-native's SDL3 WSI expects as the swap chain's OutputWindow.
 * - Fullscreen follows the window style the renderer sets: WS_POPUP = SDL borderless fullscreen.
 * - PeekMessageA turns SDL events into WM_KEYDOWN / WM_KEYUP (VK codes, lParam bits 29 / 30 / 31),
 *   WM_SIZE, WM_CLOSE and WM_KILLFOCUS for the window procedure.
 * - Layered overlay windows only keep their pixels; the renderer draws them (hitz_lx_overlay). */
#include <SDL3/SDL.h>
#include <pthread.h>
#include <sys/resource.h>
#include <unistd.h>

#define LX_MAGIC_OVL 0x4C584F56u   /* "LXOV" */
#define LX_MAGIC_BMP 0x4C58424Du
#define LX_MAGIC_DC  0x4C584443u
#define LX_MAGIC_BR  0x4C584252u

typedef struct { uint32_t magic; } LxObj;
typedef struct { uint32_t magic; uint32_t *px; int w, h; } LxBitmap;
typedef struct { uint32_t magic; LxBitmap *bm; } LxDC;
typedef struct { uint32_t magic; COLORREF c; } LxBrush;
typedef struct { uint32_t magic; WNDPROC proc; int visible, w, h; uint32_t *px; unsigned serial; } LxOverlay;

static struct { char name[64]; WNDPROC proc; } s_cls[8];
static int s_ncls;
static SDL_Window *s_main;
static WNDPROC s_main_proc;
static LONG s_main_style;
static LxOverlay *s_ovl[4];
static int s_novl;

static MSG s_q[64];
static int s_qh, s_qt;

static int is_overlay(HWND h) { return h && ((LxObj *)h)->magic == LX_MAGIC_OVL && (SDL_Window *)h != s_main; }

/* ---- classes and windows ---- */
ATOM RegisterClassA(const WNDCLASSA *wc)
{
    if (!wc || !wc->lpszClassName || s_ncls >= 8) return 0;
    snprintf(s_cls[s_ncls].name, sizeof s_cls[s_ncls].name, "%s", wc->lpszClassName);
    s_cls[s_ncls].proc = wc->lpfnWndProc;
    return (ATOM)++s_ncls;
}
static WNDPROC class_proc(LPCSTR name)
{
    int i;
    for (i = 0; i < s_ncls; i++) if (name && !strcmp(s_cls[i].name, name)) return s_cls[i].proc;
    return NULL;
}

HWND CreateWindowExA(DWORD ex, LPCSTR cls, LPCSTR title, DWORD style, int x, int y, int w, int h,
                     HWND parent, HMENU menu, HINSTANCE inst, LPVOID param)
{
    (void)x; (void)y; (void)parent; (void)menu; (void)inst; (void)param;
    if (ex & WS_EX_LAYERED) {                 /* an overlay: pixels only, drawn by the renderer */
        LxOverlay *o;
        if (s_novl >= 4) return NULL;
        o = (LxOverlay *)calloc(1, sizeof *o);
        o->magic = LX_MAGIC_OVL; o->proc = class_proc(cls);
        s_ovl[s_novl++] = o;
        return (HWND)o;
    }
    if (s_main) return NULL;
    setenv("DXVK_WSI_DRIVER", "SDL3", 0);
    SDL_SetHint(SDL_HINT_APP_NAME, title ? title : "NHL Hitz");
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) { fprintf(stderr, "[SDL3] video init failed: %s\n", SDL_GetError()); return NULL; }
    s_main = SDL_CreateWindow(title ? title : "", w > 0 ? w : 640, h > 0 ? h : 480,
                              SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | ((style & WS_VISIBLE) ? 0 : SDL_WINDOW_HIDDEN));
    if (!s_main) { fprintf(stderr, "[SDL3] window failed: %s\n", SDL_GetError()); return NULL; }
    s_main_proc = class_proc(cls);
    s_main_style = (LONG)style;
    return (HWND)s_main;
}

LRESULT DefWindowProcA(HWND h, UINT m, WPARAM w, LPARAM l) { (void)h; (void)m; (void)w; (void)l; return 0; }

BOOL ShowWindow(HWND h, int cmd)
{
    if (is_overlay(h)) { LxOverlay *o = (LxOverlay *)h; int was = o->visible; o->visible = cmd != SW_HIDE; o->serial++; return was; }
    if ((SDL_Window *)h == s_main && s_main) { if (cmd == SW_HIDE) SDL_HideWindow(s_main); else SDL_ShowWindow(s_main); return TRUE; }
    return FALSE;
}
BOOL IsWindowVisible(HWND h)
{
    if (is_overlay(h)) return ((LxOverlay *)h)->visible;
    return s_main && (SDL_Window *)h == s_main && !(SDL_GetWindowFlags(s_main) & SDL_WINDOW_HIDDEN);
}
BOOL IsIconic(HWND h) { return s_main && (SDL_Window *)h == s_main && (SDL_GetWindowFlags(s_main) & SDL_WINDOW_MINIMIZED); }
BOOL IsZoomed(HWND h) { return s_main && (SDL_Window *)h == s_main && (SDL_GetWindowFlags(s_main) & SDL_WINDOW_MAXIMIZED); }

static int is_fullscreen(void) { return s_main && (SDL_GetWindowFlags(s_main) & SDL_WINDOW_FULLSCREEN); }
static void set_fullscreen(int on)
{
    if (!s_main || !!on == is_fullscreen()) return;
    SDL_SetWindowFullscreenMode(s_main, NULL);          /* borderless at the desktop's mode */
    SDL_SetWindowFullscreen(s_main, on ? true : false);
    if (on) SDL_HideCursor(); else SDL_ShowCursor();
    SDL_SyncWindow(s_main);
}

BOOL SetWindowPos(HWND h, HWND after, int x, int y, int cx, int cy, UINT flags)
{
    (void)after;
    if ((SDL_Window *)h != s_main || !s_main) return TRUE;
    if (flags & SWP_FRAMECHANGED) set_fullscreen((s_main_style & WS_POPUP) != 0);
    if (is_fullscreen()) return TRUE;                   /* the monitor's size, held by SDL */
    if (!(flags & SWP_NOSIZE) && cx > 0 && cy > 0) SDL_SetWindowSize(s_main, cx, cy);
    if (!(flags & SWP_NOMOVE)) SDL_SetWindowPosition(s_main, x, y);
    if (flags & SWP_SHOWWINDOW) SDL_ShowWindow(s_main);
    return TRUE;
}
BOOL GetClientRect(HWND h, RECT *r)
{
    int w = 0, hh = 0;
    if (!r) return FALSE;
    if (is_overlay(h)) { w = ((LxOverlay *)h)->w; hh = ((LxOverlay *)h)->h; }
    else if (s_main && (SDL_Window *)h == s_main) SDL_GetWindowSizeInPixels(s_main, &w, &hh);
    else return FALSE;
    r->left = r->top = 0; r->right = w; r->bottom = hh;
    return TRUE;
}
BOOL ClientToScreen(HWND h, POINT *p)
{
    int x = 0, y = 0;
    if (s_main && (SDL_Window *)h == s_main) SDL_GetWindowPosition(s_main, &x, &y);
    if (p) { p->x += x; p->y += y; }
    return TRUE;
}
BOOL AdjustWindowRect(RECT *r, DWORD style, BOOL menu) { (void)r; (void)style; (void)menu; return TRUE; }   /* SDL sizes the client area */
BOOL AdjustWindowRectEx(RECT *r, DWORD style, BOOL menu, DWORD ex) { (void)ex; return AdjustWindowRect(r, style, menu); }
LONG GetWindowLongA(HWND h, int idx) { return ((SDL_Window *)h == s_main && idx == GWL_STYLE) ? s_main_style : 0; }
LONG SetWindowLongA(HWND h, int idx, LONG v)
{
    LONG old = GetWindowLongA(h, idx);
    if ((SDL_Window *)h == s_main && idx == GWL_STYLE) { s_main_style = v; set_fullscreen((v & WS_POPUP) != 0); }
    return old;
}
BOOL GetWindowPlacement(HWND h, WINDOWPLACEMENT *wp)
{
    int x = 0, y = 0, w = 0, hh = 0;
    if (!wp || (SDL_Window *)h != s_main || !s_main) return FALSE;
    SDL_GetWindowPosition(s_main, &x, &y); SDL_GetWindowSize(s_main, &w, &hh);
    wp->showCmd = (SDL_GetWindowFlags(s_main) & SDL_WINDOW_MAXIMIZED) ? 3 : 1;
    wp->rcNormalPosition.left = x; wp->rcNormalPosition.top = y;
    wp->rcNormalPosition.right = x + w; wp->rcNormalPosition.bottom = y + hh;
    return TRUE;
}
BOOL SetWindowPlacement(HWND h, const WINDOWPLACEMENT *wp)
{
    if (!wp || (SDL_Window *)h != s_main || !s_main) return FALSE;
    set_fullscreen(0);
    SDL_SetWindowSize(s_main, wp->rcNormalPosition.right - wp->rcNormalPosition.left,
                      wp->rcNormalPosition.bottom - wp->rcNormalPosition.top);
    SDL_SetWindowPosition(s_main, wp->rcNormalPosition.left, wp->rcNormalPosition.top);
    if (wp->showCmd == 3) SDL_MaximizeWindow(s_main);
    return TRUE;
}
BOOL SetForegroundWindow(HWND h) { if (s_main && (SDL_Window *)h == s_main) SDL_RaiseWindow(s_main); return TRUE; }
BOOL AllowSetForegroundWindow(DWORD pid) { (void)pid; return TRUE; }
BOOL SetWindowTextA(HWND h, LPCSTR s) { if (s_main && (SDL_Window *)h == s_main) SDL_SetWindowTitle(s_main, s ? s : ""); return TRUE; }
HCURSOR SetCursor(HCURSOR c) { if (!c) SDL_HideCursor(); else SDL_ShowCursor(); return NULL; }
HCURSOR LoadCursorA(HINSTANCE i, LPCSTR name) { (void)i; (void)name; return (HCURSOR)1; }
HICON LoadIconA(HINSTANCE i, LPCSTR name) { (void)i; (void)name; return NULL; }

/* ---- monitors: an HMONITOR is the SDL display id ---- */
HMONITOR MonitorFromWindow(HWND h, DWORD flags)
{
    SDL_DisplayID d = 0;
    (void)flags;
    if (!SDL_WasInit(SDL_INIT_VIDEO)) SDL_InitSubSystem(SDL_INIT_VIDEO);
    if (s_main && (SDL_Window *)h == s_main) d = SDL_GetDisplayForWindow(s_main);
    if (!d) d = SDL_GetPrimaryDisplay();
    return (HMONITOR)(uintptr_t)d;
}
HMONITOR MonitorFromPoint(POINT p, DWORD flags) { (void)p; return MonitorFromWindow(NULL, flags); }
BOOL GetMonitorInfoA(HMONITOR m, MONITORINFO *mi)
{
    SDL_Rect b;
    const SDL_DisplayMode *dm;
    SDL_DisplayID d = (SDL_DisplayID)(uintptr_t)m;
    int w, hh;
    if (!mi || !d || !SDL_GetDisplayBounds(d, &b)) return FALSE;
    w = b.w; hh = b.h;
    dm = SDL_GetCurrentDisplayMode(d);
    if (dm && dm->w > 0 && dm->h > 0) {               /* in pixels (a scaled desktop reports points) */
        float k = dm->pixel_density > 0.0f ? dm->pixel_density : 1.0f;
        w = (int)(dm->w * k + 0.5f); hh = (int)(dm->h * k + 0.5f);
    }
    mi->rcMonitor.left = b.x; mi->rcMonitor.top = b.y; mi->rcMonitor.right = b.x + w; mi->rcMonitor.bottom = b.y + hh;
    mi->rcWork = mi->rcMonitor;
    mi->dwFlags = d == SDL_GetPrimaryDisplay() ? 1 : 0;
    return TRUE;
}
int GetSystemMetrics(int idx) { return (idx == SM_CXMAXTRACK || idx == SM_CYMAXTRACK) ? 16384 : 0; }

/* ---- messages ---- */
static UINT vk_of(SDL_Scancode sc)
{
    if (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z) return 'A' + (sc - SDL_SCANCODE_A);
    if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_9) return '1' + (sc - SDL_SCANCODE_1);
    if (sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F12) return VK_F1 + (sc - SDL_SCANCODE_F1);
    if (sc >= SDL_SCANCODE_KP_1 && sc <= SDL_SCANCODE_KP_9) return 0x61 + (sc - SDL_SCANCODE_KP_1);
    switch (sc) {
    case SDL_SCANCODE_0: return '0';
    case SDL_SCANCODE_KP_0: return 0x60;
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: return VK_RETURN;
    case SDL_SCANCODE_ESCAPE: return VK_ESCAPE;
    case SDL_SCANCODE_BACKSPACE: return VK_BACK;
    case SDL_SCANCODE_TAB: return VK_TAB;
    case SDL_SCANCODE_SPACE: return VK_SPACE;
    case SDL_SCANCODE_MINUS: return VK_OEM_MINUS;
    case SDL_SCANCODE_EQUALS: return VK_OEM_PLUS;
    case SDL_SCANCODE_COMMA: return VK_OEM_COMMA;
    case SDL_SCANCODE_PERIOD: return VK_OEM_PERIOD;
    case SDL_SCANCODE_SEMICOLON: return 0xBA;
    case SDL_SCANCODE_SLASH: return 0xBF;
    case SDL_SCANCODE_GRAVE: return 0xC0;
    case SDL_SCANCODE_LEFTBRACKET: return 0xDB;
    case SDL_SCANCODE_BACKSLASH: return 0xDC;
    case SDL_SCANCODE_RIGHTBRACKET: return 0xDD;
    case SDL_SCANCODE_APOSTROPHE: return 0xDE;
    case SDL_SCANCODE_PAUSE: return VK_PAUSE;
    case SDL_SCANCODE_INSERT: return VK_INSERT;
    case SDL_SCANCODE_HOME: return VK_HOME;
    case SDL_SCANCODE_PAGEUP: return VK_PRIOR;
    case SDL_SCANCODE_DELETE: return VK_DELETE;
    case SDL_SCANCODE_END: return VK_END;
    case SDL_SCANCODE_PAGEDOWN: return VK_NEXT;
    case SDL_SCANCODE_RIGHT: return VK_RIGHT;
    case SDL_SCANCODE_LEFT: return VK_LEFT;
    case SDL_SCANCODE_DOWN: return VK_DOWN;
    case SDL_SCANCODE_UP: return VK_UP;
    case SDL_SCANCODE_KP_DIVIDE: return VK_DIVIDE;
    case SDL_SCANCODE_KP_MULTIPLY: return VK_MULTIPLY;
    case SDL_SCANCODE_KP_MINUS: return VK_SUBTRACT;
    case SDL_SCANCODE_KP_PLUS: return VK_ADD;
    case SDL_SCANCODE_LCTRL: case SDL_SCANCODE_RCTRL: return VK_CONTROL;
    case SDL_SCANCODE_LSHIFT: case SDL_SCANCODE_RSHIFT: return VK_SHIFT;
    case SDL_SCANCODE_LALT: case SDL_SCANCODE_RALT: return VK_MENU;
    case SDL_SCANCODE_CAPSLOCK: return VK_CAPITAL;
    default: return 0;
    }
}
static void push(UINT m, WPARAM w, LPARAM l)
{
    int n = (s_qt + 1) % 64;
    if (n == s_qh) return;                              /* full: drop (64 events in one poll) */
    s_q[s_qt].hwnd = (HWND)s_main; s_q[s_qt].message = m; s_q[s_qt].wParam = w; s_q[s_qt].lParam = l;
    s_q[s_qt].time = (DWORD)SDL_GetTicks();
    s_qt = n;
}
static void poll_sdl(void)
{
    SDL_Event e;
    if (!s_main) return;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP: {
            UINT vk = vk_of(e.key.scancode);
            int down = e.type == SDL_EVENT_KEY_DOWN;
            int alt = (e.key.mod & SDL_KMOD_ALT) != 0;
            LPARAM l = 1 | ((LPARAM)(e.key.scancode & 0xFF) << 16);
            if (!vk) break;
            if (alt) l |= (LPARAM)1 << 29;
            if (!down) l |= ((LPARAM)1 << 30) | ((LPARAM)1 << 31);
            else if (e.key.repeat) l |= (LPARAM)1 << 30;
            push(down ? (alt || vk == VK_MENU ? WM_SYSKEYDOWN : WM_KEYDOWN) : (alt || vk == VK_MENU ? WM_SYSKEYUP : WM_KEYUP), vk, l);
            break; }
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            push(WM_SIZE, 0, (LPARAM)((e.window.data2 & 0xFFFF) << 16 | (e.window.data1 & 0xFFFF)));
            break;
        case SDL_EVENT_WINDOW_MINIMIZED: push(WM_SIZE, SIZE_MINIMIZED, 0); break;
        case SDL_EVENT_WINDOW_FOCUS_LOST: push(WM_KILLFOCUS, 0, 0); break;
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED: case SDL_EVENT_QUIT: push(WM_CLOSE, 0, 0); break;
        default: break;
        }
    }
}
BOOL PeekMessageA(MSG *m, HWND h, UINT a, UINT b, UINT remove)
{
    (void)h; (void)a; (void)b;
    if (s_qh == s_qt) poll_sdl();
    if (s_qh == s_qt) return FALSE;
    if (m) *m = s_q[s_qh];
    if (remove & PM_REMOVE) s_qh = (s_qh + 1) % 64;
    return TRUE;
}
BOOL TranslateMessage(const MSG *m) { (void)m; return TRUE; }
LRESULT DispatchMessageA(const MSG *m)
{
    if (!m || !s_main_proc) return 0;
    return s_main_proc(m->hwnd, m->message, m->wParam, m->lParam);
}

/* ---- GDI: CPU bitmaps ---- */
static LxDC s_screen_dc = { LX_MAGIC_DC, NULL };
HDC GetDC(HWND h) { (void)h; return (HDC)&s_screen_dc; }
int ReleaseDC(HWND h, HDC dc) { (void)h; (void)dc; return 1; }
HDC CreateCompatibleDC(HDC dc) { LxDC *d = (LxDC *)calloc(1, sizeof *d); (void)dc; d->magic = LX_MAGIC_DC; return (HDC)d; }
BOOL DeleteDC(HDC dc) { if (dc && dc != (HDC)&s_screen_dc && ((LxObj *)dc)->magic == LX_MAGIC_DC) free(dc); return TRUE; }
HBITMAP CreateDIBSection(HDC dc, const BITMAPINFO *bi, UINT usage, void **bits, HANDLE sec, DWORD off)
{
    LxBitmap *b;
    int w, h;
    (void)dc; (void)usage; (void)sec; (void)off;
    if (bits) *bits = NULL;
    if (!bi || bi->bmiHeader.biBitCount != 32) return NULL;
    w = bi->bmiHeader.biWidth; h = bi->bmiHeader.biHeight < 0 ? -bi->bmiHeader.biHeight : bi->bmiHeader.biHeight;
    if (w <= 0 || h <= 0) return NULL;
    b = (LxBitmap *)calloc(1, sizeof *b);
    b->magic = LX_MAGIC_BMP; b->w = w; b->h = h;
    b->px = (uint32_t *)calloc((size_t)w * h, 4);
    if (!b->px) { free(b); return NULL; }
    if (bits) *bits = b->px;
    return (HBITMAP)b;
}
HGDIOBJ SelectObject(HDC dc, HGDIOBJ o)
{
    LxDC *d = (LxDC *)dc;
    /* fonts are placeholders (small integers, CreateFontA): only real pointers are looked into */
    if ((uintptr_t)o < 0x10000) {
        if (d && d->magic == LX_MAGIC_DC && o == (HGDIOBJ)1) { d->bm = NULL; return NULL; }   /* back to "none" */
        return o;
    }
    if (d && d->magic == LX_MAGIC_DC && ((LxObj *)o)->magic == LX_MAGIC_BMP) {
        HGDIOBJ old = (HGDIOBJ)d->bm; d->bm = (LxBitmap *)o; return old ? old : (HGDIOBJ)1;
    }
    return o;
}
BOOL DeleteObject(HGDIOBJ o)
{
    if ((uintptr_t)o < 0x10000) return TRUE;   /* none, or a placeholder font */
    if (((LxObj *)o)->magic == LX_MAGIC_BMP) { free(((LxBitmap *)o)->px); free(o); }
    else if (((LxObj *)o)->magic == LX_MAGIC_BR) free(o);
    return TRUE;
}
BOOL GdiFlush(void) { return TRUE; }
HBRUSH CreateSolidBrush(COLORREF c) { LxBrush *b = (LxBrush *)calloc(1, sizeof *b); b->magic = LX_MAGIC_BR; b->c = c; return (HBRUSH)b; }
int FillRect(HDC dc, const RECT *r, HBRUSH br)
{
    LxDC *d = (LxDC *)dc;
    LxBrush *b = (LxBrush *)br;
    int x, y, x0, y0, x1, y1;
    uint32_t px;
    if (!d || d->magic != LX_MAGIC_DC || !d->bm || !r || !b || b->magic != LX_MAGIC_BR) return 0;
    px = ((b->c & 0xFF) << 16) | (b->c & 0xFF00) | ((b->c >> 16) & 0xFF);    /* GDI leaves alpha at 0 */
    x0 = r->left < 0 ? 0 : r->left; y0 = r->top < 0 ? 0 : r->top;
    x1 = r->right > d->bm->w ? d->bm->w : r->right; y1 = r->bottom > d->bm->h ? d->bm->h : r->bottom;
    for (y = y0; y < y1; y++) for (x = x0; x < x1; x++) d->bm->px[(size_t)y * d->bm->w + x] = px;
    return 1;
}
HFONT CreateFontA(int h, int w, int esc, int ori, int weight, DWORD it, DWORD ul, DWORD so, DWORD cs, DWORD op,
                  DWORD cp, DWORD q, DWORD pf, LPCSTR face)
{
    (void)h; (void)w; (void)esc; (void)ori; (void)weight; (void)it; (void)ul; (void)so; (void)cs; (void)op; (void)cp; (void)q; (void)pf; (void)face;
    return (HFONT)2;
}
int SetBkMode(HDC dc, int mode) { (void)dc; (void)mode; return 1; }
COLORREF SetTextColor(HDC dc, COLORREF c) { (void)dc; (void)c; return 0; }
int DrawTextA(HDC dc, LPCSTR s, int n, RECT *r, UINT fmt) { (void)dc; (void)s; (void)n; (void)r; (void)fmt; return 0; }   /* see the header */
BOOL SetRect(RECT *r, int l, int t, int rr, int b) { if (!r) return FALSE; r->left = l; r->top = t; r->right = rr; r->bottom = b; return TRUE; }
BOOL InflateRect(RECT *r, int dx, int dy) { if (!r) return FALSE; r->left -= dx; r->right += dx; r->top -= dy; r->bottom += dy; return TRUE; }
BOOL UpdateLayeredWindow(HWND h, HDC dst, POINT *pos, SIZE *size, HDC src, POINT *srcpos, COLORREF key,
                         BLENDFUNCTION *bf, DWORD flags)
{
    LxOverlay *o = (LxOverlay *)h;
    LxDC *d = (LxDC *)src;
    (void)dst; (void)pos; (void)srcpos; (void)key; (void)bf; (void)flags;
    if (!is_overlay(h) || !d || d->magic != LX_MAGIC_DC || !d->bm || !size) return FALSE;
    if (o->w != d->bm->w || o->h != d->bm->h) {
        free(o->px);
        o->px = (uint32_t *)malloc((size_t)d->bm->w * d->bm->h * 4);
        if (!o->px) { o->w = o->h = 0; return FALSE; }
        o->w = d->bm->w; o->h = d->bm->h;
    }
    memcpy(o->px, d->bm->px, (size_t)o->w * o->h * 4);
    o->serial++;
    return TRUE;
}
int hitz_lx_overlay(const uint32_t **px, int *w, int *h, unsigned *serial)
{
    int i;
    for (i = 0; i < s_novl; i++) {
        LxOverlay *o = s_ovl[i];
        if (o->visible && o->px && o->w > 0 && o->h > 0) {
            *px = o->px; *w = o->w; *h = o->h; *serial = o->serial + (unsigned)i * 0x10000u;
            return 1;
        }
    }
    return 0;
}

/* ---- system ---- */
DWORD SetThreadExecutionState(DWORD flags)
{
    if (!SDL_WasInit(SDL_INIT_VIDEO)) return 0;
    if (flags & (ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED)) SDL_DisableScreenSaver(); else SDL_EnableScreenSaver();
    return ES_CONTINUOUS;
}
void GetSystemInfo(SYSTEM_INFO *si)
{
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    memset(si, 0, sizeof *si);
    si->wProcessorArchitecture = 9;                      /* AMD64 */
    si->dwPageSize = (DWORD)sysconf(_SC_PAGESIZE);
    si->dwNumberOfProcessors = n > 0 ? (DWORD)n : 1;
    si->dwActiveProcessorMask = si->dwNumberOfProcessors >= 64 ? ~(DWORD_PTR)0 : (((DWORD_PTR)1 << si->dwNumberOfProcessors) - 1);
    si->dwAllocationGranularity = 65536;
}
static void ft_of(const struct timeval *tv, FILETIME *f)
{
    unsigned long long t = (unsigned long long)tv->tv_sec * 10000000ull + (unsigned long long)tv->tv_usec * 10ull;
    f->dwLowDateTime = (DWORD)t; f->dwHighDateTime = (DWORD)(t >> 32);
}
BOOL GetProcessTimes(HANDLE p, FILETIME *c, FILETIME *e, FILETIME *k, FILETIME *u)
{
    struct rusage ru;
    (void)p;
    if (getrusage(RUSAGE_SELF, &ru)) return FALSE;
    if (c) memset(c, 0, sizeof *c);
    if (e) memset(e, 0, sizeof *e);
    if (k) ft_of(&ru.ru_stime, k);
    if (u) ft_of(&ru.ru_utime, u);
    return TRUE;
}
typedef struct { DWORD (*fn)(LPVOID); LPVOID arg; } LxWork;
static void *work_main(void *a) { LxWork w = *(LxWork *)a; free(a); w.fn(w.arg); return NULL; }
BOOL QueueUserWorkItem(DWORD (*fn)(LPVOID), LPVOID arg, ULONG flags)
{
    pthread_t t;
    LxWork *w = (LxWork *)malloc(sizeof *w);
    (void)flags;
    if (!w) return FALSE;
    w->fn = fn; w->arg = arg;
    if (pthread_create(&t, NULL, work_main, w)) { free(w); return FALSE; }
    pthread_detach(t);
    return TRUE;
}

/* the A forms of the directory walk, over hitz_linux.c's W ones */
static void find_a(const WIN32_FIND_DATAW *w, WIN32_FIND_DATAA *a)
{
    int i;
    memset(a, 0, sizeof *a);
    a->dwFileAttributes = w->dwFileAttributes;
    a->ftCreationTime = w->ftCreationTime; a->ftLastAccessTime = w->ftLastAccessTime; a->ftLastWriteTime = w->ftLastWriteTime;
    a->nFileSizeHigh = w->nFileSizeHigh; a->nFileSizeLow = w->nFileSizeLow;
    for (i = 0; i < 259 && w->cFileName[i]; i++) a->cFileName[i] = w->cFileName[i] < 0x80 ? (CHAR)w->cFileName[i] : '?';
}
HANDLE FindFirstFileA(LPCSTR pattern, WIN32_FIND_DATAA *fd)
{
    WCHAR wp[1024];
    WIN32_FIND_DATAW w;
    HANDLE h;
    hl_utf8_to16(wp, 1024, pattern);
    h = FindFirstFileW(wp, &w);
    if (h != INVALID_HANDLE_VALUE && fd) find_a(&w, fd);
    return h;
}
BOOL FindNextFileA(HANDLE h, WIN32_FIND_DATAA *fd)
{
    WIN32_FIND_DATAW w;
    if (!FindNextFileW(h, &w)) return FALSE;
    if (fd) find_a(&w, fd);
    return TRUE;
}

/* GetKeyState for the modifiers the renderer asks about (Ctrl / Shift with F12): negative when held. */
short GetKeyState(int vk)
{
    SDL_Keymod m = SDL_GetModState();
    int down = 0;
    switch (vk) {
    case VK_SHIFT:   down = (m & SDL_KMOD_SHIFT) != 0; break;
    case VK_CONTROL: down = (m & SDL_KMOD_CTRL)  != 0; break;
    case VK_MENU:    down = (m & SDL_KMOD_ALT)   != 0; break;
    default: break;
    }
    return down ? (short)0x8000 : 0;
}

/* the game cannot go on: tell the player (a process with no window looks like nothing happened) and end it */
void hitz_linux_fatal(const char *msg)
{
    fprintf(stderr, "[FATAL] %s\n", msg);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "NHL Hitz 2003 Rinkmastered", msg, NULL);
    _exit(1);
}
