/* SDL3 gamepads on Windows (see sdl3_pads.h).
 *
 * SDL3.dll is loaded with LoadLibrary and the dozen calls used are looked up by name, so the exe
 * starts without it and falls back to XInput. Every SDL call runs on one thread of our own: it
 * pumps SDL's joystick layer (hot-plug included), reads each open gamepad and publishes an
 * XInput-shaped snapshot per slot under a lock; the game's threads only read snapshots and post
 * rumble values.
 *
 * A controller gets a player slot only when a button on it is pressed ([input] join=1, the default):
 * a paired controller nobody holds (a dongle with its pad off, Steam's stand-ins) never takes one. The
 * joining press itself is not passed on. Sticks and stick clicks never join (easily knocked). Slots are
 * stable: a controller that drops out leaves its slot kept for one of the same kind (vendor:product),
 * which takes it back on its next press; a different one takes the lowest slot nobody had. The slot is
 * also the controller's player index (the LED on pads that have one; none before joining). Each join
 * is queued for an on-screen note (sdl3_pads_note, backend_d3d11.c). There is no SDL window, so background events are allowed: the game window, not SDL,
 * has the focus. Under Steam (Windows, or Proton on Linux), Steam Input's virtual pads appear
 * here like any other, and SDL hides the physical device behind each one. */
#if defined(_WIN32) || defined(HITZ_LINUX)   /* HITZ_LINUX: libSDL3.so through LoadLibraryA (hitz_linux.c) */
#include "sdl3_pads.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct SDL_Gamepad SDL_Gamepad;
typedef unsigned int SDL_JoystickID;
typedef unsigned char SDLBOOL;        /* SDL3's bool: one byte */

#define SDL_INIT_GAMEPAD 0x00002000u
enum {   /* SDL_GamepadButton */
    B_SOUTH, B_EAST, B_WEST, B_NORTH, B_BACK, B_GUIDE, B_START, B_LSTICK, B_RSTICK,
    B_LSHOULDER, B_RSHOULDER, B_DUP, B_DDOWN, B_DLEFT, B_DRIGHT
};
enum { A_LX, A_LY, A_RX, A_RY, A_LT, A_RT };   /* SDL_GamepadAxis */

static struct {
    SDLBOOL (__cdecl *Init)(unsigned);
    SDLBOOL (__cdecl *SetHint)(const char *, const char *);
    const char *(__cdecl *GetError)(void);
    void (__cdecl *PumpEvents)(void);
    SDL_JoystickID *(__cdecl *GetGamepads)(int *);
    void (__cdecl *free_)(void *);
    SDL_Gamepad *(__cdecl *OpenGamepad)(SDL_JoystickID);
    void (__cdecl *CloseGamepad)(SDL_Gamepad *);
    const char *(__cdecl *GetGamepadName)(SDL_Gamepad *);
    SDLBOOL (__cdecl *SetGamepadPlayerIndex)(SDL_Gamepad *, int);
    SDLBOOL (__cdecl *GetGamepadButton)(SDL_Gamepad *, int);
    short (__cdecl *GetGamepadAxis)(SDL_Gamepad *, int);
    SDLBOOL (__cdecl *RumbleGamepad)(SDL_Gamepad *, unsigned short, unsigned short, unsigned);
    unsigned short (__cdecl *GetGamepadVendor)(SDL_Gamepad *);
    unsigned short (__cdecl *GetGamepadProduct)(SDL_Gamepad *);
    /* RECOMP_PAD_VIRTUAL only (test controllers), looked up when it is set */
    SDL_JoystickID (__cdecl *AttachVirtualJoystick)(const void *desc);
    SDLBOOL (__cdecl *DetachVirtualJoystick)(SDL_JoystickID);
    void *(__cdecl *OpenJoystick)(SDL_JoystickID);
    SDLBOOL (__cdecl *SetJoystickVirtualButton)(void *, int, SDLBOOL);
    SDLBOOL (__cdecl *SetJoystickVirtualAxis)(void *, int, short);
} S;
static HMODULE s_mod;

typedef struct {                  /* an open controller, joined or not */
    SDL_JoystickID id;            /* 0: none */
    SDL_Gamepad *pad;
    int slot;                     /* its player slot, -1 until a button press joins it */
    unsigned short vid, pid;
    WORD prev;                    /* buttons last read (a join needs a new press) */
    unsigned char dead[6], checked;   /* stick / trigger axes resting at an extreme when it connected */
    unsigned char quiet;          /* joined, but the joining press is not over: the game sees nothing yet */
    unsigned char trig_up[2];     /* a trigger back at rest since the last read (a join needs a new pull) */
} Dev;

typedef struct {                  /* a player slot (the game's pad n+1) */
    int dev;                      /* the Dev in it, -1: none */
    int kept;                     /* its controller went away: held for one of the same kind */
    unsigned short vid, pid;      /* the kind of controller last in it */
    XINPUT_STATE st;
    WORD rumble[2], sent[2];
} Slot;

#define DEVS_MAX 16
static Dev s_dev[DEVS_MAX];
static Slot s_slot[SDL3_PADS_MAX];
static CRITICAL_SECTION s_lock;
static volatile LONG s_state;     /* 0 not started, 1 running, -1 off */
static HANDLE s_ready;
static int s_join = 1;            /* [input] join (RECOMP_PAD_JOIN): 1 a controller joins on its first press */

/* joins for the on-screen notes (backend_d3d11.c), a small ring read by the render thread */
static volatile LONG s_note_w, s_note_r;
static int s_joined_any;              /* a controller has joined this session (the first gets no note) */
static int s_note[16];
static void note(int slot, int back)
{
    LONG w = s_note_w;
    if (w - s_note_r >= 16) return;
    s_note[w & 15] = slot | (back ? 0x100 : 0);
    InterlockedExchange(&s_note_w, w + 1);
}
int sdl3_pads_note(void)
{
    LONG r = s_note_r;
    int v;
    if (r == s_note_w) return -1;
    v = s_note[r & 15];
    InterlockedExchange(&s_note_r, r + 1);
    return v;
}

static int load(void)
{
    HMODULE m = s_mod = LoadLibraryA("SDL3.dll");
    if (!m) return 0;
#define GET(f, n) if (!(*(FARPROC *)&S.f = GetProcAddress(m, n))) return 0
    GET(Init, "SDL_Init"); GET(SetHint, "SDL_SetHint"); GET(GetError, "SDL_GetError");
    
#ifdef HITZ_LINUX   /* the game window's thread pumps SDL's events there; this thread only refreshes the pads */
    GET(PumpEvents, "SDL_UpdateGamepads");
#else
    GET(PumpEvents, "SDL_PumpEvents");
#endif
    GET(GetGamepads, "SDL_GetGamepads"); GET(free_, "SDL_free");
    GET(OpenGamepad, "SDL_OpenGamepad"); GET(CloseGamepad, "SDL_CloseGamepad");
    GET(GetGamepadName, "SDL_GetGamepadName"); GET(SetGamepadPlayerIndex, "SDL_SetGamepadPlayerIndex");
    GET(GetGamepadButton, "SDL_GetGamepadButton"); GET(GetGamepadAxis, "SDL_GetGamepadAxis");
    GET(RumbleGamepad, "SDL_RumbleGamepad");
    GET(GetGamepadVendor, "SDL_GetGamepadVendor"); GET(GetGamepadProduct, "SDL_GetGamepadProduct");
#undef GET
    return 1;
}

static const char *dev_name(Dev *d)
{
    const char *n = S.GetGamepadName(d->pad);
    return n ? n : "?";
}

/* The slot a controller joins: the one kept for its kind (it dropped out and came back, or one like it
 * stands in), else the lowest slot nobody had, else the lowest kept one. -1: all taken. */
static int pick_slot(const Dev *d)
{
    int k;
    for (k = 0; k < SDL3_PADS_MAX; k++)
        if (s_slot[k].dev < 0 && s_slot[k].kept && s_slot[k].vid == d->vid && s_slot[k].pid == d->pid) return k;
    for (k = 0; k < SDL3_PADS_MAX; k++) if (s_slot[k].dev < 0 && !s_slot[k].kept) return k;
    for (k = 0; k < SDL3_PADS_MAX; k++) if (s_slot[k].dev < 0) return k;
    return -1;
}

static void join(int di)
{
    Dev *d = &s_dev[di];
    int k = pick_slot(d), back;
    if (k < 0) { fprintf(stderr, "[SDL3] %s: no free slot (all %d taken)\n", dev_name(d), SDL3_PADS_MAX); return; }
    back = s_slot[k].kept && s_slot[k].vid == d->vid && s_slot[k].pid == d->pid;
    S.SetGamepadPlayerIndex(d->pad, k);
    EnterCriticalSection(&s_lock);
    memset(&s_slot[k].st, 0, sizeof s_slot[k].st);
    s_slot[k].rumble[0] = s_slot[k].rumble[1] = s_slot[k].sent[0] = s_slot[k].sent[1] = 0;
    s_slot[k].dev = di; s_slot[k].kept = 0; s_slot[k].vid = d->vid; s_slot[k].pid = d->pid;
    d->slot = k;
    d->quiet = s_join && s_joined_any ? 1 : 0;    /* the joining press is not passed on, except the session's first
                                                   * controller's: its press is the player starting the game (Start at the title) */
    LeaveCriticalSection(&s_lock);
    fprintf(stderr, "[SDL3] pad %d: %s (%04x:%04x) %s\n", k + 1, dev_name(d), d->vid, d->pid,
            !s_join ? "connected" : back ? "back in its slot" : "joined");
    /* no note for the session's first controller: the player starting the game knows it is theirs */
    if (s_join && s_joined_any) note(k, back);
    s_joined_any = 1;
}

/* Close the controllers that went away (a joined one's slot is kept for its kind); open new ones. With
 * [input] join=1 a new controller only waits for a button press (read_dev), else it joins now. */
static void scan(void)
{
    int n = 0, i, k;
    SDL_JoystickID *ids = S.GetGamepads(&n);
    for (k = 0; k < DEVS_MAX; k++) {
        Dev *d = &s_dev[k];
        int seen = 0;
        if (!d->id) continue;
        for (i = 0; i < n; i++) if (ids[i] == d->id) seen = 1;
        if (seen) continue;
        if (d->slot >= 0) {
            fprintf(stderr, "[SDL3] pad %d disconnected: the slot is kept for a %04x:%04x\n", d->slot + 1, d->vid, d->pid);
            EnterCriticalSection(&s_lock);
            s_slot[d->slot].dev = -1;
            s_slot[d->slot].kept = 1;
            memset(&s_slot[d->slot].st, 0, sizeof s_slot[d->slot].st);
            LeaveCriticalSection(&s_lock);
        } else fprintf(stderr, "[SDL3] %s (%04x:%04x) disconnected, never joined\n", dev_name(d), d->vid, d->pid);
        S.CloseGamepad(d->pad);
        memset(d, 0, sizeof *d);
        d->slot = -1;
    }
    for (i = 0; ids && i < n; i++) {
        int have = 0;
        SDL_Gamepad *g;
        Dev *d;
        for (k = 0; k < DEVS_MAX; k++) if (s_dev[k].id == ids[i]) have = 1;
        if (have) continue;
        for (k = 0; k < DEVS_MAX && s_dev[k].id; k++) {}
        if (k == DEVS_MAX) break;
        if (!(g = S.OpenGamepad(ids[i]))) continue;
        d = &s_dev[k];
        memset(d, 0, sizeof *d);
        d->id = ids[i]; d->pad = g; d->slot = -1;
        d->vid = S.GetGamepadVendor(g); d->pid = S.GetGamepadProduct(g);
        S.SetGamepadPlayerIndex(g, -1);   /* no player light until it joins */
        if (s_join) fprintf(stderr, "[SDL3] found %s (%04x:%04x): joins on a button press\n", dev_name(d), d->vid, d->pid);
        else join(k);
    }
    if (ids) S.free_(ids);
}

static SHORT flip(short v) { return (SHORT)(-1 - v); }   /* SDL's Y points down, XInput's up */

/* The buttons that join a controller: all but the stick clicks (a stick is easily knocked) */
#define JOIN_BUTTONS ((WORD)~(XINPUT_GAMEPAD_LEFT_THUMB | XINPUT_GAMEPAD_RIGHT_THUMB))

static void read_dev(int di)
{
    static const struct { int b; WORD x; } map[] = {
        { B_DUP, XINPUT_GAMEPAD_DPAD_UP }, { B_DDOWN, XINPUT_GAMEPAD_DPAD_DOWN },
        { B_DLEFT, XINPUT_GAMEPAD_DPAD_LEFT }, { B_DRIGHT, XINPUT_GAMEPAD_DPAD_RIGHT },
        { B_START, XINPUT_GAMEPAD_START }, { B_BACK, XINPUT_GAMEPAD_BACK },
        { B_LSTICK, XINPUT_GAMEPAD_LEFT_THUMB }, { B_RSTICK, XINPUT_GAMEPAD_RIGHT_THUMB },
        { B_LSHOULDER, XINPUT_GAMEPAD_LEFT_SHOULDER }, { B_RSHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER },
        { B_SOUTH, XINPUT_GAMEPAD_A }, { B_EAST, XINPUT_GAMEPAD_B },
        { B_WEST, XINPUT_GAMEPAD_X }, { B_NORTH, XINPUT_GAMEPAD_Y },
    };
    Dev *s = &s_dev[di];
    XINPUT_GAMEPAD g;
    unsigned i;
    int pulled = 0, first = !s->checked;
    memset(&g, 0, sizeof g);
    for (i = 0; i < sizeof map / sizeof map[0]; i++)
        if (S.GetGamepadButton(s->pad, map[i].b)) g.wButtons |= map[i].x;
    {   /* A device SDL takes for a gamepad without a real mapping (a "USB Device") can report a stick
         * axis fully pushed all the time: the menus then scroll on their own. A stick axis that sits
         * at an extreme when the pad connects is ignored for that pad (a real stick rests near 0), and
         * so is a trigger that rests pulled (a real one rests at 0). */
        static const int ax[6] = { A_LX, A_LY, A_RX, A_RY, A_LT, A_RT };
        static const char *nm[6] = { "left X", "left Y", "right X", "right Y", "left trigger", "right trigger" };
        short v[6];
        int a;
        for (a = 0; a < 6; a++) v[a] = S.GetGamepadAxis(s->pad, ax[a]);
        if (s->checked < 30) {   /* the first readings, while the driver settles */
            s->checked++;
            for (a = 0; a < 6; a++)
                if ((v[a] < -30000 || v[a] > (a < 4 ? 30000 : 24000)) && !s->dead[a]) {
                    s->dead[a] = 1;
                    fprintf(stderr, "[SDL3] %s: %s rests at %d: ignored\n", dev_name(s), nm[a], v[a]);
                }
        }
        for (a = 0; a < 6; a++) if (s->dead[a]) v[a] = 0;
        g.sThumbLX = v[0];
        g.sThumbLY = s->dead[1] ? 0 : flip(v[1]);
        g.sThumbRX = v[2];
        g.sThumbRY = s->dead[3] ? 0 : flip(v[3]);
        g.bLeftTrigger = (BYTE)(v[4] > 0 ? v[4] >> 7 : 0);    /* 0..32767 -> 0..255 */
        g.bRightTrigger = (BYTE)(v[5] > 0 ? v[5] >> 7 : 0);
        for (a = 0; a < 2; a++) {   /* a pull from rest: below a quarter, then past half */
            BYTE t = a ? g.bRightTrigger : g.bLeftTrigger;
            if (t < 64) s->trig_up[a] = 1;
            else if (t > 128 && s->trig_up[a] && !first) { pulled = 1; s->trig_up[a] = 0; }
        }
    }
    if (s->slot < 0) {
        WORD pressed = (WORD)(g.wButtons & ~s->prev & JOIN_BUTTONS);
        s->prev = g.wButtons;
        if (!first && s->checked >= 2 && (pressed || pulled)) {
            /* one press seen on two devices at once is one controller twice (a Steam Input stand-in and
             * the pad behind it): only the first joins */
            static DWORD last_t;
            static WORD last_b;
            static int last_d = -1;
            DWORD now = GetTickCount();
            WORD b = (WORD)(pressed | (pulled ? 0x8000u : 0));
            if (last_d >= 0 && last_d != di && b == last_b && now - last_t < 40u) {
                fprintf(stderr, "[SDL3] %s: the same press as another controller at the same moment: not joined\n", dev_name(s));
            } else {
                fprintf(stderr, "[SDL3] %s: button %04x%s pressed\n", dev_name(s), pressed, pulled ? " (trigger)" : "");
                join(di);
            }
            last_t = now; last_b = b; last_d = di;
        }
        if (s->slot < 0) return;
    }
    s->prev = g.wButtons;
    if (s->quiet) {   /* the joining press: nothing reaches the game until every button and trigger is let go */
        if (g.wButtons & JOIN_BUTTONS || g.bLeftTrigger >= 64 || g.bRightTrigger >= 64) memset(&g, 0, sizeof g);
        else s->quiet = 0;
    }
    {
        Slot *sl = &s_slot[s->slot];
        EnterCriticalSection(&s_lock);
        if (memcmp(&g, &sl->st.Gamepad, sizeof g)) { sl->st.Gamepad = g; sl->st.dwPacketNumber++; }
        LeaveCriticalSection(&s_lock);
    }
}

/* RECOMP_PAD_VIRTUAL=<file>: test controllers made by SDL itself (no hardware), driven by the file's lines,
 * read as they are added: "add <vid hex> <pid hex>" (the next number, from 1), "down <n> <button>",
 * "up <n> <button>" (SDL_GamepadButton numbers: 0 A, 1 B, 2 X, 3 Y, 4 Back, 6 Start, 11-14 D-pad),
 * "axis <n> <axis> <value>" (4 / 5 the triggers), "remove <n>". */
typedef struct {   /* SDL_VirtualJoystickDesc, SDL 3.2+ (136 bytes on 64-bit) */
    unsigned version; unsigned short type, padding, vendor_id, product_id, naxes, nbuttons, nballs, nhats,
    ntouchpads, nsensors, padding2[2]; unsigned button_mask, axis_mask; const char *name; const void *touchpads,
    *sensors; void *userdata; void *cb[8];
} VJDesc;
static void virt_poll(void)
{
    static const char *path = (const char *)-1;
    static long done;
    static void *js[8];
    static SDL_JoystickID jid[8];
    static int nj;
    FILE *f;
    char line[128];
    long at = 0;
    if (path == (const char *)-1) {
        path = getenv("RECOMP_PAD_VIRTUAL");
        if (path && *path) {
            *(FARPROC *)&S.AttachVirtualJoystick = GetProcAddress(s_mod, "SDL_AttachVirtualJoystick");
            *(FARPROC *)&S.DetachVirtualJoystick = GetProcAddress(s_mod, "SDL_DetachVirtualJoystick");
            *(FARPROC *)&S.OpenJoystick = GetProcAddress(s_mod, "SDL_OpenJoystick");
            *(FARPROC *)&S.SetJoystickVirtualButton = GetProcAddress(s_mod, "SDL_SetJoystickVirtualButton");
            *(FARPROC *)&S.SetJoystickVirtualAxis = GetProcAddress(s_mod, "SDL_SetJoystickVirtualAxis");
            if (!S.AttachVirtualJoystick || !S.OpenJoystick || !S.SetJoystickVirtualButton) path = NULL;
        }
    }
    if (!path || !*path || !(f = fopen(path, "r"))) return;
    while (fgets(line, sizeof line, f)) {
        unsigned a = 0, b = 0;
        int n = 0, v = 0;
        if (at++ < done) continue;
        if (!strchr(line, '\n')) break;   /* half written: next time */
        done = at;
        if (sscanf(line, "add %x %x", &a, &b) == 2 && nj < 8) {
            VJDesc d;
            memset(&d, 0, sizeof d);
            d.version = (unsigned)sizeof d; d.type = 1; d.vendor_id = (unsigned short)a; d.product_id = (unsigned short)b;
            d.naxes = 6; d.nbuttons = 15; d.button_mask = 0x7FFFu; d.axis_mask = 0x3Fu; d.name = "Test pad";
            jid[nj] = S.AttachVirtualJoystick(&d);
            js[nj] = jid[nj] ? S.OpenJoystick(jid[nj]) : NULL;
            if (js[nj]) { S.SetJoystickVirtualAxis(js[nj], 4, -32768); S.SetJoystickVirtualAxis(js[nj], 5, -32768); }
            fprintf(stderr, "[SDL3] test pad %d %s (%04x:%04x)\n", nj + 1, js[nj] ? "added" : "failed", a, b);
            nj++;
        } else if (sscanf(line, "down %d %u", &n, &b) == 2 && n >= 1 && n <= nj && js[n - 1]) {
            S.SetJoystickVirtualButton(js[n - 1], (int)b, 1);
        } else if (sscanf(line, "up %d %u", &n, &b) == 2 && n >= 1 && n <= nj && js[n - 1]) {
            S.SetJoystickVirtualButton(js[n - 1], (int)b, 0);
        } else if (sscanf(line, "axis %d %u %d", &n, &b, &v) == 3 && n >= 1 && n <= nj && js[n - 1]) {
            S.SetJoystickVirtualAxis(js[n - 1], (int)b, (short)v);
        } else if (sscanf(line, "remove %d", &n) == 1 && n >= 1 && n <= nj && jid[n - 1]) {
            S.DetachVirtualJoystick(jid[n - 1]);
            js[n - 1] = NULL; jid[n - 1] = 0;
        }
    }
    fclose(f);
}

static DWORD WINAPI pump(void *arg)
{
    int k, ok;
    DWORD last_scan = 0, last_virt = 0;
    (void)arg;
    S.SetHint("SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS", "1");   /* no SDL window: never "unfocused" */
    S.SetHint("SDL_NO_SIGNAL_HANDLERS", "1");
    ok = S.Init(SDL_INIT_GAMEPAD);
    if (!ok) fprintf(stderr, "[SDL3] init failed (%s): XInput\n", S.GetError());
    if (ok) {   /* the controllers already plugged in are open before the game's first look */
        fprintf(stderr, "[SDL3] gamepads on (up to %d)%s\n", SDL3_PADS_MAX,
                s_join ? ", each joins on its first button press ([input] join)" : "");
        S.PumpEvents();
        scan();
        last_scan = GetTickCount() | 1u;
        for (k = 0; k < DEVS_MAX; k++) if (s_dev[k].pad) read_dev(k);
    }
    InterlockedExchange(&s_state, ok ? 1 : -1);
    SetEvent(s_ready);
    if (!ok) return 0;
    for (;;) {
        DWORD now = GetTickCount();
        if (now - last_virt >= 50u) { virt_poll(); last_virt = now; }
        S.PumpEvents();
        if (!last_scan || now - last_scan >= 250u) { scan(); last_scan = now | 1u; }
        for (k = 0; k < DEVS_MAX; k++) if (s_dev[k].pad) read_dev(k);
        for (k = 0; k < SDL3_PADS_MAX; k++) {
            WORD r[2];
            Slot *sl = &s_slot[k];
            if (sl->dev < 0) continue;
            EnterCriticalSection(&s_lock);
            r[0] = sl->rumble[0]; r[1] = sl->rumble[1];
            LeaveCriticalSection(&s_lock);
            if (r[0] != sl->sent[0] || r[1] != sl->sent[1]) {
                /* held until changed; the duration only matters if we stop sending */
                S.RumbleGamepad(s_dev[sl->dev].pad, r[0], r[1], (r[0] | r[1]) ? 10000u : 0u);
                sl->sent[0] = r[0]; sl->sent[1] = r[1];
            }
        }
        Sleep(2);
    }
}

int sdl3_pads_active(void)
{
    static volatile LONG once;
    if (s_state) return s_state > 0;
    if (InterlockedCompareExchange(&once, 1, 0) == 0) {
        const char *be = getenv("RECOMP_INPUT_BACKEND");
        if (be && !_stricmp(be, "xinput")) {
            fprintf(stderr, "[SDL3] off ([input] backend=xinput): XInput\n");
            InterlockedExchange(&s_state, -1);
        } else if (!load()) {
            fprintf(stderr, "[SDL3] SDL3.dll not found or too old: XInput\n");
            InterlockedExchange(&s_state, -1);
        } else {
            HANDLE t;
            const char *j = getenv("RECOMP_PAD_JOIN");
            int k;
            s_join = !(j && *j == '0');
            for (k = 0; k < SDL3_PADS_MAX; k++) s_slot[k].dev = -1;
            for (k = 0; k < DEVS_MAX; k++) s_dev[k].slot = -1;
            InitializeCriticalSection(&s_lock);
            s_ready = CreateEventA(NULL, TRUE, FALSE, NULL);
            t = CreateThread(NULL, 0, pump, NULL, 0, NULL);
            if (!t) InterlockedExchange(&s_state, -1);
            else {
                CloseHandle(t);
                WaitForSingleObject(s_ready, 5000);   /* the first scan is quick; boot waits for it */
            }
        }
    }
    while (!s_state) Sleep(1);
    return s_state > 0;
}

DWORD sdl3_pads_get(DWORD slot, XINPUT_STATE *out)
{
    DWORD rc = ERROR_DEVICE_NOT_CONNECTED;
    if (slot >= SDL3_PADS_MAX || s_state <= 0) return rc;
    EnterCriticalSection(&s_lock);
    if (s_slot[slot].dev >= 0) { *out = s_slot[slot].st; rc = ERROR_SUCCESS; }
    LeaveCriticalSection(&s_lock);
    return rc;
}

DWORD sdl3_pads_rumble(DWORD slot, WORD low, WORD high)
{
    DWORD rc = ERROR_DEVICE_NOT_CONNECTED;
    if (slot >= SDL3_PADS_MAX || s_state <= 0) return rc;
    EnterCriticalSection(&s_lock);
    if (s_slot[slot].dev >= 0) { s_slot[slot].rumble[0] = low; s_slot[slot].rumble[1] = high; rc = ERROR_SUCCESS; }
    LeaveCriticalSection(&s_lock);
    return rc;
}

unsigned sdl3_pads_mask(void)
{
    unsigned m = 0;
    int k;
    if (s_state <= 0) return 0;
    EnterCriticalSection(&s_lock);
    for (k = 0; k < SDL3_PADS_MAX; k++) if (s_slot[k].dev >= 0) m |= 1u << k;
    LeaveCriticalSection(&s_lock);
    return m;
}
#endif
