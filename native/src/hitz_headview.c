/* Head view (debug): look at a player's head and face in the game's own rendering.
 *
 * RECOMP_HEAD_VIEW=1, or =<control file>, turns it on. Wrapped in recomp_manual.c: the model draws 0x1C480
 * (skinned: body, head) and 0x1CD90 (rigid), the helmet's draw 0x1E760, and the game's two ways of setting the
 * view matrix (0x23490, 0x23C50 kind 2). While a head is on screen, every view matrix the game sets is
 * changed: the world turned about the chosen head (around the player's own up and side axes, so the picture
 * is not distorted), then the head brought to the middle of the picture and zoomed. A screen that shows a
 * player (Choose Jerseys, a paused match, a replay) becomes a turntable; a screen without one is left alone.
 * Helmets are left out and the hair shown (the head draw 0x1B94C0 sets the phair material's flag, +4, to 1 =
 * hidden for a player wearing a helmet). RECOMP_NO_HELMETS=1 alone does only that.
 *
 * Keys (the game's window in front, NumLock on): keypad 7 / 9 turn, 1 / 3 tilt, + / - zoom, 5 the next head
 * (left to right), 0 helmets on / off, . back to the game's own view. Control file (read again when it
 * changes), one line:
 *     <yaw deg> <pitch deg> <zoom, 1 = the game's> <right> <up> <helmets off 0|1> <head: 0 nearest the middle,
 *     n = the n-th from the left> [<hair flag: -1 the game's, else the value written>]
 * right / up move the picture from the head in the middle, in the view's own units. The first models drawn
 * are logged as [PARTS]. Known limit (2026-12-14): on Choose Jerseys a turn past about 20 degrees blanks the
 * picture (not found yet); the front view, zoom and head choice work. Turnarounds belong in the Studio. */
#if defined(_WIN32) || defined(HITZ_LINUX)
#include <windows.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <sys/stat.h>

extern ptrdiff_t g_xbox_mem_offset;
#define GM32(a) (*(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + (uint32_t)(a)))
#define GP(a)   ((void *)((uintptr_t)g_xbox_mem_offset + (uint32_t)(a)))
#define GUEST_OK(a) ((a) >= 0x10000u && (a) < 0x4000000u)
#define PROJ 0x359720u                        /* 0x23C50 kind 3 (0x359760 is the view, kind 2; 0x3597A0 kind 1) */
#define HEAD_Z 1.78f                          /* the head's middle, model space (metres, z up) */
#define LIVE 64                               /* a head counts as on screen for this many view matrices */

static int s_on = -1, s_helmets_off, s_view;
static char s_ctl[MAX_PATH];
static float s_yaw, s_pitch, s_zoom = 1, s_right, s_up;
static int s_pick, s_hair = 0, s_hair_log;
static uint32_t s_views;                      /* view matrices set so far */
/* the heads drawn lately, by model: the head's middle in world space and the player's axes (unit rows) */
static struct { uint32_t model, seen; float at[3], axis[3][3]; } s_hm[16];

static void mul(const float *a, const float *b, float *o)
{
    float t[16];
    int r, c, k;
    for (r = 0; r < 4; r++) for (c = 0; c < 4; c++) {
        float s = 0;
        for (k = 0; k < 4; k++) s += a[r * 4 + k] * b[k * 4 + c];
        t[r * 4 + c] = s;
    }
    memcpy(o, t, sizeof t);
}
static void ident(float *m) { memset(m, 0, 64); m[0] = m[5] = m[10] = m[15] = 1; }
static void point(const float *p, const float *m, float *o)       /* (p, 1) . m, row vectors */
{
    int k;
    for (k = 0; k < 3; k++) o[k] = p[0] * m[k] + p[1] * m[4 + k] + p[2] * m[8 + k] + m[12 + k];
}

static void init(void)
{
    const char *e = getenv("RECOMP_HEAD_VIEW"), *h = getenv("RECOMP_NO_HELMETS");
    s_helmets_off = h && h[0] == '1';
    s_view = e && e[0] && strcmp(e, "0");
    if (s_view) {
        s_helmets_off = 1;
        if (strcmp(e, "1")) strncpy(s_ctl, e, sizeof s_ctl - 1);
        fprintf(stderr, "[HEADVIEW] on%s%s\n", s_ctl[0] ? ", control file " : "", s_ctl);
    }
    s_on = s_view || s_helmets_off;
}

static void poll(void)
{
    static uint32_t last, calls;
    static time_t mtime;
    uint32_t now;
    if (!s_view) return;
#ifdef _WIN32
    now = GetTickCount();
    if (now - last < 16) return;
#else
    now = ++calls;
    if (now - last < 64) return;
#endif
    last = now;
    (void)calls;
    if (s_ctl[0]) {
        struct stat st;
        if (!stat(s_ctl, &st) && st.st_mtime != mtime) {
            FILE *f = fopen(s_ctl, "r");
            if (f) {
                float v[8];
                int n = fscanf(f, "%f %f %f %f %f %f %f %f", v, v + 1, v + 2, v + 3, v + 4, v + 5, v + 6, v + 7);
                fclose(f);
                if (n >= 5) {
                    mtime = st.st_mtime;
                    s_yaw = v[0]; s_pitch = v[1]; s_zoom = v[2] > 0 ? v[2] : 1; s_right = v[3]; s_up = v[4];
                    if (n >= 6) s_helmets_off = v[5] != 0;
                    if (n >= 7) s_pick = (int)v[6];
                    if (n >= 8) { s_hair = (int)v[7]; s_hair_log = 0; }
                    fprintf(stderr, "[HEADVIEW] yaw %.1f pitch %.1f zoom %.2f right %.2f up %.2f helmets %s head %d\n", s_yaw,
                            s_pitch, s_zoom, s_right, s_up, s_helmets_off ? "off" : "on", s_pick);
                }
            }
        }
    }
#ifdef _WIN32
    {
        static int k5, k0;
        DWORD pid = 0;
        HWND fg = GetForegroundWindow();
        if (!fg) return;
        GetWindowThreadProcessId(fg, &pid);
        if (pid != GetCurrentProcessId()) return;
        if (GetAsyncKeyState(VK_NUMPAD7) & 0x8000) s_yaw -= 2.0f;
        if (GetAsyncKeyState(VK_NUMPAD9) & 0x8000) s_yaw += 2.0f;
        if (GetAsyncKeyState(VK_NUMPAD1) & 0x8000) s_pitch -= 1.5f;
        if (GetAsyncKeyState(VK_NUMPAD3) & 0x8000) s_pitch += 1.5f;
        if (GetAsyncKeyState(VK_ADD) & 0x8000) s_zoom *= 1.03f;
        if (GetAsyncKeyState(VK_SUBTRACT) & 0x8000) s_zoom /= 1.03f;
        if (GetAsyncKeyState(VK_DECIMAL) & 0x8000) { s_yaw = s_pitch = s_right = s_up = 0; s_zoom = 1; }
        if (GetAsyncKeyState(VK_NUMPAD5) & 0x8000) { if (!k5) s_pick++; k5 = 1; } else k5 = 0;
        if (GetAsyncKeyState(VK_NUMPAD0) & 0x8000) { if (!k0) s_helmets_off = !s_helmets_off; k0 = 1; } else k0 = 0;
    }
#endif
}

int hitz_headview_helmets_off(void) { if (s_on < 0) init(); poll(); return s_on && s_helmets_off; }

/* The game sets a view matrix (m: the matrix it is about to copy; changed in place, the game's kept in saved).
 * Returns 1 when m was changed: give it back with hitz_headview_view_end after the game's function. */
int hitz_headview_view(float *m, float *saved)
{
    float ow[16], z[16], a[16], rl[16], tmp[16], p[3], vx[16];
    float cy, sy, cx, sx;
    const float *pr = (const float *)GP(PROJ);
    int live[16], nl = 0, i, k, j, best = -1, persp;

    if (s_on < 0) init();
    if (!s_view) return 0;
    poll();
    s_views++;
    for (i = 0; i < 16; i++) if (s_hm[i].model && s_views - s_hm[i].seen < LIVE) live[nl++] = i;
    if (!nl) return 0;                                     /* no head on screen: the game's own view */
    if (!s_yaw && !s_pitch && s_zoom == 1 && !s_right && !s_up) return 0;
    for (i = 0; i < nl; i++) { point(s_hm[live[i]].at, m, p); vx[i] = p[0]; }    /* across the picture */
    for (i = 1; i < nl; i++) for (k = i; k > 0 && vx[k] < vx[k - 1]; k--) {   /* left to right */
        float t = vx[k]; vx[k] = vx[k - 1]; vx[k - 1] = t;
        j = live[k]; live[k] = live[k - 1]; live[k - 1] = j;
    }
    if (s_pick > 0) best = live[(s_pick - 1) % nl];
    else {
        float bd = 1e30f;
        for (i = 0; i < nl; i++) if (vx[i] * vx[i] < bd) { bd = vx[i] * vx[i]; best = live[i]; }
    }

    /* the world turned about the head: T(-at) . B^T . Rz(yaw) . Rx(pitch) . B . T(at), B the player's axes */
    cy = cosf(s_yaw * 0.0174533f); sy = sinf(s_yaw * 0.0174533f); cx = cosf(s_pitch * 0.0174533f); sx = sinf(s_pitch * 0.0174533f);
    ident(a);
    for (i = 0; i < 3; i++) for (k = 0; k < 3; k++) a[i * 4 + k] = s_hm[best].axis[k][i];       /* B^T */
    ident(rl); rl[0] = cy; rl[1] = sy; rl[4] = -sy; rl[5] = cy;                             /* about the player's up (z) */
    ident(tmp); tmp[5] = cx; tmp[6] = sx; tmp[9] = -sx; tmp[10] = cx;                       /* about his side (x) */
    mul(rl, tmp, rl);
    mul(a, rl, a);
    ident(tmp);
    for (i = 0; i < 3; i++) for (k = 0; k < 3; k++) tmp[i * 4 + k] = s_hm[best].axis[i][k];    /* B */
    mul(a, tmp, a);
    ident(ow); ow[12] = -s_hm[best].at[0]; ow[13] = -s_hm[best].at[1]; ow[14] = -s_hm[best].at[2];
    mul(ow, a, ow);
    ident(tmp); tmp[12] = s_hm[best].at[0]; tmp[13] = s_hm[best].at[1]; tmp[14] = s_hm[best].at[2];
    mul(ow, tmp, ow);

    /* then, in view space, the head to the middle of the picture (the point the projection puts at 0, 0) and zoomed:
     * an orthographic projection scales x and y, a perspective one moves the camera closer */
    point(s_hm[best].at, m, p);
    persp = fabsf(pr[15]) < 1e-4f && fabsf(pr[11]) > 0.5f;
    ident(z); z[12] = -p[0]; z[13] = -p[1]; z[14] = -p[2];
    ident(tmp);
    if (!persp) tmp[0] = tmp[5] = s_zoom;
    mul(z, tmp, z);
    ident(tmp);
    tmp[12] = (persp || fabsf(pr[0]) < 1e-9f ? 0.0f : -pr[12] / pr[0]) + s_right;
    tmp[13] = (persp || fabsf(pr[5]) < 1e-9f ? 0.0f : -pr[13] / pr[5]) + s_up;
    tmp[14] = persp ? p[2] / s_zoom : p[2];
    mul(z, tmp, z);

    memcpy(saved, m, 64);
    mul(ow, m, tmp);
    mul(tmp, z, m);
    return 1;
}
void hitz_headview_view_end(float *m, const float *saved) { memcpy(m, saved, 64); }

/* Before a model draw. Returns 1 when the model is not to be drawn (the helmet's parts, helmets off). */
int hitz_headview_begin(uint32_t self, const char *which, uint32_t ret)
{
    static int logged;
    static uint32_t seen[160];
    uint32_t n, mats, i, k;
    int helmet = ret >= 0x1B68E0u && ret < 0x1B6BBEu, head = 0, known;
    if (s_on < 0) init();
    if (!s_on) return 0;
    if (!GUEST_OK(self)) {
        static uint32_t odd[16];
        static int nodd;
        for (k = 0; k < (uint32_t)nodd && odd[k] != ret; k++) ;
        if (k == (uint32_t)nodd && nodd < 16) { odd[nodd++] = ret; fprintf(stderr, "[PARTS] %s model %08X from %08X: outside the checked range\n", which, self, ret); }
        return helmet && s_helmets_off;
    }
    poll();
    n = GM32(self + 0x20u); mats = GM32(self + 0x24u);
    known = n && n <= 32 && GUEST_OK(mats);
    for (i = 0; known && i < n; i++)
        if (!strcmp((const char *)GP(mats + i * 0x40u + 0xCu), "pteeth")) head = 1;
    if (head && s_helmets_off)                               /* the hair: 1 = hidden (a player with a helmet) */
        for (i = 0; i < n; i++)
            if (!strcmp((const char *)GP(mats + i * 0x40u + 0xCu), "phair")) {
                volatile uint32_t *fl = (volatile uint32_t *)GP(mats + i * 0x40u + 4u);
                if (s_hair_log < 4) { s_hair_log++; fprintf(stderr, "[HEADVIEW] head %08X phair flag %u%s\n", self, *fl, s_hair >= 0 ? " (replaced)" : ""); }
                if (s_hair >= 0) *fl = (uint32_t)s_hair;
            }
    if (head && n <= 6) {                                    /* a head: its middle and axes in world space */
        uint32_t wp = GM32(self + 0x40u);
        if (GUEST_OK(wp)) {
            const float *w = (const float *)GP(wp);
            float mid[3] = { 0, 0, HEAD_Z };
            int slot = -1, old = 0;
            for (k = 0; k < 16 && slot < 0; k++) if (s_hm[k].model == self) slot = (int)k;
            for (k = 0; k < 16 && slot < 0; k++) if (!s_hm[k].model) slot = (int)k;
            if (slot < 0) { for (k = 1; k < 16; k++) if (s_hm[k].seen < s_hm[old].seen) old = (int)k; slot = old; }
            point(mid, w, s_hm[slot].at);
            for (i = 0; i < 3; i++) {
                float l = sqrtf(w[i * 4] * w[i * 4] + w[i * 4 + 1] * w[i * 4 + 1] + w[i * 4 + 2] * w[i * 4 + 2]);
                for (k = 0; k < 3; k++) s_hm[slot].axis[i][k] = l > 1e-9f ? w[i * 4 + k] / l : (i == k);
            }
            s_hm[slot].model = self; s_hm[slot].seen = s_views;
        }
    }
    for (k = 0; k < (uint32_t)logged && seen[k] != (self ^ ret); k++) ;
    if (k == (uint32_t)logged && logged < 160) {
        seen[logged++] = self ^ ret;
        fprintf(stderr, "[PARTS] %s model %08X from %08X%s:", which, self, ret, helmet ? " (helmet)" : "");
        if (known) for (i = 0; i < n; i++) fprintf(stderr, " %.20s", (const char *)GP(mats + i * 0x40u + 0xCu));
        else for (i = 0; i < 10; i++) fprintf(stderr, " %08X", GM32(self + i * 4u));
        fprintf(stderr, "\n");
    }
    return helmet && s_helmets_off;
}
#endif
