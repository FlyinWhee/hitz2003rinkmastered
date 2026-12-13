/* SDL3 gamepads on Windows (see sdl3_pads.h).
 *
 * SDL3.dll is loaded with LoadLibrary and the dozen calls used are looked up by name, so the exe
 * starts without it and falls back to XInput. Every SDL call runs on one thread of our own: it
 * pumps SDL's joystick layer (hot-plug included), reads each open gamepad and publishes an
 * XInput-shaped snapshot per slot under a lock; the game's threads only read snapshots and post
 * rumble values.
 *
 * Slots are stable: a controller keeps its slot until it is unplugged, and a new one takes the
 * lowest free slot. The slot is also the controller's player index (the LED on pads that have
 * one). There is no SDL window, so background events are allowed: the game window, not SDL,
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
} S;

typedef struct {
    SDL_JoystickID id;            /* 0: free */
    SDL_Gamepad *pad;
    XINPUT_STATE st;
    WORD rumble[2], sent[2];
    unsigned char dead[4], checked;   /* stick axes pinned at an extreme when the pad connected */
} Slot;

static Slot s_slot[SDL3_PADS_MAX];
static CRITICAL_SECTION s_lock;
static volatile LONG s_state;     /* 0 not started, 1 running, -1 off */
static HANDLE s_ready;

static int load(void)
{
    HMODULE m = LoadLibraryA("SDL3.dll");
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
#undef GET
    return 1;
}

/* Close the slots whose controller went away; open new controllers into the lowest free slots. */
static void scan(void)
{
    int n = 0, i, k;
    SDL_JoystickID *ids = S.GetGamepads(&n);
    for (k = 0; k < SDL3_PADS_MAX; k++) {
        int seen = 0;
        if (!s_slot[k].id) continue;
        for (i = 0; i < n; i++) if (ids[i] == s_slot[k].id) seen = 1;
        if (seen) continue;
        fprintf(stderr, "[SDL3] pad %d disconnected\n", k + 1);
        S.CloseGamepad(s_slot[k].pad);
        EnterCriticalSection(&s_lock);
        memset(&s_slot[k], 0, sizeof s_slot[k]);
        LeaveCriticalSection(&s_lock);
    }
    for (i = 0; ids && i < n; i++) {
        int have = 0;
        SDL_Gamepad *g;
        for (k = 0; k < SDL3_PADS_MAX; k++) if (s_slot[k].id == ids[i]) have = 1;
        if (have) continue;
        for (k = 0; k < SDL3_PADS_MAX && s_slot[k].id; k++) {}
        if (k == SDL3_PADS_MAX) break;
        if (!(g = S.OpenGamepad(ids[i]))) continue;
        S.SetGamepadPlayerIndex(g, k);
        EnterCriticalSection(&s_lock);
        memset(&s_slot[k], 0, sizeof s_slot[k]);
        s_slot[k].id = ids[i];
        s_slot[k].pad = g;
        LeaveCriticalSection(&s_lock);
        fprintf(stderr, "[SDL3] pad %d: %s\n", k + 1, S.GetGamepadName(g) ? S.GetGamepadName(g) : "?");
    }
    if (ids) S.free_(ids);
}

static SHORT flip(short v) { return (SHORT)(-1 - v); }   /* SDL's Y points down, XInput's up */

static void read_pad(Slot *s)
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
    XINPUT_GAMEPAD g;
    unsigned i;
    memset(&g, 0, sizeof g);
    for (i = 0; i < sizeof map / sizeof map[0]; i++)
        if (S.GetGamepadButton(s->pad, map[i].b)) g.wButtons |= map[i].x;
    g.bLeftTrigger = (BYTE)(S.GetGamepadAxis(s->pad, A_LT) >> 7);    /* 0..32767 -> 0..255 */
    g.bRightTrigger = (BYTE)(S.GetGamepadAxis(s->pad, A_RT) >> 7);
    {   /* A device SDL takes for a gamepad without a real mapping (a "USB Device") can report a stick
         * axis fully pushed all the time: the menus then scroll on their own. A stick axis that sits
         * at an extreme when the pad connects is ignored for that pad (a real stick rests near 0). */
        static const int ax[4] = { A_LX, A_LY, A_RX, A_RY };
        static const char *nm[4] = { "left X", "left Y", "right X", "right Y" };
        short v[4];
        int a;
        for (a = 0; a < 4; a++) v[a] = S.GetGamepadAxis(s->pad, ax[a]);
        if (s->checked < 30) {   /* the first readings, while the driver settles */
            s->checked++;
            for (a = 0; a < 4; a++)
                if ((v[a] < -30000 || v[a] > 30000) && !s->dead[a]) {
                    s->dead[a] = 1;
                    fprintf(stderr, "[SDL3] pad %d: %s axis rests at %d: ignored\n",
                            (int)(s - s_slot) + 1, nm[a], v[a]);
                }
        }
        for (a = 0; a < 4; a++) if (s->dead[a]) v[a] = 0;
        g.sThumbLX = v[0];
        g.sThumbLY = s->dead[1] ? 0 : flip(v[1]);
        g.sThumbRX = v[2];
        g.sThumbRY = s->dead[3] ? 0 : flip(v[3]);
    }
    EnterCriticalSection(&s_lock);
    if (memcmp(&g, &s->st.Gamepad, sizeof g)) { s->st.Gamepad = g; s->st.dwPacketNumber++; }
    LeaveCriticalSection(&s_lock);
}

static DWORD WINAPI pump(void *arg)
{
    int k, ok;
    DWORD last_scan = 0;
    (void)arg;
    S.SetHint("SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS", "1");   /* no SDL window: never "unfocused" */
    S.SetHint("SDL_NO_SIGNAL_HANDLERS", "1");
    ok = S.Init(SDL_INIT_GAMEPAD);
    if (!ok) fprintf(stderr, "[SDL3] init failed (%s): XInput\n", S.GetError());
    if (ok) {   /* the controllers already plugged in are in their slots before the game's first look */
        fprintf(stderr, "[SDL3] gamepads on (up to %d)\n", SDL3_PADS_MAX);
        S.PumpEvents();
        scan();
        last_scan = GetTickCount() | 1u;
        for (k = 0; k < SDL3_PADS_MAX; k++) if (s_slot[k].pad) read_pad(&s_slot[k]);
    }
    InterlockedExchange(&s_state, ok ? 1 : -1);
    SetEvent(s_ready);
    if (!ok) return 0;
    for (;;) {
        DWORD now = GetTickCount();
        S.PumpEvents();
        if (!last_scan || now - last_scan >= 250u) { scan(); last_scan = now | 1u; }
        for (k = 0; k < SDL3_PADS_MAX; k++) {
            WORD r[2];
            if (!s_slot[k].pad) continue;
            read_pad(&s_slot[k]);
            EnterCriticalSection(&s_lock);
            r[0] = s_slot[k].rumble[0]; r[1] = s_slot[k].rumble[1];
            LeaveCriticalSection(&s_lock);
            if (r[0] != s_slot[k].sent[0] || r[1] != s_slot[k].sent[1]) {
                /* held until changed; the duration only matters if we stop sending */
                S.RumbleGamepad(s_slot[k].pad, r[0], r[1], (r[0] | r[1]) ? 10000u : 0u);
                s_slot[k].sent[0] = r[0]; s_slot[k].sent[1] = r[1];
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
    if (s_slot[slot].id) { *out = s_slot[slot].st; rc = ERROR_SUCCESS; }
    LeaveCriticalSection(&s_lock);
    return rc;
}

DWORD sdl3_pads_rumble(DWORD slot, WORD low, WORD high)
{
    DWORD rc = ERROR_DEVICE_NOT_CONNECTED;
    if (slot >= SDL3_PADS_MAX || s_state <= 0) return rc;
    EnterCriticalSection(&s_lock);
    if (s_slot[slot].id) { s_slot[slot].rumble[0] = low; s_slot[slot].rumble[1] = high; rc = ERROR_SUCCESS; }
    LeaveCriticalSection(&s_lock);
    return rc;
}

unsigned sdl3_pads_mask(void)
{
    unsigned m = 0;
    int k;
    if (s_state <= 0) return 0;
    EnterCriticalSection(&s_lock);
    for (k = 0; k < SDL3_PADS_MAX; k++) if (s_slot[k].id) m |= 1u << k;
    LeaveCriticalSection(&s_lock);
    return m;
}
#endif
