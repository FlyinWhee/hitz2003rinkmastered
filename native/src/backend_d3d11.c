/*
 * Direct3D 11 render back end for the NV2A executor (nv2a_backend.h).
 *
 * Project code, not toolkit. Registered from main.c only when RECOMP_D3D11=1;
 * the default stays the executor's own software rasteriser.
 *
 * Everything here runs on the NV2A poll thread, so the window and the device
 * are created lazily on the first callback and window messages are pumped in
 * flip().
 *
 * Environment (all optional):
 *   RECOMP_D3D11_VSYNC=1       present with vsync (default: no vsync, to measure)
 *   RECOMP_D3D11_LOG=1         log every distinct render surface and state seen
 *   RECOMP_FB_DUMP=<prefix>    with RECOMP_FB_WINDOW_DUMP_EVERY=<n>: dump the
 *                              presented image as <prefix>d3d_<k>.bmp
 *
 * Render targets: a title renders into several surfaces (two display buffers,
 * offscreen targets). Each distinct colour address gets its own D3D11 texture;
 * flip() presents the largest one used since the previous flip.
 */
#define COBJMACROS
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "hitz_defaults.h"
#include "hitz_menu.h"
#include "hitz_home.h"   /* the data folder: %LOCALAPPDATA% or a portable install */
#include "hitz_glyphs.h"
#include "hitz_brand.h"
#include "hitz_pads.h"
#include "hitz_report.h"   /* F12 bug reports (zip) */
#include <windows.h>
#include <tlhelp32.h>
#include <dbghelp.h>      /* types only (RECOMP_FLIPTIME_PROF); dbghelp.dll is loaded at run time */
#include <d3d11.h>
#include <dxgi.h>
#include "d3d11_device.h"
#include <d3dcompiler.h>
#ifndef HITZ_LINUX
#include <wincodec.h>     /* texture replacement pack (WIC decodes the PNG/BMP files) */
#else
typedef void IWICImagingFactory;   /* Linux: packs decode with native/linux-dxvk/hitz_png.c (PNG only) */
uint32_t *hitz_png_load(const char *path, int *w, int *h);
#endif
#include <ctype.h>
#include <math.h>         /* fabsf (widescreen 2D test): without it C assumes an int-returning function */
#include <pdh.h>          /* title-bar GPU %: types only; pdh.dll is loaded at run time */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nv2a_backend.h"
#include "nv2a_pbx.h"        /* project: combiner state for batches that have it */
#include "nv2a_surface_formats.h"
#include "shader_cache_format.h"
#include "hitz_ice_textures.h"   /* content hashes of the rink's ice textures */
#include "texture_memory_hash.h"  /* XXH3: the key of a mod's replacement textures */
#ifdef XRDBG
#include "hitz_debug_banner.h"
#endif

/* Graphics thread (RECOMP_GFX_THREAD, on by default): the executor only records each draw, clear, flip and
 * blit; this back end's own thread replays them. s_async says so; while a recorded draw is replayed the
 * batch's extra state is s_wx (the executor's copy is overwritten as soon as it moves on). */
static int s_async;
static volatile LONG s_dev_ready;     /* the graphics thread has made the window and device */
static const Nv2aBatchExt *s_wx;
static uint32_t s_wformat;
static uint32_t surface_color_format(void)
{ return s_async ? s_wformat : nv2a_pbx_surface_color_format(); }
static const Nv2aBatchExt *pbx_cur(void) { return s_async ? s_wx : (nv2a_pbx_current)(); }
#define nv2a_pbx_current() pbx_cur()

/* keyboard.h (toolkit input library): keys reach the title through these. */
extern void xbox_InputKeySet(int vk, int down);
extern void xbox_InputKeysClear(void);

#define MAX_RT 16

typedef struct {
    uint32_t va, w, h, zeta_va;
    uint32_t color_format, bytes_per_pixel;
    DXGI_FORMAT dxgi_format;
    ID3D11Texture2D        *tex;
    ID3D11RenderTargetView *rtv;
    uint32_t uses;               /* clears + draws since the last flip */
    ID3D11Texture2D        *dtex;    /* depth/stencil, created on first use */
    ID3D11DepthStencilView *dsv;
    ID3D11ShaderResourceView *srv;   /* when sampled as a texture */
    ID3D11Texture2D        *mtex;    /* F1 anti-aliasing: the multisampled surface that is drawn to; */
    ID3D11RenderTargetView *mrtv;    /*   tex above is its resolved, single-sample copy */
    uint8_t ms, dirty;               /* drawn with MSAA / drawn to since the last resolve */
    uint8_t snap;                    /* the game's copy of the screen (be_blit), held or faded over a cut */
} RenderTarget;
static void rt_resolve(RenderTarget *r);
static void kit_flush(void);       /* a mod's menu frame layer, laid over its picture */
static int s_kit_fresh = 1;                  /* the next tile starts an empty layer */
static RenderTarget *s_asp_last;

/* Small cache of D3D11 state objects keyed by a memcmp-able struct. */
#define MAX_STATES 256
typedef struct {
    int n;
    struct { uint8_t key[48]; void *obj; } e[MAX_STATES];
} StateCache;

static struct {
    int inited, failed;
    HWND hwnd;
    ID3D11Device *dev;
    ID3D11DeviceContext *ctx;
    IDXGISwapChain *swap;
    ID3D11Texture2D *back;
    uint32_t swap_w, swap_h;
    RenderTarget rt[MAX_RT];
    int nrt;
    int vsync, log;
    uint32_t last_clear;
    ID3D11VertexShader *vs;
    ID3D11PixelShader  *ps;
    ID3D11InputLayout  *layout;
    ID3D11Buffer       *vb, *cb;
    uint32_t vb_off;
    /* register-combiner path (d3d11_rc.hlsl): opt-in: RECOMP_D3D11_RC=1 turns it on */
    ID3D11VertexShader *vs_rc;
    ID3D11PixelShader  *ps_rc;
    ID3D11InputLayout  *layout_rc;
    ID3D11Buffer       *xvb, *cb_rc;
    ID3D11ShaderResourceView *white;
    uint32_t xvb_off, rc_draws;
    int rc_ok;
    StateCache blend, depth, raster;
    uint32_t draws, tris, zlog;
    uint32_t flips;
    int      hash_every_use;
    DWORD t0;
    const char *dump_prefix;
    uint32_t dump_every, dump_n;
} g;

#ifdef XRDBG
#include "xrdbg.h"
uint64_t hitz_flip_count(void) { return (uint64_t)g.flips; }   /* hitz_debug.c: frames presented */
#define HITZ_NOTE_EXIT(w) xrdbg_note_exit(w)
#else
#define HITZ_NOTE_EXIT(w) ((void)0)
#endif

#include "d3d11_bind_cache.h"
#include "d3d11_draw_batch.h"

static void logf_(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fputs("[D3D11] ", stderr);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

static uint64_t qpc_us(void);
static uint64_t s_ring_map_us,s_ring_copy_us,s_ring_bytes;
static uint64_t s_tex_upload_us,s_tex_create_n,s_tex_grow_n,s_pxhash_us,s_pxhash_n,s_pxhash_skip_n;
static int work_timing_on(void)
{
    static int on=-1;
    if(on<0){const char *v=getenv("RECOMP_RENDER_TIMING");on=v && atoi(v)!=0;}
    return on;
}

/* RECOMP_KEYLOG: every key press and release in the game window, with the
 * seconds since the process started and the pad button it stands for (the
 * keyboard map in tools/xboxrecomp/src/input/keyboard.c). A person's play
 * session then becomes timings for scripted runs (RECOMP_PAD_LIVE lines). */
static const char *keylog_button(int vk)
{
    switch (vk) {
    case VK_RETURN: return "start";  case VK_BACK: return "back";
    case VK_UP: return "up";         case VK_DOWN: return "down";
    case VK_LEFT: return "left";     case VK_RIGHT: return "right";
    case 'Z': return "a"; case 'X': return "b"; case 'C': return "x"; case 'V': return "y";
    case 'Q': return "white"; case 'E': return "black";
    case '1': return "lt"; case '3': return "rt";
    case 'W': return "lup"; case 'S': return "ldown"; case 'A': return "lleft"; case 'D': return "lright";
    case 'I': return "rup"; case 'K': return "rdown"; case 'J': return "rleft"; case 'L': return "rright";
    default: return "-";
    }
}

static void keylog(int vk, int down)
{
    static int on = -1;
    FILETIME created, x1, x2, x3, now;
    if (on < 0)
        on = getenv("RECOMP_KEYLOG") != NULL;
    if (!on)
        return;
    GetProcessTimes(GetCurrentProcess(), &created, &x1, &x2, &x3);
    GetSystemTimeAsFileTime(&now);
    {
        ULARGE_INTEGER c, n;
        c.LowPart = created.dwLowDateTime; c.HighPart = created.dwHighDateTime;
        n.LowPart = now.dwLowDateTime;     n.HighPart = now.dwHighDateTime;
        fprintf(stderr, "[KEYLOG] t=%.3f %s vk=0x%02X pad=%s\n",
                (double)(n.QuadPart - c.QuadPart) / 1e7, down ? "down" : "up  ",
                vk, keylog_button(vk));
        fflush(stderr);
    }
}

static int aspect_on(void);
static int s_fs;                    /* borderless fullscreen is on */
static int f11_on(void);
static void toggle_fullscreen(HWND h);
static void user_toggle_fullscreen(HWND h);
static int want_fullscreen_at_start(void);
static void aspect_on_size(void);
static int aspect_window(void);
static void aspect_sizing(HWND h, int edge, RECT *rc);
static void aspect_minmax(HWND h, MINMAXINFO *mm);
static void aspect_poschanging(HWND h, WINDOWPOS *p);

/* ---- ESC: "Do you want to quit?" overlay ----------------------------------
 * A layered, non-activating popup owned by the game window, sized to its client
 * area: the game keeps drawing underneath, dimmed. While it is up the keyboard
 * goes to the overlay, not the game. ESC opens it (and closes it again); Left /
 * Right / Tab choose, Enter or Space confirms, Y quits, N closes; the mouse works
 * too. The pad is not read here, so a controller still reaches the game. */
static int s_q_active, s_q_sel;            /* sel: 0 = No (default), 1 = Yes */
static HWND s_q_hwnd;
static RECT s_q_btn[2];                    /* No, Yes, in overlay client coordinates */
static int s_q_cw, s_q_ch, s_q_ox, s_q_oy; /* what was last drawn */

/* ---- F1: settings menu ------------------------------------------------------
 * The same layered overlay window as the quit prompt, in another mode, and the same pause
 * (clocks, vblank thread, flips and sound all stop while it is open). Up/Down choose a
 * line, Left/Right (or Enter) change it, Esc or F1 close it; the mouse works too. Choices
 * are saved at once in %LOCALAPPDATA%\NHLHitz2003\settings.ini, [display]:
 *   resolution_scale = 1..5   internal resolution, a multiple of the Xbox's 640x480
 *   vsync, anisotropy (1, 2, 4, 8, 16), fullscreen (see want_fullscreen_at_start) */
static int s_scale = 1;           /* internal resolution: 1..5 x the Xbox's 640x480 */
static int s_scale_applied = 1;   /* the scale the render targets in g.rt were made at */
static float s_scale_f = 1.0f;    /* the factor that setting gives (Auto: display height / 480, at most 1080 / 480) */
static int s_aniso = 1;           /* anisotropic filtering: 1 (off), 2, 4, 8, 16 */
static int s_set_active, s_set_sel, s_set_armed;
static int s_set_style;                      /* 0: the F1 menu, 1: the in-game screen (hitz_menu.c) */
static volatile LONG s_menu_request;         /* set by the pause-menu hook (recomp_manual.c) */
extern volatile int nhl_input_block;           /* usb_gamepad.c override: the game sees neutral pads */
static int s_pad_valid, s_unblock_wait;   /* controller 1 driving the overlay / waiting for its buttons to be released */
static DWORD s_unblock_t;
static int s_ztex_flush;          /* zeta_as_texture: drop its cached copies */
static void rt_reset_all(void);
static void ssao_reset(void);
static int s_msaa = 1;            /* F1 anti-aliasing: 1 (off), 2, 4, 8 samples */
static int s_msaa_applied = 1;
static int s_stretch;             /* F1 "Stretch image": fill the window instead of the 4:3 shape */
static int s_fpsi;                /* F1 "Frame Rate": index into SET_FPS_HZ */
static int s_present_override = -1;
static int s_hires = 1;           /* F1 "Hi-res textures" (settings.ini [textures] enabled) */
static int s_cat_on[6] = { 1, 1, 1, 1, 1, 1 };   /* [5]: the active mod's textures, always on */   /* texture pack folders rink, logos, jerseys, glow, other (config.exe Textures tab) */
static int s_tex_flush;           /* re-check every cached texture against the pack */
static unsigned s_pack_hits[6];   /* replacements loaded per kind (log); [5]: the active mod (pack category 5) */
static void pack_init(void);
static int pack_installed(void);
static const unsigned SET_FPS_HZ[6] = { 30, 60, 120, 144, 240, 0 };   /* zero disables presentation pacing */
extern void xbox_set_vblank_hz(unsigned hz);   /* kernel_bridge.c override: the display rate the game sees */

/* The most samples (up to the chosen number) the card supports for both the colour and depth formats. */
static int msaa_effective(void)
{
    static int cache[9], done[9];
    int want = s_msaa, n;
    if (want <= 1 || !g.dev) return 1;
    if (want > 8) want = 8;
    if (done[want]) return cache[want];
    for (n = want; n > 1; n >>= 1) {
        UINT qc = 0, qd = 0;
        ID3D11Device_CheckMultisampleQualityLevels(g.dev, DXGI_FORMAT_B8G8R8A8_UNORM, (UINT)n, &qc);
        ID3D11Device_CheckMultisampleQualityLevels(g.dev, DXGI_FORMAT_D24_UNORM_S8_UINT, (UINT)n, &qd);
        if (qc > 0 && qd > 0) break;
    }
    done[want] = 1; cache[want] = n < 1 ? 1 : n;
    return cache[want];
}

#define SET_ITEMS 25
enum { IT_RES, IT_FS, IT_WIDE, IT_STRETCH, IT_VSYNC, IT_FPS, IT_AA, IT_ANISO, IT_ICE, IT_PAA, IT_SHARP, IT_COLOR, IT_SSAO, IT_BLOOM, IT_HAZE, IT_SHEEN, IT_SCRATCH, IT_RBLUR, IT_HIRES, IT_INTRO, IT_HUD, IT_TRIVIA, IT_SLEEVE, IT_CLOSE, IT_QUIT, IT_WEAR, IT_PORTRAIT, IT_NOINTRO, IT_MODELS, IT_CUTS };   /* IT_WEAR and after: in-game screen only, not F1's */

static volatile LONG s_bugcap_req;          /* F12: a bug capture (bugcap_frame) */
static volatile LONG s_site_req;            /* Ctrl+F12: a website pair (1); Ctrl+Shift+F12: start / stop a clip (2) */

static int cfg_path(char *out, size_t n)
{
    char base[MAX_PATH];
    if (!hitz_base_a(base, sizeof base) || strlen(base) > MAX_PATH - 40)
        return 0;
    snprintf(out, n, "%s\\NHLHitz2003", base);
    CreateDirectoryA(out, NULL);
    snprintf(out, n, "%s\\NHLHitz2003\\settings.ini", base);
    return 1;
}

static int cfg_get(const char *key, int def)
{
    char path[MAX_PATH];
    return cfg_path(path, sizeof path) ? (int)GetPrivateProfileIntA("display", key, def, path) : def;
}

static void cfg_put(const char *key, int v)
{
    char path[MAX_PATH], val[16];
    if (!cfg_path(path, sizeof path)) return;
    snprintf(val, sizeof val, "%d", v);
    WritePrivateProfileStringA("display", key, val, path);
}

static int cfg_get_s(const char *sec, const char *key, int def)
{
    char path[MAX_PATH];
    return cfg_path(path, sizeof path) ? (int)GetPrivateProfileIntA(sec, key, def, path) : def;
}

/* The tester keys -- F12's bug report (and its 5-second frame ring), Ctrl+F12 / Ctrl+Shift+F12's captures: on in
 * developer and test builds (HITZ_TEST_BUILD: the app's RC and preview builds, tool/build.py's TEST_BUILD), off in a
 * release. Anyone can turn them on (or off) for a run: [debug] bug_reports=1 in settings.ini, the environment
 * RINKMASTERED_BUG_REPORTS=1 (Steam launch options on Linux: RINKMASTERED_BUG_REPORTS=1 %command%), or --bug-reports
 * on the game's command line; later ones win. Decided once, at the first ask. */
static void clips_key(int shift, int ctrl);    /* hitz_clips_render.h */
static int dev_keys(void)
{
    static int v = -1;
    if (v < 0) {
        const char *e, *why;
        int c;
#if !defined(HITZ_PLAYER_BUILD) || defined(HITZ_TEST_BUILD)
        v = 1; why = "a test build";
#else
        v = 0; why = "a release";
#endif
        if ((c = cfg_get_s("debug", "bug_reports", -1)) >= 0) { v = c != 0; why = "settings.ini [debug] bug_reports"; }
        if ((e = getenv("RINKMASTERED_BUG_REPORTS")) && *e) { v = atoi(e) != 0; why = "RINKMASTERED_BUG_REPORTS"; }
        if (strstr(GetCommandLineA(), "--bug-reports")) { v = 1; why = "--bug-reports"; }
        fprintf(stderr, "[REPORT] bug reports (F12) %s: %s\n", v ? "on" : "off", why);
    }
    return v;
}

static void cfg_put_s(const char *sec, const char *key, int v)
{
    char path[MAX_PATH], val[16];
    if (!cfg_path(path, sizeof path)) return;
    snprintf(val, sizeof val, "%d", v);
    WritePrivateProfileStringA(sec, key, val, path);
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static void video_log_state(const char *event);

/* ---- Widescreen -------------------------------------------------------------------------------
 * The game builds every perspective matrix in one function (0x23E70) from a vertical FOV and an
 * aspect ratio, and always passes 4:3. recomp_manual.c hooks its entry and substitutes the aspect
 * published here, which widens the horizontal view (Hor+) without changing the vertical one.
 * The renderer then makes the 4:3-shaped display surfaces wider by the same factor, so the
 * horizontally squeezed image comes back at full resolution. 2D (HUD, menus) is handled separately.
 * settings.ini [display] widescreen: 0 off (4:3), 1 auto (the widest of 16:9 / 16:10 that fits the
 * monitor), 2 16:9, 3 16:10. Wider shapes (21:9) were dropped for 1.0 (user, 2026-12-12): a 21:9
 * monitor gets 16:9 with bars; an old saved 4 reads as auto. */
static int s_wide = 1;
/* HUD at the edges, settings.ini [display] hud_edges (0 off: the HUD stays in the 4:3 middle). In wide
 * match frames the team boxes and boost meters keep their 4:3 distance from the screen edges. */
static int s_hud_edges = 1;
/* Post-processing after scaling, settings.ini [post]: FXAA (fxaa 0/1), contrast-adaptive sharpening
 * (sharpen 0 off, 1 low, 2 medium, 3 high) and a subtle grade (color 0 original, 1 vivid). */
static int s_pp_fxaa = 1, s_pp_sharp = 0, s_pp_color = 0;
static int s_ssao = 1;   /* ambient occlusion: 0 off, 1 low, 2 high */
static int s_wear = 1;   /* ice wear: what the skaters do live (short-lived cuts, stop scrapes, crease scuffs, wear where play has been) */
static int s_models = 1;           /* players and crowd: 0 the game's models by size on screen, 1 always the full ones */
static int s_wipes = 1;            /* between replay shots: 1 the game's wipes, 2 a crossfade, 0 the freeze without its depth (wipe_state) */
int hitz_model_detail(void) { return s_models; }      /* recomp_manual.c model_detail */
static int s_bloom = 1, s_haze = 1, s_sheen = 1, s_scratches = 1, s_rblur = 1;   /* reflections: 0 sharp, 1 soft, 2 softer */   /* bloom: 0 off, 1 low; arena haze: 0 off, 1 on */
static int post_any(void) { return s_pp_fxaa || s_pp_sharp || s_pp_color; }
/* Enhanced ice, settings.ini [ice] mode (0 original, 1 enhanced). Strength and scale are tuning
 * values (RECOMP_ICE_STRENGTH, RECOMP_ICE_SCALE). */
static int s_ice_mode = 0;   /* experimental: default Original */
static float s_ice_strength = 1.0f, s_ice_scale = 3.0f;
static int s_ice_dbg_live;   /* RECOMP_DEBUG_HIDE file token I<n>: ice debug view */
static float s_wsx_want = 1.0f;      /* horizontal widening the current setting asks for */
static float s_wsx_applied = 1.0f;   /* the widening the render targets in g.rt were made with */
static volatile float s_ws_aspect;   /* aspect the game's projection uses now; 0 until the first frame */
/* RECOMP_WS_TRACE=<file>: when the file appears, the next frame's draws are logged once ([DLOG]
 * lines plus the widescreen 2D decision) and the file is deleted. Costs nothing otherwise. */
static uint32_t s_ws_trace_flip;

static float ws_monitor_aspect(void)
{
    MONITORINFO mi;
    POINT origin = { 0, 0 };
    HMONITOR m = g.hwnd ? MonitorFromWindow(g.hwnd, MONITOR_DEFAULTTONEAREST)
                        : MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
    memset(&mi, 0, sizeof mi);
    mi.cbSize = sizeof mi;
    if (m && GetMonitorInfoA(m, &mi) && mi.rcMonitor.bottom > mi.rcMonitor.top)
        return (float)(mi.rcMonitor.right - mi.rcMonitor.left) / (float)(mi.rcMonitor.bottom - mi.rcMonitor.top);
    return 16.0f / 9.0f;
}

static float ws_target_aspect(void)
{
    float a;
    switch (s_wide) {
    case 0: return 4.0f / 3.0f;
    case 2: a = 16.0f / 9.0f; break;
    case 3: a = 16.0f / 10.0f; break;
    default:                                          /* auto: the widest supported shape that fits */
        a = ws_monitor_aspect();
        if (a >= 16.0f / 9.0f - 0.01f) return 16.0f / 9.0f;
        if (a >= 16.0f / 10.0f - 0.01f) return 16.0f / 10.0f;
        return 4.0f / 3.0f;                           /* 4:3, 5:4 and anything between: no widening */
    }
    return a;
}

/* Once per frame and on a settings change; render targets follow at the next draw. */
static void ws_update(void) { s_wsx_want = ws_target_aspect() * 0.75f; }

/* The aspect the presented image has: 4:3 widened by what the render targets were made with. */
static float ws_present_aspect(void) { return (4.0f / 3.0f) * s_wsx_applied; }

/* Only the game's 4:3 display surfaces are widened; render-to-texture targets keep their shape. */
static UINT rt_phys_w(uint32_t w, uint32_t h)
{
    if (s_wsx_applied > 1.0f && w >= 640u && w * 3u == h * 4u)
        return (UINT)((float)w * s_scale_f * s_wsx_applied + 0.5f);
    return (UINT)((float)w * s_scale_f + 0.5f);
}
static UINT rt_phys_h(uint32_t h) { return (UINT)((float)h * s_scale_f + 0.5f); }

/* Decided once, the first time either the game or the renderer asks: the front end builds its
 * projection a single time at start-up (stored at 0x359760), before the renderer's first frame, so
 * the aspect must already be known then and must not drift afterwards ("Auto" is not re-measured;
 * a change in F1 widens gameplay at once, the front end after a restart). */
static volatile LONG s_ws_init;
static void ws_init_once(void)
{
    if (InterlockedCompareExchange(&s_ws_init, 1, 0) != 0) return;
    s_wide = cfg_get("widescreen", ENH_WIDESCREEN);
    if (getenv("RECOMP_WIDESCREEN")) s_wide = atoi(getenv("RECOMP_WIDESCREEN"));
    s_wide = s_wide == 4 ? 1 : clampi(s_wide, 0, 3);   /* 4 was 21:9 (dropped): auto */
    ws_update();
    s_ws_aspect = s_wsx_want > 1.0f ? (4.0f / 3.0f) * s_wsx_want : 0.0f;
}

/* recomp_manual.c, sub_00023E70_enter: the aspect to build 4:3 projections with (0: leave them). */
float hitz_widescreen_aspect(void) { ws_init_once(); return s_ws_aspect; }

/* The hook widened the gameplay camera: frames near this one have wide 3D, so only flat 2D is
 * squeezed. Frames without it (menus) are squeezed whole, pillarboxing them as one 4:3 picture. */
static volatile uint32_t s_ws_cam_flip;
static volatile LONG s_ws_cam_seen;
void hitz_widescreen_note_camera(void) { s_ws_cam_flip = g.flips; s_ws_cam_seen = 1; }
static int ws_wide_frame(void) { return s_ws_cam_seen && g.flips - s_ws_cam_flip <= 3u; }
/* recomp_manual.c, sub_00037210_enter: is the picture being drawn wide right now (cull wide)? */
int hitz_widescreen_frame_wide(void) { return s_wsx_applied > 1.0f && ws_wide_frame(); }

/* Wide menus. A menu frame is normally one 4:3 picture, pillarboxed. On the main menu (see
 * hitz_ws_menu_screen() for the other screens) the shared backdrop (bg.fng) is laid out for the wide screen instead: the black
 * base fills the width, the swoop (BACKGROUND.tga: the arc down the left edge and its glow along the
 * bottom) is drawn in two strips (the arc at its size pinned to the left edge, the glow's tail spread
 * to the right edge), draws parked outside the 4:3 picture stay out of sight, and every flat draw
 * moves to its own side's edge:
 * centred in the right half of the 4:3 picture (the slider, its movie, the menu list) right, in the
 * left half (the title, the button prompts) left. 3D models (the main menu's helmet) stay in the
 * middle, between the two, scaled up (ws_menu_model). [display] wide_menus=0 turns it off. */
#define WS_FE_SWOOP 1                 /* BACKGROUND.tga */
#define WS_FE_BLACK 2                 /* polygon_black.tga: the base and the game's black panels */
#define WS_FE_SLIDER 3                /* D_Slider.tga: the frame on the backdrop's right (its movie inside) */
#define WS_SWOOP_CUT 300.0f           /* where the swoop's arc ends and its glow's tail starts (640 wide) */
#define WS_MENU_MID 320.0f            /* a draw centred at or past this belongs to the right */
static int s_ws_menu;                 /* 1: the main menu's wide layout; 2: the backdrop only */
static uint32_t s_ws_swoop_flip;      /* the last frame the swoop was drawn on */
static uint32_t s_ws_movie_flip;      /* the last frame a full-screen movie was drawn on (full_movie_tex) */
static int s_ws_movie_seen;
static int s_ws_pass;                 /* 1..3 while the swoop is drawn in strips (left, middle, right) */
static int ws_fe_kind(uint64_t ph)
{
    if (ph == 0x6AEEF91CCCD8583Bull) return WS_FE_SWOOP;
    if (ph == 0x83B4D963B3793FD1ull) return WS_FE_BLACK;
    if (ph == 0xB37CE437692B5BACull) return WS_FE_SLIDER;
    return 0;
}
static int ws_menu_on(void)
{
    static int on = -1;
    if (on < 0) on = cfg_get("wide_menus", 1) != 0;
    if (!on || !s_ws_menu || s_wsx_applied <= 1.0f || ws_wide_frame()) return 0;
    if (s_ws_movie_seen && g.flips - s_ws_movie_flip <= 1u) return 0;
    return s_ws_menu == 1 || g.flips - s_ws_swoop_flip <= 1u;
}
/* recomp_manual.c, at every menu package the game loads (full screens and the ones it loads over them,
 * like Choose Teams over the main menu). The main menu has its wide layout; every other screen gets the
 * backdrop only: while the swoop is on screen it is drawn wide and the screen's own
 * content stays centred, as made for 4:3 (tables, team pickers). The help pages (H_*, AAA_*) open over a
 * screen and leave its mode alone. */
void hitz_ws_menu_screen(const char *name)
{
    if (!_strnicmp(name, "H_", 2) || !_strnicmp(name, "AAA_", 4)) return;
    s_ws_menu = !_stricmp(name, "mainmenu.fng") ? 1 : 2;
}
/* the clip-space x range [a, b] a swoop strip is cut to, and the squeeze and shift it is drawn with:
 * strip 1 the arc, at its size, pinned to the left edge; strip 2 the glow's tail (it tapers all the way
 * to the corner, never flat, so no column of it can be stretched alone) spread evenly to the right edge */
static void ws_swoop_pass(int pass, float *sq, float *off, float *a, float *b)
{
    float s = 1.0f / s_wsx_applied, cl = -1.0f + WS_SWOOP_CUT / 320.0f * s;
    if (pass == 1) { *sq = s; *off = -(1.0f - s); *a = -1.0f; *b = cl; }
    else {
        float x0 = WS_SWOOP_CUT / 320.0f - 1.0f;
        *sq = (1.0f - cl) / (1.0f - x0); *off = 1.0f - *sq; *a = cl; *b = 1.0f;
    }
}

/* Render Scale "Auto" (the default): render as many lines as the monitor has, so the picture maps
 * 1:1 to the screen, up to 1080 lines (a factor of 2.25; user, 2026-12-12): a 1440p or 4K panel
 * scales a 1080-line image up. 1x-5x stay available for more. */
#define AUTO_SCALE_MAX_LINES 1080
static float match_display_factor(void)
{
    MONITORINFO mi;
    POINT origin = { 0, 0 };
    HMONITOR m = g.hwnd ? MonitorFromWindow(g.hwnd, MONITOR_DEFAULTTONEAREST)
                        : MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
    int h;
    memset(&mi, 0, sizeof mi);
    mi.cbSize = sizeof mi;
    if (!m || !GetMonitorInfoA(m, &mi)) return 2.0f;
    h = mi.rcMonitor.bottom - mi.rcMonitor.top;
    if (h > AUTO_SCALE_MAX_LINES) h = AUTO_SCALE_MAX_LINES;
    return h > 480 ? (float)h / 480.0f : 1.0f;
}
static float scale_target(void) { return s_scale > 0 ? (float)s_scale : match_display_factor(); }

static void settings_load(void)
{
    const char *e = getenv("RECOMP_D3D11_SCALE");
    int a;
    s_scale = clampi(cfg_get("resolution_scale", ENH_SCALE), 0, 5);
    if (e && *e) s_scale = clampi(atoi(e), 0, 5);
    s_scale_f = scale_target();
    s_scale_applied = s_scale;
    a = cfg_get("msaa", 1 << ENH_MSAA_I);   /* every default here: the Enhanced presentation (hitz_defaults.h) */
    if (getenv("RECOMP_D3D11_MSAA")) a = atoi(getenv("RECOMP_D3D11_MSAA"));
    s_msaa = a >= 8 ? 8 : a >= 4 ? 4 : a >= 2 ? 2 : 1;
    s_msaa_applied = s_msaa;
    s_stretch = cfg_get("stretch", ENH_STRETCH) != 0;
    s_hud_edges = cfg_get("hud_edges", ENH_HUD_EDGES) != 0;
    ws_init_once();
    s_pp_fxaa = cfg_get_s("post", "fxaa", ENH_FXAA) != 0;
    s_pp_sharp = clampi(cfg_get_s("post", "sharpen", ENH_SHARPEN), 0, 3);
    s_pp_color = cfg_get_s("post", "color", ENH_COLOR) != 0;
    s_ssao = clampi(cfg_get_s("post", "ssao", ENH_SSAO), 0, 2);
    s_bloom = clampi(cfg_get_s("post", "bloom", ENH_BLOOM), 0, 1);
    s_haze = clampi(cfg_get_s("post", "haze", ENH_HAZE), 0, 1);
    s_sheen = clampi(cfg_get_s("post", "sheen", ENH_SHEEN), 0, 1);
    s_wipes = clampi(cfg_get("wipes", 1), 0, 2);
    s_models = clampi(cfg_get("model_detail", ENH_MODELS), 0, 1);
    if (getenv("RECOMP_MODEL_DETAIL")) s_models = clampi(atoi(getenv("RECOMP_MODEL_DETAIL")), 0, 1);   /* test override, not saved */
    s_scratches = clampi(cfg_get_s("post", "scratches", ENH_SCRATCHES), 0, 1);
    s_wear = clampi(cfg_get_s("post", "wear", ENH_WEAR), 0, 1);
    if (getenv("RECOMP_SCRATCHES")) s_scratches = clampi(atoi(getenv("RECOMP_SCRATCHES")), 0, 1);   /* test override, not saved */
    if (getenv("RECOMP_WEAR")) s_wear = clampi(atoi(getenv("RECOMP_WEAR")), 0, 1);   /* test override, not saved */
    s_rblur = clampi(cfg_get_s("post", "reflections", ENH_REFLECTIONS), 0, 4);
    if (getenv("RECOMP_REFLECTIONS")) s_rblur = clampi(atoi(getenv("RECOMP_REFLECTIONS")), 0, 4);   /* test override, not saved */
    s_ice_mode = cfg_get_s("ice", "mode", ENH_ICE) != 0;
    if (getenv("RECOMP_ICE_STRENGTH")) s_ice_strength = (float)atof(getenv("RECOMP_ICE_STRENGTH"));
    if (getenv("RECOMP_ICE_SCALE")) s_ice_scale = (float)atof(getenv("RECOMP_ICE_SCALE"));
    {   /* the game's frame rate is the rate of the display it is told it has; saved as that number of hertz */
        const char *present = getenv("RECOMP_PRESENT_HZ");
        int hz = present ? atoi(present) : cfg_get("frame_rate", (int)SET_FPS_HZ[ENH_FPS_I]), i, best = 0, bd = 1 << 30;
        s_present_override = present ? (atoi(present) > 0 ? atoi(present) : 0) : -1;
        if (hz >= 360) hz = 0; /* legacy "uncapped up to 360" setting */
        for (i = 0; i < 6; i++)
            if (abs((int)SET_FPS_HZ[i] - hz) < bd) { bd = abs((int)SET_FPS_HZ[i] - hz); best = i; }
        s_fpsi = best;
        if (SET_FPS_HZ[best] && SET_FPS_HZ[best] != 60) xbox_set_vblank_hz(SET_FPS_HZ[best]);
    }
    a = cfg_get("anisotropy", 1 << ENH_ANISO_I);
    if (getenv("RECOMP_D3D11_ANISO")) a = atoi(getenv("RECOMP_D3D11_ANISO"));
    s_aniso = a >= 16 ? 16 : a >= 8 ? 8 : a >= 4 ? 4 : a >= 2 ? 2 : 1;
    if (!getenv("RECOMP_D3D11_VSYNC"))
        g.vsync = cfg_get("vsync", 1) != 0;   /* smart default: VSync on */
    {   /* hi-res texture pack: the master switch and one switch per kind of texture */
        static const char *const k[5] = { "rink", "logos", "jerseys", "glow", "other" };
        int i;
        s_hires = cfg_get_s("textures", "enabled", ENH_HIRES) != 0;
        for (i = 0; i < 5; i++) s_cat_on[i] = cfg_get_s("textures", k[i], 1) != 0;
        pack_init();
    }
    video_log_state("startup");
}

static const char *const SET_LABEL[SET_ITEMS] = {
    "Render Scale", "Fullscreen", "Widescreen", "Stretch image", "VSync", "Frame Rate", "Anti-aliasing", "Anisotropic filter", "Ice", "Post-AA (FXAA)", "Sharpening", "Color", "Ambient occlusion", "Bloom", "Arena haze", "Ice sheen", "Ice scratches", "Reflections", "Hi-res textures", "Fast boot screens", "HUD at the edges", "Skip trivia", "Sleeve numbers", "Close menu", "Quit game" };
static const char *const SET_RES[6] = {
    "Auto", "1x  640x480 (Native)", "2x  1280x960", "3x  1920x1440",
    "4x  2560x1920", "5x  3200x2400" };
static const char *const SET_OFFON[2] = { "Off", "On" };
static const char *const SET_ANISO[5] = { "Off", "2x", "4x", "8x", "16x" };
static const char *const SET_STRETCH[2] = { "Off (4:3)", "On (fills window)" };
static const char *const SET_SHARP[4] = { "Off", "Low", "Medium", "High" };
static const char *const SET_COLOR[2] = { "Original", "Vivid" };
static const char *const SET_ICE[2] = { "Original", "Enhanced" };
static const char *const SET_WIDE[4] = { "Off (4:3)", "Auto (display)", "16:9", "16:10" };
static const char *const SET_FPS[6] = { "30", "60 (original)", "120", "144", "240", "Uncapped" };
static const char *const SET_AA[4] = { "Off", "2x MSAA", "4x MSAA", "8x MSAA" };

/* Hi-res textures cannot be used without a pack, or at Render Scale 1x (native): that row is dark and skipped */
static int set_disabled(int i)
{
    return i == IT_HIRES && (!pack_installed() || s_scale_f < 2.0f);
}

static int set_count(int i)
{
    switch (i) {
    case IT_RES: return 6;
    case IT_ANISO: return 5;
    case IT_WIDE: return 4;
    case IT_FPS: return 6;
    case IT_AA: return 4;
    case IT_FS: case IT_STRETCH: case IT_VSYNC: case IT_PAA: case IT_COLOR: case IT_ICE: case IT_HUD: case IT_TRIVIA: case IT_SLEEVE: return 2;
    case IT_INTRO: return 3;
    case IT_SHARP: return 4;
    case IT_SSAO: return 3;
    case IT_BLOOM: case IT_HAZE: case IT_SHEEN: case IT_SCRATCH: case IT_WEAR: case IT_PORTRAIT: case IT_NOINTRO: case IT_MODELS: case IT_CUTS: return 2;
    case IT_RBLUR: return 5;
    case IT_HIRES: return set_disabled(IT_HIRES) ? 0 : 2;
    }
    return 0;
}

static int set_get(int i)
{
    switch (i) {
    case IT_RES: return s_scale;
    case IT_FS: return s_fs ? 1 : 0;
    case IT_WIDE: return s_wide;
    case IT_PAA: return s_pp_fxaa;
    case IT_ICE: return s_ice_mode;
    case IT_SHARP: return s_pp_sharp;
    case IT_COLOR: return s_pp_color;
    case IT_SSAO: return s_ssao;
    case IT_BLOOM: return s_bloom;
    case IT_HAZE: return s_haze;
    case IT_SHEEN: return s_sheen;
    case IT_SCRATCH: return s_scratches;
    case IT_WEAR: return s_wear;
    case IT_MODELS: return s_models;
    case IT_CUTS: return s_wipes == 2;
    case IT_RBLUR: return s_rblur;
    case IT_INTRO: { int v = cfg_get_s("startup", "fast_intro", ENH_FAST_INTRO); return v < 0 ? 0 : v > 2 ? 2 : v; }
    case IT_STRETCH: return s_stretch ? 1 : 0;
    case IT_HUD: return s_hud_edges;
    case IT_SLEEVE: return cfg_get("sleeve_numbers", ENH_SLEEVES) ? 1 : 0;
    case IT_PORTRAIT: return cfg_get("portraits", ENH_PORTRAITS) ? 1 : 0;
    case IT_NOINTRO: return cfg_get_s("startup", "skip_intro_movie", 0) ? 1 : 0;
    case IT_TRIVIA: return cfg_get_s("saves", "skip_trivia", 0) ? 1 : 0;
    case IT_VSYNC: return g.vsync ? 1 : 0;
    case IT_HIRES: return s_hires ? 1 : 0;
    case IT_FPS: return s_fpsi;
    case IT_AA: return s_msaa >= 8 ? 3 : s_msaa >= 4 ? 2 : s_msaa >= 2 ? 1 : 0;
    case IT_ANISO: return s_aniso >= 16 ? 4 : s_aniso >= 8 ? 3 : s_aniso >= 4 ? 2 : s_aniso >= 2 ? 1 : 0;
    }
    return 0;
}

static const char *set_text(int i)
{
    int v = set_get(i);
    switch (i) {
    case IT_RES:
        if (v == 0) { static char md[48]; snprintf(md, sizeof md, "Auto (%u lines)", rt_phys_h(480)); return md; }
        return SET_RES[v];
    case IT_WIDE: return SET_WIDE[v];
    case IT_PAA: return SET_OFFON[v];
    case IT_SHARP: return SET_SHARP[v];
    case IT_COLOR: return SET_COLOR[v];
    case IT_SSAO: return v == 2 ? "High" : v ? "Low" : "Off";
    case IT_BLOOM: return v ? "Low" : "Off";
    case IT_HAZE: return v ? "On" : "Off";
    case IT_SHEEN: return v ? "On" : "Off";
    case IT_SCRATCH: return v ? "On" : "Off";
    case IT_WEAR: return v ? "On" : "Off";
    case IT_MODELS: return v ? "Full" : "Original";
    case IT_CUTS: return v ? "Crossfade" : "Wipes";
    case IT_RBLUR: return v == 4 ? "Modern" : v == 3 ? "Realistic" : v == 2 ? "Softer" : v ? "Soft" : "Sharp";
    case IT_ICE: return SET_ICE[v];
    case IT_STRETCH: return SET_STRETCH[v];
    case IT_FPS: return SET_FPS[v];
    case IT_AA: return SET_AA[v];
    case IT_ANISO: return SET_ANISO[v];
    case IT_FS: case IT_VSYNC: case IT_HUD: case IT_TRIVIA: case IT_SLEEVE: return SET_OFFON[v];
    case IT_PORTRAIT: return v ? "On (next launch)" : "Off (next launch)";
    case IT_NOINTRO: return SET_OFFON[v];
    case IT_INTRO: return v == 2 ? "Skip to the intro movie (next launch)" : v ? "Fast (next launch)" : "Off (next launch)";
    case IT_HIRES: return !pack_installed() ? "Not installed" : s_scale_f < 2.0f ? "Needs 2x or higher" : SET_OFFON[v];
    }
    return "";
}

static void aspect_on_size(void);

/* Changes only, never per-frame: correlate settings with xrdbg marks/hangs. */
static void video_log_state(const char *event)
{
    SYSTEMTIME now;
    GetLocalTime(&now);
    fprintf(stderr, "[VIDEO] %02u:%02u:%02u.%03u tick_ms=%llu frames=%llu event=%s "
            "scale=%dx applied_scale=%dx msaa=%dx effective_msaa=%dx applied_msaa=%dx "
            "aniso=%dx fullscreen=%d stretch=%d vsync=%d cap_hz=%u present_override=%d "
            "hires_enabled=%d pack_installed=%d hires_active=%d categories=%d,%d,%d,%d,%d\n",
            now.wHour, now.wMinute, now.wSecond, now.wMilliseconds,
            (unsigned long long)GetTickCount64(), (unsigned long long)g.flips, event,
            s_scale, s_scale_applied, s_msaa, msaa_effective(), s_msaa_applied,
            s_aniso, s_fs, s_stretch, g.vsync, SET_FPS_HZ[s_fpsi], s_present_override,
            s_hires, pack_installed(), s_hires && s_scale_f >= 2.0f && pack_installed(),
            s_cat_on[0], s_cat_on[1], s_cat_on[2], s_cat_on[3], s_cat_on[4]);
    fflush(stderr);
}

static const char *gm_label(int it);
static void set_put(int i, int v)
{
    char previous[80];
    snprintf(previous, sizeof previous, "%s", set_text(i));
    switch (i) {
    case IT_RES:
        s_tex_flush = 1;                                           /* the pack may start or stop being used */
        s_scale = v; cfg_put("resolution_scale", s_scale); break;       /* applied by the next draw */
    case IT_FS: user_toggle_fullscreen(g.hwnd); break;
    case IT_WIDE:
        s_wide = v; cfg_put("widescreen", v); ws_update();   /* render targets follow at the next draw */
        break;
    case IT_STRETCH:
        s_stretch = v; cfg_put("stretch", v);
        if (!s_stretch && !s_fs) aspect_on_size();      /* back to the 4:3 window shape */
        break;
    case IT_VSYNC: g.vsync = v; cfg_put("vsync", v); break;
    case IT_HUD: s_hud_edges = v; cfg_put("hud_edges", v); break;
    case IT_SLEEVE: {
        extern void hitz_backs_set_sleeves(int on);          /* hitz_backs.c */
        cfg_put("sleeve_numbers", v); hitz_backs_set_sleeves(v); break;
    }
    case IT_INTRO: cfg_put_s("startup", "fast_intro", v); break;
    case IT_NOINTRO: {
        extern void hitz_movie_set_skip(int on);             /* hitz_movie.c: whenever the intro screen comes */
        cfg_put_s("startup", "skip_intro_movie", v); hitz_movie_set_skip(v); break;
    }
    case IT_PORTRAIT: cfg_put("portraits", v); break;   /* the menus are patched at start-up (kernel_path.c) */
    case IT_TRIVIA: {
        extern void hitz_autosave_set_skip_trivia(int on);   /* hitz_autosave.c */
        cfg_put_s("saves", "skip_trivia", v); hitz_autosave_set_skip_trivia(v); break;
    }
    case IT_PAA: s_pp_fxaa = v; cfg_put_s("post", "fxaa", v); break;
    case IT_ICE: s_ice_mode = v; cfg_put_s("ice", "mode", v); break;
    case IT_SHARP: s_pp_sharp = v; cfg_put_s("post", "sharpen", v); break;
    case IT_COLOR: s_pp_color = v; cfg_put_s("post", "color", v); break;   /* read by main.c at launch */
    case IT_SSAO: s_ssao = v; cfg_put_s("post", "ssao", v); break;
    case IT_BLOOM: s_bloom = v; cfg_put_s("post", "bloom", v); break;
    case IT_HAZE: s_haze = v; cfg_put_s("post", "haze", v); break;
    case IT_SHEEN: s_sheen = v; cfg_put_s("post", "sheen", v); break;
    case IT_SCRATCH: s_scratches = v; cfg_put_s("post", "scratches", v); break;
    case IT_MODELS: s_models = v; cfg_put("model_detail", v); break;
    case IT_CUTS: s_wipes = v ? 2 : 1; cfg_put("wipes", s_wipes); break;
    case IT_WEAR: s_wear = v; cfg_put_s("post", "wear", v); break;
    case IT_RBLUR: s_rblur = v; cfg_put_s("post", "reflections", v); break;
    case IT_FPS: s_fpsi = v; s_present_override = -1; cfg_put("frame_rate", (int)SET_FPS_HZ[v]); xbox_set_vblank_hz(SET_FPS_HZ[v] ? SET_FPS_HZ[v] : 60); break;
    case IT_AA: s_msaa = v ? 1 << v : 1; cfg_put("msaa", s_msaa); break;       /* applied by the next draw */
    case IT_ANISO: s_aniso = v ? 1 << v : 1; cfg_put("anisotropy", s_aniso); break;
    case IT_HIRES: s_hires = v; cfg_put_s("textures", "enabled", v); s_tex_flush = 1; break;   /* cached textures are re-made */
    }
    if (i != IT_FS && strcmp(previous, set_text(i))) {
        fprintf(stderr, "[VIDEO] change %s: %s -> %s\n", i < SET_ITEMS ? SET_LABEL[i] : gm_label(i), previous, set_text(i));
        video_log_state("settings-change");
    }
}

static void quit_draw(void);
/* The in-game RECOMP SETTINGS screen: the same settings in the game's own look (hitz_menu.c).
 * Opened from Pause > Options > RECOMP SETTINGS (FE package patch + pause hook); F1 stays as it was. */
#define IT_CLEAR 100                         /* delete the saves: Options > RESET PROGRESS (no longer a row here) */
#define IT_PRESET 101                        /* the in-game screen only: PRESENTATION Original / Enhanced */
#define IT_ADV 102                           /* the in-game screen only: open the advanced page */
#define IT_CTRL 103                          /* the in-game screen only: open the controls page */
#define IT_QUALITY 105                       /* the in-game screen only: Enhanced's QUALITY High / Low, under PRESENTATION */
/* Two pages: the top one (presentation, fullscreen, customize, controllers, exit) and CUSTOMIZE...
 * (every option; B / Esc goes back up). Clearing progress is the game's Options > RESET PROGRESS now
 * (where SAVE OPTIONS was: the game saves by itself), which opens the same confirm prompt. */
/* MODS...: a page of its own (like CUSTOMIZE...) listing the installed mods by title (hitz_mods.c),
 * NONE (ORIGINAL) first and the one in play marked; the help line shows the highlighted mod's author
 * and description. A on another one asks "restart now?", and YES saves it (settings.ini [mods]
 * active=) and starts the game over with it (a mod's data and patches are prepared at start-up). */
#include "hitz_mods.h"
#define IT_MOD 104
static HitzMod s_mods[48];
static int s_mod_n = -1, s_mod_cur, s_mod_pick;   /* 0: none; k: s_mods[k - 1] */
static void mods_refresh(void)
{
    extern const WCHAR *hitz_active_mod(void);   /* kernel_path.c */
    const WCHAR *cur = hitz_active_mod();
    WCHAR base[MAX_PATH], dir[MAX_PATH];
    int k;
    s_mod_n = 0; s_mod_cur = 0;
    if (hitz_base_w(base, MAX_PATH)) {
        swprintf_s(dir, MAX_PATH, L"%s\\NHLHitz2003\\mods", base);
        s_mod_n = hitz_mods_list(dir, s_mods, (int)(sizeof s_mods / sizeof s_mods[0]));
    }
    for (k = 0; k < s_mod_n; k++) if (cur && !_wcsicmp(cur, s_mods[k].id)) s_mod_cur = k + 1;
    s_mod_pick = s_mod_cur;
}
static const char *mod_title(int k)              /* in the menu font's characters, capitals */
{
    static char t[2][40];
    static int w;
    const char *s = k ? s_mods[k - 1].title : "NONE (ORIGINAL)";
    char *o = t[w ^= 1];
    int i = 0;
    for (; *s && i < 26; s++) {
        unsigned char c = (unsigned char)*s;
        if (c >= 'a' && c <= 'z') c -= 32;
        o[i++] = (char)(c >= ' ' && c <= 'Z' ? c : ' ');
    }
    if (*s) { o[i - 3] = o[i - 2] = o[i - 1] = '.'; }
    o[i] = 0;
    return o;
}
/* the highlighted mod's line: BY <author> - V<version> - <description>, in the menu font's characters */
static const char *mod_help(int k)
{
    static char out[200];
    char a[64] = "", v[32] = "", d[160] = "", raw[260];
    WCHAR base[MAX_PATH], dir[MAX_PATH];
    int i, o = 0;
    if (!k) return "THE GAME AS IT SHIPPED, NO MOD";
    if (hitz_base_w(base, MAX_PATH)) {
        swprintf_s(dir, MAX_PATH, L"%s\\NHLHitz2003\\mods\\%s", base, s_mods[k - 1].id);
        hitz_mod_info(dir, "author", a, sizeof a);
        hitz_mod_info(dir, "version", v, sizeof v);
        hitz_mod_info(dir, "description", d, sizeof d);
    }
    snprintf(raw, sizeof raw, "%s%s%s%s%s%s%s", a[0] ? "BY " : "", a, a[0] && (v[0] || d[0]) ? " - " : "",
             v[0] ? "V" : "", v, v[0] && d[0] ? " - " : "", d[0] ? d : "");
    if (!raw[0]) snprintf(raw, sizeof raw, "%S", s_mods[k - 1].id);
    for (i = 0; raw[i] && o < 70; i++) {
        unsigned char c = (unsigned char)raw[i];
        if (c >= 'a' && c <= 'z') c -= 32;
        out[o++] = (char)(c >= ' ' && c <= 'Z' ? c : ' ');
    }
    if (raw[i]) { out[o - 3] = out[o - 2] = out[o - 1] = '.'; }
    out[o] = 0;
    return out;
}
/* A on the mod in play: its parts (hitz_mods.h), each ON or OFF, kept in settings.ini. They load at
 * start-up, so going back with a change asks "restart now?"; NO keeps it for the next launch. */
static const struct { unsigned bit; const char *label, *help; } PARTS[HITZ_PARTS] = {
    { HITZ_PART_TITLE, "TITLE SCREEN:", "THE MOD'S OWN TITLE SCREEN" },
    { HITZ_PART_MENUS, "MENU PICTURES AND FONTS:", "THE MOD'S MENU ART, BACKDROPS AND LETTERING" },
    { HITZ_PART_MOVIE, "INTRO MOVIE:", "THE MOD'S OWN MOVIE BEFORE THE TITLE SCREEN" },
};
static unsigned s_parts_off, s_parts_was;    /* the page's switches; as they were when it opened */
static int s_part[HITZ_PARTS], s_part_n, s_part_sel;   /* the rows: the parts this mod has */
static int mod_settings(WCHAR *ini)
{
    WCHAR base[MAX_PATH];
    if (!hitz_base_w(base, MAX_PATH)) return 0;
    swprintf_s(ini, MAX_PATH, L"%s\\NHLHitz2003\\settings.ini", base);
    return 1;
}
static int parts_load(void)                  /* the mod in play's; 0: it has none to switch */
{
    extern const WCHAR *hitz_mod_dir(void);
    const WCHAR *md = hitz_mod_dir();
    WCHAR ini[MAX_PATH];
    unsigned has;
    int k;
    s_part_n = 0;
    if (!s_mod_cur || !md || !mod_settings(ini)) return 0;
    has = hitz_mod_parts(md);
    for (k = 0; k < HITZ_PARTS; k++) if (has & PARTS[k].bit) s_part[s_part_n++] = k;
    s_parts_off = s_parts_was = hitz_mod_off_load(ini, s_mods[s_mod_cur - 1].id);
    s_part_sel = 0;
    return s_part_n;
}
static void mod_save_and_restart(void);
/* the top page; QUALITY shows only while PRESENTATION is Enhanced (gm_top) */
static const int GM_TOP[] = { IT_PRESET, IT_QUALITY, IT_FS, IT_ADV, IT_CTRL, IT_MOD, IT_QUIT };
/* CUSTOMIZE...: one page in sections; an IT_HDR_* row is a section's title (never selected) */
#define IT_HDR_DISPLAY 110
#define IT_HDR_IMAGE 111
#define IT_HDR_ARENA 112
#define IT_HDR_GAME 113
#define IT_IS_HDR(it) ((it) >= IT_HDR_DISPLAY && (it) <= IT_HDR_GAME)
static const int GM_ADV[] = { IT_HDR_DISPLAY, IT_FS, IT_RES, IT_WIDE, IT_HUD, IT_STRETCH, IT_FPS, IT_VSYNC,
                              IT_HDR_IMAGE, IT_AA, IT_PAA, IT_ANISO, IT_MODELS, IT_SHARP, IT_COLOR,
                              IT_HDR_ARENA, IT_SSAO, IT_BLOOM, IT_HAZE, IT_SHEEN, IT_SCRATCH, IT_WEAR, IT_RBLUR,
                              IT_HDR_GAME, IT_CUTS, IT_SLEEVE, IT_PORTRAIT, IT_INTRO, IT_NOINTRO, IT_TRIVIA };
static int s_gm_page;                        /* 0 top, 1 advanced, 2 controls (its own screen), 3 mods, 4 the mod's parts */
#define MODS_ROWS 20                         /* the mods page: NONE and up to 19 mods */
static int gm_top_n(void);
static const int *gm_top(void);
#define GM_ITEMS (s_gm_page == 1 ? GM_ADV : gm_top())
#define GM_COUNT (s_gm_page == 1 ? (int)(sizeof GM_ADV / sizeof GM_ADV[0]) : gm_top_n())
#define GM_MAX ((int)(sizeof GM_ADV / sizeof GM_ADV[0]))
static int s_q_mode;                         /* the confirm prompt: 0 exit game, 1 clear progress, 2 restart */

/* PRESENTATION presets: every setting that changes the look (fullscreen and vsync are the display's
 * business and stay). Original: the game as it shipped, at its own resolution. Enhanced: the
 * recomp's look (the user's picks, 2026-12-11), from hitz_defaults.h, where a missing setting reads from too:
 * a first launch is Enhanced. Anything else shows as Custom. */
/* Enhanced has two qualities (user, 2026-12-20): High is the look above; Low is the same with the heavy GPU work cut, for
 * weak graphics cards (measured on an Intel Arc with 128 MB, the user's mod's attract match: 53.6 fps High, 58.3 Low):
 * render scale 2x, no MSAA, no smooth edges, no ambient occlusion, Soft reflections. */
static const struct { int it, orig, enh, low; } PRESETS[] = {
    { IT_RES, 1, ENH_SCALE, 2 }, { IT_WIDE, 0, ENH_WIDESCREEN, ENH_WIDESCREEN }, { IT_STRETCH, 0, ENH_STRETCH, ENH_STRETCH },
    { IT_FPS, 1, ENH_FPS_I, ENH_FPS_I }, { IT_AA, 0, ENH_MSAA_I, 0 }, { IT_ANISO, 0, ENH_ANISO_I, ENH_ANISO_I },
    { IT_PAA, 0, ENH_FXAA, 0 }, { IT_SHARP, 0, ENH_SHARPEN, ENH_SHARPEN }, { IT_COLOR, 0, ENH_COLOR, ENH_COLOR },
    { IT_SSAO, 0, ENH_SSAO, 0 }, { IT_BLOOM, 0, ENH_BLOOM, ENH_BLOOM }, { IT_HAZE, 0, ENH_HAZE, ENH_HAZE },
    { IT_SHEEN, 0, ENH_SHEEN, ENH_SHEEN }, { IT_SCRATCH, 0, ENH_SCRATCHES, ENH_SCRATCHES }, { IT_WEAR, 0, ENH_WEAR, ENH_WEAR },
    { IT_RBLUR, 0, ENH_REFLECTIONS, 1 }, { IT_ICE, 0, ENH_ICE, ENH_ICE }, { IT_HIRES, 0, ENH_HIRES, ENH_HIRES },
    { IT_INTRO, 0, ENH_FAST_INTRO, ENH_FAST_INTRO }, { IT_HUD, 0, ENH_HUD_EDGES, ENH_HUD_EDGES }, { IT_SLEEVE, 0, ENH_SLEEVES, ENH_SLEEVES },
    { IT_PORTRAIT, 0, ENH_PORTRAITS, ENH_PORTRAITS }, { IT_MODELS, 0, ENH_MODELS, ENH_MODELS },
};
#define PRESET_N ((int)(sizeof PRESETS / sizeof PRESETS[0]))
static int set_get(int i);
static void set_put(int i, int v);
static int preset_get(void)                  /* 0 Original, 1 Enhanced (High), 2 Custom, 3 Enhanced Low */
{
    int k, orig = 1, enh = 1, low = 1;
    for (k = 0; k < PRESET_N; k++) {
        int v = set_get(PRESETS[k].it);
        if (v != PRESETS[k].orig) orig = 0;
        if (v != PRESETS[k].enh) enh = 0;
        if (v != PRESETS[k].low) low = 0;
    }
    return orig ? 0 : enh ? 1 : low ? 3 : 2;
}
static int preset_enhanced(void) { int p = preset_get(); return p == 1 || p == 3; }
static void preset_put(int p)                /* 0 Original, 1 Enhanced High, 3 Enhanced Low */
{
    int k;
    for (k = 0; k < PRESET_N; k++) {
        int v = p == 3 ? PRESETS[k].low : p ? PRESETS[k].enh : PRESETS[k].orig;
        if (set_get(PRESETS[k].it) != v) set_put(PRESETS[k].it, v);
    }
    if (p == 1 || p == 3) cfg_put("quality_low", p == 3);   /* PRESENTATION back to Enhanced keeps the quality */
    fprintf(stderr, "[VIDEO] presentation: %s\n", p == 3 ? "Enhanced (Low)" : p ? "Enhanced (High)" : "Original");
}
static int preset_enh_pick(void) { return cfg_get("quality_low", 0) ? 3 : 1; }
static int s_gm_top[8], s_gm_top_count;
static const int *gm_top(void)
{
    int k, en = preset_enhanced();
    s_gm_top_count = 0;
    for (k = 0; k < (int)(sizeof GM_TOP / sizeof GM_TOP[0]); k++)
        if (GM_TOP[k] != IT_QUALITY || en) s_gm_top[s_gm_top_count++] = GM_TOP[k];
    return s_gm_top;
}
static int gm_top_n(void) { gm_top(); return s_gm_top_count; }
static int gm_top_at(int it) { int k, n = gm_top_n(); for (k = 0; k < n; k++) if (s_gm_top[k] == it) return k; return 0; }

static const char *gm_label(int it)
{
    switch (it) {
    case IT_RES: return "RENDER SCALE:";      case IT_WIDE: return "WIDESCREEN:";
    case IT_FS: return "FULLSCREEN:";         case IT_STRETCH: return "STRETCH IMAGE:";
    case IT_FPS: return "FRAME RATE:";        case IT_VSYNC: return "VSYNC:";
    case IT_AA: return "ANTI-ALIASING:";      case IT_ANISO: return "TEXTURE FILTER:";
    case IT_PAA: return "SMOOTH EDGES:";      case IT_SHARP: return "SHARPENING:";
    case IT_COLOR: return "COLOR:";           case IT_INTRO: return "FAST BOOT:";
    case IT_HUD: return "HUD AT EDGES:";
    case IT_TRIVIA: return "SKIP TRIVIA:";
    case IT_SLEEVE: return "SLEEVE NUMBERS:";
    case IT_PORTRAIT: return "PLAYER PORTRAITS:";
    case IT_NOINTRO: return "SKIP INTRO MOVIE:";
    case IT_SSAO: return "AMBIENT OCCLUSION:";
    case IT_BLOOM: return "BLOOM:";
    case IT_HAZE: return "ARENA HAZE:";
    case IT_SHEEN: return "ICE SHEEN:";
    case IT_SCRATCH: return "ICE SCRATCHES:";
    case IT_WEAR: return "ICE WEAR:";
    case IT_MODELS: return "MODEL DETAIL:";
    case IT_CUTS: return "REPLAY TRANSITIONS:";
    case IT_RBLUR: return "REFLECTIONS:";
    case IT_QUIT: return "EXIT GAME";
    case IT_PRESET: return "PRESENTATION:";
    case IT_QUALITY: return "QUALITY:";
    case IT_HDR_DISPLAY: return "DISPLAY";
    case IT_HDR_IMAGE: return "IMAGE QUALITY";
    case IT_HDR_ARENA: return "ARENA AND ICE";
    case IT_HDR_GAME: return "GAME";
    case IT_ADV: return "CUSTOMIZE...";
    case IT_CTRL: return "CONTROLLERS...";
    case IT_MOD: return "MODS...";
    }
    return "";
}

static const char *gm_help(int it)
{
    switch (it) {
    case IT_RES: return "SHARPER PICTURE. AUTO FITS YOUR SCREEN, UP TO 1080P";
    case IT_WIDE: return "WIDER VIEW OF THE ICE, AND WIDE MENUS";
    case IT_FS: return "FILL THE SCREEN OR PLAY IN A WINDOW";
    case IT_STRETCH: return "STRETCH THE 4:3 PICTURE TO THE WINDOW SHAPE";
    case IT_FPS: return "FRAME RATE CAP. 60 IS THE ORIGINAL";
    case IT_VSYNC: return "SYNC TO THE DISPLAY TO STOP TEARING";
    case IT_AA: return "SMOOTHER EDGES ON PLAYERS AND THE RINK";
    case IT_ANISO: return "CLEARER ICE AND BOARDS AT AN ANGLE";
    case IT_PAA: return "SOFTENS LEFTOVER JAGGED EDGES (FXAA)";
    case IT_SHARP: return "CRISPER DETAIL AFTER SCALING";
    case IT_COLOR: return "ORIGINAL OR SLIGHTLY RICHER COLOR";
    case IT_INTRO: return "SKIP GOES STRAIGHT TO THE INTRO MOVIE. NEXT LAUNCH";
    case IT_HUD: return "SCORES AND BOOST METERS OUT BY THE SCREEN EDGES";
    case IT_TRIVIA: return "NO TRIVIA QUESTION AFTER A MATCH";
    case IT_SLEEVE: return "SLEEVE NUMBERS, ON MOD TEAMS THAT HAVE THEM";
    case IT_NOINTRO: return "STRAIGHT TO THE TITLE SCREEN, NO INTRO MOVIE";
    case IT_PORTRAIT: return "PLAYER PHOTOS NOT SQUEEZED. NEXT LAUNCH";
    case IT_SSAO: return "SOFT CONTACT SHADING ON THE ICE, BOARDS AND CROWD";
    case IT_BLOOM: return "A SOFT GLOW ON THE GOAL LIGHT AND ARENA LIGHTS";
    case IT_HAZE: return "A FAINT HAZE OVER THE FAR STANDS AND RAFTERS";
    case IT_SHEEN: return "THE ARENA LIGHTS GLINT ON FRESH ICE";
    case IT_SCRATCH: return "MARKED ICE THAT AGES OVER A PERIOD";
    case IT_MODELS: return "FULL: THE BEST MODELS AT ANY DISTANCE";
    case IT_CUTS: return "BETWEEN REPLAY SHOTS: THE GAME'S WIPES, OR A CROSSFADE";
    case IT_WEAR: return "SKATES CUT, SCRAPE AND SCUFF THE ICE LIVE";
    case IT_RBLUR: return "HOW SHARP PLAYERS AND BOARDS REFLECT IN THE ICE";
    case IT_QUIT: { static char q[200]; snprintf(q, sizeof q, "CLOSE %s", hitz_caps(HITZ_FULL_NAME)); return q; }
    case IT_PRESET: return preset_get() == 0 ? "THE GAME AS IT SHIPPED, AT ITS OWN RESOLUTION"
                         : preset_enhanced() ? "SHARPER AND WIDER, WITH NEW LIGHTING AND ICE"
                         : "YOUR OWN MIX, SET IN CUSTOMIZE";
    case IT_QUALITY: return preset_get() == 3 ? "LIGHTER ON THE GRAPHICS CARD, FOR WEAKER PCS"
                          : "EVERY EFFECT AT ITS BEST";
    case IT_ADV: return "EVERY DISPLAY AND GRAPHICS OPTION";
    case IT_CTRL: return "BUTTONS AND VIBRATION, FOR EACH CONTROLLER";
    case IT_MOD: {
        static char h[80];
        if (s_mod_n < 0) mods_refresh();
        if (!s_mod_n) return "NO MODS INSTALLED. PUT THEM IN THE MODS FOLDER";
        snprintf(h, sizeof h, "IN PLAY: %s", mod_title(s_mod_cur));
        return h;
    }
    }
    return "";
}

static void gm_value(int it, char *out, size_t n)
{
    int v = set_get(it);
    if (it == IT_QUIT || it == IT_CLEAR || it == IT_ADV || it == IT_CTRL || it == IT_MOD || IT_IS_HDR(it)) { out[0] = 0; return; }
    if (it == IT_PRESET) { int p = preset_get(); snprintf(out, n, "%s", p == 0 ? "ORIGINAL" : p == 2 ? "CUSTOM" : "ENHANCED"); return; }
    if (it == IT_QUALITY) { snprintf(out, n, "%s", preset_get() == 3 ? "LOW" : "HIGH"); return; }
    switch (it) {
    case IT_RES:
        if (v == 0) snprintf(out, n, "AUTO  (%uP)", rt_phys_h(480));
        else snprintf(out, n, "%dX  (%dP)", v, 480 * v);
        return;
    case IT_WIDE: { static const char *const w[4] = { "OFF", "AUTO", "16:9", "16:10" }; snprintf(out, n, "%s", w[v]); return; }
    case IT_STRETCH: snprintf(out, n, "%s", v ? "ON" : "OFF"); return;
    case IT_FPS: { static const char *const f[6] = { "30", "60", "120", "144", "240", "UNCAPPED" }; snprintf(out, n, "%s", f[v]); return; }
    case IT_AA: { static const char *const a[4] = { "OFF", "2X", "4X", "8X" }; snprintf(out, n, "%s", a[v]); return; }
    case IT_ANISO: { static const char *const a[5] = { "OFF", "2X", "4X", "8X", "16X" }; snprintf(out, n, "%s", a[v]); return; }
    case IT_SHARP: { static const char *const a[4] = { "OFF", "LOW", "MEDIUM", "HIGH" }; snprintf(out, n, "%s", a[v]); return; }
    case IT_COLOR: snprintf(out, n, "%s", v ? "VIVID" : "ORIGINAL"); return;
    case IT_SSAO: snprintf(out, n, "%s", v == 2 ? "HIGH" : v ? "LOW" : "OFF"); return;
    case IT_RBLUR: snprintf(out, n, "%s", v == 4 ? "MODERN" : v == 3 ? "REALISTIC" : v == 2 ? "SOFTER" : v ? "SOFT" : "SHARP"); return;
    case IT_BLOOM: snprintf(out, n, "%s", v ? "LOW" : "OFF"); return;
    case IT_MODELS: snprintf(out, n, "%s", v ? "FULL" : "ORIGINAL"); return;
    case IT_CUTS: snprintf(out, n, "%s", v ? "CROSSFADE" : "WIPES"); return;
    case IT_INTRO: snprintf(out, n, "%s", v == 2 ? "SKIP" : v ? "FAST" : "OFF"); return;
    }
    snprintf(out, n, "%s", v ? "ON" : "OFF");
}

static void cc_fill(HmControls *c);
static void cc_overlay_open(void);
static void cc_overlay_poll(void);
static int gm_draw(void)
{
    RECT cr;
    POINT o = { 0, 0 }, p0 = { 0, 0 };
    int cw, ch, i;
    BITMAPINFO bi;
    void *bits = NULL;
    HDC sdc, mdc;
    HBITMAP bm;
    HGDIOBJ oldbm;
    BLENDFUNCTION bf;
    SIZE sz;
    HmRow rows[GM_MAX > MODS_ROWS ? GM_MAX : MODS_ROWS];
    char vals[GM_MAX][40], names[MODS_ROWS][48];
    HmScreen sc;

    if (!hm_ready()) return 0;
    if (!s_q_hwnd || !g.hwnd || IsIconic(g.hwnd)) return 1;
    GetClientRect(g.hwnd, &cr);
    ClientToScreen(g.hwnd, &o);
    cw = cr.right; ch = cr.bottom;
    if (cw <= 0 || ch <= 0) return 1;
    if (s_gm_page == 4) {                         /* the parts of the mod in play */
        for (i = 0; i < s_part_n; i++) {
            snprintf(vals[i], sizeof vals[i], "%s", s_parts_off & PARTS[s_part[i]].bit ? "OFF" : "ON");
            rows[i].label = PARTS[s_part[i]].label; rows[i].value = vals[i]; rows[i].arrows = 1; rows[i].disabled = 0; rows[i].header = 0;
        }
        sc.title = hitz_caps(HITZ_OPTIONS_NAME); sc.tag = mod_title(s_mod_cur); sc.rows = rows; sc.count = s_part_n; sc.sel = s_part_sel;
        sc.help = PARTS[s_part[s_part_sel]].help;
        sc.accept_text = "CHANGE";
    } else if (s_gm_page == 3) {                  /* the mods page: one row per mod, the one in play marked */
        int n = s_mod_n + 1 < MODS_ROWS ? s_mod_n + 1 : MODS_ROWS;
        for (i = 0; i < n; i++) {
            snprintf(names[i], sizeof names[i], "%s%s", mod_title(i), i == s_mod_cur ? "  (IN PLAY)" : "");
            rows[i].label = names[i]; rows[i].value = ""; rows[i].arrows = 0; rows[i].disabled = 0; rows[i].header = 0;
        }
        sc.title = hitz_caps(HITZ_OPTIONS_NAME); sc.tag = "MODS"; sc.rows = rows; sc.count = n; sc.sel = s_mod_pick;
        sc.help = mod_help(s_mod_pick);
        sc.accept_text = s_mod_pick != s_mod_cur ? "PLAY" : s_part_n ? "CUSTOMIZE" : "SELECT";
    } else {
    for (i = 0; i < GM_COUNT; i++) {
        gm_value(GM_ITEMS[i], vals[i], sizeof vals[i]);
        rows[i].label = gm_label(GM_ITEMS[i]);
        rows[i].value = vals[i];
        rows[i].arrows = GM_ITEMS[i] != IT_QUIT && GM_ITEMS[i] != IT_CLEAR && GM_ITEMS[i] != IT_ADV && GM_ITEMS[i] != IT_CTRL && GM_ITEMS[i] != IT_MOD;
        rows[i].disabled = 0;
        rows[i].header = IT_IS_HDR(GM_ITEMS[i]);
    }
    sc.title = hitz_caps(HITZ_OPTIONS_NAME); sc.tag = s_gm_page == 1 ? "CUSTOMIZE" : NULL; sc.rows = rows; sc.count = GM_COUNT; sc.sel = s_set_sel;
    sc.help = gm_help(GM_ITEMS[s_set_sel]);
    sc.accept_text = GM_ITEMS[s_set_sel] == IT_QUIT || GM_ITEMS[s_set_sel] == IT_CLEAR || GM_ITEMS[s_set_sel] == IT_ADV || GM_ITEMS[s_set_sel] == IT_CTRL
                     || GM_ITEMS[s_set_sel] == IT_MOD ? "SELECT" : "CHANGE";
    }
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = cw; bi.bmiHeader.biHeight = -ch;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    sdc = GetDC(NULL);
    mdc = CreateCompatibleDC(sdc);
    bm = CreateDIBSection(sdc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!bm || !bits) { if (bm) DeleteObject(bm); DeleteDC(mdc); ReleaseDC(NULL, sdc); return 1; }
    oldbm = SelectObject(mdc, bm);
    if (s_gm_page == 2) {                         /* the controls page: the in-game screen's panels, whole */
        HmControls cc;
        cc_fill(&cc);
        hm_draw_controls((uint32_t *)bits, cw, ch, &cc);
    } else hm_draw((uint32_t *)bits, cw, ch, &sc);
    GdiFlush();
    {   /* RECOMP_MENU_DUMP=<file.bmp>: the settings screen as drawn (scripted testing; frame dumps do
         * not see the overlay window) */
        const char *dp = getenv("RECOMP_MENU_DUMP");
        FILE *df = dp && *dp ? fopen(dp, "wb") : NULL;
        if (df) {
            BITMAPFILEHEADER fh;
            BITMAPINFOHEADER ih = bi.bmiHeader;
            memset(&fh, 0, sizeof fh);
            fh.bfType = 0x4D42; fh.bfOffBits = sizeof fh + sizeof ih;
            fh.bfSize = fh.bfOffBits + (DWORD)cw * (DWORD)ch * 4u;
            fwrite(&fh, sizeof fh, 1, df); fwrite(&ih, sizeof ih, 1, df);
            fwrite(bits, 4, (size_t)cw * (size_t)ch, df);
            fclose(df);
        }
    }
    bf.BlendOp = AC_SRC_OVER; bf.BlendFlags = 0; bf.SourceConstantAlpha = 255; bf.AlphaFormat = AC_SRC_ALPHA;
    sz.cx = cw; sz.cy = ch;
    UpdateLayeredWindow(s_q_hwnd, sdc, &o, &sz, mdc, &p0, 0, &bf, ULW_ALPHA);
    s_q_cw = cw; s_q_ch = ch; s_q_ox = o.x; s_q_oy = o.y;
    SelectObject(mdc, oldbm);
    DeleteObject(bm); DeleteDC(mdc); ReleaseDC(NULL, sdc);
    return 1;
}

/* The Esc / main-menu-B prompt in the game's style: "exit game?" NO / YES (NO first). */
static int gm_quit_draw(void)
{
    static const char *const yn[2] = { "NO", "YES" };
    RECT cr;
    POINT o = { 0, 0 }, p0 = { 0, 0 };
    int cw, ch;
    BITMAPINFO bi;
    void *bits = NULL;
    HDC sdc, mdc;
    HBITMAP bm;
    HGDIOBJ oldbm;
    BLENDFUNCTION bf;
    SIZE sz;
    if (!hm_ready()) return 0;
    if (!s_q_hwnd || !g.hwnd || IsIconic(g.hwnd)) return 1;
    GetClientRect(g.hwnd, &cr);
    ClientToScreen(g.hwnd, &o);
    cw = cr.right; ch = cr.bottom;
    if (cw <= 0 || ch <= 0) return 1;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = cw; bi.bmiHeader.biHeight = -ch;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    sdc = GetDC(NULL);
    mdc = CreateCompatibleDC(sdc);
    bm = CreateDIBSection(sdc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!bm || !bits) { if (bm) DeleteObject(bm); DeleteDC(mdc); ReleaseDC(NULL, sdc); return 1; }
    oldbm = SelectObject(mdc, bm);
    hm_draw_confirm((uint32_t *)bits, cw, ch, s_q_mode == 2 ? "restart now?" : s_q_mode ? "reset progress?" : "exit game?", yn, 2, s_q_sel);
    GdiFlush();
    bf.BlendOp = AC_SRC_OVER; bf.BlendFlags = 0; bf.SourceConstantAlpha = 255; bf.AlphaFormat = AC_SRC_ALPHA;
    sz.cx = cw; sz.cy = ch;
    UpdateLayeredWindow(s_q_hwnd, sdc, &o, &sz, mdc, &p0, 0, &bf, ULW_ALPHA);
    s_q_cw = cw; s_q_ch = ch; s_q_ox = o.x; s_q_oy = o.y;
    SelectObject(mdc, oldbm);
    DeleteObject(bm); DeleteDC(mdc); ReleaseDC(NULL, sdc);
    return 1;
}

static void set_draw(void)
{
    RECT cr, rr, row;
    POINT o = { 0, 0 };
    int cw, ch, dw, dh, dx, dy, rh, i, x, y;
    BITMAPINFO bi;
    void *bits = NULL;
    HDC sdc, mdc;
    HBITMAP bm;
    HGDIOBJ oldbm, oldf;
    HFONT ft, fr;
    uint32_t *px;
    BLENDFUNCTION bf;
    POINT p0 = { 0, 0 };
    SIZE sz;
    HBRUSH br;

    if (s_set_style == 1) {
        if (gm_draw()) return;
        s_set_style = 0; s_set_sel = 0;                /* the game's art is missing: the plain menu */
    }
    if (!s_q_hwnd || !g.hwnd || IsIconic(g.hwnd)) return;
    GetClientRect(g.hwnd, &cr);
    ClientToScreen(g.hwnd, &o);
    cw = cr.right; ch = cr.bottom;
    if (cw <= 0 || ch <= 0) return;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = cw; bi.bmiHeader.biHeight = -ch;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    sdc = GetDC(NULL);
    mdc = CreateCompatibleDC(sdc);
    bm = CreateDIBSection(sdc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!bm || !bits) { if (bm) DeleteObject(bm); DeleteDC(mdc); ReleaseDC(NULL, sdc); return; }
    oldbm = SelectObject(mdc, bm);
    px = (uint32_t *)bits;
    for (i = 0; i < cw * ch; i++) px[i] = 0x96000000u;

    rh = ch * 9 / (SET_ITEMS * 10 + 33); if (rh < 22) rh = 22;   /* the box fills 90% of the height */
    dw = rh * 17;
    if (dw > cw * 95 / 100) { dw = cw * 95 / 100; rh = dw / 17; }
    dh = rh * (SET_ITEMS * 10 + 33) / 10;
    dx = (cw - dw) / 2; dy = (ch - dh) / 2;
    SetRect(&rr, dx, dy, dx + dw, dy + dh);
    br = CreateSolidBrush(RGB(255, 122, 0)); FillRect(mdc, &rr, br); DeleteObject(br);
    InflateRect(&rr, -(dh / 40 + 2), -(dh / 40 + 2));          /* the quit prompt's frame */
    br = CreateSolidBrush(RGB(14, 22, 40)); FillRect(mdc, &rr, br); DeleteObject(br);

    SetBkMode(mdc, TRANSPARENT);
    ft = CreateFontA(-(rh * 80 / 100), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, "Impact");
    fr = CreateFontA(-(rh * 56 / 100), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Bahnschrift SemiCondensed");
    oldf = SelectObject(mdc, ft);
    SetTextColor(mdc, RGB(255, 255, 255));
    SetRect(&rr, dx, dy + rh / 4, dx + dw, dy + rh * 13 / 10);
    DrawTextA(mdc, "SETTINGS", -1, &rr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(mdc, fr);
    for (i = 0; i < SET_ITEMS; i++) {
        int sel = (i == s_set_sel);
        char buf[96];
        y = dy + rh * 14 / 10 + i * rh;
        x = dx + rh / 3;
        SetRect(&row, x, y, dx + dw - rh / 3, y + rh * 82 / 100);
        br = CreateSolidBrush(sel ? RGB(255, 122, 0) : set_disabled(i) ? RGB(28, 34, 46) : RGB(52, 60, 78));   /* the quit prompt's buttons */
        FillRect(mdc, &row, br); DeleteObject(br);
        SetTextColor(mdc, sel ? RGB(10, 10, 14) : set_disabled(i) ? RGB(92, 100, 114) : RGB(200, 210, 225));
        rr = row; rr.left += rh / 3;
        DrawTextA(mdc, SET_LABEL[i], -1, &rr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        rr = row; rr.right -= rh / 3;
        if (set_count(i))
            snprintf(buf, sizeof buf, "<  %s  >", set_text(i));
        else if (i == IT_QUIT && s_set_armed)
            snprintf(buf, sizeof buf, "press again to quit");
        else if (i == IT_HIRES)
            snprintf(buf, sizeof buf, "%s", set_text(i));
        else
            buf[0] = 0;
        DrawTextA(mdc, buf, -1, &rr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }
    SetTextColor(mdc, RGB(150, 162, 182));
    SetRect(&rr, dx + rh / 3, dy + rh * 14 / 10 + SET_ITEMS * rh + rh / 6, dx + dw - rh / 3, dy + dh - rh / 8);
    {
        HFONT fh = CreateFontA(-(rh * 38 / 100), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Bahnschrift SemiCondensed");
        HGDIOBJ prev = SelectObject(mdc, fh);
        DrawTextA(mdc, "Up/Down choose, Left/Right change, Enter or A confirms. Saved automatically. F1, Esc or B closes.", -1, &rr, DT_LEFT | DT_WORDBREAK);
        SelectObject(mdc, prev);
        DeleteObject(fh);
    }
    SelectObject(mdc, oldf);
    DeleteObject(ft); DeleteObject(fr);
    GdiFlush();
    for (y = dy; y < dy + dh; y++)
        for (x = dx; x < dx + dw; x++)
            px[(size_t)y * cw + x] |= 0xFF000000u;

    bf.BlendOp = AC_SRC_OVER; bf.BlendFlags = 0; bf.SourceConstantAlpha = 255; bf.AlphaFormat = AC_SRC_ALPHA;
    sz.cx = cw; sz.cy = ch;
    UpdateLayeredWindow(s_q_hwnd, sdc, &o, &sz, mdc, &p0, 0, &bf, ULW_ALPHA);
    s_q_cw = cw; s_q_ch = ch; s_q_ox = o.x; s_q_oy = o.y;
    SelectObject(mdc, oldbm);
    DeleteObject(bm); DeleteDC(mdc); ReleaseDC(NULL, sdc);
}

static void quit_close(void);

/* Left/Right/Enter on line i. */
static void set_change(int i, int dir)
{
    int n = set_count(i);
    if (n) {
        int v = (set_get(i) + dir + n) % n;
        if (i == IT_FS) v = !s_fs;
        set_put(i, v);
        s_set_armed = 0;
    } else if (dir == 0) {
        if (i == IT_CLOSE) quit_close();
        else if (i == IT_QUIT) {
            if (s_set_armed) { HITZ_NOTE_EXIT("quit chosen in the settings overlay"); TerminateProcess(GetCurrentProcess(), 0); }
            s_set_armed = 1;
        }
    }
    set_draw();
}

static int set_key(WPARAM w, LPARAM l, int down)
{
    int repeat = (l & (1L << 30)) != 0;
    if (!down) return 1;
    if (s_set_style == 1 && s_gm_page == 2) {     /* the controls page reads the pads itself; Esc goes back */
        if (w == VK_ESCAPE && !repeat) { s_gm_page = 0; s_set_sel = gm_top_at(IT_CTRL); set_draw(); }   /* back on CONTROLLERS... */
        return 1;
    }
    if (s_set_style == 1 && s_gm_page == 4) {     /* the parts of the mod in play */
        if (w == VK_ESCAPE) {
            WCHAR ini[MAX_PATH];
            if (repeat) return 1;
            s_gm_page = 3;
            if (s_parts_off == s_parts_was) { set_draw(); return 1; }
            if (mod_settings(ini)) hitz_mod_off_save(ini, s_mods[s_mod_cur - 1].id, s_parts_off);
            s_parts_was = s_parts_off;
            if (s_parts_off == hitz_mod_off()) { set_draw(); return 1; }   /* back to what is running */
            s_q_mode = 2; s_set_active = 0; s_set_style = 0; s_q_sel = 0;
            quit_draw();
            return 1;
        }
        if (w == VK_UP || w == VK_DOWN) s_part_sel = (s_part_sel + (w == VK_UP ? s_part_n - 1 : 1)) % s_part_n;
        else if ((w == VK_LEFT || w == VK_RIGHT || w == VK_RETURN || w == VK_SPACE) && !repeat) s_parts_off ^= PARTS[s_part[s_part_sel]].bit;
        else return 1;
        set_draw();
        return 1;
    }
    if (s_set_style == 1 && s_gm_page == 3) {     /* the mods page */
        int n = s_mod_n + 1 < MODS_ROWS ? s_mod_n + 1 : MODS_ROWS;
        if (w == VK_ESCAPE) { if (!repeat) { s_gm_page = 0; s_set_sel = gm_top_at(IT_MOD); s_mod_pick = s_mod_cur; set_draw(); } return 1; }   /* back on MODS... */
        if (w == VK_UP || w == VK_DOWN) { s_mod_pick = (s_mod_pick + (w == VK_UP ? n - 1 : 1)) % n; set_draw(); }
        else if ((w == VK_RETURN || w == VK_SPACE) && !repeat && s_mod_pick == s_mod_cur) {
            if (parts_load()) { s_gm_page = 4; set_draw(); }
        }
        else if ((w == VK_RETURN || w == VK_SPACE) && !repeat) {
            s_q_mode = 2; s_set_active = 0; s_set_style = 0; s_q_sel = 0;   /* the confirm prompt takes over */
            quit_draw();
        }
        return 1;
    }
    if (s_set_style == 1 && s_gm_page && w == VK_ESCAPE) {   /* advanced page: B goes back up */
        if (!repeat) { s_gm_page = 0; s_set_sel = gm_top_at(IT_ADV); set_draw(); }   /* back on CUSTOMIZE... */
        return 1;
    }
    if (w == VK_ESCAPE || w == VK_F1) { if (!repeat) { s_gm_page = 0; quit_close(); } return 1; }
    if (s_set_style == 1) {                       /* the in-game screen: its own list of settings */
        if (w == VK_UP || w == VK_DOWN) {
            do s_set_sel = (s_set_sel + (w == VK_UP ? GM_COUNT - 1 : 1)) % GM_COUNT;
            while (IT_IS_HDR(GM_ITEMS[s_set_sel]));          /* titles are passed over */
        }
        else if (GM_ITEMS[s_set_sel] == IT_ADV) {
            if ((w == VK_RETURN || w == VK_SPACE || w == VK_RIGHT) && !repeat) { s_gm_page = 1; s_set_sel = 1; }             /* the first row under the first title */
            else return 1;
        }
        else if (GM_ITEMS[s_set_sel] == IT_CTRL) {
            if ((w == VK_RETURN || w == VK_SPACE || w == VK_RIGHT) && !repeat) cc_overlay_open();
            else return 1;
        }
        else if (GM_ITEMS[s_set_sel] == IT_MOD) {
            if ((w == VK_RETURN || w == VK_SPACE || w == VK_RIGHT) && !repeat) { mods_refresh(); parts_load(); s_gm_page = 3; }   /* fresh: mods dropped in meanwhile */
            else return 1;
        }
        else if (GM_ITEMS[s_set_sel] == IT_PRESET) {
            if (w == VK_LEFT || w == VK_RIGHT || ((w == VK_RETURN || w == VK_SPACE) && !repeat))
                preset_put(preset_enhanced() ? 0 : preset_enh_pick());   /* Custom goes to Enhanced, at the quality last picked */
            else return 1;
        }
        else if (GM_ITEMS[s_set_sel] == IT_QUALITY) {
            if (w == VK_LEFT || w == VK_RIGHT || ((w == VK_RETURN || w == VK_SPACE) && !repeat))
                preset_put(preset_get() == 3 ? 1 : 3);
            else return 1;
        }
        else if (GM_ITEMS[s_set_sel] == IT_QUIT || GM_ITEMS[s_set_sel] == IT_CLEAR) {
            if ((w == VK_RETURN || w == VK_SPACE) && !repeat) {   /* the confirm prompt takes over */
                s_q_mode = GM_ITEMS[s_set_sel] == IT_CLEAR;
                s_set_active = 0; s_set_style = 0; s_q_sel = 0;
                quit_draw();
            }
            return 1;
        }
        else if (w == VK_LEFT) { set_change(GM_ITEMS[s_set_sel], -1); return 1; }
        else if (w == VK_RIGHT || ((w == VK_RETURN || w == VK_SPACE) && !repeat)) { set_change(GM_ITEMS[s_set_sel], +1); return 1; }
        else return 1;
        set_draw();
        return 1;
    }
    if (w == VK_UP || w == VK_DOWN) {
        do s_set_sel = (s_set_sel + (w == VK_UP ? SET_ITEMS - 1 : 1)) % SET_ITEMS;
        while (set_disabled(s_set_sel));
        s_set_armed = 0;
        set_draw();
    } else if (w == VK_LEFT) set_change(s_set_sel, -1);
    else if (w == VK_RIGHT) set_change(s_set_sel, +1);
    else if ((w == VK_RETURN || w == VK_SPACE) && !repeat)
        set_change(s_set_sel, set_count(s_set_sel) ? +1 : 0);
    return 1;
}


static void quit_draw(void);
static void quit_close(void);
extern void xbox_time_pause_begin(void);   /* kernel_hal.c override */
extern void xbox_time_pause_end(void);
extern void xa2_set_muted(int muted);      /* apu_xaudio2.c override */

static LRESULT CALLBACK quit_wndproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    /* The overlays are driven by the keyboard and controller 1 only: the window takes no mouse. */
    if (m == WM_NCHITTEST) return HTTRANSPARENT;
    if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    return DefWindowProcA(h, m, w, l);
}

static int gm_quit_draw(void);

static void quit_draw(void)
{
    RECT cr;
    if (s_set_active) { set_draw(); return; }
    if (gm_quit_draw()) return;
    POINT o = { 0, 0 };
    int cw, ch, dw, dh, dx, dy, bw, bh, by, x, y, i;
    BITMAPINFO bi;
    void *bits = NULL;
    HDC sdc, mdc;
    HBITMAP bm;
    HGDIOBJ oldbm, oldf;
    HFONT ft, fb;
    uint32_t *px;
    BLENDFUNCTION bf;
    POINT p0 = { 0, 0 };
    SIZE sz;
    RECT dr;
    HBRUSH br;

    if (!s_q_hwnd || !g.hwnd || IsIconic(g.hwnd)) return;
    GetClientRect(g.hwnd, &cr);
    ClientToScreen(g.hwnd, &o);
    cw = cr.right; ch = cr.bottom;
    if (cw <= 0 || ch <= 0) return;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = cw; bi.bmiHeader.biHeight = -ch;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    sdc = GetDC(NULL);
    mdc = CreateCompatibleDC(sdc);
    bm = CreateDIBSection(sdc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!bm || !bits) { if (bm) DeleteObject(bm); DeleteDC(mdc); ReleaseDC(NULL, sdc); return; }
    oldbm = SelectObject(mdc, bm);
    px = (uint32_t *)bits;
    for (i = 0; i < cw * ch; i++) px[i] = 0x96000000u;          /* dim: black, alpha 150 */

    dw = ch * 4 / 5; if (dw > cw * 9 / 10) dw = cw * 9 / 10;
    dh = dw * 9 / 20;
    dx = (cw - dw) / 2; dy = (ch - dh) / 2;
    SetRect(&dr, dx, dy, dx + dw, dy + dh);
    br = CreateSolidBrush(RGB(255, 122, 0)); FillRect(mdc, &dr, br); DeleteObject(br);
    InflateRect(&dr, -dh / 40 - 2, -dh / 40 - 2);
    br = CreateSolidBrush(RGB(14, 22, 40)); FillRect(mdc, &dr, br); DeleteObject(br);

    bw = dw * 3 / 10; bh = dh * 28 / 100; by = dy + dh * 58 / 100;
    SetRect(&s_q_btn[0], dx + dw / 2 - bw - dw / 25, by, dx + dw / 2 - dw / 25, by + bh);
    SetRect(&s_q_btn[1], dx + dw / 2 + dw / 25, by, dx + dw / 2 + dw / 25 + bw, by + bh);
    SetBkMode(mdc, TRANSPARENT);
    ft = CreateFontA(-(dh * 17 / 100), 0, 0, 0, FW_MEDIUM, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, "Bahnschrift SemiCondensed");
    fb = CreateFontA(-(dh * 15 / 100), 0, 0, 0, FW_MEDIUM, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, "Bahnschrift SemiCondensed");
    oldf = SelectObject(mdc, ft);
    SetTextColor(mdc, RGB(255, 255, 255));
    SetRect(&dr, dx, dy + dh * 12 / 100, dx + dw, dy + dh * 50 / 100);
    DrawTextA(mdc, "Do you want to quit?", -1, &dr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(mdc, fb);
    for (i = 0; i < 2; i++) {
        int on = (s_q_sel == i);
        br = CreateSolidBrush(on ? RGB(255, 122, 0) : RGB(52, 60, 78));
        FillRect(mdc, &s_q_btn[i], br); DeleteObject(br);
        SetTextColor(mdc, on ? RGB(10, 10, 14) : RGB(200, 210, 225));
        DrawTextA(mdc, i ? "YES" : "NO", -1, &s_q_btn[i], DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    SelectObject(mdc, oldf);
    DeleteObject(ft); DeleteObject(fb);
    GdiFlush();
    for (y = dy; y < dy + dh; y++)                                /* the dialog itself is opaque */
        for (x = dx; x < dx + dw; x++)
            px[(size_t)y * cw + x] |= 0xFF000000u;

    bf.BlendOp = AC_SRC_OVER; bf.BlendFlags = 0; bf.SourceConstantAlpha = 255; bf.AlphaFormat = AC_SRC_ALPHA;
    sz.cx = cw; sz.cy = ch;
    UpdateLayeredWindow(s_q_hwnd, sdc, &o, &sz, mdc, &p0, 0, &bf, ULW_ALPHA);
    s_q_cw = cw; s_q_ch = ch; s_q_ox = o.x; s_q_oy = o.y;
    SelectObject(mdc, oldbm);
    DeleteObject(bm); DeleteDC(mdc); ReleaseDC(NULL, sdc);
}

static void quit_open(void)
{
    if (!s_q_hwnd) {
        WNDCLASSA wc;
        memset(&wc, 0, sizeof wc);
        wc.lpfnWndProc = quit_wndproc;
        wc.hInstance = GetModuleHandleA(NULL);
        wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
        wc.lpszClassName = "NhlQuitOverlay";
        RegisterClassA(&wc);
        s_q_hwnd = CreateWindowExA(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT, wc.lpszClassName, "",
                                   WS_POPUP, 0, 0, 1, 1, g.hwnd, NULL, wc.hInstance, NULL);
        if (!s_q_hwnd) return;
    }
    xbox_InputKeysClear();            /* nothing the game saw as held stays held */
    nhl_input_block = 1; s_unblock_wait = 0; s_pad_valid = 0;     /* the game sees neutral pads while this is up */
    s_q_sel = 0; s_q_active = 1;
    xbox_time_pause_begin();          /* the game's clocks stop; present() holds below */
    xa2_set_muted(1);
    quit_draw();
    ShowWindow(s_q_hwnd, SW_SHOWNOACTIVATE);
}

static void quit_close(void)
{
    if (s_q_active) {
        xa2_set_muted(0); xbox_time_pause_end();
        s_unblock_wait = 1; s_unblock_t = GetTickCount();         /* neutral until the buttons are released */
    }
    s_q_active = 0;
    s_set_active = 0; s_set_armed = 0; s_set_style = 0;
    if (s_q_hwnd) ShowWindow(s_q_hwnd, SW_HIDE);
}

/* Any controller moves through the overlays like the keyboard: D-pad or left stick
 * to choose and change, A to confirm, B or Start to close. Other controllers do nothing. */
typedef struct { DWORD pkt; WORD buttons; BYTE lt, rt; SHORT lx, ly, rx, ry; } NhlPadState;
static void lxov_warm(void);
#ifndef HITZ_LINUX   /* on Linux the toolkit declares it; NhlPadState has XINPUT_STATE's layout */
#include <xinput.h>
#endif
#define XInputGetState(u, s) XInputGetState((u), (XINPUT_STATE *)(s))
#include "../overrides/sdl3_pads.h"
/* One pad for the overlays, through the same host pads the game reads (SDL3: any controller; on
 * Linux XInput is only a stub), XInput where SDL3 is not running. */
static DWORD ovl_pad(DWORD k, NhlPadState *st)
{
    XINPUT_STATE x;
    DWORD r = sdl3_pads_active() ? sdl3_pads_get(k, &x) : (k < 4 ? XInputGetState(k, (void *)&x) : 1);
    if (r != 0) return r;
    st->pkt = x.dwPacketNumber; st->buttons = x.Gamepad.wButtons;
    st->lt = x.Gamepad.bLeftTrigger; st->rt = x.Gamepad.bRightTrigger;
    st->lx = x.Gamepad.sThumbLX; st->ly = x.Gamepad.sThumbLY; st->rx = x.Gamepad.sThumbRX; st->ry = x.Gamepad.sThumbRY;
    return 0;
}
/* Every connected pad moves the overlays: buttons together, the stick pushed furthest. */
static DWORD ovl_pad_any(NhlPadState *st)
{
    NhlPadState p;
    DWORD k, any = 0;
    memset(st, 0, sizeof *st);
    for (k = 0; k < 8; k++) {
        if (ovl_pad(k, &p) != 0) continue;
        any = 1;
        st->pkt += p.pkt; st->buttons |= p.buttons;
        if (p.lt > st->lt) st->lt = p.lt;
        if (p.rt > st->rt) st->rt = p.rt;
        if (abs(p.lx) > abs(st->lx)) st->lx = p.lx;
        if (abs(p.ly) > abs(st->ly)) st->ly = p.ly;
        if (abs(p.rx) > abs(st->rx)) st->rx = p.rx;
        if (abs(p.ry) > abs(st->ry)) st->ry = p.ry;
    }
    return any ? 0 : 1;
}
static int quit_key(WPARAM w, LPARAM l, int down);
static WORD s_pad_prev;
static DWORD s_pad_rep;

static void pad_overlay_poll(void)
{
    NhlPadState st;
    WORD b, press, dirs;
    DWORD now = GetTickCount();
    if (!s_q_active) return;
    if (ovl_pad_any(&st) != 0) { s_pad_prev = 0; s_pad_valid = 1; return; }
    b = st.buttons;
    if (st.lx < -16000) b |= 0x0004;
    if (st.lx > 16000)  b |= 0x0008;
    if (st.ly > 16000)  b |= 0x0001;
    if (st.ly < -16000) b |= 0x0002;
    if (!s_pad_valid) { s_pad_prev = b; s_pad_valid = 1; return; }   /* what was held when it opened is not a press */
    if (s_set_style == 1 && s_gm_page == 2) { s_pad_prev = b; return; }   /* the controls page reads every pad itself */
    press = (WORD)(b & ~s_pad_prev);
    dirs = (WORD)(b & 0x000F);
    if (press & 0x1000) quit_key(VK_RETURN, 0, 1);                /* A */
    if (press & 0x2000) quit_key(VK_ESCAPE, 0, 1);                /* B */
    else if ((press & 0x0020) && s_set_active) quit_key(VK_ESCAPE, 0, 1);   /* Back toggles the settings menu */
    else if (press & 0x0010) quit_key(VK_ESCAPE, 0, 1);           /* Start */
    if (s_q_active) {
        WORD fire = 0;
        if (press & 0x000F) { fire = (WORD)(press & 0x000F); s_pad_rep = now + 350; }
        else if (dirs && now >= s_pad_rep) { fire = dirs; s_pad_rep = now + 110; }   /* held: repeat */
        if (fire & 0x0001) quit_key(VK_UP, 0, 1);
        else if (fire & 0x0002) quit_key(VK_DOWN, 0, 1);
        else if (fire & 0x0004) quit_key(VK_LEFT, 0, 1);
        else if (fire & 0x0008) quit_key(VK_RIGHT, 0, 1);
    }
    s_pad_prev = b;
}

/* After an overlay closes, the game keeps seeing neutral pads until the buttons are let go, so the
 * press that closed it is not also a press in the game. */
static void pad_unblock_tick(void)
{
    NhlPadState st;
    if (!s_unblock_wait) return;
    if (ovl_pad_any(&st) != 0 || (st.buttons == 0 && st.lx > -16000 && st.lx < 16000 &&
                                        st.ly > -16000 && st.ly < 16000) ||
        GetTickCount() - s_unblock_t > 2000) {
        nhl_input_block = 0;
        s_unblock_wait = 0;
    }
}

static void set_open(void)
{
    s_set_active = 1; s_set_sel = 0; s_set_armed = 0;
    quit_open();
}

/* Pause > Options > RECOMP SETTINGS (the hook runs on the game thread; the screen opens at the next
 * present, where the overlays live). */
void hitz_menu_request(void) { InterlockedExchange(&s_menu_request, 1); }
static volatile LONG s_exit_request;
void hitz_exit_request(void) { InterlockedExchange(&s_exit_request, 1); }   /* B on the main menu */
static volatile LONG s_reset_request;
void hitz_reset_request(void) { InterlockedExchange(&s_reset_request, 1); } /* Options > RESET PROGRESS */

static void gm_open_poll(void)
{
    static int at = -2;
    if (at == -2) { const char *e = getenv("RECOMP_MENU_AT"); at = e ? atoi(e) : -1; }   /* debug: open at frame N */
    if (at > 0 && (int)g.flips >= at) { at = -1; s_menu_request = 1; }
    if (InterlockedExchange(&s_exit_request, 0) && !s_q_active) { s_q_mode = 0; quit_open(); return; }
    if (InterlockedExchange(&s_reset_request, 0) && !s_q_active) { s_q_mode = 1; quit_open(); return; }
    if (!InterlockedExchange(&s_menu_request, 0) || s_q_active) return;
    s_set_style = 1; s_gm_page = 0;
    s_set_active = 1; s_set_sel = 0; s_set_armed = 0;
    quit_open();
    if (!s_set_style) set_draw();                 /* fell back to the plain menu */
}

/* Back on any controller: the settings menu (like F1). Called once per frame while no
 * overlay is open. The game never sees Back (usb_gamepad.c hides it; its menus never used it).
 * Any pad, not only the first: which pad is "1" depends on the order the host found them. */
static void pad_open_poll(void)
{
    static WORD prev[8];
    NhlPadState st;
    WORD b;
    DWORD k;
    if (s_q_active) return;
    for (k = 0; k < 8; k++) {
        if (ovl_pad(k, &st) != 0) { prev[k] = 0; continue; }
        b = st.buttons;
        if ((b & 0x0020) && !(prev[k] & 0x0020)) {   /* Back */
            prev[k] = b;
            s_set_style = hm_ready() ? 1 : 0;
            set_open();
            return;
        }
        prev[k] = b;
    }
}

/* Per frame: follow the game window when it moves or is resized. */
static void quit_tick(void)
{
    RECT cr;
    POINT o = { 0, 0 };
    if (!s_q_active || !g.hwnd) return;
    if (IsIconic(g.hwnd)) return;
    if (s_q_hwnd && !IsWindowVisible(s_q_hwnd)) {      /* hidden behind our back: show it again, on top, redrawn */
        ShowWindow(s_q_hwnd, SW_SHOWNOACTIVATE);
        SetWindowPos(s_q_hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        s_q_cw = 0;                                    /* forces the redraw below */
    }
    GetClientRect(g.hwnd, &cr);
    ClientToScreen(g.hwnd, &o);
    if (cr.right != s_q_cw || cr.bottom != s_q_ch || o.x != s_q_ox || o.y != s_q_oy) quit_draw();
}

/* Clear progress: the saves go, then the game starts over (what it holds in memory would otherwise be
 * saved again), in the same folder with the same command line. */
extern int hitz_clear_progress(void);   /* kernel_path.c */
static void restart_game(const char *why)
{
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    WCHAR exe[MAX_PATH], dir[MAX_PATH];
    WCHAR pid[16];
    SetEnvironmentVariableW(L"RECOMP_MOD", NULL);   /* the new run reads settings.ini */
    /* the new run waits for this one to be gone before it touches its files (kernel_path.c: the
     * patches it rebuilds or deletes are still open here), and may take the foreground: we have it
     * now, and this window is gone before the new one opens */
    swprintf_s(pid, 16, L"%lu", GetCurrentProcessId());
    SetEnvironmentVariableW(L"RECOMP_RESTART_OF", pid);
    AllowSetForegroundWindow(ASFW_ANY);
    memset(&si, 0, sizeof si); si.cb = sizeof si;
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    GetCurrentDirectoryW(MAX_PATH, dir);
    if (CreateProcessW(exe, GetCommandLineW(), NULL, NULL, FALSE, 0, NULL, dir, &si, &pi)) {
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }
    HITZ_NOTE_EXIT(why);
    TerminateProcess(GetCurrentProcess(), 0);
}
static void clear_and_restart(void)
{
    hitz_clear_progress();
    restart_game("progress cleared: restarting");
}
/* the MOD row's pick into settings.ini, then the game starts over with it */
static void mod_save_and_restart(void)
{
    WCHAR base[MAX_PATH], ini[MAX_PATH];
    if (hitz_base_w(base, MAX_PATH)) {
        swprintf_s(ini, MAX_PATH, L"%s\\NHLHitz2003\\settings.ini", base);
        WritePrivateProfileStringW(L"mods", L"active", s_mod_pick ? s_mods[s_mod_pick - 1].id : L"", ini);
    }
    fprintf(stderr, "[MODS] switching to %S: restarting\n", s_mod_pick ? s_mods[s_mod_pick - 1].id : L"(none)");
    restart_game("mod switched: restarting");
}

/* A key message for the game window; 1 when the overlay took it. */
/* NO on "restart now?": back on the mods page, the pick as it was */
static void mods_back(void)
{
    s_q_mode = 0; s_set_active = 1; s_set_style = 1; s_gm_page = 3; s_mod_pick = s_mod_cur;
    set_draw();
}
static int quit_key(WPARAM w, LPARAM l, int down)
{
    int repeat = (l & (1L << 30)) != 0;
#ifdef XRDBG
    if (w == VK_DELETE) {                 /* debug kit: mark a graphical problem; the game never sees the key */
        if (down && !repeat) xrdbg_mark();
        return 1;
    }
#endif
    if (s_q_active && s_set_active) return set_key(w, l, down);
    if (w == VK_ESCAPE) {
        if (down && !repeat) { if (s_q_active) quit_close(); else { s_q_mode = 0; quit_open(); } }
        return 1;
    }
    if (!s_q_active) return 0;
    if (down && (w == VK_UP || w == VK_DOWN || w == 'W' || w == 'S')) {
        s_q_sel = (w == VK_UP || w == 'W') ? 0 : 1;
        quit_draw();
    } else if (down && (w == VK_LEFT || w == VK_RIGHT || w == VK_TAB || w == 'A' || w == 'D')) {
        s_q_sel = (w == VK_LEFT || w == 'A') ? 0 : (w == VK_RIGHT || w == 'D') ? 1 : !s_q_sel;
        quit_draw();
    } else if (down && !repeat && (w == VK_RETURN || w == VK_SPACE)) {
        if (s_q_sel && s_q_mode == 2) mod_save_and_restart();
        if (s_q_sel && s_q_mode) clear_and_restart();
        if (s_q_sel) { HITZ_NOTE_EXIT("quit chosen in the Esc menu"); TerminateProcess(GetCurrentProcess(), 0); }
        if (s_q_mode == 2) { mods_back(); return 1; }
        quit_close();
    } else if (down && !repeat && w == 'Y') {
        if (s_q_mode == 2) mod_save_and_restart();
        if (s_q_mode) clear_and_restart();
        HITZ_NOTE_EXIT("quit chosen in the Esc menu");
        TerminateProcess(GetCurrentProcess(), 0);
    } else if (down && !repeat && w == 'N') {
        if (s_q_mode == 2) { mods_back(); return 1; }
        quit_close();
    }
    return 1;
}

static LRESULT CALLBACK wndproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
#ifdef XRDBG
    if(hitz_debug_banner_message(h,m,w,l))return 0;
#endif
    switch (m) {
    case WM_SIZE:
        if (aspect_on() && w != SIZE_MINIMIZED) aspect_on_size();
        break;
    case WM_SIZING:                 /* RECOMP_ASPECT_4_3, windowed: the dragged frame stays 4:3 */
        if (aspect_window()) { aspect_sizing(h, (int)w, (RECT *)l); return TRUE; }
        break;
    case WM_GETMINMAXINFO:          /* ... and so does the maximised window */
        if (aspect_window()) { aspect_minmax(h, (MINMAXINFO *)l); return 0; }
        break;
    case WM_WINDOWPOSCHANGING:      /* ... and any other resize (SetWindowPos, snapping) */
        if (aspect_window()) aspect_poschanging(h, (WINDOWPOS *)l);
        break;
    case WM_CLOSE:
    case WM_DESTROY:
        /* The guest threads keep running; ExitProcess can wait on them. */
        HITZ_NOTE_EXIT("the game window was closed");
        TerminateProcess(GetCurrentProcess(), 0);
        return 0;
    case WM_KEYDOWN: case WM_SYSKEYDOWN:
        if (w == VK_F11 && f11_on()) {  /* RECOMP_F11_FULLSCREEN: ours, never the game's */
            if (!(l & (1L << 30))) user_toggle_fullscreen(h);
            return 0;
        }
        if (w == VK_RETURN && (l & (1L << 29)) && f11_on()) {   /* Alt+Enter, like F11 */
            if (!(l & (1L << 30))) user_toggle_fullscreen(h);
            return 0;
        }
        if (w == VK_F1) {                  /* settings menu */
            if (!(l & (1L << 30))) { if (!s_q_active) { s_set_style = hm_ready() ? 1 : 0; set_open(); } else if (s_set_active) quit_close(); }
            return 0;
        }
        if (w == VK_F12) {                 /* bug capture (bugcap_frame), written at the frame's end; with Ctrl,
                                            * website captures (site_pair_frame) */
            if (!(l & (1L << 30)) && dev_keys()) {   /* tester keys: off in a release (dev_keys) */
                if (GetKeyState(VK_CONTROL) < 0) InterlockedExchange(&s_site_req, GetKeyState(VK_SHIFT) < 0 ? 2 : 1);
                else InterlockedExchange(&s_bugcap_req, 1);
            }
            return 0;
        }
        if (w == VK_F9) {                  /* clips (hitz_clips_render.h): the last 20 s, a recording, renders */
            if (!(l & (1L << 30))) clips_key(GetKeyState(VK_SHIFT) < 0, GetKeyState(VK_CONTROL) < 0);
            return 0;
        }
        if (w == VK_F8) {                  /* dedicated hi-res toggle; ignore native 1x and repeats */
            if (!(l & (1L << 30)) && s_scale_f >= 2.0f && !set_disabled(IT_HIRES)) {
                set_put(IT_HIRES, !s_hires);
                if (s_set_active) set_draw();
            }
            return 0;
        }
        if (quit_key(w, l, 1)) return 0;   /* ESC quit overlay */
        if (!(l & (1L << 30)))          /* not an auto-repeat */
            keylog((int)w, 1);
        xbox_InputKeySet((int)w, 1);
        return 0;
    case WM_KEYUP: case WM_SYSKEYUP:
        if (w == VK_F11 && f11_on()) return 0;
        if (w == VK_RETURN && m == WM_SYSKEYUP && f11_on()) return 0;   /* the Alt+Enter release */
        if (w == VK_F1 || w == VK_F8 || w == VK_F9 || w == VK_F12) return 0;
        if (quit_key(w, l, 0)) return 0;
        keylog((int)w, 0);
        xbox_InputKeySet((int)w, 0);
        return 0;
    case WM_SETCURSOR:              /* borderless fullscreen: no mouse pointer over the game */
        if (s_fs && LOWORD(l) == HTCLIENT) { SetCursor(NULL); return TRUE; }
        break;
    case WM_KILLFOCUS:
        xbox_InputKeysClear();
        break;
    }
    return DefWindowProcA(h, m, w, l);
}

static int init_pipeline(void);
static void shader_prewarm(void);

static FILE *open_graphics_report(void)
{
#if defined(NHL_RELEASE) || defined(XRDBG)
    WCHAR path[MAX_PATH];
    DWORD length = hitz_base_w(path,MAX_PATH);
    if (!length || length > MAX_PATH - 40) return NULL;
    wcscat_s(path,MAX_PATH,L"\\NHLHitz2003");
    CreateDirectoryW(path,NULL);
#ifdef XRDBG
    wcscat_s(path,MAX_PATH,L"\\debug");
    CreateDirectoryW(path,NULL);
#endif
    wcscat_s(path,MAX_PATH,L"\\graphics.txt");
    return _wfopen(path,L"w+b");
#else
    return NULL;
#endif
}

static int init_window_and_device(void)
{
    WNDCLASSA wc;
    D3D_FEATURE_LEVEL fl, want[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1,
                                     D3D_FEATURE_LEVEL_10_0 };
    HRESULT hr;
    UINT flags = 0;

    if (g.inited) return !g.failed;
    g.inited = 1;
    g.vsync = getenv("RECOMP_D3D11_VSYNC") && getenv("RECOMP_D3D11_VSYNC")[0] == '1';
    settings_load();
    { const char *v=getenv("RECOMP_D3D11_LOG"); g.log=v && strcmp(v,"0")!=0; }
    g.hash_every_use = getenv("RECOMP_D3D11_HASH_EVERY_USE") != NULL;
    g.dump_prefix = getenv("RECOMP_FB_DUMP");
    if (getenv("RECOMP_FB_WINDOW_DUMP_EVERY"))
        g.dump_every = (uint32_t)atoi(getenv("RECOMP_FB_WINDOW_DUMP_EVERY"));
    g.t0 = GetTickCount();

    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = wndproc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
    wc.hIcon = LoadIconA(wc.hInstance, MAKEINTRESOURCEA(1));   /* resources/nhl_hitz_pro.rc */
    wc.lpszClassName = "NhlD3D11Backend";
    RegisterClassA(&wc);
    g.hwnd = CreateWindowExA(0, wc.lpszClassName, 
#ifdef NHL_RELEASE
        HITZ_FULL_NAME,
#else
        HITZ_FULL_NAME " - D3D11 back end",
#endif

                             WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 656, 519,
                             NULL, NULL, wc.hInstance, NULL);
    if (!g.hwnd) { logf_("CreateWindow failed (%lu)\n", GetLastError()); g.failed = 1; return 0; }
    SetForegroundWindow(g.hwnd);                  /* a restart (a mod switch) comes back in front, focused */
#ifdef XRDBG
    hitz_debug_banner_attach(g.hwnd);
#endif
    if (f11_on() && (getenv("RECOMP_D3D11_FULLSCREEN")
        ? atoi(getenv("RECOMP_D3D11_FULLSCREEN")) != 0 : want_fullscreen_at_start())) toggle_fullscreen(g.hwnd);

#ifndef HITZ_PLAYER_BUILD
    if (getenv("RECOMP_D3D11_DEBUG")) flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif
    {
        FILE *report = open_graphics_report();
#ifdef XRDBG
        /* Keep selection failures in the session even if a separate report cannot be opened. */
        if (!report) report = stderr;
#endif
        hr = hitz_create_graphics_device(flags, want, 3, &g.dev, &fl, &g.ctx, report);
#ifdef XRDBG
        if (report && report != stderr) {
            char line[1024];
            fflush(report);
            rewind(report);
            while (fgets(line,sizeof line,report)) fprintf(stderr,"[GPU] %s",line);
            fprintf(stderr,"[GPU] D3D11 device result=0x%08lX feature_level=0x%X\n",
                (unsigned long)hr,SUCCEEDED(hr) ? (unsigned)fl : 0);
            fflush(stderr);
        }
#endif
        if (report && report != stderr) fclose(report);
    }
#ifndef HITZ_LINUX
    if (SUCCEEDED(hr)) {   /* the Linux overlay's shaders into the cache (see k_hlsl_lxov) */
        lxov_warm();
    }
#endif
    if (FAILED(hr)) {
        logf_("D3D11CreateDevice failed 0x%08lX\n", (unsigned long)hr);
        g.failed = 1;
        return 0;
    }
    logf_("device up, feature level 0x%X\n", (unsigned)fl);
    video_log_state("device-ready");
    shader_prewarm();
    if (!init_pipeline()) {
        g.failed = 1;
#ifdef HITZ_LINUX
        {   /* never a game that only sounds: say why and stop */
            extern void hitz_linux_fatal(const char *msg);
            hitz_linux_fatal("The game's graphics could not start: its prepared shaders are missing.\n\n"
                             "Open the Rinkmastered app and press Play, or use Repair in its settings.");
        }
#endif
        return 0;
    }
    /* Controller activity does not reset Windows' keyboard/mouse idle timers.
     * Hold both requests on the window/render thread for its lifetime. Windows
     * removes them when this thread/process exits, including forced exits.
     * ES_CONTINUOUS avoids per-frame calls or a polling timer. */
    if (!SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED))
        fprintf(stderr, "[POWER] Unable to prevent idle display-off/sleep (error=%lu)\n", GetLastError());
    else
        fprintf(stderr, "[POWER] Idle display-off and system sleep inhibited while the game is running\n");
    return 1;
}

/* (Re)create the swap chain for a w x h presentation. */
static int s_fs;                    /* borderless fullscreen is on (defined with toggle_fullscreen) */

/* The window's DPI as a percentage of 96 (the process is per-monitor DPI aware). */
static int dpi_pct(HWND h)
{
    typedef UINT (WINAPI *get_dpi_fn)(HWND);
    HMODULE u32 = GetModuleHandleA("user32.dll");
    get_dpi_fn f = u32 ? (get_dpi_fn)(void *)GetProcAddress(u32, "GetDpiForWindow") : NULL;
    UINT d = f ? f(h) : 96;
    return d ? (int)(d * 100 / 96) : 100;
}

static int ensure_swap(uint32_t w, uint32_t h)
{
    HRESULT hr;

    if (g.swap && g.swap_w == w && g.swap_h == h) return 1;
    if (g.swap) {
        int pct = aspect_on() ? dpi_pct(g.hwnd) : 100;
        RECT r = { 0, 0, (LONG)(w * pct / 100), (LONG)(h * pct / 100) };
        if (g.back) { ID3D11Texture2D_Release(g.back); g.back = NULL; }
        hr = IDXGISwapChain_ResizeBuffers(g.swap, 0, w, h, DXGI_FORMAT_UNKNOWN, 0);
        if (FAILED(hr)) { logf_("ResizeBuffers 0x%08lX\n", (unsigned long)hr); return 0; }
        AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
        if (!s_fs)                  /* fullscreen keeps the monitor-sized window */
            SetWindowPos(g.hwnd, NULL, 0, 0, r.right - r.left, r.bottom - r.top,
                         SWP_NOMOVE | SWP_NOZORDER);
    } else {
        IDXGIDevice *dxd = NULL;
        IDXGIAdapter *ad = NULL;
        IDXGIFactory *fac = NULL;
        DXGI_SWAP_CHAIN_DESC sd;
        int pct = aspect_on() ? dpi_pct(g.hwnd) : 100;
        RECT r = { 0, 0, (LONG)(w * pct / 100), (LONG)(h * pct / 100) };

        AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
        if (!s_fs)                  /* fullscreen keeps the monitor-sized window */
            SetWindowPos(g.hwnd, NULL, 0, 0, r.right - r.left, r.bottom - r.top,
                         SWP_NOMOVE | SWP_NOZORDER);
        memset(&sd, 0, sizeof sd);
        sd.BufferDesc.Width = w;
        sd.BufferDesc.Height = h;
        sd.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        sd.SampleDesc.Count = 1;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.BufferCount = 1;
        sd.OutputWindow = g.hwnd;
        sd.Windowed = TRUE;
        sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        hr = ID3D11Device_QueryInterface(g.dev, &IID_IDXGIDevice, (void **)&dxd);
        if (SUCCEEDED(hr)) hr = IDXGIDevice_GetAdapter(dxd, &ad);
        if (SUCCEEDED(hr)) hr = IDXGIAdapter_GetParent(ad, &IID_IDXGIFactory, (void **)&fac);
        if (SUCCEEDED(hr)) hr = IDXGIFactory_CreateSwapChain(fac, (IUnknown *)g.dev, &sd, &g.swap);
        if (SUCCEEDED(hr)) IDXGIFactory_MakeWindowAssociation(fac, g.hwnd, DXGI_MWA_NO_ALT_ENTER);
        if (fac) IDXGIFactory_Release(fac);
        if (ad) IDXGIAdapter_Release(ad);
        if (dxd) IDXGIDevice_Release(dxd);
        if (FAILED(hr)) { logf_("CreateSwapChain 0x%08lX\n", (unsigned long)hr); g.failed = 1; return 0; }
    }
    hr = IDXGISwapChain_GetBuffer(g.swap, 0, &IID_ID3D11Texture2D, (void **)&g.back);
    if (FAILED(hr)) { logf_("GetBuffer 0x%08lX\n", (unsigned long)hr); g.failed = 1; return 0; }
    g.swap_w = w;
    g.swap_h = h;
    logf_("swap chain %ux%u\n", w, h);
    return 1;
}

static RenderTarget *get_rt(const Nv2aSurface *s, uint32_t color_format)
{
    RenderTarget *r;
    int i;
    D3D11_TEXTURE2D_DESC td;
    HRESULT hr;
    DXGI_FORMAT format = hitz_rt_dxgi_format(color_format);

    if (format == DXGI_FORMAT_UNKNOWN) {
        static unsigned warned;
        if (warned++ < 8) logf_("unsupported surface color format %X va=%08X bpp=%u\n", color_format,s->color_va,s->bytes_per_pixel);
        return NULL;
    }
    for (i = 0; i < g.nrt; i++)
        if (g.rt[i].va == s->color_va && g.rt[i].w == s->width && g.rt[i].h == s->height && g.rt[i].color_format == color_format)
            return &g.rt[i];
    /* A guest allocation can be reused with another storage format. Remove
     * its previous view so render-to-texture lookup cannot sample stale data. */
    for (i = 0; i < g.nrt; i++)
        if (g.rt[i].va == s->color_va && g.rt[i].w == s->width && g.rt[i].h == s->height) break;
    if (i < g.nrt || g.nrt >= MAX_RT) {
        /* Drop the least used entry. */
        int worst = i < g.nrt ? i : 0;
        if (i == g.nrt)
            for (i = 1; i < g.nrt; i++) if (g.rt[i].uses < g.rt[worst].uses) worst = i;
        s_asp_last = NULL;
        ID3D11RenderTargetView_Release(g.rt[worst].rtv);
        if (g.rt[worst].mrtv) ID3D11RenderTargetView_Release(g.rt[worst].mrtv);
        if (g.rt[worst].mtex) ID3D11Texture2D_Release(g.rt[worst].mtex);
        ID3D11Texture2D_Release(g.rt[worst].tex);
        if (g.rt[worst].srv) ID3D11ShaderResourceView_Release(g.rt[worst].srv);
        if (g.rt[worst].dsv) ID3D11DepthStencilView_Release(g.rt[worst].dsv);
        if (g.rt[worst].dtex) ID3D11Texture2D_Release(g.rt[worst].dtex);
        g.rt[worst] = g.rt[--g.nrt];
    }
    r = &g.rt[g.nrt];
    memset(r, 0, sizeof *r);
    memset(&td, 0, sizeof td);
    td.Width = rt_phys_w(s->width, s->height);       /* internal resolution: a multiple of the Xbox's */
    td.Height = rt_phys_h(s->height);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = format;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    hr = ID3D11Device_CreateTexture2D(g.dev, &td, NULL, &r->tex);
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreateRenderTargetView(g.dev, (ID3D11Resource *)r->tex, NULL, &r->rtv);
    if (SUCCEEDED(hr) && msaa_effective() > 1) {      /* the surface the game draws to */
        D3D11_TEXTURE2D_DESC md = td;
        md.SampleDesc.Count = (UINT)msaa_effective();
        md.BindFlags = D3D11_BIND_RENDER_TARGET;
        if (SUCCEEDED(ID3D11Device_CreateTexture2D(g.dev, &md, NULL, &r->mtex)) &&
            SUCCEEDED(ID3D11Device_CreateRenderTargetView(g.dev, (ID3D11Resource *)r->mtex, NULL, &r->mrtv))) {
            r->ms = (uint8_t)msaa_effective();
        } else {
            if (r->mtex) ID3D11Texture2D_Release(r->mtex);
            r->mtex = NULL; r->mrtv = NULL; r->ms = 0;
        }
    }
    if (FAILED(hr)) {
        logf_("render target %ux%u failed 0x%08lX\n", s->width, s->height, (unsigned long)hr);
        if (r->tex) ID3D11Texture2D_Release(r->tex);
        return NULL;
    }
    r->va = s->color_va;
    r->color_format = color_format; r->bytes_per_pixel = s->bytes_per_pixel; r->dxgi_format = format;
    r->w = s->width;
    r->h = s->height;
    g.nrt++;
    if (color_format == 1 || color_format == 2) {
        /* These are X1 formats: the padding bit is fixed, not shader alpha. */
        float c[4] = {0,0,0,color_format == 2 ? 1.0f : 0.0f};
        batch_clear_color(g.ctx, r->rtv, c);
        if (r->mrtv) batch_clear_color(g.ctx, r->mrtv, c);
    }
    if (s->bytes_per_pixel == 2)
        logf_("16-bit render surface va=%08X %ux%u NVfmt=%X DXGIfmt=%u\n", r->va,r->w,r->h,color_format,format);
    if (g.log)
        logf_("new render surface #%d va=0x%08X %ux%u pitch=%u aa=%ux%u\n", g.nrt,
              s->color_va, s->width, s->height, s->pitch, s->aa_sx, s->aa_sy);
    if (g.log)
        logf_("effective render surface va=%08X scale=%d pixels=%ux%u msaa=%u requested_msaa=%d anisotropy=%d\n",
              r->va, s_scale, td.Width, td.Height, r->ms ? (unsigned)r->ms : 1u, s_msaa, s_aniso);
    return r;
}

/* ---- shaders, buffers and state objects ----------------------------------
 *
 * One vertex format, taken straight from Nv2aVertex (28 bytes). The vertex
 * shader turns surface pixels into clip space and puts w = 1/rhw back so the
 * rasteriser interpolates colour and texel UVs perspective-correct.
 */
#define VB_BYTES (8u * 1024u * 1024u)

typedef struct {
    float    surf_w, surf_h, zscale, aref;     /* aref 0..255 */
    uint32_t atest, afunc, textured, pad0;
    float    inv_w, inv_h, pad1, pad2;         /* 1/texture size: UVs arrive in texels */
    float    wsy_s, wsy_o, wspad0, wspad1;     /* wide menus: a model's y scale and offset (0: none) */
} DrawConsts;

static const char k_hlsl[] =
    "cbuffer C : register(b0) { float2 surf; float zscale; float aref;\n"
    "                           uint atest; uint afunc; uint textured; uint pad0;\n"
    "                           float2 isz; float2 pad1;\n"
    "                           float2 wsy; float2 wspad; };   // wsy: menu models' y scale, offset\n"
    "Texture2D tex0 : register(t0);\n"
    "SamplerState smp0 : register(s0);\n"
    "struct VI { float3 p : POSITION; float rhw : RHW; float4 c : COLOR;\n"
    "            float2 uv : TEXCOORD0; };\n"
    "struct VO { float4 pos : SV_Position; float4 c : COLOR; float2 uv : TEXCOORD0; };\n"
    "VO vs_main(VI i) {\n"
    "  VO o;\n"
    "  float w = (i.rhw > 1e-12) ? 1.0 / i.rhw : 1.0;\n"
    "  float cx = (i.p.x / surf.x * 2.0 - 1.0) * (pad1.x != 0.0 ? pad1.x : 1.0) + pad1.y;\n"
    "  float cy = (1.0 - i.p.y / surf.y * 2.0) * (wsy.x != 0.0 ? wsy.x : 1.0) + wsy.y;\n"
    "  float cz = saturate(i.p.z * zscale);\n"
    "  o.pos = float4(cx * w, cy * w, cz * w, w);\n"
    "  o.c = i.c; o.uv = i.uv;\n"
    "  return o;\n"
    "}\n"
    "float4 ps_main(VO i) : SV_Target {\n"
    "  float4 c = i.c;\n"
    "  if (textured) c *= tex0.Sample(smp0, i.uv * isz);\n"
    "  if (atest) {\n"
    "    int a = (int)(c.a * 255.0 + 0.5); int r = (int)(aref + 0.5);\n"
    "    bool ok = true;\n"
    "    if (afunc == 0) ok = false;\n"
    "    else if (afunc == 1) ok = a < r;\n"
    "    else if (afunc == 2) ok = a == r;\n"
    "    else if (afunc == 3) ok = a <= r;\n"
    "    else if (afunc == 4) ok = a > r;\n"
    "    else if (afunc == 5) ok = a != r;\n"
    "    else if (afunc == 6) ok = a >= r;\n"
    "    if (!ok) discard;\n"
    "  }\n"
    "  return c;\n"
    "}\n";

static uint32_t s_cmp_n, s_cmp_vs_n;       /* RECOMP_FLIPTIME: compiles, of which vertex shaders */
static double   s_cmp_ms, s_cmp_vs_ms;

/* RECOMP_D3D11_SHADERCACHE=1: on-disk cache of compiled shader bytecode. One file per
 * (source, entry, target, compiler settings) in <exe dir>\shadercache (or
 * RECOMP_D3D11_SHADERCACHE_DIR). A file is: magic, format, two independent 64-bit hashes of
 * the key text, source length, blob size, blob checksum, blob. Anything that does not match
 * exactly is ignored and recompiled; files are written to a temp name and renamed. */
static uint32_t s_sc_hit, s_sc_miss, s_sc_store;
static double s_sc_ms;
static volatile LONG s_sc_compiles, s_warm_blob_hits, s_warm_object_hits;
#define SHADER_WARM_MAX 512
static struct {
    uint64_t h1, h2;
    uint32_t srclen;
    ID3DBlob *blob;
    ID3D11VertexShader *vs;
    ID3D11PixelShader *ps;
} s_warm[SHADER_WARM_MAX];
static uint32_t s_nwarm;

static int sc_enabled(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_D3D11_SHADERCACHE");
        on = e && e[0] == '1';
    }
    return on;
}

static const char *sc_dir(void)
{
    static char dir[MAX_PATH];
    static int done;
    if (!done) {
        const char *e = getenv("RECOMP_D3D11_SHADERCACHE_DIR");
        if (e && e[0])
            snprintf(dir, sizeof dir, "%s", e);
        else {
            char *sl;
            GetModuleFileNameA(NULL, dir, sizeof dir);
            sl = strrchr(dir, '\\');
            if (sl) *sl = 0;
            strncat(dir, "\\shadercache", sizeof dir - strlen(dir) - 1);
        }
        CreateDirectoryA(dir, NULL);
        done = 1;
    }
    return dir;
}

static void sc_key(const char *src, size_t len, const char *entry, const char *target,
                   uint64_t *h1, uint64_t *h2, char *path, size_t pathcap)
{
    sc_hash_key(src, len, entry, target, h1, h2);
    snprintf(path, pathcap, "%s\\%s_%016llx.bin", sc_dir(), target, (unsigned long long)*h1);
}

static void sc_store(const char *path, uint64_t h1, uint64_t h2, size_t srclen, ID3DBlob *blob)
{
    if (sc_write(path,h1,h2,srclen,blob)) InterlockedIncrement((volatile LONG *)&s_sc_store);
}

/* Capture complete, owned HLSL input for the offline preparer. Opt-in: these
 * derived sources stay in the caller's local cache/analysis directory. */
static void shader_capture(const char *src,size_t len,const char *entry,const char *target)
{
    const char *dir=getenv("RECOMP_SHADER_CAPTURE_DIR");
    uint64_t h1,h2;char path[MAX_PATH+96],tmp[MAX_PATH+128];ScSourceHdr h;FILE *f;int ok,closed;
    if(!dir || !*dir || len>(4u<<20))return;
    sc_hash_key(src,len,entry,target,&h1,&h2);
    CreateDirectoryA(dir,NULL);
    snprintf(path,sizeof path,"%s\\%s_%016llx.hsrc",dir,target,(unsigned long long)h1);
    if(GetFileAttributesA(path)!=INVALID_FILE_ATTRIBUTES)return;
    snprintf(tmp,sizeof tmp,"%s.%lu.tmp",path,GetCurrentThreadId());
    memset(&h,0,sizeof h);h.magic=SC_SOURCE_MAGIC;h.format=1;h.srclen=(uint32_t)len;
    snprintf(h.entry,sizeof h.entry,"%s",entry);snprintf(h.target,sizeof h.target,"%s",target);
    f=fopen(tmp,"wb");if(!f)return;
    ok=fwrite(&h,sizeof h,1,f)==1 && fwrite(src,1,len,f)==len;closed=fclose(f)==0;
    if(!ok || !closed || !MoveFileExA(tmp,path,MOVEFILE_REPLACE_EXISTING))DeleteFileA(tmp);
}

/* Runs before the first game frame, and before shader workers are started.
 * The cache is then immutable: workers can safely AddRef prepared objects. */
static void shader_prewarm(void)
{
    const char *on=getenv("RECOMP_SHADER_PREWARM");
    char pattern[MAX_PATH+32],path[MAX_PATH+96];WIN32_FIND_DATAA fd;HANDLE find;
    uint64_t bytes=0;uint32_t rejected=0,vsn=0,psn=0;ULONGLONG began=GetTickCount64();
    if(!sc_enabled() || !on || on[0]!='1')return;
    snprintf(pattern,sizeof pattern,"%s\\*.bin",sc_dir());find=FindFirstFileA(pattern,&fd);
    if(find!=INVALID_HANDLE_VALUE) {
        do {
            ScHdr h;FILE *f;ID3DBlob *blob;ID3D11VertexShader *vs=NULL;ID3D11PixelShader *ps=NULL;
            HRESULT hr;int vertex=!strncmp(fd.cFileName,"vs_",3),pixel=!strncmp(fd.cFileName,"ps_",3);
            if((fd.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) || (!vertex && !pixel))continue;
            if(s_nwarm>=SHADER_WARM_MAX)break;
            snprintf(path,sizeof path,"%s\\%s",sc_dir(),fd.cFileName);f=fopen(path,"rb");if(!f)continue;
            memset(&h,0,sizeof h);hr=fread(&h,sizeof h,1,f)==1?S_OK:E_FAIL;fclose(f);
            if(FAILED(hr) || h.magic!=SC_MAGIC || h.format!=SC_FORMAT || !h.size || h.size>=(64u<<20)) {rejected++;continue;}
            if(bytes+h.size>(64u<<20))break;
            blob=sc_load(path,h.h1,h.h2,h.srclen);if(!blob){rejected++;continue;}
            if(vertex)hr=ID3D11Device_CreateVertexShader(g.dev,ID3D10Blob_GetBufferPointer(blob),ID3D10Blob_GetBufferSize(blob),NULL,&vs);
            else hr=ID3D11Device_CreatePixelShader(g.dev,ID3D10Blob_GetBufferPointer(blob),ID3D10Blob_GetBufferSize(blob),NULL,&ps);
            if(FAILED(hr)){ID3D10Blob_Release(blob);rejected++;continue;}
            s_warm[s_nwarm].h1=h.h1;s_warm[s_nwarm].h2=h.h2;s_warm[s_nwarm].srclen=h.srclen;
            s_warm[s_nwarm].blob=blob;s_warm[s_nwarm].vs=vs;s_warm[s_nwarm].ps=ps;s_nwarm++;
            bytes+=h.size;vsn+=vertex;psn+=pixel;
        }while(FindNextFileA(find,&fd));FindClose(find);
    }
    logf_("SHADER-PREWARM ready=%u vertex=%u pixel=%u rejected=%u bytes=%llu startup_ms=%llu\n",
          s_nwarm,vsn,psn,rejected,(unsigned long long)bytes,(unsigned long long)(GetTickCount64()-began));
}
static ID3DBlob *shader_warm_blob(uint64_t h1,uint64_t h2,size_t len)
{
    uint32_t i;
    for(i=0;i<s_nwarm;i++)if(s_warm[i].h1==h1 && s_warm[i].h2==h2 && s_warm[i].srclen==len) {
        ID3D10Blob_AddRef(s_warm[i].blob);InterlockedIncrement(&s_warm_blob_hits);return s_warm[i].blob;
    }
    return NULL;
}
static HRESULT shader_create_vs(ID3DBlob *blob,ID3D11VertexShader **out)
{
    uint32_t i;
    for(i=0;i<s_nwarm;i++)if(s_warm[i].blob==blob && s_warm[i].vs) {
        ID3D11VertexShader_AddRef(s_warm[i].vs);*out=s_warm[i].vs;InterlockedIncrement(&s_warm_object_hits);return S_OK;
    }
    return ID3D11Device_CreateVertexShader(g.dev,ID3D10Blob_GetBufferPointer(blob),ID3D10Blob_GetBufferSize(blob),NULL,out);
}
static HRESULT shader_create_ps(ID3DBlob *blob,ID3D11PixelShader **out)
{
    uint32_t i;
    for(i=0;i<s_nwarm;i++)if(s_warm[i].blob==blob && s_warm[i].ps) {
        ID3D11PixelShader_AddRef(s_warm[i].ps);*out=s_warm[i].ps;InterlockedIncrement(&s_warm_object_hits);return S_OK;
    }
    return ID3D11Device_CreatePixelShader(g.dev,ID3D10Blob_GetBufferPointer(blob),ID3D10Blob_GetBufferSize(blob),NULL,out);
}

/* The Linux overlay's shaders (drawn over the frame there: no layered windows). Its source is here on
 * Windows too: a Windows run compiles it once into the shader cache, and that cache seeds the Linux
 * build's (package_linux.py), whose players may have no HLSL compiler. */
static const char k_hlsl_lxov[] =
"Texture2D t0 : register(t0);\n"
"SamplerState s0 : register(s0);\n"
"struct V { float4 p : SV_Position; float2 uv : TEXCOORD0; };\n"
"V vs_o(uint id : SV_VertexID) { V o; float2 p = float2((id << 1) & 2, id & 2);\n"
"  o.uv = p; o.p = float4(p * float2(2, -2) + float2(-1, 1), 0, 1); return o; }\n"
"float4 ps_o(V i) : SV_Target { return t0.Sample(s0, i.uv); }\n";
static ID3DBlob *compile_hlsl_src(const char *src, size_t len, const char *entry, const char *target);
static void lxov_warm(void)
{
    ID3DBlob *w0 = compile_hlsl_src(k_hlsl_lxov, sizeof k_hlsl_lxov - 1, "vs_o", "vs_4_0");
    ID3DBlob *w1 = compile_hlsl_src(k_hlsl_lxov, sizeof k_hlsl_lxov - 1, "ps_o", "ps_4_0");
    if (w0) ID3D10Blob_Release(w0);
    if (w1) ID3D10Blob_Release(w1);
}
static ID3DBlob *compile_hlsl_src(const char *src, size_t len, const char *entry, const char *target)
{
    ID3DBlob *code = NULL, *err = NULL;
    LARGE_INTEGER q0, q1, qf;
    HRESULT hr;
    uint64_t k1 = 0, k2 = 0;
    char cpath[MAX_PATH + 64];
    double ms;
    int use_cache = sc_enabled();

    shader_capture(src,len,entry,target);
    QueryPerformanceCounter(&q0);
    QueryPerformanceFrequency(&qf);
    if (use_cache) {
        sc_key(src, len, entry, target, &k1, &k2, cpath, sizeof cpath);
        code = shader_warm_blob(k1,k2,len);
        if (!code) code = sc_load(cpath, k1, k2, len);
        if (code) {
            QueryPerformanceCounter(&q1);
            ms = 1000.0 * (double)(q1.QuadPart - q0.QuadPart) / (double)qf.QuadPart;
            InterlockedIncrement((volatile LONG *)&s_sc_hit);
            s_sc_ms += ms;
            s_cmp_n++;
            s_cmp_ms += ms;
            if (target[0] == 'v') { s_cmp_vs_n++; s_cmp_vs_ms += ms; }
            return code;
        }
        InterlockedIncrement((volatile LONG *)&s_sc_miss);
    }
    InterlockedIncrement(&s_sc_compiles);
    if (getenv("RECOMP_NO_HLSL")) {      /* test aid: as on a Linux PC with no HLSL compiler, the cache only */
        fprintf(stderr, "[D3DC] RECOMP_NO_HLSL: %s %s is not in the cache\n", entry, target);
        return NULL;
    }
    hr = D3DCompile(src, len, "d3d11_backend.hlsl", NULL, NULL,
                    entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &err);
    QueryPerformanceCounter(&q1);
    ms = 1000.0 * (double)(q1.QuadPart - q0.QuadPart) / (double)qf.QuadPart;
    s_cmp_n++;
    s_cmp_ms += ms;
    if (target[0] == 'v') {
        s_cmp_vs_n++;
        s_cmp_vs_ms += ms;
    }
    if (FAILED(hr)) {
        logf_("D3DCompile %s failed 0x%08lX: %s\n", entry, (unsigned long)hr,
              err ? (const char *)ID3D10Blob_GetBufferPointer(err) : "?");
        code = NULL;
    } else if (use_cache && code) {
        sc_store(cpath, k1, k2, len, code);
    }
    if (err) ID3D10Blob_Release(err);
    return code;
}

static ID3DBlob *compile_hlsl(const char *entry, const char *target)
{
    return compile_hlsl_src(k_hlsl, sizeof k_hlsl - 1, entry, target);
}

/* ---- register-combiner path ---- */
#include "d3d11_rc_hlsl.h"

typedef struct {
    uint32_t hdr[4], hdr2[4];
    float    fogc[4];
    float    uvs[4][4];
    uint32_t stg[16][4];
} RcConsts;

#define XVB_BYTES ((VB_BYTES / (uint32_t)sizeof(Nv2aVertex)) * (uint32_t)sizeof(Nv2aVertexExt))

/* One pixel shader per distinct combiner program (the words become literals; see SPEC in the
   hlsl). The generic dynamic shader (g.ps_rc) is the fallback if a specialisation fails. */
typedef struct { uint64_t key; ID3D11PixelShader *ps; } RcSpec;
#define RC_SPEC_MAX 4096
static RcSpec s_spec[RC_SPEC_MAX];
static uint32_t s_nspec, s_spec_fail;
static uint64_t s_spec_ms;

static uint32_t s_rc_cube;          /* the draw's stages with a cube map bound (bit = stage) */

/* The combiner shader's text with stage st a cube map: sampled by direction, its value used. Done on the text, not
 * with an #ifdef in it, so every other draw's shader keeps its text (the Linux shader seed is keyed by it). */
static size_t rc_cube_text(char *src, size_t len, uint32_t st)
{
    char from[5][160], to[5][80];
    int i;
    snprintf(from[0], 160, "Texture2D tx%u :", st);                snprintf(to[0], 80, "TextureCube tx%u :", st);
    snprintf(from[1], 160, "r = tx%u.Sample(sm%u, uv);", st, st);  snprintf(to[1], 80, "r = 0;");
    snprintf(from[2], 160, "tx%u.Sample(sm%u, tcs[%u].xy / ((tcs[%u].w != 0.0) ? tcs[%u].w : 1.0) * uvs[%u].xy)", st, st, st, st, st, st);
    snprintf(to[2], 80, "tx%u.Sample(sm%u, tcs[%u].xyz)", st, st, st);
    snprintf(from[3], 160, "if (NEEDS(%uu))", st);                 snprintf(to[3], 80, "if (true)");
    snprintf(from[4], 160, "if (mode == 3u) return float4(1, 1, 1, 1);"); snprintf(to[4], 80, "if (mode == 3u) return s;");
    src[len] = 0;
    for (i = 0; i < 5; i++) {
        char *p = strstr(src, from[i]);
        size_t a = strlen(from[i]), b = strlen(to[i]);
        if (!p) { if (i < 4) return 0; continue; }           /* the last is shared by the stages */
        memmove(p + b, p + a, len - (size_t)(p - src) - a + 1);
        memcpy(p, to[i], b);
        len = len - a + b;
    }
    return len;
}

static ID3D11PixelShader *rc_get_ps(const RcConsts *c)
{
    uint32_t n = c->hdr[0] & 255u, i;
    uint64_t h = 1469598103934665603ull;
    char *src;
    size_t cap, len;
    ID3DBlob *blob;
    ID3D11PixelShader *ps = NULL;
    DWORD t0;

    if (n > 8u) n = 8u;
    for (i = 0; i < 4; i++) { h ^= c->hdr[i]; h *= 1099511628211ull; }
    for (i = 0; i < n; i++) {
        uint32_t k;
        for (k = 0; k < 4; k++) { h ^= c->stg[2 * i][k]; h *= 1099511628211ull; }
    }
    if (s_rc_cube) { h ^= s_rc_cube; h *= 1099511628211ull; }
    for (i = 0; i < s_nspec; i++)
        if (s_spec[i].key == h) return s_spec[i].ps ? s_spec[i].ps : g.ps_rc;
    if (s_nspec >= RC_SPEC_MAX) return g.ps_rc;
    cap = sizeof k_hlsl_rc + 2048;
    src = (char *)malloc(cap);
    if (!src) return g.ps_rc;
    len = (size_t)snprintf(src, 2048, "#define SPEC 1\n#define SPEC_H0 %uu\n#define SPEC_H1 %uu\n"
                           "#define SPEC_H2 %uu\n#define SPEC_H3 %uu\n#define SPEC_N %uu\n#define SPEC_WORDS ",
                           c->hdr[0], c->hdr[1], c->hdr[2], c->hdr[3], n);
    for (i = 0; i < 8; i++)
        len += (size_t)snprintf(src + len, 2048 - len, "%suint4(%uu,%uu,%uu,%uu)", i ? "," : "",
                                i < n ? c->stg[2 * i][0] : 0u, i < n ? c->stg[2 * i][1] : 0u,
                                i < n ? c->stg[2 * i][2] : 0u, i < n ? c->stg[2 * i][3] : 0u);
    len += (size_t)snprintf(src + len, 2048 - len, "\n");
    memcpy(src + len, k_hlsl_rc, sizeof k_hlsl_rc - 1);
    len += sizeof k_hlsl_rc - 1;
    for (i = 0; i < 4 && len; i++) if (s_rc_cube >> i & 1u) len = rc_cube_text(src, len, i);
    t0 = GetTickCount();
    blob = len ? compile_hlsl_src(src, len, "ps_rc", "ps_4_0") : NULL;
    free(src);
    if (blob) {
        if (FAILED(shader_create_ps(blob, &ps)))
            ps = NULL;
        ID3D10Blob_Release(blob);
    }
    if (!ps) s_spec_fail++;
    s_spec[s_nspec].key = h;
    s_spec[s_nspec].ps = ps;
    s_nspec++;
    s_spec_ms += GetTickCount() - t0;
    return ps ? ps : g.ps_rc;
}

static void init_rc_pipeline(void)
{
    static const D3D11_INPUT_ELEMENT_DESC el[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "RHW",      0, DXGI_FORMAT_R32_FLOAT,       0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR",    0, DXGI_FORMAT_B8G8R8A8_UNORM,  0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 20, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 5, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 64, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 6, DXGI_FORMAT_R32_FLOAT,          1, 80, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    ID3DBlob *vsb, *psb;
    D3D11_BUFFER_DESC bd;
    D3D11_TEXTURE2D_DESC td;
    D3D11_SUBRESOURCE_DATA sd;
    ID3D11Texture2D *wt = NULL;
    uint32_t white = 0xFFFFFFFFu;
    HRESULT hr;

    if (!getenv("RECOMP_D3D11_RC")) { logf_("combiner path off (set RECOMP_D3D11_RC=1 to enable)\n"); return; }
    vsb = compile_hlsl_src(k_hlsl_rc, sizeof k_hlsl_rc - 1, "vs_rc", "vs_4_0");
    psb = compile_hlsl_src(k_hlsl_rc, sizeof k_hlsl_rc - 1, "ps_rc", "ps_4_0");
    if (!vsb || !psb) { logf_("combiner shaders did not compile: path off\n"); return; }
    hr = shader_create_vs(vsb, &g.vs_rc);
    if (SUCCEEDED(hr))
        hr = shader_create_ps(psb, &g.ps_rc);
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreateInputLayout(g.dev, el, 10, ID3D10Blob_GetBufferPointer(vsb),
                                            ID3D10Blob_GetBufferSize(vsb), &g.layout_rc);
    ID3D10Blob_Release(vsb);
    ID3D10Blob_Release(psb);
    if (FAILED(hr)) { logf_("combiner shader/layout creation 0x%08lX: path off\n", (unsigned long)hr); return; }
    memset(&bd, 0, sizeof bd);
    bd.ByteWidth = XVB_BYTES;
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    hr = ID3D11Device_CreateBuffer(g.dev, &bd, NULL, &g.xvb);
    if (SUCCEEDED(hr)) {
        bd.ByteWidth = sizeof(RcConsts);
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        hr = ID3D11Device_CreateBuffer(g.dev, &bd, NULL, &g.cb_rc);
    }
    memset(&td, 0, sizeof td);
    td.Width = td.Height = 1; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    sd.pSysMem = &white; sd.SysMemPitch = 4; sd.SysMemSlicePitch = 0;
    if (SUCCEEDED(hr)) hr = ID3D11Device_CreateTexture2D(g.dev, &td, &sd, &wt);
    if (SUCCEEDED(hr)) hr = ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)wt, NULL, &g.white);
    if (wt) ID3D11Texture2D_Release(wt);
    if (FAILED(hr)) { logf_("combiner buffers 0x%08lX: path off\n", (unsigned long)hr); return; }
    g.rc_ok = 1;
    logf_("combiner path ready (ps_4_0)\n");
}

#include "d3d11_gvs.inc"

static int init_pipeline(void)
{
    static const D3D11_INPUT_ELEMENT_DESC el[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "RHW",      0, DXGI_FORMAT_R32_FLOAT,       0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR",    0, DXGI_FORMAT_B8G8R8A8_UNORM,  0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 20, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    ID3DBlob *vsb, *psb;
    D3D11_BUFFER_DESC bd;
    HRESULT hr;

    vsb = compile_hlsl("vs_main", "vs_4_0");
    psb = compile_hlsl("ps_main", "ps_4_0");
    if (!vsb || !psb) return 0;
    hr = shader_create_vs(vsb, &g.vs);
    if (SUCCEEDED(hr))
        hr = shader_create_ps(psb, &g.ps);
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreateInputLayout(g.dev, el, 4, ID3D10Blob_GetBufferPointer(vsb),
                                            ID3D10Blob_GetBufferSize(vsb), &g.layout);
    ID3D10Blob_Release(vsb);
    ID3D10Blob_Release(psb);
    if (FAILED(hr)) { logf_("shader/layout creation 0x%08lX\n", (unsigned long)hr); return 0; }

    memset(&bd, 0, sizeof bd);
    bd.ByteWidth = VB_BYTES;
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    hr = ID3D11Device_CreateBuffer(g.dev, &bd, NULL, &g.vb);
    if (SUCCEEDED(hr)) {
        bd.ByteWidth = sizeof(DrawConsts);
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        hr = ID3D11Device_CreateBuffer(g.dev, &bd, NULL, &g.cb);
    }
    if (FAILED(hr)) { logf_("buffer creation 0x%08lX\n", (unsigned long)hr); return 0; }
    init_rc_pipeline();
    return 1;
}

static void *cache_get(StateCache *c, const void *key, size_t n)
{
    int i;
    for (i = 0; i < c->n; i++)
        if (!memcmp(c->e[i].key, key, n)) return c->e[i].obj;
    return NULL;
}

static void cache_put(StateCache *c, const void *key, size_t n, void *obj)
{
    if (c->n >= MAX_STATES) { logf_("state cache full\n"); return; }
    memset(c->e[c->n].key, 0, sizeof c->e[c->n].key);
    memcpy(c->e[c->n].key, key, n);
    c->e[c->n].obj = obj;
    c->n++;
}

static D3D11_BLEND blend_rgb(uint32_t gl)
{
    switch (gl) {
    case 0:      return D3D11_BLEND_ZERO;
    case 1:      return D3D11_BLEND_ONE;
    case 0x300:  return D3D11_BLEND_SRC_COLOR;
    case 0x301:  return D3D11_BLEND_INV_SRC_COLOR;
    case 0x302:  return D3D11_BLEND_SRC_ALPHA;
    case 0x303:  return D3D11_BLEND_INV_SRC_ALPHA;
    case 0x304:  return D3D11_BLEND_DEST_ALPHA;
    case 0x305:  return D3D11_BLEND_INV_DEST_ALPHA;
    case 0x306:  return D3D11_BLEND_DEST_COLOR;
    case 0x307:  return D3D11_BLEND_INV_DEST_COLOR;
    case 0x308:  return D3D11_BLEND_SRC_ALPHA_SAT;
    case 0x8001: case 0x8003: return D3D11_BLEND_BLEND_FACTOR;
    case 0x8002: case 0x8004: return D3D11_BLEND_INV_BLEND_FACTOR;
    default:     return D3D11_BLEND_ONE;
    }
}

static D3D11_BLEND blend_alpha(D3D11_BLEND b)       /* alpha channel takes no _COLOR factors */
{
    switch (b) {
    case D3D11_BLEND_SRC_COLOR:      return D3D11_BLEND_SRC_ALPHA;
    case D3D11_BLEND_INV_SRC_COLOR:  return D3D11_BLEND_INV_SRC_ALPHA;
    case D3D11_BLEND_DEST_COLOR:     return D3D11_BLEND_DEST_ALPHA;
    case D3D11_BLEND_INV_DEST_COLOR: return D3D11_BLEND_INV_DEST_ALPHA;
    default:                         return b;
    }
}

static D3D11_BLEND_OP blend_op(uint32_t gl)
{
    switch (gl) {
    case 0x800A: return D3D11_BLEND_OP_SUBTRACT;
    case 0x800B: return D3D11_BLEND_OP_REV_SUBTRACT;
    case 0x8007: return D3D11_BLEND_OP_MIN;
    case 0x8008: return D3D11_BLEND_OP_MAX;
    default:     return D3D11_BLEND_OP_ADD;
    }
}

static D3D11_STENCIL_OP stencil_op(uint32_t gl)
{
    switch (gl) {
    case 0:      return D3D11_STENCIL_OP_ZERO;
    case 0x1E01: return D3D11_STENCIL_OP_REPLACE;
    case 0x1E02: return D3D11_STENCIL_OP_INCR_SAT;
    case 0x1E03: return D3D11_STENCIL_OP_DECR_SAT;
    case 0x150A: return D3D11_STENCIL_OP_INVERT;
    case 0x8507: return D3D11_STENCIL_OP_INCR;
    case 0x8508: return D3D11_STENCIL_OP_DECR;
    default:     return D3D11_STENCIL_OP_KEEP;
    }
}

static D3D11_COMPARISON_FUNC cmp_func(uint32_t gl)
{
    return (D3D11_COMPARISON_FUNC)((gl & 7u) + 1u);     /* GL_NEVER..GL_ALWAYS = 0x200..0x207 */
}

static ID3D11BlendState *get_blend(const Nv2aRenderState *rs, uint32_t color_format)
{
    uint32_t key[5] = { 0 };
    ID3D11BlendState *o;
    D3D11_BLEND_DESC d;
    UINT8 mask = 0;

    if (rs->color_mask & 0x00010000u) mask |= D3D11_COLOR_WRITE_ENABLE_RED;
    if (rs->color_mask & 0x00000100u) mask |= D3D11_COLOR_WRITE_ENABLE_GREEN;
    if (rs->color_mask & 0x00000001u) mask |= D3D11_COLOR_WRITE_ENABLE_BLUE;
    if (rs->color_mask & 0x01000000u) mask |= D3D11_COLOR_WRITE_ENABLE_ALPHA;
    if (color_format == 1 || color_format == 2) mask &= ~D3D11_COLOR_WRITE_ENABLE_ALPHA;
    key[0] = rs->blend_enable ? 1 : 0;
    if (key[0]) { key[1] = rs->blend_src; key[2] = rs->blend_dst; key[3] = rs->blend_eq; }
    key[4] = mask;
    o = (ID3D11BlendState *)cache_get(&g.blend, key, sizeof key);
    if (o) return o;
    memset(&d, 0, sizeof d);
    d.RenderTarget[0].BlendEnable = key[0] ? TRUE : FALSE;
    d.RenderTarget[0].SrcBlend = blend_rgb(key[1]);
    d.RenderTarget[0].DestBlend = blend_rgb(key[2]);
    d.RenderTarget[0].BlendOp = blend_op(key[3]);
    d.RenderTarget[0].SrcBlendAlpha = blend_alpha(d.RenderTarget[0].SrcBlend);
    d.RenderTarget[0].DestBlendAlpha = blend_alpha(d.RenderTarget[0].DestBlend);
    d.RenderTarget[0].BlendOpAlpha = d.RenderTarget[0].BlendOp;
    d.RenderTarget[0].RenderTargetWriteMask = mask;
    if (!key[0]) {
        d.RenderTarget[0].SrcBlend = d.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
        d.RenderTarget[0].DestBlend = d.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
        d.RenderTarget[0].BlendOp = d.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    }
    if (FAILED(ID3D11Device_CreateBlendState(g.dev, &d, &o))) { logf_("CreateBlendState failed\n"); return NULL; }
    cache_put(&g.blend, key, sizeof key, o);
    return o;
}

static int s_ao_mark;   /* stencil bit the current draw marks for the 3D post passes: 0x80 player, 0x40 ice */
static int s_rf_draw;   /* the current draw is the translucent ice layer, blended with the soft reflections */
static ID3D11DepthStencilState *get_depth(const Nv2aRenderState *rs, int has_depth)
{
    uint32_t key[11] = { 0 };
    ID3D11DepthStencilState *o;
    D3D11_DEPTH_STENCIL_DESC d;

    key[0] = has_depth;
    if (has_depth) {
        key[1] = rs->depth_test_enable ? 1 : 0;
        key[2] = rs->depth_func;
        key[3] = rs->depth_write ? 1 : 0;
        key[4] = rs->stencil_enable ? 1 : 0;
        if (key[4]) {
            key[5] = rs->stencil_func; key[6] = rs->stencil_func_mask & 0xFF;
            key[7] = rs->stencil_write_mask & 0xFF; key[8] = rs->stencil_fail;
            key[9] = rs->stencil_zfail; key[10] = rs->stencil_zpass;
        } else if (s_ao_mark) key[5] = 0xA000u | (uint32_t)s_ao_mark;   /* the title leaves stencil alone: ours */
    }
    o = (ID3D11DepthStencilState *)cache_get(&g.depth, key, sizeof key);
    if (o) return o;
    memset(&d, 0, sizeof d);
    if (has_depth) {
        /* The NV2A's z test and z write are independent; D3D11's enable gates
         * both, so "write without test" becomes enable + ALWAYS. */
        d.DepthEnable = (key[1] || key[3]) ? TRUE : FALSE;
        d.DepthFunc = key[1] ? cmp_func(key[2]) : D3D11_COMPARISON_ALWAYS;
        d.DepthWriteMask = key[3] ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
        d.StencilEnable = key[4] ? TRUE : FALSE;
        d.StencilReadMask = (UINT8)key[6];
        d.StencilWriteMask = (UINT8)key[7];
        d.FrontFace.StencilFunc = d.BackFace.StencilFunc = cmp_func(key[5]);
        d.FrontFace.StencilFailOp = d.BackFace.StencilFailOp = stencil_op(key[8]);
        d.FrontFace.StencilDepthFailOp = d.BackFace.StencilDepthFailOp = stencil_op(key[9]);
        d.FrontFace.StencilPassOp = d.BackFace.StencilPassOp = stencil_op(key[10]);
    }
    if (!key[4]) {
        d.FrontFace.StencilFunc = d.BackFace.StencilFunc = D3D11_COMPARISON_ALWAYS;
        d.FrontFace.StencilFailOp = d.BackFace.StencilFailOp = D3D11_STENCIL_OP_KEEP;
        d.FrontFace.StencilDepthFailOp = d.BackFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
        d.FrontFace.StencilPassOp = d.BackFace.StencilPassOp = D3D11_STENCIL_OP_KEEP;
        if ((key[5] & 0xFF00u) == 0xA000u) {       /* post mark: its bit where the draw passes depth */
            /* the ice (0x40) also clears the player bit: the mirrored players under the translucent ice set it, and the
               reflections' whole outline then lost the sheen, scratches and wear (flat grey shapes from above) */
            d.StencilEnable = TRUE; d.StencilReadMask = 0xFF; d.StencilWriteMask = (key[5] & 0xFFu) == 0x40u ? 0xC0u : (UINT8)(key[5] & 0xFFu);
            d.FrontFace.StencilPassOp = d.BackFace.StencilPassOp = D3D11_STENCIL_OP_REPLACE;
        }
    }
    if (FAILED(ID3D11Device_CreateDepthStencilState(g.dev, &d, &o))) { logf_("CreateDepthStencilState failed\n"); return NULL; }
    cache_put(&g.depth, key, sizeof key, o);
    return o;
}

static ID3D11RasterizerState *get_raster(const Nv2aRenderState *rs, int depth_clip)
{
    /* RECOMP_D3D11_CULL=1 enables culling; the software renderer does not
     * cull and the winding mapping below is unverified, so it is off by default. */
    static int cull_ok = -1;
    uint32_t key[3] = { 0 };
    ID3D11RasterizerState *o;
    D3D11_RASTERIZER_DESC d;

    key[2] = depth_clip ? 1u : 0u;   /* GPU vertex shaders: z < 0 must be clipped like the CPU near clip */
    if (cull_ok < 0) cull_ok = getenv("RECOMP_D3D11_CULL") && getenv("RECOMP_D3D11_CULL")[0] == '1';
    if (cull_ok && rs->cull_enable && (rs->cull_face == 0x404 || rs->cull_face == 0x405)) {
        key[0] = rs->cull_face; key[1] = rs->front_face;
    }
    o = (ID3D11RasterizerState *)cache_get(&g.raster, key, sizeof key);
    if (o) return o;
    memset(&d, 0, sizeof d);
    d.FillMode = D3D11_FILL_SOLID;
    d.CullMode = !key[0] ? D3D11_CULL_NONE : (key[0] == 0x404 ? D3D11_CULL_FRONT : D3D11_CULL_BACK);
    d.FrontCounterClockwise = (key[1] == 0x901) ? TRUE : FALSE;
    d.DepthClipEnable = key[2] ? TRUE : FALSE;
    if (FAILED(ID3D11Device_CreateRasterizerState(g.dev, &d, &o))) { logf_("CreateRasterizerState failed\n"); return NULL; }
    cache_put(&g.raster, key, sizeof key, o);
    return o;
}

/* ---- textures -------------------------------------------------------------
 *
 * Textures are decoded from guest memory by nv2a_backend_decode_texture() into
 * 0xAARRGGBB (== DXGI B8G8R8A8_UNORM) and cached by (offset, format, size,
 * pitch). Titles rewrite textures in place, so every use hashes the texture's
 * bytes and re-decodes + re-uploads when the hash changed. A texture whose
 * address is a render surface we drew into is sampled straight from that
 * surface instead (render-to-texture).
 */
extern ptrdiff_t xbox_GetMemoryOffset(void);

#define MAX_TEX 768

typedef struct {
    uint32_t off, color, w, h, pitch;
    uint64_t hash;
    uint32_t hash_flip;              /* flip count when the texture was last checked */
    uint64_t sample;                 /* cheap sampled hash */
    uint64_t full_us;                /* time of the last full hash */
    ID3D11Texture2D *tex;
    ID3D11ShaderResourceView *srv;
    uint32_t last_use;
    uint8_t mips;                    /* made with a mip chain (anisotropic filtering on) */
    uint8_t repl;                    /* the GPU texture is a replacement-pack image (a different size) */
    uint8_t mat;                     /* ice_texture_kind of the decoded pixels (0: not ice) */
    int pack_wait;                   /* 1 + pack image index still decoding for this content, else 0 */
    uint8_t blank;                   /* a texture the recomp shows as plain black (the loading card) */
    uint8_t marker;                  /* the old controls screen's bracket: drawn = that screen is up */
    uint8_t fe;                      /* a menu backdrop piece (WS_FE_*): wide menus place it themselves */
    uint8_t kit;                     /* a mod's menu frame tile, drawn into the frame layer */
    uint8_t ring;                    /* the replay's target ring (hitz_clips_render.h leaves it out of clean pictures) */
} TexEntry;

static TexEntry s_tex[MAX_TEX];
static int s_ntex;

/* The F1 anisotropic filter needs mip levels to work from: with it on, guest textures are
 * made with a full mip chain (built on the GPU from level 0 after each upload); with it off
 * they stay single-level, exactly as before. A change of the setting remakes the cache. */
static int s_tex_mips;
static int tex_want_mips(void) { return s_aniso > 1; }
static void tex_flush_if_changed(void)
{
    int i;
    if (s_tex_mips == tex_want_mips()) return;
    for (i = 0; i < s_ntex; i++) {
        if (s_tex[i].srv) ID3D11ShaderResourceView_Release(s_tex[i].srv);
        if (s_tex[i].tex) ID3D11Texture2D_Release(s_tex[i].tex);
    }
    memset(s_tex, 0, sizeof s_tex[0] * (size_t)s_ntex);
    s_ntex = 0;
    s_tex_mips = tex_want_mips();
}
static uint32_t *s_scratch;
static size_t s_scratch_cap;
static StateCache s_samp;
static uint64_t s_dec_us, s_hash_us, s_dec_n, s_up_n;

static uint64_t qpc_us(void)
{
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if(!f.QuadPart)QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (uint64_t)(c.QuadPart * 1000000ull / f.QuadPart);
}

/* ~512 words spread over the span plus the first/last: far cheaper than a full hash. */
static uint64_t sample_span(const uint8_t *p, size_t n)
{
    uint64_t h = 1469598103934665603ull;
    size_t words = n / 8, step, i;
    if (words == 0) return 0;
    step = words / 512 ? words / 512 : 1;
    for (i = 0; i < words; i += step) {
        uint64_t v;
        memcpy(&v, p + i * 8, 8);
        h = (h ^ v) * 1099511628211ull;
        h ^= h >> 29;
    }
    {
        uint64_t v;
        memcpy(&v, p + (words - 1) * 8, 8);
        h = (h ^ v) * 1099511628211ull;
    }
    return h;
}

static uint64_t hash_span(const uint8_t *p, size_t n)
{
    uint64_t h = 1469598103934665603ull;
    size_t i;
    for (i = 0; i + 8 <= n; i += 8) {
        uint64_t v;
        memcpy(&v, p + i, 8);
        h = (h ^ v) * 1099511628211ull;
        h ^= h >> 29;
    }
    return h;
}

/* Bytes of guest memory a texture occupies (level 0), over-estimated for 16-bit
 * formats; 0 if the span is not guest memory. */
static size_t tex_span(const Nv2aTexture *t)
{
    size_t n;
    const uint64_t ram = 64ull * 1024 * 1024, base = 0x80000000ull;
    if (t->pitch) n = (size_t)t->pitch * t->height;
    else if (t->color == 0x0C) n = (size_t)t->width * t->height / 2;
    else if (t->color == 0x0E || t->color == 0x0F) n = (size_t)t->width * t->height;
    else n = (size_t)t->width * t->height * 4;
    if ((uint64_t)t->offset + n <= ram) return n;
    if (t->offset >= base && (uint64_t)t->offset + n <= base + ram) return n;
    return 0;
}

/* RECOMP_D3D11_TEXDUMP=<hex guest offset as shown by FRAME_TRACE>: write the decoded texture (rgb and alpha) to <RECOMP_FB_DUMP>tex_<off>_<n>[_a].bmp each time it is (re)decoded. */
static void dump_bgra(const uint32_t *px, uint32_t w, uint32_t h, const char *path, int alpha_only)
{
    FILE *f = fopen(path, "wb");
    uint32_t x, y, rb = (w * 3 + 3) & ~3u, isz = rb * h, v;
    uint8_t hdr[54] = { 'B', 'M' }, *row = (uint8_t *)malloc(rb);
    if (!f || !row) { if (f) fclose(f); free(row); return; }
    v = 54 + isz; memcpy(hdr + 2, &v, 4);
    v = 54; memcpy(hdr + 10, &v, 4);
    v = 40; memcpy(hdr + 14, &v, 4);
    memcpy(hdr + 18, &w, 4); memcpy(hdr + 22, &h, 4);
    hdr[26] = 1; hdr[28] = 24; memcpy(hdr + 34, &isz, 4);
    fwrite(hdr, 1, 54, f);
    for (y = h; y-- > 0; ) {
        memset(row, 0, rb);
        for (x = 0; x < w; x++) {
            uint32_t p = px[(size_t)y * w + x];
            if (alpha_only) row[x * 3] = row[x * 3 + 1] = row[x * 3 + 2] = (uint8_t)(p >> 24);
            else { row[x * 3] = (uint8_t)p; row[x * 3 + 1] = (uint8_t)(p >> 8); row[x * 3 + 2] = (uint8_t)(p >> 16); }
        }
        fwrite(row, 1, rb, f);
    }
    fclose(f); free(row);
}

/* TEXDUMP accepts a comma-separated list of hex offsets. */
static int td_match(const char *list, uint32_t off)
{
    const char *s = list;
    while (*s) {
        char *e;
        unsigned long v = strtoul(s, &e, 16);
        if (e != s && (uint32_t)v == off) return 1;
        s = (*e == ',') ? e + 1 : (*e ? e + 1 : e);
    }
    return 0;
}


/* Hash of the decoded picture (size and pixels). The hash of the texture's memory region is not stable from run
 * to run (it can reach into neighbouring memory), so dump file names and replacement packs use this one:
 * CRC-32 in the high half, Adler-32 in the low half, both over the width and height followed by the BGRA pixels. */
#include "texture_content_hash.h"

/* ---- texture replacement pack ----
 * Files named <16 hex digits of the texture's content hash>*.png|bmp (as written by RECOMP_TEXDUMP_ALL) in the
 * folder RECOMP_TEXPACK, or %LOCALAPPDATA%\NHLHitz2003\texture_pack, are used in place of the decoded texture.
 * The replacement may be any size; the game's texture coordinates are scaled by the original size, so
 * a 4x image simply samples sharper. Pack textures always get a mip chain. */
typedef struct { uint64_t hash; uint8_t cat, ice, kit, now; float asp; char path[MAX_PATH]; } PackFile;   /* cat: 0 rink, 1 logos, 2 jerseys, 3 glow, 4 other, 5 mod;
                                                                                   ice: a mod's centre ice (<key>_<team>_ice<n>);
                                                                                   now: loaded when first drawn, never in the background (a mod's title
                                                                                   pictures: not one frame of the game's own first) */
static PackFile *s_pack;
static int s_npack, s_pack_init, s_nmodtex;

#define HITZ_TITLE_TEX_KEY 0x857CD32F93618DB1ull   /* 256_128.tga (FE placeholder): a mod's title picture */
#define HITZ_TITLE_LOGO_KEY 0xF1D422F84530A325ull  /* TITLE_SCREEN.tga: the HITZ logo (a mod's title_logo_image) */
static void pack_map_build(void);
static int *s_pack_map;
static uint32_t s_pack_map_mask;

/* The active mod's replacement for this texture (category 5), or -1. Not tied to the hi-res pack's
 * switch or Render Scale: a mod's art is part of the mod. */
static int pack_find_mod(uint64_t key)
{
    uint32_t k;
    pack_init();
    if (!key || !s_nmodtex) return -1;
    if (!s_pack_map) {
        pack_map_build();
        if (!s_pack_map) return -1;
    }
    for (k = (uint32_t)(key ^ (key >> 29)) & s_pack_map_mask; s_pack_map[k] >= 0; k = (k + 1) & s_pack_map_mask)
        if (s_pack[s_pack_map[k]].hash == key && s_pack[s_pack_map[k]].cat == 5)
            return s_pack_map[k];
    return -1;
}

/* XXH3 of a texture's level-0 bytes in guest memory, for the formats mods replace (0: other). The
 * importer computes the same key from the Xbox disc's texture chunks. */
static uint64_t mod_tex_key(const Nv2aTexture *t)
{
    size_t n;
    switch (t->color) {
    case 0x0C: n = (size_t)t->width * t->height / 2; break;              /* DXT1 */
    case 0x0E: case 0x0F: n = (size_t)t->width * t->height; break;       /* DXT3, DXT5 */
    case 0x0B: n = (size_t)t->width * t->height; break;                  /* 8-bit paletted */
    case 0x06: case 0x07: case 0x12: case 0x1E:
        n = (size_t)t->width * t->height * 4; break;                     /* 32-bit ARGB/XRGB (swizzled, linear) */
    case 0x02: case 0x03: case 0x04: case 0x05:
    case 0x10: case 0x11: case 0x1C: case 0x1D:
        n = (size_t)t->width * t->height * 2; break;                     /* 16-bit 1555/x555/4444/565 */
    default: return 0;
    }
    {   /* the same bounds as tex_span: main RAM, or its 0x80000000 alias */
        const uint64_t ram = 64ull * 1024 * 1024, base = 0x80000000ull;
        if (!((uint64_t)t->offset + n <= ram || (t->offset >= base && (uint64_t)t->offset + n <= base + ram))) return 0;
    }
    return texture_memory_hash((const unsigned char *)xbox_GetMemoryOffset() + t->offset, n);
}

/* A mod's menu frames as one layer (mod.ini menu_frame_layer=1). The game builds its frames from tiles that
 * overlap (straights, corners, T pieces: Fe/images.cmn main_*): black on black, nobody sees it. A mod's
 * see-through tiles would show every overlap twice as dense, so their draws go to a layer of their own,
 * each pixel keeping the strongest of the tiles over it (the lines win over the band), and what is new in
 * the layer is laid over the picture before the next draw that is not a frame tile (words and pictures are
 * drawn between the tiles of one frame, so the layer remembers what it has laid down until a panel starts
 * another frame). The tiles' pictures are premultiplied when loaded, so "strongest" is right for colour and
 * coverage alike.
 * polygon_black is three things to the game: the screen's own black (640 x 480: never touched), the panels'
 * fill (menu_panel=RRGGBBAA) and thin strips that plug the gaps between tiles (menu_band=RRGGBBAA: they
 * join the layer as more band). */
static uint32_t s_kit_col[2];                /* menu_band, menu_panel as RRGGBBAA; 0: the game's black */
static int s_pack_kit;                       /* the mod asked for it: its frame tiles are marked while scanning */
static int kit_name(const char *n)           /* the frame tiles, by the names the Studio gives their files */
{
    static const char *const pre[] = { "main_t_", "main_top_", "main_bot", "main_side", "main_horizontal", "plus_01", "mini_folder", "t_horizontal_small" };
    size_t k;
    for (k = 0; k < sizeof pre / sizeof pre[0]; k++) if (!_strnicmp(n, pre[k], strlen(pre[k]))) return 1;
    return 0;
}
static int s_pack_no_menus;                  /* the mod's menu pictures and fonts are switched off: their folders are passed over */
static void pack_scan(const char *dir, int depth, int cat)
{
    WIN32_FIND_DATAA fd;
    char pat[MAX_PATH + 8];
    HANDLE h;
    snprintf(pat, sizeof pat, "%s\\*", dir);
    h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        char full[MAX_PATH];
        size_t n = strlen(fd.cFileName);
        if (fd.cFileName[0] == '.') continue;
        snprintf(full, sizeof full, "%s\\%s", dir, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (s_pack_no_menus && depth == 1 && (!_stricmp(fd.cFileName, "menus") || !_stricmp(fd.cFileName, "menufonts"))) continue;
            if (depth < 3) {
                int c = cat;
                if (depth == 0) {      /* the pack's folders are its kinds of texture */
                    static const char *const nm[5] = { "rink", "logos", "jerseys", "glow", "other" };
                    int k;
                    c = 4;
                    for (k = 0; k < 5; k++) if (!_stricmp(fd.cFileName, nm[k])) c = k;
                }
                pack_scan(full, depth + 1, c);
            }
            continue;
        }
        if (n > 20 && (!_stricmp(fd.cFileName + n - 4, ".png") || !_stricmp(fd.cFileName + n - 4, ".bmp")
                       || !_stricmp(fd.cFileName + n - 4, ".dds"))) {
            char hx[17];
            int i, ok = 1, dup = 0;
            uint64_t v;
            memcpy(hx, fd.cFileName, 16); hx[16] = 0;
            for (i = 0; i < 16; i++) if (!isxdigit((unsigned char)hx[i])) ok = 0;
            if (!ok) continue;
            v = _strtoui64(hx, NULL, 16);
            for (i = 0; i < s_npack; i++) if (s_pack[i].hash == v) { dup = 1; break; }
            if (dup) {   /* a ready-made .dds beats a .png/.bmp of the same image: no decode, mips included */
                size_t m = strlen(s_pack[i].path);
                if (!_stricmp(fd.cFileName + n - 4, ".dds") && (m < 4 || _stricmp(s_pack[i].path + m - 4, ".dds")))
                    snprintf(s_pack[i].path, MAX_PATH, "%s", full);
                continue;
            }
            if ((s_npack & 255) == 0) s_pack = (PackFile *)realloc(s_pack, sizeof(PackFile) * (size_t)(s_npack + 256));
            if (!s_pack) { s_npack = 0; break; }
            s_pack[s_npack].hash = v;
            s_pack[s_npack].cat = (uint8_t)cat;
            {   /* the Studio names a team's centre ice <key>_<team>_ice1..4: an extra team's arena pack has its
                 * own copies of those textures (logos.arena_pack), whose pixels the ice list doesn't know */
                const char *u = strrchr(fd.cFileName, '_');
                s_pack[s_npack].ice = cat == 5 && u && !_strnicmp(u, "_ice", 4) && isdigit((unsigned char)u[4]) && u[5] == '.';
            }
            s_pack[s_npack].kit = (uint8_t)(cat == 5 && s_pack_kit && kit_name(fd.cFileName + 17));
            s_pack[s_npack].now = 0; s_pack[s_npack].asp = 0.0f;
            snprintf(s_pack[s_npack].path, MAX_PATH, "%s", full);
            s_npack++;
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

/* Decode a PNG/BMP file to 32-bit BGRA with Windows Imaging Component, into a malloc'd buffer the caller
 * frees. Each thread passes its own factory (decoder workers have one each; the render thread's is made on
 * its first synchronous load). */
#ifdef HITZ_LINUX
static uint32_t *pack_decode(IWICImagingFactory *fac, const char *path, uint32_t *w, uint32_t *hh)
{
    int W = 0, H = 0;
    uint32_t *px = hitz_png_load(path, &W, &H);
    (void)fac;
    if (px) { *w = (uint32_t)W; *hh = (uint32_t)H; }
    return px;
}
static IWICImagingFactory *pack_factory(void) { return (IWICImagingFactory *)1; }
#else
static uint32_t *pack_decode(IWICImagingFactory *fac, const char *path, uint32_t *w, uint32_t *hh)
{
    IWICBitmapDecoder *dec = NULL;
    IWICBitmapFrameDecode *fr = NULL;
    IWICFormatConverter *cv = NULL;
    WCHAR wp[MAX_PATH];
    UINT W = 0, H = 0;
    uint32_t *px = NULL;

    MultiByteToWideChar(CP_ACP, 0, path, -1, wp, MAX_PATH);
    if (FAILED(IWICImagingFactory_CreateDecoderFromFilename(fac, wp, NULL, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec))) goto out;
    if (FAILED(IWICBitmapDecoder_GetFrame(dec, 0, &fr))) goto out;
    if (FAILED(IWICBitmapFrameDecode_GetSize(fr, &W, &H)) || !W || !H || W > 16384 || H > 16384) goto out;
    if (FAILED(IWICImagingFactory_CreateFormatConverter(fac, &cv))) goto out;
    if (FAILED(IWICFormatConverter_Initialize(cv, (IWICBitmapSource *)fr, &GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom))) goto out;
    px = (uint32_t *)malloc((size_t)W * H * 4);
    if (!px) goto out;
    if (FAILED(IWICFormatConverter_CopyPixels(cv, NULL, W * 4, W * H * 4, (BYTE *)px))) { free(px); px = NULL; goto out; }
    *w = W; *hh = H;
out:
    if (cv) IWICFormatConverter_Release(cv);
    if (fr) IWICBitmapFrameDecode_Release(fr);
    if (dec) IWICBitmapDecoder_Release(dec);
    return px;
}

static IWICImagingFactory *pack_factory(void)
{
    IWICImagingFactory *fac = NULL;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&fac))) return NULL;
    return fac;
}
#endif

/* A pack image ready for the GPU: decoded BGRA pixels (one level; the mips are made on the GPU), or a
 * .dds file's levels as stored (mips included, any format below). buf is malloc'd; data points into it. */
typedef struct { void *buf; const uint8_t *data; size_t size; uint32_t w, h, mips; DXGI_FORMAT fmt; } PackImg;

/* Bytes per 4x4 block for block-compressed formats, 0 for the 32-bit uncompressed ones, -1 unsupported. */
static int dds_block_bytes(DXGI_FORMAT f)
{
    switch (f) {
    case DXGI_FORMAT_BC1_UNORM: return 8;
    case DXGI_FORMAT_BC2_UNORM: case DXGI_FORMAT_BC3_UNORM: case DXGI_FORMAT_BC7_UNORM: return 16;
    case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UNORM: return 0;
    default: return -1;
    }
}

static size_t dds_level(DXGI_FORMAT f, uint32_t w, uint32_t h, UINT *pitch)
{
    int bb = dds_block_bytes(f);
    if (bb > 0) {
        *pitch = ((w + 3) / 4) * (UINT)bb;
        return (size_t)*pitch * ((h + 3) / 4);
    }
    *pitch = w * 4;
    return (size_t)*pitch * h;
}

static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static int pack_read_dds(const char *path, PackImg *im)
{
    FILE *f = fopen(path, "rb");
    uint8_t *b;
    long n;
    size_t off = 128, need = 0;
    uint32_t fourcc, l, w, h;
    memset(im, 0, sizeof *im);
    if (!f) return 0;
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    b = n > 148 ? (uint8_t *)malloc((size_t)n) : NULL;
    if (!b || fread(b, 1, (size_t)n, f) != (size_t)n || memcmp(b, "DDS ", 4) || rd32(b + 4) != 124) { fclose(f); free(b); return 0; }
    fclose(f);
    im->h = rd32(b + 12); im->w = rd32(b + 16); im->mips = rd32(b + 28) ? rd32(b + 28) : 1;
    fourcc = rd32(b + 84);
#ifndef MAKEFOURCC   /* MinGW: in mmsystem.h, left out by WIN32_LEAN_AND_MEAN */
#define MAKEFOURCC(a, b, c, d) ((DWORD)(BYTE)(a) | ((DWORD)(BYTE)(b) << 8) | ((DWORD)(BYTE)(c) << 16) | ((DWORD)(BYTE)(d) << 24))
#endif
    if (fourcc == MAKEFOURCC('D', 'X', '1', '0')) {
        im->fmt = (DXGI_FORMAT)rd32(b + 128);
        if (rd32(b + 132) != 3 /* TEXTURE2D */ || rd32(b + 140) > 1 || (rd32(b + 136) & 4) /* cube */) { free(b); return 0; }
        off = 148;
    } else if (fourcc == MAKEFOURCC('D', 'X', 'T', '1')) im->fmt = DXGI_FORMAT_BC1_UNORM;
    else if (fourcc == MAKEFOURCC('D', 'X', 'T', '3')) im->fmt = DXGI_FORMAT_BC2_UNORM;
    else if (fourcc == MAKEFOURCC('D', 'X', 'T', '5')) im->fmt = DXGI_FORMAT_BC3_UNORM;
    else if ((rd32(b + 80) & 0x40) && rd32(b + 88) == 32)           /* DDPF_RGB, 32 bits */
        im->fmt = rd32(b + 100) == 0xFF ? DXGI_FORMAT_B8G8R8A8_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM;
    else { free(b); return 0; }
    if (dds_block_bytes(im->fmt) < 0 || !im->w || !im->h || im->w > 16384 || im->h > 16384 || im->mips > 15) { free(b); return 0; }
    for (l = 0, w = im->w, h = im->h; l < im->mips; l++) {
        UINT pitch;
        need += dds_level(im->fmt, w, h, &pitch);
        w = w > 1 ? w / 2 : 1; h = h > 1 ? h / 2 : 1;
    }
    if (off + need > (size_t)n) { free(b); return 0; }
    im->buf = b; im->data = b + off; im->size = need;
    return 1;
}

/* Read a pack image: a .dds as stored, anything else decoded by WIC. */
static void pack_premul(int i, PackImg *im)   /* a frame tile (kit): colour times coverage */
{
    uint8_t *p = (uint8_t *)im->buf;
    size_t k, n = (size_t)im->w * im->h;
    if (!s_pack[i].kit || im->fmt != DXGI_FORMAT_B8G8R8A8_UNORM || !p) return;
    for (k = 0; k < n; k++, p += 4) { unsigned a = p[3]; p[0] = (uint8_t)((p[0] * a + 127) / 255); p[1] = (uint8_t)((p[1] * a + 127) / 255); p[2] = (uint8_t)((p[2] * a + 127) / 255); }
}

static int pack_read(IWICImagingFactory *fac, const char *path, PackImg *im)
{
    size_t m = strlen(path);
    if (m > 4 && !_stricmp(path + m - 4, ".dds")) return pack_read_dds(path, im);
    memset(im, 0, sizeof *im);
    if (!fac) return 0;
    im->buf = pack_decode(fac, path, &im->w, &im->h);
    if (!im->buf) return 0;
    im->data = (const uint8_t *)im->buf; im->mips = 1; im->fmt = DXGI_FORMAT_B8G8R8A8_UNORM;
    im->size = (size_t)im->w * im->h * 4;
    return 1;
}

/* Boost trail colours (recomp_manual.c, the wrapper of 0x14A0F0): the game gives each skater's trail two
 * colours read from his jersey texture as it sits in guest memory -- the texels at (105, 210) and (8, 210),
 * the sleeve near the shoulder and at its outer edge. A mod's jersey replaces the picture on the GPU only,
 * so the game kept reading the original 2003 colours. Here: the same two places in the mod's picture
 * (scaled to its size, a 3x3 average against its cloth texture), when the active mod replaces that texture.
 * data / fmt: the Xbox D3D texture's Data (guest address) and Format words. 1 with out[0..n-1] set
 * (0xFFRRGGBB), 0 when the mod has no picture for it (the game's own colours stay). Game thread; the
 * pack list is built by the renderer long before a match loads, never from here. Cached by key. */
int hitz_mod_tex_pixels(uint32_t data, uint32_t fmt, const int (*xy)[2], int n, uint32_t *out)
{
    static struct { uint64_t key; uint32_t c[4]; int ok; } cache[16];
    static int ncache;
    Nv2aTexture t;
    uint64_t key;
    int i, k, q;
    PackImg im;
    IWICImagingFactory *fac;
    if (n < 1 || n > 4 || !s_pack_init || !s_nmodtex) {
        static int once;
        if (!once++) fprintf(stderr, "[TRAIL] no mod textures (pack %d, mod %d): the game's colours stay\n", s_pack_init, s_nmodtex);
        return 0;
    }
    memset(&t, 0, sizeof t);
    t.offset = data;
    t.color = (fmt >> 8) & 0xFF;
    t.width = 1u << ((fmt >> 20) & 0xF);
    t.height = 1u << ((fmt >> 24) & 0xF);
    if (!(key = mod_tex_key(&t))) return 0;
    if (pack_find_mod(key) < 0 && data < 0x80000000u) {   /* D3D's Data is physical: the texels sit at its 0x80000000 mirror */
        uint64_t k2;
        t.offset = data | 0x80000000u;
        if ((k2 = mod_tex_key(&t)) != 0) key = k2;
    }
    for (k = 0; k < ncache; k++)
        if (cache[k].key == key) {
            if (cache[k].ok) memcpy(out, cache[k].c, sizeof(uint32_t) * (size_t)n);
            return cache[k].ok;
        }
    k = ncache < 16 ? ncache++ : (int)(key % 16u);
    cache[k].key = key; cache[k].ok = 0;
    if ((i = pack_find_mod(key)) < 0) {
        fprintf(stderr, "[TRAIL] jersey %016llX (%ux%u fmt %02X at %08X): no mod picture, the game's colours stay\n",
                (unsigned long long)key, t.width, t.height, t.color, t.offset);
        return 0;
    }
    fac = pack_factory();
    if (!pack_read(fac, s_pack[i].path, &im)) {
#ifndef HITZ_LINUX
        if (fac) IWICImagingFactory_Release(fac);
#endif
        return 0;
    }
#ifndef HITZ_LINUX
    if (fac) IWICImagingFactory_Release(fac);
#endif
    if (im.fmt == DXGI_FORMAT_B8G8R8A8_UNORM && im.w && im.h) {
        const uint32_t *px = (const uint32_t *)im.data;
        for (q = 0; q < n; q++) {
            int cx = (int)((xy[q][0] + 0.5f) * im.w / t.width), cy = (int)((xy[q][1] + 0.5f) * im.h / t.height);
            int r = 0, g2 = 0, b = 0, m = 0, dx, dy;
            for (dy = -1; dy <= 1; dy++)
                for (dx = -1; dx <= 1; dx++) {
                    int x = cx + dx, y = cy + dy;
                    uint32_t c;
                    if (x < 0 || y < 0 || x >= (int)im.w || y >= (int)im.h) continue;
                    c = px[(size_t)y * im.w + x];
                    r += (c >> 16) & 0xFF; g2 += (c >> 8) & 0xFF; b += c & 0xFF; m++;
                }
            if (!m) break;
            cache[k].c[q] = 0xFF000000u | (uint32_t)(r / m) << 16 | (uint32_t)(g2 / m) << 8 | (uint32_t)(b / m);
        }
        cache[k].ok = q == n;
    }
    free(im.buf);
    fprintf(stderr, "[TRAIL] jersey %016llX (%ux%u): %s", (unsigned long long)key, t.width, t.height,
            cache[k].ok ? "colours from the mod's picture" : "the mod's picture was not read");
    for (q = 0; cache[k].ok && q < n; q++) fprintf(stderr, " %06X", cache[k].c[q] & 0xFFFFFFu);
    fprintf(stderr, "\n");
    if (cache[k].ok) memcpy(out, cache[k].c, sizeof(uint32_t) * (size_t)n);
    return cache[k].ok;
}

static void pack_init(void)
{
    char dir[MAX_PATH];
    const char *e = getenv("RECOMP_TEXPACK");
    if (s_pack_init) return;
    s_pack_init = 1;
    if (e && *e) {
        snprintf(dir, sizeof dir, "%s", e);
        pack_scan(dir, 0, 4);
    } else {
        /* The user's folder first (a file found there wins), then the pack the installer put
           next to the exe. */
        if (hitz_base_a(dir, sizeof dir - 32)) {
            strcat(dir, "\\NHLHitz2003\\texture_pack");
            pack_scan(dir, 0, 4);
        }
        if (GetModuleFileNameA(NULL, dir, sizeof dir - 32)) {
            char *sl = strrchr(dir, '\\');
            if (sl) { strcpy(sl, "\\texture_pack"); pack_scan(dir, 0, 4); }
        }
    }
    if (s_npack) fprintf(stderr, "[D3D11] texture pack: %d replacement(s) (last folder %s)\n", s_npack, dir);
    {   /* the active mod's textures (kernel_path.c): <mod>\textures\<16-hex key>[_anything].png, keyed by
         * mod_tex_key -- XXH3 of the texture's level-0 bytes as the game loaded them */
        extern const WCHAR *hitz_active_mod(void);
        const WCHAR *mod = hitz_active_mod();
        int before = s_npack;
        if (mod && hitz_base_a(dir, sizeof dir - 160)) {
            char name[64];
            WideCharToMultiByte(CP_UTF8, 0, mod, -1, name, sizeof name, NULL, NULL);
            snprintf(dir + strlen(dir), sizeof dir - strlen(dir), "\\NHLHitz2003\\mods\\%s\\textures", name);
            s_pack_no_menus = (hitz_mod_off() & HITZ_PART_MENUS) != 0;
            {
                extern const WCHAR *hitz_mod_dir(void);
                char v[8] = "";
                if (hitz_mod_dir()) hitz_mod_info(hitz_mod_dir(), "menu_frame_layer", v, sizeof v);
                s_pack_kit = v[0] == '1' && !s_pack_no_menus;
                if (s_pack_kit) {
                    static const char *const key[2] = { "menu_band", "menu_panel" };
                    int q;
                    for (q = 0; q < 2; q++) {
                        char c[16] = "";
                        hitz_mod_info(hitz_mod_dir(), key[q], c, sizeof c);
                        s_kit_col[q] = strlen(c) == 8 ? (uint32_t)strtoul(c, NULL, 16) : 0;
                    }
                    fprintf(stderr, "[MOD] menu_frame_layer=1: the menu frames are drawn as one layer (band %08X, panels %08X)\n", s_kit_col[0], s_kit_col[1]);
                }
            }
            pack_scan(dir, 1, 5);
            s_pack_no_menus = 0;
            {   /* mod.ini pictures named by key rather than by texture hash (hitz_fe_patch.c patch_title):
                 * title_image= the whole title screen, in place of 256_128.tga (drawn full screen there);
                 * title_logo_image= the HITZ logo, in place of TITLE_SCREEN.tga (a 420 x 245 quad: the
                 * picture is made that shape, the Studio fits it) */
                static const struct { const char *ini; uint64_t key; } K[2] = {
                    { "title_image", HITZ_TITLE_TEX_KEY }, { "title_logo_image", HITZ_TITLE_LOGO_KEY } };
                extern const WCHAR *hitz_mod_dir(void);
                const WCHAR *md = hitz_mod_dir();
                int q;
                for (q = 0; q < 2 && md && !(hitz_mod_off() & HITZ_PART_TITLE); q++) {
                    char ti[96], *k, full[MAX_PATH];
                    ti[0] = 0;
                    hitz_mod_info(md, K[q].ini, ti, sizeof ti);
                    if (!ti[0] || strstr(ti, "..") || strchr(ti, ':')) continue;
                    snprintf(full, sizeof full, "%.*s\\%s", (int)(strlen(dir) - 9), dir, ti);   /* dir ends in \textures */
                    for (k = full; *k; k++) if (*k == '/') *k = '\\';
                    if (GetFileAttributesA(full) == INVALID_FILE_ATTRIBUTES) { fprintf(stderr, "[MOD] %s %s not found\n", K[q].ini, full); continue; }
                    if ((s_npack & 255) == 0) s_pack = (PackFile *)realloc(s_pack, sizeof(PackFile) * (size_t)(s_npack + 256));
                    if (!s_pack) { s_npack = 0; break; }
                    s_pack[s_npack].hash = K[q].key; s_pack[s_npack].cat = 5; s_pack[s_npack].ice = 0; s_pack[s_npack].kit = 0; s_pack[s_npack].now = 1; s_pack[s_npack].asp = 0.0f;
                    snprintf(s_pack[s_npack].path, MAX_PATH, "%s", full);
                    s_npack++;
                    fprintf(stderr, "[MOD] %s: %s\n", K[q].ini, full);
                }
            }
            s_nmodtex = s_npack - before;
            if (s_nmodtex) fprintf(stderr, "[MOD] %d replacement texture(s) from %s\n", s_nmodtex, dir);
        }
    }
    {   /* the edition's tab under the game's title logo (hitz_fe_patch.c title_tab): its plate in place of
         * title_puck_ps2.tga (both its keys, as a mod's subtitle_image), its letters in place of 256_128.tga (a mod's
         * title_image, never with the tab); loaded at once like a mod's title pictures */
        extern const char *hitz_title_tab_png(int front);
        static const uint64_t tk[3] = { 0xB6FA7ED2CD786FBFull, 0xED76EDEEEAB80935ull, HITZ_TITLE_TEX_KEY };   /* the plate: title_puck_ps2's two keys; the letters: 256_128 */
        const char *tp = hitz_title_tab_png(0);
        int q;
        for (q = 0; q < 3 && tp; q++) {
            if ((s_npack & 255) == 0) s_pack = (PackFile *)realloc(s_pack, sizeof(PackFile) * (size_t)(s_npack + 256));
            if (!s_pack) { s_npack = 0; break; }
            s_pack[s_npack].hash = tk[q]; s_pack[s_npack].cat = 5; s_pack[s_npack].ice = 0; s_pack[s_npack].kit = 0; s_pack[s_npack].now = 1; s_pack[s_npack].asp = 0.0f;
            snprintf(s_pack[s_npack].path, MAX_PATH, "%s", q < 2 ? tp : hitz_title_tab_png(1));
            s_npack++; s_nmodtex++;                       /* not the hi-res pack (pack_installed) */
        }
        if (tp) fprintf(stderr, "[D3D11] title screen: the RINKMASTERED tab (%s)\n", tp);
    }
}

static int pack_installed(void)
{
    pack_init();
    return s_npack - s_nmodtex > 0;   /* the hi-res pack, not the active mod's textures */
}

/* Pack lookup by content hash: an open-addressing table over s_pack, built once after the scan. */
static int *s_pack_map;
static uint32_t s_pack_map_mask;

static void pack_map_build(void)
{
    uint32_t n = 16, i;
    while (n < (uint32_t)s_npack * 2) n <<= 1;
    s_pack_map = (int *)malloc(sizeof(int) * n);
    if (!s_pack_map) return;
    for (i = 0; i < n; i++) s_pack_map[i] = -1;
    s_pack_map_mask = n - 1;
    for (i = 0; i < (uint32_t)s_npack; i++) {
        uint32_t k = (uint32_t)(s_pack[i].hash ^ (s_pack[i].hash >> 29)) & s_pack_map_mask;
        while (s_pack_map[k] >= 0) k = (k + 1) & s_pack_map_mask;
        s_pack_map[k] = (int)i;
    }
}

/* Index of the pack image for this content hash, or -1 (no image, hi-res off, scale below 2x, or its
 * category switched off). */
static int pack_find(uint64_t hash)
{
    uint32_t k;
    pack_init();
    if (!hash || !s_npack || !s_hires || s_scale_f < 2.0f) return -1;      /* the 4x pictures need Render Scale 2x or more */
    if (!s_pack_map) {
        pack_map_build();
        if (!s_pack_map) return -1;
    }
    for (k = (uint32_t)(hash ^ (hash >> 29)) & s_pack_map_mask; s_pack_map[k] >= 0; k = (k + 1) & s_pack_map_mask)
        if (s_pack[s_pack_map[k]].hash == hash)
            return s_cat_on[s_pack[s_pack_map[k]].cat] ? s_pack_map[k] : -1;
    return -1;
}

/* GPU textures made from pack images, kept per pack image. Titles rewrite the same guest texture with a
 * handful of images over and over (and evict and reload others), so without this every change paid a PNG
 * decode, a texture creation and a mip build on the render thread: ~75 ms each at 4x. Cache entries hold
 * their own reference; texture-cache entries that use one take another, so evicting here never frees a
 * texture still bound. Bounded by RECOMP_PACK_CACHE_MB (default 1536 MB, estimated with mips);
 * RECOMP_PACK_CACHE=0 restores loading on every use (synchronous, as before).
 *
 * Decoding runs on worker threads (RECOMP_PACK_ASYNC=0 decodes on the render thread instead). A texture
 * whose pack image is not decoded yet is drawn from the game's own pixels; pack_pump() at each flip makes
 * the GPU textures for finished images, and the waiting texture-cache entries switch to them on their next
 * use. The guest texture itself is never touched or waited for. */
typedef struct { ID3D11Texture2D *tex; ID3D11ShaderResourceView *srv; uint64_t bytes; uint32_t last_use; } PackGpu;
static int pack_gpu_make(int i, const PackImg *im, PackGpu *p);
static PackGpu *s_pack_gpu;
static uint64_t s_pack_gpu_bytes, s_pack_gpu_budget;
static int s_pack_cache_on = -1, s_pack_async;
static uint64_t s_pack_load_n, s_pack_load_us, s_pack_create_us, s_pack_hit_n;

/* Decode jobs. s_pack_st[i]: 0 idle, 1 queued or decoding, 2 decoded (image waiting in s_pack_job[i]),
 * 3 unreadable. Workers write the pixels, then publish state 2 with an interlocked store. */
#define PACK_QUEUE 256
static volatile LONG *s_pack_st;
static PackImg *s_pack_job;
static uint32_t *s_pack_job_us;
static PackGpu *s_pack_job_gpu;                 /* textures a worker already made (.dds images) */
static int s_pack_q[PACK_QUEUE], s_pack_qhead, s_pack_qtail;
static CRITICAL_SECTION s_pack_qlock;
static CONDITION_VARIABLE s_pack_qcv;
static IWICImagingFactory *s_pack_fac;          /* the render thread's, for synchronous loads */

static DWORD WINAPI pack_worker(LPVOID unused)
{
    IWICImagingFactory *fac = pack_factory();
    (void)unused;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    for (;;) {
        int i, ok;
        uint64_t t0;
        EnterCriticalSection(&s_pack_qlock);
        while (s_pack_qhead == s_pack_qtail) SleepConditionVariableCS(&s_pack_qcv, &s_pack_qlock, INFINITE);
        i = s_pack_q[s_pack_qhead];
        s_pack_qhead = (s_pack_qhead + 1) % PACK_QUEUE;
        LeaveCriticalSection(&s_pack_qlock);
        t0 = qpc_us();
        ok = pack_read(fac, s_pack[i].path, &s_pack_job[i]);
        if (ok) pack_premul(i, &s_pack_job[i]);
        if (ok && !(s_pack_job[i].fmt == DXGI_FORMAT_B8G8R8A8_UNORM && s_pack_job[i].mips == 1)) {
            ok = pack_gpu_make(i, &s_pack_job[i], &s_pack_job_gpu[i]);
            free(s_pack_job[i].buf);
            memset(&s_pack_job[i], 0, sizeof s_pack_job[i]);
        }
        s_pack_job_us[i] = (uint32_t)(qpc_us() - t0);
        InterlockedExchange(&s_pack_st[i], ok ? 2 : 3);
    }
}

static void pack_cache_setup(void)
{
    const char *e = getenv("RECOMP_PACK_CACHE"), *mb = getenv("RECOMP_PACK_CACHE_MB"), *as = getenv("RECOMP_PACK_ASYNC");
    if (s_pack_cache_on >= 0) return;
    s_pack_cache_on = !(e && *e == '0');
    s_pack_gpu_budget = (uint64_t)(mb && atoi(mb) > 0 ? atoi(mb) : 1536) << 20;
    if (s_pack_cache_on) s_pack_gpu = (PackGpu *)calloc((size_t)s_npack, sizeof(PackGpu));
    if (!s_pack_gpu) s_pack_cache_on = 0;
    s_pack_async = s_pack_cache_on && !(as && *as == '0');
    if (s_pack_async) {
        SYSTEM_INFO si;
        int k, n;
        s_pack_st = (volatile LONG *)calloc((size_t)s_npack, sizeof(LONG));
        s_pack_job = (PackImg *)calloc((size_t)s_npack, sizeof(PackImg));
        s_pack_job_us = (uint32_t *)calloc((size_t)s_npack, sizeof(uint32_t));
        s_pack_job_gpu = (PackGpu *)calloc((size_t)s_npack, sizeof(PackGpu));
        if (!s_pack_st || !s_pack_job || !s_pack_job_us || !s_pack_job_gpu) { s_pack_async = 0; return; }
        InitializeCriticalSection(&s_pack_qlock);
        InitializeConditionVariable(&s_pack_qcv);
        GetSystemInfo(&si);
        n = (int)si.dwNumberOfProcessors / 4;          /* a few: the guest and GPU threads need their cores */
        if (n < 1) n = 1;
        if (n > 3) n = 3;
        for (k = 0; k < n; k++) CloseHandle(CreateThread(NULL, 0, pack_worker, NULL, 0, NULL));
        logf_("texture pack: cache %u MB, %d decoder thread(s)\n", (unsigned)(s_pack_gpu_budget >> 20), n);
    }
}

static void pack_gpu_release(PackGpu *p)
{
    if (p->srv) ID3D11ShaderResourceView_Release(p->srv);
    if (p->tex) ID3D11Texture2D_Release(p->tex);
    s_pack_gpu_bytes -= p->bytes;
    memset(p, 0, sizeof *p);
}

static void pack_gpu_trim(void)
{
    while (s_pack_gpu_bytes > s_pack_gpu_budget) {
        int i, w = -1;
        for (i = 0; i < s_npack; i++)
            if (s_pack_gpu[i].srv && s_pack_gpu[i].last_use != g.flips && (w < 0 || s_pack_gpu[i].last_use < s_pack_gpu[w].last_use)) w = i;
        if (w < 0) break;                              /* everything left is in use this frame */
        pack_gpu_release(&s_pack_gpu[w]);
        if (s_pack_async) InterlockedExchange(&s_pack_st[w], 0);   /* decoded again if it comes back */
    }
}

/* Make the GPU texture (with its mip chain) for pack image i. Decoded pixels get their mips built on the
 * GPU (render thread only: it uses the immediate context); a .dds brings its own levels and is created as
 * an immutable texture in one device call, which the decoder workers do themselves (the device is
 * free-threaded: it is not created with D3D11_CREATE_DEVICE_SINGLETHREADED). */
static int pack_gpu_make(int i, const PackImg *im, PackGpu *p)
{
    D3D11_TEXTURE2D_DESC td;
    D3D11_SUBRESOURCE_DATA sd[15];
    HRESULT hr;
    int gen = im->fmt == DXGI_FORMAT_B8G8R8A8_UNORM && im->mips == 1;
    memset(p, 0, sizeof *p);
    if (!im->data || im->w < 4 || im->h < 4) return 0;
    memset(&td, 0, sizeof td);
    td.Width = im->w; td.Height = im->h; td.ArraySize = 1;
    td.Format = im->fmt;
    td.SampleDesc.Count = 1;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (gen) {
        td.MipLevels = 0;                                          /* the full chain */
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags |= D3D11_BIND_RENDER_TARGET;                  /* GenerateMips needs it */
        td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
        hr = ID3D11Device_CreateTexture2D(g.dev, &td, NULL, &p->tex);
        if (SUCCEEDED(hr)) batch_update(g.ctx, (ID3D11Resource *)p->tex, 0, NULL, im->data, im->w * 4, 0);
    } else {
        const uint8_t *d = im->data;
        uint32_t l, w = im->w, h = im->h;
        td.MipLevels = im->mips;
        td.Usage = D3D11_USAGE_IMMUTABLE;
        for (l = 0; l < im->mips; l++) {
            UINT pitch;
            size_t sz = dds_level(im->fmt, w, h, &pitch);
            sd[l].pSysMem = d; sd[l].SysMemPitch = pitch; sd[l].SysMemSlicePitch = (UINT)sz;
            d += sz;
            w = w > 1 ? w / 2 : 1; h = h > 1 ? h / 2 : 1;
        }
        hr = ID3D11Device_CreateTexture2D(g.dev, &td, sd, &p->tex);
    }
    if (SUCCEEDED(hr))
        hr = ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)p->tex, NULL, &p->srv);
    if (FAILED(hr)) {
        logf_("pack texture %ux%u fmt %d failed 0x%08lX (%s)\n", im->w, im->h, (int)im->fmt, (unsigned long)hr, i >= 0 ? s_pack[i].path : "built-in");
        if (p->tex) ID3D11Texture2D_Release(p->tex);
        memset(p, 0, sizeof *p);
        return 0;
    }
    if (gen) batch_mips(g.ctx, p->srv);
    p->bytes = gen ? (uint64_t)im->w * im->h * 4 * 4 / 3 : (uint64_t)im->size;
    p->last_use = g.flips;
    return 1;
}

/* Once per flip: turn decoded images into cached GPU textures (a few ms at most per frame). */
static void pack_pump(void)
{
    static int next;
    int k, made = 0;
    uint64_t t0;
    if (!s_pack_async) return;
    t0 = qpc_us();
    for (k = 0; k < s_npack && made < 16; k++) {
        int i = (next + k) % s_npack;
        if (s_pack_st[i] != 2) continue;
        s_pack_load_n++;
        s_pack_load_us += s_pack_job_us[i];
        if (s_pack_job_gpu[i].srv) {                   /* made by the worker */
            s_pack_gpu[i] = s_pack_job_gpu[i];
            memset(&s_pack_job_gpu[i], 0, sizeof s_pack_job_gpu[i]);
        } else {
            uint64_t c0 = qpc_us();
            if (!pack_gpu_make(i, &s_pack_job[i], &s_pack_gpu[i])) memset(&s_pack_gpu[i], 0, sizeof s_pack_gpu[i]);
            s_pack_create_us += qpc_us() - c0;
        }
        if (s_pack_gpu[i].srv) {
            s_pack_gpu[i].last_use = g.flips;
            s_pack_gpu_bytes += s_pack_gpu[i].bytes;
            s_pack_hits[s_pack[i].cat]++;
            s_pack_st[i] = 1;                          /* in the cache; trimming sets it back to 0 */
        } else s_pack_st[i] = 3;
        free(s_pack_job[i].buf);
        memset(&s_pack_job[i], 0, sizeof s_pack_job[i]);
        made++;
        if (qpc_us() - t0 > 4000) { k++; break; }
    }
    next = (next + k) % (s_npack ? s_npack : 1);
    if (made) pack_gpu_trim();
}

/* The GPU texture for pack image i. With the cache, NULL means not ready yet (its decode is queued) or
 * unreadable; the cache owns the result. With the cache off it is loaded now and *owned is set. */
static PackGpu *pack_gpu_get(int i, PackGpu *tmp, int *owned)
{
    PackGpu *p;
    PackImg im;
    int ok;
    uint64_t t0;

    pack_cache_setup();
    *owned = !s_pack_cache_on;
    p = s_pack_cache_on ? &s_pack_gpu[i] : tmp;
    if (s_pack_cache_on && p->srv) {
        s_pack_hit_n++;
        p->last_use = g.flips;
        return p;
    }
    if (s_pack_async && !s_pack[i].now) {
        if (InterlockedCompareExchange(&s_pack_st[i], 1, 0) == 0) {
            EnterCriticalSection(&s_pack_qlock);
            if ((s_pack_qtail + 1) % PACK_QUEUE == s_pack_qhead) s_pack_st[i] = 0;   /* full: asked again on a later use */
            else {
                s_pack_q[s_pack_qtail] = i;
                s_pack_qtail = (s_pack_qtail + 1) % PACK_QUEUE;
                WakeConditionVariable(&s_pack_qcv);
            }
            LeaveCriticalSection(&s_pack_qlock);
        }
        return NULL;
    }
    if (!s_pack_fac) s_pack_fac = pack_factory();
    t0 = qpc_us();
    ok = pack_read(s_pack_fac, s_pack[i].path, &im);
    if (ok) pack_premul(i, &im);
    s_pack_load_us += qpc_us() - t0;
    s_pack_load_n++;
    if (!ok) return NULL;
    t0 = qpc_us();
    ok = pack_gpu_make(i, &im, p);
    s_pack_create_us += qpc_us() - t0;
    if (ok) s_pack_hits[s_pack[i].cat]++;
    free(im.buf);
    if (!ok) return NULL;
    if (s_pack_cache_on) {
        s_pack_gpu_bytes += p->bytes;
        if (s_pack_async) s_pack_st[i] = 1;            /* in the cache, as a worker's would be */
        pack_gpu_trim();
    }
    return p;
}

/* Modern button glyphs (hitz_glyphs.c): the GPU texture replacing a game texture with this content hash
 * (its Xbox button art, or a font sheet with button characters), made once and kept for the run (a
 * dozen textures at most); NULL for every other texture. */
static int cc_enabled(void);
static PackGpu *glyph_gpu(uint64_t ph, const Nv2aTexture *t)
{
    static struct { uint64_t hash; PackGpu gpu; int ok; } c[16];
    static int n;
    uint32_t ow = 0, oh = 0, *px;
    PackImg im;
    int i;
    if (!ph) return NULL;
    cc_enabled();                                    /* decides whether the controls marker is drawn clear */
    for (i = 0; i < n; i++) if (c[i].hash == ph) return c[i].ok ? &c[i].gpu : NULL;
    if (n >= 16 || !(px = hitz_glyphs_replace(ph, t->width, t->height, s_scratch, &ow, &oh))) return NULL;
    memset(&im, 0, sizeof im);
    im.buf = px; im.data = (const uint8_t *)px; im.w = ow; im.h = oh; im.mips = 1;
    im.fmt = DXGI_FORMAT_B8G8R8A8_UNORM; im.size = (size_t)ow * oh * 4;
    c[n].hash = ph;
    c[n].ok = pack_gpu_make(-1, &im, &c[n].gpu);
    free(px);
    fprintf(stderr, "[GLYPH] texture %016llX (%ux%u) -> modern glyphs %ux%u%s\n", (unsigned long long)ph,
            t->width, t->height, ow, oh, c[n].ok ? "" : " (GPU texture failed: original kept)");
    fflush(stderr);
    return c[n++].ok ? &c[n - 1].gpu : NULL;
}

/* A texture-cache entry drawn from the game's pixels while its pack image decoded: switch to the pack
 * texture once the cache has it. */
static void pack_try_swap(TexEntry *e)
{
    int i = e->pack_wait - 1;
    PackGpu *p;
    if (!s_pack_gpu || !s_pack_gpu[i].srv) {
        if (s_pack_async && s_pack_st[i] == 3) e->pack_wait = 0;   /* unreadable: keep the original */
        return;
    }
    p = &s_pack_gpu[i];
    if (e->srv) ID3D11ShaderResourceView_Release(e->srv);
    if (e->tex) ID3D11Texture2D_Release(e->tex);
    e->tex = p->tex; e->srv = p->srv;
    ID3D11Texture2D_AddRef(e->tex); ID3D11ShaderResourceView_AddRef(e->srv);
    e->mips = 1; e->repl = 1; e->pack_wait = 0;
    p->last_use = g.flips;
    s_pack_hit_n++;
}

static TexEntry *get_texture(const Nv2aTexture *t)
{
    TexEntry *e = NULL;
    int i;
    if (s_tex_flush) {                    /* F1 Hi-res textures switched: every cached texture is checked again */
        s_tex_flush = 0;
        for (i = 0; i < s_ntex; i++) { s_tex[i].hash = ~0ull; s_tex[i].sample = ~0ull; s_tex[i].full_us = 0; }
    }
    uint64_t h = 0, t0, ph = 0;
    size_t span, need;
    int pi, pg_owned = 0, remake = 0;
    uint8_t was_mat;
    PackGpu *pg, pg_tmp;
    uint64_t pg_loads;

    if (!t->width || !t->height || t->width > 4096 || t->height > 4096) return NULL;
    for (i = 0; i < s_ntex; i++)
        if (s_tex[i].off == t->offset && s_tex[i].color == t->color && s_tex[i].w == t->width
            && s_tex[i].h == t->height && s_tex[i].pitch == t->pitch) { e = &s_tex[i]; break; }
    if (e && e->pack_wait) pack_try_swap(e);
    was_mat = e ? e->mat : 0;                            /* the ice blink log below */
    /* Hash once per presented frame unless RECOMP_D3D11_HASH_EVERY_USE=1: titles
     * rewrite textures between frames, rarely between two draws of one frame. */
    if (e && !g.hash_every_use && e->hash_flip == g.flips && e->srv) { e->last_use = g.flips; return e; }
    t0 = qpc_us();
    span = tex_span(t);
    if (e && span && !g.hash_every_use) {
        /* Full hashes of 300+ textures every presented frame cost more than the
         * rendering. Check a sample every frame; take the full hash only when the
         * sample moved or the last full hash is older than 500 ms. */
        uint64_t sh = sample_span((const uint8_t *)xbox_GetMemoryOffset() + t->offset, span);
        if (sh == e->sample && t0 - e->full_us < 500000) {
            s_hash_us += qpc_us() - t0;
            e->hash_flip = g.flips; e->last_use = g.flips;
            return e;
        }
    }
    if (span) h = hash_span((const uint8_t *)xbox_GetMemoryOffset() + t->offset, span);
    s_hash_us += qpc_us() - t0;
    if (e && e->hash == h) {
        e->sample = span ? sample_span((const uint8_t *)xbox_GetMemoryOffset() + t->offset, span) : 0;
        e->full_us = t0; e->hash_flip = g.flips; e->last_use = g.flips;
        return e;
    }

    need = (size_t)t->width * t->height;
    if (need > s_scratch_cap) {
        s_tex_grow_n++;
        free(s_scratch);
        s_scratch = (uint32_t *)malloc(need * 4);
        s_scratch_cap = s_scratch ? need : 0;
        if (!s_scratch) return NULL;
    }
    if (t->color == 0x25 && getenv("RECOMP_UYVY_LOG")) { static int n; if (n++ < 6) fprintf(stderr, "[UYVY] off 0x%08X %ux%u pitch %u\n", t->offset, t->width, t->height, t->pitch); }
    t0 = qpc_us();
    if (!nv2a_backend_decode_texture(t, s_scratch)) {
        if (g.log) logf_("texture decode failed: off 0x%08X fmt 0x%X %ux%u pitch %u\n",
                         t->offset, t->color, t->width, t->height, t->pitch);
        return NULL;
    }
    s_dec_us += qpc_us() - t0;
    s_dec_n++;
    /* Cache identity uses h above. Decoded pixels need a separate hash only
     * for an installed replacement pack or explicit texture-source capture. */
    { static int pixel_capture=-1;
      int available=s_hires && s_scale_f>=2.0f && pack_installed();
      uint64_t began=work_timing_on()?qpc_us():0;
      if(pixel_capture<0)pixel_capture=getenv("RECOMP_TEXDUMP_ALL")!=NULL;
      if (px_hash_for_use(s_hires,(int)s_scale_f,available,pixel_capture || 1 /* ice tagging */,
                          t->width,t->height,s_scratch,&ph)) {
        if(began)s_pxhash_us+=qpc_us()-began;
        s_pxhash_n++;
      } else s_pxhash_skip_n++;
    }
    {
        static const char *td_off; static int td_init, td_n;
        if (!td_init) { td_init = 1; td_off = getenv("RECOMP_D3D11_TEXDUMP"); }
        if (td_off && g.dump_prefix && td_match(td_off, t->offset) && td_n < 40) {
            char pth[640];
            snprintf(pth, sizeof pth, "%stex_%08X_%02d.bmp", g.dump_prefix, t->offset, td_n);
            dump_bgra(s_scratch, t->width, t->height, pth, 0);
            snprintf(pth, sizeof pth, "%stex_%08X_%02d_a.bmp", g.dump_prefix, t->offset, td_n);
            dump_bgra(s_scratch, t->width, t->height, pth, 1);
            {   /* the raw guest bytes too, to find the same texture in a xemu RAM dump */
                size_t rs = tex_span(t);
                FILE *rf;
                snprintf(pth, sizeof pth, "%stex_%08X_%02d.bin", g.dump_prefix, t->offset, td_n);
                rf = rs ? fopen(pth, "wb") : NULL;
                if (rf) { fwrite((const uint8_t *)xbox_GetMemoryOffset() + t->offset, 1, rs, rf); fclose(rf); }
            }
            td_n++;
        }
    }
    {   /* RECOMP_TEXDUMP_ALL=<dir>: write every distinct decoded texture once, as a 32-bit BMP with its alpha,
         * named <content hash>_<w>x<h>_f<format>_fl<first flip>.bmp (for texture replacement packs) */
        static const char *dir; static int init; static uint64_t seen[65536]; static int nseen;
        if (!init) {
            init = 1; dir = getenv("RECOMP_TEXDUMP_ALL");
            if (dir) {   /* textures already in the folder (earlier runs) are not written again */
                WIN32_FIND_DATAA fd; char pat[MAX_PATH + 8]; HANDLE fh;
                snprintf(pat, sizeof pat, "%s/*.bmp", dir);
                fh = FindFirstFileA(pat, &fd);
                if (fh != INVALID_HANDLE_VALUE) {
                    do {
                        char hx[17]; int i, ok = strlen(fd.cFileName) > 16;
                        for (i = 0; ok && i < 16; i++) if (!isxdigit((unsigned char)fd.cFileName[i])) ok = 0;
                        if (!ok || nseen >= 65536) continue;
                        memcpy(hx, fd.cFileName, 16); hx[16] = 0;
                        seen[nseen++] = _strtoui64(hx, NULL, 16);
                    } while (FindNextFileA(fh, &fd));
                    FindClose(fh);
                }
            }
            fprintf(stderr, "[TEXDUMP] dir=%s (%d already there)\n", dir ? dir : "(none)", nseen);
        }
        if (dir && ph) {
            int k, dup = 0;
            for (k = 0; k < nseen; k++) if (seen[k] == ph) { dup = 1; break; }
            if (!dup && nseen < 65536) {
                char pth[640];
                FILE *f;
                seen[nseen++] = ph;
                snprintf(pth, sizeof pth, "%s/%016llX_%ux%u_f%02X_fl%u.bmp", dir, (unsigned long long)ph, t->width, t->height, t->color, (unsigned)g.flips);
                f = fopen(pth, "wb");
                if (f) {
                    uint8_t hdr[54] = { 'B', 'M' };
                    uint32_t isz = t->width * t->height * 4, v;
                    int32_t nh = -(int32_t)t->height;
                    v = 54 + isz; memcpy(hdr + 2, &v, 4);
                    v = 54; memcpy(hdr + 10, &v, 4);
                    v = 40; memcpy(hdr + 14, &v, 4);
                    memcpy(hdr + 18, &t->width, 4); memcpy(hdr + 22, &nh, 4);
                    hdr[26] = 1; hdr[28] = 32; memcpy(hdr + 34, &isz, 4);
                    fwrite(hdr, 1, 54, f);
                    fwrite(s_scratch, 4, (size_t)t->width * t->height, f);
                    fclose(f);
                }
            }
        }
    }

    pg = glyph_gpu(ph, t);                                           /* modern button glyphs (hitz_glyphs.c) */
    pi = pg ? -1 : pack_find(ph);
    if (pg) pg_owned = 0;
    if (!pg && pi < 0 && s_nmodtex) {                                /* the active mod's art */
        uint64_t mk = mod_tex_key(t);
        static int ml = -1;
        pi = pack_find_mod(mk);
        if (ml < 0) ml = getenv("RECOMP_MOD_LOG") && *getenv("RECOMP_MOD_LOG") != '0';
        if (ml && mk && (pi >= 0 || ml > 1 || t->width >= 64))       /* RECOMP_MOD_LOG=1: keyed textures, hit or miss */
            fprintf(stderr, "[MOD] %s fmt 0x%02X %ux%u key %016llX\n", pi >= 0 ? "hit " : "miss",
                    t->color, t->width, t->height, (unsigned long long)mk);
    }
    pg_loads = s_pack_load_n;
    if (!pg) pg = pi >= 0 ? pack_gpu_get(pi, &pg_tmp, &pg_owned) : NULL;
    {   /* RECOMP_PACK_LOG=1: one line per guest texture given a pack image (which guest textures keep changing) */
        static int pl = -1;
        if (pl < 0) pl = getenv("RECOMP_PACK_LOG") && *getenv("RECOMP_PACK_LOG") != '0';
        if (pl && pi >= 0)
            fprintf(stderr, "[PACK] flip %u off 0x%08X fmt 0x%X %ux%u hash %016llX -> #%d %s %s\n", g.flips, t->offset,
                    t->color, t->width, t->height, (unsigned long long)ph, pi, !pg ? "queued" : s_pack_load_n != pg_loads ? "load" : "hit",
                    !e ? "new-slot" : "content-changed");
    }
    { uint64_t upload_started=work_timing_on()?qpc_us():0;
    if (e && (pg || e->repl)) {                          /* size changes: remake the GPU texture */
        if (e->srv) ID3D11ShaderResourceView_Release(e->srv);
        if (e->tex) ID3D11Texture2D_Release(e->tex);
        memset(e, 0, sizeof *e);
        remake = 1;
    }
    if (!e || remake) {
        if (!pg) s_tex_create_n++;
        D3D11_TEXTURE2D_DESC td;
        D3D11_SUBRESOURCE_DATA sd;
        HRESULT hr;
        const uint32_t *up = s_scratch;
        uint32_t uw = t->width, uh = t->height;
        if (remake) { /* keep the slot */ }
        else if (s_ntex < MAX_TEX) e = &s_tex[s_ntex++];
        else {                                           /* evict the least recently used */
            int w = 0;
            for (i = 1; i < MAX_TEX; i++) if (s_tex[i].last_use < s_tex[w].last_use) w = i;
            e = &s_tex[w];
            ID3D11ShaderResourceView_Release(e->srv);
            ID3D11Texture2D_Release(e->tex);
        }
        memset(e, 0, sizeof *e);
        memset(&td, 0, sizeof td);
        td.Width = uw; td.Height = uh; td.MipLevels = 1; td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        sd.pSysMem = up; sd.SysMemPitch = uw * 4; sd.SysMemSlicePitch = 0;
        if (pg) {                                        /* the pack image's texture, shared with the pack cache */
            e->tex = pg->tex; e->srv = pg->srv;
            if (!pg_owned) { ID3D11Texture2D_AddRef(e->tex); ID3D11ShaderResourceView_AddRef(e->srv); }
            e->mips = 1;
            hr = S_OK;
        } else if (tex_want_mips() && uw >= 4 && uh >= 4) {
            td.MipLevels = 0;                                    /* the full chain */
            td.BindFlags |= D3D11_BIND_RENDER_TARGET;            /* GenerateMips needs it */
            td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
            hr = ID3D11Device_CreateTexture2D(g.dev, &td, NULL, &e->tex);
            if (SUCCEEDED(hr)) {
                batch_update(g.ctx, (ID3D11Resource *)e->tex, 0, NULL,
                                                      up, uw * 4, 0);
                hr = ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)e->tex, NULL, &e->srv);
                if (SUCCEEDED(hr)) {
                    batch_mips(g.ctx, e->srv);
                    e->mips = 1;
                    { static int n; if (g.log && n++ < 3) logf_("mip chain built for %ux%u texture (aniso %dx)\n", t->width, t->height, s_aniso); }
                }
            }
        } else {
            hr = ID3D11Device_CreateTexture2D(g.dev, &td, &sd, &e->tex);
            if (SUCCEEDED(hr))
                hr = ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)e->tex, NULL, &e->srv);
        }
        if (FAILED(hr)) {
            logf_("texture %ux%u failed 0x%08lX\n", t->width, t->height, (unsigned long)hr);
            if (e->tex) ID3D11Texture2D_Release(e->tex);
            if (e == &s_tex[s_ntex - 1]) s_ntex--;
            else memset(e, 0, sizeof *e);
            return NULL;
        }
        e->off = t->offset; e->color = t->color; e->w = t->width; e->h = t->height;
        e->pitch = t->pitch;
        e->repl = pg != NULL;
        if (g.log && s_ntex <= 40)
            logf_("new texture off 0x%08X fmt 0x%X %ux%u pitch %u\n", t->offset, t->color,
                  t->width, t->height, t->pitch);
    } else {
        batch_update(g.ctx, (ID3D11Resource *)e->tex, 0, NULL,
                                              s_scratch, t->width * 4, 0);
        if (e->mips) batch_mips(g.ctx, e->srv);
    }
    s_up_n++;
    if(upload_started)s_tex_upload_us+=qpc_us()-upload_started;
    }
    e->pack_wait = (!pg && pi >= 0 && s_pack_async) ? pi + 1 : 0;
    e->hash = h;
    {
        uint8_t was = was_mat;
        e->mat = ph ? (uint8_t)ice_texture_kind(ph) : 0;
        if (!e->mat && pi >= 0 && s_pack[pi].ice) e->mat = 1;        /* a mod's centre ice on a new texture */
        if (was == 1 && e->mat != 1) {   /* [WEAR] the ice blink: an ice texture's new content is not ice */
            static int nlog;
            if (nlog++ < 40)
                fprintf(stderr, "[WEAR] flip %u: ice texture off 0x%08X %ux%u fmt 0x%X changed and is no longer ice (pixel hash %016llX, kind %u)\n",
                        (unsigned)g.flips, t->offset, t->width, t->height, t->color, (unsigned long long)ph, (unsigned)e->mat);
        }
    }
    e->blank = ph && hitz_glyphs_is_blank(ph);
    e->marker = ph && hitz_glyphs_is_clear(ph);
    e->ring = ph == 0xEBED77C6E6340AB1ull;
    e->fe = ws_fe_kind(ph);
    e->kit = (uint8_t)(pi >= 0 && s_pack[pi].kit);
    e->sample = span ? sample_span((const uint8_t *)xbox_GetMemoryOffset() + t->offset, span) : 0;
    e->full_us = t0;
    e->hash_flip = g.flips;
    e->last_use = g.flips;
    return e;
}

static ID3D11SamplerState *get_sampler(const Nv2aTexture *t)
{
    uint32_t key[4] = { 0 };
    ID3D11SamplerState *o;
    D3D11_SAMPLER_DESC d;
    uint32_t mn = (t->filter >> 16) & 0xFF, mg = (t->filter >> 24) & 0x0F;
    D3D11_TEXTURE_ADDRESS_MODE am[2];
    int k;

    key[0] = t->addr_u; key[1] = t->addr_v;
    key[2] = (mn == 1 && mg == 1) ? 0 : 1;               /* NEAREST both: point, else linear */
    key[3] = (uint32_t)s_aniso;                          /* F1 menu: anisotropic filtering */
    o = (ID3D11SamplerState *)cache_get(&s_samp, key, sizeof key);
    if (o) return o;
    for (k = 0; k < 2; k++) {
        switch (key[k]) {
        case 1:  am[k] = D3D11_TEXTURE_ADDRESS_WRAP; break;
        case 2:  am[k] = D3D11_TEXTURE_ADDRESS_MIRROR; break;
        case 4:  am[k] = D3D11_TEXTURE_ADDRESS_BORDER; break;
        default: am[k] = D3D11_TEXTURE_ADDRESS_CLAMP; break;     /* 3 clamp, 5 clamp-to-edge */
        }
    }
    memset(&d, 0, sizeof d);
    d.Filter = key[2] ? (s_aniso > 1 ? D3D11_FILTER_ANISOTROPIC : D3D11_FILTER_MIN_MAG_MIP_LINEAR)
                      : D3D11_FILTER_MIN_MAG_MIP_POINT;
    d.AddressU = am[0]; d.AddressV = am[1]; d.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    d.MaxAnisotropy = (UINT)(key[2] ? s_aniso : 1);
    d.ComparisonFunc = D3D11_COMPARISON_NEVER;
    d.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(ID3D11Device_CreateSamplerState(g.dev, &d, &o))) { logf_("CreateSamplerState failed\n"); return NULL; }
    if (g.log && d.Filter == D3D11_FILTER_ANISOTROPIC) { static int n; if (n++ < 2) logf_("anisotropic sampler %ux\n", d.MaxAnisotropy); }
    cache_put(&s_samp, key, sizeof key, o);
    return o;
}

/* A cube map: its six faces decoded one by one (each with its mip levels, the next at a 128-byte boundary), made once
 * for its content. Hitz has one or two small ones (64 x 64, R5G6B5): what the visors and the skates' steel reflect. */
static ID3D11ShaderResourceView *cube_as_texture(const Nv2aTexture *t)
{
    static struct { uint32_t off, w, color, flip; uint64_t hash; ID3D11ShaderResourceView *srv; } c[16];
    static int n;
    const uint8_t *mem = (const uint8_t *)xbox_GetMemoryOffset() + t->offset;
    uint32_t w = t->width, lv, levels = 1, bytes = 0, f, k, x, y, nl = t->levels ? t->levels : 1;
    uint32_t texel = t->color == 0x0C || t->color == 0x0E || t->color == 0x0F ? 0 : t->color <= 5 ? 2 : t->color == 0x0B ? 1 : 4;
    uint32_t *px, *p;
    uint64_t h;
    size_t need = 0;
    int i;
    D3D11_TEXTURE2D_DESC td;
    D3D11_SHADER_RESOURCE_VIEW_DESC vd;
    D3D11_SUBRESOURCE_DATA sd[6 * 10];
    ID3D11Texture2D *tex = NULL;

    if (!w || w != t->height || w > 512 || (w & (w - 1)) || t->pitch) return NULL;       /* swizzled or DXT, square */
    for (lv = 0; lv < nl; lv++) {
        uint32_t s = w >> lv ? w >> lv : 1;
        bytes += texel ? s * s * texel : ((s + 3) / 4) * ((s + 3) / 4) * (t->color == 0x0C ? 8u : 16u);
    }
    bytes = (bytes + 127u) & ~127u;
    for (i = 0; i < n; i++) if (c[i].off == t->offset && c[i].w == w && c[i].color == t->color) break;
    if (i < n && c[i].flip == g.flips) return c[i].srv;
    h = hash_span(mem, (size_t)bytes * 6);
    if (i < n && c[i].hash == h) { c[i].flip = g.flips; return c[i].srv; }
    if (i == n) { if (n < 16) n++; else i = (int)(g.flips & 15u); }
    if (c[i].srv) { ID3D11ShaderResourceView_Release(c[i].srv); c[i].srv = NULL; }
    c[i].off = t->offset; c[i].w = w; c[i].color = t->color; c[i].flip = g.flips; c[i].hash = h;
    while (w >> levels) levels++;
    for (lv = 0; lv < levels; lv++) need += (size_t)(w >> lv) * (w >> lv);
    if (!(px = (uint32_t *)malloc(need * 6 * 4))) return NULL;
    for (f = 0, p = px; f < 6; f++) {
        Nv2aTexture face = *t;
        face.offset += f * bytes;
        if (!nv2a_backend_decode_texture(&face, p)) { free(px); return NULL; }
        for (lv = 0; lv < levels; lv++) {
            uint32_t s = w >> lv, *q = p + (size_t)s * s;
            sd[f * levels + lv].pSysMem = p; sd[f * levels + lv].SysMemPitch = s * 4; sd[f * levels + lv].SysMemSlicePitch = 0;
            for (y = 0; y < s / 2; y++) for (x = 0; x < s / 2; x++) {          /* the next level: 2 x 2 averaged */
                uint32_t a[4], o = 0;
                a[0] = p[2 * y * s + 2 * x]; a[1] = p[2 * y * s + 2 * x + 1]; a[2] = p[(2 * y + 1) * s + 2 * x]; a[3] = p[(2 * y + 1) * s + 2 * x + 1];
                for (k = 0; k < 32; k += 8)
                    o |= (((a[0] >> k & 255u) + (a[1] >> k & 255u) + (a[2] >> k & 255u) + (a[3] >> k & 255u) + 2u) / 4u) << k;
                q[y * (s / 2) + x] = o;
            }
            p = q;
        }
    }
    memset(&td, 0, sizeof td);
    td.Width = td.Height = w; td.MipLevels = levels; td.ArraySize = 6; td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_IMMUTABLE; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    td.MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE;
    memset(&vd, 0, sizeof vd);
    vd.Format = td.Format; vd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBE; vd.TextureCube.MipLevels = levels;
    if (SUCCEEDED(ID3D11Device_CreateTexture2D(g.dev, &td, sd, &tex))) {
        if (FAILED(ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)tex, &vd, &c[i].srv))) c[i].srv = NULL;
        ID3D11Texture2D_Release(tex);
    }
    free(px);
    logf_("cube map 0x%08X %ux%u fmt 0x%X levels %u: %s\n", t->offset, w, w, t->color, nl, c[i].srv ? "made" : "FAILED");
    return c[i].srv;
}

static int envmap_off(void)            /* RECOMP_NO_ENVMAP=1: as before cube maps and generated coordinates */
{
    static int v = -1;
    if (v < 0) { const char *e = getenv("RECOMP_NO_ENVMAP"); v = e && e[0] == '1'; }
    return v;
}

/* Do the combiners read stage st's texture? (The game leaves a cube map bound under draws that do not.) */
static int rc_reads_stage(const Nv2aCombiner *rc, uint32_t st)
{
    uint32_t i, k, r = 8u + st, n = rc->control & 255u;
    for (i = 0; i < n && i < 8; i++)
        for (k = 0; k < 32; k += 8)
            if ((rc->color_icw[i] >> k & 15u) == r || (rc->alpha_icw[i] >> k & 15u) == r) return 1;
    for (k = 0; k < 32; k += 8) if ((rc->final0 >> k & 15u) == r || (k && (rc->final1 >> k & 15u) == r)) return 1;
    return 0;
}

static void dump_tex(ID3D11Texture2D *srct, const char *name, int alpha_only);
extern void nv2a_blit_register(void (*fn)(uint32_t, uint32_t, uint32_t, uint32_t));

/* A render surface we own whose guest address is this texture's: sample it directly. */
static ID3D11ShaderResourceView *rt_as_texture(const Nv2aTexture *t, RenderTarget **out)
{
    int i;
    for (i = 0; i < g.nrt; i++)
        if (g.rt[i].va == t->offset && g.rt[i].w == t->width && g.rt[i].h == t->height) {
            {   /* RECOMP_D3D11_RTDUMP=2: also write each RT the moment it is first sampled (up to 8 per RT per dump frame) */
                static int on = -1;
                static uint32_t dfl[16], dn[16];
                if (on < 0) on = getenv("RECOMP_D3D11_RTDUMP") && getenv("RECOMP_D3D11_RTDUMP")[0] == '2';
                if (on && g.dump_prefix && g.dump_every && (g.flips % g.dump_every) == 0 && i < 16) {
                    if (dfl[i] != g.flips + 1) { dfl[i] = g.flips + 1; dn[i] = 0; }
                    if (dn[i] < 8) {
                        char nm[96];
                        snprintf(nm, sizeof nm, "s%u_%08X_%u", g.flips, g.rt[i].va, dn[i]++);
                        dump_tex(g.rt[i].tex, nm, 0);
                        strcat(nm, "_a");
                        dump_tex(g.rt[i].tex, nm, 1);
                    }
                }
            }
            if (!g.rt[i].srv &&
                FAILED(ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)g.rt[i].tex,
                                                             NULL, &g.rt[i].srv)))
                return NULL;
            rt_resolve(&g.rt[i]);
            *out = &g.rt[i];
            return g.rt[i].srv;
        }
    return NULL;
}

static struct { uint32_t va, w, h; ID3D11Texture2D *dtex; ID3D11DepthStencilView *dsv; uint8_t ms; } zpool[8];
static int zpool_n, zpool_want;
static RenderTarget *s_asp_last;

/* The internal resolution changed: drop every render surface (and the depth buffers they
 * share); the next draw makes them again at the new scale. */
static void rt_resolve(RenderTarget *r)
{
    if (r && r->ms && r->dirty) {
        batch_resolve(g.ctx, (ID3D11Resource *)r->tex, 0,
                                               (ID3D11Resource *)r->mtex, 0, r->dxgi_format);
        r->dirty = 0;
    }
}

static void rt_reset_all(void)
{
    int i;
    for (i = 0; i < g.nrt; i++) {
        if (g.rt[i].rtv) ID3D11RenderTargetView_Release(g.rt[i].rtv);
        if (g.rt[i].mrtv) ID3D11RenderTargetView_Release(g.rt[i].mrtv);
        if (g.rt[i].mtex) ID3D11Texture2D_Release(g.rt[i].mtex);
        if (g.rt[i].tex) ID3D11Texture2D_Release(g.rt[i].tex);
        if (g.rt[i].srv) ID3D11ShaderResourceView_Release(g.rt[i].srv);
        if (g.rt[i].dsv) ID3D11DepthStencilView_Release(g.rt[i].dsv);
        if (g.rt[i].dtex) ID3D11Texture2D_Release(g.rt[i].dtex);
    }
    g.nrt = 0;
    for (i = 0; i < zpool_n; i++) {
        if (zpool[i].dsv) ID3D11DepthStencilView_Release(zpool[i].dsv);
        if (zpool[i].dtex) ID3D11Texture2D_Release(zpool[i].dtex);
    }
    zpool_n = 0;
    ssao_reset();
    s_asp_last = NULL;
    s_ztex_flush = 1;
    s_scale_applied = s_scale;
    s_scale_f = scale_target();
    s_msaa_applied = s_msaa;
    s_wsx_applied = s_wsx_want;
    s_ws_aspect = s_wsx_applied > 1.0f ? ws_present_aspect() : 0.0f;   /* the game's projections follow */
    logf_("internal resolution %.2fx (%ux%u), aspect %.3f\n", (double)s_scale_f,
          rt_phys_w(640, 480), rt_phys_h(480), (double)ws_present_aspect());
    video_log_state("render-target-settings-applied");
}

/* RECOMP_D3D11_ZTEX=1 (2 = also dump): a texture whose guest address is the zeta buffer reads the depth
 * buffer. On the NV2A the zeta surface is ordinary memory: a Z24S8 word (Z << 8 | S) per
 * pixel, so a 32-bit linear colour texture at that address sees byte 0 = stencil,
 * byte 1..3 = Z low, mid, high. Our depth lives only in a D3D depth buffer and that guest
 * memory stays zero, so such reads (the entrance cutscene's depth-of-field pass samples
 * zeta 0x00C04000 as LIN_A8B8G8R8) saw Z = 0. Rebuild the bytes from the D3D depth
 * buffer into a colour texture and sample that instead. */
/* RECOMP_D3D11_CLIPPLANE=1: honour texture-stage mode 5 (CLIPPLANE) in the combiner shader --
 * the pixel is killed when a texture coordinate of that stage fails its SET_SHADER_CLIP_PLANE_MODE
 * test (xemu psh.c, and the software path's rc_stage_fetch). Off: the stage reads zero and
 * nothing is killed (old behaviour). */
static int clipplane_enabled(void)
{
    static int on = -1;
    if (on < 0) on = getenv("RECOMP_D3D11_CLIPPLANE") ? atoi(getenv("RECOMP_D3D11_CLIPPLANE")) : 0;
    return on;
}

static int ztex_enabled(void)
{
    static int on = -1;
    if (on < 0) on = getenv("RECOMP_D3D11_ZTEX") ? atoi(getenv("RECOMP_D3D11_ZTEX")) : 0;
    return on;
}

static const char k_hlsl_ztex[] =
"Texture2D<float> zd : register(t0);\n"
"Texture2D<uint2> zs : register(t1);\n"
"float4 vs_z(uint id : SV_VertexID) : SV_Position {\n"
"  float2 p = float2((id << 1) & 2, id & 2);\n"
"  return float4(p * float2(2, -2) + float2(-1, 1), 0, 1); }\n"
"float4 zbytes(float4 pos) {\n"
"  int3 q = int3(int2(pos.xy), 0);\n"
"  uint z = (uint)(saturate(zd.Load(q)) * 16777215.0 + 0.5);\n"
"  uint s = zs.Load(q).g;\n"
"  return float4(s, z & 255u, (z >> 8) & 255u, z >> 16) / 255.0; }\n"
"float4 ps_z_abgr(float4 pos : SV_Position) : SV_Target { return zbytes(pos); }\n"
"float4 ps_z_argb(float4 pos : SV_Position) : SV_Target { float4 b = zbytes(pos); return float4(b.b, b.g, b.r, b.a); }\n";

static int s_ztex_flush;

/* The same pass for a multisampled depth buffer: sample 0 of each pixel. */
static const char k_hlsl_ztex_ms[] =
"Texture2DMS<float> zd : register(t0);\n"
"Texture2DMS<uint2> zs : register(t1);\n"
"float4 vs_z(uint id : SV_VertexID) : SV_Position {\n"
"  float2 p = float2((id << 1) & 2, id & 2);\n"
"  return float4(p * float2(2, -2) + float2(-1, 1), 0, 1); }\n"
"float4 zbytes(float4 pos) {\n"
"  int2 q = int2(pos.xy);\n"
"  uint z = (uint)(saturate(zd.Load(q, 0)) * 16777215.0 + 0.5);\n"
"  uint s = zs.Load(q, 0).g;\n"
"  return float4(s, z & 255u, (z >> 8) & 255u, z >> 16) / 255.0; }\n"
"float4 ps_z_abgr(float4 pos : SV_Position) : SV_Target { return zbytes(pos); }\n"
"float4 ps_z_argb(float4 pos : SV_Position) : SV_Target { float4 b = zbytes(pos); return float4(b.b, b.g, b.r, b.a); }\n";

static ID3D11ShaderResourceView *zeta_as_texture(const Nv2aTexture *t)
{
    static ID3D11VertexShader *vs;
    static ID3D11PixelShader *ps[2];
    static int init_failed;
    static struct {
        ID3D11Texture2D *dtex; uint32_t fmt;
        ID3D11ShaderResourceView *dsrv, *ssrv, *srv;
        ID3D11Texture2D *ctex; ID3D11RenderTargetView *rtv;
    } zc[4];
    static int nzc, nlog;
    RenderTarget *zr = NULL;
    int i, argb;
    D3D11_VIEWPORT vp;
    ID3D11ShaderResourceView *sv[2];

    if (s_ztex_flush) {                     /* the render targets were remade: drop the old copies */
        for (i = 0; i < nzc; i++) {
            if (zc[i].srv) ID3D11ShaderResourceView_Release(zc[i].srv);
            if (zc[i].dsrv) ID3D11ShaderResourceView_Release(zc[i].dsrv);
            if (zc[i].ssrv) ID3D11ShaderResourceView_Release(zc[i].ssrv);
            if (zc[i].rtv) ID3D11RenderTargetView_Release(zc[i].rtv);
            if (zc[i].ctex) ID3D11Texture2D_Release(zc[i].ctex);
            if (zc[i].dtex) ID3D11Texture2D_Release(zc[i].dtex);
        }
        nzc = 0;
        s_ztex_flush = 0;
        if (vs) { ID3D11VertexShader_Release(vs); vs = NULL; }          /* recompiled for the new sample count */
        if (ps[0]) { ID3D11PixelShader_Release(ps[0]); ps[0] = NULL; }
        if (ps[1]) { ID3D11PixelShader_Release(ps[1]); ps[1] = NULL; }
    }
    if (!ztex_enabled() || init_failed) return NULL;
    if (t->color != 0x3F && t->color != 0x12) return NULL;   /* LIN_A8B8G8R8, LIN_A8R8G8B8 */
    if (t->pitch && t->pitch != t->width * 4) return NULL;
    for (i = 0; i < g.nrt; i++)
        if (g.rt[i].dtex && g.rt[i].zeta_va &&
            (g.rt[i].zeta_va & 0x03FFFFFFu) == (t->offset & 0x03FFFFFFu) &&
            g.rt[i].w == t->width && g.rt[i].h == t->height) { zr = &g.rt[i]; break; }
    if (!zr) return NULL;
    argb = t->color == 0x12;
    if (!vs) {
        const char *zsrc = zr->ms ? k_hlsl_ztex_ms : k_hlsl_ztex;
        size_t zlen = zr->ms ? sizeof k_hlsl_ztex_ms - 1 : sizeof k_hlsl_ztex - 1;
        const char *zprof = zr->ms ? "4_1" : "4_0";
        char tv[8], tp[8];
        ID3DBlob *b0, *b1, *b2;
        snprintf(tv, sizeof tv, "vs_%s", zprof); snprintf(tp, sizeof tp, "ps_%s", zprof);
        b0 = compile_hlsl_src(zsrc, zlen, "vs_z", tv);
        b1 = compile_hlsl_src(zsrc, zlen, "ps_z_abgr", tp);
        b2 = compile_hlsl_src(zsrc, zlen, "ps_z_argb", tp);
        if (b0 && b1 && b2 &&
            SUCCEEDED(shader_create_vs(b0, &vs)) &&
            SUCCEEDED(shader_create_ps(b1, &ps[0])) &&
            SUCCEEDED(shader_create_ps(b2, &ps[1]))) {
        } else {
            init_failed = 1;
            logf_("ZTEX: shader setup failed\n");
        }
        if (b0) ID3D10Blob_Release(b0);
        if (b1) ID3D10Blob_Release(b1);
        if (b2) ID3D10Blob_Release(b2);
        if (init_failed) return NULL;
    }
    for (i = 0; i < nzc; i++)
        if (zc[i].dtex == zr->dtex && zc[i].fmt == t->color) break;
    if (i == nzc) {
        D3D11_TEXTURE2D_DESC td;
        D3D11_SHADER_RESOURCE_VIEW_DESC sd;
        if (nzc >= 4) return NULL;
        memset(&zc[i], 0, sizeof zc[i]);
        memset(&sd, 0, sizeof sd);
        sd.ViewDimension = zr->ms ? D3D11_SRV_DIMENSION_TEXTURE2DMS : D3D11_SRV_DIMENSION_TEXTURE2D;
        sd.Texture2D.MipLevels = 1;
        sd.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
        if (FAILED(ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)zr->dtex, &sd, &zc[i].dsrv))) {
            if (nlog++ < 3) logf_("ZTEX: zeta 0x%08X is not readable (created before RECOMP_D3D11_ZTEX?)\n", zr->zeta_va);
            return NULL;
        }
        sd.Format = DXGI_FORMAT_X24_TYPELESS_G8_UINT;
        if (FAILED(ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)zr->dtex, &sd, &zc[i].ssrv))) {
            ID3D11ShaderResourceView_Release(zc[i].dsrv);
            return NULL;
        }
        memset(&td, 0, sizeof td);
        td.Width = rt_phys_w(t->width, t->height); td.Height = rt_phys_h(t->height); td.MipLevels = 1; td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(ID3D11Device_CreateTexture2D(g.dev, &td, NULL, &zc[i].ctex)) ||
            FAILED(ID3D11Device_CreateRenderTargetView(g.dev, (ID3D11Resource *)zc[i].ctex, NULL, &zc[i].rtv)) ||
            FAILED(ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)zc[i].ctex, NULL, &zc[i].srv))) {
            logf_("ZTEX: %ux%u copy texture failed\n", t->width, t->height);
            return NULL;
        }
        ID3D11Texture2D_AddRef(zr->dtex);
        zc[i].dtex = zr->dtex; zc[i].fmt = t->color;
        nzc++;
        logf_("ZTEX: zeta 0x%08X %ux%u sampled as fmt 0x%X (flip %u)\n",
                         zr->zeta_va, t->width, t->height, t->color, g.flips);
    }
    /* Copy now: the depth buffer as it stands at this draw. Unbind it as depth first. */
    {
        ID3D11ShaderResourceView *nos[2] = { NULL, NULL };
        bind_pssrv(g.ctx, 0, 2, nos);
    }
    bind_targets(g.ctx, 1, &zc[i].rtv, NULL);
    bind_blend(g.ctx, NULL, NULL, 0xFFFFFFFFu);
    bind_depth(g.ctx, NULL, 0);
    bind_raster(g.ctx, NULL);
    vp.TopLeftX = vp.TopLeftY = 0.0f;
    vp.Width = (float)rt_phys_w(t->width, t->height); vp.Height = (float)rt_phys_h(t->height);
    vp.MinDepth = 0.0f; vp.MaxDepth = 1.0f;
    bind_viewports(g.ctx, 1, &vp);
    bind_layout(g.ctx, NULL);
    bind_topology(g.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    bind_vs(g.ctx, vs, NULL, 0);
    bind_ps(g.ctx, ps[argb], NULL, 0);
    sv[0] = zc[i].dsrv; sv[1] = zc[i].ssrv;
    bind_pssrv(g.ctx, 0, 2, sv);
    batch_draw_immediate(g.ctx, 3, 0);
    sv[0] = sv[1] = NULL;
    bind_pssrv(g.ctx, 0, 2, sv);
    if (ztex_enabled() == 2 && g.dump_prefix && g.dump_every && (g.flips % g.dump_every) == 0) {
        char nm[64];   /* RECOMP_D3D11_ZTEX=2: also write the rebuilt bytes on dump frames */
        snprintf(nm, sizeof nm, "ztex_%u", g.flips);
        dump_tex(zc[i].ctex, nm, 0);
        strcat(nm, "_a");
        dump_tex(zc[i].ctex, nm, 1);
    }
    return zc[i].srv;
}

/* Depth/stencil surface for a render target, created on first use. */
static void ensure_depth(RenderTarget *r, const Nv2aRenderState *rs)
{
    D3D11_TEXTURE2D_DESC td;
    HRESULT hr;

    if (!rs || !rs->zeta_va) return;
    if (r->dsv && r->zeta_va == rs->zeta_va) return;
    /* a multisampled colour surface needs a depth buffer with the same sample count */
    if (r->dsv) { ID3D11DepthStencilView_Release(r->dsv); r->dsv = NULL; }
    if (r->dtex) { ID3D11Texture2D_Release(r->dtex); r->dtex = NULL; }
    /* RECOMP_D3D11_SHAREZ=1: the title has ONE zeta buffer that every pass (display buffer and
     * the offscreen render targets) tests against; it clears it with the display buffer only.
     * Give all render targets of one size and zeta address the same D3D depth buffer. */
    {
        static int share = -1;
        if (share < 0) share = getenv("RECOMP_D3D11_SHAREZ") && getenv("RECOMP_D3D11_SHAREZ")[0] == '1';
        if (share) {
            int k;
            for (k = 0; k < zpool_n; k++)
                if (zpool[k].va == rs->zeta_va && zpool[k].w == r->w && zpool[k].h == r->h && zpool[k].ms == r->ms) {
                    r->dtex = zpool[k].dtex; r->dsv = zpool[k].dsv;
                    ID3D11Texture2D_AddRef(r->dtex); ID3D11DepthStencilView_AddRef(r->dsv);
                    r->zeta_va = rs->zeta_va;
                    return;
                }
            zpool_want = 1;
        }
    }
    memset(&td, 0, sizeof td);
    td.Width = rt_phys_w(r->w, r->h); td.Height = rt_phys_h(r->h); td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    td.SampleDesc.Count = r->ms ? r->ms : 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    {   /* typeless so zeta_as_texture and the ambient occlusion pass can read it back */
        td.Format = DXGI_FORMAT_R24G8_TYPELESS;
        td.BindFlags |= D3D11_BIND_SHADER_RESOURCE;
    }
    hr = ID3D11Device_CreateTexture2D(g.dev, &td, NULL, &r->dtex);
    if (SUCCEEDED(hr)) {
        D3D11_DEPTH_STENCIL_VIEW_DESC dd;
        memset(&dd, 0, sizeof dd);
        dd.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
        dd.ViewDimension = r->ms ? D3D11_DSV_DIMENSION_TEXTURE2DMS : D3D11_DSV_DIMENSION_TEXTURE2D;
        hr = ID3D11Device_CreateDepthStencilView(g.dev, (ID3D11Resource *)r->dtex, &dd, &r->dsv);
    }
    if (FAILED(hr)) {
        logf_("depth buffer %ux%u failed 0x%08lX\n", r->w, r->h, (unsigned long)hr);
        if (r->dtex) { ID3D11Texture2D_Release(r->dtex); r->dtex = NULL; }
        return;
    }
    r->zeta_va = rs->zeta_va;
    if (zpool_want && zpool_n < 8) {
        zpool[zpool_n].va = rs->zeta_va; zpool[zpool_n].w = r->w; zpool[zpool_n].h = r->h;
        zpool[zpool_n].dtex = r->dtex; zpool[zpool_n].dsv = r->dsv; zpool[zpool_n].ms = r->ms;
        ID3D11Texture2D_AddRef(r->dtex); ID3D11DepthStencilView_AddRef(r->dsv);
        zpool_n++;
    }
    zpool_want = 0;
    if (g.log) logf_("depth buffer for surface 0x%08X: zeta 0x%08X\n", r->va, r->zeta_va);
}

#include "d3d11_frame_timing.inc"

static void be_clear(const Nv2aSurface *s, const Nv2aRenderState *rs,
                     uint32_t flags, uint32_t argb, uint32_t zstencil)
{
    RenderTarget *r;

    if (!init_window_and_device()) return;
    kit_flush(); s_kit_fresh = 1;
    gpu_time_begin();
    if (s_scale_applied != s_scale || s_msaa_applied != s_msaa || s_wsx_applied != s_wsx_want) rt_reset_all();
    tex_flush_if_changed();
    r = get_rt(s, surface_color_format());
    if (!r) return;
    r->uses++;
    if (g.log && (flags & 0xF0u) && argb != g.last_clear) {
        logf_("clear colour 0x%08X flags 0x%X surface 0x%08X flip %u\n", argb, flags, s->color_va, g.flips);
        g.last_clear = argb;
    }
    if (flags & 0xF0u) {
        float c[4];
        c[0] = ((argb >> 16) & 0xFF) / 255.0f;
        c[1] = ((argb >> 8) & 0xFF) / 255.0f;
        c[2] = (argb & 0xFF) / 255.0f;
        c[3] = ((argb >> 24) & 0xFF) / 255.0f;
        if (r->color_format == 1 || r->color_format == 2) c[3] = r->color_format == 2 ? 1.0f : 0.0f;
        batch_clear_color(g.ctx, r->ms ? r->mrtv : r->rtv, c);
        r->dirty = 1;
    }
    if ((flags & 3u) && rs && rs->zeta_va) {
        ensure_depth(r, rs);
        if (r->dsv) {
            UINT f = 0;
            if (flags & 1u) f |= D3D11_CLEAR_DEPTH;
            if (flags & 2u) f |= D3D11_CLEAR_STENCIL;
            batch_clear_depth(g.ctx, r->dsv, f,
                                                      (zstencil >> 8) / 16777215.0f,
                                                      (UINT8)(zstencil & 0xFF));
        }
    }
}

static uint32_t s_sched_di;
static uint64_t s_draw_us;   /* time inside be_draw, for RECOMP_FLIPTIME */
/* Widescreen 2D: the factor the vertex shader multiplies clip-space x by (1: leave the draw alone).
 * Hitz draws its HUD, menus and movies with the fixed-function pipeline and an orthographic
 * matrix (the w row of the composite is 0,0,0,w); 3D uses a perspective one or a vertex program.
 * Those 2D draws are squeezed back to 4:3 around the centre. Full-width 2D that is untextured or
 * samples a render target (fades, flashes, screen effects) keeps covering the whole wide image. */
static int ws_samples_rt(const Nv2aTexture *t)
{
    int i;
    if (!t) return 0;
    for (i = 0; i < g.nrt; i++)
        if (g.rt[i].va == t->offset && g.rt[i].w == t->width && g.rt[i].h == t->height) return 1;
    return 0;
}

/* HUD at the edges. A squeezed 2D draw normally lands in the 4:3 middle; side-anchored HUD pieces
 * instead move out by the pillarbox margin, keeping their 4:3 distance from the nearest edge. Pieces
 * are judged as groups, not one by one: each frame's squeezed 2D boxes are joined into touching
 * clusters (the clock's time and "1ST" are separate draws, the meters' caps are separate from their
 * bars), and a draw takes the side of the previous frame's cluster that contains it. A cluster moves
 * only when it sits in the top or bottom quarter of the screen, wholly on one side of the centre and
 * reaching into that side's outer quarter (ws_hud_side_of):
 * the clock and the pause panel straddle the centre and stay; mid-screen 2D (markers that follow the
 * players) stays. A draw no cluster contains (it moved or grew faster than the clusters' reach) takes the side of the
 * cluster its picture was in the frame before, the nearest such draw; a picture new this frame is judged by the same
 * rule with the touching draws already made this frame. So what moves together stays together: the in-game pause menus
 * zooming in past their size (2026-12-20) and the goal / penalty cards rising (2026-12-22) had their frames' ends
 * thrown to the screen's edges, and the turbo meter zooming in had parts of it left in the middle (2026-12-22).
 * A panel that slides in from beyond the top or bottom keeps the side it came in on while it stays in its column, however
 * far it comes down: the D-pad's strategy window takes the team box's place at the edge and rests 3 units below the
 * quarter, where it jumped from the edge to the middle (2026-12-30). */
typedef struct { float x0, y0, x1, y1; } WsBox;
#define WS_HUD_MAX 512
static WsBox s_hud_cur[WS_HUD_MAX], s_hud_grp[WS_HUD_MAX];
static signed char s_hud_side[WS_HUD_MAX];
static int s_hud_ncur, s_hud_ngrp;
static float s_hud_w = 640.0f, s_hud_h = 480.0f;
typedef struct { uint32_t tex; float w, h, cx, cy; int box, side; /* each squeezed draw's picture, size, place, its box in
                                                                   * s_hud_cur, its cluster's side (set at the flip) */
                 int slid; float ex; } WsHudPic;                  /* came in from beyond the top / bottom, at this centre x */
static WsHudPic s_hud_pic[2][WS_HUD_MAX];
static int s_hud_npic[2], s_hud_picf;                          /* [s_hud_picf] this frame, [!s_hud_picf] the last */

/* the draw's picture last frame: the nearest such draw, one at this size before one at another (zooming: a pause menu's
 * cluster is centred, the turbo meter's is at its edge); NULL when it was not drawn then (new) */
static const WsHudPic *ws_hud_last_pic(uint32_t tex, float w, float h, float cx, float cy)
{
    const WsHudPic *L = s_hud_pic[!s_hud_picf], *same = NULL, *zoomed = NULL;
    int i, n = s_hud_npic[!s_hud_picf];
    float best = 1e30f, zbest = 1e30f;
    if (!tex) return NULL;
    for (i = 0; i < n; i++) {
        float d;
        if (L[i].tex != tex) continue;
        d = (L[i].cx - cx) * (L[i].cx - cx) + (L[i].cy - cy) * (L[i].cy - cy);
        if (fabsf(L[i].w - w) > 0.5f || fabsf(L[i].h - h) > 0.5f) {
            if (d < zbest) { zbest = d; zoomed = &L[i]; }
            continue;
        }
        if (d < best) { best = d; same = &L[i]; }
    }
    return same ? same : zoomed;
}

/* Edge-anchored: wholly one side of the centre and reaching into that side's outer quarter. The clock
 * never qualifies, whatever its digits do ("1:57" is narrower than "2:44" and stops straddling the
 * centre, which once split it from "1ST"); the team boxes and the boost meters always do. */
static int ws_hud_side_of(const WsBox *b, float W, float H)
{
    if (!(b->y1 < H * 0.25f || b->y0 > H * 0.75f)) return 0;
    if (b->x1 < W * 0.5f && b->x0 < W * 0.25f) return -1;
    if (b->x0 > W * 0.5f && b->x1 > W * 0.75f) return 1;
    return 0;
}

/* the clip-space shift for one squeezed draw (0: centred as before) */
static float ws_hud_offset(float x0, float y0, float x1, float y1, float W, float H, float sq, uint32_t tex)
{
    WsBox b;
    int i, side = 2;
    float cx = 0.5f * (x0 + x1), cy = 0.5f * (y0 + y1);
    const WsHudPic *was;
    if (!s_hud_edges) return 0.0f;
    was = ws_hud_last_pic(tex, x1 - x0, y1 - y0, cx, cy);
    b.x0 = x0; b.y0 = y0; b.x1 = x1; b.y1 = y1;
    if (s_hud_ncur < WS_HUD_MAX) s_hud_cur[s_hud_ncur++] = b;
    s_hud_w = W; s_hud_h = H;
    for (i = 0; i < s_hud_ngrp && side != 0; i++) {
        const WsBox *g2 = &s_hud_grp[i];
        if (x0 < g2->x0 - 0.5f || x1 > g2->x1 + 0.5f || y0 < g2->y0 - 0.5f || y1 > g2->y1 + 0.5f) continue;
        side = s_hud_side[i];                         /* 0: inside a centred cluster, stays */
    }
    if (side == 2 && was) side = was->side;
    if (side == 2) {                                  /* new: with the touching draws made so far this frame */
        float tx = 16.0f * W / 640.0f, ty = 8.0f * H / 480.0f;
        int grew = 1, pass;
        for (pass = 0; grew && pass < 4; pass++) {
            grew = 0;
            for (i = 0; i < s_hud_ncur - 1; i++) {
                const WsBox *a = &s_hud_cur[i];
                float gx = a->x0 > b.x1 ? a->x0 - b.x1 : b.x0 > a->x1 ? b.x0 - a->x1 : 0;
                float gy = a->y0 > b.y1 ? a->y0 - b.y1 : b.y0 > a->y1 ? b.y0 - a->y1 : 0;
                if (gx > tx || gy > ty) continue;
                if (a->x0 < b.x0) { b.x0 = a->x0; grew = 1; }
                if (a->y0 < b.y0) { b.y0 = a->y0; grew = 1; }
                if (a->x1 > b.x1) { b.x1 = a->x1; grew = 1; }
                if (a->y1 > b.y1) { b.y1 = a->y1; grew = 1; }
            }
        }
        side = ws_hud_side_of(&b, W, H);
    }
    if (tex && s_hud_npic[s_hud_picf] < WS_HUD_MAX) {
        WsHudPic *q = &s_hud_pic[s_hud_picf][s_hud_npic[s_hud_picf]++];
        q->tex = tex; q->w = x1 - x0; q->h = y1 - y0; q->cx = cx; q->cy = cy; q->side = side;
        q->box = s_hud_ncur - 1;
        q->slid = was && was->slid && fabsf(was->ex - cx) < 8.0f * W / 640.0f;   /* (its arrows sway by 5) */
        q->ex = q->slid ? was->ex : cx;
    }
    {   /* RECOMP_WS_HUD_LOG=<file>: every piece of every frame: flip, picture, box on the 4:3 picture, the side it went to */
        static FILE *hl; static int hl_init;
        if (!hl_init) { const char *e = getenv("RECOMP_WS_HUD_LOG"); hl_init = 1; if (e && *e) hl = fopen(e, "w"); }
        if (hl) fprintf(hl, "%u %08X %.1f %.1f %.1f %.1f %d\n", (unsigned)g.flips, tex, x0, y0, x1, y1, side);
    }
    return (float)side * (1.0f - sq);
}

/* at the flip: this frame's boxes become the clusters the next frame is judged by */
static void ws_hud_frame_end(void)
{
    static int par[WS_HUD_MAX];
    int n = s_hud_ncur, i, j;
    float tx = 16.0f * s_hud_w / 640.0f, ty = 8.0f * s_hud_h / 480.0f;
    int pf = s_hud_picf;
    s_hud_ncur = 0;
    s_hud_picf = !s_hud_picf;                                 /* this frame's pictures become the last frame's */
    s_hud_npic[s_hud_picf] = 0;
    for (i = 0; i < n; i++) par[i] = i;
    for (i = 0; i < n; i++)
        for (j = i + 1; j < n; j++) {
            const WsBox *a = &s_hud_cur[i], *b = &s_hud_cur[j];
            float gx = a->x0 > b->x1 ? a->x0 - b->x1 : b->x0 > a->x1 ? b->x0 - a->x1 : 0;
            float gy = a->y0 > b->y1 ? a->y0 - b->y1 : b->y0 > a->y1 ? b->y0 - a->y1 : 0;
            if (gx <= tx && gy <= ty) {
                int ri = i, rj = j;
                while (par[ri] != ri) ri = par[ri] = par[par[ri]];
                while (par[rj] != rj) rj = par[rj] = par[par[rj]];
                if (ri != rj) par[ri > rj ? ri : rj] = ri < rj ? ri : rj;
            }
        }
    {
        static int grp_of[WS_HUD_MAX];                 /* root index -> cluster number */
        s_hud_ngrp = 0;
        for (i = 0; i < n; i++) {
            int r = i;
            while (par[r] != r) r = par[r];
            par[i] = r;                                /* flattened: every node points at its root */
        }
        for (i = 0; i < n; i++)
            if (par[i] == i) { grp_of[i] = s_hud_ngrp; s_hud_grp[s_hud_ngrp++] = s_hud_cur[i]; }
        for (i = 0; i < n; i++) {
            WsBox *g2 = &s_hud_grp[grp_of[par[i]]];
        if (s_hud_cur[i].x0 < g2->x0) g2->x0 = s_hud_cur[i].x0;
        if (s_hud_cur[i].y0 < g2->y0) g2->y0 = s_hud_cur[i].y0;
        if (s_hud_cur[i].x1 > g2->x1) g2->x1 = s_hud_cur[i].x1;
            if (s_hud_cur[i].y1 > g2->y1) g2->y1 = s_hud_cur[i].y1;
        }
    }
    for (i = 0; i < s_hud_ngrp; i++) s_hud_side[i] = (signed char)ws_hud_side_of(&s_hud_grp[i], s_hud_w, s_hud_h);
    {
        static int grp_of2[WS_HUD_MAX];                /* box -> its cluster, for the pictures' sides */
        int k = 0;
        for (i = 0; i < n; i++) if (par[i] == i) grp_of2[i] = k++;
        for (i = 0; i < s_hud_npic[pf]; i++) {         /* a panel that slid in keeps its side (still wholly on it) */
            const WsHudPic *q = &s_hud_pic[pf][i];
            const WsBox *g2;
            if (!q->slid || q->box < 0 || q->box >= n) continue;
            k = grp_of2[par[q->box]]; g2 = &s_hud_grp[k];
            if (g2->x1 < s_hud_w * 0.5f && g2->x0 < s_hud_w * 0.25f) s_hud_side[k] = -1;
            else if (g2->x0 > s_hud_w * 0.5f && g2->x1 > s_hud_w * 0.75f) s_hud_side[k] = 1;
        }
        for (i = 0; i < s_hud_npic[pf]; i++) {
            WsHudPic *q = &s_hud_pic[pf][i];
            if (q->box < 0 || q->box >= n) { q->slid = 0; continue; }
            k = grp_of2[par[q->box]];
            q->side = s_hud_side[k];
            if (!q->side) q->slid = 0;
            else if (!q->slid && (s_hud_grp[k].y0 < 0.0f || s_hud_grp[k].y1 > s_hud_h)) { q->slid = 1; q->ex = q->cx; }
        }
    }
    if (s_ws_trace_flip && g.flips == s_ws_trace_flip)
        for (i = 0; i < s_hud_ngrp; i++)
            fprintf(stderr, "[WS] hud cluster %.0f,%.0f..%.0f,%.0f side %d\n", s_hud_grp[i].x0, s_hud_grp[i].y0,
                    s_hud_grp[i].x1, s_hud_grp[i].y1, s_hud_side[i]);
}

static int tex_fe(const Nv2aTexture *t);

/* the x range a flat 2D draw covers on the 640-wide picture (0: not flat 2D, e.g. a 3D model) */
static int ws_draw_x(const Nv2aBatch *b, const Nv2aBatchExt *x, int gpu, float *lo, float *hi)
{
    *lo = 1e30f; *hi = -1e30f;
    if (gpu) {
        const Nv2aGpuVs *gv = x->gpu;
        const float *k = (const float *)(gv->block + GVS_OFF_CONST);
        const uint32_t *ad = (const uint32_t *)(gv->block + GVS_OFF_ATTR);
        const uint32_t *ix = (const uint32_t *)(gv->block + GVS_OFF_IDX);
        uint32_t i, n, sz;
        if (!gv->fixed_function) return 0;
        if (fabsf(k[12]) > 1e-6f || fabsf(k[13]) > 1e-6f || fabsf(k[14]) > 1e-6f || fabsf(k[15]) < 1e-12f) return 0;
        if (ad[3] || (ad[2] & 255u) != 2u || (ad[2] >> 8) < 2u) return 0;
        float o[6] = { 1e30f, -1e30f, 1e30f, -1e30f, 1e30f, -1e30f };   /* object-space x, y, z range */
        sz = ad[2] >> 8; n = gv->nidx < 4096u ? gv->nidx : 4096u;
        for (i = 0; i < n; i++) {
            uint64_t a = (uint64_t)ad[0] + (uint64_t)ix[i] * ad[1];
            float p[4] = { 0, 0, 0, 1 }, sx;
            int c;
            if (a + sz * 4u > gv->block_bytes) break;
            memcpy(p, gv->block + a, sz * 4u);
            sx = (k[0] * p[0] + k[1] * p[1] + k[2] * p[2] + k[3] * p[3]) / k[15] + k[74 * 4];
            if (sx < *lo) *lo = sx; if (sx > *hi) *hi = sx;
            for (c = 0; c < 3; c++) { if (p[c] < o[2 * c]) o[2 * c] = p[c]; if (p[c] > o[2 * c + 1]) o[2 * c + 1] = p[c]; }
        }
        /* depth in the object itself: a part of a 3D model (the menu's trophy, table, globe), drawn
           ortho like the 2D but kept whole and in the middle, never split by its parts' centres */
        if (sz >= 3u && *lo <= *hi) {
            float dx = o[1] - o[0], dy = o[3] - o[2], dz = o[5] - o[4];
            float m = fabsf(k[0]) + fabsf(k[1]) + fabsf(k[4]) + fabsf(k[5]);
            if (dz > 0.01f * (dx > dy ? dx : dy)) return 0;
            /* turned: the object's z moves it on screen (a thin model part edge-on, the clipboard's
               sheet); flat menu art is only ever scaled and moved */
            if (fabsf(k[2]) + fabsf(k[6]) > 1e-3f * m || fabsf(k[1]) + fabsf(k[4]) > 1e-3f * m) return 0;
        }
    } else {
        uint32_t i;
        float zlo = 1e30f, zhi = -1e30f;
        for (i = 0; i < b->count; i++) {
            if (fabsf(b->vertices[i].rhw - 1.0f) > 1e-4f) return 0;
            if (b->vertices[i].x < *lo) *lo = b->vertices[i].x;
            if (b->vertices[i].x > *hi) *hi = b->vertices[i].x;
            if (b->vertices[i].z < zlo) zlo = b->vertices[i].z;
            if (b->vertices[i].z > zhi) zhi = b->vertices[i].z;
        }
        if (b->count && zhi - zlo > 1e-5f * (fabsf(zhi) > 1.0f ? fabsf(zhi) : 1.0f)) return 0;   /* a model part */
    }
    return *lo <= *hi;
}

/* the x range any fixed-function draw covers on the 640-wide picture, a 3D model's part too (its vertices
 * projected, perspective or not); 0 when it cannot be read */
static int ws_any_x(const Nv2aBatch *b, const Nv2aBatchExt *x, int gpu, float *lo, float *hi)
{
    if (ws_draw_x(b, x, gpu, lo, hi)) return 1;
    *lo = 1e30f; *hi = -1e30f;
    if (gpu && x && x->gpu && x->gpu->fixed_function && x->gpu->block) {
        const Nv2aGpuVs *gv = x->gpu;
        const float *k = (const float *)(gv->block + GVS_OFF_CONST);
        const uint32_t *ad = (const uint32_t *)(gv->block + GVS_OFF_ATTR);
        const uint32_t *ix = (const uint32_t *)(gv->block + GVS_OFF_IDX);
        uint32_t i, n, sz = ad[2] >> 8;
        if (ad[3] || (ad[2] & 255u) != 2u || sz < 2u || sz > 4u) return 0;
        n = gv->nidx < 4096u ? gv->nidx : 4096u;
        for (i = 0; i < n; i++) {
            uint64_t a = (uint64_t)ad[0] + (uint64_t)ix[i] * ad[1];
            float p[4] = { 0, 0, 0, 1 }, w, sx;
            if (a + sz * 4u > gv->block_bytes) break;
            memcpy(p, gv->block + a, sz * 4u);
            w = k[12] * p[0] + k[13] * p[1] + k[14] * p[2] + k[15] * p[3];
            if (w <= 1e-6f) return 0;                             /* behind the eye: not wholly anywhere */
            sx = (k[0] * p[0] + k[1] * p[1] + k[2] * p[2] + k[3] * p[3]) / w + k[74 * 4];
            if (sx < *lo) *lo = sx; if (sx > *hi) *hi = sx;
        }
    } else if (!gpu) {
        uint32_t i;
        for (i = 0; i < b->count; i++) {
            if (b->vertices[i].x < *lo) *lo = b->vertices[i].x;
            if (b->vertices[i].x > *hi) *hi = b->vertices[i].x;
        }
    }
    return *lo <= *hi;
}

/* The main menu's 3D model (globe, Cup, table, trophy, cone, clipboard): every part of it, scaled
 * about the models' common spot on the 4:3 menu (WS_MODEL_X/Y, 640x480 units) and moved to a spot
 * of the wide screen. RECOMP_MENU_MODEL=scale,x,y tries other places (x, y: fractions of the
 * screen; 1,0,0: the 4:3 place). */
#define WS_MODEL_X 195.0f
#define WS_MODEL_Y 200.0f
static float s_ws_ysc, s_ws_yoff;
static float ws_menu_model(float sq, float *off)
{
    static int init;
    static float S = 1.25f, tx = 0.40f, ty = 0.45f;
    float c0 = WS_MODEL_X / 320.0f - 1.0f, cy0 = 1.0f - WS_MODEL_Y / 240.0f;
    if (!init) {
        const char *e = getenv("RECOMP_MENU_MODEL");
        init = 1;
        if (e && *e) sscanf(e, "%f,%f,%f", &S, &tx, &ty);
    }
    if (S <= 0.0f) return sq;
    *off = (tx * 2.0f - 1.0f) - c0 * S * sq;
    s_ws_ysc = S; s_ws_yoff = (1.0f - ty * 2.0f) - cy0 * S;
    if (S == 1.0f && tx == 0.0f && ty == 0.0f) { *off = 0.0f; s_ws_ysc = 0.0f; s_ws_yoff = 0.0f; return sq; }
    return S * sq;
}

/* Wide menus, backdrop-only screens: is a draw lying off the 4:3 picture moving (sliding in or out)?
 * It is when the previous frame had the same texture at the same width somewhere else, and none at
 * this very place: parked draws sit still, and a new one shows from its second frame on. */
#define WS_OFF_MAX 256
typedef struct { uint32_t tex; float w, lo; } WsOff;
static int ws_off_moving(const Nv2aTexture *t, float lo, float hi)
{
    static WsOff prev[WS_OFF_MAX], cur[WS_OFF_MAX];
    static int np, nc;
    static uint32_t flip;
    uint32_t tex = t ? t->offset : 0;
    float w = hi - lo;
    int i, moved = 0;
    if (flip != g.flips) {
        if (g.flips - flip == 1u) { memcpy(prev, cur, sizeof(WsOff) * (size_t)nc); np = nc; } else np = 0;
        nc = 0;
        flip = g.flips;
    }
    if (nc < WS_OFF_MAX) { cur[nc].tex = tex; cur[nc].w = w; cur[nc].lo = lo; nc++; }
    for (i = 0; i < np; i++) {
        if (prev[i].tex != tex || fabsf(prev[i].w - w) > 0.5f) continue;
        if (fabsf(prev[i].lo - lo) < 0.25f) return 0;          /* the same draw, in the same place */
        moved = 1;
    }
    return moved;
}

/* the moving picture of the menus' backdrop (bg.fng's bg.avi): the only movie of this shape */
static int menu_movie_tex(const Nv2aTexture *t)
{
    return t && t->width == 256 && t->height == 512 && t->color == 0x25;
}
/* a movie played over the whole screen (Options > Movies, the credits): video formats (YUY2, UYVY) are used
 * by movies only. All of them are 4:3 (640x480, 320x240), so while one plays a wide menu's frame is an ordinary 4:3
 * one again (ws_menu_on), with black sides, as the intro's: the backdrop would show beside it. */
static int full_movie_tex(const Nv2aTexture *t)
{
    return t && (t->color == 0x24 || t->color == 0x25) && !menu_movie_tex(t);
}
/* mod.ini menu_movie=0: the active mod's menus go without it (its arc picture, D_Slider.tga, covers the same
 * part of the screen, so a mod paints its own there) */
static int menu_movie_off(void)
{
    static int off = -1;
    if (off < 0) {
        extern const WCHAR *hitz_mod_dir(void);
        const WCHAR *md = hitz_mod_dir();
        char v[16] = "";
        if (md && !(hitz_mod_off() & HITZ_PART_MENUS)) hitz_mod_info(md, "menu_movie", v, sizeof v);
        off = v[0] == '0';
        if (off) fprintf(stderr, "[MOD] menu_movie=0: the menus' movie is not drawn\n");
    }
    return off;
}

/* the arc's picture ends 2 units short of the screen's right edge (the movie, behind it, reaches it): without
 * the movie it is moved those 2 units, so what a mod painted there meets the edge */
static float menu_arc_shift(float sq) { return menu_movie_off() ? 2.0f / 320.0f * sq : 0.0f; }

/* a menu draw on a wide-menu screen: its squeeze, and its shift in *off (see ws_menu_on) */
static int ws_wide_backdrop(const RenderTarget *r, const Nv2aBatch *b, const Nv2aBatchExt *x, int gpu, float *off, float sq, float *ret);
static float ws_menu_place(const RenderTarget *r, const Nv2aBatch *b, const Nv2aBatchExt *x, int gpu, float *off)
{
    float sq = 1.0f / s_wsx_applied, lo, hi, a, bb, side;
    const Nv2aTexture *t = (x && x->tex_valid[0]) ? &x->tex[0] : b->texture;
    int fe = tex_fe(t);
    if (s_ws_pass) { ws_swoop_pass(s_ws_pass, &sq, off, &a, &bb); return sq; }
    if (s_ws_menu == 2) {                                       /* the backdrop only: content stays centred */
        if (!ws_draw_x(b, x, gpu, &lo, &hi)) return sq;
        {   float c; if (ws_wide_backdrop(r, b, x, gpu, off, sq, &c)) return c; }   /* a mod's wide backdrop: its own shape */
        if (lo <= 1.0f && hi >= (float)r->w - 1.0f) return 1.0f;
        /* centred at its size, so the sides show what lies just off the 4:3 picture: a list sliding in
         * from the left is seen entering at the screen's edge, not popping in at the 4:3 edge. What
         * lies there and does not move is parked (Options parks a column of black bars at x -103..-23)
         * and stays out of sight, as does everything past the wide screen's edges. */
        side = ((float)r->w * s_wsx_applied - (float)r->w) * 0.5f;
        if (hi <= -side || lo >= (float)r->w + side || ((hi <= 0.0f || lo >= (float)r->w) && !ws_off_moving(t, lo, hi)))
            *off = lo >= (float)r->w ? 4.0f : -4.0f;
        else if (fe == WS_FE_SLIDER || menu_movie_tex(t))
            *off = 1.0f - sq + (fe == WS_FE_SLIDER ? menu_arc_shift(sq) : 0.0f);   /* the backdrop's slider and movie: right edge */
        return sq;
    }
    if (s_ws_trace_flip && g.flips == s_ws_trace_flip) {
        int ok2 = ws_draw_x(b, x, gpu, &lo, &hi);
        fprintf(stderr, "[WSM] gpu %d ff %d n %u tex %ux%u fe %d flat %d x %.1f..%.1f\n", gpu,
                gpu && x && x->gpu ? x->gpu->fixed_function : -1, gpu && x && x->gpu ? x->gpu->nidx : b->count,
                t ? t->width : 0, t ? t->height : 0, fe, ok2, lo, hi);
    }
    if (!ws_draw_x(b, x, gpu, &lo, &hi)) return ws_menu_model(sq, off);   /* 3D: the menu's model */
    {   /* A help page (H_MAINMENU) over the main menu: its full-screen black panel (the main menu has none:
         * its only polygon_black is 300 wide) starts it, and from there on in the frame its draws are laid
         * out as a page: the frame's sides at the screen's edges, its top and bottom across the screen,
         * the text centred as made for 4:3 (pushed to either edge it fell apart: a gap in the frame's
         * top, lines and labels torn from each other). */
        static uint32_t cnt_flip, ovl_flip;
        static int cnt;
        float e = (float)r->w * (24.0f / 640.0f);
        int full = lo <= 1.0f && hi >= (float)r->w - 1.0f;
        if (cnt_flip != g.flips) { cnt_flip = g.flips; cnt = 0; }
        cnt++;
        if (full && fe == WS_FE_BLACK && cnt > 1) ovl_flip = g.flips;
        if (ovl_flip == g.flips) {
            if (full || (lo <= e && hi >= (float)r->w - e)) return 1.0f;           /* the panel, the frame's top / bottom */
            if (hi - lo <= e && (hi <= e || lo >= (float)r->w - e)) {               /* the frame's sides and corners */
                *off = (lo + hi) * 0.5f >= WS_MENU_MID ? 1.0f - sq : -(1.0f - sq);
                return sq;
            }
            *off = 0.0f;                                                            /* the page's text, centred */
            return sq;
        }
    }
    if (lo <= 1.0f && hi >= (float)r->w - 1.0f && fe != WS_FE_SWOOP) return 1.0f;   /* full width: fills */
    if (hi <= 0.0f || lo >= (float)r->w) { *off = lo >= (float)r->w ? 4.0f : -4.0f; return sq; }   /* parked off the
                                                                  4:3 picture: kept off the wide screen too */
    *off = (lo + hi) * 0.5f >= WS_MENU_MID ? 1.0f - sq : -(1.0f - sq);   /* to its own edge */
    if (fe == WS_FE_SLIDER) *off += menu_arc_shift(sq);
    return sq;
}

/* the frame holds a mod's title picture (ws_squeeze): the present keeps its sides */
static uint32_t s_ws_title_flip;
static int s_ws_title_seen;

/* the last frame with a mod's wide backdrop (ws_wide_backdrop); a 3D draw of such a frame is cut to the 4:3 middle
 * (s_ws_clip43, be_draw): the franchise screens park a spinning locker-room model outside the 4:3 picture, partly in
 * parts no x range can be read from (vertex programs); the flat interface is never cut */
static uint32_t s_ws_bd_flip;
static int s_ws_bd_seen, s_ws_clip43;
static float s_ws_clip_sq = 1.0f;

/* the texture's cache entry shows its replacement picture (not the game's own while the replacement loads) */
static int tex_repl_ready(const Nv2aTexture *t)
{
    int i;
    for (i = 0; i < s_ntex; i++)
        if (s_tex[i].off == t->offset && s_tex[i].color == t->color && s_tex[i].w == t->width
            && s_tex[i].h == t->height && s_tex[i].pitch == t->pitch) return s_tex[i].repl && !s_tex[i].pack_wait;
    return 0;
}

/* the width / height of the active mod's picture for this texture (its PNG header, read once), or 0 */
static float mod_pic_aspect(const Nv2aTexture *t)
{
    int i;
    if (!t || !s_nmodtex || (i = pack_find_mod(mod_tex_key(t))) < 0) return 0.0f;
    if (s_pack[i].asp == 0.0f) {
        FILE *f = fopen(s_pack[i].path, "rb");
        unsigned char h[24];
        s_pack[i].asp = -1.0f;
        if (f) {
            if (fread(h, 1, 24, f) == 24 && !memcmp(h + 1, "PNG", 3) && !memcmp(h + 12, "IHDR", 4)) {
                uint32_t w = (uint32_t)h[16] << 24 | (uint32_t)h[17] << 16 | (uint32_t)h[18] << 8 | h[19];
                uint32_t hh = (uint32_t)h[20] << 24 | (uint32_t)h[21] << 16 | (uint32_t)h[22] << 8 | h[23];
                if (w && hh) s_pack[i].asp = (float)w / (float)hh;
            }
            fclose(f);
        }
    }
    return s_pack[i].asp > 0.0f ? s_pack[i].asp : 0.0f;
}

/* a full-screen draw of a mod's wide picture (1.5 or wider: a backdrop made for wide screens) on a menu frame: it keeps
 * its shape and covers the screen (*ret, the horizontal factor), on the arc screens and the 4:3 ones alike, and the
 * frame is presented whole. Until the picture has loaded (async) the game's own 4:3 one would be stretched: off screen */
static int ws_wide_backdrop(const RenderTarget *r, const Nv2aBatch *b, const Nv2aBatchExt *x, int gpu, float *off, float sq, float *ret)
{
    const Nv2aTexture *tt = (x && x->tex_valid[0]) ? &x->tex[0] : b->texture;
    float lo, hi, a, c;
    if (!tt || !s_nmodtex || !ws_draw_x(b, x, gpu, &lo, &hi) || lo > 1.0f || hi < (float)r->w - 1.0f) return 0;
    if ((a = mod_pic_aspect(tt)) < 1.5f) return 0;
    if (!tex_repl_ready(tt)) { *off = -4.0f; *ret = sq; return 1; }
    c = a / ws_present_aspect();
    s_ws_title_flip = g.flips; s_ws_title_seen = 1;
    s_ws_bd_flip = g.flips; s_ws_bd_seen = 1;
    *ret = c > 1.0f ? c : 1.0f;
    return 1;
}

static float ws_squeeze(const RenderTarget *r, const Nv2aBatch *b, const Nv2aBatchExt *x, int gpu, float *off)
{
    float lo = 1e30f, hi = -1e30f, ylo = 1e30f, yhi = -1e30f, sq;
    int textured, rt_src;
    uint32_t tex = 0;
    *off = 0.0f;
    s_ws_ysc = 0.0f; s_ws_yoff = 0.0f;
    s_ws_clip43 = 0;
    {   /* a mod's title picture (hitz_fe_patch.c patch_title, a full-screen quad): it is 16:9, so it keeps
           its shape and covers the screen; a narrower screen (16:10, 4:3) shows its middle */
        const Nv2aTexture *tt = (x && x->tex_valid[0]) ? &x->tex[0] : b->texture;
        if (tt && tt->width == 256 && tt->height == 128 && tt->color == 0x0E && mod_tex_key(tt) == HITZ_TITLE_TEX_KEY
            && ws_draw_x(b, x, gpu, &lo, &hi) && hi - lo >= 0.9f * (float)r->w) {   /* full screen: not the title tab's letters (hitz_fe_patch.c title_tab) */
            float c = (16.0f / 9.0f) / ws_present_aspect();
            s_ws_title_flip = g.flips; s_ws_title_seen = 1;   /* the frame is presented whole, not as 4:3 */
            return c > 1.0f ? c : 1.0f;
        }
    }
    if (s_wsx_applied <= 1.0f || rt_phys_w(r->w, r->h) == (UINT)((float)r->w * s_scale_f + 0.5f)) return 1.0f;
    sq = 1.0f / s_wsx_applied;
    if (!ws_wide_frame()) {   /* a menu frame: no widened camera, the whole picture is 4:3 */
        if (s_ws_menu && full_movie_tex((x && x->tex_valid[0]) ? &x->tex[0] : b->texture)
            && ws_draw_x(b, x, gpu, &lo, &hi) && lo <= 1.0f && hi >= (float)r->w - 1.0f) {
            s_ws_movie_flip = g.flips; s_ws_movie_seen = 1;
        }
        if (s_ws_bd_seen && g.flips - s_ws_bd_flip <= 1u) {   /* a 3D draw on a frame with a wide backdrop: cut to 4:3 */
            float l3, h3;
            if (!ws_draw_x(b, x, gpu, &l3, &h3)) { s_ws_clip43 = 1; s_ws_clip_sq = sq; }
        }
        {   /* a 3D model's part wholly outside the 4:3 picture is kept off screen, as the black sides hid it (the
               franchise screens park a spinning locker-room model at the left; the arc screens' parking of flat art
               below cannot measure a model's part). [WS43] logs it (at most 40) */
            float l2, h2;
            if (!ws_draw_x(b, x, gpu, &l2, &h2) && ws_any_x(b, x, gpu, &l2, &h2) && (h2 < -1.0f || l2 > (float)r->w + 1.0f)) {
                static int nlog;
                if (nlog++ < 40)
                    fprintf(stderr, "[WS43] flip %u: a model part at x %.0f..%.0f of %u kept off screen (arcs %d)\n",
                            (unsigned)g.flips, (double)l2, (double)h2, (unsigned)r->w, ws_menu_on());
                *off = l2 > (float)r->w ? 4.0f : -4.0f;
                return sq;
            }
        }
        if (ws_menu_on()) return ws_menu_place(r, b, x, gpu, off);
        {   /* a screen without the arcs (the franchise globe's, ...) stays 4:3, but a mod's wide picture for its
               full-screen backdrop covers the screen (ws_wide_backdrop) and the frame is presented whole; the screen's own
               content stays 4:3 in the middle, and what it parks outside the 4:3 picture stays out of sight as on the
               arc screens (ws_menu_place), so the frames before and after the arcs leave look alike */
            float c;
            if (ws_wide_backdrop(r, b, x, gpu, off, sq, &c)) return c;
            if (s_ws_bd_seen && g.flips - s_ws_bd_flip <= 1u && ws_draw_x(b, x, gpu, &lo, &hi)) {
                const Nv2aTexture *tt = (x && x->tex_valid[0]) ? &x->tex[0] : b->texture;
                float side = ((float)r->w * s_wsx_applied - (float)r->w) * 0.5f;
                if (hi <= -side || lo >= (float)r->w + side || ((hi <= 0.0f || lo >= (float)r->w) && !ws_off_moving(tt, lo, hi)))
                    *off = lo >= (float)r->w ? 4.0f : -4.0f;
            }
        }
        if (s_ws_trace_flip && g.flips == s_ws_trace_flip) fprintf(stderr, "[WS] menu frame: all squeezed\n");
        return sq;
    }
    if (gpu) {
        const Nv2aGpuVs *gv = x->gpu;
        const float *k = (const float *)(gv->block + GVS_OFF_CONST);
        const uint32_t *ad = (const uint32_t *)(gv->block + GVS_OFF_ATTR);
        const uint32_t *ix = (const uint32_t *)(gv->block + GVS_OFF_IDX);
        uint32_t i, n, sz;
        if (!gv->fixed_function) return 1.0f;                                   /* vertex program: 3D */
        if (s_ws_trace_flip && g.flips == s_ws_trace_flip)
            fprintf(stderr, "[WS] ff K0 %g %g %g %g K3 %g %g %g %g K74 %g %g\n", k[0], k[1], k[2], k[3],
                    k[12], k[13], k[14], k[15], k[296], k[297]);
        if (fabsf(k[12]) > 1e-6f || fabsf(k[13]) > 1e-6f || fabsf(k[14]) > 1e-6f) return 1.0f;  /* perspective */
        if (fabsf(k[15]) < 1e-12f) return 1.0f;
        /* screen x of every vertex: (row 0 . p) / w + offset (constant 74), as the FFP shader does */
        if (ad[3] || (ad[2] & 255u) != 2u || (ad[2] >> 8) < 2u) return sq;
        sz = ad[2] >> 8; n = gv->nidx < 4096u ? gv->nidx : 4096u;
        for (i = 0; i < n; i++) {
            uint64_t a = (uint64_t)ad[0] + (uint64_t)ix[i] * ad[1];
            float p[4] = { 0, 0, 0, 1 }, sx, sy;
            if (a + sz * 4u > gv->block_bytes) break;
            memcpy(p, gv->block + a, sz * 4u);
            sx = (k[0] * p[0] + k[1] * p[1] + k[2] * p[2] + k[3] * p[3]) / k[15] + k[74 * 4];
            sy = (k[4] * p[0] + k[5] * p[1] + k[6] * p[2] + k[7] * p[3]) / k[15] + k[74 * 4 + 1];
            if (sx < lo) lo = sx; if (sx > hi) hi = sx;
            if (sy < ylo) ylo = sy; if (sy > yhi) yhi = sy;
        }
        textured = x->tex_valid[0];
        rt_src = textured && ws_samples_rt(&x->tex[0]);
        tex = textured ? x->tex[0].offset : 0u;
    } else {
        uint32_t i;
        for (i = 0; i < b->count; i++) {
            if (fabsf(b->vertices[i].rhw - 1.0f) > 1e-4f) return 1.0f;           /* perspective-divided: 3D */
            if (b->vertices[i].x < lo) lo = b->vertices[i].x;
            if (b->vertices[i].x > hi) hi = b->vertices[i].x;
            if (b->vertices[i].y < ylo) ylo = b->vertices[i].y;
            if (b->vertices[i].y > yhi) yhi = b->vertices[i].y;
        }
        textured = b->texture != NULL;
        rt_src = textured && ws_samples_rt(b->texture);
        tex = textured ? b->texture->offset : 0u;
    }
    if (s_ws_trace_flip && g.flips == s_ws_trace_flip)
        fprintf(stderr, "[WS] 2D x %.1f..%.1f y %.1f..%.1f textured %d rt %d\n", lo, hi, ylo, yhi, textured, rt_src);
    if (lo <= 1.0f && hi >= (float)r->w - 1.0f && (!textured || rt_src)) return 1.0f;   /* full-screen effect */
    if (textured && lo <= hi && (hi <= 0.0f || lo >= (float)r->w)) {   /* parked outside the 4:3 picture (the tutorial's
                                                       button pictures at x -360): kept off the wide screen too */
        *off = lo >= (float)r->w ? 4.0f : -4.0f;
        return sq;
    }
    if (lo <= hi && ylo <= yhi) *off = ws_hud_offset(lo, ylo, hi, yhi, (float)r->w, (float)r->h, sq, tex);
    return sq;
}

/* The material tag of a texture already in the cache (0: unknown or not ice). */
static int tex_fe(const Nv2aTexture *t)
{
    int i;
    if (!t) return 0;
    for (i = 0; i < s_ntex; i++)
        if (s_tex[i].off == t->offset && s_tex[i].color == t->color && s_tex[i].w == t->width
            && s_tex[i].h == t->height && s_tex[i].pitch == t->pitch) return s_tex[i].fe;
    return 0;
}

static int tex_kit(const Nv2aTexture *t)
{
    int i;
    if (!t || !s_pack_kit) return 0;
    for (i = 0; i < s_ntex; i++)
        if (s_tex[i].off == t->offset && s_tex[i].color == t->color && s_tex[i].w == t->width
            && s_tex[i].h == t->height && s_tex[i].pitch == t->pitch) return s_tex[i].kit;
    return 0;
}

/* the frame layer (see s_pack_kit) */
static int s_kit_draw;                       /* the draw being made is a frame tile (2: a strip of band) */
static RenderTarget *s_kit_rt;               /* whose picture the layer holds tiles for; NULL: it is empty */
static uint32_t s_kit_va;
static ID3D11Texture2D *s_kit_tex, *s_kit_done;   /* the layer; what of it is in the picture already */
static ID3D11RenderTargetView *s_kit_rtv, *s_kit_drtv;
static ID3D11ShaderResourceView *s_kit_srv, *s_kit_dsrv;
static ID3D11ShaderResourceView *s_kit_black;   /* the colour this polygon_black draw takes; NULL: its own */
static UINT s_kit_w, s_kit_h;
static ID3D11BlendState *s_kit_max, *s_kit_over;
static ID3D11VertexShader *s_kit_vs;
static ID3D11PixelShader *s_kit_ps;
static int s_kit_fail;
/* The strips of a frame, where they went on the screen. The game draws a strip late, over lines it has to
 * hide, with words or logos drawn in between: those lines would be in the picture already. A menu draws the
 * same pieces every frame, so the last frame's strips say which lines never to lay down. */
#define KIT_STRIPS 64
typedef struct { int group, nth; float x0, x1, y0, y1; } KitStrip;   /* 0..1 of the picture */
static KitStrip s_kit_strip[2][KIT_STRIPS];
static int s_kit_nstrip[2], s_kit_cur, s_kit_group, s_kit_nth;
static float s_kit_box[4];                   /* the strip being drawn: x, x, y, y in the game's units */
static ID3D11PixelShader *s_kit_ps1;
static void kit_frame(void)                  /* a new frame */
{
    s_kit_cur ^= 1; s_kit_nstrip[s_kit_cur] = 0; s_kit_group = 0; s_kit_nth = 0; s_kit_fresh = 1;
}
static void kit_strip(const RenderTarget *r, float sq, float off)
{
    KitStrip *k;
    if (s_kit_nstrip[s_kit_cur] < KIT_STRIPS) {
        k = &s_kit_strip[s_kit_cur][s_kit_nstrip[s_kit_cur]++];
        if (sq == 0.0f) sq = 1.0f;
        k->group = s_kit_group; k->nth = s_kit_nth;
        k->x0 = ((s_kit_box[0] / (float)r->w * 2.0f - 1.0f) * sq + off + 1.0f) * 0.5f;
        k->x1 = ((s_kit_box[1] / (float)r->w * 2.0f - 1.0f) * sq + off + 1.0f) * 0.5f;
        k->y0 = s_kit_box[2] / (float)r->h; k->y1 = s_kit_box[3] / (float)r->h;
    }
    s_kit_nth++;
}
static int kit_begin(RenderTarget *r)        /* the layer, at this target's size; 0: the tile is drawn as ever */
{
    D3D11_TEXTURE2D_DESC td;
    static const float zero[4] = { 0, 0, 0, 0 };
    if (s_kit_fail || !(r->ms ? r->mtex : r->tex)) return 0;
    if (!s_kit_vs) {
        static const char src[] =
            "Texture2D t0 : register(t0); Texture2D t1 : register(t1);\n"
            "float4 vs_kit(uint id : SV_VertexID) : SV_Position { return float4(float2((id << 1) & 2, id & 2) * float2(2, -2) + float2(-1, 1), 0, 1); }\n"
            "float4 ps_kit(float4 p : SV_Position) : SV_Target {\n"     /* what takes the picture from "done over it" to "layer over it" */
            "  float4 n = t0.Load(int3(p.xy, 0)), m = t1.Load(int3(p.xy, 0));\n"
            "  n.rgb = min(n.rgb, n.a); m.rgb = min(m.rgb, m.a);\n"        /* a tile fading in: its colour was not faded with it */
            "  if (n.a - m.a < 0.002 && all(n.rgb - m.rgb < 0.002)) discard;\n"
            "  float q = m.a > 0.998 ? 1 : (1 - n.a) / (1 - m.a);\n"
            "  return float4(saturate(n.rgb - m.rgb * q), 1 - q); }\n"
            "float4 ps_kit1(float4 p : SV_Position) : SV_Target { return t0.Load(int3(0, 0, 0)); }\n";
        D3D11_BLEND_DESC bl;
        ID3DBlob *b;
        s_kit_fail = 1;
        if (!(b = compile_hlsl_src(src, sizeof src - 1, "vs_kit", "vs_4_0"))) return 0;
        if (FAILED(ID3D11Device_CreateVertexShader(g.dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &s_kit_vs))) { ID3D10Blob_Release(b); return 0; }
        ID3D10Blob_Release(b);
        if (!(b = compile_hlsl_src(src, sizeof src - 1, "ps_kit", "ps_4_0"))) return 0;
        if (FAILED(ID3D11Device_CreatePixelShader(g.dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &s_kit_ps))) { ID3D10Blob_Release(b); return 0; }
        ID3D10Blob_Release(b);
        if (!(b = compile_hlsl_src(src, sizeof src - 1, "ps_kit1", "ps_4_0"))) return 0;
        if (FAILED(ID3D11Device_CreatePixelShader(g.dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &s_kit_ps1))) { ID3D10Blob_Release(b); return 0; }
        ID3D10Blob_Release(b);
        memset(&bl, 0, sizeof bl);
        bl.RenderTarget[0].BlendEnable = TRUE;
        bl.RenderTarget[0].SrcBlend = bl.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
        bl.RenderTarget[0].SrcBlendAlpha = bl.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
        bl.RenderTarget[0].BlendOp = bl.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_MAX;
        bl.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        if (FAILED(ID3D11Device_CreateBlendState(g.dev, &bl, &s_kit_max))) return 0;
        bl.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA; bl.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        bl.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO; bl.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        if (FAILED(ID3D11Device_CreateBlendState(g.dev, &bl, &s_kit_over))) return 0;
        s_kit_fail = 0;
    }
    ID3D11Texture2D_GetDesc(r->ms ? r->mtex : r->tex, &td);
    if (!s_kit_tex || td.Width != s_kit_w || td.Height != s_kit_h) {
        if (s_kit_srv) ID3D11ShaderResourceView_Release(s_kit_srv);
        if (s_kit_rtv) ID3D11RenderTargetView_Release(s_kit_rtv);
        if (s_kit_tex) ID3D11Texture2D_Release(s_kit_tex);
        if (s_kit_dsrv) ID3D11ShaderResourceView_Release(s_kit_dsrv);
        if (s_kit_drtv) ID3D11RenderTargetView_Release(s_kit_drtv);
        if (s_kit_done) ID3D11Texture2D_Release(s_kit_done);
        s_kit_srv = s_kit_dsrv = NULL; s_kit_rtv = s_kit_drtv = NULL; s_kit_tex = s_kit_done = NULL; s_kit_rt = NULL; s_kit_fresh = 1;
        td.MipLevels = 1; td.ArraySize = 1; td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1; td.SampleDesc.Quality = 0;
        td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE; td.CPUAccessFlags = 0; td.MiscFlags = 0;
        if (FAILED(ID3D11Device_CreateTexture2D(g.dev, &td, NULL, &s_kit_tex)) ||
            FAILED(ID3D11Device_CreateRenderTargetView(g.dev, (ID3D11Resource *)s_kit_tex, NULL, &s_kit_rtv)) ||
            FAILED(ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)s_kit_tex, NULL, &s_kit_srv)) ||
            FAILED(ID3D11Device_CreateTexture2D(g.dev, &td, NULL, &s_kit_done)) ||
            FAILED(ID3D11Device_CreateRenderTargetView(g.dev, (ID3D11Resource *)s_kit_done, NULL, &s_kit_drtv)) ||
            FAILED(ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)s_kit_done, NULL, &s_kit_dsrv))) { s_kit_fail = 1; return 0; }
        s_kit_w = td.Width; s_kit_h = td.Height;
    }
    if (s_kit_fresh || s_kit_va != r->va) {
        batch_flush();
        ID3D11DeviceContext_ClearRenderTargetView(g.ctx, s_kit_rtv, zero);
        ID3D11DeviceContext_ClearRenderTargetView(g.ctx, s_kit_drtv, zero);
        s_kit_fresh = 0; s_kit_group++; s_kit_nth = 0;
    }
    s_kit_rt = r; s_kit_va = r->va;
    return 1;
}
/* a polygon_black draw: 0 the screen's own black, 1 a strip between tiles, 2 a panel */
static int kit_black(const Nv2aBatch *b, const Nv2aBatchExt *x)
{
    float lo, hi, y0 = 1e30f, y1 = -1e30f;
    int gpu = x && x->gpu;
    uint32_t i;
    if (!ws_draw_x(b, x, gpu, &lo, &hi)) return 0;
    if (gpu) {
        const Nv2aGpuVs *gv = x->gpu;
        const float *k = (const float *)(gv->block + GVS_OFF_CONST);
        const uint32_t *ad = (const uint32_t *)(gv->block + GVS_OFF_ATTR), *ix = (const uint32_t *)(gv->block + GVS_OFF_IDX);
        uint32_t sz = ad[2] >> 8;
        for (i = 0; i < gv->nidx && i < 4096u; i++) {
            uint64_t a = (uint64_t)ad[0] + (uint64_t)ix[i] * ad[1];
            float p[4] = { 0, 0, 0, 1 }, sy;
            if (sz > 4u || a + sz * 4u > gv->block_bytes) break;
            memcpy(p, gv->block + a, sz * 4u);
            sy = (k[4] * p[0] + k[5] * p[1] + k[6] * p[2] + k[7] * p[3]) / k[15] + k[74 * 4 + 1];
            if (sy < y0) y0 = sy; if (sy > y1) y1 = sy;
        }
    } else for (i = 0; i < b->count; i++) {
        if (b->vertices[i].y < y0) y0 = b->vertices[i].y;
        if (b->vertices[i].y > y1) y1 = b->vertices[i].y;
    }
    s_kit_box[0] = lo; s_kit_box[1] = hi; s_kit_box[2] = y0; s_kit_box[3] = y1;
    if (hi - lo >= 600.0f && y1 - y0 >= 440.0f) return 0;
    return hi - lo <= 34.5f || y1 - y0 <= 34.5f ? 1 : 2;
}
static ID3D11ShaderResourceView *kit_colour(int q)   /* menu_band (its layer wants it premultiplied) / menu_panel, one pixel */
{
    static ID3D11ShaderResourceView *sv[2];
    uint32_t c = s_kit_col[q], a = c & 255, r = c >> 24, gn = c >> 16 & 255, b = c >> 8 & 255, px;
    D3D11_TEXTURE2D_DESC td;
    D3D11_SUBRESOURCE_DATA sd;
    ID3D11Texture2D *t;
    if (!c || sv[q]) return sv[q];
    if (!q) { r = r * a / 255; gn = gn * a / 255; b = b * a / 255; }
    px = a << 24 | r << 16 | gn << 8 | b;
    memset(&td, 0, sizeof td); memset(&sd, 0, sizeof sd);
    td.Width = td.Height = td.MipLevels = td.ArraySize = 1; td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    sd.pSysMem = &px; sd.SysMemPitch = 4;
    if (FAILED(ID3D11Device_CreateTexture2D(g.dev, &td, &sd, &t))) return NULL;
    if (FAILED(ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)t, NULL, &sv[q]))) sv[q] = NULL;
    ID3D11Texture2D_Release(t);
    return sv[q];
}
static void kit_hide(void)                   /* the strips still to come in this frame of the menu: into the layer now */
{
    const KitStrip *k = s_kit_strip[s_kit_cur ^ 1];
    ID3D11ShaderResourceView *sv = kit_colour(0), *nos = NULL;
    int i, n = s_kit_nstrip[s_kit_cur ^ 1], any = 0;
    if (!sv) return;
    for (i = 0; i < n; i++) {
        D3D11_VIEWPORT vp;
        if (k[i].group != s_kit_group || k[i].nth < s_kit_nth) continue;
        vp.TopLeftX = k[i].x0 * (float)s_kit_w; vp.Width = (k[i].x1 - k[i].x0) * (float)s_kit_w;
        vp.TopLeftY = k[i].y0 * (float)s_kit_h; vp.Height = (k[i].y1 - k[i].y0) * (float)s_kit_h;
        vp.MinDepth = 0.0f; vp.MaxDepth = 1.0f;
        if (vp.Width < 1.0f || vp.Height < 1.0f || vp.TopLeftX < -8000.0f || vp.TopLeftX > 16000.0f || vp.TopLeftY < -8000.0f || vp.TopLeftY > 16000.0f) continue;
        if (!any) {
            bind_targets(g.ctx, 1, &s_kit_rtv, NULL);
            bind_blend(g.ctx, NULL, NULL, 0xFFFFFFFFu);
            bind_ps(g.ctx, s_kit_ps1, NULL, 0);
            bind_pssrv(g.ctx, 0, 1, &sv);
            any = 1;
        }
        bind_viewports(g.ctx, 1, &vp);
        batch_draw_immediate(g.ctx, 3, 0);
    }
    if (any) bind_pssrv(g.ctx, 0, 1, &nos);
}
static void kit_flush(void)                  /* what is new in the layer over its picture */
{
    RenderTarget *r = s_kit_rt;
    D3D11_VIEWPORT vp;
    ID3D11RenderTargetView *rtv;
    ID3D11ShaderResourceView *nos[2] = { NULL, NULL }, *two[2];
    if (!r) return;
    s_kit_rt = NULL;
    rtv = r->ms ? r->mrtv : r->rtv;
    if (!rtv) return;
    bind_depth(g.ctx, NULL, 0);
    bind_raster(g.ctx, NULL);
    bind_layout(g.ctx, NULL);
    bind_topology(g.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    bind_vs(g.ctx, s_kit_vs, NULL, 0);
    kit_hide();
    bind_targets(g.ctx, 1, &rtv, NULL);
    bind_blend(g.ctx, s_kit_over, NULL, 0xFFFFFFFFu);
    vp.TopLeftX = 0.0f; vp.TopLeftY = 0.0f; vp.Width = (float)s_kit_w; vp.Height = (float)s_kit_h; vp.MinDepth = 0.0f; vp.MaxDepth = 1.0f;
    bind_viewports(g.ctx, 1, &vp);
    bind_ps(g.ctx, s_kit_ps, NULL, 0);
    two[0] = s_kit_srv; two[1] = s_kit_dsrv;
    bind_pssrv(g.ctx, 0, 2, two);
    batch_draw_immediate(g.ctx, 3, 0);
    bind_pssrv(g.ctx, 0, 2, nos);
    batch_copy(g.ctx, (ID3D11Resource *)s_kit_done, (ID3D11Resource *)s_kit_tex);
    r->dirty = 1;
}

static int tex_mat(const Nv2aTexture *t)
{
    int i;
    if (!t) return 0;
    for (i = 0; i < s_ntex; i++)
        if (s_tex[i].off == t->offset && s_tex[i].color == t->color && s_tex[i].w == t->width
            && s_tex[i].h == t->height && s_tex[i].pitch == t->pitch) return s_tex[i].mat;
    return 0;
}

/* ---------------------------------------------------------------- 3D post-processing (before the HUD)
 * Ambient occlusion, arena haze and bloom on the game's 3D picture. They run at the first 2D draw after
 * the 3D in a frame (or at the flip when nothing 2D followed), on the full-size target the 3D went to,
 * so the HUD, menus and text are never touched.
 *   AO:    view-space positions from the depth buffer and the game's projection (snapshotted while the
 *          3D is drawn: 0x359720, the copy the culling code reads). Computed at half resolution with a
 *          4x4 interleaved pattern, then a depth-aware 4x4 upsample/blur cancels the pattern. Player
 *          models mark stencil bit 0x80 as they are drawn and keep only part of it (s_ao_tune[2]).
 *   Haze:  a faint depth haze on the far boards, stands and rafters, in the same composite.
 *   Bloom: the brightest parts (goal light, arena lights, glare), bright-passed into a quarter-size
 *          image, blurred both ways and added back lightly.
 * RECOMP_SSAO_CTL=<file>: "<debug> <radius> <strength> <fade> [<players> [<haze> [<bloom>]]]",
 * re-read every second (debug 1 AO only, 2 depth bands, 3 normals). */
static const char k_hlsl_ao[] =
"Texture2DMS<float> zm : register(t0);\n"
"Texture2D<float> zs : register(t1);\n"
"Texture2D<float> at : register(t2);\n"
"Texture2DMS<uint2> sm : register(t3);\n"
"Texture2D<uint2> ss : register(t4);\n"
"Texture2D<float4> ct : register(t5);\n"
"Texture2D<float2> wmap : register(t6);\n"
"Texture2D<float2> cmask : register(t7);\n"
"Texture2D<float4> cells : register(t8);\n"
"SamplerState lin_s : register(s0);\n"
"cbuffer A : register(b0) { float4 proj; float4 scl; float4 prm; float4 dbg; float4 hz; float4 hc; float4 vr0; float4 vr1; float4 vr2; float4 vt; float4 sh; float4 sh2; float4 sk; float4 w0; float4 w1; float4 w2; float4 w3; float4 co[4]; float4 cy; };\n"
"float4 vs_ao(uint id : SV_VertexID) : SV_Position {\n"
"  float2 p = float2((id << 1) & 2, id & 2);\n"
"  return float4(p * float2(2, -2) + float2(-1, 1), 0, 1); }\n"
"float D(int2 p, bool ms) { p = clamp(p, int2(0, 0), int2(scl.zw) - 1); return ms ? zm.Load(p, 0) : zs.Load(int3(p, 0)); }\n"
"float lin(float d) { return abs(proj.z / (proj.y * d - proj.x)); }\n"
"float3 vp(int2 p, bool ms) {\n"
"  float z = lin(D(p, ms));\n"
"  float2 ndc = ((float2(p) + 0.5) / scl.zw) * float2(2, -2) + float2(-1, 1);\n"
"  return float3(ndc * scl.xy * z, z); }\n"
"float ao(float4 sp, bool ms) {\n"
"  int2 c = int2(sp.xy) * 2;\n"                                  /* half resolution: one sample per 2x2 */
"  float d0 = D(c, ms);\n"
"  if (d0 >= 1.0) return 1.0;\n"
"  float3 P = vp(c, ms);\n"
"  float3 dx1 = vp(c + int2(2, 0), ms) - P, dx2 = P - vp(c - int2(2, 0), ms);\n"
"  float3 dy1 = vp(c + int2(0, 2), ms) - P, dy2 = P - vp(c - int2(0, 2), ms);\n"
"  float3 dx = abs(dx1.z) < abs(dx2.z) ? dx1 : dx2, dy = abs(dy1.z) < abs(dy2.z) ? dy1 : dy2;\n"
"  float3 N = normalize(cross(dx, dy));\n"
"  if (dot(N, P) > 0.0) N = -N;\n"
"  float R = prm.x, R2 = R * R;\n"
"  float rpx = clamp(R * scl.w * 0.5 / (scl.y * P.z), 3.0, prm.w);\n"
"  uint2 q = uint2(sp.xy) & 3u; static const float bay[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };\n"
"  float noise = bay[q.y * 4 + q.x] / 16.0;\n"
"  float sum = 0.0;\n"
"  [unroll] for (int i = 0; i < 12; i++) {\n"
"    float t = (i + 0.5) / 12.0, a = (i + noise) * 2.39996323;\n"
"    int2 o = int2(float2(cos(a), sin(a)) * rpx * sqrt(t));\n"
"    float3 v = vp(c + o, ms) - P;\n"
"    float vv = dot(v, v), vn = dot(v, N);\n"
"    float f = saturate(1.0 - vv / R2);\n"
"    sum += f * max(vn - prm.z * P.z, 0.0) / (vv + 0.01 * R2);\n"
"  }\n"
"  float a0 = saturate(1.0 - prm.y * sum * R / 12.0);\n"
"  float fade = saturate(1.0 - P.z / dbg.y);\n"
"  return lerp(1.0, a0, fade); }\n"
"float4 dbgv(float4 sp, bool ms) { int2 c = int2(sp.xy); float z = lin(D(c, ms));\n"
"  if (dbg.x > 2.5) { float3 P = vp(c, ms); float3 N = normalize(cross(vp(c + int2(1, 0), ms) - P, vp(c + int2(0, 1), ms) - P)); return float4(N * 0.5 + 0.5, 1); }\n"
"  float b = frac(z / 10.0), q = frac(z / 100.0); return float4(b, q, D(c, ms) >= 1.0 ? 1.0 : 0.0, 1); }\n"
"float4 ps_ao_ms(float4 sp : SV_Position) : SV_Target { float a = ao(sp, true); return float4(a, a, a, 1); }\n"
"float4 ps_ao(float4 sp : SV_Position) : SV_Target { float a = ao(sp, false); return float4(a, a, a, 1); }\n"
"float4 ps_dbg_ms(float4 sp : SV_Position) : SV_Target { return dbgv(sp, true); }\n"
"float4 ps_dbg(float4 sp : SV_Position) : SV_Target { return dbgv(sp, false); }\n"
"uint stn(int2 p, bool ms) { return ms ? sm.Load(p, 0).g : ss.Load(int3(p, 0)).g; }\n"
"bool player(int2 p, bool ms) { return (stn(p, ms) & 0x80u) != 0u; }\n"
"float3 iceworld(int2 c, out float3 V) {\n"
"  float2 ndc = ((float2(c) + 0.5) / scl.zw) * float2(2, -2) + float2(-1, 1);\n"
"  float3 dv = normalize(float3(ndc.x * scl.x, -ndc.y * scl.y, 1.0));   // the projection flips y (m5 < 0)\n"
"  float3 dw = float3(dot(dv, vr0.xyz), dot(dv, vr1.xyz), dot(dv, vr2.xyz));\n"
"  float3 C = -float3(dot(vt.xyz, vr0.xyz), dot(vt.xyz, vr1.xyz), dot(vt.xyz, vr2.xyz));\n"
"  float t = dw.z < -1e-4 ? -C.z / dw.z : 0.0;\n"
"  V = -dw; return C + dw * t; }\n"
"float hash21(float2 p) { p = frac(p * float2(123.34, 456.21)); p += dot(p, p + 45.32); return frac(p.x * p.y); }\n"
/* how a groove along t catches the light banks: its walls turn the normal about t, so it shines
 * where the half vector is square to it (and not too flat) */
"float glint(float3 W, float3 V, float2 t) {\n"
"  float s = 0.0;\n"
"  [unroll] for (int i = -1; i <= 1; i++) [unroll] for (int j = -2; j <= 2; j++) {\n"
"    float3 L = normalize(float3(i * sh.z, j * sh.w, sh.y) - W);\n"
"    float3 H = normalize(L + V);\n"
"    float d = dot(H.xy, t);\n"
"    s += pow(saturate(1.0 - d * d), sh2.w) * smoothstep(0.5, 0.8, H.z); }\n"
"  return s; }\n"
"float vnoise(float2 p) {\n"
"  float2 i = floor(p), f = p - i; f = f * f * (3.0 - 2.0 * f);\n"
"  return lerp(lerp(hash21(i), hash21(i + float2(1, 0)), f.x), lerp(hash21(i + float2(0, 1)), hash21(i + float2(1, 1)), f.x), f.y); }\n"
/* Scratched ice: a web of skate marks in four sizes, from long cuts that cross metres of ice down to
 * a fine grain: straight, at every angle, of many widths and strengths (most are faint, a few stand
 * out), some with a soft haze of snow along them. Every mark has its own threshold and shows once
 * `level` (0..1: the base level + the wear of the spot + the period's age) passes it, so the web
 * thickens mark by mark. The marks add up softly. Returns the marks (x) and the snow haze (y);
 * tn: the direction of the strongest mark, for its glint. */
"float4 cellraw(float2 cc, int f) {\n"   /* one cell's dice (the table holds them; ps_cells fills it) */
"  if (f == 0) return float4(hash21(cc + 0.61), hash21(cc + 7.7), hash21(cc + 9.1), 0.35 + hash21(cc + 5.5) * 0.65);\n"
"  if (f == 1) { float ang = hash21(cc + 4.3) * 3.14159;\n"
"    return float4(sin(ang), cos(ang), (hash21(cc + 6.6) - 0.5) * 0.06, 0.4 + 1.4 * hash21(cc + 2.2) * hash21(cc + 2.9)); }\n"
"  float q = hash21(cc + 1.3); return float4(0.22 + 0.78 * q * q, hash21(cc + 8.4) > 0.7 ? 1.0 : 0.0, 0, 0); }\n"
/* the scratch table, built once: per layer (co[l]: first cell, cell count; cy[l]: first row) a row of
 * cells, three texels a cell: (threshold, centre, length), (direction, bend, width), (strength, snow) */
"float4 ps_cells(float4 sp : SV_Position) : SV_Target {\n"
"  int2 t = int2(sp.xy); int cx = t.x / 3;\n"
"  [unroll] for (int l = 0; l < 4; l++) {\n"
"    float ry = (float)t.y - cy[l];\n"
"    if (ry >= 0.0 && ry < co[l].w && (float)cx < co[l].z) return cellraw(co[l].xy + float2(cx, ry), t.x - cx * 3); }\n"
"  return float4(2, 0, 0, 0); }\n"
"float2 scratches(float2 w, float px, float level, out float2 tn) {\n"
"  float m = 0.0, hz2 = 0.0, best = 0.0; tn = float2(0, 1);\n"
"  [unroll] for (int l = 0; l < 4; l++) {\n"
"    float sc = sk.x * (l == 0 ? 3.1 : l == 1 ? 1.45 : l == 2 ? 0.66 : 0.29);\n"
"    float amp = l == 0 ? 1.0 : l == 1 ? 0.9 : l == 2 ? 0.6 : 0.3;\n"
"    float2 p = w / sc + l * 17.31, cell = floor(p);\n"
"    [unroll] for (int oy = -1; oy <= 1; oy++) [unroll] for (int ox = -1; ox <= 1; ox++) {\n"
"      float2 cc = cell + float2(ox, oy), ti = cc - co[l].xy;\n"
"      if (any(ti < 0.0) || any(ti >= co[l].zw)) continue;\n"          /* off the rink */
"      int3 tt = int3((int)ti.x * 3, (int)(cy[l] + ti.y), 0);\n"
"      float4 c0 = cells.Load(tt);\n"
"      float show = saturate((level - c0.x) * 6.0);\n"
"      if (show <= 0.0) continue;\n"
"      float2 dc = p - cc - c0.yz; float rr = c0.w + 0.05 + max(max(sk.y * 1.8, px), 0.09) / sc;\n"   /* out of its reach: it adds nothing */
"      if (dot(dc, dc) > rr * rr) continue;\n"
"      float4 c1 = cells.Load(tt + int3(1, 0, 0)), c2 = cells.Load(tt + int3(2, 0, 0));\n"
"      float2 dir = c1.xy, nrm = float2(dir.y, -dir.x);\n"
"      float2 ctr = cc + c0.yz;\n"
"      float len = c0.w;\n"
"      float kq = c1.z;\n"
"      float2 d = p - ctr; float du = dot(d, dir), u = clamp(du, -len, len), slope = 2.0 * kq * u;\n"
"      float dist = length(float2(du - u, (dot(d, nrm) - kq * u * u) / sqrt(1.0 + slope * slope))) * sc;\n"
"      float wd = sk.y * c1.w;\n"
"      float cov = saturate(wd / max(px, 1e-5));\n"
"      float ln2 = 1.0 - smoothstep(0.0, max(wd, px), dist);\n"
"      float q = c2.x;\n"          /* most are faint */
"      float e = show * q * amp * (1.0 - 0.6 * abs(u) / len);\n"             /* they thin out to their ends */
"      float a = ln2 * cov * e;\n"
"      if (c2.y > 0.5) hz2 = max(hz2, e * (1.0 - smoothstep(0.0, 0.05 + 0.04 * amp, dist)));\n"   /* snow along it */
"      if (a > best) { best = a; tn = normalize(dir + nrm * slope); }\n"
"      m = 1.0 - (1.0 - m) * (1.0 - a); }\n"
"  }\n"
"  return float2(m, hz2); }\n"
"float3 sheen(int2 c) {\n"
"  float3 V; float3 W = iceworld(c, V);\n"
"  float s = 0.0;\n"
"  [unroll] for (int i = -1; i <= 1; i++) [unroll] for (int j = -2; j <= 2; j++) {\n"
"    float3 L = normalize(float3(i * sh.z, j * sh.w, sh.y) - W);\n"
"    float3 H = normalize(L + V);\n"
"    s += pow(saturate(H.z), sh2.x); }\n"
"  float F = sh2.y + (1.0 - sh2.y) * pow(1.0 - saturate(V.z), 5.0);\n"
"  return float3(1.0, 1.0, 1.02) * (s * sh.x + F * sh2.z); }\n"
"float upblur(int2 c, float zc, bool ms) {\n"                  /* depth-aware 4x4 over the half-size AO */
"  int2 h = c >> 1, hs = int2(scl.zw) / 2 - 1; float s = 0.0, w = 0.0;\n"
"  [unroll] for (int y = -1; y < 3; y++) [unroll] for (int x = -1; x < 3; x++) {\n"
"    int2 p = clamp(h + int2(x, y), int2(0, 0), hs); float z = lin(D(p * 2, ms));\n"
"    float k = saturate(1.0 - abs(z - zc) / (0.03 * zc)) + 1e-4;\n"
"    s += at.Load(int3(p, 0)) * k; w += k; }\n"
"  return s / w; }\n"
/* the composite: picture * ao * (1 - haze) + haze colour * haze  (blend: src + dest * src.a) */
"float4 comp(float4 sp, bool ms) {\n"
"  int2 c = int2(sp.xy); float d = D(c, ms); float zc = lin(d);\n"
"  float a = dbg.w > 0.5 ? upblur(c, zc, ms) : 1.0;\n"
"  if (dbg.w > 0.5 && player(c, ms)) a = lerp(1.0, a, dbg.z);\n"
"  float f = (hz.z > 0.0 && d < 1.0) ? hz.z * smoothstep(hz.x, hz.y, zc) : 0.0;\n"
"  uint st = (sh.x > 0.0 || sk.z > 0.0 || w2.z > 0.0 || dbg.x > 3.5) ? stn(c, ms) : 0u;\n"
"  bool ice = (st & 0x40u) != 0u && (st & 0x80u) == 0u;\n"
"  if (dbg.x > 3.5) { float3 V; float3 W = iceworld(c, V); return ice ? float4(frac(W.x / 4.0), frac(W.y / 4.0), 0.5, 0.0) : float4(a, a, a, 0.0); }\n"
"  if (dbg.x > 0.5) return float4(a, a, a, 0.0);\n"
/* the ice: sheen (worn ice is a little less glossy); the marks have their own pass (mark) */
"  float3 add = float3(0, 0, 0);\n"
"  if (ice && sh.x > 0.0) {\n"
"    float3 Vw; float3 Wi = iceworld(c, Vw);\n"
"    float matte = w2.z > 0.0 ? 0.35 * wmap.SampleLevel(lin_s, (Wi.xy - w1.xy) * w1.zw, 0).r : 0.0;\n"
"    add = sheen(c) * a * (1.0 - matte); }\n"            /* debug 1: the AO alone (replace) */
"  return float4(hc.rgb * f + add * (1.0 - f), a * (1.0 - f)); }\n"
/* The marks in the ice (the web of scratches, snow, frost, wear): a second pass that takes what is
 * there towards a cool white (dest x (1 - s) + white x s), as cut ice and snow do: on the white of
 * the sheet a mark hardly shows, over the paint of a line or a logo it is plain, and the paint itself
 * turns a little milky and blotched, as under real ice. cover: how much of the spot is cut ice;
 * snow: the haze along some marks; gl: what the grooves catch of the lights. */
"#ifndef MV\n#define MV 0\n#endif\n"
"float4 mark(float4 sp, bool ms) {\n"
"  int2 c = int2(sp.xy);\n"
"  uint st = stn(c, ms);\n"
"  if ((st & 0x40u) == 0u || (st & 0x80u) != 0u) discard;\n"
"  if (MV & 8) return float4(0, 0, 0, 1);\n"
"  if (MV & 32) {\n"                                     /* test: the table against the hashes, red where they differ */
"    float3 V0; float3 W0 = iceworld(c, V0); float err = 0.0, off = 0.0, dif = 0.0;\n"
"    [unroll] for (int l = 0; l < 4; l++) {\n"
"      float sc = sk.x * (l == 0 ? 3.1 : l == 1 ? 1.45 : l == 2 ? 0.66 : 0.29);\n"
"      float2 cell = floor(W0.xy / sc + l * 17.31);\n"
"      [unroll] for (int oy = -1; oy <= 1; oy++) [unroll] for (int ox = -1; ox <= 1; ox++) {\n"
"        float2 cc = cell + float2(ox, oy), ti = cc - co[l].xy;\n"
"        if (any(ti < 0.0) || any(ti >= co[l].zw)) { off = 1.0; continue; }\n"
"        int3 tt = int3((int)ti.x * 3, (int)(cy[l] + ti.y), 0);\n"
"        float4 a = cells.Load(tt), b = cells.Load(tt + int3(1, 0, 0)), e = cells.Load(tt + int3(2, 0, 0));\n"
"        bool ok = a.x >= 0.0 && a.x <= 1.0 && all(a.yz >= 0.0) && all(a.yz <= 1.0) && a.w >= 0.349 && a.w <= 1.001\n"
"               && abs(length(b.xy) - 1.0) < 1e-3 && abs(b.z) <= 0.0301 && b.w >= 0.399 && b.w <= 1.801 && e.x >= 0.219 && e.x <= 1.001 && (e.y == 0.0 || e.y == 1.0);\n"
"        if (!ok) err = 1.0;\n"
"        if (abs(a.x - cellraw(cc, 0).x) > 1e-3) dif += 1.0 / 36.0; } }\n"
"    if (err > 0.0) return float4(1, 0, 0, 0);\n"
"    if (off > 0.0) return float4(0, 0, 1, 0);\n"
"    return float4(dif, 0.4, 0, 0.5); }\n"
"  float d = D(c, ms); float zc = lin(d);\n"
"  float f = (hz.z > 0.0 && d < 1.0) ? hz.z * smoothstep(hz.x, hz.y, zc) : 0.0;\n"
"  float3 Vw; float3 Wi = iceworld(c, Vw);\n"
"  float3 V2; float3 Wr = iceworld(c + int2(1, 0), V2), Wd = iceworld(c + int2(0, 1), V2);\n"
"  float px = max(length(Wr.xy - Wi.xy), length(Wd.xy - Wi.xy));\n"
"  float cover = 0.0, gl = 0.0, snow = 0.0;\n"
"  float2 wv = float2(0, 0);\n"
"  if (w2.z > 0.0) wv = wmap.SampleLevel(lin_s, (Wi.xy - w1.xy) * w1.zw, 0);\n"
"  float level = w3.z + w3.y * wv.r;\n"
"  [branch] if (sk.z > 0.0 && level > 0.0 && !(MV & 1)) {\n"
"    float2 tn; float2 sc = scratches(Wi.xy, px, level, tn);\n"
"    snow = sc.y * sk.z * 0.6;\n"
"    [branch] if (sc.x > 0.004) { cover = saturate(sc.x * sk.z * 2.6); gl = (MV & 2) ? 0.0 : sc.x * sk.w * glint(Wi, Vw, tn); } }\n"
"  if (w2.z > 0.0) {\n"
"    float2 cm = cmask.Load(int3(c, 0));\n"
"    cover = max(cover, cm.r * w0.x); gl = max(gl, cm.g * w0.y);\n"
"    cover = saturate(cover + wv.g * w3.x * (0.45 + 0.55 * vnoise(Wi.xy * 26.0))); }\n"
/* the sheet itself: frost, in clouds and in a grain, a little more of it where the ice is worn */
"  float mot = (MV & 4) ? 0.5 : 0.6 * vnoise(Wi.xy * 0.55) + 0.4 * vnoise(Wi.xy * 1.9 + 7.3);\n"
"  float gr = (MV & 4) ? 0.25 : vnoise(Wi.xy * 4.5 + 3.1) * vnoise(Wi.xy * 11.0);\n"
"  float hard = saturate((level - 0.45) / 0.8);   /* past a used sheet: the marks and the frost grow stronger too */\n"
"  float frost = sk.z * (0.12 + 0.20 * mot + 0.7 * gr * (0.4 + level) + 0.6 * hard * (0.3 + 1.5 * gr + 0.4 * mot)) + 0.10 * wv.r;\n"
"  float mk = saturate((cover + snow) * (1.0 + 1.4 * hard)) + min(gl, 0.6);\n"
"  float sa = saturate(frost + mk) * (1.0 - f);\n"
"  float3 wh = lerp(float3(0.84, 0.90, 0.98), float3(0.97, 0.99, 1.0), saturate(mk / max(frost + mk, 1e-4)));\n"
"  return float4(wh * sa, 1.0 - sa); }\n"
"float4 ps_mark_ms(float4 sp : SV_Position) : SV_Target { return mark(sp, true); }\n"
"float4 ps_mark(float4 sp : SV_Position) : SV_Target { return mark(sp, false); }\n"
"float4 ps_comp_ms(float4 sp : SV_Position) : SV_Target { return comp(sp, true); }\n"
"float4 ps_comp(float4 sp : SV_Position) : SV_Target { return comp(sp, false); }\n"
/* bloom: bright pass into a quarter-size image, 9-tap blur each way, added back */
"float4 ps_bright(float4 sp : SV_Position) : SV_Target {\n"
"  float2 uv = sp.xy * 4.0 / scl.zw, px = 1.0 / scl.zw;\n"
"  float3 c = 0.25 * (ct.SampleLevel(lin_s, uv + px * float2(-1, -1), 0).rgb + ct.SampleLevel(lin_s, uv + px * float2(1, -1), 0).rgb\n"
"                  + ct.SampleLevel(lin_s, uv + px * float2(-1, 1), 0).rgb + ct.SampleLevel(lin_s, uv + px * float2(1, 1), 0).rgb);\n"
"  float l = max(c.r, max(c.g, c.b));\n"
"  float k = saturate((l - hz.w) / max(1.0 - hz.w, 1e-3));\n"
"  return float4(c * k * k, 1); }\n"
"float4 blur9(float2 uv, float2 dir) {\n"
"  static const float w[5] = { 0.2270270, 0.1945946, 0.1216216, 0.0540541, 0.0162162 };\n"
"  float4 s = ct.SampleLevel(lin_s, uv, 0) * w[0];\n"
"  [unroll] for (int i = 1; i < 5; i++) s += (ct.SampleLevel(lin_s, uv + dir * i, 0) + ct.SampleLevel(lin_s, uv - dir * i, 0)) * w[i];\n"
"  return s; }\n"
"float4 ps_blur_h(float4 sp : SV_Position) : SV_Target { float2 q = scl.zw / 4.0; return blur9(sp.xy / q, float2(1.5 / q.x, 0)); }\n"
"float4 ps_blur_v(float4 sp : SV_Position) : SV_Target { float2 q = scl.zw / 4.0; return blur9(sp.xy / q, float2(0, 1.5 / q.y)); }\n"
"float4 ps_bloom(float4 sp : SV_Position) : SV_Target { return float4(ct.SampleLevel(lin_s, sp.xy / scl.zw, 0).rgb * hc.w, 0); }\n"
"float4 ps_down2(float4 sp : SV_Position) : SV_Target { return float4(ct.SampleLevel(lin_s, sp.xy * 2.0 / scl.zw, 0).rgb, 1); }\n"
"float4 ps_rblur_h(float4 sp : SV_Position) : SV_Target { float2 q = scl.zw / 2.0; return blur9(sp.xy / q, float2(prm.x / q.x, 0)); }\n"
"float4 ps_rblur_v(float4 sp : SV_Position) : SV_Target { float2 q = scl.zw / 2.0; return blur9(sp.xy / q, float2(0, prm.x / q.y)); }\n"
/* contact reflections: for each spot of the ice (half size), how high above the ice the point reflected
 * there is (world units, over prm.y): the mirrored scene keeps its depth, so the point lies that far behind
 * the ice along the view ray. The depth buffer's linear depth is a fixed fraction (prm.z) of the view
 * depth the camera gives (measured on the shadows, which lie on the ice). 0 at the skates, 1 = high up. */
"float rh(int2 c, bool ms) {\n"
"  float d = D(c, ms); if (d >= 1.0) return 1.0;\n"
"  float2 ndc = ((float2(c) + 0.5) / scl.zw) * float2(2, -2) + float2(-1, 1);\n"
"  float3 dv = float3(ndc.x * scl.x, -ndc.y * scl.y, 1.0);\n"
"  float dz = dot(dv, vr2.xyz), cz = -dot(vt.xyz, vr2.xyz);\n"
"  if (dz > -1e-5) return 1.0;\n"
"  float zi = -cz / dz, z = hz.z != 0.0 ? abs((hz.y - d * hz.w) / (d * hz.z - hz.x)) : lin(d) / prm.z;\n"
"  return saturate((z - zi) * -dz / prm.y); }\n"
"float4 rhgt(float4 sp, bool ms) { int2 c = int2(sp.xy) * 2;\n"
"  float h = min(rh(c, ms), rh(c + int2(1, 0), ms));\n"
"  return float4(h, h, h, 1); }\n"
"float4 ps_rhgt(float4 sp : SV_Position) : SV_Target { return rhgt(sp, false); }\n"
"float4 ps_rhgt_ms(float4 sp : SV_Position) : SV_Target { return rhgt(sp, true); }\n"
"float4 ps_copy(float4 sp : SV_Position) : SV_Target { return float4(ct.Load(int3(sp.xy, 0)).rgb, 1); }\n"
/* ice wear: the skate cuts are line segments on the ice (one instance each: its two ends as 0..1 of
 * the rink rectangle w1, the time it was made, strength and width). vs_wline lays each on the screen
 * as a strip at least a pixel wide; ps_wline writes its coverage (red) and coverage x glint (green)
 * into the cut mask, kept with a MAX blend, so crossing cuts do not pile up. vs_wbake / ps_wbake add
 * finished segments into the wear map (red: wear, green: snow), a small picture of the whole rink. */
"struct WV { float4 pos : SV_Position; float4 q : TEXCOORD0; float4 wd : TEXCOORD1; };\n"
"float3 campos() { return -float3(dot(vt.xyz, vr0.xyz), dot(vt.xyz, vr1.xyz), dot(vt.xyz, vr2.xyz)); }\n"
"float3 wpix(float2 W) {\n"                                     /* a point of the ice: its pixel, and its view depth */
"  float3 Dw = float3(W, 0.0) - campos();\n"
"  float3 V = vr0.xyz * Dw.x + vr1.xyz * Dw.y + vr2.xyz * Dw.z;\n"
"  float z = max(V.z, 1e-3);\n"
"  float2 ndc = float2(V.x / (z * scl.x), -V.y / (z * scl.y));\n"
"  return float3((ndc * float2(0.5, -0.5) + 0.5) * scl.zw, V.z); }\n"
"WV vs_wline(uint id : SV_VertexID, uint inst : SV_InstanceID, float4 seg : POSITION, float birth : TEXCOORD0, float4 par : TEXCOORD1) {\n"
"  WV o; o.pos = float4(2, 2, 0, 1); o.q = float4(0, 0, 0, 0); o.wd = float4(0, 0, 0, 1);\n"
"  float2 p0 = w1.xy + seg.xy / w1.zw, p1 = w1.xy + seg.zw / w1.zw;\n"
"  float2 dv = p1 - p0; float L = length(dv);\n"
"  if (birth <= 0.0 || L < 1e-5 || wpix(p0).z < 0.05 || wpix(p1).z < 0.05) return o;\n"
"  float2 dir = dv / L, nrm = float2(-dir.y, dir.x);\n"
"  float hw = 0.5 * w3.w * (0.6 + 0.8 * par.y);\n"
"  float side = (id & 1u) ? 1.0 : -1.0;\n"
"  float2 P = (id & 2u) ? p1 + dir * hw : p0 - dir * hw;\n"
"  float2 sa = wpix(P + nrm * hw).xy, sb = wpix(P - nrm * hw).xy;\n"
"  float2 d = sb - sa; float t = 0.5 * length(d);\n"
"  float2 e = t > 1e-4 ? d / (2.0 * t) : float2(0, 1);\n"
"  float gw = max(t, 0.5) + 0.75;\n"
"  float2 sp = 0.5 * (sa + sb) - side * e * gw;\n"
"  float age = max(w0.z - birth, 0.0);\n"
"  float fresh = saturate(1.0 - age / w0.w);\n"
"  float I = (w2.w + (1.0 - w2.w) * fresh * sqrt(fresh)) * (0.55 + 0.45 * par.x);\n"
"  if (w2.y >= w2.z) I *= saturate(fmod(float(inst) - w2.x + w2.z, w2.z) / (w2.z * 0.0625));\n"   /* a full ring: its oldest fade out */
"  if (I < 0.004) return o;\n"
"  o.pos = float4(sp / scl.zw * float2(2, -2) + float2(-1, 1), 0, 1);\n"
"  o.q = float4(side, gw, t, I); o.wd = float4(P + nrm * side * hw, dir);\n"
"  return o; }\n"
"float4 ps_wline(WV i) : SV_Target {\n"
"  float d = abs(i.q.x) * i.q.y;\n"
"  float a = saturate(max(i.q.z, 0.5) + 0.5 - d) * min(1.0, i.q.z * 2.0) * i.q.w;\n"
"  float3 W = float3(i.wd.xy, 0.0);\n"
"  float gv = glint(W, normalize(campos() - W), normalize(i.wd.zw));\n"
"  return float4(a, a * min(gv, 1.0), 0, 0); }\n"
"WV vs_wbake(uint id : SV_VertexID, float4 seg : POSITION, float birth : TEXCOORD0, float4 par : TEXCOORD1) {\n"
"  WV o;\n"
"  float2 p0 = w1.xy + seg.xy / w1.zw, p1 = w1.xy + seg.zw / w1.zw;\n"
"  float2 dv = p1 - p0; float L = length(dv);\n"
"  float2 dir = L > 1e-5 ? dv / L : float2(0, 1), nrm = float2(-dir.y, dir.x);\n"
"  float side = (id & 1u) ? 1.0 : -1.0;\n"
"  float2 P = ((id & 2u) ? p1 : p0) + nrm * side * 0.5 * par.z;\n"
"  float2 uv = (P - w1.xy) * w1.zw;\n"
"  o.pos = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0, 1);\n"
"  o.q = float4(side, 0, 0, 0); o.wd = float4(par.xy * 0.25, 0, 0);\n"
"  return o; }\n"
"float4 ps_wbake(WV i) : SV_Target {\n"
"  float f = saturate(1.0 - i.q.x * i.q.x); f *= f;\n"
"  return float4(i.wd.xy * f, 0, 0); }\n"
;

enum { AOPS_AO, AOPS_AO_MS, AOPS_DBG, AOPS_DBG_MS, AOPS_COMP, AOPS_COMP_MS, AOPS_BRIGHT, AOPS_BLUR_H, AOPS_BLUR_V, AOPS_BLOOM,
       AOPS_DOWN2, AOPS_RBLUR_H, AOPS_RBLUR_V, AOPS_RHGT, AOPS_RHGT_MS, AOPS_COPY, AOPS_WLINE, AOPS_WBAKE, AOPS_MARK, AOPS_MARK_MS, AOPS_CELLS, AOPS_N };
static const char *const k_aops_entry[AOPS_N] = { "ps_ao", "ps_ao_ms", "ps_dbg", "ps_dbg_ms", "ps_comp", "ps_comp_ms",
                                                  "ps_bright", "ps_blur_h", "ps_blur_v", "ps_bloom",
                                                  "ps_down2", "ps_rblur_h", "ps_rblur_v", "ps_rhgt", "ps_rhgt_ms", "ps_copy", "ps_wline", "ps_wbake", "ps_mark", "ps_mark_ms", "ps_cells" };
static ID3D11VertexShader *s_ao_vs;
static ID3D11PixelShader *s_ao_ps[AOPS_N];
typedef struct { ID3D11Texture2D *tex; ID3D11RenderTargetView *rtv; ID3D11ShaderResourceView *srv; UINT w, h; } PostTarget;
static PostTarget s_ao_half, s_bl_a, s_bl_b, s_rf_a, s_rf_b, s_rf_s, s_rf_h, s_rf_p, s_wr_mask, s_wr_map, s_mk_cells;   /* + the scratch table; + ice wear: the cut mask (full size) and the wear map (the rink) */   /* + soft reflections (half size) */    /* AO (half size, R8), bloom ping-pong (quarter size) */
static ID3D11Buffer *s_ao_cb;
enum { AOB_REPLACE, AOB_COMP, AOB_ADD, AOB_MUL, AOB_N };   /* MUL: dest x (1 + src) */
static ID3D11BlendState *s_ao_blend[AOB_N];
static ID3D11DepthStencilState *s_ao_ds;
static ID3D11RasterizerState *s_ao_rs;
static ID3D11SamplerState *s_ao_smp;
static int s_ao_fail;
static struct { ID3D11Texture2D *dtex; ID3D11ShaderResourceView *srv, *ssrv; } s_ao_srv[4];
static struct { ID3D11Texture2D *tex; ID3D11ShaderResourceView *srv; } s_ct_srv[4];   /* the picture, for bloom */
static uint32_t s_ao_flip = 0xFFFFFFFFu;
static int s_ao_seen, s_ao_done;
static RenderTarget *s_ao_rt;
static float s_ao_tune[12] = { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };   /* + sheen height, spacing x/y, shininess */   /* RECOMP_SSAO_CTL: strength, fade, players, haze, bloom */
/* the projection as it was while the 3D was drawn: the game rewrites its copy for later passes */
static float s_ao_m[16], s_ao_v[16];   /* projection and view (0x359760) */
static int s_ao_m_ok;
/* the view while the ice was drawn: the game reflects players with a mirrored camera (below the ice),
 * and that view shares the slot, so a snapshot from any 3D draw is sometimes the mirror */
static float s_ice_v[16];
typedef struct { uint32_t off; uint16_t w, h; uint8_t fmt, mat; uint16_t n; } DrawTex;
static DrawTex s_dt[2][48];          /* this frame's and the last frame's 3D textures (by flip parity), for the blink log */
static int s_dt_n[2];
static uint32_t s_dt_flip[2];
static int s_ice_v_ok;
static float s_ice_p[3]; static int s_ice_p_ok;   /* from the ice draw: 1 / P00, 1 / |P11|, the eye's distance behind the view's origin */
static uint32_t s_mk_flip;   /* the last frame the ice marks were drawn in */
static int s_mk_log;
static uint32_t s_ice_v_flip, s_mk_late, s_mk_dflip, s_mk_dbits, s_mk_dn; static float s_mk_dcz;   /* the last frame the ice gave its view; the last one whose ice came after the post pass */
static int s_wr_lost;   /* the wear map was freed with the targets: it starts empty again */

static int post3d_on(void) { return s_ssao || s_bloom || s_haze || s_sheen || s_scratches || s_wear; }

static void post_target_free(PostTarget *t)
{
    if (t->srv) ID3D11ShaderResourceView_Release(t->srv);
    if (t->rtv) ID3D11RenderTargetView_Release(t->rtv);
    if (t->tex) ID3D11Texture2D_Release(t->tex);
    memset(t, 0, sizeof *t);
}

static int post_target(PostTarget *t, UINT w, UINT h, DXGI_FORMAT fmt)
{
    D3D11_TEXTURE2D_DESC td;
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (t->tex && t->w == w && t->h == h) return 1;
    post_target_free(t);
    memset(&td, 0, sizeof td);
    td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1; td.Format = fmt;
    td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(ID3D11Device_CreateTexture2D(g.dev, &td, NULL, &t->tex)) ||
        FAILED(ID3D11Device_CreateRenderTargetView(g.dev, (ID3D11Resource *)t->tex, NULL, &t->rtv)) ||
        FAILED(ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)t->tex, NULL, &t->srv))) {
        post_target_free(t);
        return 0;
    }
    t->w = w; t->h = h;
    return 1;
}

static void ssao_reset(void)
{
    int i;
    for (i = 0; i < 4; i++) {
        if (s_ao_srv[i].srv) ID3D11ShaderResourceView_Release(s_ao_srv[i].srv);
        if (s_ao_srv[i].ssrv) ID3D11ShaderResourceView_Release(s_ao_srv[i].ssrv);
        if (s_ao_srv[i].dtex) ID3D11Texture2D_Release(s_ao_srv[i].dtex);
        if (s_ct_srv[i].srv) ID3D11ShaderResourceView_Release(s_ct_srv[i].srv);
        if (s_ct_srv[i].tex) ID3D11Texture2D_Release(s_ct_srv[i].tex);
    }
    memset(s_ao_srv, 0, sizeof s_ao_srv);
    memset(s_ct_srv, 0, sizeof s_ct_srv);
    s_ao_rt = NULL; s_ao_seen = 0;
    post_target_free(&s_ao_half); post_target_free(&s_bl_a); post_target_free(&s_bl_b);
    post_target_free(&s_rf_a); post_target_free(&s_rf_b); post_target_free(&s_rf_s); post_target_free(&s_rf_h); post_target_free(&s_rf_p); post_target_free(&s_wr_mask); post_target_free(&s_wr_map); post_target_free(&s_mk_cells);
    s_wr_lost = 1;
}

static ID3D11ShaderResourceView *ssao_depth_srv(RenderTarget *r, ID3D11ShaderResourceView **stencil)
{
    int i, k = -1;
    D3D11_SHADER_RESOURCE_VIEW_DESC sd;
    for (i = 0; i < 4; i++) if (s_ao_srv[i].dtex == r->dtex) { *stencil = s_ao_srv[i].ssrv; return s_ao_srv[i].srv; }
    for (i = 0; i < 4; i++) if (!s_ao_srv[i].dtex) { k = i; break; }
    if (k < 0) {                                   /* full: the oldest goes */
        if (s_ao_srv[0].srv) ID3D11ShaderResourceView_Release(s_ao_srv[0].srv);
        if (s_ao_srv[0].ssrv) ID3D11ShaderResourceView_Release(s_ao_srv[0].ssrv);
        if (s_ao_srv[0].dtex) ID3D11Texture2D_Release(s_ao_srv[0].dtex);
        memmove(&s_ao_srv[0], &s_ao_srv[1], sizeof s_ao_srv[0] * 3);
        k = 3; memset(&s_ao_srv[3], 0, sizeof s_ao_srv[3]);
    }
    memset(&sd, 0, sizeof sd);
    sd.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
    sd.ViewDimension = r->ms ? D3D11_SRV_DIMENSION_TEXTURE2DMS : D3D11_SRV_DIMENSION_TEXTURE2D;
    sd.Texture2D.MipLevels = 1;
    if (FAILED(ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)r->dtex, &sd, &s_ao_srv[k].srv))) {
        s_ao_srv[k].srv = NULL;
        return NULL;
    }
    sd.Format = DXGI_FORMAT_X24_TYPELESS_G8_UINT;
    if (FAILED(ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)r->dtex, &sd, &s_ao_srv[k].ssrv)))
        s_ao_srv[k].ssrv = NULL;                   /* without it, players get AO like the rest */
    s_ao_srv[k].dtex = r->dtex;
    ID3D11Texture2D_AddRef(r->dtex);
    *stencil = s_ao_srv[k].ssrv;
    return s_ao_srv[k].srv;
}

/* the single-sample picture of r, readable (bloom): r->tex, resolved from the multisampled surface first */
static ID3D11ShaderResourceView *post_color_srv(RenderTarget *r)
{
    int i, k = -1;
    D3D11_TEXTURE2D_DESC td;
    D3D11_SHADER_RESOURCE_VIEW_DESC sd;
    if (!r->tex) return NULL;
    ID3D11Texture2D_GetDesc(r->tex, &td);
    if (!(td.BindFlags & D3D11_BIND_SHADER_RESOURCE)) return NULL;
    {
        DXGI_FORMAT f = td.Format == DXGI_FORMAT_B8G8R8A8_TYPELESS ? DXGI_FORMAT_B8G8R8A8_UNORM
                      : td.Format == DXGI_FORMAT_R8G8B8A8_TYPELESS ? DXGI_FORMAT_R8G8B8A8_UNORM : td.Format;
        if (r->ms && r->mtex) ID3D11DeviceContext_ResolveSubresource(g.ctx, (ID3D11Resource *)r->tex, 0, (ID3D11Resource *)r->mtex, 0, f);
    }
    for (i = 0; i < 4; i++) if (s_ct_srv[i].tex == r->tex) return s_ct_srv[i].srv;
    for (i = 0; i < 4; i++) if (!s_ct_srv[i].tex) { k = i; break; }
    if (k < 0) {
        if (s_ct_srv[0].srv) ID3D11ShaderResourceView_Release(s_ct_srv[0].srv);
        if (s_ct_srv[0].tex) ID3D11Texture2D_Release(s_ct_srv[0].tex);
        memmove(&s_ct_srv[0], &s_ct_srv[1], sizeof s_ct_srv[0] * 3);
        k = 3; memset(&s_ct_srv[3], 0, sizeof s_ct_srv[3]);
    }
    memset(&sd, 0, sizeof sd);
    sd.Format = td.Format == DXGI_FORMAT_B8G8R8A8_TYPELESS ? DXGI_FORMAT_B8G8R8A8_UNORM
              : td.Format == DXGI_FORMAT_R8G8B8A8_TYPELESS ? DXGI_FORMAT_R8G8B8A8_UNORM : td.Format;
    sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    sd.Texture2D.MipLevels = 1;
    if (FAILED(ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)r->tex, &sd, &s_ct_srv[k].srv))) {
        s_ct_srv[k].srv = NULL;
        return NULL;
    }
    s_ct_srv[k].tex = r->tex;
    ID3D11Texture2D_AddRef(r->tex);
    return s_ct_srv[k].srv;
}

static int ssao_setup(void)
{
    D3D11_BUFFER_DESC bd;
    D3D11_BLEND_DESC bl;
    D3D11_DEPTH_STENCIL_DESC dd;
    D3D11_RASTERIZER_DESC rd;
    D3D11_SAMPLER_DESC sm;
    ID3DBlob *b;
    int k;
    static char *mvsrc;
    const char *aosrc = k_hlsl_ao;
    size_t aolen = sizeof k_hlsl_ao - 1;
    if (s_ao_fail) return 0;
    if (s_ao_vs) return 1;
    if (getenv("RECOMP_MARK_VARIANT") && (mvsrc = (char *)malloc(aolen + 32)) != NULL) {   /* test only: parts of the marks pass left out */
        int n = snprintf(mvsrc, 32, "#define MV %d\n", atoi(getenv("RECOMP_MARK_VARIANT")));
        memcpy(mvsrc + n, k_hlsl_ao, aolen + 1); aosrc = mvsrc; aolen += (size_t)n;
        fprintf(stderr, "[POST3D] marks pass variant %s\n", getenv("RECOMP_MARK_VARIANT"));
    }
    b = compile_hlsl_src(aosrc, aolen, "vs_ao", "vs_4_1");
    if (!b || FAILED(shader_create_vs(b, &s_ao_vs))) s_ao_fail = 1;
    if (b) ID3D10Blob_Release(b);
    for (k = 0; k < AOPS_N && !s_ao_fail; k++) {
        b = compile_hlsl_src(aosrc, aolen, k_aops_entry[k], "ps_4_1");
        if (!b || FAILED(shader_create_ps(b, &s_ao_ps[k]))) s_ao_fail = 1;
        if (b) ID3D10Blob_Release(b);
    }
    memset(&bd, 0, sizeof bd);
    bd.ByteWidth = 352; bd.Usage = D3D11_USAGE_DYNAMIC; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    memset(&dd, 0, sizeof dd);                     /* no depth test or write */
    memset(&rd, 0, sizeof rd);
    rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE; rd.DepthClipEnable = TRUE;
    memset(&sm, 0, sizeof sm);
    sm.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sm.AddressU = sm.AddressV = sm.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sm.MaxLOD = D3D11_FLOAT32_MAX;
    if (!s_ao_fail && (FAILED(ID3D11Device_CreateBuffer(g.dev, &bd, NULL, &s_ao_cb)) ||
        FAILED(ID3D11Device_CreateDepthStencilState(g.dev, &dd, &s_ao_ds)) ||
        FAILED(ID3D11Device_CreateRasterizerState(g.dev, &rd, &s_ao_rs)) ||
        FAILED(ID3D11Device_CreateSamplerState(g.dev, &sm, &s_ao_smp))))
        s_ao_fail = 1;
    for (k = 0; k < AOB_N && !s_ao_fail; k++) {
        D3D11_RENDER_TARGET_BLEND_DESC *t = &bl.RenderTarget[0];
        memset(&bl, 0, sizeof bl);
        t->BlendEnable = k != AOB_REPLACE;
        t->SrcBlend = k == AOB_MUL ? D3D11_BLEND_DEST_COLOR : D3D11_BLEND_ONE;
        t->DestBlend = k == AOB_COMP ? D3D11_BLEND_SRC_ALPHA : D3D11_BLEND_ONE;   /* comp: src + dest * src.a */
        t->BlendOp = D3D11_BLEND_OP_ADD;
        t->SrcBlendAlpha = D3D11_BLEND_ZERO; t->DestBlendAlpha = D3D11_BLEND_ONE; t->BlendOpAlpha = D3D11_BLEND_OP_ADD;
        t->RenderTargetWriteMask = k == AOB_REPLACE ? D3D11_COLOR_WRITE_ENABLE_ALL
                                 : D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
        if (FAILED(ID3D11Device_CreateBlendState(g.dev, &bl, &s_ao_blend[k]))) s_ao_fail = 1;
    }
    if (s_ao_fail) { logf_("3D post-processing: shader setup failed, disabled\n"); fprintf(stderr, "[POST3D] setup failed\n"); }
    return !s_ao_fail;
}

static void post_pass(ID3D11RenderTargetView *rtv, UINT w, UINT h, int ps, int blend)
{
    D3D11_VIEWPORT vp;
    vp.TopLeftX = 0; vp.TopLeftY = 0; vp.Width = (float)w; vp.Height = (float)h; vp.MinDepth = 0; vp.MaxDepth = 1;
    ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 1, &rtv, NULL);
    ID3D11DeviceContext_RSSetViewports(g.ctx, 1, &vp);
    ID3D11DeviceContext_OMSetBlendState(g.ctx, s_ao_blend[blend], NULL, 0xFFFFFFFFu);
    ID3D11DeviceContext_PSSetShader(g.ctx, s_ao_ps[ps], NULL, 0);
    ID3D11DeviceContext_Draw(g.ctx, 3, 0);
}

/* Ice wear (2026-12-11). The skates cut the ice where they really go: each skate draw gives the
 * player's bone palette and placement, so the two ends of each blade are known in the rink's own
 * coordinates every frame, on screen or off (wear_skate_draw). A blade on the ice that moves leaves a
 * stroke, kept as line segments in a ring (WEAR_CAP of them, 16 bytes each: about a period's worth)
 * and drawn every frame as thin strips straight onto the screen (the cut mask), so a cut is crisp at
 * any zoom and follows the skate. A finished segment is also added to the wear map, a small picture
 * of the whole rink (256 x 512, two channels): its red is how worn a spot is, which brings in the
 * fine scratches of the composite one by one and dulls the gloss; its green is snow, from hard stops
 * (a blade moving sideways) and from the goalies in their creases (all part of [post] wear).
 * Both are emptied when a match loads, on the menus and at each intermission (hitz_wear_reset).
 * RECOMP_WEAR_TUNE="cut glint decay settled snow gain level width scratch scratch-glint tightness". */
#define WEAR_CAP 2048u
#define WEAR_BAKE 256
#define WEAR_X0 (-10.0f)                 /* the rink is about 17 x 35 units, centred, long in y */
#define WEAR_Y0 (-20.0f)
#define WEAR_W 20.0f
#define WEAR_H 40.0f
#define WEAR_MAP_W 256
#define WEAR_MAP_H 512
#define WEAR_TRACKS 24
typedef struct { uint16_t x0, y0, x1, y1; float birth; uint8_t par[4]; } WearSeg;
typedef struct { float root[2]; float f[2][2][3]; int goalie; } WearSkater;   /* f: [foot][blade end][xyz] */
typedef struct { int on, slot, live, str, wid; float a[2], p[2], d[2], last[2], len, maxl, gap, birth; } WearFoot;
typedef struct { float root[2]; uint32_t flip; int live, goalie; WearFoot foot[2]; } WearTrack;
static WearSeg *s_wr_seg, s_wr_bake[WEAR_BAKE];
static uint32_t s_wr_head, s_wr_count, s_wr_lo = 0xFFFFFFFFu, s_wr_hi, s_wr_rand = 12345u;
static int s_wr_nbake, s_wr_all, s_wr_map_clear = 1;
static float s_wr_t0;                        /* when the sheet was last fresh */
static WearSkater s_wr_cur[WEAR_TRACKS];
static int s_wr_ncur;
static uint32_t s_wr_cur_flip = 0xFFFFFFFFu;
static WearTrack s_wr_trk[WEAR_TRACKS];
static volatile LONG s_wr_reset = 1, s_wr_clock = 1;   /* the marks; the period clock */
static ID3D11Buffer *s_wr_vb, *s_wr_bvb;
static ID3D11InputLayout *s_wr_il;
static ID3D11VertexShader *s_wr_vs, *s_wr_bvs;
static ID3D11BlendState *s_wr_max;
static int s_wr_fail;
/* cut whiteness, cut glint, seconds a fresh cut takes to settle, settled level, snow, wear -> scratch
 * level, base scratch level (with wear on), cut width (world), scratch whiteness, scratch glint,
 * glint tightness (exponent) */
static float s_wr_tune[11] = { 0.35f, 0.35f, 4.0f, 0.0f, 0.55f, 0.55f, 0.18f, 0.028f, 0.22f, 0.30f, 900.0f };

void hitz_wear_reset(void) { InterlockedExchange(&s_wr_reset, 1); InterlockedExchange(&s_wr_clock, 1); }
/* the wear's clock: game time, not frames. The period's elapsed seconds (a float at 0x004921C8, found in bug-capture RAM:
 * 85.01 at 1:35 of a 3:00 period, frozen while paused, 0 on the menus) move it on, so the cuts settle and the scratches
 * age only while the game clock runs (they went on ageing on the pause menu, at stoppages and in replays) */
static float wear_now(void)
{
    static uint32_t flip = 0xFFFFFFFFu;
    static float last, play;
    if (g.flips != flip) {
        float v = *(volatile const float *)((uintptr_t)xbox_GetMemoryOffset() + 0x004921C8u), d = v - last;
        flip = g.flips;
        if (d > 0.0f && d < 0.5f) play += d;      /* a jump (a new period, a reset) or a stop adds nothing */
        last = v;
    }
    return 1.0f + play;
}
static void wear_tune_read(void)
{
    static int rd;
    const char *e;
    if (rd++ || !(e = getenv("RECOMP_WEAR_TUNE"))) return;
    {
        float v[11]; int i, n;
        for (i = 0; i < 11; i++) v[i] = -1;
        n = sscanf(e, "%f %f %f %f %f %f %f %f %f %f %f", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7], &v[8], &v[9], &v[10]);
        for (i = 0; i < n && i < 11; i++) if (v[i] >= 0) s_wr_tune[i] = v[i];
    }
}
static void wear_consts(float *t, int on, int scratch_on)
{
    float age;
    if (InterlockedExchange(&s_wr_clock, 0)) s_wr_t0 = wear_now();  /* fresh ice: the period starts */
    age = (wear_now() - s_wr_t0) / 150.0f;                         /* the texture peaks two and a half minutes in */
    t[0] = on ? s_wr_tune[0] : 0.0f; t[1] = on ? s_wr_tune[1] : 0.0f; t[2] = wear_now(); t[3] = s_wr_tune[2];
    t[4] = WEAR_X0; t[5] = WEAR_Y0; t[6] = 1.0f / WEAR_W; t[7] = 1.0f / WEAR_H;
    t[8] = (float)s_wr_head; t[9] = (float)s_wr_count; t[10] = on ? (float)WEAR_CAP : 0.0f; t[11] = s_wr_tune[3];
    t[12] = s_wr_tune[4]; t[13] = on ? s_wr_tune[5] : 0.0f;
    /* the texture's level (ICE SCRATCHES): a nearly fresh sheet that ages all over as the period goes;
     * with ICE WEAR it ages more where it is skated (the wear map, in the shader) */
    t[14] = scratch_on ? s_wr_tune[6] + 0.55f * (age < 0.0f ? 0.0f : age > 1.0f ? 1.0f : age) : 0.0f;
    t[15] = s_wr_tune[7];
}

static int wear_inv4(const double *m, double *o)
{
    double inv[16], det;
    int i;
    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
    det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    if (fabs(det) < 1e-12) return 0;
    for (i = 0; i < 16; i++) o[i] = inv[i] / det;
    return 1;
}

/* A skater's or a goalie's skates are being drawn (the first draw of his body: 1017 indices, the
 * goalie's 1023): his bone palette is constants 96..179 (bone byte b: rows 96 + b .. 98 + b, model to
 * a space with the ice at z = 0), and constants 187..190 take that space to the screen. Undone with
 * the game's own view and projection they give his placement in the rink: a turn about z, his size
 * and where he stands (the mirrored and shadow passes give something else and are left out). The
 * blades' ends are fixed points of the two foot bones (bytes 12 and 21), read once from the models
 * (the skater's in Player/player.pck, the goalie's in goalie.pck; one vertex is checked to tell that
 * the model is the one they were read from). */
static void wear_skate_draw(const Nv2aGpuVs *gv)
{
    static const float ENDS[2][2][2][3] = {
        { { { -0.403809071f, 0.409189224f, -0.0392988324f }, { -0.419560909f, 0.12451005f, -0.0297943354f } },
          { { 0.48443985f, 0.266451836f, -0.0339176059f }, { 0.438783169f, -0.0151344389f, -0.036190629f } } },
        { { { -0.200460672f, -0.221630335f, -0.0292888582f }, { -0.476781368f, -0.0773563385f, -0.027805686f } },
          { { -0.142907858f, 0.401081085f, -0.0510448217f }, { 0.106981277f, 0.214818239f, -0.0454138517f } } } };
    static const uint32_t SIG_NIDX[2] = { 1017u, 1023u }, SIG_V[2] = { 5u, 299u };
    static const int BYTE[2] = { 12, 21 };
    uint32_t ad[4];
    double vp[16], inv[16], M[16];
    WearSkater *sk;
    int kind, i, j, k, foot, end;
    if (!s_wear || !gv || !gv->block || gv->fixed_function || gv->block_bytes < GVS_OFF_IDX) return;
    kind = gv->nidx == SIG_NIDX[0] ? 0 : gv->nidx == SIG_NIDX[1] ? 1 : -1;
    if (kind < 0) return;
    memcpy(ad, gv->block + GVS_OFF_ATTR, sizeof ad);                /* attribute 0, the position: address, stride, type */
    if (ad[3] || (ad[2] & 0xFFu) != 2u || ad[1] < 12u) return;
    {
        uint32_t a = ad[0] + SIG_V[kind] * ad[1];
        float v[3];
        if (a > gv->block_bytes - 12u) return;
        memcpy(v, gv->block + a, sizeof v);
        for (i = 0; i < 3; i++) if (fabsf(v[i] - ENDS[kind][0][0][i]) > 1e-3f) return;
    }
    {
        volatile const float *gm = (volatile const float *)((uintptr_t)xbox_GetMemoryOffset() + 0x00359720u);
        float A[16];
        double P[16], V[16];
        memcpy(A, gv->block + 187 * 16, sizeof A);
        for (i = 0; i < 16; i++) { P[i] = gm[i]; V[i] = gm[16 + i]; }
        for (i = 0; i < 4; i++) for (j = 0; j < 4; j++) {
            double s = 0;
            for (k = 0; k < 4; k++) s += V[i * 4 + k] * P[k * 4 + j];
            vp[i * 4 + j] = s;
        }
        if (!wear_inv4(vp, inv)) return;
        for (i = 0; i < 4; i++) for (k = 0; k < 4; k++) {            /* his world matrix (row vectors): A^T x (V P)^-1 */
            double s = 0;
            for (j = 0; j < 4; j++) s += (double)A[j * 4 + i] * inv[j * 4 + k];
            M[i * 4 + k] = s;
        }
    }
    if (!(M[10] > 0.5) || fabs(M[8]) > 0.05 || fabs(M[9]) > 0.05 || fabs(M[14]) > 0.05 || fabs(M[15] - 1.0) > 0.05) return;
    if (fabs(M[12]) > 9.6 || fabs(M[13]) > 19.6) return;            /* the benches */
    if (s_wr_cur_flip != g.flips) { s_wr_cur_flip = g.flips; s_wr_ncur = 0; }
    for (i = 0; i < s_wr_ncur; i++)
        if (fabs(s_wr_cur[i].root[0] - M[12]) < 0.02 && fabs(s_wr_cur[i].root[1] - M[13]) < 0.02) return;   /* drawn twice */
    if (s_wr_ncur >= WEAR_TRACKS) return;
    sk = &s_wr_cur[s_wr_ncur++];
    sk->root[0] = (float)M[12]; sk->root[1] = (float)M[13]; sk->goalie = kind;
    for (foot = 0; foot < 2; foot++) for (end = 0; end < 2; end++) {
        const float *pm = ENDS[kind][foot][end];
        float R[12];
        double S[3];
        memcpy(R, gv->block + (96 + BYTE[foot]) * 16, sizeof R);
        for (i = 0; i < 3; i++) S[i] = (double)R[i * 4] * pm[0] + (double)R[i * 4 + 1] * pm[1] + (double)R[i * 4 + 2] * pm[2] + R[i * 4 + 3];
        for (k = 0; k < 3; k++) sk->f[foot][end][k] = (float)(S[0] * M[k] + S[1] * M[4 + k] + S[2] * M[8 + k] + M[12 + k]);
    }
}

static uint16_t wear_u16(float v, float lo, float span)
{
    float t = (v - lo) / span * 65535.0f + 0.5f;
    return (uint16_t)(t < 0.0f ? 0.0f : t > 65535.0f ? 65535.0f : t);
}
static void wear_seg_set(WearSeg *sg, const float *a, const float *b, float birth, int p0, int p1, int p2)
{
    sg->x0 = wear_u16(a[0], WEAR_X0, WEAR_W); sg->y0 = wear_u16(a[1], WEAR_Y0, WEAR_H);
    sg->x1 = wear_u16(b[0], WEAR_X0, WEAR_W); sg->y1 = wear_u16(b[1], WEAR_Y0, WEAR_H);
    sg->birth = birth;
    sg->par[0] = (uint8_t)clampi(p0, 0, 255); sg->par[1] = (uint8_t)clampi(p1, 0, 255); sg->par[2] = (uint8_t)clampi(p2, 0, 255); sg->par[3] = 0;
}
static uint32_t wear_rand(void) { s_wr_rand = s_wr_rand * 1664525u + 1013904223u; return s_wr_rand >> 16; }
/* a finished piece of a stroke wears the ice: wear and snow (0..0.25 each), over `width` world units */
static void wear_bake_add(const float *a, const float *b, float wear, float snow, float width)
{
    if (s_wr_nbake >= WEAR_BAKE) return;
    wear_seg_set(&s_wr_bake[s_wr_nbake++], a, b, 1.0f, (int)(wear * 4.0f * 255.0f + 0.5f), (int)(snow * 4.0f * 255.0f + 0.5f),
                 (int)(width * 255.0f + 0.5f));
}
static void wear_stroke_end(const WearTrack *t, WearFoot *ft)
{
    if (ft->live && ft->len > 0.03f) wear_bake_add(ft->a, ft->p, 0.012f, t->goalie ? 0.022f : 0.0f, 0.38f);
    ft->slot = -1; ft->live = 0;
}
/* One foot, one frame. A blade cuts along its own length: a cut is a straight stroke from where the
 * blade bit, between the blade's direction and the foot's, as long as the foot has gone that way. It ends sharply when
 * the skate turns away from it, when the foot leaves its line or after a stride's length, and the
 * next one starts a little further on: short straight cuts at the feet's angles, not the smooth path
 * of the foot. A blade going sideways, fast, is a stop: snow, no cut. */
static void wear_foot(const WearTrack *t, WearFoot *ft, float e[2][3], float now)
{
    float mid[2], z = 0.5f * (e[0][2] + e[1][2]), bd[2], bl, v[2], sp, side;
    int down;
    mid[0] = 0.5f * (e[0][0] + e[1][0]); mid[1] = 0.5f * (e[0][1] + e[1][1]);
    bd[0] = e[0][0] - e[1][0]; bd[1] = e[0][1] - e[1][1]; bl = sqrtf(bd[0] * bd[0] + bd[1] * bd[1]);
    down = z < 0.025f && fabsf(mid[0]) < 9.4f && fabsf(mid[1]) < 19.4f;
    if (!down) { if (ft->on) wear_stroke_end(t, ft); ft->on = 0; ft->live = 0; return; }
    if (!ft->on) { ft->on = 1; ft->slot = -1; ft->live = 0; ft->gap = 0.0f; ft->last[0] = mid[0]; ft->last[1] = mid[1]; return; }
    v[0] = mid[0] - ft->last[0]; v[1] = mid[1] - ft->last[1]; sp = sqrtf(v[0] * v[0] + v[1] * v[1]);
    if (sp > 0.6f || bl < 1e-4f) {                   /* a jump (a line change, a replay): the stroke ends there */
        wear_stroke_end(t, ft); ft->live = 0;
        ft->last[0] = mid[0]; ft->last[1] = mid[1];
        return;
    }
    side = sp > 1e-4f ? fabsf(bd[0] * v[1] - bd[1] * v[0]) / (bl * sp) : 0.0f;
    if (side > 0.78f && sp > 0.075f) {  /* a stop: this frame's sweep of snow */
        wear_stroke_end(t, ft); ft->live = 0;
        wear_bake_add(ft->last, mid, 0.01f, 0.16f, 0.36f);
    } else if (ft->live) {
        float r[2], along, dev, turn;
        r[0] = mid[0] - ft->a[0]; r[1] = mid[1] - ft->a[1];
        along = r[0] * ft->d[0] + r[1] * ft->d[1];
        dev = fabsf(r[0] * ft->d[1] - r[1] * ft->d[0]);
        turn = sp > 0.012f ? (v[0] * ft->d[0] + v[1] * ft->d[1]) / sp : 1.0f;   /* the foot's way against the stroke: cos */
        if (along > ft->len) {
            ft->len = along;
            ft->p[0] = ft->a[0] + ft->d[0] * along; ft->p[1] = ft->a[1] + ft->d[1] * along;
            if (ft->len > 0.03f && (s_wr_tune[0] > 0.0f || s_wr_tune[1] > 0.0f)) {   /* the cut itself is drawn only if asked */
                if (ft->slot < 0) {
                    ft->slot = (int)s_wr_head;
                    s_wr_head = (s_wr_head + 1u) % WEAR_CAP;
                    if (s_wr_count < WEAR_CAP) s_wr_count++;
                    ft->birth = now; ft->str = (int)(wear_rand() & 255u); ft->wid = (int)(wear_rand() & 255u);
                }
                wear_seg_set(&s_wr_seg[ft->slot], ft->a, ft->p, ft->birth, ft->str, ft->wid, 0);
                if (s_wr_lo == 0xFFFFFFFFu) s_wr_lo = s_wr_hi = (uint32_t)ft->slot;
                else {
                    if ((uint32_t)ft->slot < s_wr_lo) s_wr_lo = (uint32_t)ft->slot;
                    if ((uint32_t)ft->slot > s_wr_hi) s_wr_hi = (uint32_t)ft->slot;
                }
            }
        }
        if (dev > 0.14f || turn < 0.92f || ft->len > ft->maxl) {     /* the skate has turned or left its line */
            wear_stroke_end(t, ft); ft->live = 0;
            ft->gap = 0.08f + 0.45f * (float)(wear_rand() & 255u) / 255.0f;
        }
    } else {
        ft->gap -= sp;
        if (ft->gap <= 0.0f && sp > 0.012f) {                        /* moving: the blade bites here */
            float sg = (bd[0] * v[0] + bd[1] * v[1]) >= 0.0f ? 1.0f : -1.0f;
            float dx = sg * bd[0] / bl + 1.5f * v[0] / sp, dy = sg * bd[1] / bl + 1.5f * v[1] / sp, dl = sqrtf(dx * dx + dy * dy);
            if (dl < 1e-4f) { dx = v[0] / sp; dy = v[1] / sp; dl = 1.0f; }
            ft->d[0] = dx / dl; ft->d[1] = dy / dl;                  /* between the blade and the way it is going */
            ft->a[0] = ft->p[0] = mid[0]; ft->a[1] = ft->p[1] = mid[1];
            ft->len = 0.0f; ft->maxl = 0.7f + 1.8f * (float)(wear_rand() & 255u) / 255.0f;
            ft->slot = -1; ft->live = 1;
        }
    }
    ft->last[0] = mid[0]; ft->last[1] = mid[1];
}

/* once a frame: this frame's skaters are matched to the ones followed (by where they stand), and
 * each foot's stroke goes on */
static void wear_frame(void)
{
    float now = wear_now();
    int i, k, f, taken[WEAR_TRACKS];
    if (InterlockedExchange(&s_wr_reset, 0)) {
        memset(s_wr_trk, 0, sizeof s_wr_trk);
        s_wr_head = s_wr_count = 0; s_wr_nbake = 0; s_wr_lo = 0xFFFFFFFFu; s_wr_map_clear = 1;
    }
    if (s_wr_cur_flip != g.flips) s_wr_ncur = 0;
    memset(taken, 0, sizeof taken);
    for (k = 0; k < WEAR_TRACKS; k++) {
        WearTrack *q = &s_wr_trk[k];
        if (q->live && g.flips - q->flip > 3u) {     /* not drawn for a while: his strokes end */
            for (f = 0; f < 2; f++) if (q->foot[f].on) wear_stroke_end(q, &q->foot[f]);
            q->live = 0;
        }
    }
    for (i = 0; i < s_wr_ncur; i++) {
        WearSkater *sk = &s_wr_cur[i];
        float best = 0.7f * 0.7f;
        int tk = -1, free_k = -1;
        for (k = 0; k < WEAR_TRACKS; k++) {
            WearTrack *q = &s_wr_trk[k];
            float dx, dy;
            if (!q->live) { if (free_k < 0) free_k = k; continue; }
            if (taken[k]) continue;
            dx = q->root[0] - sk->root[0]; dy = q->root[1] - sk->root[1];
            if (dx * dx + dy * dy < best) { best = dx * dx + dy * dy; tk = k; }
        }
        if (tk < 0) {
            if (free_k < 0) continue;
            tk = free_k;
            memset(&s_wr_trk[tk], 0, sizeof s_wr_trk[tk]);
            s_wr_trk[tk].live = 1; s_wr_trk[tk].foot[0].slot = s_wr_trk[tk].foot[1].slot = -1;
        }
        taken[tk] = 1;
        s_wr_trk[tk].root[0] = sk->root[0]; s_wr_trk[tk].root[1] = sk->root[1];
        s_wr_trk[tk].flip = g.flips; s_wr_trk[tk].goalie = sk->goalie;
        for (f = 0; f < 2; f++) wear_foot(&s_wr_trk[tk], &s_wr_trk[tk].foot[f], sk->f[f], now);
    }
    s_wr_ncur = 0;
}

static int wear_setup(void)
{
    static const D3D11_INPUT_ELEMENT_DESC el[3] = {
        { "POSITION", 0, DXGI_FORMAT_R16G16B16A16_UNORM, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32_FLOAT, 0, 8, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
        { "TEXCOORD", 1, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12, D3D11_INPUT_PER_INSTANCE_DATA, 1 } };
    D3D11_BUFFER_DESC bd;
    D3D11_BLEND_DESC bl;
    ID3DBlob *b;
    if (s_wr_fail) return 0;
    if (s_wr_vs) return 1;
    if (!s_wr_seg && !(s_wr_seg = (WearSeg *)calloc(WEAR_CAP, sizeof *s_wr_seg))) { s_wr_fail = 1; return 0; }
    b = compile_hlsl_src(k_hlsl_ao, sizeof k_hlsl_ao - 1, "vs_wline", "vs_4_1");
    if (!b || FAILED(ID3D11Device_CreateVertexShader(g.dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &s_wr_vs)) ||
        FAILED(ID3D11Device_CreateInputLayout(g.dev, el, 3, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), &s_wr_il))) s_wr_fail = 1;
    if (b) ID3D10Blob_Release(b);
    b = compile_hlsl_src(k_hlsl_ao, sizeof k_hlsl_ao - 1, "vs_wbake", "vs_4_1");
    if (!b || FAILED(ID3D11Device_CreateVertexShader(g.dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &s_wr_bvs))) s_wr_fail = 1;
    if (b) ID3D10Blob_Release(b);
    memset(&bd, 0, sizeof bd);
    bd.ByteWidth = WEAR_CAP * sizeof(WearSeg); bd.Usage = D3D11_USAGE_DEFAULT; bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    if (!s_wr_fail && FAILED(ID3D11Device_CreateBuffer(g.dev, &bd, NULL, &s_wr_vb))) s_wr_fail = 1;
    bd.ByteWidth = WEAR_BAKE * sizeof(WearSeg);
    if (!s_wr_fail && FAILED(ID3D11Device_CreateBuffer(g.dev, &bd, NULL, &s_wr_bvb))) s_wr_fail = 1;
    memset(&bl, 0, sizeof bl);
    bl.RenderTarget[0].BlendEnable = TRUE;
    bl.RenderTarget[0].SrcBlend = bl.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
    bl.RenderTarget[0].SrcBlendAlpha = bl.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
    bl.RenderTarget[0].BlendOp = bl.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_MAX;
    bl.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (!s_wr_fail && FAILED(ID3D11Device_CreateBlendState(g.dev, &bl, &s_wr_max))) s_wr_fail = 1;
    if (s_wr_fail) fprintf(stderr, "[WEAR] setup failed: ice wear is off\n");
    else { s_wr_all = 1; fprintf(stderr, "[WEAR] ice wear ready (%u segments, %u KB; wear map %d x %d)\n", (unsigned)WEAR_CAP,
                                 (unsigned)(WEAR_CAP * sizeof(WearSeg) / 1024u), WEAR_MAP_W, WEAR_MAP_H); }
    return !s_wr_fail;
}

/* in the composite, with its constants uploaded and its state set: follow the skates, add the
 * finished segments to the wear map, draw every cut into the mask; leaves both bound (t6, t7) */
static void wear_passes(UINT w, UINT h)
{
    static const float zero[4] = { 0, 0, 0, 0 };
    ID3D11ShaderResourceView *none2[2] = { NULL, NULL }, *sv[2];
    UINT stride = sizeof(WearSeg), off = 0;
    D3D11_VIEWPORT vp;
    if (!wear_setup()) return;
    wear_frame();
    if (s_wr_lost) { s_wr_lost = 0; s_wr_all = 1; }                 /* a device or size change: the buffer's contents stay, the map restarts */
    if (!post_target(&s_wr_map, WEAR_MAP_W, WEAR_MAP_H, DXGI_FORMAT_R8G8_UNORM) || !post_target(&s_wr_mask, w, h, DXGI_FORMAT_R8G8_UNORM)) return;
    ID3D11DeviceContext_PSSetShaderResources(g.ctx, 6, 2, none2);
    {
        static ID3D11Texture2D *seen;
        if (seen != s_wr_map.tex || s_wr_map_clear) {            /* a new map, or a fresh sheet */
            seen = s_wr_map.tex; s_wr_map_clear = 0;
            ID3D11DeviceContext_ClearRenderTargetView(g.ctx, s_wr_map.rtv, zero);
        }
    }
    if (s_wr_all) {
        ID3D11DeviceContext_UpdateSubresource(g.ctx, (ID3D11Resource *)s_wr_vb, 0, NULL, s_wr_seg, 0, 0);
        s_wr_all = 0; s_wr_lo = 0xFFFFFFFFu;
    } else if (s_wr_lo != 0xFFFFFFFFu) {
        {
            D3D11_BOX box;
            box.left = s_wr_lo * (UINT)sizeof(WearSeg); box.right = (s_wr_hi + 1u) * (UINT)sizeof(WearSeg);
            box.top = 0; box.bottom = 1; box.front = 0; box.back = 1;
            ID3D11DeviceContext_UpdateSubresource(g.ctx, (ID3D11Resource *)s_wr_vb, 0, &box, s_wr_seg + s_wr_lo, 0, 0);
        }
        s_wr_lo = 0xFFFFFFFFu;
    }
    ID3D11DeviceContext_IASetInputLayout(g.ctx, s_wr_il);
    ID3D11DeviceContext_IASetPrimitiveTopology(g.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ID3D11DeviceContext_VSSetConstantBuffers(g.ctx, 0, 1, &s_ao_cb);
    vp.TopLeftX = 0; vp.TopLeftY = 0; vp.MinDepth = 0; vp.MaxDepth = 1;
    if (s_wr_nbake) {
        ID3D11DeviceContext_UpdateSubresource(g.ctx, (ID3D11Resource *)s_wr_bvb, 0, NULL, s_wr_bake, 0, 0);
        ID3D11DeviceContext_IASetVertexBuffers(g.ctx, 0, 1, &s_wr_bvb, &stride, &off);
        ID3D11DeviceContext_VSSetShader(g.ctx, s_wr_bvs, NULL, 0);
        vp.Width = (float)WEAR_MAP_W; vp.Height = (float)WEAR_MAP_H;
        ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 1, &s_wr_map.rtv, NULL);
        ID3D11DeviceContext_RSSetViewports(g.ctx, 1, &vp);
        ID3D11DeviceContext_OMSetBlendState(g.ctx, s_ao_blend[AOB_ADD], NULL, 0xFFFFFFFFu);
        ID3D11DeviceContext_PSSetShader(g.ctx, s_ao_ps[AOPS_WBAKE], NULL, 0);
        ID3D11DeviceContext_DrawInstanced(g.ctx, 4, (UINT)s_wr_nbake, 0, 0);
        s_wr_nbake = 0;
    }
    ID3D11DeviceContext_ClearRenderTargetView(g.ctx, s_wr_mask.rtv, zero);
    if (s_wr_count) {
        ID3D11DeviceContext_IASetVertexBuffers(g.ctx, 0, 1, &s_wr_vb, &stride, &off);
        ID3D11DeviceContext_VSSetShader(g.ctx, s_wr_vs, NULL, 0);
        vp.Width = (float)w; vp.Height = (float)h;
        ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 1, &s_wr_mask.rtv, NULL);
        ID3D11DeviceContext_RSSetViewports(g.ctx, 1, &vp);
        ID3D11DeviceContext_OMSetBlendState(g.ctx, s_wr_max, NULL, 0xFFFFFFFFu);
        ID3D11DeviceContext_PSSetShader(g.ctx, s_ao_ps[AOPS_WLINE], NULL, 0);
        ID3D11DeviceContext_DrawInstanced(g.ctx, 4, s_wr_count, 0, 0);
    }
    ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 0, NULL, NULL);
    ID3D11DeviceContext_IASetInputLayout(g.ctx, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(g.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(g.ctx, s_ao_vs, NULL, 0);
    sv[0] = s_wr_map.srv; sv[1] = s_wr_mask.srv;
    ID3D11DeviceContext_PSSetShaderResources(g.ctx, 6, 2, sv);
}

/* The scratch table (2026-12-11, for speed): every scratch's dice (threshold, centre, length, direction,
 * bend, width, strength, snow) used to be rolled from hashes in every pixel every frame, about ten
 * hashes and a sine for each of up to 36 cells; now they are rolled once into a small float texture
 * (one row of cells per layer over the rink and a margin, three texels a cell: about 0.4 MB) and the
 * marks pass loads them. The same dice, so the same ice. The layout is made here and passed in the
 * constants (k[68..87]: co[4] = first cell, cell count per layer; cy = each layer's first row). */
static float s_mk_cells_key[20];
static void mk_cells_layout(float *k, UINT *tw, UINT *th)
{
    static const float SC[4] = { 3.1f, 1.45f, 0.66f, 0.29f };
    const float RX = 9.6f, RY = 18.4f;              /* the rink's half sizes (8.96 x 17.6) and a margin */
    float y = 0.0f, mx = 0.0f;
    int l;
    for (l = 0; l < 4; l++) {
        float sc = k[48] * SC[l], off = (float)l * 17.31f;
        float ox = floorf(-RX / sc + off) - 1.0f, oy = floorf(-RY / sc + off) - 1.0f;
        float nx = floorf(RX / sc + off) + 2.0f - ox, ny = floorf(RY / sc + off) + 2.0f - oy;
        k[68 + l * 4] = ox; k[69 + l * 4] = oy; k[70 + l * 4] = nx; k[71 + l * 4] = ny;
        k[84 + l] = y;
        y += ny; if (nx > mx) mx = nx;
    }
    *tw = (UINT)(mx * 3.0f); *th = (UINT)y;
}
/* in the composite's state, constants uploaded: build the table if its layout changed; binds it (t8) */
static int mk_cells(const float *k, UINT tw, UINT th)
{
    ID3D11RenderTargetView *none = NULL;
    if (tw < 3 || th < 1 || tw > 4096 || th > 4096) return 0;
    if (!s_mk_cells.tex || memcmp(s_mk_cells_key, k + 68, sizeof s_mk_cells_key)) {
        if (!post_target(&s_mk_cells, tw, th, DXGI_FORMAT_R32G32B32A32_FLOAT)) return 0;
        post_pass(s_mk_cells.rtv, tw, th, AOPS_CELLS, AOB_REPLACE);
        ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 1, &none, NULL);
        memcpy(s_mk_cells_key, k + 68, sizeof s_mk_cells_key);
        fprintf(stderr, "[WEAR] scratch table: %u x %u (%u KB)\n", tw, th, tw * th * 16u / 1024u);
    }
    ID3D11DeviceContext_PSSetShaderResources(g.ctx, 8, 1, &s_mk_cells.srv);
    return 1;
}

static void ssao_run(RenderTarget *r)
{
    const float *m = s_ao_m;
    D3D11_MAPPED_SUBRESOURCE mp;
    ID3D11ShaderResourceView *srv, *ssrv = NULL, *none[6] = { NULL, NULL, NULL, NULL, NULL, NULL };
    ID3D11RenderTargetView *rtv = r->ms ? r->mrtv : r->rtv;
    UINT w = rt_phys_w(r->w, r->h), h = rt_phys_h(r->h);
    float k[88];
    UINT ctw = 0, cth = 0;
    int ms = r->ms ? 1 : 0, ao_on, haze_on, bloom_on, sheen_on, scratch_on, wear_on;
    static int dbg = -1, logged;
    static float radius = -1;
    if (!post3d_on() || !r || !r->dtex || !rtv || !ssao_setup() || !s_ao_m_ok) return;
    if (dbg < 0) {
        const char *e = getenv("RECOMP_SSAO_RADIUS");
        dbg = getenv("RECOMP_SSAO_DEBUG") ? atoi(getenv("RECOMP_SSAO_DEBUG")) : 0;
        radius = e ? (float)atof(e) : 0.09f;         /* in the units of the projection copy (calibrated in matches) */
    }
    {   /* RECOMP_SSAO_CTL: live tuning */
        static const char *ctl = (const char *)-1;
        if (ctl == (const char *)-1) ctl = getenv("RECOMP_SSAO_CTL");
        if (ctl && (g.flips % 60u) == 0) {
            FILE *f = fopen(ctl, "r");
            if (f) {
                int d, n, i; float v[13];
                for (i = 0; i < 13; i++) v[i] = -1;
                n = fscanf(f, "%d %f %f %f %f %f %f %f %f %f %f %f %f %f", &d, &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6],
                           &v[7], &v[8], &v[9], &v[10], &v[11], &v[12]);
                if (n >= 4) {
                    dbg = d; radius = v[0];
                    for (i = 0; i < 12; i++) s_ao_tune[i] = v[i + 1];
                }
                fclose(f);
            }
        }
    }
    if (!logged++) fprintf(stderr, "[POST3D] projection m0 %g m5 %g m10 %g m11 %g m14 %g\n", m[0], m[5], m[10], m[11], m[14]);
    if (getenv("RECOMP_SSAO_CTL") && (g.flips % 120u) == 0) {
        const float *v = s_ao_v;
        fprintf(stderr, "[POST3D] view %g %g %g %g | %g %g %g %g | %g %g %g %g | %g %g %g %g\n",
                v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10], v[11], v[12], v[13], v[14], v[15]);
    }
    srv = ssao_depth_srv(r, &ssrv);
    if (!srv) return;
    ao_on = s_ssao != 0; haze_on = s_haze != 0; bloom_on = s_bloom != 0 && dbg == 0; sheen_on = s_sheen != 0 && ssrv; scratch_on = s_scratches != 0 && ssrv;
    wear_on = s_wear != 0 && ssrv && s_ice_v_ok;
    k[0] = m[10]; k[1] = m[11]; k[2] = m[14]; k[3] = 0;
    k[4] = m[11] / m[0]; k[5] = m[11] / fabsf(m[5]); k[6] = (float)w; k[7] = (float)h;
    k[8] = radius; k[9] = s_ao_tune[0] > 0 ? s_ao_tune[0] : s_ssao == 2 ? 1.6f : 1.1f; k[10] = 0.002f; k[11] = (float)h * 0.06f;
    k[12] = (float)dbg; k[13] = s_ao_tune[1] > 0 ? s_ao_tune[1] : 30.0f;
    k[14] = s_ao_tune[2] >= 0 ? s_ao_tune[2] : 0.25f;   /* how much of it the players keep */
    k[15] = ao_on ? 1.0f : 0.0f;
    k[16] = 3.5f; k[17] = 9.0f;                           /* haze from the far boards out to the rafters */
    k[18] = haze_on ? (s_ao_tune[3] >= 0 ? s_ao_tune[3] : 0.20f) : 0.0f;
    k[19] = 0.90f;                                        /* bloom threshold: lights and glare, not the white ice */
    k[20] = 0.60f; k[21] = 0.62f; k[22] = 0.66f;          /* haze colour: arena air */
    k[23] = s_ao_tune[4] >= 0 ? s_ao_tune[4] : 0.80f;     /* bloom strength (low) */
    {   /* the view (rows: world x, y, z in view space; then the translation) and the light banks */
        int i;
        const float *v = s_ice_v_ok ? s_ice_v : s_ao_v;
        for (i = 0; i < 3; i++) { k[24 + i] = v[i]; k[28 + i] = v[4 + i]; k[32 + i] = v[8 + i]; k[36 + i] = v[12 + i]; }
        k[27] = k[31] = k[35] = k[39] = 0;
        /* the game's projection divides by view z + m[15] / m[11] (w = z + 1): the eye sits that far behind
         * the view's origin. Without it a point of the ice lands up to 30 pixels off towards the screen's
         * edges, and the marks slide against the paint as the camera moves */
        if (s_ice_v_ok && s_ice_p_ok) {                 /* the ice draw's own projection: right on a camera cut too */
            static int once;
            if (!once++) fprintf(stderr, "[WEAR] projection from the ice draw: 1/P00 %g (guest %g), 1/P11 %g (%g), eye %g (%g)\n",
                                 s_ice_p[0], m[11] / m[0], s_ice_p[1], m[11] / fabsf(m[5]), s_ice_p[2], m[11] != 0.0f ? m[15] / m[11] : 0.0f);
            k[4] = s_ice_p[0]; k[5] = s_ice_p[1]; k[38] += s_ice_p[2];
        } else if (m[11] != 0.0f) k[38] += m[15] / m[11];
        /* the light banks sit low and wide: a light's image lands between the camera and the point under it
         * (camera height / (camera + light height) of the way), so high banks bunch up near the camera */
        k[40] = sheen_on && s_ice_v_ok ? (s_ao_tune[5] >= 0 ? s_ao_tune[5] : 0.20f) : 0.0f;   /* sheen strength */
        k[41] = s_ao_tune[6] > 0 ? s_ao_tune[6] : 16.0f;                        /* bank height */
        k[42] = s_ao_tune[7] > 0 ? s_ao_tune[7] : 13.0f;                        /* spacing across */
        k[43] = s_ao_tune[8] > 0 ? s_ao_tune[8] : 15.0f;                        /* spacing along */
        k[44] = s_ao_tune[9] > 0 ? s_ao_tune[9] : 300.0f;                       /* shininess: broad, soft pools */
        k[45] = 0.02f; k[46] = 0.05f;                                            /* F0, grazing gloss */
        wear_tune_read();
        k[47] = s_wr_tune[10];                                                   /* how narrowly a groove glints */
        /* skate marks: cell size and half width in world units, how white, how much they catch the lights */
        k[48] = s_ao_tune[10] > 0 ? s_ao_tune[10] : 1.45f;
        k[49] = 0.014f;                                                          /* bold, like the game's art */
        k[50] = (scratch_on || wear_on) && s_ice_v_ok ? (s_ao_tune[11] >= 0 ? s_ao_tune[11] : s_wr_tune[8]) : 0.0f;
        k[51] = s_wr_tune[9];
    }
    wear_consts(k + 52, wear_on, scratch_on);
    mk_cells_layout(k, &ctw, &cth);
    batch_flush();
    if (FAILED(ID3D11DeviceContext_Map(g.ctx, (ID3D11Resource *)s_ao_cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) return;
    memcpy(mp.pData, k, sizeof k);
    ID3D11DeviceContext_Unmap(g.ctx, (ID3D11Resource *)s_ao_cb, 0);
    ID3D11DeviceContext_RSSetState(g.ctx, s_ao_rs);
    ID3D11DeviceContext_OMSetDepthStencilState(g.ctx, s_ao_ds, 0);
    ID3D11DeviceContext_IASetInputLayout(g.ctx, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(g.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(g.ctx, s_ao_vs, NULL, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(g.ctx, 0, 1, &s_ao_cb);
    ID3D11DeviceContext_PSSetSamplers(g.ctx, 0, 1, &s_ao_smp);
    ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 0, NULL, NULL);                 /* depth unbound: it is read */
    ID3D11DeviceContext_PSSetShaderResources(g.ctx, ms ? 0 : 1, 1, &srv);
    if (ssrv) ID3D11DeviceContext_PSSetShaderResources(g.ctx, ms ? 3 : 4, 1, &ssrv);
    if ((scratch_on || wear_on) && !mk_cells(k, ctw, cth)) scratch_on = 0;   /* the scratch table (t8) */
    if (wear_on) { gp_mark(GP_WEAR, 0); wear_passes(w, h); gp_mark(GP_WEAR, 1); }   /* the skates' cuts, into the mask and the wear map */

    if (dbg == 2 || dbg == 3) post_pass(rtv, w, h, ms ? AOPS_DBG_MS : AOPS_DBG, AOB_REPLACE);    /* depth bands / normals */
    else if (ao_on || haze_on || sheen_on || scratch_on || wear_on) {
        if (ao_on) {
            if (!post_target(&s_ao_half, (w + 1) / 2, (h + 1) / 2, DXGI_FORMAT_R8_UNORM)) ao_on = 0;
            else {
                gp_mark(GP_AO, 0);
                post_pass(s_ao_half.rtv, s_ao_half.w, s_ao_half.h, ms ? AOPS_AO_MS : AOPS_AO, AOB_REPLACE);
                gp_mark(GP_AO, 1);
                ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 0, NULL, NULL);
                ID3D11DeviceContext_PSSetShaderResources(g.ctx, 2, 1, &s_ao_half.srv);
            }
        }
        gp_mark(GP_COMP, 0);
        post_pass(rtv, w, h, ms ? AOPS_COMP_MS : AOPS_COMP, dbg == 1 || dbg == 4 ? AOB_REPLACE : AOB_COMP);
        gp_mark(GP_COMP, 1);
        if ((scratch_on || wear_on) && s_ice_v_ok && dbg == 0)             /* the marks in the ice, part of its surface */
            { gp_mark(GP_MARK, 0); post_pass(rtv, w, h, ms ? AOPS_MARK_MS : AOPS_MARK, AOB_COMP); gp_mark(GP_MARK, 1); s_mk_flip = g.flips; }
    }
    ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 0, NULL, NULL);
    ID3D11DeviceContext_PSSetShaderResources(g.ctx, 0, 6, none);
    ID3D11DeviceContext_PSSetShaderResources(g.ctx, 6, 2, none);
    ID3D11DeviceContext_PSSetShaderResources(g.ctx, 8, 1, none);

    if (bloom_on) {                                /* the picture (with AO and haze) -> bright -> blur -> add */
        gp_mark(GP_BLOOM, 0);
        ID3D11ShaderResourceView *cs = post_color_srv(r);
        UINT qw = (w + 3) / 4, qh = (h + 3) / 4;
        static int told;
        if (!told++) fprintf(stderr, "[POST3D] bloom: picture %s (multisampled %d)\n", cs ? "readable" : "NOT readable", ms);
        if (cs && post_target(&s_bl_a, qw, qh, DXGI_FORMAT_R8G8B8A8_UNORM) && post_target(&s_bl_b, qw, qh, DXGI_FORMAT_R8G8B8A8_UNORM)) {
            ID3D11DeviceContext_PSSetShaderResources(g.ctx, 5, 1, &cs);
            post_pass(s_bl_a.rtv, qw, qh, AOPS_BRIGHT, AOB_REPLACE);
            ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 0, NULL, NULL);
            ID3D11DeviceContext_PSSetShaderResources(g.ctx, 5, 1, &s_bl_a.srv);
            post_pass(s_bl_b.rtv, qw, qh, AOPS_BLUR_H, AOB_REPLACE);
            ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 0, NULL, NULL);
            ID3D11DeviceContext_PSSetShaderResources(g.ctx, 5, 1, &s_bl_b.srv);
            post_pass(s_bl_a.rtv, qw, qh, AOPS_BLUR_V, AOB_REPLACE);
            ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 0, NULL, NULL);
            ID3D11DeviceContext_PSSetShaderResources(g.ctx, 5, 1, &s_bl_a.srv);
            post_pass(rtv, w, h, AOPS_BLOOM, AOB_ADD);
            ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 0, NULL, NULL);
            ID3D11DeviceContext_PSSetShaderResources(g.ctx, 5, 1, none);
        }
        gp_mark(GP_BLOOM, 1);
    }
    if (r->dsv) ID3D11DeviceContext_ClearDepthStencilView(g.ctx, r->dsv, D3D11_CLEAR_STENCIL, 1.0f, 0);   /* player marks done with */
    r->dirty = 1;
    bind_invalidate();
    constants_invalidate();
}

/* Soft reflections. The game draws the ice twice: an opaque base, then the mirrored scene (players,
 * boards, glass below the ice), then the ice again, translucent (src alpha / 1 - src alpha, with
 * depth), so the reflections show through it. At the first translucent ice draw of a frame the
 * picture so far is copied, halved and blurred; those draws then blend with the blurred copy in the
 * combiner shader (irf.x) instead of the sharp picture, with the hardware blend off. Only what the
 * ice is laid over softens: its own lines and logos, and everything drawn after it, stay sharp. */
static ID3D11ShaderResourceView *s_rf_srv;   /* this frame's blurred copy, or NULL */
static ID3D11ShaderResourceView *s_rf_ssrv, *s_rf_hsrv;   /* contact: the sharp copy and the heights, or NULL */
static int s_rf_exact = 1;   /* contact: the camera from the ice draw's composite (RECOMP_RCONTACT_GUEST=1: the old way) */
static uint32_t s_pl_flip = 0xFFFFFFFFu, s_pl_done = 0xFFFFFFFFu;   /* contact: plain ice drawn / copied (flips) */
static float s_rf_tune[5] = { -1, -1, -1, -1, -1 };   /* RECOMP_RCONTACT: height scale, blur reach, fade reach, fade, depth ratio */
static uint32_t s_rf_flip = 0xFFFFFFFFu;
static ID3D11BlendState *s_rf_opaque;
static ID3D11SamplerState *s_rf_smp;
static int refl_draw(RenderTarget *r, const Nv2aBatch *b, const Nv2aRenderState *rs)
{
    const Nv2aBatchExt *xi;
    {   /* RECOMP_REFL_CYCLE=a,b,c: the mode changes every 10 frames (side-by-side frames of one moment) */
        static const char *cy = (const char *)-1;
        if (cy == (const char *)-1) cy = getenv("RECOMP_REFL_CYCLE");
        if (cy) { int n = ((int)strlen(cy) + 1) / 2; s_rblur = clampi(cy[2 * ((g.flips / 10u) % (unsigned)n)] - '0', 0, 4); }
    }
    if (!s_rblur || r->w < 600 || !rs->blend_enable || !rs->depth_write || !rs->depth_test_enable) return 0;
    if (rs->blend_src != 0x302u || rs->blend_dst != 0x303u) return 0;      /* the plain alpha blend only */
    xi = nv2a_pbx_current();
    return tex_mat(xi && xi->tex_valid[0] ? &xi->tex[0] : b->texture) == 1;
}
static void refl_prepass(RenderTarget *r, float zscale)
{
    ID3D11ShaderResourceView *cs, *none = NULL;
    D3D11_MAPPED_SUBRESOURCE mp;
    UINT w = rt_phys_w(r->w, r->h), h = rt_phys_h(r->h), hw = (w + 1) / 2, hh = (h + 1) / 2;
    float k[68];
    int cam_ok = 0, need_cam = s_rblur >= 3 && r->dtex && post3d_on();
    if (s_rf_flip == g.flips) return;
    s_rf_flip = g.flips; s_rf_srv = NULL; s_rf_ssrv = s_rf_hsrv = NULL;
    if (!ssao_setup()) return;
    if (!s_rf_opaque) {
        D3D11_BLEND_DESC bl;
        D3D11_SAMPLER_DESC sm;
        memset(&bl, 0, sizeof bl);
        bl.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        memset(&sm, 0, sizeof sm);
        sm.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sm.AddressU = sm.AddressV = sm.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sm.MaxLOD = D3D11_FLOAT32_MAX;
        if (FAILED(ID3D11Device_CreateBlendState(g.dev, &bl, &s_rf_opaque)) ||
            FAILED(ID3D11Device_CreateSamplerState(g.dev, &sm, &s_rf_smp))) return;
    }
    batch_flush();
    cs = post_color_srv(r);                          /* resolved, single-sample */
    if (!cs) return;
    memset(k, 0, sizeof k);
    k[6] = (float)w; k[7] = (float)h;
    k[8] = s_rblur >= 2 && s_rblur != 4 ? 2.4f : 1.3f;   /* tap spacing, half-size pixels (Deep: Soft's) */
    if (need_cam) {                                  /* contact: the projection and the view of this ice draw */
        static int rd;
        volatile const float *gm = (volatile const float *)((uintptr_t)xbox_GetMemoryOffset() + 0x00359720u);
        float m[16], v[16], cz;
        int i;
        static float last_m[16], last_v[16];
        static int have_m, have_v;
        const Nv2aBatchExt *xi = nv2a_pbx_current();
        int own = 0, exact = 0;
        float ex[6] = { 0, 0, 0, 0, 0, 0 };
        for (i = 0; i < 16; i++) { m[i] = gm[i]; v[i] = gm[16 + i]; }
        /* the guest's matrices are blank or stale on some frames: contact then fell back to the full reflections for
           a frame (the ice blink, 2026-12-19: "camera ok 0" each time). The view comes from this ice draw's own
           constants (fixed function: rows 4..6 the model-view, the ice's model the world, as the marks read it),
           else this frame's ice view, else the guest's; the projection and a view that still fails: the last good */
        if (xi && xi->gpu && xi->gpu->fixed_function && xi->gpu->block && xi->gpu->block_bytes >= 7u * 16u) {
            float c[12], n0;
            int j;
            memcpy(c, xi->gpu->block + 4 * 16, sizeof c);
            n0 = c[0] * c[0] + c[1] * c[1] + c[2] * c[2];
            if (n0 > 0.9f && n0 < 1.1f) {
                for (j = 0; j < 3; j++) { for (i = 0; i < 3; i++) v[i * 4 + j] = c[j * 4 + i]; v[12 + j] = c[j * 4 + 3]; }
                v[3] = v[7] = v[11] = 0.0f; v[15] = 1.0f;
                own = 1;
                {   /* and the projection, exact, from the composite (rows 0..3 screen x, y, z, w = viewport x
                     * projection x model-view): times the model-view's inverse gives viewport x projection, its
                     * view-z terms the field of view and the depth. The guest's projection at 0x359720 is not the
                     * one drawn (a fixed 1.25 / 2, and replays change its depth terms): contact reflections and
                     * the game's shadows vanished in replays (user, 2026-12-19) */
                    float q[16], pz[4][2];
                    int rr;
                    memcpy(q, xi->gpu->block, sizeof q);
                    for (rr = 0; rr < 4; rr++) {
                        float a0 = q[rr * 4] * c[0] + q[rr * 4 + 1] * c[1] + q[rr * 4 + 2] * c[2];
                        float a1 = q[rr * 4] * c[4] + q[rr * 4 + 1] * c[5] + q[rr * 4 + 2] * c[6];
                        float a2 = q[rr * 4] * c[8] + q[rr * 4 + 1] * c[9] + q[rr * 4 + 2] * c[10];
                        pz[rr][0] = a2;                                  /* times view z */
                        pz[rr][1] = q[rr * 4 + 3] - (a0 * c[3] + a1 * c[7] + a2 * c[11]);   /* constant */
                        if (rr == 0) ex[4] = a0;
                        if (rr == 1) ex[5] = a1;
                    }
                    /* screen x = (ex4 * view x + pz00 * view z) / w, w = pz30 * view z: the centre is pz00 / pz30,
                       so the shader's ndc x = (ex4 / pz00) * view x / view z, and 1/P00 = |pz00 / ex4| (y alike) */
                    if (fabsf(pz[3][0]) > 1e-6f && fabsf(ex[4]) > 1e-6f && fabsf(ex[5]) > 1e-6f) {
                        ex[0] = pz[2][0] * zscale; ex[1] = pz[2][1] * zscale; ex[2] = pz[3][0]; ex[3] = pz[3][1];   /* depth = zscale x screen z / w */
                        /* the screen's half size over the focal lengths: 1/P00 = (W/2) / |ex4| x |pz30| */
                        ex[4] = fabsf(pz[0][0] / ex[4]); ex[5] = fabsf(pz[1][0] / ex[5]);
                        exact = ex[4] > 0.05f && ex[4] < 20.0f && ex[5] > 0.05f && ex[5] < 20.0f;
                        {
                            static int nl;
                            if (nl < 12 && (g.flips % 300u) == 0) {
                                float dd = 0.99f, zo, zn;
                                nl++;
                                zo = fabsf(m[14] / (m[11] * dd - m[10])) / (s_rf_tune[4] > 0 ? s_rf_tune[4] : 0.216f);
                                zn = fabsf((ex[1] - dd * ex[3]) / (dd * ex[2] - ex[0]));
                                fprintf(stderr, "[REFL] flip %u exact camera: 1/P00 %.3f (guest %.3f) 1/P11 %.3f (guest %.3f); depth 0.99 = %.3f (old way %.3f); z terms %.4g %.4g %.4g %.4g zscale %.4g\n",
                                        (unsigned)g.flips, ex[4], m[0] > 0 ? 1.0f / m[0] : 0.0f, ex[5], m[5] != 0 ? 1.0f / fabsf(m[5]) : 0.0f,
                                        zn, zo, pz[2][0], pz[2][1], pz[3][0], pz[3][1], zscale);
                            }
                        }
                    }
                }
            }
        }
        if (!own && s_ice_v_ok && s_ice_v_flip == g.flips) for (i = 0; i < 16; i++) v[i] = s_ice_v[i];
        if (m[0] > 0.0f && m[5] != 0.0f && m[11] != 0.0f && m[14] != 0.0f) { memcpy(last_m, m, sizeof m); have_m = 1; }
        else if (have_m) memcpy(m, last_m, sizeof m);
        if (-(v[12] * v[8] + v[13] * v[9] + v[14] * v[10]) > 0.0f) { memcpy(last_v, v, sizeof v); have_v = 1; }
        else if (have_v) {
            static int nlog;
            if (nlog++ < 20) fprintf(stderr, "[REFL] flip %u: no camera from the ice draw or the guest: the last good one is used\n", (unsigned)g.flips);
            memcpy(v, last_v, sizeof v);
        }
        cz = -(v[12] * v[8] + v[13] * v[9] + v[14] * v[10]);   /* camera height (world z) */
        cam_ok = m[0] > 0.0f && m[5] != 0.0f && m[11] != 0.0f && m[14] != 0.0f && cz > 0.0f;
        if (!rd && getenv("RECOMP_RCONTACT_GUEST")) s_rf_exact = 0;
        if (!rd++ && getenv("RECOMP_RCONTACT"))
            sscanf(getenv("RECOMP_RCONTACT"), "%f %f %f %f %f", &s_rf_tune[0], &s_rf_tune[1], &s_rf_tune[2], &s_rf_tune[3], &s_rf_tune[4]);
        k[0] = m[10]; k[1] = m[11]; k[2] = m[14];
        k[4] = 1.0f / m[0]; k[5] = 1.0f / fabsf(m[5]);
        if (exact && s_rf_exact) { k[4] = ex[4]; k[5] = ex[5]; k[16] = ex[0]; k[17] = ex[1]; k[18] = ex[2]; k[19] = ex[3]; }
        k[9] = s_rf_tune[0] > 0 ? s_rf_tune[0] : s_rblur == 4 ? 4.0f : 2.0f;   /* reflections this far (on the ice) below a skate are told apart
                                                                              (Deep: the players whole and the boards and glass too) */
        k[10] = s_rf_tune[4] > 0 ? s_rf_tune[4] : 0.216f;   /* depth buffer / camera depth (see the shader) */
        for (i = 0; i < 3; i++) { k[24 + i] = v[i]; k[28 + i] = v[4 + i]; k[32 + i] = v[8 + i]; k[36 + i] = v[12 + i]; }
    }
    if (FAILED(ID3D11DeviceContext_Map(g.ctx, (ID3D11Resource *)s_ao_cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) return;
    memcpy(mp.pData, k, sizeof k);
    ID3D11DeviceContext_Unmap(g.ctx, (ID3D11Resource *)s_ao_cb, 0);
    ID3D11DeviceContext_RSSetState(g.ctx, s_ao_rs);
    ID3D11DeviceContext_OMSetDepthStencilState(g.ctx, s_ao_ds, 0);
    ID3D11DeviceContext_IASetInputLayout(g.ctx, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(g.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(g.ctx, s_ao_vs, NULL, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(g.ctx, 0, 1, &s_ao_cb);
    ID3D11DeviceContext_PSSetSamplers(g.ctx, 0, 1, &s_ao_smp);
    ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 0, NULL, NULL);
    if (s_rblur && post_target(&s_rf_a, hw, hh, DXGI_FORMAT_R8G8B8A8_UNORM) && post_target(&s_rf_b, hw, hh, DXGI_FORMAT_R8G8B8A8_UNORM)) {
        ID3D11DeviceContext_PSSetShaderResources(g.ctx, 5, 1, &cs);
        post_pass(s_rf_a.rtv, hw, hh, AOPS_DOWN2, AOB_REPLACE);
        ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 0, NULL, NULL);
        ID3D11DeviceContext_PSSetShaderResources(g.ctx, 5, 1, &s_rf_a.srv);
        post_pass(s_rf_b.rtv, hw, hh, AOPS_RBLUR_H, AOB_REPLACE);
        ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 0, NULL, NULL);
        ID3D11DeviceContext_PSSetShaderResources(g.ctx, 5, 1, &s_rf_b.srv);
        post_pass(s_rf_a.rtv, hw, hh, AOPS_RBLUR_V, AOB_REPLACE);
        ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 0, NULL, NULL);
        ID3D11DeviceContext_PSSetShaderResources(g.ctx, 5, 1, &none);
        s_rf_srv = s_rf_a.srv;
    }
    if (cam_ok) {                                    /* contact: a sharp copy and the heights */
        ID3D11ShaderResourceView *ds, *dss = NULL, *n2[5] = { NULL, NULL, NULL, NULL, NULL };
        if ((ds = ssao_depth_srv(r, &dss)) != NULL) {
            if (s_rblur >= 3 && s_rf_srv && s_pl_done == g.flips && s_rf_p.srv && post_target(&s_rf_s, w, h, DXGI_FORMAT_R8G8B8A8_UNORM)
                && post_target(&s_rf_h, hw, hh, DXGI_FORMAT_R8_UNORM)) {
                ID3D11DeviceContext_PSSetShaderResources(g.ctx, 5, 1, &cs);
                post_pass(s_rf_s.rtv, w, h, AOPS_COPY, AOB_REPLACE);
                ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 0, NULL, NULL);
                ID3D11DeviceContext_PSSetShaderResources(g.ctx, 5, 1, &none);
                ID3D11DeviceContext_PSSetShaderResources(g.ctx, r->ms ? 0 : 1, 1, &ds);
                post_pass(s_rf_h.rtv, hw, hh, r->ms ? AOPS_RHGT_MS : AOPS_RHGT, AOB_REPLACE);
                ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 0, NULL, NULL);
                s_rf_ssrv = s_rf_s.srv; s_rf_hsrv = s_rf_h.srv;
            }
            ID3D11DeviceContext_PSSetShaderResources(g.ctx, 0, 5, n2);
        }
    }
    if (s_rblur >= 3 && !s_rf_hsrv) {   /* [REFL] a frame without contact: it falls back to the full reflections (the ice
                                           blink, 2026-12-19); which part was missing. With RECOMP_BUGCAP_RING a capture (3 a run) */
        static int nlog, ncap;
        if (nlog++ < 40)
            fprintf(stderr, "[REFL] flip %u: no contact this frame (camera wanted %d, camera ok %d, bare ice copied %d (last %u), blur %d, depth %d, 3D post %d)\n",
                    (unsigned)g.flips, need_cam, cam_ok, s_pl_done == g.flips, (unsigned)s_pl_done, s_rf_srv != NULL, r->dtex != NULL, post3d_on());
        if (getenv("RECOMP_BUGCAP_RING") && ncap < 3 && g.flips > 600) { ncap++; InterlockedExchange(&s_bugcap_req, 1); }
        /* not the full reflections for that frame (a strong mirror flashing in, the blink): the bare ice instead, so the
           reflections are only missing for a frame (a match's first frame has no camera to go by) */
        if (s_pl_done == g.flips && s_rf_p.srv) s_rf_srv = s_rf_p.srv;
    }
    bind_invalidate();
    constants_invalidate();
}

/* Contact: the game first lays the ice down plain (no blend, no depth), then the mirrored scene, then the
 * ice again translucent. At the first draw after the plain ice the picture is copied: the bare ice, what
 * a reflection fades to (fading by covering it with the translucent layer leaves a silhouette). */
static void refl_plain(RenderTarget *r, const Nv2aBatch *b, const Nv2aRenderState *rs)
{
    const Nv2aBatchExt *xi;
    UINT w, h;
    ID3D11ShaderResourceView *cs, *none = NULL;
    int plain;
    if (s_rblur < 3 || r->w < 600) return;
    xi = nv2a_pbx_current();
    plain = !rs->blend_enable && !rs->depth_write && !rs->depth_test_enable
         && tex_mat(xi && xi->tex_valid[0] ? &xi->tex[0] : b->texture) == 1;
    if (plain) { s_pl_flip = g.flips; return; }
    if (s_pl_flip != g.flips || s_pl_done == g.flips || !ssao_setup()) return;
    s_pl_done = g.flips;
    w = rt_phys_w(r->w, r->h); h = rt_phys_h(r->h);
    batch_flush();
    cs = post_color_srv(r);
    if (!cs || !post_target(&s_rf_p, w, h, DXGI_FORMAT_R8G8B8A8_UNORM)) { s_pl_done = 0xFFFFFFFFu - 1u; return; }
    ID3D11DeviceContext_RSSetState(g.ctx, s_ao_rs);
    ID3D11DeviceContext_OMSetDepthStencilState(g.ctx, s_ao_ds, 0);
    ID3D11DeviceContext_IASetInputLayout(g.ctx, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(g.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(g.ctx, s_ao_vs, NULL, 0);
    ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 0, NULL, NULL);
    ID3D11DeviceContext_PSSetShaderResources(g.ctx, 5, 1, &cs);
    post_pass(s_rf_p.rtv, w, h, AOPS_COPY, AOB_REPLACE);
    ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 0, NULL, NULL);
    ID3D11DeviceContext_PSSetShaderResources(g.ctx, 5, 1, &none);
    bind_invalidate();
    constants_invalidate();
}

/* Per draw on a full-size target: note 3D, and run the passes at the first 2D draw after it. */
static int draw_is_3d(const Nv2aBatch *b, int gpu)
{
    uint32_t i;
    if (gpu) {
        const Nv2aBatchExt *x = nv2a_pbx_current();
        const Nv2aGpuVs *gv = x ? x->gpu : NULL;
        const float *k;
        if (!gv) return 0;
        if (!gv->fixed_function) return 1;
        k = (const float *)(gv->block + GVS_OFF_CONST);
        return fabsf(k[12]) > 1e-6f || fabsf(k[13]) > 1e-6f || fabsf(k[14]) > 1e-6f;
    }
    for (i = 0; i < b->count; i++)
        if (fabsf(b->vertices[i].rhw - 1.0f) > 1e-4f) return 1;
    return 0;
}

static char s_rt_seq[4096];
static int s_rt_n;
static void refl_trace(RenderTarget *r, const Nv2aBatch *b, const Nv2aRenderState *rs, int gpu)
{
    static int on = -1;
    char k;
    if (on < 0) on = getenv("RECOMP_REFL_TRACE") != NULL;
    if (!on || r->w < 600) return;
    if ((g.flips % 600u) == 1u && s_rt_n) {                       /* the previous frame's sequence */
        int i = 0, n = 0;
        char out[2048];
        size_t o = 0;
        while (i < s_rt_n && o < sizeof out - 16) {
            int j = i;
            while (j < s_rt_n && s_rt_seq[j] == s_rt_seq[i]) j++;
            o += (size_t)snprintf(out + o, sizeof out - o, "%c%d ", s_rt_seq[i], j - i);
            i = j; n++;
        }
        fprintf(stderr, "[REFL] flip %u draws %d: %s\n", g.flips, s_rt_n, out);
        s_rt_n = 0;
    }
    if ((g.flips % 600u) != 0u) return;
    if (!draw_is_3d(b, gpu)) k = '2';
    else {
        const Nv2aBatchExt *xi = nv2a_pbx_current();
        volatile const float *gv = (volatile const float *)((uintptr_t)xbox_GetMemoryOffset() + 0x00359760u);
        float cz = -(gv[12] * gv[8] + gv[13] * gv[9] + gv[14] * gv[10]);
        if (tex_mat(xi && xi->tex_valid[0] ? &xi->tex[0] : b->texture) == 1) k = 'I';
        else if (cz < 0.0f) k = 'M';
        else k = 'O';
        if (!rs->depth_write) k = (char)(k + 32);
        if (k == 'I' || k == 'i') {
            static int told[2];
            if (told[k == 'I'] < 2) {
                told[k == 'I']++;
                fprintf(stderr, "[REFL] %c draw: blend %u src 0x%X dst 0x%X ztest %u zfunc 0x%X zwrite %u\n", k,
                        rs->blend_enable, rs->blend_src, rs->blend_dst, rs->depth_test_enable, rs->depth_func, rs->depth_write);
            }
        }
    }
    if (s_rt_n < (int)sizeof s_rt_seq) s_rt_seq[s_rt_n++] = k;
}

/* The game's transitions (0x43F3E8; after a replay, a faceoff cut) copy the screen and draw the copy over the
 * scene until the next shot is ready: held, faded, or cut away by a mask (extracted/Wipes: shards of ice from either
 * side, an iris). Is this draw that picture (1), or the mask before it (2)? */
static int snap_draw(const RenderTarget *r, const Nv2aBatch *b)
{
    const Nv2aBatchExt *x = nv2a_pbx_current();
    const Nv2aTexture *t = x && x->tex_valid[0] ? &x->tex[0] : b->texture;
    int i;
    if (!t || t->width != r->w || t->height != r->h || t->offset == r->va) return 0;
    if (t->color == 0x1F) return 2;            /* 8-bit alpha at the screen's size: only the masks are */
    for (i = 0; i < g.nrt; i++)
        if (g.rt[i].snap && g.rt[i].va == t->offset && g.rt[i].w == t->width && g.rt[i].h == t->height) return 1;
    return 0;
}

static int clips_hide(RenderTarget *r, const Nv2aBatch *b, const Nv2aRenderState *rs, int gpu);   /* hitz_clips_render.h */
static void ssao_note_draw(RenderTarget *r, const Nv2aBatch *b, const Nv2aRenderState *rs, int gpu)
{
    refl_trace(r, b, rs, gpu);
    if (!post3d_on() || s_ao_fail) return;
    if (s_ao_flip != g.flips) { s_ao_flip = g.flips; s_ao_seen = 0; s_ao_done = 0; s_ao_rt = NULL; s_ao_m_ok = 0; s_ice_v_ok = 0; }
    if (s_ao_done || r->w < 600 || !r->dtex) return;
    /* the held screen is drawn by a vertex program, like the models, but the scene ends there: taken for one of them,
       the haze came after it, a second time over the picture and with the shapes of the scene running behind it */
    if (draw_is_3d(b, gpu) && !snap_draw(r, b)) {
        if (rs->depth_test_enable) {
            volatile const float *gm = (volatile const float *)((uintptr_t)xbox_GetMemoryOffset() + 0x00359720u);
            if (gm[0] > 0.0f && gm[5] != 0.0f && gm[11] != 0.0f && gm[14] != 0.0f) {
                int i;
                for (i = 0; i < 16; i++) { s_ao_m[i] = gm[i]; s_ao_v[i] = gm[16 + i]; }   /* view follows at 0x359760 */
                s_ao_m_ok = 1;
            }
            s_ao_seen = 1; s_ao_rt = r;
        }
    } else if (s_ao_seen && r == s_ao_rt) {
        ssao_run(r);
        s_ao_done = 1;
    }
}

/* Bug capture (F12; 2026-12-11, for the ref who slides away at faceoffs in some sessions only). Always
 * on, cheap: of the draws that use the ref's uniform (mod texture key REF_UNI_KEY) the first of each
 * frame is kept in a ring -- flip, draw number in its frame, index count, his draws that frame, the
 * vertex program's 192 constants -- the last REFCAP_N frames he was drawn (over two minutes). F12 (or RECOMP_BUGCAP_AT=<flip>, for scripted runs) writes
 * to %LOCALAPPDATA%\NHLHitz2003\bugcap\<date-time>\: ref_ring.bin (header 'RFC1', count, then the
 * entries oldest first), ram.bin (the guest's 64 MB, unreadable pages zero), frame.bmp, and the next
 * frame's ref draws whole as mesh_<flip>_<n>.bin (RECOMP_MESH_DUMP's format, meshdump.py). Read by
 * scripts/refcap.py. A texture's key is hashed once per REFCAP_RECHECK frames at most, by its
 * guest address and shape. */
#define REF_UNI_KEY 0x7D25AA32170DF2BCull
#define REFCAP_N 8192
#define REFCAP_RECHECK 300u
typedef struct { uint32_t flip, n, nidx, pad; float c[192 * 4]; } RefCapEnt;
static RefCapEnt *s_refcap;
static uint32_t s_refcap_head, s_refcap_count;
static uint32_t s_bugcap_mesh_flip = 0xFFFFFFFFu;
static char s_bugcap_dir[MAX_PATH];

static int refcap_is_ref(const Nv2aTexture *t)
{
    static struct { uint32_t off, shape, flip; uint8_t used, hit; } c[512];
    uint32_t shape = (uint32_t)t->width << 16 ^ (uint32_t)t->height << 4 ^ t->color;
    uint32_t i = (t->offset >> 8 ^ shape) & 511u;
    if (!c[i].used || c[i].off != t->offset || c[i].shape != shape || g.flips - c[i].flip > REFCAP_RECHECK) {
        c[i].off = t->offset; c[i].shape = shape; c[i].flip = g.flips; c[i].used = 1;
        c[i].hit = mod_tex_key(t) == REF_UNI_KEY;
    }
    return c[i].hit;
}

static void refcap_write_mesh(const Nv2aBatchExt *x, const Nv2aGpuVs *gv, uint32_t n)
{
    char path[MAX_PATH + 64];
    FILE *f;
    uint32_t hdr[7];
    uint64_t keys[4];
    int k;
    snprintf(path, sizeof path, "%s\\mesh_%06u_%03u.bin", s_bugcap_dir, (unsigned)g.flips, (unsigned)n);
    if (!(f = fopen(path, "wb"))) return;
    hdr[0] = 0x3148534Du; hdr[1] = g.flips; hdr[2] = n; hdr[3] = gv->nidx;
    hdr[4] = gv->block_bytes; hdr[5] = gv->fixed_function; hdr[6] = 0;
    for (k = 0; k < 4; k++) {
        keys[k] = x->tex_valid[k] ? mod_tex_key(&x->tex[k]) : 0;
        if (x->tex_valid[k]) hdr[6] |= 1u << k;
    }
    fwrite(hdr, 4, 7, f); fwrite(keys, 8, 4, f); fwrite(gv->block, 1, gv->block_bytes, f);
    fclose(f);
}

static void refcap_draw(const Nv2aBatchExt *x, const Nv2aGpuVs *gv)
{
    static uint32_t cur_flip = 0xFFFFFFFFu, n, seen;
    uint32_t me;
    int k, hit = 0;
    if (g.flips != cur_flip) { cur_flip = g.flips; n = 0; }
    me = n++;
    if (!gv || !gv->block || gv->block_bytes < 3072) return;
    for (k = 0; k < 4 && !hit; k++)
        if (x->tex_valid[k]) hit = refcap_is_ref(&x->tex[k]);
    if (!hit) return;
    if (!s_refcap && !(s_refcap = (RefCapEnt *)calloc(REFCAP_N, sizeof *s_refcap))) return;
    if (!seen) { seen = 1; fprintf(stderr, "[BUGCAP] the ref is drawn (flip %u): F12 saves a bug capture\n", (unsigned)g.flips); }
    if (g.flips == s_bugcap_mesh_flip) refcap_write_mesh(x, gv, me);
    if (s_refcap_count && s_refcap[(s_refcap_head + REFCAP_N - 1) % REFCAP_N].flip == g.flips) {
        s_refcap[(s_refcap_head + REFCAP_N - 1) % REFCAP_N].pad++;     /* his draws this frame */
        return;
    }
    {   /* the frame's first ref draw: his ~33 (parts x passes) share the frame's constants */
        RefCapEnt *e = &s_refcap[s_refcap_head];
        e->flip = g.flips; e->n = me; e->nidx = gv->nidx; e->pad = 1;
        memcpy(e->c, gv->block, sizeof e->c);
        s_refcap_head = (s_refcap_head + 1) % REFCAP_N;
        if (s_refcap_count < REFCAP_N) s_refcap_count++;
    }
}

/* the guest's main RAM into dst (64 MB), page range by page range (VirtualQuery: unreadable ranges as zeros) */
static void ram_copy(uint8_t *dst)
{
    const uint8_t *base = (const uint8_t *)xbox_GetMemoryOffset();
    const size_t total = 64u * 1024 * 1024;
    size_t at = 0;
    while (at < total) {
        MEMORY_BASIC_INFORMATION mi;
        size_t run;
        int ok = VirtualQuery(base + at, &mi, sizeof mi) == sizeof mi && mi.State == MEM_COMMIT
                 && !(mi.Protect & (PAGE_NOACCESS | PAGE_GUARD));
        run = ok || VirtualQuery(base + at, &mi, sizeof mi) == sizeof mi
              ? (size_t)((const uint8_t *)mi.BaseAddress + mi.RegionSize - (base + at)) : 0;
        if (!run || run > total - at) run = total - at;
        if (ok) memcpy(dst + at, base + at, run); else memset(dst + at, 0, run);
        at += run;
    }
}

static uint32_t *tex_read_px(ID3D11Texture2D *srct, uint32_t *w, uint32_t *h);

/* the guest's main RAM to a file, page range by page range (VirtualQuery: unreadable ranges as zeros) */
static void bugcap_ram(const char *path)
{
    const uint8_t *base = (const uint8_t *)xbox_GetMemoryOffset();
    const size_t total = 64u * 1024 * 1024;
    static uint8_t zero[65536];
    size_t at = 0;
    FILE *f = fopen(path, "wb");
    if (!f) return;
    while (at < total) {
        MEMORY_BASIC_INFORMATION mi;
        size_t run;
        int ok = VirtualQuery(base + at, &mi, sizeof mi) == sizeof mi && mi.State == MEM_COMMIT
                 && !(mi.Protect & (PAGE_NOACCESS | PAGE_GUARD));
        run = (size_t)((const uint8_t *)mi.BaseAddress + mi.RegionSize - (base + at));
        if (!run || run > total - at) run = total - at;
        if (ok) fwrite(base + at, 1, run, f);
        else { size_t z = run; while (z) { size_t c = z < sizeof zero ? z : sizeof zero; fwrite(zero, 1, c, f); z -= c; } }
        at += run;
    }
    fclose(f);
}

/* at the end of a frame: a requested capture is written here, on the render thread */
static void bugcap_frame(RenderTarget *best)
{
    static int at = -2;
    char base[MAX_PATH], path[MAX_PATH + 64];
    SYSTEMTIME st;
    {   /* the ref's state fields as they change, and when he is drawn or not (recomp_manual.c [REF]) */
        extern volatile uint32_t g_hitz_ref_obj;
        static uint32_t last[3], drawn;
        uint32_t o = g_hitz_ref_obj, now[3], d;
        const uint8_t *m = (const uint8_t *)xbox_GetMemoryOffset();
        if (o >= 0x10000u && o < 0x4000000u - 0x3500u) {
            now[0] = *(const volatile uint32_t *)(m + o + 0x3468);
            now[1] = *(const volatile uint32_t *)(m + o + 0x3480);
            now[2] = *(const volatile uint32_t *)(m + o + 0x346C);
            if (memcmp(now, last, sizeof now)) {
                fprintf(stderr, "[REF] flip %u: state %u, kept anim %X (%u)\n", (unsigned)g.flips, (unsigned)now[0],
                        (unsigned)now[1], (unsigned)now[2]);
                memcpy(last, now, sizeof now);
            }
            {   /* for 45 flips after the drop starts (recomp_manual.c sets g_hitz_ref_follow at move C): his
                 * position and his two newest animation slots (+0x70 playing, +0x74 the one before), which
                 * hold the animation clock; a bad drop freezes his pose while he slides off */
                extern volatile int g_hitz_ref_follow;
                if (g_hitz_ref_follow > 0) {
                    int k;
                    g_hitz_ref_follow--;
                    fprintf(stderr, "[REF] f%u pos %.3f %.3f %.3f  3360 %08X %08X |", (unsigned)g.flips,
                            *(const volatile float *)(m + o + 0x14), *(const volatile float *)(m + o + 0x18),
                            *(const volatile float *)(m + o + 0x1C), *(const volatile uint32_t *)(m + o + 0x3360),
                            *(const volatile uint32_t *)(m + o + 0x3364));
                    {   /* his position = base point ([ctrl +0x150] +0x30) + root bone offset (pose buffer ctrl
                         * +0x1290, bone 1 of the current half +0x22E4), ctrl = obj +0x60 (sub_00089530) */
                        uint32_t c = o + 0x60, nb = *(const volatile uint32_t *)(m + c + 0x150);
                        uint32_t half = *(const volatile uint32_t *)(m + c + 0x22E4);
                        uint32_t rb = c + 0x1290 + ((half * 0x21u + 1u) << 6);
                        if (nb >= 0x10000u && nb < 0x4000000u && half < 2)
                            fprintf(stderr, " base %.3f %.3f %.3f root %.3f %.3f %.3f |",
                                    *(const volatile float *)(m + nb + 0x30), *(const volatile float *)(m + nb + 0x34),
                                    *(const volatile float *)(m + nb + 0x38), *(const volatile float *)(m + rb),
                                    *(const volatile float *)(m + rb + 4), *(const volatile float *)(m + rb + 8));
                    }
                    for (k = 0; k < 2; k++) {
                        uint32_t s = *(const volatile uint32_t *)(m + o + 0x70 + 4 * k), i;
                        if (s < 0x10000u || s >= 0x4000000u - 0x40u) { fprintf(stderr, " -"); continue; }
                        fprintf(stderr, " %08X:%02X", (unsigned)*(const volatile uint32_t *)(m + s + 8),
                                (unsigned)m[s]);
                        for (i = 0x0C; i <= 0x30; i += 4) fprintf(stderr, " %g", (double)*(const volatile float *)(m + s + i));
                        fprintf(stderr, " |");
                    }
                    fprintf(stderr, "\n");
                }
            }
        }
        d = s_refcap_count && s_refcap[(s_refcap_head + REFCAP_N - 1) % REFCAP_N].flip == g.flips;
        if (d != drawn) {
            fprintf(stderr, "[REF] flip %u: %s\n", (unsigned)g.flips, d ? "drawn" : "no longer drawn");
            drawn = d;
        }
    }
    if (at == -2) { const char *e = getenv("RECOMP_BUGCAP_AT"); at = e ? atoi(e) : -1; }
    if (at >= 0 && g.flips == (uint32_t)at) s_bugcap_req = 1;
    {   /* The frame ring behind F12's bug report (hitz_report.c): the last frames kept on the GPU, small (a mip of the
           frame, made by GenerateMips on a copy: no shader pass, the game's state untouched). By default every other frame,
           150 of them (5 seconds), at most 540 lines tall; none when the tester keys are off (dev_keys). RECOMP_BUGCAP_RING=<n> (up to 600,
           developers): every frame, half size, and F12 also writes them as ring_*.bmp beside the old bug capture, to catch a
           one-frame fault (the ice blink) with a press within n / 60 seconds. */
        static int rn = -1, head, have, stride = 2, lvl = 1, dev;
        static ID3D11Texture2D *ring[600], *mipt;
        static ID3D11ShaderResourceView *mips;
        static uint32_t ring_flip[600], rw, rh;
        static DXGI_FORMAT rf;
        D3D11_TEXTURE2D_DESC td;
        if (rn < 0) {
            const char *e = getenv("RECOMP_BUGCAP_RING");
            dev = e != NULL;
            rn = e ? atoi(e) : dev_keys() ? 150 : 0;
            if (dev) stride = 1;
            if (rn > 600) rn = 600;
            if (rn < 0) rn = 0;
        }
        if (rn && best && best->tex) {
            int i;
            ID3D11Texture2D_GetDesc(best->tex, &td);
            if (td.Width != rw || td.Height != rh || td.Format != rf || td.SampleDesc.Count != 1) {
                for (i = 0; i < rn; i++) if (ring[i]) { ID3D11Texture2D_Release(ring[i]); ring[i] = NULL; }
                if (mips) { ID3D11ShaderResourceView_Release(mips); mips = NULL; }
                if (mipt) { ID3D11Texture2D_Release(mipt); mipt = NULL; }
                head = have = 0; rw = td.Width; rh = td.Height; rf = td.Format;
                lvl = 1;                                 /* half size; the report's frames at most 540 lines */
                while (!dev && lvl < 6 && (td.Height >> lvl) > 540u) lvl++;
            }
            if (td.SampleDesc.Count == 1 && td.Width >= 2 && td.Height >= 2) {
                if (!mipt) {   /* the frame's copy with a half-size mip */
                    D3D11_TEXTURE2D_DESC md = td;
                    D3D11_SHADER_RESOURCE_VIEW_DESC sd;
                    md.MipLevels = (UINT)lvl + 1; md.Usage = D3D11_USAGE_DEFAULT; md.CPUAccessFlags = 0;
                    md.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE; md.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
                    memset(&sd, 0, sizeof sd);
                    sd.Format = td.Format == DXGI_FORMAT_B8G8R8A8_TYPELESS ? DXGI_FORMAT_B8G8R8A8_UNORM
                              : td.Format == DXGI_FORMAT_R8G8B8A8_TYPELESS ? DXGI_FORMAT_R8G8B8A8_UNORM : td.Format;
                    sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D; sd.Texture2D.MipLevels = (UINT)lvl + 1;
                    if (FAILED(ID3D11Device_CreateTexture2D(g.dev, &md, NULL, &mipt))) mipt = NULL;
                    else if (FAILED(ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)mipt, &sd, &mips))) {
                        ID3D11Texture2D_Release(mipt); mipt = NULL; mips = NULL;
                    }
                }
                if (mipt && !ring[head]) {
                    D3D11_TEXTURE2D_DESC hd = td;
                    hd.Width = td.Width >> lvl; hd.Height = td.Height >> lvl; hd.MipLevels = 1;
                    if (!hd.Width) hd.Width = 1;
                    if (!hd.Height) hd.Height = 1;
                    hd.Usage = D3D11_USAGE_DEFAULT; hd.BindFlags = 0; hd.CPUAccessFlags = 0; hd.MiscFlags = 0;
                    if (FAILED(ID3D11Device_CreateTexture2D(g.dev, &hd, NULL, &ring[head]))) ring[head] = NULL;
                }
                if (mipt && ring[head] && (g.flips % (uint32_t)stride) == 0) {
                    batch_flush();
                    ID3D11DeviceContext_CopySubresourceRegion(g.ctx, (ID3D11Resource *)mipt, 0, 0, 0, 0, (ID3D11Resource *)best->tex, 0, NULL);
                    ID3D11DeviceContext_GenerateMips(g.ctx, mips);
                    ID3D11DeviceContext_CopySubresourceRegion(g.ctx, (ID3D11Resource *)ring[head], 0, 0, 0, 0, (ID3D11Resource *)mipt, (UINT)lvl, NULL);
                    ring_flip[head] = g.flips;
                    head = (head + 1) % rn;
                    if (have < rn) have++;
                }
            }
        }
        if (dev && rn && s_bugcap_req && have && hitz_base_a(base, sizeof base) && strlen(base) <= MAX_PATH - 64) {
            const char *keep = g.dump_prefix;
            int i;
            GetLocalTime(&st);
            snprintf(path, sizeof path, "%s\\NHLHitz2003\\bugcap", base);
            CreateDirectoryA(path, NULL);
            snprintf(path, sizeof path, "%s\\NHLHitz2003\\bugcap\\%04u%02u%02u-%02u%02u%02u-ring", base, st.wYear, st.wMonth,
                     st.wDay, st.wHour, st.wMinute, st.wSecond);
            CreateDirectoryA(path, NULL);
            g.dump_prefix = "";
            for (i = 0; i < have; i++) {
                int k = (head - have + i + rn) % rn;
                char nm[MAX_PATH + 96];
                snprintf(nm, sizeof nm, "%s\\ring_%03d_f%u", path, i, (unsigned)ring_flip[k]);
                if (ring[k]) dump_tex(ring[k], nm, 0);
            }
            g.dump_prefix = keep;
            fprintf(stderr, "[BUGCAP] flip %u: the last %d frames saved to %s\n", (unsigned)g.flips, have, path);
        }
        if (s_bugcap_req && !hitz_report_busy()) {   /* the tester's report: everything read back now, packed by a worker */
            HitzReport *r = (HitzReport *)calloc(1, sizeof *r);
            int i, got = 0;
            if (r && have) r->frames = (HitzReportPic *)calloc((size_t)have, sizeof *r->frames);
            for (i = 0; r && r->frames && i < have; i++) {
                int k = (head - have + i + rn) % rn;
                if (ring[k] && (r->frames[got].px = tex_read_px(ring[k], &r->frames[got].w, &r->frames[got].h)) != NULL) got++;
            }
            if (r) {
                r->nframes = got;
                if (best && best->tex) r->shot.px = tex_read_px(best->tex, &r->shot.w, &r->shot.h);
                r->ram_n = 64u * 1024 * 1024;
                if ((r->ram = (uint8_t *)malloc(r->ram_n)) != NULL) ram_copy(r->ram); else r->ram_n = 0;
                r->flip = g.flips;
                GetLocalTime(&r->st);
                fprintf(stderr, "[REPORT] flip %u: %d frames, the frame and RAM read; packing\n", (unsigned)g.flips, got);
                hitz_report_submit(r);
            }
        }
    }
    if (!InterlockedExchange(&s_bugcap_req, 0)) return;
    if (!getenv("RECOMP_BUGCAP_RING") && at < 0) return;   /* the old capture folder: for developers (the report has it all) */
    if (!hitz_base_a(base, sizeof base) || strlen(base) > MAX_PATH - 64) return;
    GetLocalTime(&st);
    snprintf(path, sizeof path, "%s\\NHLHitz2003\\bugcap", base);
    CreateDirectoryA(path, NULL);
    snprintf(s_bugcap_dir, sizeof s_bugcap_dir, "%s\\%04u%02u%02u-%02u%02u%02u", path, st.wYear, st.wMonth, st.wDay,
             st.wHour, st.wMinute, st.wSecond);
    CreateDirectoryA(s_bugcap_dir, NULL);
    snprintf(path, sizeof path, "%s\\ref_ring.bin", s_bugcap_dir);
    {
        FILE *f = fopen(path, "wb");
        if (f) {
            uint32_t hdr[4] = { 0x31434652u, s_refcap_count, (uint32_t)sizeof(RefCapEnt), g.flips }, i;
            fwrite(hdr, 4, 4, f);
            for (i = 0; i < s_refcap_count; i++)
                fwrite(&s_refcap[(s_refcap_head + REFCAP_N - s_refcap_count + i) % REFCAP_N], sizeof(RefCapEnt), 1, f);
            fclose(f);
        }
    }
    snprintf(path, sizeof path, "%s\\ram.bin", s_bugcap_dir);
    bugcap_ram(path);
    if (best) {
        const char *keep = g.dump_prefix;
        snprintf(path, sizeof path, "%s\\frame", s_bugcap_dir);
        g.dump_prefix = "";
        dump_tex(best->tex, path, 0);
        g.dump_prefix = keep;
    }
    s_bugcap_mesh_flip = g.flips + 1;
    fprintf(stderr, "[BUGCAP] flip %u: %u ref draws, RAM and the frame saved to %s\n", (unsigned)g.flips,
            (unsigned)s_refcap_count, s_bugcap_dir);
}

/* RECOMP_MESH_DUMP=<dir>: every RECOMP_MESH_EVERY-th frame (default 120), write each GPU-vertex-program
 * draw's whole data block -- constants, attribute descriptors, indices, raw vertices -- with its
 * textures' keys (mod_tex_key) to <dir>/mesh_<flip>_<n>.bin: 'MSH1', flip, draw n, nidx, block bytes,
 * fixed_function, tex_valid bits, 4 x u64 keys, then the block (layout in nv2a_pbx.h). At most
 * RECOMP_MESH_FRAMES frames (default 30). The Mod Studio reads the game's models and their placement
 * from it (scripts/modstudio/meshdump.py). Diagnostic, off by default. */
/* RECOMP_SKEL_DUMP=<file> (+ RECOMP_SKEL_FROM=<flip>, RECOMP_SKEL_FRAMES=<n>, default 600): every bone
 * palette the vertex programs are given, once per run of draws that share it: flip, draw number, index
 * count, the first texture's key (u64), constants 96..191, the guest's view and projection matrices.
 * How the ice wear learned the skaters' feet. Diagnostic, off by default. */
static void skel_dump(const Nv2aBatchExt *x, const Nv2aGpuVs *gv)
{
    static int init, from, frames_max = 600, frames;
    static FILE *f;
    static uint32_t cur_flip = 0xFFFFFFFFu, n;
    static float last[84 * 4];
    if (!init) {
        const char *e;
        init = 1;
        if ((e = getenv("RECOMP_SKEL_DUMP"))) f = fopen(e, "wb");
        if ((e = getenv("RECOMP_SKEL_FROM"))) from = atoi(e);
        if ((e = getenv("RECOMP_SKEL_FRAMES")) && atoi(e) > 0) frames_max = atoi(e);
    }
    if (!f || !gv || !gv->block || gv->block_bytes < 3072) return;
    if (g.flips != cur_flip) { cur_flip = g.flips; n = 0; if ((int)g.flips >= from) frames++; }
    n++;
    if ((int)g.flips < from || frames > frames_max) return;
    if (!memcmp(last, gv->block + 96 * 16, sizeof last)) return;
    memcpy(last, gv->block + 96 * 16, sizeof last);
    {
        uint32_t hdr[4];
        uint64_t key = 0;
        int k;
        const float *gm = (const float *)((uintptr_t)xbox_GetMemoryOffset() + 0x00359720u);
        for (k = 0; k < 4 && !key; k++) if (x->tex_valid[k]) key = mod_tex_key(&x->tex[k]);
        hdr[0] = g.flips; hdr[1] = n - 1; hdr[2] = gv->nidx; hdr[3] = gv->fixed_function;
        fwrite(hdr, 4, 4, f); fwrite(&key, 8, 1, f);
        fwrite(gv->block + 96 * 16, 16, 96, f);
        fwrite(gm, 4, 32, f);
        if (frames == frames_max) fflush(f);
    }
}

/* RECOMP_MESH_ON_CLIP=1: dump only while a Ctrl+Shift+F12 clip records (s_site_clip_on), every
 * RECOMP_MESH_EVERY-th frame -- so a moment the player drives to (a boost trail) is caught.
 * RECOMP_MESH_KEY=<hex>: only the draws with a texture of that key (cheap enough to play). Each file
 * ends with the draw's register-combiner state (Nv2aCombiner, after the block) when it has one. */
static volatile int s_site_clip_on;
static void mesh_dump(const Nv2aBatchExt *x, const Nv2aGpuVs *gv)
{
    static int init, every = 120, frames_max = 30, frames, from, on_clip;
    static uint64_t only_key;
    static const char *dir;
    static uint32_t cur_flip = 0xFFFFFFFFu, n;
    static int active;
    if (!init) {
        const char *e;
        init = 1;
        dir = getenv("RECOMP_MESH_DUMP");
        if ((e = getenv("RECOMP_MESH_EVERY")) && atoi(e) > 0) every = atoi(e);
        if ((e = getenv("RECOMP_MESH_FRAMES")) && atoi(e) > 0) frames_max = atoi(e);
        if ((e = getenv("RECOMP_MESH_FROM")) && atoi(e) > 0) from = atoi(e);
        on_clip = (e = getenv("RECOMP_MESH_ON_CLIP")) && atoi(e) > 0;
        if ((e = getenv("RECOMP_MESH_KEY"))) only_key = _strtoui64(e, NULL, 16);
        if (dir) fprintf(stderr, "[MESH] dumping a frame's draws every %d frames (max %d) to %s\n", every, frames_max, dir);
    }
    if (!dir || !gv || !gv->block) return;
    if (g.flips != cur_flip) {
        cur_flip = g.flips; n = 0;
        active = frames < frames_max && (int)g.flips >= from && (g.flips % (uint32_t)every) == 0 && (!on_clip || s_site_clip_on);
        if (active) frames++;
    }
    if (!active) return;
    {
        char path[512];
        FILE *f;
        uint32_t hdr[7];
        uint64_t keys[4];
        int k;
        snprintf(path, sizeof path, "%s/mesh_%06u_%03u.bin", dir, (unsigned)g.flips, (unsigned)n);
        hdr[0] = 0x3148534Du; hdr[1] = g.flips; hdr[2] = n++; hdr[3] = gv->nidx;
        hdr[4] = gv->block_bytes; hdr[5] = gv->fixed_function; hdr[6] = 0;
        for (k = 0; k < 4; k++) {
            keys[k] = x->tex_valid[k] ? mod_tex_key(&x->tex[k]) : 0;
            if (x->tex_valid[k]) hdr[6] |= 1u << k;
        }
        if (only_key && keys[0] != only_key && keys[1] != only_key && keys[2] != only_key && keys[3] != only_key) return;
        f = fopen(path, "wb");
        if (!f) return;
        fwrite(hdr, 4, 7, f);
        fwrite(keys, 8, 4, f);
        fwrite(gv->block, 1, gv->block_bytes, f);
        if (x->rc) fwrite(x->rc, sizeof *x->rc, 1, f);
        fclose(f);
    }
}

/* The masked transitions stamp the mask's part above a rising level into the depth buffer and draw the held screen where
 * that depth is. But the game's end of scene has turned the depth test and writes off, so the held screen covered
 * everything: half a second of a frozen picture, then a cut. The PS2 version shows the wipes (user, 2026-12-31); whether
 * the Xbox did is not known. Give the two draws the depth they were written for. REPLAY TRANSITIONS
 * ([display] wipes): 1 wipes; 2 a crossfade in their place; 0 the freeze. */
static const Nv2aRenderState *wipe_state(const RenderTarget *r, const Nv2aBatch *b, const Nv2aRenderState *rs)
{
    static Nv2aRenderState w;
    static uint32_t mask_flip = 0xFFFFFFFFu;
    int k = snap_draw(r, b);
    if (!k) return rs;
    if (s_wipes == 2 && k == 2 && rs->alpha_test_enable) {       /* the mask: not drawn */
        w = *rs; w.color_mask = 0; w.depth_write = 0;
        mask_flip = g.flips;
        return &w;
    }
    if (s_wipes == 2 && k == 1 && rs->depth_func == 0x202 && mask_flip == g.flips) {
        /* the mask's level goes 0..255 over half a second; the game's own crossfade takes a quarter */
        uint32_t lv = rs->alpha_ref & 0xFFu, a = lv < 128u ? 255u - 2u * lv : 0u;
        w = *rs; w.depth_test_enable = 0; w.depth_write = 0;
        w.blend_enable = 1; w.blend_eq = 0x8006; w.blend_src = 0x8003; w.blend_dst = 0x8004;   /* by a constant alpha */
        w.blend_color = a << 24;
        return &w;
    }
    if (!s_wipes || !r->dsv || rs->depth_test_enable) return rs;
    if (k == 2 && rs->alpha_test_enable) {
        w = *rs; w.depth_test_enable = 1; w.depth_func = 0x207; w.depth_write = 1; w.color_mask = 0;   /* always */
        mask_flip = g.flips;
        return &w;
    }
    if (k == 1 && rs->depth_func == 0x202 && mask_flip == g.flips) { w = *rs; w.depth_test_enable = 1; return &w; }   /* equal */
    return rs;
}

static void be_draw_impl(const Nv2aSurface *s, const Nv2aBatch *b)
{
    const Nv2aRenderState *rs;
    RenderTarget *r;
    D3D11_VIEWPORT vp;
    D3D11_MAPPED_SUBRESOURCE m;
    DrawConsts dc;
    float bf[4], zscale;
    uint32_t count, bytes, i, stride = (uint32_t)sizeof(Nv2aVertex);
    ID3D11RenderTargetView *rtv;
    UINT off = 0, str = stride;
    ID3D11ShaderResourceView *srv = NULL;
    ID3D11SamplerState *smp = NULL;
    ID3D11ShaderResourceView *nosrv = NULL;
    float isz_w = 0.0f, isz_h = 0.0f;
    const Nv2aBatchExt *x = NULL;
    ID3D11ShaderResourceView *rc_srv[4] = { NULL, NULL, NULL, NULL };
    ID3D11SamplerState *rc_smp[4] = { NULL, NULL, NULL, NULL };
    RcConsts rcc;
    int gpu = 0;                      /* GPU vertex-program batch: no CPU vertices (d3d11_gvs.inc) */

    if (!b || !b->count || !b->state || !init_window_and_device()) return;
    gpu_time_begin();
    {   const Nv2aBatchExt *x0 = nv2a_pbx_current();
        gpu = g.rc_ok && x0 && x0->gpu;
    }
    if (!gpu && !b->vertices) return;
    {   /* RECOMP_DEBUG_HIDE=<file>: live draw hiding for finding what a draw is. The file is re-read
         * about twice a second; tokens separated by spaces/lines: T<hex> hides draws whose stage-0
         * texture is at that guest address, D<a>-<b> hides draws a..b of each frame (0-based,
         * counted like the RECOMP_WS_TRACE log). An empty or missing file hides nothing. */
        static const char *hf = (const char *)-1;
        static uint32_t ntex, tex[64], nrng, rng[32][2], last_read, di, di_flip, hmat;
        const Nv2aBatchExt *xh;
        uint32_t t0 = 0, k, idx;
        if (hf == (const char *)-1) hf = getenv("RECOMP_DEBUG_HIDE");
        if (hf && *hf) {
            if (di_flip != g.flips) { di_flip = (uint32_t)g.flips; di = 0; }
            idx = di++;
            if (g.flips - last_read >= 30u || !last_read) {
                FILE *f = fopen(hf, "r");
                char tok[64];
                last_read = (uint32_t)g.flips | 1u; ntex = nrng = 0; hmat = 0; s_ice_dbg_live = 0;
                if (f) {
                    while (fscanf(f, "%63s", tok) == 1) {
                        unsigned a, c;
                        if ((tok[0] == 'T' || tok[0] == 't') && ntex < 64 && sscanf(tok + 1, "%x", &a) == 1) tex[ntex++] = a;
                        else if ((tok[0] == 'D' || tok[0] == 'd') && nrng < 32 && sscanf(tok + 1, "%u-%u", &a, &c) == 2) { rng[nrng][0] = a; rng[nrng][1] = c; nrng++; }
                        else if ((tok[0] == 'M' || tok[0] == 'm') && sscanf(tok + 1, "%u", &a) == 1 && a < 8) hmat |= 1u << a;
                        else if ((tok[0] == 'I' || tok[0] == 'i') && sscanf(tok + 1, "%u", &a) == 1) s_ice_dbg_live = (int)a;
                    }
                    fclose(f);
                }
            }
            xh = nv2a_pbx_current();
            if (xh && xh->tex_valid[0]) t0 = xh->tex[0].offset;
            else if (b->texture) t0 = b->texture->offset;
            for (k = 0; k < ntex; k++) if (t0 == tex[k]) return;
            for (k = 0; k < nrng; k++) if (idx >= rng[k][0] && idx <= rng[k][1]) return;
            if (hmat && (hmat >> tex_mat(xh && xh->tex_valid[0] ? &xh->tex[0] : b->texture) & 1u)) return;
        }
    }
    {   /* RECOMP_D3D11_DLOG=<fromflip>,<toflip>: diagnostic. On dump flips (flips % dump_every == 0) in [fromflip,toflip) print every draw of the frame (index counted before any bisect drop): target, count, textures, blend, depth, combiner. */
        static int don = -1; static uint32_t dl0, dl1, dlast = 0xFFFFFFFFu, ddi;
        if (don < 0) {
            const char *e = getenv("RECOMP_D3D11_DLOG"); unsigned a = 0, c = 0;
            don = (e && sscanf(e, "%u,%u", &a, &c) == 2) ? 1 : 0; dl0 = a; dl1 = c;
        }
        if ((don && g.dump_every) || s_ws_trace_flip) {
            uint32_t di2;
            if (g.flips != dlast) { dlast = (uint32_t)g.flips; ddi = 0; }
            di2 = ddi++;
            if ((s_ws_trace_flip && g.flips == s_ws_trace_flip) || (don && (g.flips % g.dump_every) == 0 && g.flips >= dl0 && g.flips < dl1)) {
                const Nv2aBatchExt *xd = nv2a_pbx_current();
                const Nv2aRenderState *rd = b->state;
                int st;
                fprintf(stderr, "[DLOG] f %u d %u rt %08X %ux%u n %u gpu %d bl %u %X/%X eq %X bc %08X z %u/%X/%u at %u/%X/%u cm %X | t", (unsigned)g.flips, di2, s->color_va, s->width, s->height, b->count, gpu,
                        rd->blend_enable, rd->blend_src, rd->blend_dst, rd->blend_eq, rd->blend_color, rd->depth_test_enable, rd->depth_func, rd->depth_write,
                        rd->alpha_test_enable, rd->alpha_func, rd->alpha_ref, rd->color_mask);
                if (b->texture) fprintf(stderr, " T%08X/%ux%u/%02X", b->texture->offset, b->texture->width, b->texture->height, b->texture->color);
                fprintf(stderr, " mat %d", tex_mat(xd && xd->tex_valid[0] ? &xd->tex[0] : b->texture));
                if (xd) for (st = 0; st < 4; st++) if (xd->tex_valid[st]) fprintf(stderr, " %d:%08X/%ux%u/%02X", st, xd->tex[st].offset, xd->tex[st].width, xd->tex[st].height, xd->tex[st].color);
                if (xd && xd->rc) {
                    const Nv2aCombiner *rcd = xd->rc;
                    fprintf(stderr, " | rc ctl %08X prog %05X fin %08X %08X fc %08X %08X", rcd->control, rcd->stage_program, rcd->final0, rcd->final1, rcd->final_c0, rcd->final_c1);
                    for (st = 0; st < (int)(rcd->control & 0xFF) && st < 8; st++)
                        fprintf(stderr, " | s%d %08X %08X %08X %08X c %08X %08X", st, rcd->color_icw[st], rcd->alpha_icw[st], rcd->color_ocw[st], rcd->alpha_ocw[st], rcd->factor0[st], rcd->factor1[st]);
                }
                if (xd && xd->gpu) {   /* widescreen: which program drew it, and where attribute 0 (the input position) lies */
                    const Nv2aGpuVs *gv = xd->gpu;
                    const uint32_t *ad = (const uint32_t *)(gv->block + GVS_OFF_ATTR);
                    fprintf(stderr, " | vp %08X ff %u ns %u nidx %u", gv->hash, gv->fixed_function, gv->nslots, gv->nidx);
                    if (!ad[3] && (ad[2] & 255u) == 2u && (ad[2] >> 8) >= 2u && gv->block_bytes) {
                        const uint32_t *ix = (const uint32_t *)(gv->block + GVS_OFF_IDX);
                        float lx = 1e30f, hx = -1e30f, ly = 1e30f, hy = -1e30f, lw = 1e30f, hw = -1e30f;
                        uint32_t k, n = gv->nidx < 4096u ? gv->nidx : 4096u, sz = ad[2] >> 8;
                        for (k = 0; k < n; k++) {
                            uint64_t a = (uint64_t)ad[0] + (uint64_t)ix[k] * ad[1];
                            float p[4] = { 0, 0, 0, 1 };
                            if (a + sz * 4u > gv->block_bytes) break;
                            memcpy(p, gv->block + a, sz * 4u);
                            if (p[0] < lx) lx = p[0]; if (p[0] > hx) hx = p[0];
                            if (p[1] < ly) ly = p[1]; if (p[1] > hy) hy = p[1];
                            if (p[3] < lw) lw = p[3]; if (p[3] > hw) hw = p[3];
                        }
                        fprintf(stderr, " a0 x %.1f..%.1f y %.1f..%.1f w %.3g..%.3g", lx, hx, ly, hy, lw, hw);
                    } else fprintf(stderr, " a0 type %u", ad[2]);
                    {   /* attribute 3 (diffuse): descriptor, immediate value, first fetched dword */
                        const float *im = (const float *)(gv->block + GVS_OFF_IMM) + 3 * 4;
                        fprintf(stderr, " | a3 %X/%u/%X/%u imm %.3g,%.3g,%.3g,%.3g", ad[12], ad[13], ad[14], ad[15], im[0], im[1], im[2], im[3]);
                        if (!ad[15] && gv->nidx && (uint64_t)ad[12] + 4u <= gv->block_bytes) {
                            uint32_t dv; memcpy(&dv, gv->block + ad[12], 4); fprintf(stderr, " v %08X", dv);
                        }
                    }
                }
                if (b->vertices) fprintf(stderr, " | v0 %.1f,%.1f z %g diff %08X", b->vertices[0].x, b->vertices[0].y, b->vertices[0].z, (unsigned)b->vertices[0].diffuse);
                if (b->vertices) { uint32_t vi, mx[4] = {0, 0, 0, 0}; for (vi = 0; vi < b->count; vi++) { uint32_t dv = (uint32_t)b->vertices[vi].diffuse; int k; for (k = 0; k < 4; k++) if (((dv >> (8 * k)) & 0xFF) > mx[k]) mx[k] = (dv >> (8 * k)) & 0xFF; } fprintf(stderr, " dmax %02X%02X%02X%02X", mx[3], mx[2], mx[1], mx[0]); }
                fputc(10, stderr);
            }
        }
    }
    {   /* RECOMP_D3D11_SKIPSCHED=<chunk>: bisect aid. Per dump interval k=(flips/dump_every)%9, drop the frame's draws [k*chunk,(k+1)*chunk) (k=8: none). */
        static int chunk = -1;
        if (chunk < 0) chunk = getenv("RECOMP_D3D11_SKIPSCHED") ? atoi(getenv("RECOMP_D3D11_SKIPSCHED")) : 0;
        if (chunk > 0 && g.dump_every) {
            uint32_t seg = (g.flips / g.dump_every) % 9, di = s_sched_di++;
            static uint32_t base = 0xFFFFFFFFu;
            if (base == 0xFFFFFFFFu) base = getenv("RECOMP_D3D11_SKIPBASE") ? (uint32_t)atoi(getenv("RECOMP_D3D11_SKIPBASE")) : 0;
            if (seg < 8 && di >= base + seg * (uint32_t)chunk && di < base + (seg + 1) * (uint32_t)chunk) return;
        }
    }
    {   /* RECOMP_D3D11_CUTOFF=<start>,<step>: bisect aid. Per dump interval seg=(flips/dump_every)%9 (seg<8) drop every draw of the frame with index >= start+seg*step, so the picture shows the frame up to that draw (seg 8: nothing dropped). */
        static int con = -1; static uint32_t cs, cst, lastflip = 0xFFFFFFFFu, cdi;
        if (con < 0) {
            const char *e = getenv("RECOMP_D3D11_CUTOFF"); unsigned a = 0, st2 = 0;
            con = (e && sscanf(e, "%u,%u", &a, &st2) == 2) ? 1 : 0; cs = a; cst = st2;
        }
        if (con && g.dump_every) {
            uint32_t seg = (g.flips / g.dump_every) % 9, di;
            if (g.flips != lastflip) { lastflip = (uint32_t)g.flips; cdi = 0; }
            di = cdi++;
            if (seg < 8 && di >= cs + seg * cst) return;
        }
    }
    {   /* RECOMP_D3D11_SKIPTEX=<hex>[,<hex>...]: experiment, drop draws that sample these texture offsets */
        static uint32_t sk[8]; static int nsk = -1;
        if (nsk < 0) {
            const char *e = getenv("RECOMP_D3D11_SKIPTEX");
            nsk = 0;
            while (e && *e && nsk < 8) { char *end; sk[nsk++] = (uint32_t)strtoul(e, &end, 16); if (end == e) { nsk--; break; } e = (*end == ',') ? end + 1 : end; }
        }
        if (nsk) {
            const Nv2aBatchExt *x1 = nv2a_pbx_current();
            int k, st, hit = 0, k0 = 0, k1 = nsk;
            static int rot = -1;
            if (rot < 0) rot = getenv("RECOMP_D3D11_SKIPROT") ? atoi(getenv("RECOMP_D3D11_SKIPROT")) : 0;
            if (rot && g.dump_every) {   /* SKIPROT=1: per dump interval kk=(flips/dump_every)%(nsk+1) drop only draws sampling sk[kk] (kk==nsk: none) */
                int kk = (int)((g.flips / g.dump_every) % (uint32_t)(nsk + 1));
                k0 = kk; k1 = kk + 1;
                if (kk >= nsk) k1 = k0;
            }
            for (k = k0; k < k1 && !hit; k++) {
                if (b->texture && b->texture->offset == sk[k]) hit = 1;
                if (x1) for (st = 0; st < 4; st++) if (x1->tex_valid[st] && x1->tex[st].offset == sk[k]) hit = 1;
            }
            {   /* RECOMP_D3D11_SKIPTEX_ADD=1: only drop additive (ONE/ONE) draws */
                static int oa = -1;
                if (oa < 0) oa = getenv("RECOMP_D3D11_SKIPTEX_ADD") && getenv("RECOMP_D3D11_SKIPTEX_ADD")[0] == '1';
                if (hit && oa && !(b->state->blend_enable && b->state->blend_src == 1 && b->state->blend_dst == 1)) hit = 0;
            }
            if (hit) { static int nh; if (nh++ < 5) fprintf(stderr, "[D3D11] SKIPTEX dropped draw (flip %u)\n", (unsigned)g.flips); return; }
        }
    }
    rs = b->state;
    {   /* RECOMP_D3D11_VTXLOG=<hex>: diagnostic, log the CPU-transformed vertices of draws sampling this texture offset: all with a screen bbox over 150 px, plus the first 5 */
        static uint32_t vt = 1; static int nl;
        if (vt == 1) { const char *e = getenv("RECOMP_D3D11_VTXLOG"); vt = e ? (uint32_t)strtoul(e, NULL, 16) : 0; }
        if (vt && b->texture && b->texture->offset == vt && b->vertices && nl < 6000 && g.dump_every && (g.flips % g.dump_every) == 0) {
            uint32_t q, n = b->count - b->count % 3; float x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f, w0 = 1e30f, w1 = -1e30f, z0 = 1e30f, z1 = -1e30f;
            for (q = 0; q < n; q++) {
                const Nv2aVertex *v = &b->vertices[q];
                if (v->x < x0) x0 = v->x; if (v->x > x1) x1 = v->x;
                if (v->y < y0) y0 = v->y; if (v->y > y1) y1 = v->y;
                if (v->rhw < w0) w0 = v->rhw; if (v->rhw > w1) w1 = v->rhw;
                if (v->z < z0) z0 = v->z; if (v->z > z1) z1 = v->z;
            }
            {
                nl++;
                fprintf(stderr, "[D3D11] VTXLOG flip %u n %u bbox x %.1f..%.1f y %.1f..%.1f rhw %g..%g z %g..%g v0 (%.1f,%.1f,%g,%g) diff %08X uv %.1f,%.1f\n", (unsigned)g.flips, n, x0, x1, y0, y1, w0, w1, z0, z1,
                        b->vertices[0].x, b->vertices[0].y, b->vertices[0].z, b->vertices[0].rhw, (unsigned)b->vertices[0].diffuse, b->vertices[0].u, b->vertices[0].v);
                { uint32_t m2; fprintf(stderr, "[D3D11] VTXLOG   cols"); for (m2 = 0; m2 < n && m2 < 12; m2++) fprintf(stderr, " %08X@(%.0f,%.0f,%.3f)", (unsigned)b->vertices[m2].diffuse, b->vertices[m2].x, b->vertices[m2].y, b->vertices[m2].rhw); fputc(10, stderr); }
            }
        }
    }
    {   /* RECOMP_D3D11_SKIPADD=1|2: experiment, drop purely additive (ONE,ONE) draws; 2 = only when (flips/dump_every) is odd, for A/B in one run */
        static int sa = -1;
        if (sa < 0) sa = getenv("RECOMP_D3D11_SKIPADD") ? atoi(getenv("RECOMP_D3D11_SKIPADD")) : 0;
        if (sa && rs->blend_enable && rs->blend_src == 1 && rs->blend_dst == 1 &&
            (sa == 1 || (g.dump_every && ((g.flips / g.dump_every) & 1)))) {
            static int nhit; if (nhit < 5 || (++nhit % 20000) == 0) fprintf(stderr, "[D3D11] SKIPADD dropped draw (flip %u, %ux%u)\n", (unsigned)g.flips, 0u, 0u);
            nhit++; return;
        }
    }
    if (s_scale_applied != s_scale || s_msaa_applied != s_msaa || s_wsx_applied != s_wsx_want) rt_reset_all();
    tex_flush_if_changed();
    r = get_rt(s, surface_color_format());
    if (!r) return;
    r->uses++;
    ensure_depth(r, rs);
    ssao_note_draw(r, b, rs, gpu);       /* ambient occlusion before the first 2D draw */
    rs = wipe_state(r, b, rs);
    if (clips_hide(r, b, rs, gpu)) return;   /* a clip render without the display over the picture */
    refl_plain(r, b, rs);                /* contact: the bare ice, after the plain ice draws */
    s_rf_draw = refl_draw(r, b, rs);     /* soft reflections: the translucent ice layer */
    if (s_rf_draw) { int gpr = s_rf_flip != g.flips; if (gpr) gp_mark(GP_REFL, 0); refl_prepass(r, (rs->depth_max > 1.0f) ? 1.0f / rs->depth_max : 1.0f); if (gpr) gp_mark(GP_REFL, 1); if (!s_rblur || !s_rf_srv) s_rf_draw = 0; }
    {
        const Nv2aBatchExt *xm = gpu ? nv2a_pbx_current() : NULL;
        int ok = !s_ao_done && rs->depth_test_enable && !rs->stencil_enable && r->w >= 600;
        s_ao_mark = 0;
        if (ok && (s_ssao || s_sheen || s_scratches || s_wear) && xm && xm->gpu && !xm->gpu->fixed_function && rs->depth_write)
            s_ao_mark = 0x80;                                      /* a player model */
        else if (ok && (s_sheen || s_scratches || s_wear)) {
            const Nv2aBatchExt *xi = nv2a_pbx_current();
            if (tex_mat(xi && xi->tex_valid[0] ? &xi->tex[0] : b->texture) == 1) {
                /* the view of this ice draw. The draw's own constants have it (fixed function: rows 4..6 are
                 * the model-view, 3 x 4, and the ice's model is the world); the guest's view at 0x359760 is
                 * the same on most frames but blank on the frame of a camera cut (a faceoff, a replay), and
                 * without a view the ice lost its marks for that frame: it blinked */
                volatile const float *gv = (volatile const float *)((uintptr_t)xbox_GetMemoryOffset() + 0x00359760u);
                float vv[16], cz, n0, pp[3] = { 0, 0, 0 };
                int i, j, pp_ok = 0;
                for (i = 0; i < 16; i++) vv[i] = gv[i];
                if (xi && xi->gpu && xi->gpu->fixed_function && xi->gpu->block && xi->gpu->block_bytes >= 7u * 16u) {
                    float c[12];
                    memcpy(c, xi->gpu->block + 4 * 16, sizeof c);
                    n0 = c[0] * c[0] + c[1] * c[1] + c[2] * c[2];
                    if (n0 > 0.9f && n0 < 1.1f) {                  /* a plain rotation: the view */
                        for (j = 0; j < 3; j++) { for (i = 0; i < 3; i++) vv[i * 4 + j] = c[j * 4 + i]; vv[12 + j] = c[j * 4 + 3]; }
                        vv[3] = vv[7] = vv[11] = 0.0f; vv[15] = 1.0f;
                        {   /* and its projection, from the composite (rows 0..3: screen x, y, z and w; x is
                             * a x view-x + b x w, a = half the viewport x P00, b = its centre = the same half) */
                            float q[16], ax, bx, ay, by;
                            memcpy(q, xi->gpu->block, sizeof q);
                            ax = q[0] * c[0] + q[1] * c[1] + q[2] * c[2];  bx = q[0] * c[8] + q[1] * c[9] + q[2] * c[10];
                            ay = q[4] * c[4] + q[5] * c[5] + q[6] * c[6];  by = q[4] * c[8] + q[5] * c[9] + q[6] * c[10];
                            if (fabsf(ax) > 1.0f && fabsf(ay) > 1.0f && bx > 1.0f && by > 1.0f) {
                                pp[0] = bx / fabsf(ax); pp[1] = by / fabsf(ay); pp[2] = q[15] - c[11]; pp_ok = 1;
                            }
                        }
                    }
                }
                cz = -(vv[12] * vv[8] + vv[13] * vv[9] + vv[14] * vv[10]);   /* camera height (world z) */
                s_ao_mark = 0x40;                                  /* the ice */
                if (!s_ice_v_ok && cz > 0.0f) {
                    for (i = 0; i < 16; i++) s_ice_v[i] = vv[i];
                    s_ice_v_ok = 1; s_ice_v_flip = g.flips;
                    s_ice_p_ok = pp_ok; s_ice_p[0] = pp[0]; s_ice_p[1] = pp[1]; s_ice_p[2] = pp[2];
                }
            }
        }
        if (r->w >= 600 && rs->depth_test_enable) {   /* the textures of this frame's 3D draws (the blink log lists them) */
            const Nv2aBatchExt *xt = nv2a_pbx_current();
            const Nv2aTexture *tt = xt && xt->tex_valid[0] ? &xt->tex[0] : b->texture;
            int cur = g.flips & 1, q;
            if (s_dt_flip[cur] != g.flips) { s_dt_flip[cur] = g.flips; s_dt_n[cur] = 0; }
            if (tt) {
                for (q = 0; q < s_dt_n[cur]; q++)
                    if (s_dt[cur][q].off == tt->offset && s_dt[cur][q].w == tt->width && s_dt[cur][q].h == tt->height) { s_dt[cur][q].n++; break; }
                if (q == s_dt_n[cur] && q < 48) {
                    s_dt[cur][q].off = tt->offset; s_dt[cur][q].w = (uint16_t)tt->width; s_dt[cur][q].h = (uint16_t)tt->height;
                    s_dt[cur][q].fmt = (uint8_t)tt->color; s_dt[cur][q].mat = (uint8_t)tex_mat(tt); s_dt[cur][q].n = 1;
                    s_dt_n[cur]++;
                }
            }
        }
        if (!s_ice_v_ok && (s_scratches || s_wear) && r->w >= 600) {      /* why the ice gave no view (the blink log) */
            const Nv2aBatchExt *xi = nv2a_pbx_current();
            if (tex_mat(xi && xi->tex_valid[0] ? &xi->tex[0] : b->texture) == 1) {
                volatile const float *gv = (volatile const float *)((uintptr_t)xbox_GetMemoryOffset() + 0x00359760u);
                if (s_mk_dflip != g.flips) { s_mk_dflip = g.flips; s_mk_dn = 0; }
                s_mk_dn++;
                s_mk_dbits = (s_ao_done ? 1u : 0u) | (rs->depth_test_enable ? 2u : 0u) | (rs->stencil_enable ? 4u : 0u)
                           | (xm && xm->gpu && !xm->gpu->fixed_function ? 8u : 0u) | (rs->depth_write ? 16u : 0u);
                s_mk_dcz = -(gv[12] * gv[8] + gv[13] * gv[9] + gv[14] * gv[10]);
            }
        }
    }

    count = b->count - b->count % 3;
    if (count > (VB_BYTES / stride) / 3 * 3) count = (VB_BYTES / stride) / 3 * 3;
    if (!count) return;
    bytes = count * stride;

    /* z as the title produced it: scaled to 0..1 by the clip range's top. */
    zscale = (rs->depth_max > 1.0f) ? 1.0f / rs->depth_max : 1.0f;
    if (g.log && g.zlog < 16 && !gpu) {
        float zmin = 1e30f, zmax = -1e30f;
        for (i = 0; i < count; i++) {
            if (b->vertices[i].z < zmin) zmin = b->vertices[i].z;
            if (b->vertices[i].z > zmax) zmax = b->vertices[i].z;
        }
        logf_("batch %u verts: z %.3f..%.3f clip %.3f..%.3f ztest %u func 0x%X zwrite %u zeta 0x%08X blend %u (0x%X,0x%X) tex %s\n",
              count, zmin, zmax, rs->depth_min, rs->depth_max, rs->depth_test_enable,
              rs->depth_func, rs->depth_write, rs->zeta_va, rs->blend_enable, rs->blend_src,
              rs->blend_dst, b->texture ? "yes" : "no");
        g.zlog++;
    }

    if (!gpu) {
    if (g.vb_off + bytes > VB_BYTES) g.vb_off = 0, i = D3D11_MAP_WRITE_DISCARD;
    else i = g.vb_off ? D3D11_MAP_WRITE_NO_OVERWRITE : D3D11_MAP_WRITE_DISCARD;
    if (FAILED(batch_map(g.ctx, (ID3D11Resource *)g.vb, 0, (D3D11_MAP)i, 0, &m))) return;
    memcpy((uint8_t *)m.pData + g.vb_off, b->vertices, bytes);
    ID3D11DeviceContext_Unmap(g.ctx, (ID3D11Resource *)g.vb, 0);
    }

    if (b->texture) {
        RenderTarget *src = NULL;
        srv = rt_as_texture(b->texture, &src);
        if (src == r) srv = NULL;
        if (!srv && !src) srv = zeta_as_texture(b->texture);
        if (!srv && !src) {
            TexEntry *e = get_texture(b->texture);
            if (e) srv = s_kit_black ? s_kit_black : e->srv;
        }
        if (srv) {
            smp = get_sampler(b->texture);
            isz_w = 1.0f / (float)b->texture->width;
            isz_h = 1.0f / (float)b->texture->height;
        }
    }

    if (g.rc_ok) x = nv2a_pbx_current();
    if (x && (x->ext || x->gpu) && x->rc) {
        static const Nv2aTexture dummy = { 0, 1, 1, 0, 0, 1, 1, 1, 0 };
        const Nv2aCombiner *rc = x->rc;
        uint32_t st, k;
        memset(&rcc, 0, sizeof rcc);
        rcc.hdr[0] = rc->control; rcc.hdr[1] = rc->stage_program;
        rcc.hdr[2] = rc->final0;  rcc.hdr[3] = rc->final1;
        rcc.hdr2[0] = rc->final_c0; rcc.hdr2[1] = rc->final_c1;
        if (clipplane_enabled()) {
            rcc.hdr2[2] = x->clip_plane_mode; rcc.hdr2[3] = 1;
            {   static uint32_t lm = 0xFFFFFFFFu; static int nlog;
                uint32_t cs2;
                for (cs2 = 0; cs2 < 4; cs2++)
                    if (((rc->stage_program >> (cs2 * 5)) & 0x1F) == 5 && (x->clip_plane_mode != lm) && nlog < 8) {
                        lm = x->clip_plane_mode; nlog++;
                        fprintf(stderr, "[D3D11] CLIPPLANE stage %u mode %08X prog %05X (flip %u)\n", cs2, lm, rc->stage_program, (unsigned)g.flips);
                    }
            }
        }
        for (k = 0; k < 4; k++) rcc.fogc[k] = x->fog_color[k];
        for (st = 0; st < 8; st++) {
            rcc.stg[2 * st][0] = rc->color_icw[st]; rcc.stg[2 * st][1] = rc->alpha_icw[st];
            rcc.stg[2 * st][2] = rc->color_ocw[st]; rcc.stg[2 * st][3] = rc->alpha_ocw[st];
            rcc.stg[2 * st + 1][0] = rc->factor0[st]; rcc.stg[2 * st + 1][1] = rc->factor1[st];
        }
        s_rc_cube = 0;
        for (st = 0; st < 4; st++) {
            ID3D11ShaderResourceView *sv = NULL;
            if (x->tex_valid[st] && x->tex_cube[st] && ((rc->stage_program >> (st * 5)) & 0x1F) == 3 && !envmap_off() && rc_reads_stage(rc, st)) {
                sv = cube_as_texture(&x->tex[st]);
                if (sv) s_rc_cube |= 1u << st;
            }
            if (x->tex_valid[st] && !x->tex_cube[st] && ((rc->stage_program >> (st * 5)) & 0x1F) != 0) {
                RenderTarget *src = NULL;
                sv = rt_as_texture(&x->tex[st], &src);
                if (src == r) sv = NULL;
                if (!sv && !src) sv = zeta_as_texture(&x->tex[st]);
                if (!sv && !src) {
                    TexEntry *e = get_texture(&x->tex[st]);
                    if (e) sv = s_kit_black && !st ? s_kit_black : e->srv;
                }
            }
            if (sv) {
                rc_smp[st] = get_sampler(&x->tex[st]);
                rcc.uvs[st][2] = rc_smp[st] ? 1.0f : 0.0f;
                if (x->tex_sized[st]) { rcc.uvs[st][0] = rcc.uvs[st][1] = 1.0f; }
                else {
                    rcc.uvs[st][0] = 1.0f / (float)x->tex[st].width;
                    rcc.uvs[st][1] = 1.0f / (float)x->tex[st].height;
                }
            }
            if (!sv || !rc_smp[st]) {
                sv = g.white;
                rc_smp[st] = get_sampler(&dummy);
                rcc.uvs[st][0] = rcc.uvs[st][1] = 1.0f; rcc.uvs[st][2] = 0.0f;
            }
            rc_srv[st] = sv;
        }
    } else {
        x = NULL;
    }

    memset(&dc, 0, sizeof dc);
    dc.textured = (srv && smp) ? 1 : 0;
    dc.inv_w = isz_w; dc.inv_h = isz_h;
    dc.surf_w = (float)r->w; dc.surf_h = (float)r->h; dc.zscale = zscale;
    dc.aref = (float)(rs->alpha_ref & 0xFF);
    dc.atest = rs->alpha_test_enable ? 1 : 0;
    dc.afunc = rs->alpha_func & 7u;
    dc.pad1 = ws_squeeze(r, b, x ? x : nv2a_pbx_current(), gpu, &dc.pad2);   /* widescreen: 2D stays 4:3 (pad2: HUD at the edges) */
    dc.wsy_s = s_ws_ysc; dc.wsy_o = s_ws_yoff;
    if (dc.pad1 == 1.0f && dc.wsy_s == 0.0f && snap_draw(r, b)) {
        /* The Xbox's library moves what the game gives in screen units by 0.53125 pixels, nothing on its 480 lines.
           Drawn larger, the held screen left a line of the running scene at the top and the left, and was softened by
           falling between the pixels: put back, it is the last frame pixel for pixel. */
        dc.pad2 = -2.0f * 0.53125f / (float)r->w;
        dc.wsy_s = 1.0f; dc.wsy_o = 2.0f * 0.53125f / (float)r->h;
    }
    {   /* Enhanced ice: constants for ice_post in the combiner pixel shader (cbuffer ICE, b3).
         * Ice is drawn by the fixed-function path; the rink's transform comes from the GPU draws
         * (constants 0-3 and 74) and is reused for the few ice pieces the CPU path transforms. */
        static ID3D11Buffer *ice_cb;
        static float last[32];
        static uint32_t last_flip = 0xFFFFFFFFu;
        const Nv2aBatchExt *xi = x ? x : nv2a_pbx_current();
        const Nv2aTexture *ti = (xi && xi->tex_valid[0]) ? &xi->tex[0] : b->texture;
        float ic[36], rf[4];
        memset(ic, 0, sizeof ic);
        if (s_rf_draw) {                              /* soft reflections: the shader blends */
            ic[24] = (float)rt_phys_w(r->w, r->h); ic[25] = (float)rt_phys_h(r->h);
            ic[32] = 1.0f;                            /* on; contact: 1 + the blur already at the ice (the floor) */
            if (s_rf_hsrv && s_rblur == 4) {          /* Modern (shown MODERN; built as "Deep", user 2026-12-20): Soft's calm, full reflection (players whole,
                                                         boards and glass), but sharp where it meets the skates so the players
                                                         stand on the ice: soft by about the knee (0.7 units), faded 15% at most */
                ic[32] = 1.0f;                        /* no blur floor: sharp at the contact */
                ic[33] = s_rf_tune[1] > 0 ? s_rf_tune[1] : 0.18f;
                ic[34] = s_rf_tune[2] > 0 ? s_rf_tune[2] : 1.0f;
                ic[35] = s_rf_tune[3] != -1.0f ? s_rf_tune[3] : 0.15f;
            } else if (s_rf_hsrv) {                   /* contact: blur reach, fade reach (of the height scale), fade */
                ic[33] = s_rf_tune[1] > 0 ? s_rf_tune[1] : 0.55f;   /* to about the waist and up (user, 2026-12-19; was 0.35, the knee) */
                ic[34] = s_rf_tune[2] > 0 ? s_rf_tune[2] : 0.85f;
                ic[35] = s_rf_tune[3] != -1.0f ? s_rf_tune[3] : 1.0f;   /* -2: paint the heights */
            }
        }
        memcpy(rf, ic + 32, sizeof rf);
        if (s_ice_mode && tex_mat(ti) == 1) {
            int have = 0;
            if (gpu && xi && xi->gpu && xi->gpu->fixed_function) {
                const float *k = (const float *)(xi->gpu->block + GVS_OFF_CONST);
                float a0[3], a1[3], a3[3], bb[3], c01[3], d;
                memcpy(ic, k, 16 * sizeof(float));
                {   /* the ice plane, from the first non-degenerate triangle of an ice mesh; the rink
                     * does not move, so it is kept (object space; refreshed whenever found again) */
                    static float plane[4];
                    static int plane_ok;
                    const Nv2aGpuVs *gv = xi->gpu;
                    const uint32_t *ad = (const uint32_t *)(gv->block + GVS_OFF_ATTR);
                    const uint32_t *ix = (const uint32_t *)(gv->block + GVS_OFF_IDX);
                    uint32_t tri, sz = ad[2] >> 8;
                    if (!ad[3] && (ad[2] & 255u) == 2u && sz >= 3u) {
                        for (tri = 0; tri + 2 < gv->nidx && tri < 48; tri += 3) {
                            float v[3][3], e1[3], e2[3], nn[3], len;
                            int j, okv = 1;
                            for (j = 0; j < 3; j++) {
                                uint64_t a = (uint64_t)ad[0] + (uint64_t)ix[tri + j] * ad[1];
                                if (a + 12u > gv->block_bytes) { okv = 0; break; }
                                memcpy(v[j], gv->block + a, 12);
                            }
                            if (!okv) break;
                            for (j = 0; j < 3; j++) { e1[j] = v[1][j] - v[0][j]; e2[j] = v[2][j] - v[0][j]; }
                            nn[0] = e1[1] * e2[2] - e1[2] * e2[1]; nn[1] = e1[2] * e2[0] - e1[0] * e2[2]; nn[2] = e1[0] * e2[1] - e1[1] * e2[0];
                            len = sqrtf(nn[0] * nn[0] + nn[1] * nn[1] + nn[2] * nn[2]);
                            if (len < 1e-6f) continue;
                            plane[0] = nn[0] / len; plane[1] = nn[1] / len; plane[2] = nn[2] / len;
                            plane[3] = -(plane[0] * v[0][0] + plane[1] * v[0][1] + plane[2] * v[0][2]);
                            plane_ok = 1;
                            break;
                        }
                    }
                    if (plane_ok) memcpy(ic + 8, plane, sizeof plane);
                    else memset(ic, 0, sizeof ic);   /* no plane yet: leave this draw original */
                }
                ic[16] = k[296]; ic[17] = k[297]; ic[18] = k[298];
                /* camera: the point the transform sends to x = y = w = 0 */
                a0[0] = k[0]; a0[1] = k[1]; a0[2] = k[2];
                a1[0] = k[4]; a1[1] = k[5]; a1[2] = k[6];
                a3[0] = k[12]; a3[1] = k[13]; a3[2] = k[14];
                bb[0] = -k[3]; bb[1] = -k[7]; bb[2] = -k[15];
                c01[0] = a1[1] * a3[2] - a1[2] * a3[1]; c01[1] = a1[2] * a3[0] - a1[0] * a3[2]; c01[2] = a1[0] * a3[1] - a1[1] * a3[0];
                d = a0[0] * c01[0] + a0[1] * c01[1] + a0[2] * c01[2];
                if (fabsf(d) > 1e-20f) {
                    float m[3][3] = { { a0[0], a0[1], a0[2] }, { a1[0], a1[1], a1[2] }, { a3[0], a3[1], a3[2] } };
                    int col, row;
                    for (col = 0; col < 3; col++) {   /* Cramer's rule */
                        float mm[3][3], dd;
                        memcpy(mm, m, sizeof mm);
                        for (row = 0; row < 3; row++) mm[row][col] = bb[row];
                        dd = mm[0][0] * (mm[1][1] * mm[2][2] - mm[1][2] * mm[2][1])
                           - mm[0][1] * (mm[1][0] * mm[2][2] - mm[1][2] * mm[2][0])
                           + mm[0][2] * (mm[1][0] * mm[2][1] - mm[1][1] * mm[2][0]);
                        ic[20 + col] = dd / d;
                    }
                    {   /* RECOMP_ICE_DEBUG=1|2|3 paints the ice (normal / view angle / position) */
                        static int dbg = -1;
                        if (dbg < 0) dbg = getenv("RECOMP_ICE_DEBUG") ? atoi(getenv("RECOMP_ICE_DEBUG")) : 0;
                        ic[23] = (float)(s_ice_dbg_live ? s_ice_dbg_live : dbg);
                    }
                    if (getenv("RECOMP_ICE_LOG") && (g.flips % 300u) == 0u) {
                        static uint32_t logged_flip;
                        if (logged_flip != (uint32_t)g.flips) {
                            logged_flip = (uint32_t)g.flips;
                            fprintf(stderr, "[ICE] flip %u K0 %g %g %g %g K1 %g %g %g %g K2 %g %g %g %g K3 %g %g %g %g off %g %g %g zs %g cam %g %g %g\n",
                                    (unsigned)g.flips, ic[0], ic[1], ic[2], ic[3], ic[4], ic[5], ic[6], ic[7], ic[8], ic[9], ic[10], ic[11],
                                    ic[12], ic[13], ic[14], ic[15], ic[16], ic[17], ic[18], (double)zscale, ic[20], ic[21], ic[22]);
                        }
                    }
                    memcpy(last, ic, sizeof last); last_flip = (uint32_t)g.flips;   /* the ice part (0-31) */
                    have = 1;
                }
            } else if (last_flip != 0xFFFFFFFFu && (uint32_t)g.flips - last_flip <= 1u) {
                memcpy(ic, last, sizeof last);
                have = 1;
            }
            if (have) {
                ic[19] = zscale;
                ic[24] = (float)rt_phys_w(r->w, r->h); ic[25] = (float)rt_phys_h(r->h);
                ic[26] = (float)r->w; ic[27] = (float)r->h;
                ic[28] = 1.0f; ic[29] = rs->blend_enable ? 1.0f : 0.0f;
                ic[30] = s_ice_strength; ic[31] = s_ice_scale;
            }
        }
        memcpy(ic + 32, rf, sizeof rf);              /* the reflection part, whatever the ice did */
        if (!ice_cb) {
            D3D11_BUFFER_DESC bd;
            memset(&bd, 0, sizeof bd);
            bd.ByteWidth = sizeof ic; bd.Usage = D3D11_USAGE_DYNAMIC; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            if (FAILED(ID3D11Device_CreateBuffer(g.dev, &bd, NULL, &ice_cb))) ice_cb = NULL;
        }
        if (ice_cb && SUCCEEDED(upload_constants(g.ctx, ice_cb, ic, sizeof ic)))
            bind_pscb(g.ctx, 3, 1, &ice_cb);
    }
    if (s_ws_trace_flip && g.flips == s_ws_trace_flip)
        fprintf(stderr, "[WS] -> squeeze %.3f gpu %d x %p rt %ux%u\n", (double)dc.pad1, gpu, (const void *)x, r->w, r->h);
    (void)upload_constants(g.ctx, g.cb, &dc, sizeof dc);

    {   /* blend constant: 0xAARRGGBB; the constant-alpha factors broadcast alpha */
        uint32_t c = rs->blend_color;
        int ca = (rs->blend_src == 0x8003 || rs->blend_src == 0x8004 ||
                  rs->blend_dst == 0x8003 || rs->blend_dst == 0x8004) &&
                 !(rs->blend_src == 0x8001 || rs->blend_src == 0x8002 ||
                   rs->blend_dst == 0x8001 || rs->blend_dst == 0x8002);
        float a = ((c >> 24) & 0xFF) / 255.0f;
        bf[0] = ca ? a : ((c >> 16) & 0xFF) / 255.0f;
        bf[1] = ca ? a : ((c >> 8) & 0xFF) / 255.0f;
        bf[2] = ca ? a : (c & 0xFF) / 255.0f;
        bf[3] = a;
    }

    rtv = r->ms ? r->mrtv : r->rtv;
    r->dirty = 1;
    (void)nosrv; /* target wrapper handles SRV hazards when the target changes */
    {   /* RECOMP_D3D11_NOZRT=<va>[,<va>...] (diagnostic): draw to these render targets with no depth buffer */
        static char *nz = (char *)-1;
        int usez = (rs->zeta_va && r->dsv) ? 1 : 0;
        int kit = s_kit_draw && kit_begin(r);          /* a mod's frame tile: into the frame layer */
        if (kit) { usez = 0; rtv = s_kit_rtv; if (s_kit_draw == 2) kit_strip(r, dc.pad1, dc.pad2); }
        if (nz == (char *)-1) nz = getenv("RECOMP_D3D11_NOZRT");
        if (nz && usez) {
            char hx[12]; snprintf(hx, sizeof hx, "%08X", s->color_va);
            if (strstr(nz, hx)) usez = 0;
        }
        bind_targets(g.ctx, 1, &rtv, usez ? r->dsv : NULL);
        bind_blend(g.ctx, kit ? (s_kit_draw == 2 ? NULL : s_kit_max) : s_rf_draw ? s_rf_opaque : get_blend(rs, r->color_format), bf, 0xFFFFFFFFu);
        if (s_rf_draw) {                              /* the blurred picture for the combiner shader */
            ID3D11ShaderResourceView *c2[3] = { s_rf_ssrv, s_rf_hsrv, s_rf_hsrv ? s_rf_p.srv : NULL };
            ID3D11DeviceContext_PSSetShaderResources(g.ctx, 5, 1, &s_rf_srv);
            ID3D11DeviceContext_PSSetSamplers(g.ctx, 5, 1, &s_rf_smp);
            ID3D11DeviceContext_PSSetShaderResources(g.ctx, 6, 3, c2);
        }
        bind_depth(g.ctx, get_depth(rs, usez), s_ao_mark && !rs->stencil_enable ? (UINT)s_ao_mark : rs->stencil_ref & 0xFF);
    }
    bind_raster(g.ctx, get_raster(rs, gpu));
    if (s_ws_pass) {                       /* a swoop strip (wide menus): cut to its part of the screen */
        static ID3D11RasterizerState *sc[2];
        ID3D11RasterizerState *cur = get_raster(rs, gpu);
        D3D11_RASTERIZER_DESC rd;
        D3D11_RECT rc;
        float sq_, off_, a, bb, pw = (float)rt_phys_w(r->w, r->h);
        int k = gpu ? 1 : 0;
        if (!sc[k] && cur) {
            ID3D11RasterizerState_GetDesc(cur, &rd);
            rd.ScissorEnable = TRUE;
            if (FAILED(ID3D11Device_CreateRasterizerState(g.dev, &rd, &sc[k]))) sc[k] = NULL;
        }
        ws_swoop_pass(s_ws_pass, &sq_, &off_, &a, &bb);
        rc.left = (LONG)((a + 1.0f) * 0.5f * pw + 0.5f); rc.right = (LONG)((bb + 1.0f) * 0.5f * pw + 0.5f);
        rc.top = 0; rc.bottom = (LONG)rt_phys_h(r->h);
        if (sc[k]) { bind_raster(g.ctx, sc[k]); ID3D11DeviceContext_RSSetScissorRects(g.ctx, 1, &rc); }
    }
    if (s_ws_clip43 && !s_ws_pass) {       /* a 3D draw of a frame with a mod's wide backdrop: cut to the 4:3 middle */
        static ID3D11RasterizerState *sc43[2][8], *from[2][8];
        ID3D11RasterizerState *cur = get_raster(rs, gpu), *use = NULL;
        D3D11_RASTERIZER_DESC rd;
        D3D11_RECT rc;
        float pw = (float)rt_phys_w(r->w, r->h);
        int k = gpu ? 1 : 0, j;
        for (j = 0; j < 8 && from[k][j]; j++) if (from[k][j] == cur) { use = sc43[k][j]; break; }
        if (!use && cur && j < 8) {
            ID3D11RasterizerState_GetDesc(cur, &rd);
            rd.ScissorEnable = TRUE;
            if (SUCCEEDED(ID3D11Device_CreateRasterizerState(g.dev, &rd, &sc43[k][j]))) { from[k][j] = cur; use = sc43[k][j]; }
        }
        rc.left = (LONG)((1.0f - s_ws_clip_sq) * 0.5f * pw + 0.5f); rc.right = (LONG)((1.0f + s_ws_clip_sq) * 0.5f * pw + 0.5f);
        rc.top = 0; rc.bottom = (LONG)rt_phys_h(r->h);
        if (use) { bind_raster(g.ctx, use); ID3D11DeviceContext_RSSetScissorRects(g.ctx, 1, &rc); }
    }
    vp.TopLeftX = vp.TopLeftY = 0.0f;
    vp.Width = (float)rt_phys_w(r->w, r->h); vp.Height = (float)rt_phys_h(r->h);
    vp.MinDepth = 0.0f; vp.MaxDepth = 1.0f;
    bind_viewports(g.ctx, 1, &vp);
    if (x && x->gpu) {                    /* the vertex program runs on the GPU */
        mesh_dump(x, x->gpu);
        skel_dump(x, x->gpu);
        if (s_gp_on > 0) { LARGE_INTEGER a0, a1, fq; QueryPerformanceCounter(&a0); wear_skate_draw(x->gpu); QueryPerformanceCounter(&a1); QueryPerformanceFrequency(&fq); s_gp_cpu_wear += 1000.0 * (double)(a1.QuadPart - a0.QuadPart) / (double)fq.QuadPart; }
        else wear_skate_draw(x->gpu);
        refcap_draw(x, x->gpu);
        if (SUCCEEDED(upload_constants(g.ctx, g.cb_rc, &rcc, sizeof rcc))) {
            gvs_draw(x->gpu, &rcc, rc_srv, rc_smp);
        }
        return;
    }
    if (x) {
        D3D11_MAPPED_SUBRESOURCE xm;
        ID3D11Buffer *vbs[2];
        UINT strs[2], offs[2];
        uint32_t xb = count * (uint32_t)sizeof(Nv2aVertexExt), xmode;
        if (g.xvb_off + xb > XVB_BYTES) g.xvb_off = 0, xmode = D3D11_MAP_WRITE_DISCARD;
        else xmode = g.xvb_off ? D3D11_MAP_WRITE_NO_OVERWRITE : D3D11_MAP_WRITE_DISCARD;
        if (SUCCEEDED(batch_map(g.ctx, (ID3D11Resource *)g.xvb, 0, (D3D11_MAP)xmode, 0, &xm))) {
            memcpy((uint8_t *)xm.pData + g.xvb_off, x->ext, xb);
            ID3D11DeviceContext_Unmap(g.ctx, (ID3D11Resource *)g.xvb, 0);
            if (SUCCEEDED(upload_constants(g.ctx, g.cb_rc, &rcc, sizeof rcc))) {
                ID3D11Buffer *pcb[2];
                vbs[0] = g.vb; vbs[1] = g.xvb;
                strs[0] = stride; strs[1] = (UINT)sizeof(Nv2aVertexExt);
                /* Both streams advance by the same vertex count between
                 * wraps. Keep their binding bases stable and use StartVertex
                 * so adjacent compatible CPU draws can be concatenated. */
                UINT first_vertex = g.vb_off / stride;
                if (g.xvb_off / (UINT)sizeof(Nv2aVertexExt) < first_vertex)
                    first_vertex = g.xvb_off / (UINT)sizeof(Nv2aVertexExt);
                offs[0] = g.vb_off-first_vertex*stride;
                offs[1] = g.xvb_off-first_vertex*(UINT)sizeof(Nv2aVertexExt);
                pcb[0] = g.cb; pcb[1] = g.cb_rc;
                bind_layout(g.ctx, g.layout_rc);
                bind_topology(g.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                bind_vertices(g.ctx, 0, 2, vbs, strs, offs);
                bind_vs(g.ctx, g.vs_rc, NULL, 0);
                bind_vscb(g.ctx, 0, 1, &g.cb);
                bind_ps(g.ctx, rc_get_ps(&rcc), NULL, 0);
                bind_pscb(g.ctx, 0, 2, pcb);
                bind_pssrv(g.ctx, 0, 4, rc_srv);
                bind_samplers(g.ctx, 0, 4, rc_smp);
                batch_draw(g.ctx, count, first_vertex, !s_async);
                g.xvb_off += xb;
                g.vb_off += bytes;
                g.draws++;
                g.rc_draws++;
                g.tris += count / 3;
                return;
            }
        }
        /* a buffer would not map: fall through to the stage-0 draw */
    }
    bind_layout(g.ctx, g.layout);
    bind_topology(g.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    bind_vertices(g.ctx, 0, 1, &g.vb, &str, &off);
    bind_vs(g.ctx, g.vs, NULL, 0);
    bind_vscb(g.ctx, 0, 1, &g.cb);
    bind_ps(g.ctx, g.ps, NULL, 0);
    bind_pscb(g.ctx, 0, 1, &g.cb);
    if (dc.textured) {
        bind_pssrv(g.ctx, 0, 1, &srv);
        bind_samplers(g.ctx, 0, 1, &smp);
    }
    batch_draw(g.ctx, count, g.vb_off / stride, !s_async);
    g.vb_off += bytes;
    g.draws++;
    g.tris += count / 3;
}

static void pump_messages(void)
{
    MSG msg;
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
}

/* a texture's pixels as 0xAARRGGBB, tightly packed (malloc'd; NULL on failure): the bug report's frames */
static uint32_t *tex_read_px(ID3D11Texture2D *srct, uint32_t *w, uint32_t *h)
{
    D3D11_TEXTURE2D_DESC td;
    ID3D11Texture2D *st = NULL;
    D3D11_MAPPED_SUBRESOURCE m;
    uint32_t *out, x, y;
    ID3D11Texture2D_GetDesc(srct, &td);
    if (td.SampleDesc.Count != 1) return NULL;
    td.Usage = D3D11_USAGE_STAGING; td.BindFlags = 0; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ; td.MiscFlags = 0;
    td.MipLevels = 1; td.ArraySize = 1;
    if (FAILED(ID3D11Device_CreateTexture2D(g.dev, &td, NULL, &st))) return NULL;
    batch_flush();
    ID3D11DeviceContext_CopySubresourceRegion(g.ctx, (ID3D11Resource *)st, 0, 0, 0, 0, (ID3D11Resource *)srct, 0, NULL);
    if (FAILED(batch_map(g.ctx, (ID3D11Resource *)st, 0, D3D11_MAP_READ, 0, &m))) { ID3D11Texture2D_Release(st); return NULL; }
    out = (uint32_t *)malloc((size_t)td.Width * td.Height * 4);
    for (y = 0; out && y < td.Height; y++) {
        const uint8_t *p = (const uint8_t *)m.pData + (size_t)y * m.RowPitch;
        for (x = 0; x < td.Width; x++) {
            uint32_t c;
            if (td.Format == DXGI_FORMAT_B5G6R5_UNORM || td.Format == DXGI_FORMAT_B5G5R5A1_UNORM) c = hitz_rt_bgra16(((const uint16_t *)p)[x], td.Format);
            else if (td.Format == DXGI_FORMAT_R8G8B8A8_UNORM || td.Format == DXGI_FORMAT_R8G8B8A8_TYPELESS || td.Format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB)
                c = (uint32_t)p[x * 4 + 2] | (uint32_t)p[x * 4 + 1] << 8 | (uint32_t)p[x * 4] << 16 | 0xFF000000u;
            else c = ((const uint32_t *)p)[x] | 0xFF000000u;
            out[(size_t)y * td.Width + x] = c;
        }
    }
    ID3D11DeviceContext_Unmap(g.ctx, (ID3D11Resource *)st, 0);
    ID3D11Texture2D_Release(st);
    if (out) { *w = td.Width; *h = td.Height; }
    return out;
}

static void dump_tex(ID3D11Texture2D *srct, const char *name, int alpha_only)
{
    D3D11_TEXTURE2D_DESC td;
    ID3D11Texture2D *st = NULL;
    D3D11_MAPPED_SUBRESOURCE m;
    char path[600];
    FILE *f;
    uint32_t x, y;
    uint64_t sum[3] = {0, 0, 0}, nonblack = 0;
    uint8_t *row;

    ID3D11Texture2D_GetDesc(srct, &td);
    td.Usage = D3D11_USAGE_STAGING;
    td.BindFlags = 0;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    td.MiscFlags = 0;
    if (FAILED(ID3D11Device_CreateTexture2D(g.dev, &td, NULL, &st))) return;
    batch_copy(g.ctx, (ID3D11Resource *)st, (ID3D11Resource *)srct);
    if (FAILED(batch_map(g.ctx, (ID3D11Resource *)st, 0, D3D11_MAP_READ, 0, &m))) {
        ID3D11Texture2D_Release(st);
        return;
    }
    if (name) snprintf(path, sizeof path, "%s%s.bmp", g.dump_prefix, name);
    else snprintf(path, sizeof path, "%sd3d_%05u.bmp", g.dump_prefix, g.dump_n++);
    f = fopen(path, "wb");
    row = (uint8_t *)malloc((size_t)td.Width * 3 + 4);
    if (f && row) {
        uint32_t rowbytes = (td.Width * 3 + 3) & ~3u, imgsize = rowbytes * td.Height;
        uint8_t hdr[54] = { 'B', 'M' };
        uint32_t v;
        v = 54 + imgsize; memcpy(hdr + 2, &v, 4);
        v = 54;           memcpy(hdr + 10, &v, 4);
        v = 40;           memcpy(hdr + 14, &v, 4);
        v = td.Width;     memcpy(hdr + 18, &v, 4);
        v = td.Height;    memcpy(hdr + 22, &v, 4);
        hdr[26] = 1; hdr[28] = 24;
        memcpy(hdr + 34, &imgsize, 4);
        fwrite(hdr, 1, 54, f);
        for (y = td.Height; y-- > 0; ) {
            const uint8_t *p = (const uint8_t *)m.pData + (size_t)y * m.RowPitch;
            memset(row, 0, rowbytes);
            for (x = 0; x < td.Width; x++) {          /* source format -> BMP B,G,R */
                uint32_t bgra;
                const uint8_t *pixel = p + x*4;
                if (td.Format == DXGI_FORMAT_B5G6R5_UNORM || td.Format == DXGI_FORMAT_B5G5R5A1_UNORM) {
                    bgra = hitz_rt_bgra16(((const uint16_t *)p)[x], td.Format);
                    pixel = (const uint8_t *)&bgra;
                }
                if (alpha_only) row[x * 3 + 0] = row[x * 3 + 1] = row[x * 3 + 2] = pixel[3];
                else {
                row[x * 3 + 0] = pixel[0];
                row[x * 3 + 1] = pixel[1];
                row[x * 3 + 2] = pixel[2];
                }
                sum[0] += pixel[2]; sum[1] += pixel[1]; sum[2] += pixel[0];
                if (pixel[0] | pixel[1] | pixel[2]) nonblack++;
            }
            fwrite(row, 1, rowbytes, f);
        }
        {
            uint64_t n = (uint64_t)td.Width * td.Height;
            logf_("dump %s flip %u mean RGB %.1f,%.1f,%.1f nonblack %.1f%%\n", path, (unsigned)g.flips,
                  (double)sum[0] / n, (double)sum[1] / n, (double)sum[2] / n,
                  100.0 * (double)nonblack / n);
        }
    }
    if (f) fclose(f);
    free(row);
    ID3D11DeviceContext_Unmap(g.ctx, (ID3D11Resource *)st, 0);
    ID3D11Texture2D_Release(st);
}

/* ---- title-bar GPU %: process GPU utilisation from the Windows "GPU Engine"
 * performance counters (the same data Task Manager shows), read through pdh.dll
 * loaded at run time so there is no link dependency. A background thread, started
 * lazily by the first be_flip, samples once a second; be_flip only reads the result,
 * so nothing here can stall the executor. s_gpu_pct: -1 not yet known, -2 n/a. ---- */
static volatile LONG s_gpu_pct = -1;
static volatile LONG s_gpu_started;
#ifdef HITZ_LINUX
/* Linux: no "GPU Engine" counters; the title bar shows n/a. */
static DWORD WINAPI gpu_pct_thread(LPVOID unused) { (void)unused; InterlockedExchange(&s_gpu_pct, -2); return 0; }
#else
#ifndef PDH_MORE_DATA
#define PDH_MORE_DATA ((PDH_STATUS)0x800007D2L)
#endif
#ifndef PDH_CSTATUS_VALID_DATA
#define PDH_CSTATUS_VALID_DATA 0x00000000L
#endif

typedef PDH_STATUS (WINAPI *pfn_open)(LPCWSTR, DWORD_PTR, PDH_HQUERY *);
typedef PDH_STATUS (WINAPI *pfn_addeng)(PDH_HQUERY, LPCWSTR, DWORD_PTR, PDH_HCOUNTER *);
typedef PDH_STATUS (WINAPI *pfn_collect)(PDH_HQUERY);
typedef PDH_STATUS (WINAPI *pfn_fmtarr)(PDH_HCOUNTER, DWORD, LPDWORD, LPDWORD, PDH_FMT_COUNTERVALUE_ITEM_W *);
typedef PDH_STATUS (WINAPI *pfn_close)(PDH_HQUERY);

static DWORD WINAPI gpu_pct_thread(LPVOID unused)
{
    HMODULE m;
    pfn_open p_open; pfn_addeng p_add; pfn_collect p_col; pfn_fmtarr p_fmt; pfn_close p_close;
    PDH_HQUERY q = NULL;
    PDH_HCOUNTER h = NULL;
    wchar_t path[96];
    PDH_FMT_COUNTERVALUE_ITEM_W *buf = NULL;
    DWORD bufsz = 0;
    int fails = 0;
    (void)unused;

    m = LoadLibraryA("pdh.dll");
    if (!m) goto na;
    p_open  = (pfn_open)GetProcAddress(m, "PdhOpenQueryW");
    p_add   = (pfn_addeng)GetProcAddress(m, "PdhAddEnglishCounterW");
    p_col   = (pfn_collect)GetProcAddress(m, "PdhCollectQueryData");
    p_fmt   = (pfn_fmtarr)GetProcAddress(m, "PdhGetFormattedCounterArrayW");
    p_close = (pfn_close)GetProcAddress(m, "PdhCloseQuery");
    if (!p_open || !p_add || !p_col || !p_fmt || !p_close) goto na;
    if (p_open(NULL, 0, &q) != ERROR_SUCCESS) goto na;
    /* Every engine instance of this process; the trailing '_' stops pid 123
     * matching pid 1234. */
    _snwprintf(path, 96, L"\\GPU Engine(pid_%lu_*)\\Utilization Percentage",
               (unsigned long)GetCurrentProcessId());
    path[95] = 0;
    if (p_add(q, path, 0, &h) != ERROR_SUCCESS) goto na;
    p_col(q);                                   /* rate counters need two samples */
    for (;;) {
        DWORD sz = 0, cnt = 0, i;
        double sum[16]; wchar_t typ[16][24]; int ntyp = 0, k;
        double best = 0.0;
        PDH_STATUS st;

        Sleep(1000);
        if (p_col(q) != ERROR_SUCCESS) { if (++fails > 10) goto na; continue; }
        st = p_fmt(h, PDH_FMT_DOUBLE, &sz, &cnt, NULL);
        if (st == PDH_MORE_DATA && sz) {
            if (sz > bufsz) {
                free(buf);
                buf = (PDH_FMT_COUNTERVALUE_ITEM_W *)malloc(sz);
                bufsz = buf ? sz : 0;
            }
            if (!buf) continue;
            st = p_fmt(h, PDH_FMT_DOUBLE, &sz, &cnt, buf);
        } else if (st == ERROR_SUCCESS) {
            cnt = 0;                                /* no instances (yet): 0 % */
        } else {
            if (++fails > 10) goto na;
            continue;
        }
        if (st != ERROR_SUCCESS && cnt) { if (++fails > 10) goto na; continue; }
        fails = 0;
        for (i = 0; i < cnt; i++) {
            const wchar_t *nm = buf[i].szName, *e;
            wchar_t key[24];
            int j, found = -1;
            if (buf[i].FmtValue.CStatus != ERROR_SUCCESS &&
                buf[i].FmtValue.CStatus != PDH_CSTATUS_VALID_DATA) continue;
            e = wcsstr(nm, L"engtype_");
            if (!e) continue;
            _snwprintf(key, 24, L"%ls", e + 8);
            key[23] = 0;
            for (j = 0; j < ntyp; j++)
                if (wcscmp(typ[j], key) == 0) { found = j; break; }
            if (found < 0 && ntyp < 16) {
                found = ntyp++;
                wcscpy(typ[found], key);
                sum[found] = 0.0;
            }
            if (found >= 0) sum[found] += buf[i].FmtValue.doubleValue;
        }
        /* Like Task Manager: the busiest engine type (3D, Copy, Compute...). */
        for (k = 0; k < ntyp; k++) if (sum[k] > best) best = sum[k];
        if (best > 100.0) best = 100.0;
        InterlockedExchange(&s_gpu_pct, (LONG)(best + 0.5));
    }
na:
    if (q && p_close) p_close(q);
    InterlockedExchange(&s_gpu_pct, -2);
    return 0;
}
#endif

static void dump_back(void)
{
    dump_tex(g.back, NULL, 0);
}

/* RECOMP_D3D11_RTDUMP=1: with the window dump, also write every render target used this frame
 * (rt<flip>_<va>_<w>x<h>.bmp, and _a.bmp with alpha as grey) so offscreen passes can be viewed. */
static void dump_rts(void)
{
    int i;
    char nm[96];
    for (i = 0; i < g.nrt; i++) {
        if (!g.rt[i].uses) continue;
        snprintf(nm, sizeof nm, "rt%u_%08X_%ux%u", g.flips, g.rt[i].va, g.rt[i].w, g.rt[i].h);
        dump_tex(g.rt[i].tex, nm, 0);
        strcat(nm, "_a");
        dump_tex(g.rt[i].tex, nm, 1);
    }
}

#ifndef HITZ_PLAYER_BUILD
/* RECOMP_FLIPTIME helper: CPU time (ms) of every thread of this process, by thread id. */
#define TS_MAX 128
typedef struct { DWORD tid; uint64_t cpu100ns; } ThreadCpu;
static DWORD s_profile_tid;
static int thread_cpu_snapshot(ThreadCpu *out)
{
    if (getenv("RECOMP_FLIPTIME_MAIN_ONLY")) {
        FILETIME cr, ex, kr, us;
        if (!GetThreadTimes(GetCurrentThread(), &cr, &ex, &kr, &us)) return 0;
        out[0].tid = GetCurrentThreadId();
        out[0].cpu100ns = (((uint64_t)kr.dwHighDateTime << 32) | kr.dwLowDateTime)
                       + (((uint64_t)us.dwHighDateTime << 32) | us.dwLowDateTime);
        return 1;
    }
    int n = 0;
    HANDLE sn = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 te;
    DWORD pid = GetCurrentProcessId();

    if (sn == INVALID_HANDLE_VALUE) return 0;
    te.dwSize = sizeof te;
    if (Thread32First(sn, &te)) do {
        if (te.th32OwnerProcessID == pid && n < TS_MAX) {
            HANDLE h = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, te.th32ThreadID);
            FILETIME cr, ex, kr, us;
            if (h) {
                if (GetThreadTimes(h, &cr, &ex, &kr, &us)) {
                    out[n].tid = te.th32ThreadID;
                    out[n].cpu100ns = (((uint64_t)kr.dwHighDateTime << 32) | kr.dwLowDateTime)
                                    + (((uint64_t)us.dwHighDateTime << 32) | us.dwLowDateTime);
                    n++;
                }
                CloseHandle(h);
            }
        }
    } while (Thread32Next(sn, &te));
    CloseHandle(sn);
    return n;
}

/* RECOMP_FLIPTIME helper: a poor man's sampling profiler. A thread suspends every
 * other thread of the process every few ms, reads RIP and stores (tid, rip); the
 * flip thread resolves the samples of a long interval to function names (DbgHelp,
 * loaded at run time) and prints the top ones per busy thread. */
#define SMP_MAX 60000
typedef struct { DWORD tid; uint64_t rip; } Sample;
static Sample s_smp[SMP_MAX];
static volatile LONG s_smp_n;
static volatile LONG s_smp_run;
typedef BOOL (WINAPI *PFN_SymInit)(HANDLE, PCSTR, BOOL);
typedef DWORD (WINAPI *PFN_SymSetOpt)(DWORD);
typedef BOOL (WINAPI *PFN_SymFromAddr)(HANDLE, DWORD64, PDWORD64, PSYMBOL_INFO);
static PFN_SymFromAddr s_SymFromAddr;

static DWORD WINAPI sampler_main(LPVOID arg)
{
    DWORD me = GetCurrentThreadId(), pid = GetCurrentProcessId();
    (void)arg;
    if (getenv("RECOMP_FLIPTIME_MAIN_ONLY")) {
        HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, s_profile_tid);
        if (!h) return 0;
        for (;;) {
            if (SuspendThread(h) != (DWORD)-1) {
                CONTEXT cx;
                memset(&cx, 0, sizeof cx);
                cx.ContextFlags = CONTEXT_CONTROL;
                if (GetThreadContext(h, &cx)) {
                    LONG k = s_smp_n;
                    if (k < SMP_MAX) {
                        s_smp[k].tid = s_profile_tid;
                        s_smp[k].rip = cx.Rip;
                        s_smp_n = k + 1;
                    }
                }
                ResumeThread(h);
            }
            Sleep(5);
        }
    }
    for (;;) {
        HANDLE sn = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        THREADENTRY32 te;
        if (sn != INVALID_HANDLE_VALUE) {
            te.dwSize = sizeof te;
            if (Thread32First(sn, &te)) do {
                if (te.th32OwnerProcessID == pid && te.th32ThreadID != me) {
                    HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_LIMITED_INFORMATION,
                                          FALSE, te.th32ThreadID);
                    if (h) {
                        if (SuspendThread(h) != (DWORD)-1) {
                            CONTEXT cx;
                            memset(&cx, 0, sizeof cx);
                            cx.ContextFlags = CONTEXT_CONTROL;
                            if (GetThreadContext(h, &cx)) {
                                LONG k = s_smp_n;
                                if (k < SMP_MAX) {
                                    s_smp[k].tid = te.th32ThreadID;
                                    s_smp[k].rip = cx.Rip;
                                    s_smp_n = k + 1;
                                }
                            }
                            ResumeThread(h);
                        }
                        CloseHandle(h);
                    }
                }
            } while (Thread32Next(sn, &te));
            CloseHandle(sn);
        }
        Sleep(10);
    }
    return 0;
}

static void sampler_start(void)
{
    HMODULE dh = LoadLibraryA("dbghelp.dll");
    PFN_SymInit si; PFN_SymSetOpt so;
    if (s_smp_run) return;
    s_profile_tid = GetCurrentThreadId();
    s_smp_run = 1;
    if (dh) {
        si = (PFN_SymInit)GetProcAddress(dh, "SymInitialize");
        so = (PFN_SymSetOpt)GetProcAddress(dh, "SymSetOptions");
        s_SymFromAddr = (PFN_SymFromAddr)GetProcAddress(dh, "SymFromAddr");
        if (so) so(0x2 /*SYMOPT_UNDNAME*/ | 0x10 /*SYMOPT_LOAD_LINES off*/ | 0x4 /*DEFERRED_LOADS*/);
        if (si) si(GetCurrentProcess(), NULL, TRUE);
    }
    CreateThread(NULL, 0, sampler_main, NULL, 0, NULL);
}

/* Print the top functions of every thread that has samples in [from, to). */
static void sampler_report(LONG from, LONG to, const ThreadCpu *busy, int nbusy)
{
    int a;
    for (a = 0; a < nbusy; a++) {
        struct { uint64_t fn; int n; char name[96]; } top[6];
        int nt = 0;
        LONG i;
        for (i = from; i < to; i++) {
            union { SYMBOL_INFO si; char pad[sizeof(SYMBOL_INFO) + 128]; } u;
            DWORD64 disp = 0, fn = s_smp[i].rip;
            int t;
            if (s_smp[i].tid != busy[a].tid) continue;
            memset(&u, 0, sizeof u);
            u.si.SizeOfStruct = sizeof(SYMBOL_INFO);
            u.si.MaxNameLen = 127;
            if (s_SymFromAddr && s_SymFromAddr(GetCurrentProcess(), s_smp[i].rip, &disp, &u.si))
                fn = u.si.Address;
            for (t = 0; t < nt; t++) if (top[t].fn == fn) break;
            if (t == nt) {
                if (nt == 6) continue;
                top[nt].fn = fn; top[nt].n = 0;
                snprintf(top[nt].name, sizeof top[nt].name, "%s",
                         (s_SymFromAddr && u.si.NameLen) ? u.si.Name : "?");
                nt++;
            }
            top[t].n++;
        }
        {
            int t, tot = 0;
            for (i = from; i < to; i++) if (s_smp[i].tid == busy[a].tid) tot++;
            logf_("FLIPT   thread %lu samples %d:", (unsigned long)busy[a].tid, tot);
            for (t = 0; t < nt; t++) logf_("  [%d] %s @%llX", top[t].n, top[t].name, (unsigned long long)top[t].fn);
            logf_("\n");
        }
    }
}

#endif /* !HITZ_PLAYER_BUILD */

/* RECOMP_ASPECT_4_3=1: keep the game's 4:3 shape whatever the window size. The swap chain
 * follows the window's client size (ResizeBuffers when it changes, polled every flip and on
 * WM_SIZE), and the game image is drawn, filtered, into the largest centred 4:3 rectangle, with
 * black bars elsewhere. Off: the 640x480 back buffer is copied and DXGI stretches it to the
 * window (old behaviour). The FB dumps (frame_d3d_*) still write the game image itself. */
static int aspect_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_ASPECT_4_3");
        /* Stretch Off must preserve the picture's shape even on a fresh installation (every build). */
        on = !e || e[0] == '1';
    }
    return on;
}

/* RECOMP_F11_FULLSCREEN=1: F11 toggles borderless fullscreen on the window's monitor (a WS_POPUP
 * window covering it; no DXGI exclusive mode) and back to the saved style and placement. F11 is
 * not passed to the game's keyboard mapping. */
static int f11_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_F11_FULLSCREEN");
        /* Fullscreen is a player setting, not an opt-in development feature (every build). */
        on = !e || e[0] == '1';
    }
    return on;
}

static int s_fs;
static LONG s_fs_style;
static WINDOWPLACEMENT s_fs_wp;

static void toggle_fullscreen(HWND h)
{
    int previous = s_fs;
    if (!s_fs) {
        MONITORINFO mi;
        memset(&mi, 0, sizeof mi);
        mi.cbSize = sizeof mi;
        memset(&s_fs_wp, 0, sizeof s_fs_wp);
        s_fs_wp.length = sizeof s_fs_wp;
        if (!GetWindowPlacement(h, &s_fs_wp) ||
            !GetMonitorInfoA(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi))
            return;
        s_fs_style = GetWindowLongA(h, GWL_STYLE);
        s_fs = 1;
        SetWindowLongA(h, GWL_STYLE, (s_fs_style & ~WS_OVERLAPPEDWINDOW) | WS_POPUP);
        SetWindowPos(h, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
                     mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                     SWP_NOOWNERZORDER | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        logf_("F11: borderless fullscreen %ldx%ld\n", (long)(mi.rcMonitor.right - mi.rcMonitor.left),
              (long)(mi.rcMonitor.bottom - mi.rcMonitor.top));
    } else {
        s_fs = 0;
        SetWindowLongA(h, GWL_STYLE, s_fs_style);
        SetWindowPlacement(h, &s_fs_wp);
        SetWindowPos(h, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
                     SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        logf_("F11: windowed\n");
    }
    fprintf(stderr, "[VIDEO] change Fullscreen: %s -> %s\n", previous ? "On" : "Off", s_fs ? "On" : "Off");
    video_log_state("fullscreen-change");
}

/* The player build starts fullscreen and remembers the last mode in
 * %LOCALAPPDATA%\NHLHitz2003\settings.ini ("fullscreen=1" or "fullscreen=0"). */
static int settings_path(char *out, size_t n)
{
    char base[MAX_PATH];
    if (!hitz_base_a(base, sizeof base) || strlen(base) > MAX_PATH - 40)
        return 0;
    snprintf(out, n, "%s\\NHLHitz2003", base);
    CreateDirectoryA(out, NULL);
    snprintf(out, n, "%s\\NHLHitz2003\\settings.ini", base);
    return 1;
}

static int want_fullscreen_at_start(void)
{
    char path[MAX_PATH];
    if (!settings_path(path, sizeof path)) return 1;
    return GetPrivateProfileIntA("display", "fullscreen", 1, path) != 0;
}

static void save_fullscreen_setting(int fs)
{
    char path[MAX_PATH];
    if (settings_path(path, sizeof path))
        WritePrivateProfileStringA("display", "fullscreen", fs ? "1" : "0", path);
}


/* F11 or Alt+Enter: switch, and remember the choice. */
static void user_toggle_fullscreen(HWND h)
{
    static DWORD last;
    DWORD now = GetTickCount();
    if (now - last < 400) return;          /* a switch still settling: ignore the extra press */
    last = now;
    toggle_fullscreen(h);
    save_fullscreen_setting(s_fs);
    if (s_q_active && s_q_hwnd) {          /* an open overlay is shown again over the new window */
        ShowWindow(s_q_hwnd, SW_SHOWNOACTIVATE);
        SetWindowPos(s_q_hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        s_q_cw = 0;
        quit_draw();
    }
}

/* RECOMP_ASPECT_4_3, windowed: the window itself keeps a 4:3 client area, so there are no
 * bars; they appear only in F11 fullscreen, where the monitor's shape is fixed. */
static int aspect_window(void)
{
    return aspect_on() && !s_fs && !s_stretch;
}

/* Width and height the frame (borders, title bar) adds to the client area. */
static void aspect_frame(HWND h, int *fw, int *fh, RECT *ins)
{
    RECT r = { 0, 0, 0, 0 };
    AdjustWindowRectEx(&r, (DWORD)GetWindowLongA(h, GWL_STYLE), FALSE,
                       (DWORD)GetWindowLongA(h, GWL_EXSTYLE));
    *fw = r.right - r.left;
    *fh = r.bottom - r.top;
    if (ins) *ins = r;
}

#define ASP_MIN_W 320   /* smallest client: 320x240 */

static int asp_h_of(int cw) { return (int)((float)cw / ws_present_aspect() + 0.5f); }
static int asp_w_of(int ch) { return (int)((float)ch * ws_present_aspect() + 0.5f); }

/* Keep a 4:3 client no bigger than Windows lets a window be (SM_C?MAXTRACK), so the clamp
 * Windows applies afterwards never cuts one side off. */
static void asp_cap(int fw, int fh, int *cw, int *ch)
{
    int mw = GetSystemMetrics(SM_CXMAXTRACK) - fw, mh = GetSystemMetrics(SM_CYMAXTRACK) - fh;
    if (*cw > mw) { *cw = mw; *ch = asp_h_of(*cw); }
    if (*ch > mh) { *ch = mh; *cw = asp_w_of(*ch); }
}

/* WM_SIZING: fix the dragged rectangle so its client area is 4:3. Side edges set the height
 * from the width (growing down), top/bottom edges the width from the height (growing right),
 * corners follow whichever dimension the drag asks more of; the edges opposite the one being
 * dragged stay put. */
static void aspect_sizing(HWND h, int edge, RECT *rc)
{
    int fw, fh, cw, ch, top, left;
    aspect_frame(h, &fw, &fh, NULL);
    cw = (rc->right - rc->left) - fw;
    ch = (rc->bottom - rc->top) - fh;
    if (cw < ASP_MIN_W) cw = ASP_MIN_W;
    if (ch < asp_h_of(ASP_MIN_W)) ch = asp_h_of(ASP_MIN_W);
    switch (edge) {
    case WMSZ_LEFT: case WMSZ_RIGHT:
        ch = asp_h_of(cw); break;
    case WMSZ_TOP: case WMSZ_BOTTOM:
        cw = asp_w_of(ch); break;
    default:                                        /* corners */
        if ((float)cw >= (float)ch * ws_present_aspect()) ch = asp_h_of(cw); else cw = asp_w_of(ch);
        break;
    }
    asp_cap(fw, fh, &cw, &ch);                      /* within the max track size */
    top = (edge == WMSZ_TOP || edge == WMSZ_TOPLEFT || edge == WMSZ_TOPRIGHT);
    left = (edge == WMSZ_LEFT || edge == WMSZ_TOPLEFT || edge == WMSZ_BOTTOMLEFT);
    if (top) rc->top = rc->bottom - (ch + fh); else rc->bottom = rc->top + ch + fh;
    if (left) rc->left = rc->right - (cw + fw); else rc->right = rc->left + cw + fw;
}

/* WM_GETMINMAXINFO: maximise to the largest 4:3 client area that fits the monitor's work
 * area under the title bar, centred (the side borders hang off-screen as usual), and keep
 * the minimum track size at a 320x240 client. */
static void aspect_minmax(HWND h, MINMAXINFO *mm)
{
    MONITORINFO mi;
    RECT ins;
    int fw, fh, ww, wh, cap, cw, ch;
    aspect_frame(h, &fw, &fh, &ins);
    mm->ptMinTrackSize.x = ASP_MIN_W + fw;
    mm->ptMinTrackSize.y = asp_h_of(ASP_MIN_W) + fh;
    memset(&mi, 0, sizeof mi);
    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoA(MonitorFromWindow(h, MONITOR_DEFAULTTOPRIMARY), &mi)) return;
    ww = mi.rcWork.right - mi.rcWork.left;
    wh = mi.rcWork.bottom - mi.rcWork.top;
    cap = -ins.top - ins.bottom;                    /* title bar (top inset minus border) */
    ch = wh - cap;
    cw = asp_w_of(ch);
    if (cw > ww) { cw = ww; ch = asp_h_of(cw); }
    if (cw < 1 || ch < 1) return;
    /* ptMaxPosition is relative to the work area's origin. */
    mm->ptMaxSize.x = cw + fw;
    mm->ptMaxSize.y = ch + fh;
    mm->ptMaxPosition.x = (ww - cw) / 2 + ins.left;
    mm->ptMaxPosition.y = -ins.bottom;
    if (mm->ptMaxTrackSize.x < mm->ptMaxSize.x) mm->ptMaxTrackSize.x = mm->ptMaxSize.x;
    if (mm->ptMaxTrackSize.y < mm->ptMaxSize.y) mm->ptMaxTrackSize.y = mm->ptMaxSize.y;
}

/* WM_WINDOWPOSCHANGING: a resize that did not come through a drag (SetWindowPos, Aero snap,
 * restore) gets the largest 4:3 client area inside the size asked for, top-left kept. */
static void aspect_poschanging(HWND h, WINDOWPOS *p)
{
    int fw, fh, cw, ch;
    if (p->flags & SWP_NOSIZE) return;
    if (IsIconic(h) || IsZoomed(h)) return;         /* minimised; maximised uses MINMAXINFO */
    if (GetWindowLongA(h, GWL_STYLE) & WS_POPUP) return;
    aspect_frame(h, &fw, &fh, NULL);
    cw = p->cx - fw;
    ch = p->cy - fh;
    if (cw <= 0 || ch <= 0) return;
    if (abs(cw * 3 - ch * 4) <= 4) return;          /* already 4:3 (to rounding) */
    if (cw * 3 > ch * 4) cw = asp_w_of(ch); else ch = asp_h_of(cw);
    asp_cap(fw, fh, &cw, &ch);
    p->cx = cw + fw;
    p->cy = ch + fh;
}

static ID3D11RenderTargetView *s_asp_rtv;
static ID3D11VertexShader *s_asp_vs;
static ID3D11PixelShader *s_asp_ps;
static ID3D11SamplerState *s_asp_smp;
static int s_asp_fail, s_asp_busy;
static RenderTarget *s_asp_last;     /* the last presented game image (valid between flips) */

/* The game image is drawn at the F1 resolution (up to 5x) and shown at whatever size the window is.
 * Shrinking it with one bilinear tap throws most of those pixels away, so a high resolution would look
 * no better than a low one (and shimmer). Instead each output pixel averages the block of source
 * pixels it covers (a box filter): cb = { source width, source height, source pixels per output
 * pixel across, and down }. When the image is shown at or above its own size this is one tap, as before. */
static const char k_hlsl_aspect[] =
"Texture2D t0 : register(t0);\n"
"SamplerState s0 : register(s0);\n"
"cbuffer C : register(b0) { float4 src; };\n"
"struct V { float4 p : SV_Position; float2 uv : TEXCOORD0; };\n"
"V vs_a(uint id : SV_VertexID) { V o; float2 p = float2((id << 1) & 2, id & 2);\n"
"  o.uv = p; o.p = float4(p * float2(2, -2) + float2(-1, 1), 0, 1); return o; }\n"
"float4 ps_a(V i) : SV_Target {\n"
"  float2 r = max(src.zw, 1.0);\n"
"  int nx = (int)min(ceil(r.x), 8.0), ny = (int)min(ceil(r.y), 8.0);\n"
"  float3 sum = 0; float2 c = i.uv * src.xy;\n"
"  for (int y = 0; y < ny; y++) for (int x = 0; x < nx; x++) {\n"
"    float2 o = ((float2(x, y) + 0.5) / float2(nx, ny) - 0.5) * r;\n"
"    sum += t0.Sample(s0, (c + o) / src.xy).rgb; }\n"
"  return float4(sum / (nx * ny), 1.0); }\n";
static ID3D11Buffer *s_asp_cb;

static int aspect_init(void)
{
    ID3DBlob *b0, *b1;
    D3D11_SAMPLER_DESC d;

    if (s_asp_vs) return 1;
    if (s_asp_fail) return 0;
    s_asp_fail = 1;
    b0 = compile_hlsl_src(k_hlsl_aspect, sizeof k_hlsl_aspect - 1, "vs_a", "vs_4_0");
    b1 = compile_hlsl_src(k_hlsl_aspect, sizeof k_hlsl_aspect - 1, "ps_a", "ps_4_0");
    memset(&d, 0, sizeof d);
    d.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    d.AddressU = d.AddressV = d.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    d.MaxLOD = D3D11_FLOAT32_MAX;
    if (b0 && b1 &&
        SUCCEEDED(shader_create_vs(b0, &s_asp_vs)) &&
        SUCCEEDED(shader_create_ps(b1, &s_asp_ps)) &&
        SUCCEEDED(ID3D11Device_CreateSamplerState(g.dev, &d, &s_asp_smp))) {
        D3D11_BUFFER_DESC bd;
        memset(&bd, 0, sizeof bd);
        bd.ByteWidth = 16; bd.Usage = D3D11_USAGE_DYNAMIC; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (SUCCEEDED(ID3D11Device_CreateBuffer(g.dev, &bd, NULL, &s_asp_cb)))
            s_asp_fail = 0;
    }
    if (b0) ID3D10Blob_Release(b0);
    if (b1) ID3D10Blob_Release(b1);
    if (s_asp_fail) { logf_("4:3: shader setup failed: stretching instead\n"); s_asp_vs = NULL; }
    return !s_asp_fail;
}

/* ---- post-processing: one full-screen pass over the scaled image ----------------------------
 * FXAA (the classic console variant: luma edge test, blend along the edge), then contrast-adaptive
 * sharpening in the style of AMD CAS (sharpen less where local contrast is already high, so no
 * halos), then an optional subtle grade (vibrance that favours dull colours, a 6% contrast lift). */
static const char k_hlsl_post[] =
"Texture2D t0 : register(t0);\n"
"SamplerState s0 : register(s0);\n"
"cbuffer P : register(b0) { float4 inv; float4 opt; };\n"
"struct V { float4 p : SV_Position; float2 uv : TEXCOORD0; };\n"
"V vs_p(uint id : SV_VertexID) { V o; float2 p = float2((id << 1) & 2, id & 2);\n"
"  o.uv = p; o.p = float4(p * float2(2, -2) + float2(-1, 1), 0, 1); return o; }\n"
"float3 S(float2 uv) { return t0.SampleLevel(s0, uv, 0).rgb; }\n"
"float L(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }\n"
"float3 fxaa(float2 uv) {\n"
"  float2 px = inv.xy;\n"
"  float3 rNW = S(uv + float2(-1, -1) * px), rNE = S(uv + float2(1, -1) * px);\n"
"  float3 rSW = S(uv + float2(-1, 1) * px), rSE = S(uv + float2(1, 1) * px), rM = S(uv);\n"
"  float lNW = L(rNW), lNE = L(rNE), lSW = L(rSW), lSE = L(rSE), lM = L(rM);\n"
"  float lMin = min(lM, min(min(lNW, lNE), min(lSW, lSE)));\n"
"  float lMax = max(lM, max(max(lNW, lNE), max(lSW, lSE)));\n"
"  if (lMax - lMin < max(0.0312, lMax * 0.125)) return rM;\n"
"  float2 dir = float2(-((lNW + lNE) - (lSW + lSE)), (lNW + lSW) - (lNE + lSE));\n"
"  float red = max((lNW + lNE + lSW + lSE) * (0.25 / 8.0), 1.0 / 128.0);\n"
"  dir = clamp(dir * (1.0 / (min(abs(dir.x), abs(dir.y)) + red)), -8.0, 8.0) * px;\n"
"  float3 a = 0.5 * (S(uv + dir * (1.0 / 3.0 - 0.5)) + S(uv + dir * (2.0 / 3.0 - 0.5)));\n"
"  float3 b = a * 0.5 + 0.25 * (S(uv - dir * 0.5) + S(uv + dir * 0.5));\n"
"  float lb = L(b);\n"
"  return (lb < lMin || lb > lMax) ? a : b; }\n"
"float4 ps_p(V i) : SV_Target {\n"
"  float2 uv = i.uv, px = inv.xy;\n"
"  float3 e = opt.x > 0.5 ? fxaa(uv) : S(uv);\n"
"  if (opt.y > 0.0) {\n"
"    float3 b = S(uv + float2(0, -1) * px), d = S(uv + float2(-1, 0) * px);\n"
"    float3 f = S(uv + float2(1, 0) * px), h = S(uv + float2(0, 1) * px);\n"
"    float3 mn = min(e, min(min(b, d), min(f, h))), mx = max(e, max(max(b, d), max(f, h)));\n"
"    float3 amp = sqrt(saturate(min(mn, 1.0 - mx) / max(mx, 1e-4)));\n"
"    float3 w = amp * (-1.0 / lerp(8.0, 5.0, opt.y));\n"
"    e = saturate((b * w + d * w + f * w + h * w + e) / (1.0 + 4.0 * w)); }\n"
"  if (opt.z > 0.5) {\n"
"    float l = L(e), sat = max(e.r, max(e.g, e.b)) - min(e.r, min(e.g, e.b));\n"
"    e = lerp(l.xxx, e, 1.0 + 0.35 * (1.0 - sat));\n"
"    e = saturate((e - 0.5) * 1.06 + 0.5); }\n"
"  return float4(e, 1.0); }\n";
static ID3D11VertexShader *s_pp_vs;
static ID3D11PixelShader *s_pp_ps;
static ID3D11Buffer *s_pp_cb;
static ID3D11Texture2D *s_pp_tex;
static ID3D11RenderTargetView *s_pp_rtv;
static ID3D11ShaderResourceView *s_pp_srv;
static UINT s_pp_w, s_pp_h;
static int s_pp_fail;

/* The intermediate image (the window's size) the scaling pass draws into when post is on. */
static int pp_ensure(UINT w, UINT h)
{
    D3D11_TEXTURE2D_DESC td;
    if (s_pp_fail) return 0;
    if (!s_pp_vs) {
        ID3DBlob *b0 = compile_hlsl_src(k_hlsl_post, sizeof k_hlsl_post - 1, "vs_p", "vs_4_0");
        ID3DBlob *b1 = compile_hlsl_src(k_hlsl_post, sizeof k_hlsl_post - 1, "ps_p", "ps_4_0");
        D3D11_BUFFER_DESC bd;
        memset(&bd, 0, sizeof bd);
        bd.ByteWidth = 32; bd.Usage = D3D11_USAGE_DYNAMIC; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (!b0 || !b1 || FAILED(shader_create_vs(b0, &s_pp_vs)) || FAILED(shader_create_ps(b1, &s_pp_ps)) ||
            FAILED(ID3D11Device_CreateBuffer(g.dev, &bd, NULL, &s_pp_cb))) {
            s_pp_fail = 1; s_pp_vs = NULL;
            logf_("post-processing: shader setup failed, disabled\n");
        }
        if (b0) ID3D10Blob_Release(b0);
        if (b1) ID3D10Blob_Release(b1);
        if (s_pp_fail) return 0;
    }
    if (s_pp_tex && s_pp_w == w && s_pp_h == h) return 1;
    if (s_pp_srv) { ID3D11ShaderResourceView_Release(s_pp_srv); s_pp_srv = NULL; }
    if (s_pp_rtv) { ID3D11RenderTargetView_Release(s_pp_rtv); s_pp_rtv = NULL; }
    if (s_pp_tex) { ID3D11Texture2D_Release(s_pp_tex); s_pp_tex = NULL; }
    memset(&td, 0, sizeof td);
    td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(ID3D11Device_CreateTexture2D(g.dev, &td, NULL, &s_pp_tex)) ||
        FAILED(ID3D11Device_CreateRenderTargetView(g.dev, (ID3D11Resource *)s_pp_tex, NULL, &s_pp_rtv)) ||
        FAILED(ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)s_pp_tex, NULL, &s_pp_srv))) {
        logf_("post-processing: %ux%u intermediate failed\n", w, h);
        if (s_pp_rtv) { ID3D11RenderTargetView_Release(s_pp_rtv); s_pp_rtv = NULL; }
        if (s_pp_tex) { ID3D11Texture2D_Release(s_pp_tex); s_pp_tex = NULL; }
        return 0;
    }
    s_pp_w = w; s_pp_h = h;
    return 1;
}

/* Draw r's image 4:3 into the window-sized back buffer and present. 0: not presented. */
#ifdef HITZ_LINUX
/* Linux: the quit / settings overlays have no window of their own (no layered windows under Wayland or
 * gamescope). hitz_linux_win.c keeps their pixels; they are drawn here over the frame before it is
 * presented, and while the game is paused behind one, the last frame (s_lx_keep) is shown again with
 * the overlay on top whenever it changes. The pixels are premultiplied BGRA, like UpdateLayeredWindow's. */

static ID3D11VertexShader *s_lx_vs;
static ID3D11PixelShader *s_lx_ps;
static ID3D11BlendState *s_lx_blend;
static ID3D11SamplerState *s_lx_smp;
static ID3D11Texture2D *s_lx_tex, *s_lx_keep;
static ID3D11ShaderResourceView *s_lx_srv;
static int s_lx_w, s_lx_h, s_lx_fail;
static unsigned s_lx_serial = ~0u, s_lx_shown = ~0u;

static int lx_init(void)
{
    ID3DBlob *b0, *b1;
    D3D11_SAMPLER_DESC sd;
    D3D11_BLEND_DESC bd;
    if (s_lx_vs) return 1;
    if (s_lx_fail) return 0;
    s_lx_fail = 1;
    b0 = compile_hlsl_src(k_hlsl_lxov, sizeof k_hlsl_lxov - 1, "vs_o", "vs_4_0");
    b1 = compile_hlsl_src(k_hlsl_lxov, sizeof k_hlsl_lxov - 1, "ps_o", "ps_4_0");
    memset(&sd, 0, sizeof sd);
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    memset(&bd, 0, sizeof bd);
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE; bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE; bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (b0 && b1 && SUCCEEDED(shader_create_vs(b0, &s_lx_vs)) && SUCCEEDED(shader_create_ps(b1, &s_lx_ps)) &&
        SUCCEEDED(ID3D11Device_CreateSamplerState(g.dev, &sd, &s_lx_smp)) &&
        SUCCEEDED(ID3D11Device_CreateBlendState(g.dev, &bd, &s_lx_blend)))
        s_lx_fail = 0;
    if (b0) ID3D10Blob_Release(b0);
    if (b1) ID3D10Blob_Release(b1);
    if (s_lx_fail) { logf_("linux overlay: shader setup failed (the overlays will not show)\n"); s_lx_vs = NULL; }
    return !s_lx_fail;
}

/* Keep a copy of the frame about to be presented (without the overlay): what a paused overlay redraws on. */
static void lx_keep(void)
{
    D3D11_TEXTURE2D_DESC bd, kd;
    if (!g.back) return;
    ID3D11Texture2D_GetDesc(g.back, &bd);
    if (s_lx_keep) {
        ID3D11Texture2D_GetDesc(s_lx_keep, &kd);
        if (kd.Width != bd.Width || kd.Height != bd.Height || kd.Format != bd.Format) { ID3D11Texture2D_Release(s_lx_keep); s_lx_keep = NULL; }
    }
    if (!s_lx_keep) {
        bd.BindFlags = 0; bd.MiscFlags = 0; bd.CPUAccessFlags = 0; bd.Usage = D3D11_USAGE_DEFAULT;
        if (FAILED(ID3D11Device_CreateTexture2D(g.dev, &bd, NULL, &s_lx_keep))) { s_lx_keep = NULL; return; }
    }
    batch_copy(g.ctx, (ID3D11Resource *)s_lx_keep, (ID3D11Resource *)g.back);
}

static void lx_overlay_draw(void)
{
    const uint32_t *px;
    int w, h;
    unsigned serial;
    D3D11_TEXTURE2D_DESC bd;
    D3D11_VIEWPORT vp;
    ID3D11RenderTargetView *rtv = NULL;
    ID3D11ShaderResourceView *nos = NULL;
    if (!g.back || !hitz_lx_overlay(&px, &w, &h, &serial) || !lx_init()) return;
    if (!s_lx_tex || w != s_lx_w || h != s_lx_h) {
        D3D11_TEXTURE2D_DESC td;
        if (s_lx_srv) { ID3D11ShaderResourceView_Release(s_lx_srv); s_lx_srv = NULL; }
        if (s_lx_tex) { ID3D11Texture2D_Release(s_lx_tex); s_lx_tex = NULL; }
        memset(&td, 0, sizeof td);
        td.Width = (UINT)w; td.Height = (UINT)h; td.MipLevels = 1; td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(ID3D11Device_CreateTexture2D(g.dev, &td, NULL, &s_lx_tex)) ||
            FAILED(ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)s_lx_tex, NULL, &s_lx_srv))) {
            if (s_lx_tex) { ID3D11Texture2D_Release(s_lx_tex); s_lx_tex = NULL; }
            s_lx_srv = NULL; return;
        }
        s_lx_w = w; s_lx_h = h; s_lx_serial = ~0u;
    }
    if (serial != s_lx_serial) { batch_update(g.ctx, (ID3D11Resource *)s_lx_tex, 0, NULL, px, (UINT)w * 4u, 0); s_lx_serial = serial; }
    if (FAILED(ID3D11Device_CreateRenderTargetView(g.dev, (ID3D11Resource *)g.back, NULL, &rtv))) return;
    ID3D11Texture2D_GetDesc(g.back, &bd);
    bind_targets(g.ctx, 1, &rtv, NULL);
    bind_blend(g.ctx, s_lx_blend, NULL, 0xFFFFFFFFu);
    bind_depth(g.ctx, NULL, 0);
    bind_raster(g.ctx, NULL);
    vp.TopLeftX = 0.0f; vp.TopLeftY = 0.0f; vp.Width = (float)bd.Width; vp.Height = (float)bd.Height;
    vp.MinDepth = 0.0f; vp.MaxDepth = 1.0f;
    bind_viewports(g.ctx, 1, &vp);
    bind_layout(g.ctx, NULL);
    bind_topology(g.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    bind_vs(g.ctx, s_lx_vs, NULL, 0);
    bind_ps(g.ctx, s_lx_ps, NULL, 0);
    bind_pssrv(g.ctx, 0, 1, &s_lx_srv);
    bind_samplers(g.ctx, 0, 1, &s_lx_smp);
    batch_draw_immediate(g.ctx, 3, 0);
    bind_pssrv(g.ctx, 0, 1, &nos);
    bind_targets(g.ctx, 0, NULL, NULL);
    bind_blend(g.ctx, NULL, NULL, 0xFFFFFFFFu);
    ID3D11RenderTargetView_Release(rtv);
    s_lx_shown = serial;
}

/* Just before every Present. */
static void lx_before_present(void) { lx_keep(); lx_overlay_draw(); }

/* While paused behind an overlay: show the kept frame with the overlay again when it changed. */
static void lx_overlay_repaint(void)
{
    const uint32_t *px;
    int w, h;
    unsigned serial;
    if (!g.swap || !g.back || !s_lx_keep || !hitz_lx_overlay(&px, &w, &h, &serial) || serial == s_lx_shown) return;
    batch_copy(g.ctx, (ID3D11Resource *)g.back, (ID3D11Resource *)s_lx_keep);
    lx_overlay_draw();
    IDXGISwapChain_Present(g.swap, 1, 0);
}
#else
static void lx_before_present(void) {}
static void lx_overlay_repaint(void) {}
#endif

static int present_aspect(RenderTarget *r)
{
    static int nfail;
    RECT cr;
    uint32_t cw, ch, vw, vh;
    D3D11_VIEWPORT vp;
    const float black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    ID3D11ShaderResourceView *nos = NULL;
    ID3D11RenderTargetView *dst;
    HRESULT hr;

    if (!g.swap && !ensure_swap((uint32_t)asp_w_of((int)r->h), r->h)) return 0;   /* first frame: window sized to the image's shape */
    if (!aspect_init()) return 0;
    if (!GetClientRect(g.hwnd, &cr)) return 0;
    cw = (uint32_t)(cr.right - cr.left); ch = (uint32_t)(cr.bottom - cr.top);
    if (!cw || !ch) return 0;                              /* minimised */
    if (cw != g.swap_w || ch != g.swap_h || !g.back) {
        bind_targets(g.ctx, 0, NULL, NULL);
        if (s_asp_rtv) { ID3D11RenderTargetView_Release(s_asp_rtv); s_asp_rtv = NULL; }
        if (g.back) { ID3D11Texture2D_Release(g.back); g.back = NULL; }
        ID3D11DeviceContext_Flush(g.ctx);
        hr = IDXGISwapChain_ResizeBuffers(g.swap, 0, cw, ch, DXGI_FORMAT_UNKNOWN, 0);
        if (FAILED(hr)) { if (nfail++ < 5) logf_("4:3: ResizeBuffers %ux%u 0x%08lX\n", cw, ch, (unsigned long)hr); return 0; }
        hr = IDXGISwapChain_GetBuffer(g.swap, 0, &IID_ID3D11Texture2D, (void **)&g.back);
        if (FAILED(hr)) { g.back = NULL; if (nfail++ < 5) logf_("4:3: GetBuffer 0x%08lX\n", (unsigned long)hr); return 0; }
        g.swap_w = cw; g.swap_h = ch;
        logf_("4:3: swap chain %ux%u\n", cw, ch);
    }
    if (!s_asp_rtv && FAILED(ID3D11Device_CreateRenderTargetView(g.dev, (ID3D11Resource *)g.back, NULL, &s_asp_rtv)))
        { s_asp_rtv = NULL; return 0; }
    if (!r->srv && FAILED(ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)r->tex, NULL, &r->srv)))
        { r->srv = NULL; return 0; }
    {   /* largest rectangle of the image's shape (4:3, or wider with widescreen) that fits */
        float a = ws_present_aspect();
        vh = ch; vw = (uint32_t)((float)ch * a + 0.5f);
        if (vw > cw) { vw = cw; vh = (uint32_t)((float)cw / a + 0.5f); }
    }
    if (s_stretch) { vw = cw; vh = ch; }                  /* F1 "Stretch image": fill the window */
    dst = (post_any() && pp_ensure(cw, ch)) ? s_pp_rtv : s_asp_rtv;   /* post on: scale into the intermediate */
    bind_targets(g.ctx, 1, &dst, NULL);
    batch_clear_color(g.ctx, dst, black);
    bind_blend(g.ctx, NULL, NULL, 0xFFFFFFFFu);
    bind_depth(g.ctx, NULL, 0);
    bind_raster(g.ctx, NULL);
    vp.TopLeftX = (float)((cw - vw) / 2u); vp.TopLeftY = (float)((ch - vh) / 2u);
    vp.Width = (float)vw; vp.Height = (float)vh;
    vp.MinDepth = 0.0f; vp.MaxDepth = 1.0f;
    bind_viewports(g.ctx, 1, &vp);
    if (s_wsx_applied > 1.0f && !ws_wide_frame() && !ws_menu_on() && !(s_ws_title_seen && g.flips - s_ws_title_flip <= 1u)) {
        /* Widescreen menu frame: the game drew a 4:3 picture in the middle of the wide surface
         * and does not clear it, so the sides may still hold an older wide frame (the pause
         * menu showed the previous gameplay image there). Present only the middle 4:3. */
        static ID3D11RasterizerState *sc_rs;
        D3D11_RECT sc;
        float side = vp.Width * (1.0f - 1.0f / s_wsx_applied) * 0.5f;
        if (!sc_rs) {
            D3D11_RASTERIZER_DESC rd;
            memset(&rd, 0, sizeof rd);
            rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE;
            rd.DepthClipEnable = TRUE; rd.ScissorEnable = TRUE;
            if (FAILED(ID3D11Device_CreateRasterizerState(g.dev, &rd, &sc_rs))) sc_rs = NULL;
        }
        if (sc_rs) {
            sc.left = (LONG)(vp.TopLeftX + side + 0.5f); sc.right = (LONG)(vp.TopLeftX + vp.Width - side + 0.5f);
            sc.top = (LONG)vp.TopLeftY; sc.bottom = (LONG)(vp.TopLeftY + vp.Height);
            bind_raster(g.ctx, sc_rs);
            ID3D11DeviceContext_RSSetScissorRects(g.ctx, 1, &sc);
        }
    }
    bind_layout(g.ctx, NULL);
    bind_topology(g.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    bind_vs(g.ctx, s_asp_vs, NULL, 0);
    ID3D11DeviceContext_GSSetShader(g.ctx, NULL, NULL, 0);
    {   /* source size and how many source pixels one output pixel covers */
        D3D11_MAPPED_SUBRESOURCE mp;
        if (SUCCEEDED(batch_map(g.ctx, (ID3D11Resource *)s_asp_cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) {
            float c[4];
            c[0] = (float)rt_phys_w(r->w, r->h); c[1] = (float)rt_phys_h(r->h);
            c[2] = c[0] / (float)vw; c[3] = c[1] / (float)vh;
            memcpy(mp.pData, c, sizeof c);
            ID3D11DeviceContext_Unmap(g.ctx, (ID3D11Resource *)s_asp_cb, 0);
        }
        bind_pscb(g.ctx, 0, 1, &s_asp_cb);
    }
    bind_ps(g.ctx, s_asp_ps, NULL, 0);
    bind_pssrv(g.ctx, 0, 1, &r->srv);
    bind_samplers(g.ctx, 0, 1, &s_asp_smp);
    batch_draw_immediate(g.ctx, 3, 0);
    bind_pssrv(g.ctx, 0, 1, &nos);
    if (dst == s_pp_rtv) {   /* post pass: intermediate -> back buffer, the whole window */
        static const float sharp[4] = { 0.0f, 0.35f, 0.6f, 0.85f };
        D3D11_MAPPED_SUBRESOURCE mp;
        bind_targets(g.ctx, 1, &s_asp_rtv, NULL);
        bind_raster(g.ctx, NULL);
        vp.TopLeftX = vp.TopLeftY = 0.0f; vp.Width = (float)cw; vp.Height = (float)ch;
        bind_viewports(g.ctx, 1, &vp);
        if (SUCCEEDED(batch_map(g.ctx, (ID3D11Resource *)s_pp_cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) {
            float c[8];
            c[0] = 1.0f / (float)cw; c[1] = 1.0f / (float)ch; c[2] = c[3] = 0.0f;
            c[4] = (float)s_pp_fxaa; c[5] = sharp[s_pp_sharp & 3]; c[6] = (float)s_pp_color; c[7] = 0.0f;
            memcpy(mp.pData, c, sizeof c);
            ID3D11DeviceContext_Unmap(g.ctx, (ID3D11Resource *)s_pp_cb, 0);
        }
        bind_vs(g.ctx, s_pp_vs, NULL, 0);
        bind_ps(g.ctx, s_pp_ps, NULL, 0);
        bind_pscb(g.ctx, 0, 1, &s_pp_cb);
        bind_pssrv(g.ctx, 0, 1, &s_pp_srv);
        bind_samplers(g.ctx, 0, 1, &s_asp_smp);
        batch_draw_immediate(g.ctx, 3, 0);
        bind_pssrv(g.ctx, 0, 1, &nos);
    }
    {   /* FAST BOOT = SKIP: the boot screens still run (they cover the loading), fast-forwarded and
         * hidden, until the intro movie opens and the fast-forward ends (host_time.c) */
        extern int xbox_time_ff_active(void);
        static int skip = -1;
        if (skip < 0) skip = cfg_get_s("startup", "fast_intro", ENH_FAST_INTRO) == 2;
        if (skip && xbox_time_ff_active()) {
            static const float black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
            ID3D11DeviceContext_ClearRenderTargetView(g.ctx, s_asp_rtv, black);
        }
    }
    bind_targets(g.ctx, 0, NULL, NULL);
    lx_before_present();
    IDXGISwapChain_Present(g.swap, g.vsync ? 1 : 0, 0);
    s_asp_last = r;
    return 1;
}

/* WM_SIZE (resize, maximise, F11): redraw the last image at the new size straight away. */
static void aspect_on_size(void)
{
    if (!g.swap || !s_asp_last || s_asp_busy) return;
    s_asp_busy = 1;
    present_aspect(s_asp_last);
    s_asp_busy = 0;
}

/* Hitz 2003 sometimes presents with interval 0 even while its game clock
 * uses 60 Hz. Bound actual presentation independently of the guest's flip
 * marker so legal screens and menus cannot consume hundreds of frames/s.
 * The existing frame-rate setting selects the default; PRESENT_HZ=0 is an
 * explicit profiling escape hatch. */
static void pace_present(void)
{
    static LARGE_INTEGER frequency;
    static LONGLONG deadline;
    static unsigned previous_hz;
    LARGE_INTEGER now;
    unsigned hz = s_present_override >= 0 ? (unsigned)s_present_override : SET_FPS_HZ[s_fpsi];
    LONGLONG period;
    if (!hz) return;
    if (hz > 1000) hz = 1000;
    if (!frequency.QuadPart) QueryPerformanceFrequency(&frequency);
    period = frequency.QuadPart / hz;
    QueryPerformanceCounter(&now);
    if (!deadline || previous_hz != hz || now.QuadPart > deadline + period * 4)
        deadline = now.QuadPart;
    previous_hz = hz;
    while (now.QuadPart < deadline) {
        LONGLONG remaining_ms = (deadline - now.QuadPart) * 1000 / frequency.QuadPart;
        if (remaining_ms > 1) Sleep((DWORD)(remaining_ms - 1));
        else Sleep(0);
        QueryPerformanceCounter(&now);
    }
    deadline += period;
}

/* Optional buffered frame telemetry: no per-frame system/thread enumeration or
 * GPU synchronization. Intervals are renderer flips, not display scanout times. */
#include "d3d11_benchmark.inc"
static void frame_csv(void)
{
    static int checked;
    static FILE *out;
    static LARGE_INTEGER frequency, previous;
    static uint32_t draws, tris, compiles;
    static uint64_t draw_us, hash_us, decode_us, decodes, uploads;
    static uint64_t binds, emitted, skipped, cb_uploads, cb_skipped, cb_bytes, bulk_words, bulk_packets, physical, merged, flushes;
    static uint64_t pack_loads, pack_load_us, pack_create_us, pack_hits;
    uint64_t bw, bp;
    static uint64_t work_previous[14];
    uint64_t work[14];
    unsigned wi;
    LARGE_INTEGER now;
    if (!checked) {
        const char *path = getenv("RECOMP_FRAME_CSV");
        checked = 1;
        if (!path || !*path) return;
        out = fopen(path, "w");
        if (!out) { logf_("cannot open frame CSV: %s\n", path); return; }
        setvbuf(out, NULL, _IOFBF, 65536);
        fputs("tick_ms,flip,interval_ms,draws,triangles,draw_cpu_wall_ms,texture_hash_ms,texture_decode_ms,decodes,uploads,shader_compiles,bind_calls,bind_emitted,bind_skipped,cb_uploads,cb_skipped,cb_bytes,bulk_words,bulk_packets,physical_draws,merged_draws,batch_flushes,gvs_prepare_ms,gvs_submit_ms,gvs_guest_bytes,gvs_ring_map_ms,gvs_ring_copy_ms,gvs_ring_bytes,texture_upload_ms,texture_creates,texture_scratch_grows,pixel_hash_ms,pixel_hash_calls,pixel_hash_skips,vsh_export_hits,vsh_export_misses,pack_loads,pack_load_ms,pack_create_ms,pack_cache_hits,pack_cache_mb\n", out);
        QueryPerformanceFrequency(&frequency);
    }
    if (!out) return;
    QueryPerformanceCounter(&now);
    nv2a_pbx_bulk_stats(&bw,&bp);
    nv2a_pbx_gvs_work_stats(work);
    work[3]=s_ring_map_us;work[4]=s_ring_copy_us;work[5]=s_ring_bytes;work[6]=s_tex_upload_us;
    work[7]=s_tex_create_n;work[8]=s_tex_grow_n;work[9]=s_pxhash_us;work[10]=s_pxhash_n;work[11]=s_pxhash_skip_n;
    nv2a_vsh_export_stats(&work[12],&work[13]);
    if (previous.QuadPart) {
        fprintf(out, "%llu,%u,%.6f,%u,%u,%.3f,%.3f,%.3f,%llu,%llu,%u,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu",
                (unsigned long long)GetTickCount64(), g.flips,
                1000.0 * (double)(now.QuadPart-previous.QuadPart)/(double)frequency.QuadPart,
                g.draws-draws, g.tris-tris, (double)(s_draw_us-draw_us)/1000.0,
                (double)(s_hash_us-hash_us)/1000.0, (double)(s_dec_us-decode_us)/1000.0,
                (unsigned long long)(s_dec_n-decodes), (unsigned long long)(s_up_n-uploads),
                (uint32_t)s_sc_compiles-compiles,
                (unsigned long long)(s_bind_calls-binds),(unsigned long long)(s_bind_emitted-emitted),
                (unsigned long long)(s_bind_skipped-skipped),(unsigned long long)(s_cb_uploads-cb_uploads),
                (unsigned long long)(s_cb_skipped-cb_skipped),(unsigned long long)(s_cb_bytes-cb_bytes),
                (unsigned long long)(bw-bulk_words),(unsigned long long)(bp-bulk_packets),
                (unsigned long long)(s_physical_draws-physical),(unsigned long long)(s_merged_draws-merged),
                (unsigned long long)(s_batch_flushes-flushes));
        for(wi=0;wi<14;wi++){
            uint64_t delta=work[wi]-work_previous[wi];
            if(wi==0 || wi==1 || wi==3 || wi==4 || wi==6 || wi==9)fprintf(out,",%.3f",(double)delta/1000.0);
            else fprintf(out,",%llu",(unsigned long long)delta);
        }
        fprintf(out, ",%llu,%.3f,%.3f,%llu,%.1f", (unsigned long long)(s_pack_load_n-pack_loads),
                (double)(s_pack_load_us-pack_load_us)/1000.0, (double)(s_pack_create_us-pack_create_us)/1000.0,
                (unsigned long long)(s_pack_hit_n-pack_hits), (double)s_pack_gpu_bytes/1048576.0);
        fputc('\n',out);
    }
    memcpy(work_previous,work,sizeof work);
    if (!(g.flips % 300)) fflush(out);
    previous = now; draws = g.draws; tris = g.tris; draw_us = s_draw_us;
    hash_us = s_hash_us; decode_us = s_dec_us; decodes = s_dec_n; uploads = s_up_n;
    compiles = (uint32_t)s_sc_compiles;
    binds=s_bind_calls;emitted=s_bind_emitted;skipped=s_bind_skipped;
    cb_uploads=s_cb_uploads;cb_skipped=s_cb_skipped;cb_bytes=s_cb_bytes;bulk_words=bw;bulk_packets=bp;
    physical=s_physical_draws;merged=s_merged_draws;flushes=s_batch_flushes;
    pack_loads=s_pack_load_n;pack_load_us=s_pack_load_us;pack_create_us=s_pack_create_us;pack_hits=s_pack_hit_n;
}

/* Explicit diagnostic readback, independent of verbose periodic GPU reports.
 * The request file is consumed at most once/second. Captures block for GPU
 * readback: their logged interval must be excluded from performance windows. */
static void capture_requested_frame(RenderTarget *rt)
{
    static int checked;
    static const char *request;
    static ULONGLONG next_poll;
    static unsigned sequence;
    ULONGLONG now;
    char stem[540];
    const char *keep;
    if (!checked) { request=getenv("RECOMP_FRAME_CAPTURE_REQUEST"); checked=1; }
    if (!request || !*request || !rt) return;
    now=GetTickCount64();
    if (now<next_poll) return;
    next_poll=now+1000;
    if (GetFileAttributesA(request)==INVALID_FILE_ATTRIBUTES || !DeleteFileA(request)) return;
    if (strlen(request)>480) { logf_("capture request path too long\n"); return; }
    snprintf(stem,sizeof stem,"%s_%04u",request,++sequence);
    keep=g.dump_prefix;g.dump_prefix="";
    dump_tex(rt->tex,stem,0);
    g.dump_prefix=keep;
    logf_("CAPTURE tick_ms=%llu end_tick_ms=%llu flip=%u path=%s.bmp\n",
          (unsigned long long)now,(unsigned long long)GetTickCount64(),g.flips,stem);
}

/* ---- Controls screen (on by default; RECOMP_NEW_CONTROLS=0 keeps the game's own) -------------------------
 * Options > Controllers, with the recomp's panels in place of the game's (hitz_fe_patch.c moves the
 * screen's own content off screen and keeps its title). The game still owns the screen: navigation,
 * B to go back and the title's animation are its own. The two panels are drawn into the presented
 * image each frame (so they are part of the frame, dumps included) and slide like the game's do: the
 * button list in from the left, the pad box in from the right, at a constant 12 design units a frame
 * over 360 (measured from the game's own transitions with RECOMP_FB_DUMP_BURST), starting
 * RECOMP_CC_DELAY_IN frames after the screen changes, and back out RECOMP_CC_DELAY_OUT frames after B.
 * The screen itself: cc_input (remapping, help, pads, side panel), drawn by hm_controls_region. */
static int s_cc_on = -1, s_cc_state;            /* state: 0 off, 1 coming in or shown, 2 going out */
static uint32_t s_cc_t0, s_cc_t1;
static float s_cc_off_t1;
static int s_cc_sel, s_cc_dirty = 1;
static uint8_t s_cc_prev[HITZ_PADS_MAX][22];
#define CC_SPEED 12.0f
#define CC_TRAVEL 360.0f
static const struct { float x0, y0, w, h; } CC_REGION[2] = { { -300, -158, 352, 362 }, { 44, -125, 266, 330 } };
static struct { ID3D11Texture2D *tex; ID3D11ShaderResourceView *srv; int w, h; float s; } s_cc_tex[2];
static ID3D11VertexShader *s_cc_vs;
static ID3D11PixelShader *s_cc_ps;
static ID3D11Buffer *s_cc_cb;
static ID3D11BlendState *s_cc_blend;
static ID3D11SamplerState *s_cc_smp;
static int s_cc_fail;

static int cc_enabled(void)
{
    if (s_cc_on < 0) {
        const char *e = getenv("RECOMP_NEW_CONTROLS");
        s_cc_on = !(e && *e == '0');               /* on unless RECOMP_NEW_CONTROLS=0 */
        hitz_glyphs_set_clear(s_cc_on);              /* the old screen's bracket: an invisible marker */
    }
    return s_cc_on;
}

static int cc_delay(int out)
{
    const char *e = getenv(out ? "RECOMP_CC_DELAY_OUT" : "RECOMP_CC_DELAY_IN");
    return e ? atoi(e) : out ? 0 : 1;   /* measured: the game's panels move the frame after the load, and the frame after B */
}

/* recomp_manual.c, at every full-screen change ([FE] screen ...) */
static void fade_start(void);
static void cc_open(void);
static void cc_input_mode(void);
void hitz_fe_screen(const char *name)
{
    if (!_stricmp(name, "BEGIN_LOADING.fng")) fade_start();   /* the pre-match loading: fade instead */
    /* a new match, the menus, an intermission (the period summaries): the ice is fresh again */
    if (!_stricmp(name, "BEGIN_LOADING.fng") || !_stricmp(name, "bg.fng") || !_stricmp(name, "mainmenu.fng")
        || !_strnicmp(name, "period_", 7)) hitz_wear_reset();
    if (getenv("RECOMP_FB_DUMP_BURST")) fprintf(stderr, "[FE] screen %s at flip %u\n", name, (unsigned)g.flips);
    if (!cc_enabled()) return;
    if (!_stricmp(name, "configure_controller.fng")) {
        cc_open();
        fprintf(stderr, "[CC] controls screen at flip %u\n", (unsigned)g.flips);
    } else { s_cc_state = 0; cc_input_mode(); }
}

static int cc_setup(void)
{
    static const char src[] =
        "cbuffer R : register(b0) { float4 rect; float4 tint; };\n"
        "Texture2D t0 : register(t0); SamplerState s0 : register(s0);\n"
        "struct VO { float4 p : SV_Position; float2 uv : TEXCOORD0; };\n"
        "VO vs_cc(uint id : SV_VertexID) { VO o; float2 q = float2(id & 1, id >> 1);\n"
        "  o.p = float4(lerp(rect.x, rect.z, q.x), lerp(rect.y, rect.w, q.y), 0, 1); o.uv = q; return o; }\n"
        "float4 ps_cc(VO i) : SV_Target { return t0.Sample(s0, i.uv) * tint.a; }\n";
    ID3DBlob *b;
    D3D11_BUFFER_DESC bd;
    D3D11_BLEND_DESC bl;
    D3D11_SAMPLER_DESC sd;
    if (s_cc_vs || s_cc_fail) return !s_cc_fail;
    s_cc_fail = 1;
    if (!(b = compile_hlsl_src(src, sizeof src - 1, "vs_cc", "vs_4_0"))) return 0;
    if (FAILED(ID3D11Device_CreateVertexShader(g.dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &s_cc_vs))) { ID3D10Blob_Release(b); return 0; }
    ID3D10Blob_Release(b);
    if (!(b = compile_hlsl_src(src, sizeof src - 1, "ps_cc", "ps_4_0"))) return 0;
    if (FAILED(ID3D11Device_CreatePixelShader(g.dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &s_cc_ps))) { ID3D10Blob_Release(b); return 0; }
    ID3D10Blob_Release(b);
    memset(&bd, 0, sizeof bd);
    bd.ByteWidth = 32; bd.Usage = D3D11_USAGE_DEFAULT; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (FAILED(ID3D11Device_CreateBuffer(g.dev, &bd, NULL, &s_cc_cb))) return 0;
    memset(&bl, 0, sizeof bl);                                 /* premultiplied alpha over the frame */
    bl.RenderTarget[0].BlendEnable = TRUE;
    bl.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE; bl.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bl.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bl.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO; bl.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
    bl.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bl.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(ID3D11Device_CreateBlendState(g.dev, &bl, &s_cc_blend))) return 0;
    memset(&sd, 0, sizeof sd);
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;                /* drawn 1:1 at whole pixels */
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(ID3D11Device_CreateSamplerState(g.dev, &sd, &s_cc_smp))) return 0;
    s_cc_fail = 0;
    return 1;
}

/* the screen's rows: the game button each stands for (A B X Y White RT LT, in the game's own order:
 * pass / select player, guard puck / checking, ...) and the glyph of each physical button */
static const int CC_ROW_BTN[7] = { 0, 1, 2, 3, 5, 7, 6 };
static const int CC_PHYS_GLYPH[8] = { HG_A, HG_B, HG_X, HG_Y, HG_LB, HG_RB, HG_LT, HG_RT };
static int s_cc_pad, s_cc_focus, s_cc_side, s_cc_wait = -1, s_cc_help;
static uint32_t s_cc_wait_t, s_cc_note_t;
static const char *s_cc_note;

static void cc_note(const char *n) { s_cc_note = n; s_cc_note_t = g.flips; s_cc_dirty = 1; }
static int s_cc_overlay;                        /* the page in Rinkmastered Options (not the game's screen) */
static uint32_t s_cc_mark_last;                 /* the last frame the old screen's bracket was drawn */

/* the game sees B at most while the screen is up (it goes back with its own transition), nothing at all
 * while a new button is awaited or the help is open */
static void cc_input_mode(void)
{
    hitz_pads_screen_input(s_cc_state == 1 ? (s_cc_wait >= 0 || s_cc_help ? 2 : 1) : 0);
}

/* the screen opens: start where the game left the pads (a held A is not a press) */
static void cc_open(void)
{
    int p;
    s_cc_state = 1; s_cc_t0 = g.flips; s_cc_sel = 0; s_cc_focus = 0; s_cc_side = 0; s_cc_wait = -1;
    s_cc_help = 0; s_cc_note = NULL; s_cc_dirty = 1; s_cc_pad = 0;
    for (p = 0; p < HITZ_PADS_MAX; p++) if (hitz_pads_present(p)) { s_cc_pad = p; break; }
    for (p = 0; p < HITZ_PADS_MAX; p++) if (!hitz_pads_peek(p, s_cc_prev[p])) memset(s_cc_prev[p], 0, 22);
    s_cc_mark_last = g.flips;
    cc_input_mode();
}

/* Every frame: the old screen's bracket (drawn clear) tells whether the controls screen is up. It opens
 * the panels where no package load announces the screen (the pause menu shows a preloaded copy), and
 * closes them if the screen went away without a B. */
static void cc_watch(void)
{
    int i, drawn = 0;
    if (!cc_enabled()) return;
    for (i = 0; i < s_ntex; i++) if (s_tex[i].marker && s_tex[i].last_use == g.flips) { drawn = 1; break; }
    if (drawn) {
        if (s_cc_state == 0 && g.flips - s_cc_mark_last > 10) {
            cc_open();
            s_cc_t0 = g.flips - 1;
            fprintf(stderr, "[CC] controls screen shown at flip %u (no package load: the pause menu)\n", (unsigned)g.flips);
        }
        s_cc_mark_last = g.flips;
    } else if (s_cc_state == 1 && g.flips - s_cc_mark_last > 6) {
        s_cc_state = 0;
        cc_input_mode();
    }
}

static void cc_assign(int row, int phys)
{
    uint8_t m[8];
    int d = CC_ROW_BTN[row], old = 0, i;
    hitz_controls_get(s_cc_pad, m);
    for (i = 0; i < 8; i++) if (m[i] == d) old = i;
    if (old != phys) { m[old] = m[phys]; m[phys] = (uint8_t)d; }   /* the two buttons swap */
    hitz_controls_set(s_cc_pad, m);
}

/* one pad's presses this frame (edges against the last frame) */
static void cc_input(int p, const uint8_t *st, const uint8_t *pv)
{
    int i, up = (st[4] & 1) && !(pv[4] & 1), down = (st[4] & 2) && !(pv[4] & 2);
    int left = (st[4] & 4) && !(pv[4] & 4), right = (st[4] & 8) && !(pv[4] & 8), ed[8];
    for (i = 0; i < 8; i++) ed[i] = st[6 + i] > 0x40 && pv[6 + i] <= 0x40;
    if (s_cc_wait >= 0) {                        /* waiting: the pad being set up picks the button */
        if (p != s_cc_pad) return;
        if (up || down || left || right) { s_cc_wait = -1; s_cc_dirty = 1; return; }
        for (i = 0; i < 8; i++)
            if (ed[i]) { cc_assign(s_cc_wait, i); s_cc_wait = -1; s_cc_dirty = 1; return; }
        return;
    }
    if (s_cc_help) {                             /* the help panel: LB or B closes it */
        if (ed[4] || ed[1]) { s_cc_help = 0; s_cc_dirty = 1; }
        return;
    }
    if (ed[1] && s_cc_overlay) {                 /* B on the Rinkmastered Options page: back to its list */
        s_cc_overlay = 0; s_gm_page = 0; s_set_sel = gm_top_at(IT_CTRL); s_cc_dirty = 0;
        set_draw();
        return;
    }
    if (ed[1]) {                                 /* B: the game goes back; the panels slide out with it */
        float f = (float)((int)(g.flips - s_cc_t0) - cc_delay(0));
        s_cc_off_t1 = f < 0 ? -CC_TRAVEL : (-CC_TRAVEL + CC_SPEED * f > 0 ? 0 : -CC_TRAVEL + CC_SPEED * f);
        s_cc_state = 2; s_cc_t1 = g.flips;
        return;
    }
    if (ed[4]) { s_cc_help = 1; s_cc_dirty = 1; return; }
    if (ed[6] || ed[7]) {                        /* LT / RT: the previous / next connected pad */
        int k, n = s_cc_pad;
        for (k = 0; k < HITZ_PADS_MAX; k++) {
            n = (n + (ed[7] ? 1 : HITZ_PADS_MAX - 1)) % HITZ_PADS_MAX;
            if (hitz_pads_present(n)) break;
        }
        if (n != s_cc_pad) { s_cc_pad = n; s_cc_note = NULL; s_cc_dirty = 1; }
        return;
    }
    if (right && !s_cc_focus) { s_cc_focus = 1; s_cc_dirty = 1; }
    if (left && s_cc_focus) { s_cc_focus = 0; s_cc_dirty = 1; }
    if (up || down) {
        if (s_cc_focus) s_cc_side = (s_cc_side + (down ? 1 : 2)) % 3;
        else s_cc_sel = (s_cc_sel + (down ? 1 : 6)) % 7;
        s_cc_dirty = 1;
    }
    if (ed[0]) {
        if (!s_cc_focus) { s_cc_wait = s_cc_sel; s_cc_wait_t = g.flips; s_cc_dirty = 1; }
        else if (s_cc_side == 0) {
            hitz_controls_set_vibration(s_cc_pad, !hitz_controls_vibration(s_cc_pad));
            cc_note(hitz_controls_vibration(s_cc_pad) ? "VIBRATION ON" : "VIBRATION OFF");
        } else if (s_cc_side == 1) {
            uint8_t m[8];
            int q, v = hitz_controls_vibration(s_cc_pad);
            hitz_controls_get(s_cc_pad, m);
            for (q = 0; q < HITZ_PADS_MAX; q++) { hitz_controls_set(q, m); hitz_controls_set_vibration(q, v); }
            cc_note("APPLIED TO ALL PADS");
        } else {
            static const uint8_t id[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };
            hitz_controls_set(s_cc_pad, id);
            cc_note("BACK TO THE DEFAULT BUTTONS");
        }
    }
    if (ed[3] && !s_cc_focus) {                  /* Y: this pad back to the defaults */
        static const uint8_t id[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };
        hitz_controls_set(s_cc_pad, id);
        cc_note("BACK TO THE DEFAULT BUTTONS");
    }
}

/* Rinkmastered Options > CONTROLLERS...: the same screen as a page of the overlay. The game is held while
 * the overlay is up, so the pads are read directly (hitz_pads_raw); B goes back to the list. Notes stay
 * until the next change (the game's frame counter is still while it is held). */
static void cc_overlay_open(void)
{
    int p;
    s_cc_overlay = 1; s_gm_page = 2;
    s_cc_sel = 0; s_cc_focus = 0; s_cc_side = 0; s_cc_wait = -1; s_cc_help = 0; s_cc_note = NULL; s_cc_pad = 0;
    for (p = 0; p < HITZ_PADS_MAX; p++) if (hitz_pads_present(p)) { s_cc_pad = p; break; }
    for (p = 0; p < HITZ_PADS_MAX; p++) if (!hitz_pads_raw(p, s_cc_prev[p])) memset(s_cc_prev[p], 0, 22);
    set_draw();
}

static void cc_overlay_poll(void)
{
    int p;
    if (!s_cc_overlay) return;
    if (!s_q_active || s_gm_page != 2) { s_cc_overlay = 0; return; }
    for (p = 0; p < HITZ_PADS_MAX && s_cc_overlay; p++) {
        uint8_t st[22];
        if (!hitz_pads_raw(p, st)) continue;
        cc_input(p, st, s_cc_prev[p]);
        memcpy(s_cc_prev[p], st, 22);
    }
    if (s_cc_overlay && s_cc_dirty) { s_cc_dirty = 0; set_draw(); }
}

/* the screen's contents now */
static void cc_fill(HmControls *c)
{
    static const char *const with_[7] = { "PASS", "GUARD PUCK", "SHOOT", "DEKE", "ON FIRE", "TURBO", "DUMP PUCK" };
    static const char *const without_[7] = { "SELECT PLAYER", "CHECKING", "STICK CHECK", "DEKE", "ON FIRE", "TURBO", "BLOCK PUCK" };
    static char pad[16];
    uint8_t m[8];
    int i, q;
    memset(c, 0, sizeof *c);
    hitz_controls_get(s_cc_pad, m);
    for (i = 0; i < 7; i++) {
        c->with_puck[i] = with_[i]; c->without_puck[i] = without_[i]; c->glyph[i] = HG_A;
        for (q = 0; q < 8; q++) if (m[q] == CC_ROW_BTN[i]) c->glyph[i] = CC_PHYS_GLYPH[q];   /* who does it now */
    }
    for (q = 0; q < 8; q++) if (m[q] != q) c->custom = 1;
    snprintf(pad, sizeof pad, "PLAYER %d", s_cc_pad + 1);
    c->rows = 7; c->sel = s_cc_sel; c->focus = s_cc_focus; c->side_sel = s_cc_side; c->waiting = s_cc_wait;
    c->pulse = s_cc_overlay ? 200 : (int)(127 + 127 * sinf((float)g.flips * 0.15f)); c->help = s_cc_help;
    c->pad = pad; c->device = hitz_pads_present(s_cc_pad) ? "CONNECTED" : "NOT CONNECTED";
    c->vibration = hitz_controls_vibration(s_cc_pad);
    c->note = s_cc_note && (s_cc_overlay || g.flips - s_cc_note_t < 150) ? s_cc_note : NULL;
}

/* (re)draw a side's panel at s pixels per design unit into its texture */
static int cc_render(int side, float s)
{
    int w = (int)ceilf(CC_REGION[side].w * s), h = (int)ceilf(CC_REGION[side].h * s);
    uint32_t *px;
    HmControls c;
    cc_fill(&c);
    if (s_cc_tex[side].tex && (s_cc_tex[side].w != w || s_cc_tex[side].h != h)) {
        ID3D11ShaderResourceView_Release(s_cc_tex[side].srv); ID3D11Texture2D_Release(s_cc_tex[side].tex);
        memset(&s_cc_tex[side], 0, sizeof s_cc_tex[side]);
    }
    if (!s_cc_tex[side].tex) {
        D3D11_TEXTURE2D_DESC td;
        memset(&td, 0, sizeof td);
        td.Width = (UINT)w; td.Height = (UINT)h; td.MipLevels = 1; td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(ID3D11Device_CreateTexture2D(g.dev, &td, NULL, &s_cc_tex[side].tex))) return 0;
        if (FAILED(ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)s_cc_tex[side].tex, NULL, &s_cc_tex[side].srv))) {
            ID3D11Texture2D_Release(s_cc_tex[side].tex); s_cc_tex[side].tex = NULL; return 0;
        }
        s_cc_tex[side].w = w; s_cc_tex[side].h = h;
    }
    if (!(px = (uint32_t *)malloc((size_t)w * h * 4))) return 0;
    hm_controls_region(px, w, h, s, CC_REGION[side].x0, CC_REGION[side].y0, side, &c);
    batch_update(g.ctx, (ID3D11Resource *)s_cc_tex[side].tex, 0, NULL, px, (UINT)w * 4, 0);
    free(px);
    s_cc_tex[side].s = s;
    return 1;
}

/* once per presented frame, before the image is presented (and dumped) */
static void cc_frame(RenderTarget *best)
{
    float off, s;
    UINT W, H;
    int side, p;
    float ox;
    if (!s_cc_state || !best || !best->rtv) return;
    for (p = 0; p < HITZ_PADS_MAX; p++) {              /* input: the pads as pressed, edges only */
        uint8_t st[22];
        if (!hitz_pads_peek(p, st)) continue;
        if (s_cc_state == 1) cc_input(p, st, s_cc_prev[p]);
        memcpy(s_cc_prev[p], st, 22);
    }
    if (s_cc_wait >= 0 && g.flips - s_cc_wait_t > 240) { s_cc_wait = -1; s_cc_dirty = 1; }   /* 4 s: given up */
    if (s_cc_wait >= 0 || (s_cc_note && g.flips - s_cc_note_t < 152)) s_cc_dirty = 1;      /* the pulse, the note */
    cc_input_mode();
    if (s_cc_state == 1) {
        float f = (float)((int)(g.flips - s_cc_t0) - cc_delay(0));
        off = f < 0 ? -CC_TRAVEL : -CC_TRAVEL + CC_SPEED * f;
        if (off > 0) off = 0;
    } else {
        float f = (float)((int)(g.flips - s_cc_t1) - cc_delay(1));
        off = s_cc_off_t1 - CC_SPEED * (f < 0 ? 0 : f);
        if (off <= -CC_TRAVEL) { s_cc_state = 0; cc_input_mode(); return; }
    }
    if (off <= -CC_TRAVEL || !cc_setup()) return;
    W = rt_phys_w(best->w, best->h); H = rt_phys_h(best->h);
    s = (float)H / 480.0f;
    ox = ((float)W - (float)H * 4.0f / 3.0f) / 2.0f;              /* the 4:3 picture in a wide surface */
    for (side = 0; side < 2; side++)
        if (s_cc_dirty || !s_cc_tex[side].tex || s_cc_tex[side].s != s) if (!cc_render(side, s)) return;
    s_cc_dirty = 0;
    rt_resolve(best);
    {
        D3D11_VIEWPORT vp;
        ID3D11ShaderResourceView *none = NULL;
        vp.TopLeftX = 0; vp.TopLeftY = 0; vp.Width = (float)W; vp.Height = (float)H; vp.MinDepth = 0; vp.MaxDepth = 1;
        batch_flush();
        ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 1, &best->rtv, NULL);
        ID3D11DeviceContext_RSSetViewports(g.ctx, 1, &vp);
        ID3D11DeviceContext_RSSetState(g.ctx, NULL);
        ID3D11DeviceContext_OMSetDepthStencilState(g.ctx, NULL, 0);
        ID3D11DeviceContext_OMSetBlendState(g.ctx, s_cc_blend, NULL, 0xFFFFFFFFu);
        ID3D11DeviceContext_IASetInputLayout(g.ctx, NULL);
        ID3D11DeviceContext_IASetPrimitiveTopology(g.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        ID3D11DeviceContext_VSSetShader(g.ctx, s_cc_vs, NULL, 0);
        ID3D11DeviceContext_GSSetShader(g.ctx, NULL, NULL, 0);
        ID3D11DeviceContext_PSSetShader(g.ctx, s_cc_ps, NULL, 0);
        ID3D11DeviceContext_PSSetSamplers(g.ctx, 0, 1, &s_cc_smp);
        ID3D11DeviceContext_VSSetConstantBuffers(g.ctx, 0, 1, &s_cc_cb);
        ID3D11DeviceContext_PSSetConstantBuffers(g.ctx, 0, 1, &s_cc_cb);
        for (side = 0; side < 2; side++) {
            float dx = side ? -off : off;                          /* the list from the left, the pad box from the right */
            float x = floorf(ox + (CC_REGION[side].x0 + dx + 320.0f) * s + 0.5f);
            float y = floorf((CC_REGION[side].y0 + 240.0f) * s + 0.5f);
            float r[8] = { 0, 0, 0, 0, 1, 1, 1, 1 };   /* rect (clip space), then the opacity */
            r[0] = x / W * 2 - 1; r[1] = 1 - y / H * 2;
            r[2] = (x + s_cc_tex[side].w) / W * 2 - 1; r[3] = 1 - (y + s_cc_tex[side].h) / H * 2;
            ID3D11DeviceContext_UpdateSubresource(g.ctx, (ID3D11Resource *)s_cc_cb, 0, NULL, r, 0, 0);
            ID3D11DeviceContext_PSSetShaderResources(g.ctx, 0, 1, &s_cc_tex[side].srv);
            ID3D11DeviceContext_Draw(g.ctx, 4, 0);
        }
        ID3D11DeviceContext_PSSetShaderResources(g.ctx, 0, 1, &none);
        bind_invalidate();
    }
}

/* ---- The loading fade ---------------------------------------------------------------------------------
 * Before a match the game showed BEGIN_LOADING.fng: a full-screen controls card with Duke buttons and
 * "PRESS THE WHITE BUTTON", up for a blink on modern hardware. The card is drawn as plain black now
 * (hitz_glyphs.c, HG_BLANK) and the renderer fades instead: when the package appears, the picture fades
 * to black (FD_OUT frames), holds black while the blank card is being drawn, and fades the match in
 * (FD_IN frames) once it is gone and the arena is drawing (a short black spinner screen comes between;
 * the frame's draw count tells them apart). No card within 1.5 s, the card gone 6 s without the arena, or any hold past 30 s: in regardless. Every presentation; nothing to switch. */
#define FD_OUT 12
#define FD_IN 18
static int s_fd_state;                          /* 0 off, 1 fading out, 2 black, 3 fading in */
static uint32_t s_fd_t, s_fd_card_last;
static int s_fd_card_seen;
static ID3D11Texture2D *s_fd_tex;
static ID3D11ShaderResourceView *s_fd_srv;

static void fade_start(void)
{
    s_fd_state = 1; s_fd_t = g.flips; s_fd_card_seen = 0;
    fprintf(stderr, "[FADE] loading at flip %u: fading to black\n", (unsigned)g.flips);
}

static int fade_card_drawn(void)
{
    int i;
    for (i = 0; i < s_ntex; i++) if (s_tex[i].blank && s_tex[i].last_use + 1 >= g.flips) return 1;
    return 0;
}

static void fade_frame(RenderTarget *best)
{
    float a = 0;
    UINT W, H;
    static uint32_t last_draws;
    uint32_t frame_draws = g.draws - last_draws;
    last_draws = g.draws;
    if (!s_fd_state || !best || !best->rtv) return;
    if (fade_card_drawn()) { s_fd_card_seen = 1; s_fd_card_last = g.flips; }
    if (s_fd_state == 1) {
        a = (float)(g.flips - s_fd_t) / FD_OUT;
        if (a >= 1) { a = 1; s_fd_state = 2; s_fd_t = g.flips; }
    } else if (s_fd_state == 2) {
        a = 1;
        /* in once the card is gone and the arena is drawing: a busy frame (menus draw ~80 a frame, the
         * black spinner screen between card and arena a handful, a match well over 1000) */
        int arena = frame_draws > 200;
        if ((s_fd_card_seen && g.flips - s_fd_card_last > 2 && (arena || g.flips - s_fd_card_last > 360)) ||
            (!s_fd_card_seen && g.flips - s_fd_t > 90) || g.flips - s_fd_t > 1800) {
            s_fd_state = 3; s_fd_t = g.flips;
            fprintf(stderr, "[FADE] match at flip %u: fading in\n", (unsigned)g.flips);
        }
    } else {
        a = 1 - (float)(g.flips - s_fd_t) / FD_IN;
        if (a <= 0) { s_fd_state = 0; return; }
    }
    if (!cc_setup()) return;
    if (!s_fd_tex) {                                 /* 1x1 opaque black, scaled by the opacity */
        D3D11_TEXTURE2D_DESC td;
        D3D11_SUBRESOURCE_DATA sd;
        uint32_t black = 0xFF000000u;
        memset(&td, 0, sizeof td);
        td.Width = td.Height = 1; td.MipLevels = 1; td.ArraySize = 1; td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_IMMUTABLE; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        sd.pSysMem = &black; sd.SysMemPitch = 4; sd.SysMemSlicePitch = 0;
        if (FAILED(ID3D11Device_CreateTexture2D(g.dev, &td, &sd, &s_fd_tex))) return;
        if (FAILED(ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)s_fd_tex, NULL, &s_fd_srv))) return;
    }
    W = rt_phys_w(best->w, best->h); H = rt_phys_h(best->h);
    rt_resolve(best);
    {
        D3D11_VIEWPORT vp;
        ID3D11ShaderResourceView *none = NULL;
        float r[8] = { -1, 1, 1, -1, 0, 0, 0, 0 };
        r[7] = a;
        vp.TopLeftX = 0; vp.TopLeftY = 0; vp.Width = (float)W; vp.Height = (float)H; vp.MinDepth = 0; vp.MaxDepth = 1;
        batch_flush();
        ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 1, &best->rtv, NULL);
        ID3D11DeviceContext_RSSetViewports(g.ctx, 1, &vp);
        ID3D11DeviceContext_RSSetState(g.ctx, NULL);
        ID3D11DeviceContext_OMSetDepthStencilState(g.ctx, NULL, 0);
        ID3D11DeviceContext_OMSetBlendState(g.ctx, s_cc_blend, NULL, 0xFFFFFFFFu);
        ID3D11DeviceContext_IASetInputLayout(g.ctx, NULL);
        ID3D11DeviceContext_IASetPrimitiveTopology(g.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        ID3D11DeviceContext_VSSetShader(g.ctx, s_cc_vs, NULL, 0);
        ID3D11DeviceContext_GSSetShader(g.ctx, NULL, NULL, 0);
        ID3D11DeviceContext_PSSetShader(g.ctx, s_cc_ps, NULL, 0);
        ID3D11DeviceContext_PSSetSamplers(g.ctx, 0, 1, &s_cc_smp);
        ID3D11DeviceContext_VSSetConstantBuffers(g.ctx, 0, 1, &s_cc_cb);
        ID3D11DeviceContext_PSSetConstantBuffers(g.ctx, 0, 1, &s_cc_cb);
        ID3D11DeviceContext_UpdateSubresource(g.ctx, (ID3D11Resource *)s_cc_cb, 0, NULL, r, 0, 0);
        ID3D11DeviceContext_PSSetShaderResources(g.ctx, 0, 1, &s_fd_srv);
        ID3D11DeviceContext_Draw(g.ctx, 4, 0);
        ID3D11DeviceContext_PSSetShaderResources(g.ctx, 0, 1, &none);
        bind_invalidate();
    }
}

/* ---- The autosave icon ---------------------------------------------------------------------------------
 * While the game saves by itself (hitz_autosave.c) a small disk shows in the bottom-right corner of the
 * 4:3 picture (saves happen in the menus): it fades in, stays at least ~1 s (a save takes a fraction of that, and the player should see
 * that it happened), breathes gently while the write is in flight, and fades out. Drawn here, in the
 * frame, so frame dumps show it too; the picture is made once, procedurally (no asset). */
#define SI_SIZE 64
#define SI_IN_MS 250
#define SI_MIN_MS 1100
#define SI_OUT_MS 400
static ID3D11Texture2D *s_si_tex;
static ID3D11ShaderResourceView *s_si_srv;
static int s_si_fail;

static float si_rbox(float x, float y, float x0, float y0, float x1, float y1, float r)
{   /* signed distance to a rounded box (negative inside) */
    float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f, hx = (x1 - x0) * 0.5f - r, hy = (y1 - y0) * 0.5f - r;
    float qx = fabsf(x - cx) - hx, qy = fabsf(y - cy) - hy;
    float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
    float in = qx > qy ? qx : qy;
    return sqrtf(ox * ox + oy * oy) + (in < 0 ? in : 0) - r;
}

static int si_make(void)
{   /* a floppy: white body with the top-right corner cut, dark shutter (with its slot) and label, a soft
     * dark rim so it reads on bright ice and dark menus alike; premultiplied BGRA, 4x4 supersampled */
    static uint32_t px[SI_SIZE * SI_SIZE];
    D3D11_TEXTURE2D_DESC td;
    D3D11_SUBRESOURCE_DATA sd;
    int x, y, i, j;
    if (s_si_srv || s_si_fail) return !s_si_fail;
    s_si_fail = 1;
    for (y = 0; y < SI_SIZE; y++)
        for (x = 0; x < SI_SIZE; x++) {
            float r = 0, gg = 0, b = 0, a = 0;
            for (j = 0; j < 4; j++)
                for (i = 0; i < 4; i++) {
                    float fx = x + (i + 0.5f) / 4, fy = y + (j + 0.5f) / 4;
                    float body = si_rbox(fx, fy, 8, 8, 56, 56, 5);
                    float cut = (fx - fy - 38.0f) * 0.7071f;            /* the cut corner, top right */
                    float d = body > cut ? body : cut;
                    if (d <= 0) {
                        int dark = 0;
                        if (fx >= 20 && fx <= 44 && fy <= 25) dark = !(fx >= 34 && fx <= 40 && fy >= 11 && fy <= 21);
                        if (si_rbox(fx, fy, 16, 33, 48, 52, 2.5f) <= 0) dark = 1;
                        if (dark) { r += 0.11f; gg += 0.15f; b += 0.21f; } else { r += 1; gg += 1; b += 1; }
                        a += 1;
                    } else if (d <= 3.0f) {
                        a += 0.55f * (1 - d / 3.0f);                    /* the rim, fading outwards */
                    }
                }
            r /= 16; gg /= 16; b /= 16; a /= 16;
            px[y * SI_SIZE + x] = ((uint32_t)(a * 255 + 0.5f) << 24) | ((uint32_t)(r * 255 + 0.5f) << 16) |
                                  ((uint32_t)(gg * 255 + 0.5f) << 8) | (uint32_t)(b * 255 + 0.5f);
        }
    memset(&td, 0, sizeof td);
    td.Width = td.Height = SI_SIZE; td.MipLevels = 1; td.ArraySize = 1; td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_IMMUTABLE; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    sd.pSysMem = px; sd.SysMemPitch = SI_SIZE * 4; sd.SysMemSlicePitch = 0;
    if (FAILED(ID3D11Device_CreateTexture2D(g.dev, &td, &sd, &s_si_tex))) return 0;
    if (FAILED(ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)s_si_tex, NULL, &s_si_srv))) return 0;
    s_si_fail = 0;
    return 1;
}

static void save_icon_frame(RenderTarget *best)
{
    extern int hitz_autosave_active(void);
    static int on;
    static DWORD t_on, t_off;          /* shown since; fading out since (0: not fading) */
    DWORD now = GetTickCount();
    float a, size, m, x0, y0;
    UINT W, H;
    if (hitz_autosave_active() || hitz_report_busy()) {   /* a save, or an F12 report being written */
        if (!on) { on = 1; t_on = now; t_off = 0; }
        else if (t_off) { t_on = now - SI_IN_MS; t_off = 0; }          /* another save while fading: back up */
    } else if (on && !t_off && now - t_on >= SI_MIN_MS) t_off = now;
    if (!on || !best || !best->rtv) return;
    if (t_off && now - t_off >= SI_OUT_MS) { on = 0; t_off = 0; return; }
    a = (float)(now - t_on) / SI_IN_MS;
    if (a > 1) a = 1;
    if (t_off) { float o = 1 - (float)(now - t_off) / SI_OUT_MS; if (o < a) a = o; }
    a *= 0.82f + 0.18f * cosf((float)(now - t_on) * 0.0063f);           /* a slow breath while it is up */
    if (a <= 0 || !cc_setup() || !si_make()) return;
    W = rt_phys_w(best->w, best->h); H = rt_phys_h(best->h);
    size = floorf((float)H * 30.0f / 480.0f + 0.5f);
    m = floorf((float)H * 22.0f / 480.0f + 0.5f);
    {   /* the bottom-right corner of the 4:3 picture: saves happen in the menus, which stay 4:3 */
        float pw = (float)H * 4.0f / 3.0f, ox = ((float)W - pw) / 2.0f;
        if (ox < 0) { ox = 0; pw = (float)W; }
        x0 = floorf(ox + pw - m - size + 0.5f); y0 = (float)H - m - size;
    }
    rt_resolve(best);
    {
        D3D11_VIEWPORT vp;
        ID3D11ShaderResourceView *none = NULL;
        float r[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
        r[0] = x0 / W * 2 - 1; r[1] = 1 - y0 / H * 2; r[2] = (x0 + size) / W * 2 - 1; r[3] = 1 - (y0 + size) / H * 2;
        r[7] = a;
        vp.TopLeftX = 0; vp.TopLeftY = 0; vp.Width = (float)W; vp.Height = (float)H; vp.MinDepth = 0; vp.MaxDepth = 1;
        batch_flush();
        ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 1, &best->rtv, NULL);
        ID3D11DeviceContext_RSSetViewports(g.ctx, 1, &vp);
        ID3D11DeviceContext_RSSetState(g.ctx, NULL);
        ID3D11DeviceContext_OMSetDepthStencilState(g.ctx, NULL, 0);
        ID3D11DeviceContext_OMSetBlendState(g.ctx, s_cc_blend, NULL, 0xFFFFFFFFu);
        ID3D11DeviceContext_IASetInputLayout(g.ctx, NULL);
        ID3D11DeviceContext_IASetPrimitiveTopology(g.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        ID3D11DeviceContext_VSSetShader(g.ctx, s_cc_vs, NULL, 0);
        ID3D11DeviceContext_GSSetShader(g.ctx, NULL, NULL, 0);
        ID3D11DeviceContext_PSSetShader(g.ctx, s_cc_ps, NULL, 0);
        ID3D11DeviceContext_PSSetSamplers(g.ctx, 0, 1, &s_cc_smp);
        ID3D11DeviceContext_VSSetConstantBuffers(g.ctx, 0, 1, &s_cc_cb);
        ID3D11DeviceContext_PSSetConstantBuffers(g.ctx, 0, 1, &s_cc_cb);
        ID3D11DeviceContext_UpdateSubresource(g.ctx, (ID3D11Resource *)s_cc_cb, 0, NULL, r, 0, 0);
        ID3D11DeviceContext_PSSetShaderResources(g.ctx, 0, 1, &s_si_srv);
        ID3D11DeviceContext_Draw(g.ctx, 4, 0);
        ID3D11DeviceContext_PSSetShaderResources(g.ctx, 0, 1, &none);
        bind_invalidate();
    }
}

/* Controller notes ([display] pad_notes, default 1): when a controller joins (its first button press,
 * overrides/sdl3_pads.c) a small tile -- a controller and its player number -- slides in at the bottom right
 * of the screen, stays ~2.5 s and fades; tiles that arrive together stack upwards, older ones gliding up as
 * newer ones come in. Drawn like the save icon: one generated premultiplied texture per player number. */
#define PN_TW 192
#define PN_TH 64
#define PN_MAX 8
#define PN_IN_MS 220
#define PN_LIFE_MS 2600
#define PN_OUT_MS 450
static ID3D11Texture2D *s_pn_tex[PN_MAX];
static ID3D11ShaderResourceView *s_pn_srv[PN_MAX];
static int s_pn_fail;

static float pn_seg(float px, float py, float ax, float ay, float bx, float by)
{   /* distance to a segment */
    float vx = bx - ax, vy = by - ay, wx = px - ax, wy = py - ay, l = vx * vx + vy * vy;
    float t = l > 0 ? (wx * vx + wy * vy) / l : 0;
    if (t < 0) t = 0; else if (t > 1) t = 1;
    wx -= vx * t; wy -= vy * t;
    return sqrtf(wx * wx + wy * wy);
}

static float pn_digit(int n, float x, float y)
{   /* distance to the strokes of digit n (1..8) in a 20 x 32 box, y down */
    static const float d1[] = { 4,6, 10,0, 10,32 };
    static const float d2[] = { 2,8, 5,2.5f, 10,0.5f, 15,2.5f, 18,8, 16,14, 2,31.5f, 19,31.5f };
    static const float d3[] = { 2,1.5f, 18,1.5f, 9,13, 14,14.5f, 18,21, 16.5f,28, 11,31.5f, 5,31, 1.5f,27 };
    static const float d4[] = { 14,32, 14,0, 1,22, 19.5f,22 };
    static const float d5[] = { 17.5f,1.5f, 4,1.5f, 2.8f,13.5f, 10,11.5f, 16,14, 18.5f,21, 16.5f,28, 11,31.5f, 5,31, 1.5f,27 };
    static const float d6[] = { 16.5f,2.5f, 11,0.5f, 5.5f,2.5f, 2.2f,9, 1.5f,18, 2.5f,26, 6.5f,31, 11,31.8f, 16,29, 18.5f,23, 16.5f,17.5f, 11,15, 6,16, 2,20 };
    static const float d7[] = { 1,1.5f, 19,1.5f, 8,32 };
    static const float *pts[] = { d1, d2, d3, d4, d5, d6, d7 };
    static const int cnt[] = { 3, 8, 9, 4, 10, 14, 3 };
    float d = 1e9f;
    int i;
    if (n == 8) {   /* two rings */
        float a = fabsf(sqrtf((x - 10) * (x - 10) + (y - 8) * (y - 8)) - 7.0f);
        float b = fabsf(sqrtf((x - 10) * (x - 10) + (y - 23.5f) * (y - 23.5f)) - 8.5f);
        return a < b ? a : b;
    }
    if (n < 1 || n > 7) return d;
    for (i = 0; i + 1 < cnt[n - 1]; i++) {
        const float *p = pts[n - 1] + 2 * i;
        float s = pn_seg(x, y, p[0], p[1], p[2], p[3]);
        if (s < d) d = s;
    }
    return d;
}

#define PN_IS 0.56f                 /* the pad icon's scale on the tile, and its top left */
#define PN_IX 16.0f
#define PN_IY 3.5f
const unsigned char *hitz_pad_icon(int i);   /* hitz_fe_patch.c: the choose-teams icons */
static int pn_make(int slot)
{   /* a dark see-through rounded tile, the pad's icon at the left (the one choose teams shows, in its colour), the
     * player number at the right */
    static uint32_t px[PN_TW * PN_TH];
    const unsigned char *ic = hitz_pad_icon(slot);
    D3D11_TEXTURE2D_DESC td;
    D3D11_SUBRESOURCE_DATA sd;
    int x, y, i, j;
    if (s_pn_srv[slot]) return 1;
    if (s_pn_fail) return 0;
    for (y = 0; y < PN_TH; y++)
        for (x = 0; x < PN_TW; x++) {
            float r = 0, a = 0;
            for (j = 0; j < 4; j++)
                for (i = 0; i < 4; i++) {
                    float fx = x + (i + 0.5f) / 4, fy = y + (j + 0.5f) / 4;
                    float tile = si_rbox(fx, fy, 2, 2, PN_TW - 2, PN_TH - 2, 14);
                    float white = 0, al = 0;
                    if (tile <= 0) {
                        /* the player number, 20 x 32 scaled to 22 x 35, right of a thin divider */
                        if (pn_digit(slot + 1, (fx - 132) / 1.1f, (fy - 14.5f) / 1.1f) * 1.1f <= 2.9f) white = 1;
                        if (fx >= 106 && fx <= 107.5f && fy >= 16 && fy <= 48) white = 0.45f;
                        al = 0.78f + 0.22f * white;                                       /* the tile, then the marks on it */
                        r += white * al;  /* premultiplied: white marks over a near-black tile */
                        a += al;
                    } else if (tile <= 2.0f) {
                        a += 0.35f * (1 - tile / 2.0f);                                    /* a soft rim */
                    }
                }
            r /= 16; a /= 16;
            {   /* the tile and its number (premultiplied: white marks over a deep blue-grey), then the pad's icon over it */
                float pr = r + a * 0.07f, pg = r + a * 0.07f, pb = r + a * 0.11f, pa = a;
                if (ic) {   /* the choose-teams icon (128 x 128, straight alpha), its rows 14..116 fitted to the tile's height */
                    float sx = (x + 0.5f - PN_IX) / PN_IS - 0.5f, sy = (y + 0.5f - PN_IY) / PN_IS + 14.0f - 0.5f;
                    int x0 = (int)floorf(sx), y0 = (int)floorf(sy), u, w2;
                    float fx2 = sx - x0, fy2 = sy - y0, c[4] = { 0, 0, 0, 0 };
                    for (w2 = 0; w2 < 2; w2++)
                        for (u = 0; u < 2; u++) {
                            int xx = x0 + u, yy = y0 + w2, q;
                            float k2 = (u ? fx2 : 1 - fx2) * (w2 ? fy2 : 1 - fy2), al2;
                            if (xx < 0 || yy < 0 || xx > 127 || yy > 127) continue;
                            al2 = ic[(yy * 128 + xx) * 4 + 3] / 255.0f;
                            for (q = 0; q < 3; q++) c[q] += k2 * al2 * ic[(yy * 128 + xx) * 4 + q] / 255.0f;
                            c[3] += k2 * al2;
                        }
                    pr = c[0] + pr * (1 - c[3]); pg = c[1] + pg * (1 - c[3]); pb = c[2] + pb * (1 - c[3]); pa = c[3] + pa * (1 - c[3]);
                }
                {
                    uint32_t A = (uint32_t)(pa * 255 + 0.5f), R = (uint32_t)(pr * 255 + 0.5f), G = (uint32_t)(pg * 255 + 0.5f), B = (uint32_t)(pb * 255 + 0.5f);
                    if (A > 255) A = 255;
                    if (R > A) R = A;
                    if (G > A) G = A;
                    if (B > A) B = A;
                    px[y * PN_TW + x] = (A << 24) | (R << 16) | (G << 8) | B;
                }
            }
        }
    memset(&td, 0, sizeof td);
    td.Width = PN_TW; td.Height = PN_TH; td.MipLevels = 1; td.ArraySize = 1; td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_IMMUTABLE; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    sd.pSysMem = px; sd.SysMemPitch = PN_TW * 4; sd.SysMemSlicePitch = 0;
    if (FAILED(ID3D11Device_CreateTexture2D(g.dev, &td, &sd, &s_pn_tex[slot])) ||
        FAILED(ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)s_pn_tex[slot], NULL, &s_pn_srv[slot]))) {
        s_pn_fail = 1;
        return 0;
    }
    return 1;
}

static void pad_note_frame(RenderTarget *best)
{
    extern int sdl3_pads_note(void);   /* overrides/sdl3_pads.c */
    static struct { int slot; DWORD t0; float y; int live; } n[PN_MAX];
    static int on = -1;
    static DWORD last;
    DWORD now = GetTickCount();
    float dt, h, w, m, gap;
    UINT W, H;
    int v, i, any = 0, bound = 0;
    if (on < 0) on = cfg_get_s("display", "pad_notes", 1) ? 1 : 0;
    while ((v = sdl3_pads_note()) >= 0) {   /* new joins: a free entry, else the oldest one */
        int k = -1, o = 0;
        for (i = 0; i < PN_MAX; i++) if (!n[i].live) { k = i; break; }
        if (k < 0) { for (i = 1; i < PN_MAX; i++) if (n[i].t0 - n[o].t0 > 0x80000000u) o = i; k = o; }
        n[k].slot = v & 0xFF; n[k].t0 = now; n[k].live = 1; n[k].y = -1;
    }
    dt = last ? (float)(now - last) : 16.0f;
    last = now;
    if (!on || !best || !best->rtv) { for (i = 0; i < PN_MAX; i++) n[i].live = 0; return; }
    for (i = 0; i < PN_MAX; i++) if (n[i].live) { if (now - n[i].t0 >= PN_LIFE_MS + PN_OUT_MS) n[i].live = 0; else any = 1; }
    if (!any || !cc_setup()) return;
    W = rt_phys_w(best->w, best->h); H = rt_phys_h(best->h);
    h = floorf((float)H * 34.0f / 480.0f + 0.5f); w = h * PN_TW / PN_TH;
    m = floorf((float)H * 22.0f / 480.0f + 0.5f); gap = floorf(h * 0.22f + 0.5f);
    for (i = 0; i < PN_MAX; i++) {
        float tgt, x0, y0, a, e, k;
        int j, above = 0;
        DWORD age;
        if (!n[i].live || !pn_make(n[i].slot)) continue;
        for (j = 0; j < PN_MAX; j++)   /* newer notes sit below this one */
            if (j != i && n[j].live && (n[j].t0 - n[i].t0 < 0x80000000u) && (n[j].t0 != n[i].t0 || j > i)) above++;
        tgt = (float)above;
        if (n[i].y < 0) n[i].y = tgt;
        k = 1.0f - expf(-dt / 90.0f);                 /* glide up to its place */
        n[i].y += (tgt - n[i].y) * k;
        age = now - n[i].t0;
        e = age < PN_IN_MS ? (float)age / PN_IN_MS : 1.0f;
        e = 1.0f - (1.0f - e) * (1.0f - e) * (1.0f - e);   /* ease out */
        a = e;
        if (age > PN_LIFE_MS) a = 1.0f - (float)(age - PN_LIFE_MS) / PN_OUT_MS;
        if (a <= 0) continue;
        x0 = floorf((float)W - m - w + (1.0f - e) * (w * 0.6f) + 0.5f);
        y0 = floorf((float)H - m - h - n[i].y * (h + gap) + 0.5f);
        if (!bound) {
            D3D11_VIEWPORT vp;
            rt_resolve(best);
            vp.TopLeftX = 0; vp.TopLeftY = 0; vp.Width = (float)W; vp.Height = (float)H; vp.MinDepth = 0; vp.MaxDepth = 1;
            batch_flush();
            ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 1, &best->rtv, NULL);
            ID3D11DeviceContext_RSSetViewports(g.ctx, 1, &vp);
            ID3D11DeviceContext_RSSetState(g.ctx, NULL);
            ID3D11DeviceContext_OMSetDepthStencilState(g.ctx, NULL, 0);
            ID3D11DeviceContext_OMSetBlendState(g.ctx, s_cc_blend, NULL, 0xFFFFFFFFu);
            ID3D11DeviceContext_IASetInputLayout(g.ctx, NULL);
            ID3D11DeviceContext_IASetPrimitiveTopology(g.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
            ID3D11DeviceContext_VSSetShader(g.ctx, s_cc_vs, NULL, 0);
            ID3D11DeviceContext_GSSetShader(g.ctx, NULL, NULL, 0);
            ID3D11DeviceContext_PSSetShader(g.ctx, s_cc_ps, NULL, 0);
            ID3D11DeviceContext_PSSetSamplers(g.ctx, 0, 1, &s_cc_smp);
            ID3D11DeviceContext_VSSetConstantBuffers(g.ctx, 0, 1, &s_cc_cb);
            ID3D11DeviceContext_PSSetConstantBuffers(g.ctx, 0, 1, &s_cc_cb);
            bound = 1;
        }
        {
            float r[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
            r[0] = x0 / W * 2 - 1; r[1] = 1 - y0 / H * 2; r[2] = (x0 + w) / W * 2 - 1; r[3] = 1 - (y0 + h) / H * 2;
            r[7] = a;
            ID3D11DeviceContext_UpdateSubresource(g.ctx, (ID3D11Resource *)s_cc_cb, 0, NULL, r, 0, 0);
            ID3D11DeviceContext_PSSetShaderResources(g.ctx, 0, 1, &s_pn_srv[n[i].slot]);
            ID3D11DeviceContext_Draw(g.ctx, 4, 0);
        }
    }
    if (bound) {
        ID3D11ShaderResourceView *none = NULL;
        ID3D11DeviceContext_PSSetShaderResources(g.ctx, 0, 1, &none);
        bind_invalidate();
    }
}

/* A mod's intro movie (hitz_movie.c), over the whole frame while it plays: opaque black, then the movie whole
 * (black bars where its shape and the screen's differ), its frame presented whole, not as the menus' 4:3. After
 * its end the screen stays black until the game (its own movie skipped) moves on. */
static ID3D11Texture2D *s_mv_tex;
static ID3D11ShaderResourceView *s_mv_srv, *s_mv_black;
static ID3D11SamplerState *s_mv_smp;
static int s_mv_w, s_mv_h, s_mv_have;
static int s_mv_cover;           /* the mod's movie was up: frames the black may still stay (see movie_frame) */
static uint32_t s_mv_game_flip;  /* the last frame the game drew its own movie on, while s_mv_cover */
static void movie_frame(RenderTarget *best)
{
    extern int hitz_movie_active(void);
    extern const uint8_t *hitz_movie_frame(int *w, int *h, int *slot, int *ended);
    extern void hitz_movie_release(int slot);
    const uint8_t *px;
    int w = 0, h = 0, slot = -1, ended = 0;
    UINT W, H;
    D3D11_VIEWPORT vp;
    if (!hitz_movie_active()) {
        /* the game asks for its title screen a frame or so before it stops drawing its own movie: black until then */
        s_mv_have = 0;
        if (!s_mv_cover) return;
        if (s_mv_game_flip != g.flips) {
            fprintf(stderr, "[MOVIE] the game's own movie hidden for %d more frames\n", 60 - s_mv_cover);
            s_mv_cover = 0;
            return;
        }
        s_mv_cover--;
    } else s_mv_cover = 60;
    if (!best || !best->rtv || !cc_setup()) return;
    if (!s_mv_black) {
        static const uint32_t blk = 0xFF000000u;
        D3D11_TEXTURE2D_DESC td;
        D3D11_SUBRESOURCE_DATA sd;
        D3D11_SAMPLER_DESC sm;
        ID3D11Texture2D *t = NULL;
        memset(&td, 0, sizeof td);
        td.Width = td.Height = 1; td.MipLevels = td.ArraySize = 1; td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_IMMUTABLE; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        sd.pSysMem = &blk; sd.SysMemPitch = 4; sd.SysMemSlicePitch = 4;
        if (FAILED(ID3D11Device_CreateTexture2D(g.dev, &td, &sd, &t))) return;
        ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)t, NULL, &s_mv_black);
        ID3D11Texture2D_Release(t);
        memset(&sm, 0, sizeof sm);
        sm.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sm.AddressU = sm.AddressV = sm.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sm.MaxLOD = D3D11_FLOAT32_MAX;
        if (FAILED(ID3D11Device_CreateSamplerState(g.dev, &sm, &s_mv_smp))) s_mv_smp = NULL;
        if (!s_mv_black || !s_mv_smp) return;
    }
    px = hitz_movie_frame(&w, &h, &slot, &ended);
    if (px) {
        if (!s_mv_tex || w != s_mv_w || h != s_mv_h) {
            D3D11_TEXTURE2D_DESC td;
            if (s_mv_srv) { ID3D11ShaderResourceView_Release(s_mv_srv); s_mv_srv = NULL; }
            if (s_mv_tex) { ID3D11Texture2D_Release(s_mv_tex); s_mv_tex = NULL; }
            memset(&td, 0, sizeof td);
            td.Width = (UINT)w; td.Height = (UINT)h; td.MipLevels = td.ArraySize = 1; td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            if (SUCCEEDED(ID3D11Device_CreateTexture2D(g.dev, &td, NULL, &s_mv_tex)))
                ID3D11Device_CreateShaderResourceView(g.dev, (ID3D11Resource *)s_mv_tex, NULL, &s_mv_srv);
            s_mv_w = w; s_mv_h = h;
        }
        if (s_mv_tex) { ID3D11DeviceContext_UpdateSubresource(g.ctx, (ID3D11Resource *)s_mv_tex, 0, NULL, px, (UINT)w * 4u, 0); s_mv_have = s_mv_srv != NULL; }
        hitz_movie_release(slot);
    }
    if (ended) s_mv_have = 0;
    s_ws_title_flip = g.flips; s_ws_title_seen = 1;             /* the frame presented whole */
    W = rt_phys_w(best->w, best->h); H = rt_phys_h(best->h);
    rt_resolve(best);
    batch_flush();
    vp.TopLeftX = 0; vp.TopLeftY = 0; vp.Width = (float)W; vp.Height = (float)H; vp.MinDepth = 0; vp.MaxDepth = 1;
    ID3D11DeviceContext_OMSetRenderTargets(g.ctx, 1, &best->rtv, NULL);
    ID3D11DeviceContext_RSSetViewports(g.ctx, 1, &vp);
    ID3D11DeviceContext_RSSetState(g.ctx, NULL);
    ID3D11DeviceContext_OMSetDepthStencilState(g.ctx, NULL, 0);
    ID3D11DeviceContext_OMSetBlendState(g.ctx, NULL, NULL, 0xFFFFFFFFu);
    ID3D11DeviceContext_IASetInputLayout(g.ctx, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(g.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ID3D11DeviceContext_VSSetShader(g.ctx, s_cc_vs, NULL, 0);
    ID3D11DeviceContext_GSSetShader(g.ctx, NULL, NULL, 0);
    ID3D11DeviceContext_PSSetShader(g.ctx, s_cc_ps, NULL, 0);
    ID3D11DeviceContext_PSSetSamplers(g.ctx, 0, 1, &s_mv_smp);
    ID3D11DeviceContext_VSSetConstantBuffers(g.ctx, 0, 1, &s_cc_cb);
    ID3D11DeviceContext_PSSetConstantBuffers(g.ctx, 0, 1, &s_cc_cb);
    {
        float r[8] = { -1, 1, 1, -1, 0, 0, 0, 1 };
        ID3D11DeviceContext_UpdateSubresource(g.ctx, (ID3D11Resource *)s_cc_cb, 0, NULL, r, 0, 0);
        ID3D11DeviceContext_PSSetShaderResources(g.ctx, 0, 1, &s_mv_black);
        ID3D11DeviceContext_Draw(g.ctx, 4, 0);
        if (s_mv_have && s_mv_w > 0 && s_mv_h > 0) {
            float sa = (4.0f / 3.0f) * (s_wsx_applied > 1.0f ? s_wsx_applied : 1.0f), ma = (float)s_mv_w / (float)s_mv_h;
            float ww = 1.0f, hh = 1.0f;
            if (ma > sa) hh = sa / ma; else ww = ma / sa;
            r[0] = -ww; r[1] = hh; r[2] = ww; r[3] = -hh;
            ID3D11DeviceContext_UpdateSubresource(g.ctx, (ID3D11Resource *)s_cc_cb, 0, NULL, r, 0, 0);
            ID3D11DeviceContext_PSSetShaderResources(g.ctx, 0, 1, &s_mv_srv);
            ID3D11DeviceContext_Draw(g.ctx, 4, 0);
        }
    }
    {
        ID3D11ShaderResourceView *none = NULL;
        ID3D11DeviceContext_PSSetShaderResources(g.ctx, 0, 1, &none);
        bind_invalidate();
    }
}

static uint32_t s_dump_burst_until;   /* RECOMP_FB_DUMP_BURST */

/* Website captures (scripts/site_media.py), written on the render thread at the frame's end.
 * - A pair: this frame with the Original preset as <name>_orig.bmp, then the Enhanced preset (16:9) and the
 *   next six frames as <name>_enh_1..6.bmp: the same moment of play under both looks. The player's own
 *   settings are put back afterwards.
 * - A clip: every frame (the game draws 30 a second) as <name>_0000.bmp... , at most 900 (30 s, about 6 GB
 *   of bitmaps at 1080p).
 * Triggers: Ctrl+F12 takes a pair and Ctrl+Shift+F12 starts / stops a clip with the current settings, into
 * <data>\NHLHitz2003\sitecap\ (shot_/clip_<time>). RECOMP_SITE_PAIR=<flag file>: when the file appears
 * (checked every 10 frames) its line names a pair, or "clip <name> <frames>" records an Enhanced 16:9 clip,
 * beside the flag file (for unattended runs, e.g. in attract mode). */
static void site_pair_frame(RenderTarget *best)
{
    static const char *flag = (const char *)-1;
    static int st, saved[PRESET_N + 1], have_saved;
    static uint32_t t0;
    static char stem[MAX_PATH];
    static int clip_n, clip_i, clip_free;
    char path[MAX_PATH + 32];
    const char *keep;
    int k;
    LONG req;
    if (flag == (const char *)-1) flag = getenv("RECOMP_SITE_PAIR");
    if (!best) return;
    req = InterlockedExchange(&s_site_req, 0);
    if (st == 3 && clip_free && req == 2) clip_n = clip_i;     /* the second Ctrl+Shift+F12 stops the clip */
    if (st == 0) {
        char name[64] = {0}, *sl;
        int enhanced_clip = 0;
        if (req) {                                  /* a hotkey: into <data>\NHLHitz2003\sitecap */
            SYSTEMTIME tm;
            char base[MAX_PATH];
            if (!hitz_base_a(base, sizeof base) || strlen(base) > MAX_PATH - 80) return;
            GetLocalTime(&tm);
            snprintf(stem, sizeof stem, "%s\\NHLHitz2003\\sitecap", base);
            CreateDirectoryA(stem, NULL);
            snprintf(name, sizeof name, "%s_%02u%02u%02u", req == 2 ? "clip" : "shot", tm.wHour, tm.wMinute, tm.wSecond);
            strncat(stem, "\\", sizeof stem - strlen(stem) - 1);
            strncat(stem, name, sizeof stem - strlen(stem) - 1);
            clip_n = req == 2 ? 900 : 0;
            clip_free = req == 2;
        } else {
            FILE *f;
            size_t n;
            if (!flag || !*flag || (g.flips % 10u) || GetFileAttributesA(flag) == INVALID_FILE_ATTRIBUTES) return;
            f = fopen(flag, "rb");
            if (f) { if (!fgets(name, sizeof name, f)) name[0] = 0; fclose(f); }
            DeleteFileA(flag);
            for (n = strlen(name); n && (name[n - 1] == '\n' || name[n - 1] == '\r' || name[n - 1] == ' '); n--) name[n - 1] = 0;
            clip_n = 0; clip_free = 0;
            if (!strncmp(name, "clip ", 5)) {       /* "clip <name> <frames>": an Enhanced 16:9 clip */
                char cn[48] = {0};
                int c = 0;
                if (sscanf(name + 5, "%47s %d", cn, &c) == 2 && c > 0 && c <= 1800) { clip_n = c; enhanced_clip = 1; snprintf(name, sizeof name, "%s", cn); }
            }
            if (!name[0]) snprintf(name, sizeof name, "pair%u", (unsigned)g.flips);
            snprintf(stem, sizeof stem, "%s", flag);
            sl = strrchr(stem, '\\');
            if (!sl) sl = strrchr(stem, '/');
            if (sl) sl[1] = 0; else stem[0] = 0;
            strncat(stem, name, sizeof stem - strlen(stem) - 1);
        }
        if (!clip_n || enhanced_clip) {             /* settings change: keep the player's to put back */
            for (k = 0; k < PRESET_N; k++) saved[k] = set_get(PRESETS[k].it);
            saved[PRESET_N] = set_get(IT_WIDE);
            have_saved = 1;
        }
        if (clip_n) {
            if (enhanced_clip) { preset_put(1); set_put(IT_WIDE, 2); }
            st = 3; t0 = g.flips; clip_i = 0; s_site_clip_on = 1;
            fprintf(stderr, "[SITE] clip %s started (flip %u; frame _0000 is flip %u)\n", stem, (unsigned)g.flips, (unsigned)g.flips + 6);
            return;
        }
        if (preset_get() != 0) preset_put(0);
        st = 1; t0 = g.flips;                       /* let Original settle (render targets follow a frame later) */
        return;
    }
    keep = g.dump_prefix; g.dump_prefix = "";
    if (st == 3) {                                  /* a clip: settle 6 frames, then every frame */
        uint32_t f = g.flips - t0;
        if (f >= 6 && clip_i < clip_n) {
            snprintf(path, sizeof path, "%s_%04d", stem, clip_i++);
            dump_tex(best->tex, path, 0);
        }
        if (clip_i >= clip_n) {
            fprintf(stderr, "[SITE] clip %s written (%d frames, flip %u)\n", stem, clip_i, (unsigned)g.flips);
            st = 4; s_site_clip_on = 0;
        }
    } else if (st == 1 && g.flips - t0 >= 6) {
        snprintf(path, sizeof path, "%s_orig", stem);
        dump_tex(best->tex, path, 0);
        preset_put(1);
        set_put(IT_WIDE, 2);                        /* the website shows 16:9 */
        st = 2; t0 = g.flips;
    } else if (st == 2) {
        uint32_t f = g.flips - t0;
        if (f >= 1 && f <= 6) {
            snprintf(path, sizeof path, "%s_enh_%u", stem, (unsigned)f);
            dump_tex(best->tex, path, 0);
        }
        if (f >= 6) {
            fprintf(stderr, "[SITE] pair %s written (flip %u)\n", stem, (unsigned)g.flips);
            st = 4;
        }
    }
    if (st == 4) {                                  /* done: the player's settings back as they were */
        if (have_saved) {
            for (k = 0; k < PRESET_N; k++) if (set_get(PRESETS[k].it) != saved[k]) set_put(PRESETS[k].it, saved[k]);
            if (set_get(IT_WIDE) != saved[PRESET_N]) set_put(IT_WIDE, saved[PRESET_N]);
            have_saved = 0;
        }
        st = 0;
    }
    g.dump_prefix = keep;
}

#include "hitz_clips_render.h"

static void be_flip(void)
{
    RenderTarget *best = NULL;
    int i;

    if (s_pack_kit) { kit_flush(); kit_frame(); }
    s_sched_di = 0;
    ws_hud_frame_end();
    {   /* RECOMP_WS_TRACE: arm a one-frame trace when the flag file shows up (checked every 30 frames) */
        static const char *wt = (const char *)-1;
        if (wt == (const char *)-1) wt = getenv("RECOMP_WS_TRACE");
        if (wt && *wt && (g.flips % 30u) == 0 && GetFileAttributesA(wt) != INVALID_FILE_ATTRIBUTES) {
            DeleteFileA(wt);
            s_ws_trace_flip = g.flips + 2;
            fprintf(stderr, "[WS] trace armed for flip %u (widening %.3f)\n", s_ws_trace_flip, (double)s_wsx_applied);
        }
    }
    batch_flush();
    bind_invalidate();
    constants_invalidate();

    if (!init_window_and_device()) return;
    pack_pump();
    pace_present();
    for (i = 0; i < g.nrt; i++) {
        RenderTarget *r = &g.rt[i];
        if (!r->uses || r->bytes_per_pixel != 4) continue; /* this title's display buffers are BGRA8 */
        if (!best || (uint64_t)r->w * r->h > (uint64_t)best->w * best->h
            || ((uint64_t)r->w * r->h == (uint64_t)best->w * best->h && r->uses > best->uses))
            best = r;
    }
    s_asp_last = NULL;
    if (post3d_on() && s_ao_flip == g.flips && s_ao_seen && !s_ao_done && s_ao_rt) { ssao_run(s_ao_rt); s_ao_done = 1; }
    if ((s_scratches || s_wear) && s_mk_flip && g.flips - s_mk_flip == 1u && s_mk_log < 40) {   /* a frame without them: the ice blinks */
        s_mk_log++;
        fprintf(stderr, "[WEAR] flip %u: the ice marks were not drawn (post this frame %d, done %d, 3D seen %d, ice view %d, last ice view %u; ice draws without a view %u, state %X, camera z %g)\n",
                (unsigned)g.flips, s_ao_flip == g.flips, s_ao_done, s_ao_seen, s_ice_v_ok, (unsigned)s_ice_v_flip,
                s_mk_dflip == g.flips ? (unsigned)s_mk_dn : 0u, (unsigned)s_mk_dbits, (double)s_mk_dcz);
        {   /* the 3D textures of this frame and the one before (mat 1 = ice); with RECOMP_BUGCAP_RING an automatic
               capture of the last frames (3 a run) */
            static int auto_n;
            int f2, q;
            for (f2 = 0; f2 < 2; f2++) {
                int c = (g.flips - (uint32_t)f2) & 1;
                if (s_dt_flip[c] != g.flips - (uint32_t)f2) continue;
                fprintf(stderr, "[WEAR]   flip %u's 3D textures:", (unsigned)(g.flips - (uint32_t)f2));
                for (q = 0; q < s_dt_n[c]; q++)
                    fprintf(stderr, " %08X %ux%u f%02X%s x%u", s_dt[c][q].off, s_dt[c][q].w, s_dt[c][q].h, s_dt[c][q].fmt,
                            s_dt[c][q].mat == 1 ? " ICE" : "", s_dt[c][q].n);
                fprintf(stderr, "\n");
            }
            if (getenv("RECOMP_BUGCAP_RING") && auto_n < 3) { auto_n++; InterlockedExchange(&s_bugcap_req, 1); }
        }
    }
    rt_resolve(best);
    capture_requested_frame(best);
    site_pair_frame(best);
    bugcap_frame(best);
    clips_frame(best);
#ifdef XRDBG
    if (best) {                          /* DEL-mark screenshots of the game image (bmp, beside the log) */
        char cap[MAX_PATH];
        while (xrdbg_capture_due(cap, sizeof cap)) {
            const char *keep = g.dump_prefix;
            g.dump_prefix = "";
            dump_tex(best->tex, cap, 0);
            g.dump_prefix = keep;
        }
    }
#endif
    {   /* RECOMP_FB_DUMP_BURST=<flag file>: when the file appears (checked every 10 frames), the next 90
         * presented frames are all dumped (with RECOMP_FB_DUMP): screen transitions frame by frame */
        static const char *bf = (const char *)-1;
        if (bf == (const char *)-1) bf = getenv("RECOMP_FB_DUMP_BURST");
        if (bf && *bf && (g.flips % 10u) == 0 && GetFileAttributesA(bf) != INVALID_FILE_ATTRIBUTES) {
            DeleteFileA(bf);
            s_dump_burst_until = g.flips + 90;
            fprintf(stderr, "[BURST] frames %u..%u\n", (unsigned)g.flips, (unsigned)g.flips + 89);
        }
        if (bf && *bf && g.flips < s_dump_burst_until) {     /* B as the game read it, for timing */
            static uint8_t prevb[HITZ_PADS_MAX];
            int p;
            for (p = 0; p < HITZ_PADS_MAX; p++) {
                uint8_t st[22];
                if (hitz_pads_peek(p, st) && st[7] > 0x40 && prevb[p] <= 0x40)
                    fprintf(stderr, "[BURST] B read at flip %u\n", (unsigned)g.flips);
                if (hitz_pads_peek(p, st)) prevb[p] = st[7];
            }
        }
    }
    movie_frame(best);                                /* a mod's intro movie (over the game's) */
    cc_watch();                                       /* is the controls screen up (pause menu too)? */
    cc_frame(best);                                   /* the controls screen */
    fade_frame(best);                                 /* the loading fade (over everything) */
    save_icon_frame(best);                            /* the autosave disk icon */
    clips_note_frame(best);                           /* clips: saved, recording ... */
    pad_note_frame(best);                             /* "controller n" notes when a controller joins */
    {   /* RECOMP_MATCH_LOG=1: match-update calls per 30 frames (is play running?) */
        static int ml = -1;
        static unsigned last;
        extern volatile unsigned g_hitz_match_ticks;
        if (ml < 0) ml = getenv("RECOMP_MATCH_LOG") != NULL;
        if (ml && (g.flips % 30u) == 0) {
            fprintf(stderr, "[MATCHLOG] flip %u: %u match updates\n", (unsigned)g.flips, g_hitz_match_ticks - last);
            last = g_hitz_match_ticks;
        }
    }
    if (best && (aspect_on() || post_any() || s_scale_f > 1.0f || s_stretch || msaa_effective() > 1 || s_wsx_applied > 1.0f) && !s_asp_fail) {
        s_asp_busy = 1;
        if (g.dump_prefix && ((g.dump_every && (g.flips % g.dump_every) == 0) || g.flips < s_dump_burst_until))
            dump_tex(best->tex, NULL, 0);                 /* the game image, as without the switch */
        if (g.dump_prefix && g.dump_every && (g.flips % g.dump_every) == 0 && getenv("RECOMP_D3D11_RTDUMP") && getenv("RECOMP_D3D11_RTDUMP")[0] == '1')
            dump_rts();
        gp_mark(GP_PRESENT, 0);
        present_aspect(best);
        gp_mark(GP_PRESENT, 1);
        s_asp_busy = 0;
    } else if (best && ensure_swap(best->w, best->h) && g.back) {
        batch_copy(g.ctx, (ID3D11Resource *)g.back,
                                         (ID3D11Resource *)best->tex);
        if (g.dump_prefix && g.dump_every && (g.flips % g.dump_every) == 0)
            dump_back();
        if (g.dump_prefix && g.dump_every && (g.flips % g.dump_every) == 0 && getenv("RECOMP_D3D11_RTDUMP") && getenv("RECOMP_D3D11_RTDUMP")[0] == '1')
            dump_rts();
        lx_before_present();
        IDXGISwapChain_Present(g.swap, g.vsync ? 1 : 0, 0);
    }
    gpu_time_end();
    frame_csv();
#ifndef HITZ_PLAYER_BUILD
    {   /* RECOMP_FLIPTIME=<ms>: log every flip-to-flip interval longer than this, with the
         * draws and triangles it carried (diagnostic for stalls). */
        static int thr = -2; static LARGE_INTEGER pf, last; static uint32_t d_last, t_last; static uint64_t du_last, hu_last, eu_last, dn_last, un_last; static ThreadCpu cur[TS_MAX], prev[TS_MAX]; static int cur_n, prev_n; static LONG smp_mark; static uint32_t cn_last, cvn_last; static double cm_last, cvm_last;
        LARGE_INTEGER now;
        if (thr == -2) { const char *e = getenv("RECOMP_FLIPTIME"); thr = e ? atoi(e) : -1; QueryPerformanceFrequency(&pf); }
        if (thr >= 0) {
            QueryPerformanceCounter(&now);
            /* Enumerating every system thread can itself cost several
             * milliseconds per frame. Basic frame timing must stay light. */
            cur_n = (getenv("RECOMP_FLIPTIME_THREADS") || getenv("RECOMP_FLIPTIME_PROF"))
                ? thread_cpu_snapshot(cur) : 0;
            if (getenv("RECOMP_FLIPTIME_PROF") && !s_smp_run) sampler_start();
            if (last.QuadPart) {
                double ms = 1000.0 * (double)(now.QuadPart - last.QuadPart) / (double)pf.QuadPart;
                if (ms > thr)
                    logf_("FLIPT flip %u dt %.1f ms draws %u tris %u nrt %d | in be_draw %.1f ms (tex hash %.1f decode %.1f ms, %u decodes, %u uploads)\n",
                          (unsigned)g.flips, ms, (unsigned)(g.draws - d_last), (unsigned)(g.tris - t_last), g.nrt,
                          (double)(s_draw_us - du_last) / 1000.0, (double)(s_hash_us - hu_last) / 1000.0,
                          (double)(s_dec_us - eu_last) / 1000.0, (unsigned)(s_dec_n - dn_last), (unsigned)(s_up_n - un_last));
                if (ms > thr) {
                    logf_("FLIPT   D3DCompile this interval: %u shaders %.1f ms (vertex shaders %u, %.1f ms)\n",
                          (unsigned)(s_cmp_n - cn_last), s_cmp_ms - cm_last, (unsigned)(s_cmp_vs_n - cvn_last),
                          s_cmp_vs_ms - cvm_last);
                    if (sc_enabled())
                        logf_("FLIPT   shader cache totals: %u hits (%.1f ms), %u misses, %u stored\n",
                              (unsigned)s_sc_hit, s_sc_ms, (unsigned)s_sc_miss, (unsigned)s_sc_store);
                }
                if (ms > thr) {
                    int a, p, nb = 0;
                    ThreadCpu busy[16];
                    for (a = 0; a < cur_n; a++) {
                        uint64_t prev0 = 0;
                        for (p = 0; p < prev_n; p++) if (prev[p].tid == cur[a].tid) { prev0 = prev[p].cpu100ns; break; }
                        if (prev0 && cur[a].cpu100ns - prev0 > 200000)       /* > 20 ms of CPU */
                        {
                            logf_("FLIPT   thread %lu cpu %.1f ms\n", (unsigned long)cur[a].tid,
                                  (double)(cur[a].cpu100ns - prev0) / 10000.0);
                            if (nb < 16) busy[nb++] = cur[a];
                        }
                    }
                    if (s_smp_run) sampler_report(smp_mark, s_smp_n, busy, nb);
                }
            }
            last = now; d_last = g.draws; t_last = g.tris;
            memcpy(prev, cur, sizeof(ThreadCpu) * (size_t)cur_n); prev_n = cur_n;
            smp_mark = s_smp_n;
            cn_last = s_cmp_n; cvn_last = s_cmp_vs_n; cm_last = s_cmp_ms; cvm_last = s_cmp_vs_ms;
            if (s_smp_n > SMP_MAX - 2000) { s_smp_n = 0; smp_mark = 0; }
            du_last = s_draw_us; hu_last = s_hash_us; eu_last = s_dec_us; dn_last = s_dec_n; un_last = s_up_n;
        }
    }
#endif /* !HITZ_PLAYER_BUILD */
    for (i = 0; i < g.nrt; i++) g.rt[i].uses = 0;
    g.flips++;
    benchmark_plan_tick();
#ifndef NHL_RELEASE
    {
        /* FPS in the title bar, once a second: presented flips per second, which is
         * what the toolkit's own window title and its "[GPU] fps" line count. */
        static ULONGLONG t_last, cpu_last;
        static uint32_t f_last, d_last;
        static DWORD ncpu;
        ULONGLONG now = GetTickCount64();
        if (!t_last) {
            FILETIME c, e, k, u;
            t_last = now; f_last = g.flips; d_last = g.draws;
            ncpu = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
            if (!ncpu) ncpu = 1;
            if (GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u))
                cpu_last = (((ULONGLONG)k.dwHighDateTime << 32) | k.dwLowDateTime) +
                           (((ULONGLONG)u.dwHighDateTime << 32) | u.dwLowDateTime);
            if (!InterlockedExchange(&s_gpu_started, 1)) {
                HANDLE th = CreateThread(NULL, 0, gpu_pct_thread, NULL, 0, NULL);
                if (th) CloseHandle(th); else s_gpu_pct = -2;
            }
        }
        else if (now - t_last >= 1000) {
            char tb[160], gb[16];
            double secs = (double)(now - t_last) / 1000.0;
            int cpu_pct = -1;
            LONG gp = s_gpu_pct;
            FILETIME c, e, k, u;
            /* CPU %: this process's kernel+user time over wall time, divided by the
             * logical processor count (100 % = every logical processor busy). */
            if (GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) {
                ULONGLONG cpu = (((ULONGLONG)k.dwHighDateTime << 32) | k.dwLowDateTime) +
                                (((ULONGLONG)u.dwHighDateTime << 32) | u.dwLowDateTime);
                double v = (double)(cpu - cpu_last) / (secs * 1e7 * (double)ncpu) * 100.0;
                cpu_pct = (int)(v + 0.5);
                if (cpu_pct > 100) cpu_pct = 100;
                cpu_last = cpu;
            }
            if (gp >= 0) snprintf(gb, sizeof gb, "%ld%%", (long)gp);
            else snprintf(gb, sizeof gb, "%s", gp == -2 ? "n/a" : "...");
            snprintf(tb, sizeof tb, "NHL Hitz 2003 - D3D11 | FPS: %.1f | CPU: %d%% | GPU: %s | draws/frame: %.0f",
                     (g.flips - f_last) / secs, cpu_pct, gb,
                     (g.flips - f_last) ? (double)(g.draws - d_last) / (g.flips - f_last) : 0.0);
            SetWindowTextA(g.hwnd, tb);
            if (getenv("RECOMP_PERF_LOG"))
                fprintf(stderr, "[PERF] t_ms=%llu fps=%.3f process_cpu_pct=%d gpu_pct=%ld present_hz=%u vsync=%d shader_compiles=%ld warm_blobs=%ld warm_objects=%ld\n",
                        (unsigned long long)now, (g.flips-f_last)/secs, cpu_pct, (long)gp,
                        s_present_override >= 0 ? (unsigned)s_present_override : SET_FPS_HZ[s_fpsi], g.vsync,
                        (long)s_sc_compiles,(long)s_warm_blob_hits,(long)s_warm_object_hits);
            if (g.log) logf_("title: %s\n", tb);
            t_last = now; f_last = g.flips; d_last = g.draws;
        }
    }
#endif
    pump_messages();
    quit_tick();
    /* Paused: the flip does not return, so the game stops here until the overlay closes. */
    pad_unblock_tick();
    gm_open_poll();
    pad_open_poll();
    while (s_q_active) { Sleep(8); pump_messages(); quit_tick(); pad_overlay_poll(); cc_overlay_poll(); lx_overlay_repaint(); }
    if (g.log && (g.flips % 300) == 0) {
        logf_("flips=%u t=%.1fs rcdraws=%u specs=%u specfail=%u spec_ms=%llu draws=%u tris=%u textures=%d decodes=%llu uploads=%llu decode_ms=%llu hash_ms=%llu\n",
              g.flips, (GetTickCount() - g.t0) / 1000.0, g.rc_draws, s_nspec, s_spec_fail, (unsigned long long)s_spec_ms, g.draws, g.tris, s_ntex,
              (unsigned long long)s_dec_n, (unsigned long long)s_up_n,
              (unsigned long long)(s_dec_us / 1000), (unsigned long long)(s_hash_us / 1000));
        logf_("pack_hits rink=%u logos=%u jerseys=%u glow=%u other=%u (hires=%d)\n", s_pack_hits[0], s_pack_hits[1], s_pack_hits[2], s_pack_hits[3], s_pack_hits[4], s_hires);
    }
    if (g.log && s_gstate > 0 && (g.flips % 300) == 0)
        logf_("gpuvs: draws=%lu verts=%lu MB=%lu programs=%u failed=%u compile_ms=%u mapfail=%lu\n",
              s_gdraws, s_gverts, s_gbytes >> 20, s_ngspec, s_gspec_fail, s_gspec_ms, s_gmapfail);
}

static void be_draw(const Nv2aSurface *s, const Nv2aBatch *b)
{
    uint64_t t0 = qpc_us();
    if (s_mv_cover && b) {                 /* the game's own movie, hidden under a mod's */
        const Nv2aBatchExt *xm = nv2a_pbx_current();
        if (full_movie_tex((xm && xm->tex_valid[0]) ? &xm->tex[0] : b->texture)) s_mv_game_flip = g.flips;
    }
    if (s_pack_kit && b && s) {            /* a mod's frame tiles gather in their layer; anything else lays it down first */
        const Nv2aBatchExt *xk = nv2a_pbx_current();
        const Nv2aTexture *tk = (xk && xk->tex_valid[0]) ? &xk->tex[0] : b->texture;
        int kit = tex_kit(tk), blk = !kit && tex_fe(tk) == WS_FE_BLACK ? kit_black(b, xk) : 0;
        s_kit_black = blk ? kit_colour(blk - 1) : NULL;
        if (blk == 1 && s_kit_black) kit = 2;       /* a strip hides the lines under it, as the game's black did */
        if (s_kit_rt && (!kit || s->color_va != s_kit_va)) kit_flush();
        if (blk == 2) s_kit_fresh = 1;         /* a panel covers what was there: its frame is a new one */
        s_kit_draw = kit;
    }
    if (s_ws_menu && b) {                  /* wide menus: the swoop is drawn in strips */
        const Nv2aBatchExt *x0 = nv2a_pbx_current();
        const Nv2aTexture *t = (x0 && x0->tex_valid[0]) ? &x0->tex[0] : b->texture;
        if (menu_movie_tex(t) && menu_movie_off()) return;
        if (tex_fe(t) == WS_FE_SWOOP) s_ws_swoop_flip = g.flips;
        if (ws_menu_on() && tex_fe(t) == WS_FE_SWOOP) {
            for (s_ws_pass = 1; s_ws_pass <= 2; s_ws_pass++) be_draw_impl(s, b);
            s_ws_pass = 0;
            s_draw_us += qpc_us() - t0;
            return;
        }
    }
    be_draw_impl(s, b);
    s_kit_draw = 0; s_kit_black = NULL;
    s_draw_us += qpc_us() - t0;
    {   /* RECOMP_D3D11_SNAP=<fromflip>,<toflip>,<step>[,<rtva hex>[,<first>]]: diagnostic. On dump flips in [fromflip,toflip)
         * write render target <rtva> (default 809AC000) after every <step>-th draw of the frame, as
         * snap_<flip>_<draw>.bmp, so one frame can be watched being built (draw index as in DLOG);
         * from draw <first> on, after every draw (<first> < 0: that many draws before the end of the previous flip). */
        static int on = -1; static unsigned f0, f1, stp, va; static int first = 0x7FFFFFFF; static uint32_t lastf = 0xFFFFFFFFu, di, prevn;
        if (on < 0) {
            const char *e = getenv("RECOMP_D3D11_SNAP");
            va = 0x809AC000u;
            on = (e && sscanf(e, "%u,%u,%u,%x,%d", &f0, &f1, &stp, &va, &first) >= 3 && stp) ? 1 : 0;
        }
        if (on && b && b->count && g.dump_prefix && g.dump_every) {
            uint32_t k = 0;
            if (g.flips != lastf) { lastf = (uint32_t)g.flips; prevn = di; di = 0; }
            k = di++;
            if ((g.flips % g.dump_every) == 0 && g.flips >= f0 && g.flips < f1 &&
                ((k % stp) == stp - 1 || (int64_t)k >= (first < 0 ? (int64_t)prevn + first : (int64_t)first))) {
                int i;
                for (i = 0; i < g.nrt; i++)
                    if (g.rt[i].va == va && g.rt[i].tex) {
                        char nm[64];
                        snprintf(nm, sizeof nm, "snap_%u_%04u", (unsigned)g.flips, (unsigned)k);
                        dump_tex(g.rt[i].tex, nm, 0);
                        break;
                    }
            }
        }
    }
}

void nv2a_gpu_flush_pending(void) { if (!s_async) batch_flush(); }

static const Nv2aBackend s_backend = { be_clear, be_draw, be_flip };

/* ---- the graphics thread ----
 * A single-producer single-consumer ring of records. The executor thread parses the push buffer and copies
 * everything a draw reads (state, vertices or the GPU vertex block, combiner, texture description) into the
 * ring; the graphics thread replays the records through be_clear/be_draw/be_flip/be_blit unchanged. Textures
 * are still read from guest memory at replay time. A flip drains the ring but does not protect
 * textures rewritten within a frame: Hitz 2003 therefore defaults to synchronous rendering.
 * Enabling this path requires preserving texture contents until each draw has consumed them. */
enum { Q_PAD, Q_CLEAR, Q_DRAW, Q_FLIP, Q_BLIT };
#define Q_BYTES (24u << 20)
typedef struct { uint32_t type, size; } QHdr;
typedef struct { QHdr h; Nv2aSurface s; Nv2aRenderState rs; uint32_t flags, argb, zst, format; } QClear;
typedef struct { QHdr h; uint32_t a, b, c, d; } QBlit;
typedef struct {
    QHdr h; Nv2aSurface s; Nv2aRenderState rs; Nv2aTexture tex; Nv2aBatchExt x; Nv2aCombiner rc; Nv2aGpuVs gv;
    uint32_t count, has_tex, has_x, has_rc, has_gv, nverts, next, block_bytes, format;
} QDraw;

static uint8_t *q_buf;
static volatile LONG64 q_head, q_tail;          /* bytes since start; head is the producer's, tail the consumer's */
static volatile LONG q_cons_sleep, q_prod_sleep;
static volatile LONG q_flips_posted, q_flips_done;
static HANDLE q_ev_data, q_ev_space, q_ev_done;

static size_t q_al(size_t n) { return (n + 15u) & ~(size_t)15u; }

/* A sleeping consumer is woken when a worthwhile amount is queued (a syscall per record cost the executor
 * a tenth of its time), and always at the end of a frame or when the ring is full; it also wakes by itself
 * after a millisecond. */
static void q_wake_consumer(int force)
{
    if (q_cons_sleep && (force || q_head - q_tail >= (64 << 10))) SetEvent(q_ev_data);
}

/* Room for n bytes at the producer's head, without wrapping inside the record. */
static uint8_t *q_reserve(size_t n)
{
    for (;;) {
        LONG64 head = q_head, tail = q_tail;
        size_t off = (size_t)(head % Q_BYTES);
        size_t pad = (off + n > Q_BYTES) ? Q_BYTES - off : 0;
        if ((size_t)(Q_BYTES - (head - tail)) >= pad + n) {
            if (pad) {
                QHdr *p = (QHdr *)(q_buf + off);
                p->type = Q_PAD; p->size = (uint32_t)pad;
                InterlockedExchange64(&q_head, head + (LONG64)pad);
                q_wake_consumer(1);
                off = 0;
            }
            return q_buf + off;
        }
        q_wake_consumer(1);
        InterlockedExchange(&q_prod_sleep, 1);
        if ((size_t)(Q_BYTES - (q_head - q_tail)) < pad + n)
            WaitForSingleObject(q_ev_space, 1);
        InterlockedExchange(&q_prod_sleep, 0);
    }
}

static void q_commit(size_t n, int force)
{
    InterlockedExchange64(&q_head, q_head + (LONG64)n);
    q_wake_consumer(force);
}

static void ab_clear(const Nv2aSurface *s, const Nv2aRenderState *rs, uint32_t flags, uint32_t argb, uint32_t zst)
{
    QClear *r = (QClear *)q_reserve(q_al(sizeof *r));
    r->h.type = Q_CLEAR; r->h.size = (uint32_t)q_al(sizeof *r);
    r->s = *s; r->rs = *rs; r->flags = flags; r->argb = argb; r->zst = zst;
    r->format = nv2a_pbx_surface_color_format();
    q_commit(r->h.size, 0);
}

static void ab_draw(const Nv2aSurface *s, const Nv2aBatch *b)
{
    const Nv2aBatchExt *x = (nv2a_pbx_current)();
    int gpu = x && x->gpu && x->gpu->block;
    size_t vb = 0, eb = 0, bb = 0, total;
    QDraw *r;
    uint8_t *p;

    if (!b || !b->count || !b->state) return;
    if (!gpu && !b->vertices) return;
    if (!gpu) {
        vb = q_al((size_t)b->count * sizeof(Nv2aVertex));
        if (x && x->ext) eb = q_al((size_t)b->count * sizeof(Nv2aVertexExt));
    } else
        bb = q_al(x->gpu->block_bytes);
    total = q_al(sizeof *r) + vb + eb + bb;
    r = (QDraw *)q_reserve(total);
    p = (uint8_t *)r + q_al(sizeof *r);
    r->h.type = Q_DRAW; r->h.size = (uint32_t)total;
    r->s = *s; r->rs = *b->state; r->count = b->count;
    r->format = nv2a_pbx_surface_color_format();
    r->has_tex = b->texture != NULL;
    if (r->has_tex) r->tex = *b->texture;
    r->has_x = x != NULL; r->has_rc = 0; r->has_gv = gpu; r->nverts = (uint32_t)(vb != 0); r->next = (uint32_t)(eb != 0);
    r->block_bytes = 0;
    if (x) {
        r->x = *x;
        if (x->rc) { r->rc = *x->rc; r->has_rc = 1; }
    }
    if (vb) { memcpy(p, b->vertices, (size_t)b->count * sizeof(Nv2aVertex)); p += vb; }
    if (eb) { memcpy(p, x->ext, (size_t)b->count * sizeof(Nv2aVertexExt)); p += eb; }
    if (gpu) {   /* the program text stays behind: the probe already made the shader, and the replay finds it by hash */
        const Nv2aGpuVs *g0 = x->gpu;
        r->gv.nslots = 0; r->gv.hash = g0->hash; r->gv.input_mask = g0->input_mask; r->gv.nidx = g0->nidx;
        r->gv.aa_sx = g0->aa_sx; r->gv.aa_sy = g0->aa_sy; r->gv.fog_mode = g0->fog_mode;
        r->gv.fog_px = g0->fog_px; r->gv.fog_py = g0->fog_py; r->gv.block_bytes = g0->block_bytes;
        r->block_bytes = g0->block_bytes;
        memcpy(p, g0->block, g0->block_bytes);
    }
    q_commit(total, 0);
}

static void ab_flip(void)
{
    QHdr *h = (QHdr *)q_reserve(16);
    LONG want = InterlockedIncrement(&q_flips_posted);
    h->type = Q_FLIP; h->size = 16;
    q_commit(16, 1);
    while ((LONG)(q_flips_done - want) < 0)
        WaitForSingleObject(q_ev_done, 1);
}

static void ab_blit(uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    QBlit *r = (QBlit *)q_reserve(q_al(sizeof *r));
    r->h.type = Q_BLIT; r->h.size = (uint32_t)q_al(sizeof *r);
    r->a = a; r->b = b; r->c = c; r->d = d;
    q_commit(r->h.size, 1);
}

static void be_blit(uint32_t src_va, uint32_t dst_va, uint32_t w, uint32_t h);

static void q_replay_draw(QDraw *r)
{
    Nv2aBatch b;
    uint8_t *p = (uint8_t *)r + q_al(sizeof *r);
    s_wformat = r->format;

    memset(&b, 0, sizeof b);
    b.count = r->count; b.state = &r->rs; b.texture = r->has_tex ? &r->tex : NULL;
    if (r->nverts) { b.vertices = (const Nv2aVertex *)p; p += q_al((size_t)r->count * sizeof(Nv2aVertex)); }
    if (r->has_x) {
        r->x.ext = NULL; r->x.rc = r->has_rc ? &r->rc : NULL; r->x.gpu = NULL;
        if (r->next) { r->x.ext = (const Nv2aVertexExt *)p; p += q_al((size_t)r->count * sizeof(Nv2aVertexExt)); }
        if (r->has_gv) { r->gv.block = p; r->gv.verify_out = NULL; r->gv.verify = 0; r->x.gpu = &r->gv; }
        s_wx = &r->x;
    } else
        s_wx = NULL;
    be_draw(&r->s, &b);
    s_wx = NULL;
}

static DWORD WINAPI gfx_thread_main(LPVOID unused)
{
    int spin = 0;
    (void)unused;
    init_window_and_device();
    MemoryBarrier();
    InterlockedExchange(&s_dev_ready, 1);
    for (;;) {
        LONG64 tail = q_tail, head = q_head;
        QHdr *h;
        if (tail == head) {
            if (++spin < 20000) { YieldProcessor(); continue; }
            InterlockedExchange(&q_cons_sleep, 1);
            if (q_head == q_tail) WaitForSingleObject(q_ev_data, 1);
            InterlockedExchange(&q_cons_sleep, 0);
            spin = 0;
            continue;
        }
        spin = 0;
        h = (QHdr *)(q_buf + (size_t)(tail % Q_BYTES));
        switch (h->type) {
        case Q_CLEAR: { QClear *c = (QClear *)h; s_wformat=c->format; be_clear(&c->s, &c->rs, c->flags, c->argb, c->zst); } break;
        case Q_DRAW:  q_replay_draw((QDraw *)h); break;
        case Q_BLIT:  { QBlit *c = (QBlit *)h; be_blit(c->a, c->b, c->c, c->d); } break;
        case Q_FLIP:
            be_flip();
            InterlockedIncrement(&q_flips_done);
            SetEvent(q_ev_done);
            break;
        default: break;
        }
        InterlockedExchange64(&q_tail, tail + (LONG64)h->size);
        if (q_prod_sleep) SetEvent(q_ev_space);
    }
    return 0;
}

static const Nv2aBackend s_backend_async = { ab_clear, ab_draw, ab_flip };

static int gfx_thread_start(void)
{
    const char *e = getenv("RECOMP_GFX_THREAD");
    if ((e && e[0] == '0') || getenv("RECOMP_GPUVS_VERIFY")) return 0;
    q_buf = (uint8_t *)VirtualAlloc(NULL, Q_BYTES, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    q_ev_data = CreateEventA(NULL, FALSE, FALSE, NULL);
    q_ev_space = CreateEventA(NULL, FALSE, FALSE, NULL);
    q_ev_done = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (!q_buf || !q_ev_data || !q_ev_space || !q_ev_done) return 0;
    s_async = 1;
    if (!CreateThread(NULL, 0, gfx_thread_main, NULL, 0, NULL)) { s_async = 0; return 0; }
    return 1;
}

/* Image blit of a whole render surface into a texture's address (RECOMP_NV_BLIT=1): keep
 * a GPU copy as a render surface with the destination's address, so a draw that samples
 * that texture finds it (rt_as_texture) instead of the never-written guest bytes. */
static void be_blit(uint32_t src_va, uint32_t dst_va, uint32_t w, uint32_t h)
{
    int i;
    RenderTarget *s = NULL, *d;
    Nv2aSurface fake;

    for (i = 0; i < g.nrt; i++)
        if (g.rt[i].va == src_va && g.rt[i].w == w && g.rt[i].h == h) { s = &g.rt[i]; break; }
    if (!s) { logf_("blit 0x%08X -> 0x%08X %ux%u: no such source surface\n", src_va, dst_va, w, h); return; }
    memset(&fake, 0, sizeof fake);
    fake.color_va = dst_va; fake.width = w; fake.height = h; fake.pitch = w * s->bytes_per_pixel;
    fake.bytes_per_pixel = s->bytes_per_pixel; fake.aa_sx = fake.aa_sy = 1;
    d = get_rt(&fake, s->color_format);
    if (!d) return;
    s = NULL;
    for (i = 0; i < g.nrt; i++)
        if (g.rt[i].va == src_va && g.rt[i].w == w && g.rt[i].h == h) { s = &g.rt[i]; break; }
    if (!s) return;
    rt_resolve(s);
    batch_copy(g.ctx, (ID3D11Resource *)d->tex, (ID3D11Resource *)s->tex);
    d->snap = 1;
    d->uses = 1;    /* keep it out of the eviction of unused entries */
    logf_("blit 0x%08X -> 0x%08X %ux%u flip %u\n", src_va, dst_va, w, h, g.flips);
}

/* Called from main.c when RECOMP_D3D11=1. */
void backend_d3d11_register(void)
{
    if (gfx_thread_start()) {
        nv2a_backend_register(&s_backend_async);
        nv2a_blit_register(ab_blit);
        fprintf(stderr, "[D3D11] back end registered (graphics thread)\n");
        return;
    }
    nv2a_backend_register(&s_backend);
    nv2a_blit_register(be_blit);
    fprintf(stderr, "[D3D11] back end registered (software rasteriser off)\n");
}
