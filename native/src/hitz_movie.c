/* A mod's own intro movie (mod.ini-free: the file movies\intro.mpg in the mod's folder; the Studio makes it).
 *
 * The game's intro movie (Movies\FMV.avi, Midway's MV30 codec, 640 x 480, 79 s) is the guest's: it plays it
 * on the Z_FMV.fng screen and goes on to the title when it ends or a button is pressed. A mod's movie is any
 * length and shape, so the guest's movie keeps running underneath as the screen's clock, hidden:
 *   - the renderer covers the frame with the mod's movie (whole, black bars where the shapes differ);
 *   - its sound replaces the game's mix (xa2_submit_samples, both platforms), and drives its pictures' clock;
 *   - when it ends, the game's movie is skipped the way a player skips it (A, pulsed: hitz_pads.c);
 *   - longer than the game's movie, the guest is given its longest one instead (Mocap.avi, 6 min:
 *     kernel_path.c), so the title never comes up under it;
 *   - a button press skips both: the guest leaves the screen and the movie stops.
 * The movie is MPEG-1 video with MP2 sound (pl_mpeg, third_party/), decoded on a worker thread a few frames
 * ahead into RGBA; the renderer only uploads (backend_d3d11.c movie_frame). Switched off with the mod's
 * INTRO MOVIE part (MODS..., HITZ_PART_MOVIE).
 *
 * SKIP INTRO MOVIE (Rinkmastered Options, [startup] skip_intro_movie): no intro movie at all, the mod's or the
 * game's. On the intro screen the frame is held black and silent while the game's movie is skipped the same way
 * (A, pulsed), so the title comes up within a fraction of a second. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "hitz_mods.h"

#define PL_MPEG_IMPLEMENTATION
#ifdef _MSC_VER
#pragma warning(push, 0)
#endif
#include "../third_party/pl_mpeg.h"
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#define MV_RATE 48000          /* the game's mix: 48 kHz stereo 16-bit */
#define MV_GAME_SECONDS 74.0   /* past this the guest needs a longer movie underneath (FMV.avi is 79 s) */
#define MV_Q 3                 /* decoded frames kept ahead */

static wchar_t s_path[MAX_PATH];
static int s_ready;            /* a movie to play this run */
static double s_dur;
static volatile LONG s_lock;   /* the audio decoder: the audio thread vs. start / stop */
static volatile LONG s_active; /* on the intro screen, the movie playing or played */
static volatile LONG s_done;   /* played to the end: the game's movie is to be skipped */
static volatile LONG s_on_screen, s_played;
static volatile LONG s_worker; /* the video worker runs */
static int s_skip_all;         /* SKIP INTRO MOVIE: set before hitz_movie_init (kernel_path.c) */
static volatile LONG s_vend, s_aend;
static volatile LONG s_asamp;  /* samples of the movie's sound handed to the mix (its clock) */
static plm_t *s_pa, *s_pv;
static int s_has_audio, s_arate;
static DWORD s_t0;
static struct { double t; int w, h, cap; uint8_t *rgba; volatile LONG full; } s_q[MV_Q];
static int s_wi, s_ri;

static double clock_now(void);
static void lk(void) { while (InterlockedCompareExchange(&s_lock, 1, 0)) Sleep(0); }
static void ulk(void) { InterlockedExchange(&s_lock, 0); }

static plm_t *open_plm(void)
{
    FILE *f = _wfopen(s_path, L"rb");
    plm_t *p;
    if (!f) return NULL;
    p = plm_create_with_file(f, 1);
    if (p && !plm_probe(p, 5000 * 1024)) { plm_destroy(p); p = NULL; }
    return p;
}

void hitz_movie_set_skip(int on) { s_skip_all = on ? 1 : 0; }

void hitz_movie_init(const wchar_t *mod_dir, unsigned off)
{
    plm_t *p;
    DWORD fa;
    s_ready = 0;
    if (!mod_dir || (off & HITZ_PART_MOVIE) || s_skip_all) return;
    /* swprintf_s, not swprintf: on Linux (-fshort-wchar) only the _s form goes through hitz_linux.c; glibc's
       swprintf reads the format and writes the path as 4-byte characters (RC1: a garbled path, past the buffer) */
    swprintf_s(s_path, MAX_PATH, L"%s\\movies\\intro.mpg", mod_dir);
    fa = GetFileAttributesW(s_path);
    if (fa == INVALID_FILE_ATTRIBUTES || (fa & FILE_ATTRIBUTE_DIRECTORY)) return;
    if (!(p = open_plm())) { fprintf(stderr, "[MOVIE] %ls: not an MPEG-1 movie, the game's intro plays\n", s_path); return; }
    s_dur = plm_get_duration(p);
    fprintf(stderr, "[MOVIE] the mod's intro movie: %dx%d, %.2f fps, %.1f s, sound %s (%d Hz)%s\n",
            plm_get_width(p), plm_get_height(p), plm_get_framerate(p), s_dur,
            plm_get_num_audio_streams(p) ? "yes" : "no", plm_get_samplerate(p),
            s_dur > MV_GAME_SECONDS ? "; longer than the game's: Mocap.avi plays under it" : "");
    plm_destroy(p);
    s_ready = 1;
}

/* kernel_path.c: the guest's intro movie file is swapped for its longest one under a long mod movie */
int hitz_movie_long(void) { return s_ready && s_dur > MV_GAME_SECONDS; }

static DWORD WINAPI worker(LPVOID u)
{
    (void)u;
    while (s_active) {
        plm_frame_t *fr;
        int i = s_wi;
        size_t need;
        if (s_q[i].full) { Sleep(2); continue; }
        if (!(fr = plm_decode_video(s_pv))) { InterlockedExchange(&s_vend, 1); break; }
        need = (size_t)fr->width * fr->height * 4u;
        if ((size_t)s_q[i].cap < need) {      /* kept for the run: the renderer may still read the last one */
            uint8_t *b = (uint8_t *)malloc(need);
            if (!b) { InterlockedExchange(&s_vend, 1); break; }
            memset(b, 0xFF, need);            /* opaque: the conversion leaves alpha alone */
            free(s_q[i].rgba);                /* never shown: only slots the renderer released are refilled */
            s_q[i].rgba = b; s_q[i].cap = (int)need;
        }
        plm_frame_to_rgba(fr, s_q[i].rgba, (int)fr->width * 4);
        s_q[i].t = fr->time; s_q[i].w = (int)fr->width; s_q[i].h = (int)fr->height;
        InterlockedExchange(&s_q[i].full, 1);
        s_wi = (i + 1) % MV_Q;
    }
    InterlockedExchange(&s_worker, 0);
    return 0;
}

static void stop(const char *why)
{
    if (!s_active) return;
    InterlockedExchange(&s_active, 0);
    while (s_worker) Sleep(1);
    lk();
    if (s_pa) { plm_destroy(s_pa); s_pa = NULL; }
    ulk();
    if (s_pv) { plm_destroy(s_pv); s_pv = NULL; }
    fprintf(stderr, "[MOVIE] stopped (%s) at %.1f s\n", why, clock_now());
}

/* recomp_manual.c fe_trace: every package the game loads, by file name */
void hitz_movie_screen(const char *name)
{
    int fmv = !_stricmp(name, "Z_FMV.fng");
    if (!fmv) { InterlockedExchange(&s_on_screen, 0); stop("the game left the intro screen"); return; }
    if (s_skip_all) {   /* nothing to play: black and silent until the game takes the skip */
        if (s_active) return;
        s_wi = s_ri = 0;
        { int i; for (i = 0; i < MV_Q; i++) s_q[i].full = 0; }
        s_has_audio = 0; s_vend = s_aend = 1; s_asamp = 0; s_t0 = GetTickCount();
        InterlockedExchange(&s_done, 1);
        InterlockedExchange(&s_on_screen, 1);
        InterlockedExchange(&s_active, 1);
        fprintf(stderr, "[MOVIE] intro movie skipped (SKIP INTRO MOVIE)\n");
        return;
    }
    if (!s_ready || s_played) return;
    InterlockedExchange(&s_played, 1);
    s_pv = open_plm(); s_pa = open_plm();
    if (!s_pv || !s_pa) { if (s_pv) plm_destroy(s_pv); if (s_pa) plm_destroy(s_pa); s_pv = s_pa = NULL; return; }
    plm_set_audio_enabled(s_pv, 0);
    plm_set_video_enabled(s_pa, 0);
    s_has_audio = plm_get_num_audio_streams(s_pa) > 0;
    s_arate = plm_get_samplerate(s_pa);
    if (s_arate <= 0) s_has_audio = 0;
    s_wi = s_ri = 0;
    { int i; for (i = 0; i < MV_Q; i++) s_q[i].full = 0; }
    s_vend = 0; s_aend = !s_has_audio; s_done = 0; s_asamp = 0; s_t0 = GetTickCount();
    InterlockedExchange(&s_on_screen, 1);
    InterlockedExchange(&s_active, 1);
    InterlockedExchange(&s_worker, 1);
    { HANDLE h = CreateThread(NULL, 0, worker, NULL, 0, NULL); if (h) CloseHandle(h); else { s_worker = 0; s_vend = 1; } }
    fprintf(stderr, "[MOVIE] playing the mod's intro movie\n");
}

int hitz_movie_active(void) { return s_active != 0; }

/* the movie's clock: its sound as the mix takes it; the wall clock without sound, or when the mix has
   not taken any of it a second in (no audio device) */
static double clock_now(void)
{
    if (s_has_audio && !s_asamp && GetTickCount() - s_t0 > 1000u) {
        s_has_audio = 0;
        fprintf(stderr, "[MOVIE] the mix takes no sound: the movie follows the clock\n");
    }
    return s_has_audio ? (double)s_asamp / MV_RATE : (GetTickCount() - s_t0) / 1000.0;
}

/* the frame to show now, or NULL to keep the last one (the renderer uploads it, then releases the slot).
 * *ended: nothing more to show: the renderer keeps the screen black until the game moves on */
const uint8_t *hitz_movie_frame(int *w, int *h, int *slot, int *ended)
{
    double t = clock_now() + 0.004;
    int pick = -1;
    *ended = 0;
    if (!s_active) return NULL;
    while (s_q[s_ri].full && s_q[s_ri].t <= t) {
        if (pick >= 0) InterlockedExchange(&s_q[pick].full, 0);
        pick = s_ri;
        s_ri = (s_ri + 1) % MV_Q;
    }
    if (s_vend && !s_q[s_ri].full && pick < 0 && s_aend) {
        if (!s_done) { InterlockedExchange(&s_done, 1); fprintf(stderr, "[MOVIE] ended at %.1f s: the game's movie is skipped\n", clock_now()); }
        *ended = 1;
    }
    if (pick < 0) return NULL;
    *w = s_q[pick].w; *h = s_q[pick].h; *slot = pick;
    return s_q[pick].rgba;
}
void hitz_movie_release(int slot) { if (slot >= 0 && slot < MV_Q) InterlockedExchange(&s_q[slot].full, 0); }

/* hitz_pads.c: A held 120 ms of every 400 once the movie has ended, until the game leaves the screen */
int hitz_movie_skip_press(void)
{
    return s_done && s_on_screen && (GetTickCount() - s_t0) % 400u < 120u;
}

/* the mix (48 kHz stereo 16-bit, n samples): while the movie plays, its sound instead of the game's */
const int16_t *hitz_movie_audio(const int16_t *in, int n)
{
    static int16_t out[8192 * 2];
    static float fifo[4096 * 2];
    static int fn, fpos_i;
    static double frac;
    int i;
    if (!s_active || n <= 0) return in;
    if (n > 8192) n = 8192;
    memset(out, 0, (size_t)n * 4u);
    if (s_has_audio) {
        double step = (double)s_arate / MV_RATE;
        lk();
        if (s_pa) {
            for (i = 0; i < n; i++) {
                float l, r;
                while (fpos_i + 1 >= fn && !s_aend) {   /* refill: keep the last sample for the interpolation */
                    plm_samples_t *sm = plm_decode_audio(s_pa);
                    int keep = fn - fpos_i, k;
                    if (!sm) { s_aend = 1; break; }
                    if (keep < 0) keep = 0;
                    for (k = 0; k < keep * 2; k++) fifo[k] = fifo[fpos_i * 2 + k];
                    fn = keep; fpos_i = 0;
                    for (k = 0; k < (int)sm->count && fn < 4096; k++, fn++) {
                        fifo[fn * 2] = sm->interleaved[k * 2]; fifo[fn * 2 + 1] = sm->interleaved[k * 2 + 1];
                    }
                }
                if (fpos_i + 1 >= fn) break;
                l = fifo[fpos_i * 2] + (fifo[fpos_i * 2 + 2] - fifo[fpos_i * 2]) * (float)frac;
                r = fifo[fpos_i * 2 + 1] + (fifo[fpos_i * 2 + 3] - fifo[fpos_i * 2 + 1]) * (float)frac;
                l = l > 1.0f ? 1.0f : l < -1.0f ? -1.0f : l;
                r = r > 1.0f ? 1.0f : r < -1.0f ? -1.0f : r;
                out[i * 2] = (int16_t)lrintf(l * 32767.0f); out[i * 2 + 1] = (int16_t)lrintf(r * 32767.0f);
                frac += step;
                while (frac >= 1.0) { frac -= 1.0; fpos_i++; }
            }
        }
        ulk();
    }
    InterlockedExchangeAdd(&s_asamp, n);
    return out;
}
