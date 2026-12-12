/* Optional delayed GPU timestamps. Never wait/flush for query results. The
 * elapsed GPU timeline includes starvation between CPU submissions; it is not
 * a measurement of active GPU busy time. Match flip IDs with the frame CSV. */
#define GPU_TIME_SLOTS 32
typedef struct {
    ID3D11Query *disjoint, *first, *last;
    uint32_t flip;
    int pending;
} GpuTimeSlot;
static GpuTimeSlot s_gt[GPU_TIME_SLOTS];
static FILE *s_gt_out;
static int s_gt_checked, s_gt_active = -1;
static unsigned s_gt_cursor, s_gt_dropped;
static uint32_t s_gt_drop_flip = 0xFFFFFFFFu;

static void gpu_time_poll(void)
{
    unsigned i;
    for (i = 0; i < GPU_TIME_SLOTS; i++) {
        GpuTimeSlot *q = &s_gt[i];
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT d;
        UINT64 a, b;
        if (!q->pending) continue;
        if (ID3D11DeviceContext_GetData(g.ctx, (ID3D11Asynchronous *)q->disjoint, &d, sizeof d, D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK)
            continue;
        if (ID3D11DeviceContext_GetData(g.ctx, (ID3D11Asynchronous *)q->first, &a, sizeof a, D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
            ID3D11DeviceContext_GetData(g.ctx, (ID3D11Asynchronous *)q->last, &b, sizeof b, D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK)
            continue;
        if (!d.Disjoint && d.Frequency && b >= a)
            fprintf(s_gt_out, "%u,%.6f,%u\n", q->flip, 1000.0*(double)(b-a)/(double)d.Frequency, s_gt_dropped);
        q->pending = 0;
    }
}

/* RECOMP_GPU_PROF=1: the GPU time of each post pass, from timestamps around it (never waited for),
 * logged as averages every 120 timed frames: [GPUPROF]. "frame" is the frame's GPU timeline from its
 * first draw to the present (it includes waits for the CPU); "scene" is frame minus the passes. */
enum { GP_REFL, GP_WEAR, GP_AO, GP_COMP, GP_MARK, GP_BLOOM, GP_PRESENT, GP_N };
static const char *const GP_NAME[GP_N] = { "refl", "wear", "ao", "comp", "mark", "bloom", "present" };
#define GP_SLOTS 8
#define GP_MAXQ 64
typedef struct { ID3D11Query *dj, *q[GP_MAXQ]; unsigned char tag[GP_MAXQ]; int n, pending; } GpFrame;
static GpFrame s_gp[GP_SLOTS];
static int s_gp_on = -1, s_gp_cur = -1;
static unsigned s_gp_next, s_gp_frames;
static double s_gp_sum[GP_N], s_gp_total, s_gp_cpu_wear;

static void gp_query(ID3D11Query **q, D3D11_QUERY kind)
{
    D3D11_QUERY_DESC d = { kind, 0 };
    if (!*q && FAILED(ID3D11Device_CreateQuery(g.dev, &d, q))) *q = NULL;
}
static void gp_mark(int sec, int end)
{
    GpFrame *f;
    if (s_gp_cur < 0) return;
    f = &s_gp[s_gp_cur];
    if (f->n >= GP_MAXQ) return;
    gp_query(&f->q[f->n], D3D11_QUERY_TIMESTAMP);
    if (!f->q[f->n]) return;
    ID3D11DeviceContext_End(g.ctx, (ID3D11Asynchronous *)f->q[f->n]);
    f->tag[f->n++] = (unsigned char)(sec | (end ? 0x80 : 0));
}
static void gp_poll(void)
{
    unsigned i;
    for (i = 0; i < GP_SLOTS; i++) {
        GpFrame *f = &s_gp[i];
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT d;
        UINT64 t[GP_MAXQ], at[GP_N];
        int k, ok = 1;
        if (!f->pending) continue;
        if (ID3D11DeviceContext_GetData(g.ctx, (ID3D11Asynchronous *)f->dj, &d, sizeof d, D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) continue;
        for (k = 0; k < f->n && ok; k++)
            ok = ID3D11DeviceContext_GetData(g.ctx, (ID3D11Asynchronous *)f->q[k], &t[k], sizeof t[k], D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK;
        if (!ok) continue;
        f->pending = 0;
        if (d.Disjoint || !d.Frequency || f->n < 2) continue;
        memset(at, 0, sizeof at);
        for (k = 1; k < f->n - 1; k++) {
            int sec = f->tag[k] & 0x7F;
            if (sec >= GP_N) continue;
            if (!(f->tag[k] & 0x80)) at[sec] = t[k];
            else if (at[sec] && t[k] >= at[sec]) { s_gp_sum[sec] += 1000.0 * (double)(t[k] - at[sec]) / (double)d.Frequency; at[sec] = 0; }
        }
        if (t[f->n - 1] >= t[0]) s_gp_total += 1000.0 * (double)(t[f->n - 1] - t[0]) / (double)d.Frequency;
        if (++s_gp_frames >= 120) {
            char line[512];
            double rest = s_gp_total;
            int n = 0;
            for (k = 0; k < GP_N; k++) rest -= s_gp_sum[k];
            n += snprintf(line + n, sizeof line - n, "[GPUPROF] flip %u, ms per frame: frame %.2f, scene %.2f", (unsigned)g.flips, s_gp_total / s_gp_frames, rest / s_gp_frames);
            for (k = 0; k < GP_N; k++) n += snprintf(line + n, sizeof line - n, ", %s %.2f", GP_NAME[k], s_gp_sum[k] / s_gp_frames);
            snprintf(line + n, sizeof line - n, "; CPU: skate tracking %.2f\n", s_gp_cpu_wear / s_gp_frames);
            fputs(line, stderr);
            memset(s_gp_sum, 0, sizeof s_gp_sum); s_gp_total = 0; s_gp_cpu_wear = 0; s_gp_frames = 0;
        }
    }
}
static void gp_frame_begin(void)
{
    unsigned i;
    if (s_gp_on < 0) s_gp_on = getenv("RECOMP_GPU_PROF") && getenv("RECOMP_GPU_PROF")[0] == '1';
    if (!s_gp_on || s_gp_cur >= 0) return;
    gp_poll();
    for (i = 0; i < GP_SLOTS; i++) {
        unsigned slot = (s_gp_next + i) % GP_SLOTS;
        GpFrame *f = &s_gp[slot];
        if (f->pending) continue;
        gp_query(&f->dj, D3D11_QUERY_TIMESTAMP_DISJOINT);
        if (!f->dj) return;
        ID3D11DeviceContext_Begin(g.ctx, (ID3D11Asynchronous *)f->dj);
        f->n = 0;
        s_gp_cur = (int)slot;
        s_gp_next = (slot + 1) % GP_SLOTS;
        gp_mark(0x7F, 0);
        return;
    }
}
static void gp_frame_end(void)
{
    GpFrame *f;
    if (s_gp_cur < 0) return;
    f = &s_gp[s_gp_cur];
    gp_mark(0x7F, 1);
    ID3D11DeviceContext_End(g.ctx, (ID3D11Asynchronous *)f->dj);
    f->pending = 1;
    s_gp_cur = -1;
}

static void gpu_time_begin(void)
{
    unsigned i;
    gp_frame_begin();
    if (!s_gt_checked) {
        const char *path = getenv("RECOMP_GPU_TIME_CSV");
        s_gt_checked = 1;
        if (!path || !*path) return;
        s_gt_out = fopen(path, "w");
        if (!s_gt_out) { logf_("cannot open GPU timing CSV: %s\n", path); return; }
        setvbuf(s_gt_out, NULL, _IOFBF, 16384);
        fputs("flip,gpu_timeline_ms,dropped_query_frames\n", s_gt_out);
        for (i = 0; i < GPU_TIME_SLOTS; i++) {
            D3D11_QUERY_DESC d = { D3D11_QUERY_TIMESTAMP_DISJOINT, 0 };
            if (FAILED(ID3D11Device_CreateQuery(g.dev, &d, &s_gt[i].disjoint))) break;
            d.Query = D3D11_QUERY_TIMESTAMP;
            if (FAILED(ID3D11Device_CreateQuery(g.dev, &d, &s_gt[i].first)) ||
                FAILED(ID3D11Device_CreateQuery(g.dev, &d, &s_gt[i].last))) break;
        }
        if (i != GPU_TIME_SLOTS) {
            logf_("GPU timestamps unavailable; timing disabled\n");
            for (i = 0; i < GPU_TIME_SLOTS; i++) {
                if (s_gt[i].disjoint) ID3D11Query_Release(s_gt[i].disjoint);
                if (s_gt[i].first) ID3D11Query_Release(s_gt[i].first);
                if (s_gt[i].last) ID3D11Query_Release(s_gt[i].last);
            }
            fclose(s_gt_out); s_gt_out = NULL;
            return;
        }
    }
    if (!s_gt_out || s_gt_active >= 0) return;
    gpu_time_poll();
    for (i = 0; i < GPU_TIME_SLOTS; i++) {
        unsigned slot = (s_gt_cursor+i)%GPU_TIME_SLOTS;
        if (!s_gt[slot].pending) {
            s_gt_active = (int)slot;
            s_gt[slot].flip = g.flips;
            ID3D11DeviceContext_Begin(g.ctx, (ID3D11Asynchronous *)s_gt[slot].disjoint);
            ID3D11DeviceContext_End(g.ctx, (ID3D11Asynchronous *)s_gt[slot].first);
            s_gt_cursor = (slot+1)%GPU_TIME_SLOTS;
            return;
        }
    }
    if(s_gt_drop_flip!=g.flips){s_gt_drop_flip=g.flips;s_gt_dropped++;}
}

static void gpu_time_end(void)
{
    gp_frame_end();
    if (s_gt_active < 0) return;
    GpuTimeSlot *q = &s_gt[s_gt_active];
    ID3D11DeviceContext_End(g.ctx, (ID3D11Asynchronous *)q->last);
    ID3D11DeviceContext_End(g.ctx, (ID3D11Asynchronous *)q->disjoint);
    q->pending = 1;
    s_gt_active = -1;
    if (!(g.flips % 64)) fflush(s_gt_out);
}
