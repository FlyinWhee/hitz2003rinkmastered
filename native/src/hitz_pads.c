/* Native controllers.
 *
 * The game reads its pads through eight XAPI calls (statically linked in the XPP section; the game's
 * own pad layer is around 0x40C80-0x41A20 and keeps 4 hardware slots at 0x43FF30, 0xB8 each):
 *
 *   0x2B2363 XGetDevices(type)            0x2B2385 XGetDeviceChanges(type, &ins, &rem)
 *   0x2B23F2 XInputOpen(type, port, slot, params)          0x2B2448 XInputClose(h)
 *   0x2B2454 XInputGetCapabilities(h, caps)                0x2B2631 XInputGetState(h, state)
 *   0x2B26A0 XInputSetState(h, feedback)
 *
 * With the native path on, recomp_manual.c answers the gamepad ones here (other device types, the
 * memory units, still go to XAPI). Pad data comes from usb_gamepad_report(), the same report the
 * emulated USB pad sends -- XInput, the keyboard on pad 1, scripted pads (RECOMP_PAD_LIVE), the
 * Back button kept for the settings menu, input blocked behind the overlay -- so nothing about what
 * a press does changes. What goes away is the USB bring-up: no device enumeration at boot, so no
 * pad that the driver failed to take, and nothing for the boot fast-forward to wait for.
 *
 * The slots here are HITZ_PADS_MAX wide; how many the game asks for is the game's business (4 until
 * its own loops are widened: docs/SIX_PLAYER.md). */
#include "hitz_pads.h"
#include "hitz_home.h"   /* the data folder: %LOCALAPPDATA% or a portable install */

#if defined(_WIN32) || defined(HITZ_LINUX)
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern ptrdiff_t g_xbox_mem_offset;
#define GUEST(va) ((uint8_t *)((uintptr_t)g_xbox_mem_offset + (uint32_t)(va)))

extern int usb_gamepad_report(int pad, uint8_t *out, int max);   /* usb_gamepad.c */
extern unsigned usb_gamepad_script_pads(void);                     /* usb_gamepad.c */
#include "input/xinput_xbox.h"   /* xbox_InputSetState */
extern BOOL xbox_InputHostPresent(DWORD port);   /* overrides/xinput_device.c: SDL3 or XInput */

#define COLOUR_EVENTS_VA 0x601600u   /* 8 pointers, then the strings (to 0x6016A0); docs/SIX_PLAYER.md memory map */
#define HANDLE_BASE 0x7F504100u   /* handles are HANDLE_BASE + port: nonzero, never a guest pointer */
#define HOST_PADS 8               /* host controllers: 8 with SDL3, 4 with XInput (the rest report absent) */

typedef struct {
    int open;
    uint32_t packet;
    uint8_t last[20];
    uint16_t rumble_l, rumble_r;
} Pad;

static Pad s_pad[HITZ_PADS_MAX];
static uint32_t s_reported;       /* the mask XGetDevices/XGetDeviceChanges last reported */
static uint32_t s_present;        /* the current mask */
static DWORD s_present_at;

int hitz_pads_native(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_NATIVE_PADS");
        if (e) on = e[0] != '0';
        else {
            char ini[MAX_PATH];
            DWORD n = hitz_base_a(ini, MAX_PATH);
            on = 1;
            if (n && n < MAX_PATH - 40) {
                strcat(ini, "\\NHLHitz2003\\settings.ini");
                on = GetPrivateProfileIntA("input", "native_pads", 1, ini) != 0;
            }
        }
        fprintf(stderr, "[PADS] %s\n", on ? "native controllers (no USB bring-up)" : "controllers through the emulated USB");
    }
    return on;
}

/* How many players the game is offered: [input] players (default 6, the 3v3 build; 4 is the original
 * game; up to 8), RECOMP_PLAYERS overrides. Pads past it are never reported connected. */
static unsigned player_cap(void)
{
    static int cap = -1;
    if (cap < 0) {
        const char *e = getenv("RECOMP_PLAYERS");
        cap = 6;
        if (e && *e) cap = atoi(e);
        else {
            char ini[MAX_PATH];
            DWORD n = hitz_base_a(ini, MAX_PATH);
            if (n && n < MAX_PATH - 40) {
                strcat(ini, "\\NHLHitz2003\\settings.ini");
                cap = (int)GetPrivateProfileIntA("input", "players", 6, ini);
            }
        }
        if (cap < 1) cap = 1;
        if (cap > HITZ_PADS_MAX) cap = HITZ_PADS_MAX;
        fprintf(stderr, "[PADS] up to %d players\n", cap);
    }
    return (unsigned)cap;
}

/* Which pads are there: pad 1 always (the keyboard drives it), others while a host controller is
 * connected or a script presses buttons on them. Checking a missing XInput controller is slow, so
 * the scan runs every 500 ms, not every frame. */
static uint32_t present_mask(void)
{
    DWORD now = GetTickCount();
    if (s_present_at && now - s_present_at < 500u) return s_present;
    {
        uint32_t m = 1u | (usb_gamepad_script_pads() & ((1u << HITZ_PADS_MAX) - 1u));
        unsigned p;
        for (p = 1; p < HOST_PADS && p < HITZ_PADS_MAX; p++)
            if (xbox_InputHostPresent(p)) m |= 1u << p;
        m &= (1u << player_cap()) - 1u;
        if (m != s_present && s_present_at)
            fprintf(stderr, "[PADS] controllers: %08X -> %08X\n", s_present, m);
        s_present = m;
        s_present_at = now | 1u;
    }
    return s_present;
}

/* The relocated slots must sit in memory nothing else uses: above the image, below the toolkit
 * region. Checked once, at the game's first pad call. */
static void check_slots(void)
{
    extern uint32_t g_xbox_image_hi, g_xbox_region_base;
    static int done;
    uint32_t end = HITZ_PAD_SLOTS_VA + HITZ_PADS_MAX * HITZ_PAD_SLOT_SIZE;
    if (done) return;
    done = 1;
    if (g_xbox_image_hi > HITZ_PAD_SLOTS_VA || g_xbox_region_base < end)
        fprintf(stderr, "[PADS] ERROR: pad slots %08X-%08X overlap the image (ends %08X) or the toolkit "
                "region (%08X)\n", HITZ_PAD_SLOTS_VA, end, g_xbox_image_hi, g_xbox_region_base);
    {   /* players8: the per-controller colour events for the choose-players frames, 8 entries (the
         * game's table at 0x2F35E0 has 4; xbe_patches.py points its readers here). The packages
         * answer all eight; the order follows the player colours (0x2F65A0). */
        static const char *const ev[8] = { "SET BLUE", "SET RED", "SET GREEN", "SET YELLOW",
                                           "SET ORANGE", "SET PURPLE", "SET CYAN", "SET MAGENTA" };
        uint32_t s = COLOUR_EVENTS_VA + 0x40;
        int i;
        for (i = 0; i < 8; i++) {
            size_t n = strlen(ev[i]) + 1;
            memcpy(GUEST(s), ev[i], n);
            memcpy(GUEST(COLOUR_EVENTS_VA + 4 * i), &s, 4);
            s += (uint32_t)((n + 3) & ~3u);
        }
    }
}

uint32_t hitz_pads_get_devices(void)
{
    check_slots();
    s_reported = present_mask();
    return s_reported;
}

void hitz_pads_get_changes(uint32_t *insertions, uint32_t *removals)
{
    uint32_t cur = present_mask();
    *insertions = cur & ~s_reported;
    *removals = s_reported & ~cur;
    s_reported = cur;
}

static int handle_port(uint32_t h)
{
    uint32_t p = h - HANDLE_BASE;
    return (h >= HANDLE_BASE && p < HITZ_PADS_MAX) ? (int)p : -1;
}

int hitz_pads_is_handle(uint32_t h) { return handle_port(h) >= 0; }

uint32_t hitz_pads_open(uint32_t port)
{
    if (port >= HITZ_PADS_MAX || !(present_mask() & (1u << port))) return 0;
    memset(&s_pad[port], 0, sizeof s_pad[port]);
    s_pad[port].open = 1;
    fprintf(stderr, "[PADS] pad %u opened\n", port + 1);
    return HANDLE_BASE + port;
}

static void rumble(int p, uint16_t l, uint16_t r)
{
    if (p < HOST_PADS && (s_pad[p].rumble_l != l || s_pad[p].rumble_r != r)) {
        XBOX_VIBRATION v = { l, r };
        xbox_InputSetState((DWORD)p, &v);
    }
    s_pad[p].rumble_l = l;
    s_pad[p].rumble_r = r;
}

void hitz_pads_close(uint32_t h)
{
    int p = handle_port(h);
    if (p < 0) return;
    rumble(p, 0, 0);
    s_pad[p].open = 0;
    fprintf(stderr, "[PADS] pad %d closed\n", p + 1);
}

/* XINPUT_CAPABILITIES: SubType, Reserved, In (an XINPUT_GAMEPAD of supported bits), Out (rumble) --
 * 26 bytes, ending where the game keeps the current buttons (slot + 0x1E). */
uint32_t hitz_pads_get_caps(uint32_t h, uint32_t caps_va)
{
    uint8_t *c = GUEST(caps_va);
    if (handle_port(h) < 0) return ERROR_DEVICE_NOT_CONNECTED;
    memset(c, 0, 26);
    c[0] = 1;                          /* XINPUT_DEVSUBTYPE_GC_GAMEPAD */
    memset(c + 4, 0xFF, 18);           /* every button, trigger and axis */
    memset(c + 22, 0xFF, 4);           /* both motors */
    return ERROR_SUCCESS;
}

/* RECOMP_HEXDUMP=<spec>[,<spec>...], <spec> = <va>[*]:<bytes>: every 2 s, print the guest bytes
 * that changed since the last dump ("*" reads a pointer at va first). A research tool for the
 * game's per-controller tables (docs/SIX_PLAYER.md); runs from the pad poll, so only while the
 * game reads its pads. */
static void hexdump_poll(void)
{
    static const char *spec = (const char *)-1;
    static DWORD last;
    static uint8_t prev[16][512];
    static int have[16];
    char buf[512], *tok, *ctx = NULL;
    int k = 0;
    DWORD now = GetTickCount();
    if (spec == (const char *)-1) spec = getenv("RECOMP_HEXDUMP");
    if (!spec || now - last < 2000u) return;
    last = now;
    strncpy(buf, spec, sizeof buf - 1);
    buf[sizeof buf - 1] = 0;
    for (tok = strtok_s(buf, ",", &ctx); tok && k < 16; tok = strtok_s(NULL, ",", &ctx), k++) {
        char *p;
        uint32_t va = (uint32_t)strtoul(tok, &p, 0), n, i;
        for (;;) {   /* <va>[*][+<off>][*][+<off>]...: follow pointers and add offsets, in order */
            if (*p == '*') {
                va = *(uint32_t *)GUEST(va); p++;
                if (va < 0x10000u || va >= 0x04000000u) break;
            } else if (*p == '+') va += (uint32_t)strtoul(p + 1, &p, 0);
            else break;
        }
        n = *p == ':' ? (uint32_t)strtoul(p + 1, NULL, 0) : 16u;
        if (n > 512u) n = 512u;
        if (va < 0x10000u || va + n > 0x04000000u) continue;
        for (i = 0; i < n; i += 16) {
            uint32_t j, m = n - i < 16u ? n - i : 16u;
            if (have[k] && !memcmp(prev[k] + i, GUEST(va + i), m)) continue;
            fprintf(stderr, "[HEX] %08X+%03X:", va, i);
            for (j = 0; j < m; j++) fprintf(stderr, "%s%02X", j % 4 ? "" : " ", GUEST(va + i)[j]);
            fprintf(stderr, "\n");
        }
        memcpy(prev[k], GUEST(va), n);
        have[k] = 1;
    }
}

/* RECOMP_P8_TRACE: research log for the 6-player work (calls placed by scripts/gen_patches.py).
 * For "assign" (sub_0007CFB0: a human binding given to a team position) b is the binding; its +8 is
 * the controller index and +0xC the player it controls. */
void hitz_p8_trace(const char *what, uint32_t a, uint32_t s, uint32_t b)
{
    static int on = -1;
    if (on < 0) on = getenv("RECOMP_P8_TRACE") != NULL;
    if (!on) return;
    if (b >= 0x10000u && b < 0x04000000u)
        fprintf(stderr, "[P8] %s obj=%08X slot=%u binding=%08X ctrl=%u player=%08X\n", what, a, s, b,
                *(uint32_t *)GUEST(b + 8), *(uint32_t *)GUEST(b + 0xC));
    else
        fprintf(stderr, "[P8] %s obj=%08X slot=%u arg=%08X\n", what, a, s, b);
    if (a >= 0x10000u && a < 0x04000000u && !strcmp(what, "assign")) {   /* a = team: its bindings */
        uint32_t n = *(uint32_t *)GUEST(a + 0x5C), i;
        fprintf(stderr, "[P8]   team %08X id=%d bindings=%u:", a, (int)*(uint32_t *)GUEST(a + 0x6C), n);
        for (i = 0; i < n && i < 8; i++) {
            uint32_t bb = *(uint32_t *)GUEST(a + 0x18 + 4 * i);
            if (bb >= 0x10000u && bb < 0x04000000u) fprintf(stderr, " ctrl%u", *(uint32_t *)GUEST(bb + 8));
        }
        fprintf(stderr, "\n");
    }
}

/* XINPUT_STATE: dwPacketNumber, then XINPUT_GAMEPAD (wButtons, bAnalogButtons[8], 4 thumbs) -- the
 * report's bytes 2..19 in the same order. */
/* ---- Remapped controls ([controls] pad1..pad8 in settings.ini) ----------------------------------------
 * Per pad, a permutation of the eight analog buttons the game reads (A B X Y Black White LT RT; modern
 * pads give LB as Black and RB as White): map[p][physical] = the button the game sees. Applied only
 * while a match is being played -- the match update (0xA61B0, g_hitz_match_ticks) ran in the last
 * 100 ms -- so every menu, the pause menu and replays included, keeps A = select and B = back, and the
 * prompts never lie. Saved as eight digits, the default "01234567". */
extern volatile unsigned g_hitz_match_ticks;
static uint8_t s_map[HITZ_PADS_MAX][8];
static int s_map_loaded;

static void map_ini(char *ini)
{
    DWORD n = hitz_base_a(ini, MAX_PATH);
    if (n && n < MAX_PATH - 40) strcat(ini, "\\NHLHitz2003\\settings.ini");
    else ini[0] = 0;
}

static int map_valid(const uint8_t m[8])
{
    int seen = 0, i;
    for (i = 0; i < 8; i++) { if (m[i] > 7 || (seen & (1 << m[i]))) return 0; seen |= 1 << m[i]; }
    return 1;
}

static void map_load(void)
{
    char ini[MAX_PATH], key[8], v[16];
    int p, i;
    if (s_map_loaded) return;
    s_map_loaded = 1;
    map_ini(ini);
    for (p = 0; p < HITZ_PADS_MAX; p++) {
        uint8_t m[8];
        for (i = 0; i < 8; i++) s_map[p][i] = (uint8_t)i;
        if (!ini[0]) continue;
        snprintf(key, sizeof key, "pad%d", p + 1);
        GetPrivateProfileStringA("controls", key, "01234567", v, sizeof v, ini);
        for (i = 0; i < 8 && v[i] >= '0' && v[i] <= '7'; i++) m[i] = (uint8_t)(v[i] - '0');
        if (i == 8 && map_valid(m)) memcpy(s_map[p], m, 8);
        if (memcmp(s_map[p], "\0\1\2\3\4\5\6\7", 8)) fprintf(stderr, "[CONTROLS] pad %d remapped: %.8s\n", p + 1, v);
    }
}

void hitz_controls_get(int p, uint8_t map[8])
{
    map_load();
    if (p >= 0 && p < HITZ_PADS_MAX) memcpy(map, s_map[p], 8);
}

int hitz_controls_set(int p, const uint8_t map[8])
{
    char ini[MAX_PATH], key[8], v[16];
    int i;
    map_load();
    if (p < 0 || p >= HITZ_PADS_MAX || !map_valid(map)) return 0;
    memcpy(s_map[p], map, 8);
    for (i = 0; i < 8; i++) v[i] = (char)('0' + map[i]);
    v[8] = 0;
    map_ini(ini);
    snprintf(key, sizeof key, "pad%d", p + 1);
    if (ini[0]) WritePrivateProfileStringA("controls", key, v, ini);
    fprintf(stderr, "[CONTROLS] pad %d: %s\n", p + 1, v);
    return 1;
}

/* the controls screen's input ownership (hitz_pads_screen_input) and per-pad vibration */
static volatile int s_screen_input;
static int s_vib[HITZ_PADS_MAX] = { -1, -1, -1, -1, -1, -1, -1, -1 };

void hitz_pads_screen_input(int mode) { s_screen_input = mode; }

int hitz_pads_present(int p) { return p >= 0 && p < HITZ_PADS_MAX && (present_mask() & (1u << p)) != 0; }

int hitz_controls_vibration(int p)
{
    char ini[MAX_PATH], key[16];
    if (p < 0 || p >= HITZ_PADS_MAX) return 1;
    if (s_vib[p] < 0) {
        map_ini(ini);
        snprintf(key, sizeof key, "vibration%d", p + 1);
        s_vib[p] = ini[0] ? (GetPrivateProfileIntA("controls", key, 1, ini) != 0) : 1;
    }
    return s_vib[p];
}

void hitz_controls_set_vibration(int p, int on)
{
    char ini[MAX_PATH], key[16];
    if (p < 0 || p >= HITZ_PADS_MAX) return;
    s_vib[p] = on ? 1 : 0;
    map_ini(ini);
    snprintf(key, sizeof key, "vibration%d", p + 1);
    if (ini[0]) WritePrivateProfileStringA("controls", key, on ? "1" : "0", ini);
}

/* is a match being played right now (not paused, not in a menu)? */
static int controls_live(void)
{
    static unsigned seen;
    static ULONGLONG at;
    ULONGLONG now = GetTickCount64();
    unsigned t = g_hitz_match_ticks;
    if (t != seen) { seen = t; at = now; }
    return at && now - at < 100;
}

/* the pad's analog buttons (XINPUT_STATE + 6) through its map */
static void controls_apply(int p, uint8_t *s)
{
    uint8_t in[8];
    int i;
    map_load();
    if (!memcmp(s_map[p], "\0\1\2\3\4\5\6\7", 8) || !controls_live()) return;
    memcpy(in, s + 6, 8);
    memset(s + 6, 0, 8);
    for (i = 0; i < 8; i++)
        if (in[i] > s[6 + s_map[p][i]]) s[6 + s_map[p][i]] = in[i];
    {   /* RECOMP_CONTROLS_LOG=1: each remapped press, once */
        static int lg = -1;
        static uint8_t was[HITZ_PADS_MAX];
        uint8_t now = 0;
        if (lg < 0) lg = getenv("RECOMP_CONTROLS_LOG") != NULL;
        for (i = 0; i < 8; i++) if (in[i] > 0x40) now |= (uint8_t)(1 << i);
        if (lg && (now & ~was[p]))
            for (i = 0; i < 8; i++)
                if ((now & ~was[p]) & (1 << i))
                    fprintf(stderr, "[CONTROLS] pad %d: physical %d -> game %d (in play)\n", p + 1, i, s_map[p][i]);
        was[p] = now;
    }
}

static uint8_t s_peek[HITZ_PADS_MAX][22];   /* hitz_pads_peek */

/* The title screen ("PRESS START", title.fng) takes any face button too, as games do now: A, B, X or Y
 * press Start there (the face buttons themselves are hidden from it). Back stays the recomp menu's.
 * title.fng is a pop-up over bg.fng and mainmenu.fng, which load 13 frames after it, so it counts as up
 * until Start goes through (then 0.4 s more, for the game to take it). A face button counts only once it
 * has been up on the title: the press that skipped the intro movie is often still held when it shows. */
static volatile int s_title;
static ULONGLONG s_title_end;
static uint8_t s_title_armed[HITZ_PADS_MAX];
void hitz_pads_title(int on)
{
    if (on) { s_title_end = 0; memset(s_title_armed, 0, sizeof s_title_armed); }
    s_title = on;
}

uint32_t hitz_pads_get_state(uint32_t h, uint32_t state_va)
{
    uint8_t *s = GUEST(state_va), rep[20];
    int p = handle_port(h);
    memset(s, 0, 22);
    if (p == 0) hexdump_poll();
    if (p < 0 || !s_pad[p].open) return ERROR_DEVICE_NOT_CONNECTED;
    if (!(present_mask() & (1u << p))) return ERROR_DEVICE_NOT_CONNECTED;
    memset(rep, 0, sizeof rep);
    usb_gamepad_report(p, rep, 20);
    if (memcmp(rep, s_pad[p].last, 20)) { s_pad[p].packet++; memcpy(s_pad[p].last, rep, 20); }
    memcpy(s, &s_pad[p].packet, 4);
    s[4] = rep[2];                     /* wButtons: digital bits in the low byte */
    s[5] = rep[3];
    memcpy(s + 6, rep + 4, 16);        /* analog buttons and thumbs */
    if (p < HITZ_PADS_MAX) {
        memcpy(s_peek[p], s, 22);      /* the pad as pressed (the controls screen reads this) */
        controls_apply(p, s);          /* the game gets the remapped buttons, during play only */
        {   /* a mod's intro movie ended: the game's, hidden under it, is skipped as a player skips it (A) */
            extern int hitz_movie_skip_press(void);
            if (hitz_movie_skip_press()) s[6] = 0xFF;
        }
        if (s_title) {                 /* the title screen: A/B/X/Y are Start (wButtons 0x10) */
            int face = s[6] > 0x40 || s[7] > 0x40 || s[8] > 0x40 || s[9] > 0x40;
            if (s_title_end && GetTickCount64() > s_title_end) s_title = 0;
            else {
                if (!face) s_title_armed[p] = 1;
                else if (s_title_armed[p]) s[4] |= 0x10;
                memset(s + 6, 0, 4);
                if ((s[4] & 0x10) && !s_title_end) s_title_end = GetTickCount64() + 400;
            }
        }
        if (s_screen_input) {          /* the controls screen owns the pad: the game sees B at most */
            uint8_t b = s_screen_input == 1 ? s[7] : 0;
            memset(s + 4, 0, 18);
            s[7] = b;
        }
    }
    return ERROR_SUCCESS;
}

/* port p read now, past the overlays' input block, in the same 22-byte form (the controls page in
 * Rinkmastered Options: the game is held while it is up, so nothing is being read for it to peek at) */
extern int usb_gamepad_report_raw(int pad, uint8_t *out, int max);
int hitz_pads_raw(int p, uint8_t out[22])
{
    uint8_t rep[20];
    memset(out, 0, 22);
    if (p < 0 || p >= HITZ_PADS_MAX || !(present_mask() & (1u << p))) return 0;
    memset(rep, 0, sizeof rep);
    usb_gamepad_report_raw(p, rep, 20);
    out[4] = rep[2]; out[5] = rep[3];
    memcpy(out + 6, rep + 4, 16);
    return 1;
}

/* the last XINPUT_STATE the game read from port p (22 bytes), for the recomp's own screens: they see
 * exactly what the game saw, scripted pads included. 0 if that port was never read. */
int hitz_pads_peek(int p, uint8_t out[22])
{
    if (p < 0 || p >= HITZ_PADS_MAX) return 0;
    memcpy(out, s_peek[p], 22);
    return 1;
}

/* XINPUT_FEEDBACK: a header (dwStatus first) and XINPUT_RUMBLE at +0x42 (left, right motor). */
uint32_t hitz_pads_set_state(uint32_t h, uint32_t fb_va)
{
    uint8_t *f = GUEST(fb_va);
    uint16_t l, r;
    int p = handle_port(h);
    if (p < 0 || !s_pad[p].open) return ERROR_DEVICE_NOT_CONNECTED;
    memcpy(&l, f + 0x42, 2);
    memcpy(&r, f + 0x44, 2);
    if (!hitz_controls_vibration(p)) l = r = 0;   /* the controls screen's VIBRATION: OFF */
    rumble(p, l, r);
    memset(f, 0, 4);                   /* dwStatus: done */
    return ERROR_SUCCESS;
}

/* [POPUP]: every yes/no pop-up the game shows goes through sub_000CD800(kind, text); the log names
 * it (gen_patches.py calls this at its entry), so prompts such as the save questions can be found by
 * playing. Line breaks in the text print as " / ". */
void hitz_popup_trace(uint32_t kind, uint32_t text_va)
{
    char t[200];
    unsigned i = 0;
    if (text_va >= 0x10000u && text_va < 0x04000000u) {
        const char *s = (const char *)GUEST(text_va);
        for (; *s && i < sizeof t - 4; s++) {
            if (*s == '\n' || *s == '\r') { if (i && t[i - 1] != ' ') { t[i++] = ' '; t[i++] = '/'; t[i++] = ' '; } }
            else t[i++] = *s;
        }
    }
    t[i] = 0;
    fprintf(stderr, "[POPUP] kind=%u \"%s\"\n", kind, t);
    {
        extern void hitz_autosave_popup(void);
        extern uint32_t hitz_popup_text(const char *shown);
        extern __declspec(thread) uint32_t g_esp;
        uint32_t nt = hitz_popup_text(t);   /* a reworded prompt: the text argument swapped (we run at entry) */
        if (nt) *(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp + 8) = nt;
        hitz_autosave_popup();         /* leaving a season / tourney hub: save while it is in memory */
    }
}

#else  /* the Linux build keeps the USB path */
void hitz_popup_trace(uint32_t kind, uint32_t text_va) { (void)kind; (void)text_va; }
void hitz_p8_trace(const char *what, uint32_t a, uint32_t s, uint32_t b) { (void)what; (void)a; (void)s; (void)b; }
int hitz_pads_native(void) { return 0; }
int hitz_pads_is_handle(uint32_t h) { (void)h; return 0; }
uint32_t hitz_pads_get_devices(void) { return 0; }
void hitz_pads_get_changes(uint32_t *i, uint32_t *r) { *i = *r = 0; }
uint32_t hitz_pads_open(uint32_t port) { (void)port; return 0; }
void hitz_pads_close(uint32_t h) { (void)h; }
uint32_t hitz_pads_get_caps(uint32_t h, uint32_t va) { (void)h; (void)va; return 1167; }
uint32_t hitz_pads_get_state(uint32_t h, uint32_t va) { (void)h; (void)va; return 1167; }
uint32_t hitz_pads_set_state(uint32_t h, uint32_t va) { (void)h; (void)va; return 1167; }
int hitz_pads_peek(int p, uint8_t out[22]) { (void)p; (void)out; return 0; }
int hitz_pads_raw(int p, uint8_t out[22]) { (void)p; (void)out; return 0; }
void hitz_controls_get(int p, uint8_t map[8]) { int i; (void)p; for (i = 0; i < 8; i++) map[i] = (uint8_t)i; }
int hitz_controls_set(int p, const uint8_t map[8]) { (void)p; (void)map; return 0; }
void hitz_pads_screen_input(int mode) { (void)mode; }
int hitz_pads_present(int p) { return p == 0; }
int hitz_controls_vibration(int p) { (void)p; return 1; }
void hitz_controls_set_vibration(int p, int on) { (void)p; (void)on; }
#endif
