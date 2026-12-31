/* Clips for trailers and highlights: the encoder.
 *
 * While armed, every presented frame (NV12, from backend_d3d11.c) goes to a worker thread that encodes it to
 * H.264 with Media Foundation (the graphics chip's encoder where there is one). The encoded frames of the last
 * ~23 s, or since a recording's start, are kept in memory (about 5 MB a second at 1080p); the sound handed to
 * the speakers is kept as plain samples with its time. Saving writes the frames that cover the wanted time as
 * they are, not encoded again, with the sound as AAC, on a thread of its own:
 *
 *     <data>\NHLHitz2003\clips\<YYYYMMDD-HHMMSS>_<kind>[_<label>].mp4   and the same name .json
 *
 * The .json (what the Trailer Studio reads) is written first and the finished .mp4 moved into place, so a
 * file that is there is complete. A "direct" file (the Original / Enhanced pair) is one encoder run with
 * its own clock and no sound.
 *
 * Media Foundation is loaded when first armed: Windows N editions lack it and must still start the game.
 * Windows only; elsewhere arming answers 0. */
#include "hitz_clips.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef HITZ_LINUX
int64_t hitz_clips_now(void) { return 0; }
int  hitz_clips_arm(int on) { (void)on; return 0; }
int  hitz_clips_armed(void) { return 0; }
uint8_t *hitz_clips_buf(int w, int h) { (void)w; (void)h; return NULL; }
void hitz_clips_drop(uint8_t *b) { (void)b; }
void hitz_clips_push(uint8_t *b, int w, int h, int64_t t) { (void)b; (void)w; (void)h; (void)t; }
void hitz_clips_missed(void) {}
void hitz_clips_cut(void) {}
void hitz_clips_keep(int64_t f) { (void)f; }
void hitz_clips_save(int64_t a, int64_t b, const HitzClipInfo *i) { (void)a; (void)b; (void)i; }
void hitz_clips_direct_begin(int w, int h, const HitzClipInfo *i) { (void)w; (void)h; (void)i; }
void hitz_clips_direct_push(uint8_t *b, int w, int h, int64_t t) { (void)b; (void)w; (void)h; (void)t; }
void hitz_clips_direct_end(int ok) { (void)ok; }
int  hitz_clips_note(char *o, int n) { (void)o; (void)n; return 0; }
void hitz_clips_stamp(char *o, int n) { if (n) o[0] = 0; }
void hitz_clips_audio(const int16_t *s, int n) { (void)s; (void)n; }
#else

#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <objbase.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>
#include <mfreadwrite.h>
#include <icodecapi.h>
#include <mferror.h>
/* codecapi.h's, spelled out: its C form is not the same in the two compilers' headers */
DEFINE_GUID(K_ICODECAPI, 0x901db4c7, 0x31ce, 0x41a2, 0x85, 0xdc, 0x8f, 0xa0, 0xbf, 0x41, 0xb8, 0xda);  /* IID_ICodecAPI: not in MSVC's libraries here */
DEFINE_GUID(K_GOP_SIZE,  0x95f31b26, 0x95a4, 0x41aa, 0x93, 0x03, 0x24, 0x6a, 0x7f, 0xc6, 0xee, 0xf1);   /* AVEncMPVGOPSize */
DEFINE_GUID(K_B_FRAMES,  0x8d390aac, 0xdc5c, 0x4200, 0xb5, 0x7f, 0x81, 0x4d, 0x04, 0xba, 0xba, 0xb2);   /* AVEncMPVDefaultBPictureCount */
DEFINE_GUID(K_RATE_MODE, 0x1c0608e9, 0x370c, 0x4710, 0x8a, 0x58, 0xcb, 0x61, 0x81, 0xc4, 0x24, 0x23);   /* AVEncCommonRateControlMode */
DEFINE_GUID(K_LOW_LATENCY, 0x9c27891a, 0xed7a, 0x40e1, 0x88, 0xe8, 0xb2, 0x27, 0x27, 0xa0, 0x24, 0xee); /* AVLowLatencyMode */
DEFINE_GUID(K_FORCE_KEY, 0x398c1b98, 0x8353, 0x475a, 0x9e, 0xf2, 0x8f, 0x26, 0x5d, 0x26, 0x03, 0x45);   /* AVEncVideoForceKeyFrame */
DEFINE_GUID(K_MEAN_RATE, 0xf7222374, 0x2144, 0x4815, 0xb5, 0x50, 0xa3, 0x7f, 0x8e, 0x12, 0xee, 0x52);   /* AVEncCommonMeanBitRate */

#define SEC        10000000ll
#define RING_KEEP  (23 * SEC)       /* the longest clip (20 s), from the key frame before it */
#define NBUF       24
#define NCMD       64
#define PCM_RATE   48000
#define PCM_SECS   200
#define PCM_N      ((int64_t)PCM_RATE * PCM_SECS)

#include "hitz_home.h"               /* hitz_base_a: the data folder */

/* ---- Media Foundation, loaded at run time ---- */
static HRESULT (WINAPI *p_MFStartup)(ULONG, DWORD);
static HRESULT (WINAPI *p_MFCreateMediaType)(IMFMediaType **);
static HRESULT (WINAPI *p_MFCreateSample)(IMFSample **);
static HRESULT (WINAPI *p_MFCreateMemoryBuffer)(DWORD, IMFMediaBuffer **);
static HRESULT (WINAPI *p_MFCreateAttributes)(IMFAttributes **, UINT32);
static HRESULT (WINAPI *p_MFCreateSinkWriterFromURL)(LPCWSTR, IMFByteStream *, IMFAttributes *, IMFSinkWriter **);
static HRESULT (WINAPI *p_MFTEnumEx)(GUID, UINT32, const MFT_REGISTER_TYPE_INFO *, const MFT_REGISTER_TYPE_INFO *, IMFActivate ***, UINT32 *);
static HRESULT (WINAPI *p_CoInitializeEx)(LPVOID, DWORD);
static void (WINAPI *p_CoTaskMemFree)(LPVOID);

static int mf_load(void)
{
    static int st;
    HMODULE a, b, o;
    if (st) return st > 0;
    st = -1;
    a = LoadLibraryA("mfplat.dll"); b = LoadLibraryA("mfreadwrite.dll"); o = LoadLibraryA("ole32.dll");
    if (!a || !b || !o) return 0;
#define GET(m, f) if (!(*(FARPROC *)&p_##f = GetProcAddress(m, #f))) return 0
    GET(a, MFStartup); GET(a, MFCreateMediaType); GET(a, MFCreateSample); GET(a, MFCreateMemoryBuffer);
    GET(a, MFCreateAttributes); GET(a, MFTEnumEx);
    GET(b, MFCreateSinkWriterFromURL);
    GET(o, CoInitializeEx); GET(o, CoTaskMemFree);
#undef GET
    if (FAILED(p_MFStartup(MF_VERSION, MFSTARTUP_LITE))) return 0;
    st = 1;
    return 1;
}

int64_t hitz_clips_now(void)
{
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (int64_t)(c.QuadPart / f.QuadPart) * SEC + (int64_t)(c.QuadPart % f.QuadPart) * SEC / f.QuadPart;
}

void hitz_clips_stamp(char *out, int n)
{
    SYSTEMTIME t;
    GetLocalTime(&t);
    snprintf(out, (size_t)n, "%04u%02u%02u-%02u%02u%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
}

/* ---- state ---- */
enum { C_FRAME = 1, C_CUT, C_UNKEEP, C_SAVE, C_DBEGIN, C_DFRAME, C_DEND, C_OFF };
typedef struct {
    int op, buf, w, h, ok;
    int64_t a, b;
    HitzClipInfo info;
} Cmd;

static CRITICAL_SECTION s_cs;       /* queue, buffers, segments, sound, notes */
static HANDLE s_ev;
static int s_init, s_armed;
static struct { uint8_t *p; size_t cap; int used; } s_buf[NBUF];
static Cmd s_q[NCMD];
static int s_qh, s_qn;
static volatile int64_t s_keep;
static volatile LONG s_missed, s_seq;
static char s_dir[MAX_PATH - 80];
static char s_note[4][96];
static int s_note_n;
static int16_t *s_pcm;              /* ring of PCM_N stereo samples */
static int64_t s_pcm_t0, s_pcm_n;   /* the time of sample 0, samples so far */

static void note(const char *fmt, const char *a, double b)
{
    char t[96];
    snprintf(t, sizeof t, fmt, a, b);
    EnterCriticalSection(&s_cs);
    if (s_note_n < 4) strcpy(s_note[s_note_n++], t);
    LeaveCriticalSection(&s_cs);
}

int hitz_clips_note(char *out, int n)
{
    int k = 0;
    if (!s_init) return 0;
    EnterCriticalSection(&s_cs);
    if (s_note_n) {
        snprintf(out, (size_t)n, "%s", s_note[0]);
        memmove(s_note[0], s_note[1], sizeof s_note[0] * 3);
        s_note_n--; k = 1;
    }
    LeaveCriticalSection(&s_cs);
    return k;
}

/* ---- the encoder: one Media Foundation transform, open as long as the picture's size stays ----
 * The graphics chip's encoders are asynchronous (they say when they want a frame and when they have one),
 * Windows' own is not; both are fed and emptied here. B frames are off, so frames come out in the order of
 * their times. (Restarting the encoder every few seconds, as the first version did, crashed Intel's driver.) */
typedef struct {                    /* the kind of stream the packets belong to: one per encoder opened */
    LONG refs;
    int w, h, nhead;
    uint8_t head[512];              /* SPS + PPS, as they come in the first key frame */
} Fmt;

typedef struct {                    /* one encoded frame */
    LONG refs;
    int key;
    uint32_t n;
    int64_t t;
    Fmt *f;
    uint8_t d[1];
} Pkt;

typedef struct { Pkt **p; int n, cap; } List;

typedef struct {
    IMFTransform *x;
    IMFMediaEventGenerator *ev;     /* asynchronous only */
    ICodecAPI *api;
    Fmt *f;
    int w, h, need, in, out, drained, own;
    int64_t t0, last;
    DWORD outflags, outsize;
    List *to;
} Enc;

static void fmt_drop(Fmt *f) { if (f && !InterlockedDecrement(&f->refs)) free(f); }
static void pkt_drop(Pkt *p) { if (p && !InterlockedDecrement(&p->refs)) { fmt_drop(p->f); free(p); } }
static void list_clear(List *l) { int i; for (i = 0; i < l->n; i++) pkt_drop(l->p[i]); free(l->p); memset(l, 0, sizeof *l); }
static int list_add(List *l, Pkt *p)
{
    if (l->n == l->cap) {
        int c = l->cap ? l->cap * 2 : 2048;
        Pkt **q = (Pkt **)realloc(l->p, sizeof *q * (size_t)c);
        if (!q) return 0;
        l->p = q; l->cap = c;
    }
    l->p[l->n++] = p;
    return 1;
}

static void set_size(IMFMediaType *t, const GUID *k, uint32_t a, uint32_t b)
{
    IMFMediaType_SetUINT64(t, k, (uint64_t)a << 32 | b);
}

static IMFMediaType *video_type(const GUID *sub, int w, int h)
{
    IMFMediaType *t = NULL;
    if (FAILED(p_MFCreateMediaType(&t))) return NULL;
    IMFMediaType_SetGUID(t, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
    IMFMediaType_SetGUID(t, &MF_MT_SUBTYPE, sub);
    IMFMediaType_SetUINT32(t, &MF_MT_INTERLACE_MODE, 2);                 /* progressive */
    set_size(t, &MF_MT_FRAME_SIZE, (uint32_t)w, (uint32_t)h);
    set_size(t, &MF_MT_FRAME_RATE, 60, 1);
    set_size(t, &MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    IMFMediaType_SetUINT32(t, &MF_MT_YUV_MATRIX, 1);                     /* BT.709, 16-235 */
    IMFMediaType_SetUINT32(t, &MF_MT_VIDEO_PRIMARIES, 2);
    IMFMediaType_SetUINT32(t, &MF_MT_TRANSFER_FUNCTION, 5);
    IMFMediaType_SetUINT32(t, &MF_MT_VIDEO_NOMINAL_RANGE, 2);
    return t;
}

static uint32_t bit_rate(int w, int h)                                   /* 40 Mbit/s at 1080p */
{
    double r = (double)w * h * 60.0 * 0.32;
    return r < 12e6 ? 12000000u : r > 100e6 ? 100000000u : (uint32_t)r;
}

static void codec_set(Enc *e, const GUID *k, uint32_t v, int boolean)
{
    VARIANT x;
    if (!e->api) return;
    memset(&x, 0, sizeof x);
    if (boolean) { x.vt = VT_BOOL; x.boolVal = v ? VARIANT_TRUE : VARIANT_FALSE; }
    else { x.vt = VT_UI4; x.ulVal = v; }
    {
        HRESULT hr = ICodecAPI_SetValue(e->api, k, &x);                  /* not every encoder knows every one */
        if (FAILED(hr) && getenv("RECOMP_CLIPS_LOG")) fprintf(stderr, "[CLIPS] encoder option %08lX: 0x%08lX\n", k->Data1, (unsigned long)hr);
    }
}

static void enc_close(Enc *e)
{
    if (e->x) { IMFTransform_ProcessMessage(e->x, MFT_MESSAGE_NOTIFY_END_STREAMING, 0); }
    if (e->api) ICodecAPI_Release(e->api);
    if (e->ev) {
        IMFShutdown *s = NULL;
        IMFMediaEventGenerator_Release(e->ev);
        if (SUCCEEDED(IMFTransform_QueryInterface(e->x, &IID_IMFShutdown, (void **)&s))) { IMFShutdown_Shutdown(s); IMFShutdown_Release(s); }
    }
    if (e->x) IMFTransform_Release(e->x);
    fmt_drop(e->f);
    memset(e, 0, sizeof *e);
}

static void codec_options(Enc *e, uint32_t rate)
{
    codec_set(e, &K_RATE_MODE, 2, 0);                                    /* free VBR around the mean */
    codec_set(e, &K_MEAN_RATE, rate, 0);
    codec_set(e, &K_GOP_SIZE, 60, 0);                                    /* a clip can start at any second */
    codec_set(e, &K_B_FRAMES, 0, 0);
    codec_set(e, &K_LOW_LATENCY, 1, 1);
}

static HRESULT enc_setup(Enc *e, IMFActivate *act)
{
    IMFAttributes *a = NULL;
    IMFMediaType *in = video_type(&MFVideoFormat_NV12, e->w, e->h), *out = video_type(&MFVideoFormat_H264, e->w, e->h);
    MFT_OUTPUT_STREAM_INFO si;
    uint32_t rate = bit_rate(e->w, e->h), async = 0;
    HRESULT hr = IMFActivate_ActivateObject(act, &IID_IMFTransform, (void **)&e->x);
    if (FAILED(hr)) { e->x = NULL; goto end; }
    if (SUCCEEDED(IMFTransform_GetAttributes(e->x, &a)) && a) {
        if (FAILED(IMFAttributes_GetUINT32(a, &MF_TRANSFORM_ASYNC, &async))) async = 0;
        if (async) IMFAttributes_SetUINT32(a, &MF_TRANSFORM_ASYNC_UNLOCK, 1);
        IMFAttributes_Release(a);
    }
    if (async && FAILED(hr = IMFTransform_QueryInterface(e->x, &IID_IMFMediaEventGenerator, (void **)&e->ev))) { e->ev = NULL; goto end; }
    if (FAILED(IMFTransform_QueryInterface(e->x, &K_ICODECAPI, (void **)&e->api))) e->api = NULL;
    codec_options(e, rate);
    IMFMediaType_SetUINT32(out, &MF_MT_AVG_BITRATE, rate);
    IMFMediaType_SetUINT32(out, &MF_MT_MPEG2_PROFILE, 100);              /* High */
    IMFMediaType_SetUINT32(out, &MF_MT_MAX_KEYFRAME_SPACING, 60);
    if (FAILED(hr = IMFTransform_SetOutputType(e->x, 0, out, 0))) goto end;
    codec_options(e, rate);                                              /* setting the type puts some back */
    if (FAILED(hr = IMFTransform_SetInputType(e->x, 0, in, 0))) goto end;
    memset(&si, 0, sizeof si);
    if (FAILED(hr = IMFTransform_GetOutputStreamInfo(e->x, 0, &si))) goto end;
    e->outflags = si.dwFlags; e->outsize = si.cbSize > 0 ? si.cbSize : (DWORD)(e->w * e->h * 2);
    IMFTransform_ProcessMessage(e->x, MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
    hr = IMFTransform_ProcessMessage(e->x, MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
end:
    if (in) IMFMediaType_Release(in);
    if (out) IMFMediaType_Release(out);
    return hr;
}

static int enc_open(Enc *e, int w, int h, List *to)
{
    MFT_REGISTER_TYPE_INFO ii, oi;
    HRESULT hr = E_FAIL;
    int hw;
    ii.guidMajorType = oi.guidMajorType = MFMediaType_Video;
    ii.guidSubtype = MFVideoFormat_NV12; oi.guidSubtype = MFVideoFormat_H264;
    for (hw = 1; hw >= 0; hw--) {                                        /* the graphics chip's encoders, then Windows' own */
        IMFActivate **act = NULL;
        UINT32 n = 0, i;
        int ok = 0;
        if (FAILED(p_MFTEnumEx(MFT_CATEGORY_VIDEO_ENCODER, (hw ? 4u /* hardware */ : 1u /* synchronous */) | 0x40u /* best first */, &ii, &oi, &act, &n))) continue;
        for (i = 0; i < n; i++) {
            if (!ok) {
                memset(e, 0, sizeof *e);
                e->w = w; e->h = h; e->last = -1; e->to = to;
                hr = enc_setup(e, act[i]);
                if (SUCCEEDED(hr) && (e->f = (Fmt *)calloc(1, sizeof *e->f))) {
                    e->f->refs = 1; e->f->w = w; e->f->h = h;
                    ok = 1;
                } else enc_close(e);
            }
            IMFActivate_Release(act[i]);
        }
        if (act) p_CoTaskMemFree(act);
        if (ok) {
            fprintf(stderr, "[CLIPS] encoding %dx%d at %u Mbit/s%s\n", w, h, bit_rate(w, h) / 1000000u, hw ? "" : " (Windows' own encoder)");
            return 1;
        }
    }
    fprintf(stderr, "[CLIPS] the video encoder did not start (%dx%d, 0x%08lX)\n", w, h, (unsigned long)hr);
    return 0;
}

/* the H.264 units of a packet: a key frame (type 5)? and, once, the parameter sets (7, 8) for the file's header */
static int scan_units(const uint8_t *d, uint32_t n, Fmt *f)
{
    uint32_t i, start = 0;
    int key = 0, type = -1, want = !f->nhead;
    for (i = 0; i + 3 <= n + 3; i++) {
        int sc = i + 3 < n && !d[i] && !d[i + 1] && d[i + 2] == 1;
        if (!sc && i < n) continue;
        if ((type == 7 || type == 8) && want) {
            uint32_t end = i < n ? i : n;
            while (end > start && i < n && !d[end - 1]) end--;           /* the next start code's leading zero */
            if (f->nhead + 4 + (int)(end - start) <= (int)sizeof f->head) {
                memcpy(f->head + f->nhead, "\0\0\0\1", 4);
                memcpy(f->head + f->nhead + 4, d + start, end - start);
                f->nhead += 4 + (int)(end - start);
            }
        }
        if (i >= n) break;
        start = i + 3; type = d[start] & 31;
        if (type == 5) { key = 1; break; }
        if (type == 1) break;
        i += 2;
    }
    return key;
}

/* one finished frame out of the encoder. 1 got one, 0 none, -1 failed */
static int enc_out(Enc *e)
{
    MFT_OUTPUT_DATA_BUFFER o;
    IMFMediaBuffer *b = NULL;
    DWORD st = 0, n = 0;
    BYTE *d = NULL;
    LONGLONG t = 0;
    HRESULT hr;
    int r = -1;
    memset(&o, 0, sizeof o);
    if (!(e->outflags & (MFT_OUTPUT_STREAM_PROVIDES_SAMPLES | MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES))) {
        if (FAILED(p_MFCreateSample(&o.pSample)) || FAILED(p_MFCreateMemoryBuffer(e->outsize, &b))) goto end;
        IMFSample_AddBuffer(o.pSample, b);
        IMFMediaBuffer_Release(b); b = NULL;
    }
    hr = IMFTransform_ProcessOutput(e->x, 0, 1, &o, &st);
    if (o.pEvents) IMFCollection_Release(o.pEvents);
    if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT) { r = 0; goto end; }
    if (hr == MF_E_TRANSFORM_STREAM_CHANGE) {
        IMFMediaType *mt = NULL;
        if (SUCCEEDED(IMFTransform_GetOutputAvailableType(e->x, 0, 0, &mt))) { IMFTransform_SetOutputType(e->x, 0, mt, 0); IMFMediaType_Release(mt); }
        r = 1; goto end;
    }
    if (FAILED(hr) || !o.pSample) { fprintf(stderr, "[CLIPS] encoder output failed 0x%08lX\n", (unsigned long)hr); goto end; }
    IMFSample_GetSampleTime(o.pSample, &t);
    if (SUCCEEDED(IMFSample_ConvertToContiguousBuffer(o.pSample, &b)) && SUCCEEDED(IMFMediaBuffer_Lock(b, &d, NULL, &n))) {
        Pkt *p = (Pkt *)malloc(sizeof *p + n);
        if (p) {
            p->refs = 1; p->n = n; p->t = t + e->t0; p->f = e->f; InterlockedIncrement(&e->f->refs);
            memcpy(p->d, d, n);
            p->key = scan_units(p->d, n, e->f);
            if (p->key && !e->f->nhead) {                                /* the sets are not in the stream: in its type */
                IMFMediaType *mt = NULL;
                UINT32 got = 0;
                if (SUCCEEDED(IMFTransform_GetOutputCurrentType(e->x, 0, &mt))) {
                    if (SUCCEEDED(IMFMediaType_GetBlob(mt, &MF_MT_MPEG_SEQUENCE_HEADER, e->f->head, sizeof e->f->head, &got))) e->f->nhead = (int)got;
                    IMFMediaType_Release(mt);
                }
            }
            if (!list_add(e->to, p)) pkt_drop(p);
        }
        IMFMediaBuffer_Unlock(b);
        e->out++;
        r = 1;
    }
end:
    if (b) IMFMediaBuffer_Release(b);
    if (o.pSample) IMFSample_Release(o.pSample);
    return r;
}

/* the encoder's news: until `until` (1 it wants a frame, 2 everything is out, 0 whatever there is now), at most
 * `ms`. 0 = failed */
static int enc_pump(Enc *e, int until, uint32_t ms)
{
    DWORD t0 = GetTickCount();
    if (!e->ev) {                                                        /* synchronous: just ask */
        int r;
        while ((r = enc_out(e)) > 0) {}
        e->need = 1;
        return r == 0;
    }
    for (;;) {
        IMFMediaEvent *v = NULL;
        MediaEventType ty = 0;
        HRESULT hr;
        if (until == 1 && e->need > 0) return 1;
        if (until == 2 && e->out >= e->in) return 1;
        /* waiting for room: asleep until its next event (Sleep's 15 ms steps would cost frames) */
        hr = IMFMediaEventGenerator_GetEvent(e->ev, until == 1 ? 0 : MF_EVENT_FLAG_NO_WAIT, &v);
        if (hr == MF_E_NO_EVENTS_AVAILABLE) {
            if (!until) return 1;
            if (GetTickCount() - t0 > ms) return until == 2;             /* a slow drain is no failure */
            Sleep(1);
            continue;
        }
        if (FAILED(hr)) return 0;
        IMFMediaEvent_GetType(v, &ty);
        IMFMediaEvent_Release(v);
        if (ty == METransformNeedInput) e->need++;
        else if (ty == METransformHaveOutput) { if (enc_out(e) < 0) return 0; }
        else if (ty == METransformDrainComplete) { e->drained = 1; if (until == 2) return 1; }
        else if (ty == MEError) return 0;
    }
}

static IMFSample *make_sample(const void *p, uint32_t n, int64_t t, int64_t dur)
{
    IMFSample *s = NULL;
    IMFMediaBuffer *b = NULL;
    BYTE *d = NULL;
    if (FAILED(p_MFCreateMemoryBuffer(n, &b))) return NULL;
    if (FAILED(IMFMediaBuffer_Lock(b, &d, NULL, NULL))) { IMFMediaBuffer_Release(b); return NULL; }
    memcpy(d, p, n);
    IMFMediaBuffer_Unlock(b);
    IMFMediaBuffer_SetCurrentLength(b, n);
    if (SUCCEEDED(p_MFCreateSample(&s))) {
        IMFSample_AddBuffer(s, b);
        IMFSample_SetSampleTime(s, t);
        IMFSample_SetSampleDuration(s, dur);
    }
    IMFMediaBuffer_Release(b);
    return s;
}

static int enc_frame(Enc *e, const uint8_t *px, int64_t t, int key)
{
    IMFSample *s;
    HRESULT hr;
    if (!e->in) e->t0 = t;
    if (t - e->t0 <= e->last) return 1;                                  /* the clock stood still: nothing new */
    if (!enc_pump(e, 1, 2000)) return 0;
    if (key) codec_set(e, &K_FORCE_KEY, 1, 0);
    s = make_sample(px, (uint32_t)(e->w * e->h * 3 / 2), t - e->t0, SEC / 60);
    if (!s) return 0;
    hr = IMFTransform_ProcessInput(e->x, 0, s, 0);
    IMFSample_Release(s);
    if (FAILED(hr)) { fprintf(stderr, "[CLIPS] encoder input failed 0x%08lX\n", (unsigned long)hr); return 0; }
    e->need--; e->in++; e->last = t - e->t0;
    return enc_pump(e, 0, 0);
}

/* everything given is out (the end of a direct file) */
static void enc_drain(Enc *e)
{
    if (!e->x || !e->in) return;
    IMFTransform_ProcessMessage(e->x, MFT_MESSAGE_NOTIFY_END_OF_STREAM, 0);
    IMFTransform_ProcessMessage(e->x, MFT_MESSAGE_COMMAND_DRAIN, 0);
    enc_pump(e, 2, 3000);
}

/* ---- finished files ---- */
static void clean(char *s)                    /* safe in a file name and in JSON */
{
    for (; *s; s++)
        if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '-' || *s == '_')) *s = '-';
}

static int publish(const char *tmp, HitzClipInfo f, int w, int h, double secs)
{
    extern const WCHAR *hitz_mod_dir(void);
    char stamp[24], base[MAX_PATH], path[MAX_PATH + 8], mod[64] = "";
    const WCHAR *md = hitz_mod_dir();
    SYSTEMTIME t;
    FILE *o;
    int n;
    if (md) {
        const WCHAR *sl = wcsrchr(md, L'\\');
        WideCharToMultiByte(CP_ACP, 0, sl ? sl + 1 : md, -1, mod, sizeof mod, NULL, NULL);
        mod[sizeof mod - 1] = 0;
        clean(mod);
    }
    clean(f.label); clean(f.team); clean(f.pair);
    GetLocalTime(&t);
    if (f.pair[0]) snprintf(stamp, sizeof stamp, "%s", f.pair); else hitz_clips_stamp(stamp, sizeof stamp);
    for (n = 0; n < 50; n++) {                /* two in one second: _2, _3 ... */
        char x[8] = "";
        if (n) snprintf(x, sizeof x, "_%d", n + 1);
        snprintf(base, sizeof base, "%s\\%s_%s%s%s%s", s_dir, stamp, f.kind, f.label[0] ? "_" : "", f.label, x);
        snprintf(path, sizeof path, "%s.mp4", base);
        if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) break;
    }
    snprintf(path, sizeof path, "%s.json", base);
    if (!(o = fopen(path, "wb"))) return 0;
    fprintf(o, "{\"kind\":\"%s\",\"look\":\"%s\",\"mod\":\"%s\",\"width\":%d,\"height\":%d,\"seconds\":%.3f,"
               "\"date\":\"%04u-%02u-%02uT%02u:%02u:%02u\"", f.kind, f.look, mod, w, h, secs,
            t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    if (f.team[0]) fprintf(o, ",\"team\":\"%s\"", f.team);
    if (f.jersey[0]) fprintf(o, ",\"jersey\":\"%s\"", f.jersey);
    if (f.pair[0]) fprintf(o, ",\"pair\":\"%s\"", f.pair);
    fprintf(o, "}\n");
    fclose(o);
    snprintf(path, sizeof path, "%s.mp4", base);
    if (!MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING)) {
        snprintf(path, sizeof path, "%s.json", base);
        DeleteFileA(path);
        return 0;
    }
    fprintf(stderr, "[CLIPS] %s (%dx%d, %.1f s)\n", path, w, h, secs);
    return 1;
}

/* ---- saving: the encoded frames as they are, and the sound ---- */
typedef struct { int64_t to; HitzClipInfo info; List l; int sound; } Save;

static IMFMediaType *audio_type(int aac)
{
    IMFMediaType *t = NULL;
    if (FAILED(p_MFCreateMediaType(&t))) return NULL;
    IMFMediaType_SetGUID(t, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
    IMFMediaType_SetGUID(t, &MF_MT_SUBTYPE, aac ? &MFAudioFormat_AAC : &MFAudioFormat_PCM);
    IMFMediaType_SetUINT32(t, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    IMFMediaType_SetUINT32(t, &MF_MT_AUDIO_SAMPLES_PER_SECOND, PCM_RATE);
    IMFMediaType_SetUINT32(t, &MF_MT_AUDIO_NUM_CHANNELS, 2);
    if (aac) IMFMediaType_SetUINT32(t, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000);
    else {
        IMFMediaType_SetUINT32(t, &MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
        IMFMediaType_SetUINT32(t, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, PCM_RATE * 4);
    }
    return t;
}

/* sound from sample *pos up to time `until` (relative to the clip), in pieces of 1024 samples */
static void write_sound(IMFSinkWriter *w, DWORD st, int64_t base, int64_t *pos, int64_t until)
{
    int16_t x[1024 * 2];
    while (*pos * SEC / PCM_RATE < until) {
        int64_t first;
        IMFSample *s;
        int i;
        EnterCriticalSection(&s_cs);
        first = (base - s_pcm_t0) * PCM_RATE / SEC + *pos;
        for (i = 0; i < 1024; i++) {
            int64_t k = first + i;
            if (s_pcm && k >= 0 && k < s_pcm_n && k >= s_pcm_n - PCM_N) {
                x[i * 2] = s_pcm[(k % PCM_N) * 2]; x[i * 2 + 1] = s_pcm[(k % PCM_N) * 2 + 1];
            } else x[i * 2] = x[i * 2 + 1] = 0;
        }
        LeaveCriticalSection(&s_cs);
        s = make_sample(x, sizeof x, *pos * SEC / PCM_RATE, 1024 * SEC / PCM_RATE);
        if (s) { IMFSinkWriter_WriteSample(w, st, s); IMFSample_Release(s); }
        *pos += 1024;
    }
}

static DWORD WINAPI save_thread(void *arg)
{
    Save *v = (Save *)arg;
    Fmt *f = v->l.p[0]->f;
    IMFSinkWriter *w = NULL;
    IMFAttributes *at = NULL;
    IMFMediaType *vt = video_type(&MFVideoFormat_H264, f->w, f->h), *aac = audio_type(1), *pcm = audio_type(0);
    int64_t base = v->l.p[0]->t, end = 0, apos = 0;
    DWORD vs = 0, as = 0;
    char tmp[MAX_PATH];
    WCHAR wt[MAX_PATH];
    HRESULT hr;
    int i, ok = 0;
    p_CoInitializeEx(NULL, COINIT_MULTITHREADED);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    snprintf(tmp, sizeof tmp, "%s\\.ring\\save%lu_%ld.mp4", s_dir, GetCurrentProcessId(), (long)InterlockedIncrement(&s_seq));
    MultiByteToWideChar(CP_ACP, 0, tmp, -1, wt, MAX_PATH);
    IMFMediaType_SetBlob(vt, &MF_MT_MPEG_SEQUENCE_HEADER, f->head, (UINT32)f->nhead);
    IMFMediaType_SetUINT32(vt, &MF_MT_AVG_BITRATE, bit_rate(f->w, f->h));
    if (SUCCEEDED(hr = p_MFCreateAttributes(&at, 2))) {
        IMFAttributes_SetGUID(at, &MF_TRANSCODE_CONTAINERTYPE, &MFTranscodeContainerType_MPEG4);
        IMFAttributes_SetUINT32(at, &MF_SINK_WRITER_DISABLE_THROTTLING, 1);
        hr = p_MFCreateSinkWriterFromURL(wt, NULL, at, &w);
        IMFAttributes_Release(at);
    }
    if (SUCCEEDED(hr)) hr = IMFSinkWriter_AddStream(w, vt, &vs);
    if (SUCCEEDED(hr)) hr = IMFSinkWriter_SetInputMediaType(w, vs, vt, NULL);
    if (SUCCEEDED(hr) && v->sound) {
        hr = IMFSinkWriter_AddStream(w, aac, &as);
        if (SUCCEEDED(hr)) hr = IMFSinkWriter_SetInputMediaType(w, as, pcm, NULL);
    }
    if (SUCCEEDED(hr)) hr = IMFSinkWriter_BeginWriting(w);
    for (i = 0; i < v->l.n && SUCCEEDED(hr); i++) {
        Pkt *p = v->l.p[i];
        int64_t t = p->t - base, next = i + 1 < v->l.n ? v->l.p[i + 1]->t - base : t + SEC / 60;
        IMFSample *s = make_sample(p->d, p->n, t, next - t);
        if (!s) { hr = E_OUTOFMEMORY; break; }
        if (p->key) IMFSample_SetUINT32(s, &MFSampleExtension_CleanPoint, 1);
        if (v->sound) write_sound(w, as, base, &apos, t);
        hr = IMFSinkWriter_WriteSample(w, vs, s);
        IMFSample_Release(s);
        end = next;
    }
    if (SUCCEEDED(hr) && v->sound) write_sound(w, as, base, &apos, end);
    if (SUCCEEDED(hr)) hr = IMFSinkWriter_Finalize(w);
    if (w) IMFSinkWriter_Release(w);
    if (vt) IMFMediaType_Release(vt);
    if (aac) IMFMediaType_Release(aac);
    if (pcm) IMFMediaType_Release(pcm);
    if (SUCCEEDED(hr)) ok = publish(tmp, v->info, f->w, f->h, (double)end / SEC);
    if (!ok) {
        DeleteFileA(tmp);
        fprintf(stderr, "[CLIPS] saving failed (0x%08lX)\n", (unsigned long)hr);
        note("%s", "The clip could not be saved", 0);
    } else if (!strcmp(v->info.kind, "replay") || !strcmp(v->info.kind, "take")) note("%s, %.0f s", "Clip saved", (double)end / SEC);
    list_clear(&v->l);
    free(v);
    return 0;
}

/* the frames from the last key frame at or before `a` up to `b`, of one encoder run (one picture size) */
static void start_save(List *r, int64_t a, int64_t b, const HitzClipInfo *info, int sound)
{
    Save *v = (Save *)calloc(1, sizeof *v);
    int i, first = -1, last = -1;
    HANDLE th;
    if (!v) return;
    for (i = r->n - 1; i >= 0; i--) {
        if (r->p[i]->t > b) continue;
        if (last < 0) last = i;
        if (r->p[i]->f != r->p[last]->f) break;
        if (r->p[i]->key) first = i;
        if (r->p[i]->key && r->p[i]->t <= a) break;
    }
    for (i = first; i >= 0 && i < last && r->p[i]->t <= a + SEC / 5; i++)   /* a take's own first frame (C_CUT) */
        if (r->p[i]->key && r->p[i]->t >= a) { first = i; break; }
    if (first < 0 || last <= first || !r->p[first]->f->nhead) { note("%s", "Nothing to save yet", 0); free(v); return; }
    v->info = *info; v->sound = sound; v->to = b;
    for (i = first; i <= last; i++) { InterlockedIncrement(&r->p[i]->refs); if (!list_add(&v->l, r->p[i])) pkt_drop(r->p[i]); }
    th = CreateThread(NULL, 0, save_thread, v, 0, NULL);
    if (th) CloseHandle(th); else save_thread(v);
}

/* ---- the worker ---- */
static void trim(List *r, int64_t now)
{
    int64_t old = now - RING_KEEP, keep = s_keep;
    int n = 0;
    if (keep && keep - 2 * SEC < old) old = keep - 2 * SEC;
    while (n < r->n && r->p[n]->t < old) pkt_drop(r->p[n++]);
    if (n) { memmove(r->p, r->p + n, sizeof r->p[0] * (size_t)(r->n - n)); r->n -= n; }
}

static DWORD WINAPI worker(void *arg)
{
    static Enc run, dir;
    static List ring, dlist;
    static HitzClipInfo dinfo;
    int bad = 0, dbad = 0, key = 0;
    (void)arg;
    p_CoInitializeEx(NULL, COINIT_MULTITHREADED);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);   /* it mostly waits for the encoder */
    for (;;) {
        Cmd c;
        uint8_t *px = NULL;
        EnterCriticalSection(&s_cs);
        if (!s_qn) { LeaveCriticalSection(&s_cs); WaitForSingleObject(s_ev, INFINITE); continue; }
        c = s_q[s_qh]; s_qh = (s_qh + 1) % NCMD; s_qn--;
        if (c.buf >= 0) px = s_buf[c.buf].p;
        LeaveCriticalSection(&s_cs);
        switch (c.op) {
        case C_FRAME:
            if (run.x && (run.w != c.w || run.h != c.h)) { enc_drain(&run); enc_close(&run); bad = 0; }
            if (!run.x && bad < 3 && !enc_open(&run, c.w, c.h, &ring)) { bad = 3; note("%s", "This PC's video encoder did not start", 0); }
            if (run.x && !enc_frame(&run, px, c.a, key)) { fprintf(stderr, "[CLIPS] the encoder stopped; starting it again\n"); enc_close(&run); bad++; }
            key = 0;
            trim(&ring, c.a);
            break;
        case C_CUT: key = 1; break;                                      /* an exact first frame */
        case C_UNKEEP: if (s_keep == c.a) s_keep = 0; break;             /* the recording's save is done (or it was thrown away) */
        case C_SAVE:
            if (run.x) enc_pump(&run, 2, 300);
            start_save(&ring, c.a, c.b, &c.info, 1);
            break;
        case C_OFF: if (run.x) { enc_drain(&run); enc_close(&run); } list_clear(&ring); bad = 0; break;
        case C_DBEGIN: dinfo = c.info; dbad = !enc_open(&dir, c.w, c.h, &dlist); break;
        case C_DFRAME: if (!dbad && !enc_frame(&dir, px, c.a, 0)) dbad = 1; break;
        case C_DEND:
            if (!dbad && c.ok) { enc_drain(&dir); start_save(&dlist, 0, INT64_MAX, &dinfo, 0); }
            else if (c.ok) note("%s", "The clip could not be saved", 0);
            if (dir.x) enc_close(&dir);
            list_clear(&dlist);
            break;
        }
        if (c.buf >= 0) { EnterCriticalSection(&s_cs); s_buf[c.buf].used = 0; LeaveCriticalSection(&s_cs); }
    }
}

static int cmd_send(Cmd *c)
{
    int ok = 0;
    if (!s_init) return 0;
    EnterCriticalSection(&s_cs);
    if (s_qn < NCMD) { s_q[(s_qh + s_qn++) % NCMD] = *c; ok = 1; }
    LeaveCriticalSection(&s_cs);
    SetEvent(s_ev);
    return ok;
}

static void send_op(int op, int w, int h, int64_t a, int64_t b, int ok, const HitzClipInfo *i)
{
    Cmd c;
    memset(&c, 0, sizeof c);
    c.op = op; c.buf = -1; c.w = w; c.h = h; c.a = a; c.b = b; c.ok = ok;
    if (i) c.info = *i;
    cmd_send(&c);
}

static int init(void)
{
    char ring[MAX_PATH], q[MAX_PATH + 300];
    WIN32_FIND_DATAA fd;
    HANDLE f, th;
    if (s_init) return 1;
    if (!mf_load()) { fprintf(stderr, "[CLIPS] no Media Foundation on this Windows: clips are not available\n"); return 0; }
    if (!hitz_base_a(ring, sizeof ring) || strlen(ring) > sizeof s_dir - 24) return 0;
    snprintf(s_dir, sizeof s_dir, "%s\\NHLHitz2003", ring); CreateDirectoryA(s_dir, NULL);
    strcat(s_dir, "\\clips"); CreateDirectoryA(s_dir, NULL);
    snprintf(ring, sizeof ring, "%s\\.ring", s_dir); CreateDirectoryA(ring, NULL);
    snprintf(q, sizeof q, "%s\\*.mp4", ring);                  /* what a closed game left */
    f = FindFirstFileA(q, &fd);
    if (f != INVALID_HANDLE_VALUE) {
        do { snprintf(q, sizeof q, "%s\\%s", ring, fd.cFileName); DeleteFileA(q); } while (FindNextFileA(f, &fd));
        FindClose(f);
    }
    InitializeCriticalSection(&s_cs);
    s_ev = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (!s_ev) return 0;
    th = CreateThread(NULL, 0, worker, NULL, 0, NULL);
    if (!th) return 0;
    CloseHandle(th);
    s_init = 1;
    return 1;
}

int hitz_clips_armed(void) { return s_armed; }
int hitz_clips_arm(int on)
{
    if (on && !init()) return 0;
    if (!s_init || on == s_armed) return 1;
    if (on) {
        EnterCriticalSection(&s_cs);
        if (!s_pcm) s_pcm = (int16_t *)malloc((size_t)PCM_N * 4);
        s_pcm_t0 = hitz_clips_now(); s_pcm_n = 0;
        LeaveCriticalSection(&s_cs);
    } else {
        s_keep = 0;
        send_op(C_OFF, 0, 0, 0, 0, 0, NULL);
    }
    s_armed = on;
    fprintf(stderr, "[CLIPS] capture %s\n", on ? "on" : "off");
    return 1;
}

uint8_t *hitz_clips_buf(int w, int h)
{
    size_t n = (size_t)w * h * 3 / 2;
    uint8_t *p = NULL;
    int i;
    if (!init()) return NULL;
    EnterCriticalSection(&s_cs);
    if (s_qn < NCMD - 8)
        for (i = 0; i < NBUF; i++) {
            if (s_buf[i].used) continue;
            if (s_buf[i].cap < n) { free(s_buf[i].p); s_buf[i].p = (uint8_t *)malloc(n); s_buf[i].cap = s_buf[i].p ? n : 0; }
            if (s_buf[i].p) { s_buf[i].used = 1; p = s_buf[i].p; }
            break;
        }
    LeaveCriticalSection(&s_cs);
    return p;
}

static int buf_index(const uint8_t *p) { int i; for (i = 0; i < NBUF; i++) if (s_buf[i].p == p) return i; return -1; }
void hitz_clips_drop(uint8_t *p)
{
    int i;
    EnterCriticalSection(&s_cs);
    if ((i = buf_index(p)) >= 0) s_buf[i].used = 0;
    LeaveCriticalSection(&s_cs);
}

static void push_frame(int op, uint8_t *p, int w, int h, int64_t t)
{
    Cmd c;
    memset(&c, 0, sizeof c);
    c.op = op; c.buf = buf_index(p); c.w = w; c.h = h; c.a = t;
    if (c.buf >= 0 && !cmd_send(&c)) hitz_clips_drop(p);
}
void hitz_clips_push(uint8_t *p, int w, int h, int64_t t) { push_frame(C_FRAME, p, w, h, t); }
void hitz_clips_direct_push(uint8_t *p, int w, int h, int64_t t) { push_frame(C_DFRAME, p, w, h, t); }
void hitz_clips_direct_begin(int w, int h, const HitzClipInfo *i) { send_op(C_DBEGIN, w, h, 0, 0, 0, i); }
void hitz_clips_direct_end(int ok) { send_op(C_DEND, 0, 0, 0, 0, ok, NULL); }
void hitz_clips_cut(void) { send_op(C_CUT, 0, 0, 0, 0, 0, NULL); }
void hitz_clips_keep(int64_t from)
{   /* the end goes through the queue: cleared at once, the frames still waiting in front of the save trimmed the
     * recording to its last 23 seconds before it was written */
    int64_t was = s_keep;
    Cmd c;
    if (from || !was) { s_keep = from; return; }
    memset(&c, 0, sizeof c);
    c.op = C_UNKEEP; c.buf = -1; c.a = was;
    if (!cmd_send(&c)) s_keep = 0;
}
void hitz_clips_save(int64_t a, int64_t b, const HitzClipInfo *i) { send_op(C_SAVE, 0, 0, a, b, 0, i); }

void hitz_clips_missed(void)
{
    LONG n = InterlockedIncrement(&s_missed);
    if (n == 1 || n == 10 || n == 100 || n % 1000 == 0) fprintf(stderr, "[CLIPS] %ld frame(s) missed: the encoder is behind\n", (long)n);
}

/* The samples as they are queued for the speakers. Their place in time follows the clock: a pause in the
 * sound becomes silence, a burst (the boot's fast-forward) is dropped. */
void hitz_clips_audio(const int16_t *x, int n)
{
    int64_t want;
    if (!s_armed || !s_pcm || n <= 0) return;
    EnterCriticalSection(&s_cs);
    want = (hitz_clips_now() - s_pcm_t0) / 100 * PCM_RATE / (SEC / 100);
    if (want - s_pcm_n > PCM_RATE / 5) {
        int64_t gap = want - PCM_RATE / 20 - s_pcm_n;
        if (gap > PCM_N) { s_pcm_n += gap - PCM_N; gap = PCM_N; }
        while (gap-- > 0) { int64_t k = s_pcm_n++ % PCM_N; s_pcm[k * 2] = s_pcm[k * 2 + 1] = 0; }
    }
    if (s_pcm_n - want <= PCM_RATE / 4)
        while (n-- > 0) { int64_t k = s_pcm_n++ % PCM_N; s_pcm[k * 2] = x[0]; s_pcm[k * 2 + 1] = x[1]; x += 2; }
    LeaveCriticalSection(&s_cs);
}
#endif
