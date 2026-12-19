/* Linux (DXVK-native): the APU's audio output (the xa2_* contract of apu_xaudio2.h) over SDL3.
 *
 * The same shape as the toolkit's apu_sdl2.c and our apu_xaudio2.c on Windows: the APU frame thread hands
 * over one EP period (256 stereo frames, 48 kHz s16) at a time and paces itself by xa2_queued_samples.
 * SDL3's audio stream is the queue; its device thread pulls from it. Muting (the pause overlays) is the
 * stream's gain. RECOMP_AUDIO_MUTE silences it for unattended runs, as on Windows. */
#include <SDL3/SDL.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define A3_RATE      48000
#define A3_CHANNELS  2
#define A3_BUF_DEFAULT 512
#define A3_BUFS_DEFAULT 4

static SDL_AudioStream *g_stream;
static int g_buf = A3_BUF_DEFAULT, g_bufs = A3_BUFS_DEFAULT;
static int g_init, g_written, g_dry, g_muted_env;
static unsigned g_underruns;
static uint64_t g_queued_total;
static int64_t g_underrun_logged;

static int env_int(const char *n, int def, int lo, int hi)
{
    const char *e = getenv(n);
    int v;
    if (!e || !*e) return def;
    v = atoi(e);
    return v < lo ? lo : v > hi ? hi : v;
}
static int64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

int xa2_init(void)
{
    SDL_AudioSpec spec;
    char frames[16];
    const char *drv;
    if (g_init) return 1;
    g_buf = env_int("RECOMP_AUDIO_BUF_SAMPLES", A3_BUF_DEFAULT, 128, 4096);
    g_bufs = env_int("RECOMP_AUDIO_BUF_COUNT", A3_BUFS_DEFAULT, 2, 8);
    snprintf(frames, sizeof frames, "%d", g_buf);
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, frames);
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    if (!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        fprintf(stderr, "[SDL3] audio init failed: %s\n", SDL_GetError());
        return 0;
    }
    spec.format = SDL_AUDIO_S16; spec.channels = A3_CHANNELS; spec.freq = A3_RATE;
    g_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    if (!g_stream) { fprintf(stderr, "[SDL3] audio device failed: %s\n", SDL_GetError()); return 0; }
    g_muted_env = getenv("RECOMP_AUDIO_MUTE") != NULL;
    if (g_muted_env) SDL_SetAudioStreamGain(g_stream, 0.0f);
    SDL_ResumeAudioStreamDevice(g_stream);
    g_written = 0; g_queued_total = 0; g_dry = 0; g_init = 1;
    drv = SDL_GetCurrentAudioDriver();
    fprintf(stderr, "[SDL3] audio initialized: driver %s (%d Hz stereo 16-bit, %d x %d-sample marks)\n",
            drv ? drv : "?", A3_RATE, g_bufs, g_buf);
    return 1;
}

void xa2_shutdown(void)
{
    if (g_stream) { SDL_DestroyAudioStream(g_stream); g_stream = NULL; }
    if (g_init) fprintf(stderr, "[SDL3] audio shut down (%d periods, %u underruns)\n", g_written, g_underruns);
    g_init = 0;
}

/* PROJECT OVERRIDE (NHL Hitz 2003): silence the output while the game is paused. */
void xa2_set_muted(int muted)
{
    if (g_stream) SDL_SetAudioStreamGain(g_stream, (muted || g_muted_env) ? 0.0f : 1.0f);
}

int xa2_is_active(void) { return g_init; }

int xa2_submit_samples(const int16_t *samples, int num_samples)
{
    if (!g_init || !g_stream || num_samples <= 0) return 0;
    {   /* a mod's intro movie (native/src/hitz_movie.c): its sound instead of the game's while it plays */
        extern const int16_t *hitz_movie_audio(const int16_t *in, int n);
        if (num_samples > 0 && num_samples <= 8192) samples = hitz_movie_audio(samples, num_samples);
    }
    if (!SDL_PutAudioStreamData(g_stream, samples, num_samples * A3_CHANNELS * (int)sizeof(int16_t))) {
        fprintf(stderr, "[SDL3] audio queue failed: %s\n", SDL_GetError());
        return 0;
    }
    g_written++;
    g_queued_total += (uint64_t)num_samples;
    {   /* bring-up: every 5 s, whether the game makes sound and whether it is played */
        static int64_t last; static int peak; static int periods;
        int i, v; int64_t t = now_ms();
        for (i = 0; i < num_samples * A3_CHANNELS; i++) { v = samples[i] < 0 ? -samples[i] : samples[i]; if (v > peak) peak = v; }
        periods++;
        if (!last) last = t;
        if (t - last >= 5000) {
            SDL_AudioDeviceID dev = SDL_GetAudioStreamDevice(g_stream);
            const char *nm = dev ? SDL_GetAudioDeviceName(dev) : NULL;
            fprintf(stderr, "[SDL3] audio: %d periods in %lld ms, peak %d, queued %d bytes, gain %.2f, device %s%s\n",
                    periods, (long long)(t - last), peak, SDL_GetAudioStreamQueued(g_stream), SDL_GetAudioStreamGain(g_stream),
                    nm ? nm : "?", SDL_AudioDevicePaused(dev) ? " (paused)" : "");
            last = t; peak = 0; periods = 0;
        }
    }
    return 1;
}

int xa2_get_buffer_size(void) { return g_buf; }
int xa2_get_buffer_count(void) { return g_bufs; }

/* Samples queued and not yet pulled by the device; an empty queue after audio started is one underrun
 * per dry spell (not one announced by xa2_expect_drain), logged at most once a second. */
int xa2_queued_samples(void)
{
    int bytes;
    if (!g_init || !g_stream) return 0;
    bytes = SDL_GetAudioStreamQueued(g_stream);
    if (bytes < 0) bytes = 0;
    if (bytes == 0 && g_written > 0) {
        if (!g_dry) {
            int64_t n = now_ms();
            g_dry = 1; g_underruns++;
            if (n - g_underrun_logged >= 1000) { g_underrun_logged = n; fprintf(stderr, "[SDL3] underrun x%u\n", g_underruns); }
        }
    } else g_dry = 0;
    return bytes / (A3_CHANNELS * (int)sizeof(int16_t));
}

void xa2_expect_drain(void) { g_dry = 1; }
unsigned xa2_underruns(void) { return g_underruns; }

uint64_t xa2_samples_played(void)
{
    int q;
    if (!g_init || !g_stream) return 0;
    q = SDL_GetAudioStreamQueued(g_stream) / (A3_CHANNELS * (int)sizeof(int16_t));
    return g_queued_total > (uint64_t)q ? g_queued_total - (uint64_t)q : 0;
}
