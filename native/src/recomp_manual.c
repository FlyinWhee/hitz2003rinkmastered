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

/* Widescreen. 0x23E70 builds a perspective matrix: (out, u16 fov, float aspect, near, far),
 * m[0] = cot(fov/2) / aspect, m[5] = -cot(fov/2). Every caller passes 4:3 (the gameplay camera from
 * its +0x28 field, the front end as a constant). Substituting a wider aspect on the stack keeps the
 * vertical view and widens the horizontal one; the renderer widens its display surfaces to match.
 * Only exact 4:3 requests change, so any other projection (render-to-texture) is left alone. */
#ifdef _WIN32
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
void sub_00037210_enter(void)
{
    volatile float *m = (volatile float *)((uintptr_t)g_xbox_mem_offset + 0x00359720u);
    float a = hitz_widescreen_aspect(), cur;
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
void hitz_try_save(void);
static volatile long s_try_save;                          /* RECOMP_TRY_SAVE: run on the next main-menu message */
void hitz_try_save_request(void) { s_try_save = 1; }
void sub_000FB840_enter(void)
{
    uint32_t msg = *(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp + 4u);
    static uint32_t want;
    if (s_try_save) { s_try_save = 0; hitz_try_save(); }  /* the game thread, between messages */
    if (!want) want = hitz_fehash(HITZ_FE_EVT_EXIT);
    if (msg == want) {                 /* the patched package's response to B */
        fprintf(stderr, "[MENU] B on the main menu: exit prompt\n");
        hitz_exit_request();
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
        DWORD n = GetEnvironmentVariableA("LOCALAPPDATA", ini, MAX_PATH);
        level = 1;
        if (n && n < MAX_PATH - 40) {
            strcat(ini, "\\NHLHitz2003\\settings.ini");
            level = (int)GetPrivateProfileIntA("startup", "fast_intro", 1, ini);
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
void sub_00135D40_enter(void) { fe_trace("screen"); }   /* the next full screen (mainmenu.fng, ...) */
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
        hitz_fe_screen(base ? base + 1 : buf);
    }
}
#else
void sub_00176AD0_enter(void) { }
void sub_00135D40_enter(void) { }
void sub_00023E70_enter(void) { }   /* the Linux renderer does not widen yet */
void sub_00037210_enter(void) { }
void sub_000C7A20_enter(void) { }
void sub_000FB840_enter(void) { }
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
extern void sub_002B2631_gen(void);
void hitz_save_pump(void);
void sub_002B2631(void)   /* XInputGetState(handle, state) */
{
    hitz_save_pump();                  /* a save job in flight: its per-frame update (game thread) */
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
#ifdef _WIN32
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

/* Save experiment (RECOMP_TRY_SAVE=<frame>, backend_d3d11.c calls this on the game thread): a settings
 * save job built in spare guest memory, its setup run, then the save itself, with no screen. The job
 * (ctor 0x125590, vtable 0x2C8F30, ~0x5E5B4 bytes plus an I/O object) is the one Save Options keeps at
 * screen + 0xDF1C; Save Options runs job.124720(0) in its ctor and job->vtable[3] = 124E20(0,
 * "hitz20-03.db", "hitz20-03.db") on Overwrite. docs/SAVES.md. */
extern void sub_00125590(void);
extern void sub_00124720(void);
extern void sub_00124E20(void);
#define SAVE_JOB_VA 0x00620000u
static DWORD s_save_pump_until;                     /* hitz_save_pump drives the job until this tick */
#define G32(p) (*(uint32_t *)((uintptr_t)g_xbox_mem_offset + (uint32_t)(p)))
static void guest_push(uint32_t v) { g_esp -= 4; G32(g_esp) = v; }
void hitz_try_save(void)
{
    uint32_t eax = g_eax, ebx = g_ebx, ecx = g_ecx, edx = g_edx, esi = g_esi, edi = g_edi, ebp = g_ebp, esp = g_esp;
    memset((uint8_t *)g_xbox_mem_offset + SAVE_JOB_VA, 0, 0x70000);
    g_esp -= 0x100;                               /* below whatever the caller has on its stack */
    g_ecx = SAVE_JOB_VA; guest_push(0x00125590u); sub_00125590();
    fprintf(stderr, "[TRYSAVE] job built: vtable %08X kind %X\n", G32(SAVE_JOB_VA), G32(SAVE_JOB_VA + 4));
    g_ecx = SAVE_JOB_VA; guest_push(0); guest_push(0x00124720u); sub_00124720();
    fprintf(stderr, "[TRYSAVE] setup -> eax %08X\n", g_eax);
    g_ecx = SAVE_JOB_VA; guest_push(0x002C5F98u); guest_push(0x002C5F98u); guest_push(0); guest_push(0x00124E20u); sub_00124E20();
    fprintf(stderr, "[TRYSAVE] save -> eax %08X (esp %s)\n", g_eax, g_esp == esp - 0x100 ? "balanced" : "UNBALANCED");
    fflush(stderr);
    g_eax = eax; g_ebx = ebx; g_ecx = ecx; g_edx = edx; g_esi = esi; g_edi = edi; g_ebp = ebp; g_esp = esp;
    s_save_pump_until = GetTickCount() + 10000;
}

/* the job's update (0x123FC0, thiscall, float dt): what the save screen runs every frame ("Update Mem
 * Card"); it drives the job's I/O and calls its completion callback when done */
extern void sub_00123FC0(void);
void hitz_save_pump(void)
{
    static DWORD last;
    static int n;
    DWORD now;
    uint32_t eax, ebx, ecx, edx, esi, edi, ebp, esp, dtbits;
    float dt = 1.0f / 60.0f;
    if (!s_save_pump_until) return;
    now = GetTickCount();
    if ((int)(now - s_save_pump_until) > 0) { s_save_pump_until = 0; fprintf(stderr, "[TRYSAVE] pumped %d frames\n", n); return; }
    if (now - last < 15) return;
    last = now;
    memcpy(&dtbits, &dt, 4);
    eax = g_eax; ebx = g_ebx; ecx = g_ecx; edx = g_edx; esi = g_esi; edi = g_edi; ebp = g_ebp; esp = g_esp;
    g_esp -= 0x100;
    g_ecx = SAVE_JOB_VA; guest_push(dtbits); guest_push(0x00123FC0u); sub_00123FC0();
    n++;
    g_eax = eax; g_ebx = ebx; g_ecx = ecx; g_edx = edx; g_esi = esi; g_edi = edi; g_ebp = ebp; g_esp = esp;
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
recomp_func_t recomp_lookup_manual(uint32_t xbox_va)
{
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
