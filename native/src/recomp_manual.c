/**
 * Manual function overrides and ICALL diagnostics
 *
 * This file provides:
 *   - recomp_lookup_manual()  : intercept specific Xbox VAs with hand-written code
 *   - recomp_icall_fail_log() : log when an indirect call target can't be resolved
 *   - ICALL trace ring buffer  : globals used by the RECOMP_ICALL macro
 *
 * The recomp pipeline generates an auto-dispatch table (recomp_lookup) that
 * resolves most function addresses. recomp_lookup_manual() is called FIRST,
 * giving you a chance to override any function with a custom implementation.
 *
 * Common reasons to add manual overrides:
 *   - Trace a function to understand call flow (wrap the generated version)
 *   - Fix a function the lifter translated incorrectly
 *   - Stub out a function that crashes (return early, set eax to a safe value)
 *   - Redirect a function to a native implementation (e.g., skip CRT init)
 *   - Intercept D3D/audio calls for custom rendering or sound
 */

#include <stdio.h>
#include "hitz_defaults.h"
#include "hitz_home.h"   /* the data folder: %LOCALAPPDATA% or a portable install */
#include <stdint.h>
#include <stddef.h>   /* ptrdiff_t */
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#define HITZ_TLS __declspec(thread)
#else
#include "platform/win32_compat.h"
#include <sys/uio.h>
#include <unistd.h>
#define HITZ_TLS __thread
#endif
#include <stdlib.h>

/* Guest cache flushes order coherent host memory; GPU completion is supplied
 * separately by the pushbuffer executor, never synthesized by this helper. */
void hitz_guest_wbinvd(void)
{
#ifdef _WIN32
    MemoryBarrier();
#else
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
}

/* ── ICALL trace ring buffer ───────────────────────────────── */

/*
 * These globals are written by the RECOMP_ICALL macro (defined in
 * recomp_types.h) every time an indirect call is dispatched. When a
 * crash occurs, the VEH handler or recomp_icall_fail_log() can dump
 * the last 16 call targets to help you trace what happened.
 *
 * The runtime owns them: xbox_kernel defines all three in
 * src/kernel/xbox_memory_layout.c, and recomp_types.h declares them extern.
 * Declare, do not define -- a definition here as well is a duplicate symbol,
 * and a project copied from this template failed to link on all three:
 *
 *   xbox_memory_layout.obj : error LNK2005: g_icall_count already defined
 *                            in recomp_manual.obj
 */
extern volatile uint32_t g_icall_trace[16];
extern volatile uint32_t g_icall_trace_idx;
extern volatile uint64_t g_icall_count;

typedef void (*recomp_func_t)(void);

/* ── Register state (defined in xbox_memory_layout.c) ──────── */

extern HITZ_TLS uint32_t g_eax;
extern HITZ_TLS uint32_t g_esp;
extern HITZ_TLS uint32_t g_ebx;
extern HITZ_TLS uint32_t g_ecx;
extern HITZ_TLS uint32_t g_edx;
extern HITZ_TLS uint32_t g_esi;
extern HITZ_TLS uint32_t g_edi;
extern HITZ_TLS uint32_t g_ebp;
extern ptrdiff_t g_xbox_mem_offset;

extern recomp_func_t recomp_lookup_kernel(uint32_t xbox_va);
extern recomp_func_t recomp_lookup(uint32_t xbox_va);
void recomp_icall_fail_log(uint32_t va);
recomp_func_t recomp_lookup_manual(uint32_t xbox_va);

/* Widescreen. 0x23E70 builds a perspective matrix: (out, u16 fov, float aspect, near, far),
 * m[0] = cot(fov/2) / aspect, m[5] = -cot(fov/2). Every caller passes 4:3 (the gameplay camera from
 * its +0x28 field, the front end as a constant). Substituting a wider aspect on the stack keeps the
 * vertical view and widens the horizontal one; the renderer widens its display surfaces to match.
 * Only exact 4:3 requests change, so any other projection (render-to-texture) is left alone. */
#if defined(_WIN32) || defined(HITZ_LINUX)
/* A match session: from the arena loading (or the first match update) until the front end
 * comes back. Pause, replays and intermissions stay inside it, so they stay wide. */
static volatile LONG s_match_session;
void hitz_widescreen_session(int on) { s_match_session = on ? 1 : 0; }   /* kernel_bridge.c file opens */
extern float hitz_widescreen_aspect(void);   /* backend_d3d11.c: 0 when widescreen is off */
extern void hitz_widescreen_note_camera(void);
void sub_00023E70_enter(void)
{
    /* Only the camera object's per-frame projection (returning to 0x1108C) is widened. The front
     * end's fixed 4:3 matrix (built once, returning to 0x24346) stays 4:3: menus are kept as one
     * consistent 4:3 picture, including 3D models whose helmets and sticks the game projects on
     * the CPU through that matrix and then draws flat. The renderer pillarboxes such frames. */
    float a;
    volatile float *aspect;
    if (*(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp) != 0x0001108Cu) return;
    /* ...and only in a match session: menus use the same camera object with an off-centre view
     * (jersey select), where widening would slide the players off their pedestals. */
    if (!s_match_session) return;
    a = hitz_widescreen_aspect();
    aspect = (volatile float *)((uintptr_t)g_xbox_mem_offset + g_esp + 0x0Cu);
    if (a > 1.34f && *aspect > 1.3332f && *aspect < 1.3335f) {
        *aspect = a;
        hitz_widescreen_note_camera();
    }
}
/* Widescreen culling. 0x37210 builds the stadium/crowd cull planes (tested per scene node by
 * 0x36CE0) from view (0x359760) x the CPU copy of the projection (0x359720). That copy can still
 * hold the 4:3 projection while the frame is drawn wide (seen in the pause menu and replays),
 * so fans at the sides of the wide image were culled. In wide frames, a 4:3 perspective copy
 * (aspect = -m5/m0, as 0x23E70 builds it) gets the wide aspect before the planes are made. */
extern int hitz_widescreen_frame_wide(void);
/* MODEL DETAIL. The game swaps models by their size on screen, seen as a jump when the camera closes in: a player
 * (sub_001B9D80) is player15 / player33 / the full model (a goalie Player33 / Player) under 0.15 / 0.4 of the screen's
 * height; a fan (sub_000375A0) is fanhi / fanlo / a flat picture past 400 / 3000 of scaled squared distance. Both
 * read their limits after this function's caller ran, and nothing else reads them. Full: the best model at any size. */
extern int hitz_model_detail(void);    /* backend_d3d11.c */
static void model_detail(void)
{
    static int was = -1;
    int full = hitz_model_detail();
    if (full == was) return;
    was = full;
    *(volatile float *)((uintptr_t)g_xbox_mem_offset + 0x004DDEF4u) = full ? -1.0f : *(volatile float *)((uintptr_t)g_xbox_mem_offset + 0x0030B128u);
    *(volatile float *)((uintptr_t)g_xbox_mem_offset + 0x004DDEF8u) = full ? -1.0f : *(volatile float *)((uintptr_t)g_xbox_mem_offset + 0x0030B12Cu);
    *(volatile float *)((uintptr_t)g_xbox_mem_offset + 0x002B9EBCu) = full ? 1e30f : 400.0f;
    *(volatile float *)((uintptr_t)g_xbox_mem_offset + 0x002B9EC0u) = full ? 1e30f : 3000.0f;
}
void sub_00037210_enter(void)
{
    volatile float *m = (volatile float *)((uintptr_t)g_xbox_mem_offset + 0x00359720u);
    float a = hitz_widescreen_aspect(), cur;
    model_detail();
    if (a <= 1.34f || !hitz_widescreen_frame_wide()) return;
    if (!(m[0] > 0.0f) || !(m[5] < 0.0f) || m[3] != 0.0f || m[11] == 0.0f) return;   /* perspective only */
    cur = -m[5] / m[0];
    if (cur > 1.3233f && cur < 1.3433f) m[0] = -m[5] / a;
}
/* Pause > Options > RECOMP SETTINGS. 0xC7A20 is the pause screen's message handler (it switches on
 * FEng message hashes: GAME OPTIONS SELECTED and so on). The patched PAUSE_LIST_OPTIONS package
 * (hitz_fe_patch.c) gives the new button an ACCEPT script that fires HITZ_FE_EVT_SETTINGS;
 * the game ignores that hash, and here it opens the recomp's settings screen. */
#include "hitz_fe_patch.h"
extern void hitz_menu_request(void);   /* backend_d3d11.c */
void sub_000C7A20_enter(void)
{
    uint32_t msg = *(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp + 4u);
    static uint32_t want;
    if (!want) want = hitz_fehash(HITZ_FE_EVT_SETTINGS);
    if (msg == want) {
        fprintf(stderr, "[MENU] RECOMP SETTINGS chosen in the pause menu\n");
        hitz_menu_request();
    }
}
/* B on the main menu: 0xFB840 is the main menu screen's message handler (slot 2 of its vtable at
 * 0x2C52C4). Pad_Back itself never reaches it, so the patched mainmenu package (hitz_fe_patch.c) turns B
 * into RECOMP EXIT for the code, and shows a B EXIT GAME prompt; here that opens "exit game?". */
extern void hitz_exit_request(void);   /* backend_d3d11.c */
void hitz_autosave_test(void);                            /* hitz_autosave.c: RECOMP_AUTOSAVE_TEST */
void sub_000FB840_enter(void)
{
    uint32_t msg = *(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp + 4u);
    static uint32_t want;
    hitz_autosave_test();
    if (!want) want = hitz_fehash(HITZ_FE_EVT_EXIT);
    if (msg == want) {                 /* the patched package's response to B */
        fprintf(stderr, "[MENU] B on the main menu: exit prompt\n");
        hitz_exit_request();
    }
}
/* Options: 0xFCA40 is the options screens' message handler (vtable 0x2C5544 slot 2; it only notes
 * Button_Pressed). The patched options_main package sends RECOMP RESET from RESET PROGRESS (where SAVE
 * OPTIONS was); here that opens "reset progress?". */
extern void hitz_reset_request(void);  /* backend_d3d11.c */
void sub_000FCA40_enter(void)
{
    uint32_t msg = *(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp + 4u);
    static uint32_t want;
    if (!want) want = hitz_fehash(HITZ_FE_EVT_RESET);
    if (msg == want) {
        fprintf(stderr, "[MENU] Options > RESET PROGRESS: confirm prompt\n");
        hitz_reset_request();
    }
}
/* Front-end trace: 0x176AD0 opens an FEng package as a pop-up over the current screen (savesettings.fng
 * from the settings-changed check at 0x11D02D, for one). One line per screen, so the save prompts can
 * be followed and answered by the recomp. */
static void fe_trace(const char *what);
/* FAST BOOT = SKIP ([startup] fast_intro=2): the boot packages chain themselves (Z_LOGO_SCREEN ->
 * Z_NHL_LEGAL -> Z_MIDWAY_LEGAL -> Z_MidwayLogo (Midway.avi) -> Z_BlackBox (BlackBox.avi) -> Z_FMV
 * (FMV.avi, the intro movie) -> title). The logo and legal screens load what the game needs (skipping
 * them froze the main menu), so they still run, fast-forwarded; asking for Z_MidwayLogo opens Z_FMV
 * instead, which skips the two logo movies. */
#define SKIP_INTRO_PATH_VA 0x6016C0u   /* free guest memory (docs/SIX_PLAYER.md map) */
static void skip_intro(void)
{
    static int level = -1, done;
    uint32_t name = *(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp + 4u);
    char buf[64];
    int i;
    if (done) return;
    if (level < 0) {
        char ini[MAX_PATH];
        DWORD n = hitz_base_a(ini, MAX_PATH);
        level = 1;
        if (n && n < MAX_PATH - 40) {
            strcat(ini, "\\NHLHitz2003\\settings.ini");
            level = (int)GetPrivateProfileIntA("startup", "fast_intro", ENH_FAST_INTRO, ini);
        }
    }
    if (level != 2 || name < 0x10000u || name >= 0x4000000u) return;
    for (i = 0; i < 63; i++) {
        char ch = *(volatile char *)((uintptr_t)g_xbox_mem_offset + name + i);
        if (!ch) break;
        buf[i] = (ch >= 'a' && ch <= 'z') ? (char)(ch - 32) : ch;
    }
    buf[i] = 0;
    if (!strstr(buf, "Z_MIDWAYLOGO.FNG")) return;
    {
        static const char path[] = "\\project\\Hitz2003\\Art\\FE\\Packages\\Z_FMV.fng";
        memcpy((void *)((uintptr_t)g_xbox_mem_offset + SKIP_INTRO_PATH_VA), path, sizeof path);
        *(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp + 4u) = SKIP_INTRO_PATH_VA;
        done = 1;
        fprintf(stderr, "[BOOT] fast boot = skip: logo movies skipped, on to the intro movie\n");
    }
}
void sub_00176AD0_enter(void) { skip_intro(); fe_trace("pop-up"); }
void hitz_teams_boot(void);
void sub_00135D40_enter(void) { hitz_teams_boot(); fe_trace("screen"); }   /* the next full screen (mainmenu.fng, ...) */
/* The match's own overlays (0xC66F0(this, name)): the period summaries come through here and not
 * through the two above. An intermission: the ice is resurfaced (backend_d3d11.c, ice wear). */
void sub_000C66F0_enter(void)
{
    extern void hitz_wear_reset(void);
    uint32_t name = *(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp + 4u);
    char buf[40];
    int i;
    if (name < 0x10000u || name >= 0x4000000u) return;
    for (i = 0; i < 39; i++) {
        char ch = *(volatile char *)((uintptr_t)g_xbox_mem_offset + name + i);
        if (!ch) break;
        buf[i] = (ch >= 32 && ch < 127) ? ch : '?';
    }
    buf[i] = 0;
    if (!_strnicmp(buf, "period_", 7)) { fprintf(stderr, "[FE] overlay %s: fresh ice\n", buf); hitz_wear_reset(); }
}
extern void hitz_fe_screen(const char *name);         /* backend_d3d11.c */
static void fe_trace(const char *what)
{
    uint32_t name = *(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp + 4u);
    char buf[64];
    int i;
    if (name < 0x10000u || name >= 0x4000000u) return;
    for (i = 0; i < 63; i++) {
        char ch = *(volatile char *)((uintptr_t)g_xbox_mem_offset + name + i);
        if (!ch) break;
        buf[i] = (ch >= 32 && ch < 127) ? ch : '?';
    }
    buf[i] = 0;
    fprintf(stderr, "[FE] %s %s\n", what, buf);
    fflush(stderr);
    {   /* the recomp's own screens follow the game's: full screens and the menus loaded over them
         * (Options > Controllers arrives as a pop-up package), by file name */
        const char *base = strrchr(buf, '\\');
        extern void hitz_autosave_screen(const char *name);   /* hitz_autosave.c */
        extern void hitz_ws_menu_screen(const char *name);    /* backend_d3d11.c: wide menus */
        extern void hitz_movie_screen(const char *name);      /* hitz_movie.c: a mod's intro movie */
        hitz_ws_menu_screen(base ? base + 1 : buf);
        hitz_movie_screen(base ? base + 1 : buf);
        hitz_fe_screen(base ? base + 1 : buf);
        hitz_autosave_screen(base ? base + 1 : buf);
        { extern void hitz_clips_screen(const char *name); hitz_clips_screen(base ? base + 1 : buf); }   /* hitz_clips_tour.c */
        {   /* back on the menus: the match (and the ref) is gone */
            extern void hitz_ref_match_over(void);
            extern void hitz_pads_title(int on);
            const char *s = base ? base + 1 : buf;
            /* "PRESS START": face buttons count (hitz_pads.c) until Start goes through; bg.fng and
             * mainmenu.fng load under the title, so they do not end it, anything else does */
            {   /* RECOMP_DEMO_NOW=1 (filming): the title screen's wait for the attract demo runs fast */
                extern void xbox_time_ff_again(int k);
                extern void xbox_time_ff_end(void);
                static int now = -1, on;
                if (now < 0) { const char *e = getenv("RECOMP_DEMO_NOW"); now = e && *e == '1'; }
                if (now && !_stricmp(s, "title.fng")) { xbox_time_ff_again(12); on = 1; }
                else if (on && _stricmp(s, "bg.fng") && _stricmp(s, "mainmenu.fng")) { xbox_time_ff_end(); on = 0; }
            }
            if (!_stricmp(s, "title.fng")) hitz_pads_title(1);
            else if (_stricmp(s, "bg.fng") && _stricmp(s, "mainmenu.fng")) hitz_pads_title(0);
            if (!_stricmp(s, "bg.fng") || !_stricmp(s, "mainmenu.fng"))
                hitz_ref_match_over();
        }
    }
}
#else
void sub_00176AD0_enter(void) { }
void sub_00135D40_enter(void) { }
void sub_000C66F0_enter(void) { }
void sub_00023E70_enter(void) { }   /* the Linux renderer does not widen yet */
void sub_00037210_enter(void) { }
void sub_000C7A20_enter(void) { }
void sub_000FB840_enter(void) { }
void sub_000FCA40_enter(void) { }
#endif


/* Native controllers (hitz_pads.c): the game's XAPI gamepad calls, answered from the host instead of
 * through the emulated USB controller. Each wrapper takes the call when the native path is on and it
 * is about a gamepad (XDEVICE_TYPE_GAMEPAD is the table at 0x2B14D4) or a handle hitz_pads gave out;
 * anything else (the memory units) runs the original XAPI body. All are stdcall: the wrapper pops
 * the return address and its arguments. */
#include "hitz_pads.h"
#define PADS_GAMEPAD_TYPE 0x002B14D4u
#define PADS_ARG(n) (*(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp + 4u * (n)))
static void pads_ret(uint32_t v, unsigned nargs) { g_eax = v; g_esp += 4u + 4u * nargs; }

extern void sub_002B2363_gen(void);
void sub_002B2363(void)   /* XGetDevices(type) */
{
    if (hitz_pads_native() && PADS_ARG(1) == PADS_GAMEPAD_TYPE) { pads_ret(hitz_pads_get_devices(), 1); return; }
    sub_002B2363_gen();
}
extern void sub_002B2385_gen(void);
void sub_002B2385(void)   /* XGetDeviceChanges(type, &insertions, &removals) */
{
    if (hitz_pads_native() && PADS_ARG(1) == PADS_GAMEPAD_TYPE) {
        uint32_t ins, rem;
        hitz_pads_get_changes(&ins, &rem);
        *(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + PADS_ARG(2)) = ins;
        *(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + PADS_ARG(3)) = rem;
        pads_ret((ins | rem) != 0, 3);
        return;
    }
    sub_002B2385_gen();
}
extern void sub_002B23F2_gen(void);
void sub_002B23F2(void)   /* XInputOpen(type, port, slot, params) */
{
    if (hitz_pads_native() && PADS_ARG(1) == PADS_GAMEPAD_TYPE) { pads_ret(hitz_pads_open(PADS_ARG(2)), 4); return; }
    sub_002B23F2_gen();
}
extern void sub_002B2448_gen(void);
void sub_002B2448(void)   /* XInputClose(handle) */
{
    if (hitz_pads_is_handle(PADS_ARG(1))) { hitz_pads_close(PADS_ARG(1)); pads_ret(0, 1); return; }
    sub_002B2448_gen();
}
extern void sub_002B2454_gen(void);
void sub_002B2454(void)   /* XInputGetCapabilities(handle, caps) */
{
    if (hitz_pads_is_handle(PADS_ARG(1))) { pads_ret(hitz_pads_get_caps(PADS_ARG(1), PADS_ARG(2)), 2); return; }
    sub_002B2454_gen();
}
/* Franchise (hitz_teams.c): the tour's opponents by their 2003 slots, not by a search for their
 * nicknames (thiscall, one argument: the nickname); the globe's constructor: the testing switch
 * RECOMP_FRANCHISE_ROUNDS. */
extern void sub_001A7990_gen(void);
int hitz_teams_franchise_slot(const char *name);
void hitz_teams_globe(void);
void sub_001A7990(void)
{
    uint32_t name = PADS_ARG(1);
    char buf[32];
    int i, slot;
    if (name >= 0x10000u && name < 0x4000000u) {
        for (i = 0; i < 31; i++) {
            buf[i] = *(volatile char *)((uintptr_t)g_xbox_mem_offset + name + (uint32_t)i);
            if (!buf[i]) break;
        }
        buf[i] = 0;
        slot = hitz_teams_franchise_slot(buf);
        if (slot >= 0) { pads_ret((uint32_t)slot, 1); return; }
    }
    sub_001A7990_gen();
}
void sub_000F39F0_enter(void) { hitz_teams_globe(); }
/* Choose Franchise with autosave (hitz_autosave.c): its constructor (thiscall, one argument) makes the
 * list full at 5 teams (FRANCHISE.db's slots); its cursor move (thiscall: direction, sound) steps over
 * the hidden LOAD FRANCHISE row (row 1). */
/* Every message to every live FE screen (the shared handler 0xCDF90: thiscall on the screen, the message
 * hash first): Choose Season's slot list reads its messages here (hitz_autosave.c); 0 = none. */
void hitz_season_msg(uint32_t screen, uint32_t *msg);
void sub_000CDF90_enter(void)
{
    uint32_t m = PADS_ARG(1);
    hitz_season_msg(g_ecx, &m);
    PADS_ARG(1) = m;
}
extern void sub_000D66C0_gen(void);
void hitz_franchise_screen(uint32_t self);
void sub_000D66C0(void)
{
    uint32_t self = g_ecx;
    sub_000D66C0_gen();
    hitz_franchise_screen(self);
}
extern void sub_000D6530_gen(void);
int hitz_franchise_nav_before(uint32_t self, int dir);
void hitz_franchise_nav_after(uint32_t self, int how);
void sub_000D6530(void)
{
    uint32_t self = g_ecx;
    int how = hitz_franchise_nav_before(self, (int)PADS_ARG(1));
    if (how < 0) { pads_ret(g_eax, 2); return; }
    g_ecx = self;
    sub_000D6530_gen();
    if (how) hitz_franchise_nav_after(self, how);
}
/* The ref who slides away at faceoffs (fixed 2026-12-11). The ref is a player-type object: new(0x34A0)
 * (sub_001DC0F0, one call site 0x5ADD2) then his constructor sub_00071480, which calls the shared base
 * constructor sub_00064820. That base leaves +0x3410..+0x342B unset, and +0x341C..+0x3424 is a vector
 * the ref's behaviour (sub_00064F80) adds to his velocity. The game relied on that memory being clean;
 * with mods shifting the heap, the ref sometimes landed on another object's old data (seen: -1.9e9 there),
 * the velocity clamped to his top speed and he slid off the ice at the drop for the whole session
 * (ref at 0x019Cxxxx in every bad session). Clear exactly that unset span after his constructor runs.
 * Not the whole object: zeroing all 0x34A0 bytes first put goalie gear on skaters (the object is not plain
 * fresh memory to the game). RECOMP_REF_ZERO=0 turns it off (to reproduce the bug). */
extern void sub_00071480_gen(void);
void sub_00071480(void)
{
    static int on = -1;
    uint32_t self = g_ecx;
    if (on < 0) { const char *e = getenv("RECOMP_REF_ZERO"); on = !e || atoi(e) != 0; }
    g_ecx = self;
    sub_00071480_gen();
    if (on && self >= 0x10000u && self < 0x4000000u - 0x34A0u) {
        volatile uint32_t *v = (volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + self + 0x3410);
        int k, dirty = 0;
        for (k = 0; k < 7; k++) { dirty |= v[k] != 0; v[k] = 0; }   /* +0x3410..+0x342B */
        if (dirty) fprintf(stderr, "[REF] object %08X came from used memory: his unset fields cleared\n", (unsigned)self);
    }
}

/* Ref trace: sub_00064DC0 (thiscall: move, flag, arg) starts a move on a player-type object; the ref's
 * puck drop is move 0xB (animation ref400) then 0xC (ref401) (move table 0x2EB2D0, 10 dwords a move, the
 * first an index into the animation names at 0x2EAC60). The object that plays a drop is taken for the ref
 * (g_hitz_ref_obj); his moves are logged as [REF], and backend_d3d11.c logs his state as it changes and
 * keeps his skeleton for the F12 bug capture. RECOMP_REF_WATCH_OFF=<offset> traps a field of his from
 * the drop (xbox_WatchArmVA: names the code that writes it). */
volatile uint32_t g_hitz_ref_obj;
volatile int g_hitz_ref_follow;   /* flips left to log the ref's motion after a drop (RECOMP_REF_FOLLOW=1) */
extern volatile unsigned g_hitz_match_ticks;
void xbox_WatchArmVA(uint32_t va, unsigned reports);   /* xbox_memory_layout.c */
void xbox_WatchLift(void);
/* fe_trace, back on the menus: the ref object is freed, so forget it and lift any trap on it (a page
 * left read-only broke the main menu's arc texture). */
void hitz_ref_match_over(void)
{
    if (!g_hitz_ref_obj) return;
    g_hitz_ref_obj = 0;
    xbox_WatchLift();
}
extern void sub_00064DC0_gen(void);
void sub_00064DC0(void)
{
    uint32_t self = g_ecx, move = PADS_ARG(1);
    if ((move == 0xB || move == 0xC) && self != g_hitz_ref_obj) {
        g_hitz_ref_obj = self;
        fprintf(stderr, "[REF] the ref is object %08X\n", (unsigned)self);
    }
    if (self && self == g_hitz_ref_obj)
        fprintf(stderr, "[REF] tick %u: move %X (flag %u, %u), velocity offset %08X\n", (unsigned)g_hitz_match_ticks,
                (unsigned)move, (unsigned)(PADS_ARG(2) & 0xFF), (unsigned)PADS_ARG(3),
                (unsigned)*(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + self + 0x341C));
    g_ecx = self;
    sub_00064DC0_gen();
    if (self && self == g_hitz_ref_obj && move == 0xC) {
        const char *wo = getenv("RECOMP_REF_WATCH_OFF"), *fo = getenv("RECOMP_REF_FOLLOW");
        if (fo && atoi(fo)) g_hitz_ref_follow = 45;
        if (wo) xbox_WatchArmVA(self + (uint32_t)strtoul(wo, NULL, 0), 6);
    }
}
/* a match loads its stadium (sub_0003F680: pack, rink, crowd) and its rink size (sub_000581B0): the
 * mod's extra NHL teams' stadiums as NHL arenas, or junior rinks in franchise (hitz_teams.c) */
void hitz_teams_stadium(void);
void sub_0003F680_enter(void) { hitz_teams_stadium(); }
void sub_000581B0_enter(void) { hitz_teams_stadium(); }

/* the season calendar's page (thiscall (first cell out, end cell out); this +0x404 the month; returns the
 * weekday names' shift): the months of 2002-03 are built in; a mod's season has its own (hitz_teams.c) */
extern void sub_000D3D40_gen(void);
int hitz_season_month(uint32_t month, uint32_t *first, uint32_t *end);
void sub_000D3D40(void)
{
    uint32_t month = *(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + g_ecx + 0x404u);
    uint32_t pf = PADS_ARG(1), pe = PADS_ARG(2), first, end;
    int turn = hitz_season_month(month, &first, &end);
    sub_000D3D40_gen();
    if (turn < 0) return;
    *(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + pf) = first;
    *(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + pe) = end;
    g_eax = (uint32_t)turn;
}

/* The announcer learns names once, as a match is set up: sub_00150080 hands the speech library
 * (sub_001D1980: this, name part, ids, count) the ids of the players in the two line-ups, once per
 * name part. A substitution during the match builds the teams again (sub_0007FE70 from sub_00059960)
 * and loads no names, so a player brought in from the bench was never named (2026-12-30). The calls
 * with player ids get both teams' whole rosters instead: 11 records of 0x8C bytes each at
 * [[0x4B4F7C] + 0x80 + 4 * team], id at +2. At most 22 names; the smallest name part has 32 slots. */
#define NAME_IDS_VA 0x601F00u   /* free guest memory (docs/SIX_PLAYER.md map): up to 32 ids */
#define NAME_IDS_MAX 32
void sub_001D1980_enter(void)
{
#define N32(a) (*(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + (uint32_t)(a)))
    uint32_t ret = N32(g_esp), ids = N32(g_esp + 8u), n = N32(g_esp + 12u), mgr = N32(0x4B4F7Cu), i, t, k, m = 0;
    if (ret < 0x0015014Fu || ret > 0x001501EBu || !mgr || n > NAME_IDS_MAX) return;   /* the calls with player ids */
    for (i = 0; i < n; i++) N32(NAME_IDS_VA + 4u * m++) = N32(ids + 4u * i);
    for (t = 0; t < 2; t++) {
        uint32_t rec = N32(mgr + 0x80u + 4u * t);
        for (i = 0; rec && i < 11u; i++) {
            uint32_t id = *(volatile uint16_t *)((uintptr_t)g_xbox_mem_offset + rec + i * 0x8Cu + 2u);
            if (!id || id == 0xFFFFu) continue;
            for (k = 0; k < m && N32(NAME_IDS_VA + 4u * k) != id; k++) { }
            if (k == m && m < NAME_IDS_MAX) N32(NAME_IDS_VA + 4u * m++) = id;
        }
    }
    N32(g_esp + 8u) = NAME_IDS_VA;
    N32(g_esp + 12u) = m;
    if (ret == 0x0015014Fu) {
        fprintf(stderr, "[SPEECH] names for %u players (%u in the line-ups):", (unsigned)m, (unsigned)n);
        for (i = 0; i < m; i++) fprintf(stderr, " %u", (unsigned)N32(NAME_IDS_VA + 4u * i));
        fprintf(stderr, "\n");
    }
#undef N32
}

/* the pause menu's replay updates: a clip render sets its time (hitz_clips_render.h) */
void sub_000B8580_enter(void) { extern void hitz_clips_replay_tick(uint32_t esp); hitz_clips_replay_tick(g_esp); }

extern void sub_002B2631_gen(void);
void hitz_autosave_pump(void);
void sub_002B2631(void)   /* XInputGetState(handle, state) */
{
    hitz_autosave_pump();              /* autosaves: started and driven once a frame (game thread) */
    { extern void hitz_clips_pump(void); hitz_clips_pump(); }   /* the jersey tour (hitz_clips_tour.c) */
    if (hitz_pads_is_handle(PADS_ARG(1))) { pads_ret(hitz_pads_get_state(PADS_ARG(1), PADS_ARG(2)), 2); return; }
    sub_002B2631_gen();
}
extern void sub_002B26A0_gen(void);
void sub_002B26A0(void)   /* XInputSetState(handle, feedback) */
{
    if (hitz_pads_is_handle(PADS_ARG(1))) { pads_ret(hitz_pads_set_state(PADS_ARG(1), PADS_ARG(2)), 2); return; }
    sub_002B26A0_gen();
}

extern void sub_0003D650(void);
/* Protect the actual match-update entry from boundary repair around its
 * previously discovered interior alias at 0xA61EC. Keep its body generated. */
volatile unsigned g_hitz_match_ticks;   /* calls of the match update: play is running while it climbs */
void sub_000A61B0_enter(void)
{
    static unsigned shown;
    g_hitz_match_ticks++;
#if defined(_WIN32) || defined(HITZ_LINUX)
    s_match_session = 1;
#endif
    if (shown++ < 3) fprintf(stderr, "[MATCH] update callback reached\n");
}

extern void sub_0003F680(void);
static int hitz_load_batch_depth, hitz_load_batch_pending;

static int hitz_nis_trace_enabled(void)
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("RECOMP_NIS_TRACE"); on = e && e[0] == '1'; }
    return on;
}


static uint32_t hitz_trace_u32(uint32_t p)
{
    uint32_t v = 0; SIZE_T got;
#ifdef _WIN32
    ReadProcessMemory(GetCurrentProcess(), (const void *)((uintptr_t)g_xbox_mem_offset+p), &v, sizeof v, &got);
#else
    struct iovec local={&v,sizeof(v)}, remote={(void *)((uintptr_t)g_xbox_mem_offset+p),sizeof(v)};
    (void)got;
    if (process_vm_readv(getpid(),&local,1,&remote,1,0)!=(ssize_t)sizeof(v)) v=0;
#endif
    return v;
}

#ifdef __linux__
/* A real RET needs no further lifting. Other unresolved targets must never
 * silently return success: stop at the missing guest code and recover it. */
void hitz_unresolved_target(uint32_t va)
{
    extern uint32_t g_xbox_image_lo,g_xbox_image_hi;
    if(va>=g_xbox_image_lo&&va<g_xbox_image_hi){
        uint8_t opcode=(uint8_t)hitz_trace_u32(va);
        /* Generated unresolved bodies only pop the return address. RET imm16
         * needs a translated body so its argument cleanup cannot be lost. */
        if(opcode==0xc3)return;
    }
    fprintf(stderr,"[FATAL] unresolved Xbox target %08X reached, return=%08X esp=%08X\n",va,hitz_trace_u32(g_esp),g_esp);
    fflush(stderr);abort();
}
#endif

static void hitz_nis_player_trace(const char *where, uint32_t player)
{
    unsigned i;
    fprintf(stderr, "[NIS-PLAYER] %s player=%08X state=%X flags=%X restore=%u anims",
            where, player, hitz_trace_u32(player+0x3368), hitz_trace_u32(player+0x33A4),
            hitz_trace_u32(player+0x188)&255);
    for (i=0; i<4; ++i) {
        uint32_t a = hitz_trace_u32(player+0x70+4*i);
        fprintf(stderr, " %08X:%X/%08X", a, hitz_trace_u32(a)&255, hitz_trace_u32(a+8));
    }
    fputc('\n', stderr);
}

void hitz_nis_read_trace(uint32_t buffer, uint32_t bytes, int64_t offset)
{
    unsigned t, i, j;
    if (!hitz_nis_trace_enabled() || bytes != 503296u) return;
    fprintf(stderr, "[NIS-REUSE] buffer=%08X bytes=%u offset=%lld active=%08X\n",
            buffer, bytes, (long long)offset, hitz_trace_u32(0x491F44));
    for (t=0; t<2; ++t) {
        uint32_t team = hitz_trace_u32(0x441B20+4*t), roster = hitz_trace_u32(team);
        if (!team || !roster) continue;
        for (i=0; i<7; ++i) {
            uint32_t player = hitz_trace_u32(roster+4*i);
            if (!player) continue;
            for (j=0; j<4; ++j) {
                uint32_t a = hitz_trace_u32(player+0x70+4*j), p = hitz_trace_u32(a+8);
                if (p >= buffer && (uint64_t)p < (uint64_t)buffer+bytes) {
                    hitz_nis_player_trace("before read", player);
                    break;
                }
            }
        }
    }
}

extern void sub_0006CEB0(void);
static void hitz_nis_restore_trace(void)
{
    uint32_t player = g_ecx;
    hitz_nis_player_trace("restore enter", player);
    sub_0006CEB0();
    hitz_nis_player_trace("restore exit", player);
}

/* Observe the NIS double-buffer state machine without changing completion or
 * reference counts. The animation crash follows reuse of one of its buffers. */
extern void sub_00146FF0(void);
static void hitz_nis_pump_trace(void)
{
    static uint32_t last[2][5];
    uint32_t before[2][5];
    unsigned i, j;
    for (i = 0; i < 2; ++i) {
        uint32_t p = *(uint32_t *)((uintptr_t)g_xbox_mem_offset + 0x491F3Cu + 4*i);
        uint32_t *m = (uint32_t *)((uintptr_t)g_xbox_mem_offset + p);
        before[i][0] = p; before[i][1] = m[0x34/4]; before[i][2] = m[1];
        before[i][3] = m[3]; before[i][4] = m[0x24/4];
        for (j = 0; j < 5; ++j) if (last[i][j] != before[i][j]) break;
        if (j < 5) {
            fprintf(stderr, "[NIS] slot=%u obj=%08X state=%u refs=%u/%u filepos=%08X active=%08X\n",
                    i, p, before[i][1], before[i][2], before[i][3], before[i][4],
                    *(uint32_t *)((uintptr_t)g_xbox_mem_offset + 0x491F44u));
            for (j = 0; j < 5; ++j) last[i][j] = before[i][j];
        }
    }
    sub_00146FF0();
}

/* Hitz 2003's group completion is instruction-equivalent to Pro's 0x28A70:
 * decrement 0x43F3A4 and post event 0x117 when it reaches zero. During the
 * request batch (0x3F680), synchronous reads must not post "all done" after
 * each individual request. Preserve the count and coalesce that event once.
 */
static void hitz_group_done(void)
{
    volatile uint32_t *count = (volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + 0x0043F3A4u);
    if (hitz_load_batch_depth) {
        *count = *count - 1;
        if (!*count) hitz_load_batch_pending = 1;
        g_esp += 4;
        return;
    }
    sub_0003D650();
}

/* The name and number on a player's back (hitz_backs.c): the number (0x149A40) and the name (0x149B30)
 * pick each glyph's place, 0x149950 stamps it; the mod's backs.ini moves them per team. The model draws
 * (0x1CD90, 0x1C480) for the sleeve-number test (RECOMP_ARM_NUMBERS) and RECOMP_BACKS_TRACE. */
#if defined(_WIN32) || defined(HITZ_LINUX)
void hitz_backs_number(uint32_t self, uint32_t esp);
void hitz_backs_name(uint32_t self, uint32_t esp);
void hitz_backs_stamp(uint32_t esp, uint32_t *ecx);
void hitz_backs_model(uint32_t self);
void sub_00149A40_enter(void) { hitz_backs_number(g_ecx, g_esp); }
void sub_00149B30_enter(void) { hitz_backs_name(g_ecx, g_esp); }
void sub_00149950_enter(void) { hitz_backs_stamp(g_esp, &g_ecx); }
void sub_0001CD90_enter(void) { hitz_backs_model(g_ecx); }
void sub_0001C480_enter(void) { hitz_backs_model(g_ecx); }

/* Head view (debug, hitz_headview.c: RECOMP_HEAD_VIEW, RECOMP_NO_HELMETS): wrappers of generated functions.
 * The model draws 0x1C480 (skinned: body, head, the helmet's parts) and 0x1CD90 (rigid): the helmet's draws
 * can be left out, the heads' places are noted. The view matrix's two setters, 0x23490 (matrix) and 0x23C50
 * (kind 1 world / 2 view / 3 projection, matrix): the matrix is turned about a head for the call. */
int hitz_headview_begin(uint32_t self, const char *which, uint32_t ret);
int hitz_headview_view(float *m, float *saved);
void hitz_headview_view_end(float *m, const float *saved);
extern void sub_0001C480_gen(void);
void sub_0001C480(void)
{
    uint32_t self = g_ecx;
    if (hitz_headview_begin(self, "skinned", *(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp))) { g_esp += 4; return; }
    g_ecx = self;
    sub_0001C480_gen();
}
extern void sub_0001CD90_gen(void);
void sub_0001CD90(void)                              /* thiscall, one stack argument (ret 4) */
{
    uint32_t self = g_ecx;
    if (hitz_headview_begin(self, "rigid", *(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp))) { g_esp += 8; return; }
    g_ecx = self;
    sub_0001CD90_gen();
}
/* The helmet (Equip.pck he00_0 / he01_0, models at [0x30B16C] / [0x30B250]) is drawn by 0x1E760 (thiscall, one
 * stack argument), from the equipment draws 0x1B68E0 and 0x1B6BC0: left out while helmets are off. */
int hitz_headview_helmets_off(void);
extern void sub_0001E760_gen(void);
void sub_0001E760(void)
{
    uint32_t self = g_ecx;
    if (hitz_headview_helmets_off() && self &&
        (self == *(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + 0x30B16Cu) ||
         self == *(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + 0x30B250u))) { g_esp += 8; return; }
    g_ecx = self;
    sub_0001E760_gen();
}
static void hitz_view_set(uint32_t mp, void (*gen)(void))
{
    float saved[16], *m = (float *)((uintptr_t)g_xbox_mem_offset + mp);
    int changed = mp >= 0x10000u && mp < 0x4000000u && hitz_headview_view(m, saved);
    gen();
    if (changed) hitz_headview_view_end(m, saved);
}
extern void sub_00023490_gen(void);
void sub_00023490(void) { hitz_view_set(*(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp + 4u), sub_00023490_gen); }
extern void sub_00023C50_gen(void);
void sub_00023C50(void)
{
    if (*(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp + 4u) == 2u)
        hitz_view_set(*(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp + 8u), sub_00023C50_gen);
    else sub_00023C50_gen();
}
#else
void sub_00149A40_enter(void) { }
void sub_00149B30_enter(void) { }
void sub_00149950_enter(void) { }
void sub_0001CD90_enter(void) { }
void sub_0001C480_enter(void) { }
#endif

/* Boost trail colours. 0x14A0F0 (thiscall on the uniform table 0x491FC8: uniform index, &colour 1,
 * &colour 2; ret 12) reads two texels of the uniform's jersey texture through D3D -- (105, 210) and
 * (8, 210) -- and the match keeps them as that skater's trail colours (player +0x1B64 / +0x1B68, drawn
 * by 0x30320). The game reads the texture in guest memory, which a mod's jersey never touches (it
 * replaces the picture on the GPU), so the trails kept the 2003 colours. After the game's own read, the
 * same two places come from the mod's picture when it has one (backend_d3d11.c hitz_mod_tex_pixels). The
 * uniform's texture: table entry +8 -> +0x14 (texture object) -> +0x14 (D3D texture: Data +4, Format +0xC). */
extern void sub_0014A0F0_gen(void);
#if defined(_WIN32) || defined(HITZ_LINUX)
int hitz_mod_tex_pixels(uint32_t data, uint32_t fmt, const int (*xy)[2], int n, uint32_t *out);
static uint32_t trail_m32(uint32_t a) { return a && a < 0x4000000u ? *(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + a) : 0; }
void sub_0014A0F0(void)
{
    static const int xy[2][2] = { { 105, 210 }, { 8, 210 } };
    uint32_t self = g_ecx, idx = PADS_ARG(1), p1 = PADS_ARG(2), p2 = PADS_ARG(3), d3d, c[2];
    sub_0014A0F0_gen();
    if (idx >= 64 || !p1 || !p2 || p1 >= 0x4000000u || p2 >= 0x4000000u) return;
    d3d = trail_m32(trail_m32(trail_m32(self + idx * 0xF0u + 8u) + 0x14u) + 0x14u);
    if (!d3d || !hitz_mod_tex_pixels(trail_m32(d3d + 4u), trail_m32(d3d + 0xCu), xy, 2, c)) return;
    *(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + p1) = c[0];
    *(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + p2) = c[1];
}
#else
void sub_0014A0F0(void) { sub_0014A0F0_gen(); }
#endif

/* The in-game card's picture box (olbio.fng "PORTRAIT", card +0x11C). The menu patch narrows it to a portrait's
 * shape (hitz_fe_patch.c patch_portraits: 78 x 80 to 62 x 80), but the game shows a team's logo in the same box:
 * 0x129140 fills it with the logo, 0x1289F0 / 0x128E10 / 0x1292C0 with a player (goals, penalties, ...). So the
 * box follows what is about to be put in it: a logo gets the game's own width back, a player the portrait shape.
 * An unpatched box (PLAYER PORTRAITS off) is never found narrow and is left alone.
 * The size is written as the game writes a colour (0x178030): on every script of the object (list +0x48, next +4),
 * track 4 of the script's tracks (count +0x1C, array +0x20, 0x18 bytes each: id, value bytes, type, flags), its
 * base key (+0x10) holding width and height at +0x10; the track's top flag bit is cleared as the game does. */
#define CARD_W_PORTRAIT 0.77f     /* HITZ_PORTRAIT_SHAPE */
#define CARD_W_LOGO     0.975f    /* the game's 78 x 80 */
static void card_picture(uint32_t card, int logo)
{
    static int narrowed;          /* the patch's box was seen this run */
    uint8_t *mem = (uint8_t *)(uintptr_t)g_xbox_mem_offset;
    uint32_t obj, scr, n = 0;
#define CARD_OK(a) ((a) >= 0x10000u && (a) < 0x3FFFF00u)
#define CARD_U32(a) (*(volatile uint32_t *)(mem + (a)))
    if (!CARD_OK(card) || !CARD_OK(obj = CARD_U32(card + 0x11Cu))) return;
    for (scr = CARD_U32(obj + 0x48u); CARD_OK(scr) && n < 16; scr = CARD_U32(scr + 4u), n++) {
        uint32_t trk = CARD_U32(scr + 0x20u), key;
        volatile float *wh;
        float r;
        if (CARD_U32(scr + 0x1Cu) < 5u || !CARD_OK(trk)) continue;
        trk += 4u * 0x18u;
        if (mem[trk + 1u] != 12 || !CARD_OK(key = CARD_U32(trk + 0x10u))) continue;
        wh = (volatile float *)(mem + key + 0x10u);
        if (!(wh[1] > 1.0f && wh[1] < 1000.0f)) continue;
        r = wh[0] / wh[1];
        if (r > CARD_W_PORTRAIT - 0.01f && r < CARD_W_PORTRAIT + 0.01f) {
            narrowed = 1;
            if (!logo) continue;
            wh[0] = CARD_W_LOGO * wh[1];
        } else if (!logo && narrowed && r > CARD_W_LOGO - 0.01f && r < CARD_W_LOGO + 0.01f) {
            wh[0] = CARD_W_PORTRAIT * wh[1];
        } else continue;
        mem[trk + 3u] &= 0x7F;
        fprintf(stderr, "[FE] card picture: %s, %.0f x %.0f\n", logo ? "a team's logo" : "a player", wh[0], wh[1]);
    }
#undef CARD_OK
#undef CARD_U32
}
void sub_00129140_enter(void) { card_picture(g_ecx, 1); }
void sub_001289F0_enter(void) { card_picture(g_ecx, 0); }
void sub_00128E10_enter(void) { card_picture(g_ecx, 0); }
void sub_001292C0_enter(void) { card_picture(g_ecx, 0); }

/* The trivia screen's update (this = the screen): its "save your settings?" prompt becomes a silent
 * save (hitz_autosave.c), or the whole screen is skipped ([saves] skip_trivia). */
void hitz_autosave_trivia(uint32_t self, float dt);
void sub_0011D070_enter(void)
{
    hitz_autosave_trivia(g_ecx, *(volatile float *)((uintptr_t)g_xbox_mem_offset + g_esp + 4u));   /* arg: the frame's time */
}

/* Queue the next full screen by name (0x135D40, thiscall on the FE state, ret 4; its _enter hook traces
 * it). With [saves] skip_trivia=1 the after-match trivia.fng (0x2C9BC8, queued only from 0x133708) is
 * never queued: hitz_autosave_trivia_queue moves the front end on as trivia's end would. */
extern void sub_00135D40_gen(void);
int hitz_autosave_trivia_queue(void);
void sub_00135D40(void)
{
    if (*(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp + 4u) == 0x002C9BC8u &&
        hitz_autosave_trivia_queue()) { g_esp += 8; return; }
    sub_00135D40_gen();
}

/* Choose Teams builds its team list (this = the screen): the mod's extra NHL teams then go in right
 * after the 30 NHL teams (hitz_teams.c, mod.ini [teams] nhl=). */
extern void sub_000DBD90_gen(void);
void hitz_teams_list_built(uint32_t self);
void sub_000DBD90(void)
{
    uint32_t self = g_ecx;
    sub_000DBD90_gen();
    hitz_teams_list_built(self);
}

/* Choose User Teams builds its "replace team" list (this = the screen): the mod's extra NHL teams
 * can be swapped into a season (hitz_teams.c; a season keeps 30 teams). */
extern void sub_000DFE40_gen(void);
void hitz_teams_replace_list(uint32_t self);
void sub_000DFE40(void)
{
    uint32_t self = g_ecx;
    sub_000DFE40_gen();
    hitz_teams_replace_list(self);
}

/* Playoffs' and Tourney's seeding pools (this = the screen): the mod's extra NHL teams too (hitz_teams.c). */
extern void sub_000FF5F0_gen(void);
extern void sub_00116E40_gen(void);
void hitz_teams_playoff_pool(uint32_t self);
void hitz_teams_tourney_pool(uint32_t self);
void sub_000FF5F0(void) { uint32_t self = g_ecx; sub_000FF5F0_gen(); hitz_teams_playoff_pool(self); }
void sub_00116E40(void) { uint32_t self = g_ecx; sub_00116E40_gen(); hitz_teams_tourney_pool(self); }

/* A team's jerseys (thiscall (team, with throwbacks), returns the count): a team with art 30+ (a mod's
 * Vegas and Seattle) can have the alternate too, when its teams.db byte 185 is 3 (hitz_teams.c). */
extern void sub_0018EE70_gen(void);
uint32_t hitz_teams_jerseys(uint32_t team, uint32_t n);
void sub_0018EE70(void) { uint32_t team = *(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp + 4u); sub_0018EE70_gen(); g_eax = hitz_teams_jerseys(team, g_eax); }

/* A side's jersey and goalie gear names (thiscall (side, kind, team record, art out, letter out, gear out),
 * ret 24): the gear suffix ("" or "2") never follows the jersey; when the side wears the alternate (kind 2)
 * and the mod gives that alternate its own gear, the suffix becomes "3": <art>_G3Pads ... (hitz_jersey_patch.c). */
extern void sub_00149640_gen(void);
int hitz_jerseys_alt_gear(const char *art);
void sub_00149640(void)
{
    uint8_t *m = (uint8_t *)(uintptr_t)g_xbox_mem_offset;
    uint32_t kind = *(volatile uint32_t *)(m + g_esp + 8u);
    uint32_t art = *(volatile uint32_t *)(m + g_esp + 0x10u), gear = *(volatile uint32_t *)(m + g_esp + 0x18u);
    sub_00149640_gen();
    if (kind == 2 && art && gear) {
        char a[8];
        int i;
        for (i = 0; i < 7 && m[art + i]; i++) a[i] = (char)m[art + i];
        a[i] = 0;
        if (i && hitz_jerseys_alt_gear(a)) { m[gear] = '3'; m[gear + 1] = 0; }
    }
}

static void hitz_load_batch(void)
{
    hitz_load_batch_depth++;
    sub_0003F680();
    hitz_load_batch_depth--;
    if (!hitz_load_batch_depth && hitz_load_batch_pending) {
        volatile uint32_t *count = (volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + 0x0043F3A4u);
        uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx;
        hitz_load_batch_pending = 0;
        if (!*count) {
            *count = 1;
            g_esp -= 4;
            *(uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp) = 0;
            sub_0003D650();
            g_eax = eax; g_ecx = ecx; g_edx = edx;
        }
    }
}

/* Diagnostic wrapper only: the event semantics live in kernel_bridge.c.
 * XPP at 0x002B397A / 0x002B44DE writes a stack KEVENT header directly,
 * then waits via this title's import at 0x002B9260. */
static void hitz_wait_trace(void)
{
    uint32_t *sp = (uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp);
    uint32_t ret = sp[0], obj = sp[1];
    uint32_t target = *(uint32_t *)((uintptr_t)g_xbox_mem_offset + 0x002B9260u);
    recomp_func_t original = recomp_lookup_kernel(target);
    /* D3D BlockOnTime queued its work before entering this interrupt wait.
     * The executor retires the real semaphore releases, but does not deliver
     * D3D's software-method-5 interrupt. Wait on the completion word instead.
     * At this call EBX is the fence record; its first dword is the target.
     * Verified in this XBE at 0x0021B5B8..0x0021B65B. */
    if (ret == 0x0021B65Bu) {
        uint32_t device = *(uint32_t *)((uintptr_t)g_xbox_mem_offset + 0x002359A0u);
        uint32_t word = *(uint32_t *)((uintptr_t)g_xbox_mem_offset + device + 0x34u);
        uint32_t fence = *(uint32_t *)((uintptr_t)g_xbox_mem_offset + g_ebx);
        volatile LONG *completed = (volatile LONG *)((uintptr_t)g_xbox_mem_offset + word);
        ULONGLONG began = GetTickCount64();
        static unsigned gpu_shown;
        if (word < 0x80000000u || word >= 0x84000000u || (word & 3u)) {
            fprintf(stderr, "[GPUWAIT] invalid completion word %08X\n", word);
            _Exit(87);
        }
        if (gpu_shown++ < 4)
            fprintf(stderr, "[GPUWAIT] record=%08X word=%08X target=%08X completed=%08X\n",
                    g_ebx, word, fence, (uint32_t)*completed);
        while ((int32_t)((uint32_t)InterlockedCompareExchange(completed, 0, 0) - fence) < 0) {
            if (GetTickCount64() - began > 10000) {
                fprintf(stderr, "[GPUWAIT] stalled: word=%08X completed=%08X target=%08X\n",
                        word, (uint32_t)*completed, fence);
                _Exit(87);
            }
            Sleep(1);
        }
        g_eax = 0;
        g_esp += 24; /* KeWaitForSingleObject: five arguments plus return */
        return;
    }
    static unsigned shown;
    int trace = ((ret >= 0x002B14A0u && ret < 0x002B9260u) ||
                 (ret >= 0x0020D500u && ret < 0x00238840u)) && shown++ < 64;
    ULONGLONG start = GetTickCount64();
    if (trace)
        fprintf(stderr, "[XPPWAIT] enter ret=%08X obj=%08X\n", ret, obj);
    if (original) original();
    if (trace)
        fprintf(stderr, "[XPPWAIT] return ret=%08X status=%08X after=%llu ms\n",
                ret, g_eax, (unsigned long long)(GetTickCount64() - start));
}

/* ── Manual function overrides ─────────────────────────────── */

/*
 * Return a function pointer to override the given Xbox VA, or NULL
 * to fall through to the auto-generated dispatch table.
 *
 * This is called on every indirect call (RECOMP_ICALL) and every
 * direct call through the dispatch table, so keep it fast. A chain
 * of if-statements on uint32_t compiles to a simple comparison
 * sequence; for large override tables, consider a sorted array
 * with binary search.
 *
 * Examples of common override patterns:
 *
 *   // Trace wrapper: log entry/exit around the generated function
 *   extern void sub_00012345(void);
 *   static void traced_sub_00012345(void) {
 *       fprintf(stderr, "[TRACE] sub_00012345 entered, eax=0x%08X\n", g_eax);
 *       sub_00012345();
 *       fprintf(stderr, "[TRACE] sub_00012345 returned, eax=0x%08X\n", g_eax);
 *   }
 *
 *   // Stub: skip a function entirely (return 0 in eax)
 *   static void stub_00067890(void) {
 *       g_eax = 0;
 *   }
 *
 *   // Fix: replace a broken lifted function with correct C
 *   static void fixed_sub_000ABCDE(void) {
 *       // Read arguments from stack/registers per calling convention
 *       uint32_t arg1 = g_ecx;
 *       uint32_t arg2 = MEM32(g_esp + 4);
 *       // ... correct implementation ...
 *       g_eax = result;
 *   }
 */
/* The arms the recompiler missed in sub_001A4C30's switch (Team Report in Season crashed, 2026-12-18).
 * The switch (cmp eax, 0x126; jmp [eax*4 + 0x1A598C]) has 0x127 slots, but the recompiler reads
 * at most 256 jump-table entries, so slots 0x100..0x126 were never lifted and the generated code's
 * fallback tail call found no function at them. Each arm is `mov [esp+4], handler; jmp common`
 * (C7 44 24 04 imm32 E9 rel32): done here, read from the game's own bytes. The only switch over 256. */
#define BIGSW_TABLE 0x001A598Cu
#define BIGSW_FIRST 0x100u
#define BIGSW_LAST  0x126u
static void bigsw_arm(uint32_t n)
{
    uint8_t *m = (uint8_t *)(uintptr_t)g_xbox_mem_offset;
    uint32_t arm = *(uint32_t *)(m + BIGSW_TABLE + n * 4u), target;
    recomp_func_t fn;
    if (m[arm] != 0xC7 || m[arm + 1] != 0x44 || m[arm + 2] != 0x24 || m[arm + 3] != 0x04 || m[arm + 8] != 0xE9) {
        fprintf(stderr, "[BIGSW] slot %03X: arm %08X is not mov/jmp\n", (unsigned)n, (unsigned)arm);
        g_esp += 4; g_eax = 0; return;
    }
    *(uint32_t *)(m + g_esp + 4u) = *(uint32_t *)(m + arm + 4);
    target = arm + 13u + *(uint32_t *)(m + arm + 9);
    fn = recomp_lookup_manual(target);
    if (!fn) fn = recomp_lookup(target);
    if (fn) { fn(); return; }
    recomp_icall_fail_log(target); g_esp += 4; g_eax = 0;
}
#define BIGSW_FN(n) static void bigsw_##n(void) { bigsw_arm(0x##n##u); }
BIGSW_FN(100) BIGSW_FN(101) BIGSW_FN(102) BIGSW_FN(103) BIGSW_FN(104) BIGSW_FN(105) BIGSW_FN(106) BIGSW_FN(107)
BIGSW_FN(108) BIGSW_FN(109) BIGSW_FN(10A) BIGSW_FN(10B) BIGSW_FN(10C) BIGSW_FN(10D) BIGSW_FN(10E) BIGSW_FN(10F)
BIGSW_FN(110) BIGSW_FN(111) BIGSW_FN(112) BIGSW_FN(113) BIGSW_FN(114) BIGSW_FN(115) BIGSW_FN(116) BIGSW_FN(117)
BIGSW_FN(118) BIGSW_FN(119) BIGSW_FN(11A) BIGSW_FN(11B) BIGSW_FN(11C) BIGSW_FN(11D) BIGSW_FN(11E) BIGSW_FN(11F)
BIGSW_FN(120) BIGSW_FN(121) BIGSW_FN(122) BIGSW_FN(123) BIGSW_FN(124) BIGSW_FN(125) BIGSW_FN(126)
static const recomp_func_t s_bigsw[] = {
    bigsw_100, bigsw_101, bigsw_102, bigsw_103, bigsw_104, bigsw_105, bigsw_106, bigsw_107,
    bigsw_108, bigsw_109, bigsw_10A, bigsw_10B, bigsw_10C, bigsw_10D, bigsw_10E, bigsw_10F,
    bigsw_110, bigsw_111, bigsw_112, bigsw_113, bigsw_114, bigsw_115, bigsw_116, bigsw_117,
    bigsw_118, bigsw_119, bigsw_11A, bigsw_11B, bigsw_11C, bigsw_11D, bigsw_11E, bigsw_11F,
    bigsw_120, bigsw_121, bigsw_122, bigsw_123, bigsw_124, bigsw_125, bigsw_126,
};
static recomp_func_t bigsw_lookup(uint32_t va)
{
    const uint8_t *m = (const uint8_t *)(uintptr_t)g_xbox_mem_offset;
    uint32_t n;
    for (n = BIGSW_FIRST; n <= BIGSW_LAST; n++)
        if (*(const uint32_t *)(m + BIGSW_TABLE + n * 4u) == va && m[va] == 0xC7)
            return s_bigsw[n - BIGSW_FIRST];
    return (recomp_func_t)0;
}

recomp_func_t recomp_lookup_manual(uint32_t xbox_va)
{
    if (xbox_va >= 0x001A5700u && xbox_va < 0x001A5987u && g_xbox_mem_offset) {
        recomp_func_t f = bigsw_lookup(xbox_va);
        if (f) return f;
    }
    if (xbox_va == 0x0006CEB0u && hitz_nis_trace_enabled()) return hitz_nis_restore_trace;
    if (xbox_va == 0x00146FF0u) {
        static int trace = -1;
        if (trace < 0) { const char *e = getenv("RECOMP_NIS_TRACE"); trace = e && e[0] == '1'; }
        if (trace) return hitz_nis_pump_trace;
    }
    if (xbox_va == 0x0003D650u) return hitz_group_done;
    if (xbox_va == 0x0003F680u) return hitz_load_batch;
    if (xbox_va >= 0xFE000000u && g_xbox_mem_offset) {
        static int trace = -1;
        if (trace < 0) { const char *e = getenv("RECOMP_XPP_WAIT_LOG"); trace = e && e[0] == '1'; }
        if (xbox_va == *(uint32_t *)((uintptr_t)g_xbox_mem_offset + 0x002B9260u)) {
            uint32_t ret = *(uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp);
            if (trace || ret == 0x0021B65Bu) return hitz_wait_trace;
        }
    }
    /*
     * TODO: Add your overrides here. Examples:
     *
     * if (xbox_va == 0x00012345) return traced_sub_00012345;
     * if (xbox_va == 0x00067890) return stub_00067890;
     * if (xbox_va == 0x000ABCDE) return fixed_sub_000ABCDE;
     */

    (void)xbox_va;
    return (recomp_func_t)0;
}

/* ── ICALL failure logging ─────────────────────────────────── */

/*
 * Called when RECOMP_ICALL cannot resolve a target address.
 * This usually means one of:
 *   - A vtable dispatch to an address not in the dispatch table
 *   - A function pointer loaded from uninitialized or corrupt memory
 *   - A kernel thunk address that the bridge doesn't handle
 *
 * During early bring-up you will see many of these. Most are harmless
 * (the ICALL macro pops the dummy return address and continues).
 * Focus on the ones that cause crashes or incorrect behavior.
 */
void recomp_icall_fail_log(uint32_t va)
{
    static uint64_t null_hits;
    if (!va && ++null_hits > 4 && null_hits % 1000 != 0) return;
    fprintf(stderr, "[ICALL] Failed to resolve VA 0x%08X (total calls: %llu)\n",
            va, (unsigned long long)g_icall_count);
    if (g_xbox_mem_offset && g_esp >= 0x10000u && g_esp < 0x03FFF000u) {
        const uint32_t *sp = (const uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp);
        fprintf(stderr, "  caller return=%08X esp=%08X eax=%08X ecx=%08X ebx=%08X args=%08X,%08X,%08X,%08X\n",
                sp[0], g_esp, g_eax, g_ecx, g_ebx, sp[1], sp[2], sp[3], sp[4]);
    }

    /* Dump last 16 call targets from the ring buffer */
    fprintf(stderr, "  Recent ICALL targets:\n");
    for (int i = 0; i < 16; i++) {
        int idx = (g_icall_trace_idx - 16 + i) & 15;
        if (g_icall_trace[idx])
            fprintf(stderr, "    [%2d] 0x%08X\n", i, g_icall_trace[idx]);
    }
    fflush(stderr);
}

/* An indirect call whose target is not code: a null or wild function pointer.
 *
 * Skipping these is right -- calling a data address is worse -- but skipping
 * them *silently* is not. They almost always arrive inside a loop, so the
 * symptom is a hang with no output rather than a diagnosable null vtable call.
 *
 * Rate-limited per address: a spin can produce millions of these, and the
 * useful information is which addresses occur, not how often.
 */
void recomp_icall_not_code_log(uint32_t va)
{
    enum { SLOTS = 16 };
    static uint32_t seen[SLOTS];
    static uint64_t hits[SLOTS];
    static int count;
    int i;

    for (i = 0; i < count; i++)
        if (seen[i] == va)
            break;
    if (i == count) {
        if (count == SLOTS)
            return;
        seen[count] = va;
        hits[count] = 0;
        count++;
    }
    hits[i]++;
    /* Report at 1, 10, 100, 1000 ... rather than once. A single line says a
     * wild pointer was skipped; the progression says it is being skipped in a
     * loop, which is the difference between a curiosity and the reason the
     * title is hung. */
    {
        uint64_t n = hits[i];
        while (n >= 10 && n % 10 == 0)
            n /= 10;
        if (n != 1)
            return;
    }
    fprintf(stderr, "[ICALL] target 0x%08X is not code -- skipped %llu time(s) "
                    "(null or wild function pointer, at call #%llu)\n",
            va, (unsigned long long)hits[i],
            (unsigned long long)g_icall_count);
    fflush(stderr);
}

/* ── Untranslated instructions ───────────────────────────────────────────
 *
 * The lifter emits RECOMP_UNIMPL(text, va) at every instruction it has no
 * translation for, in place of the bare comment it used to leave. The
 * instruction is still a no-op; this only stops the omission being silent.
 * RECOMP_UNIMPL_TRAP=1 aborts at the first hit, at the guest address of the
 * cause rather than wherever the damage surfaces. */
#include <stdlib.h>

void recomp_unimpl(const char *text, uint32_t va)
{
    static int printed;
    const char *trap = getenv("RECOMP_UNIMPL_TRAP");
    int stop = trap && *trap && *trap != '0';

    if (printed < 50 || stop) {
        printed++;
        fprintf(stderr,
                "[UNIMPL] untranslated instruction REACHED: `%s` at 0x%08X"
                " (a no-op; set RECOMP_UNIMPL_TRAP=1 to stop here)\n",
                text, va);
        fflush(stderr);
    }
    if (stop) abort();
}
