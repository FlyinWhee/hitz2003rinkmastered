/* Bug reports for testers (F12): one zip per press, written by a worker thread while the game goes on.
 *
 * The renderer (backend_d3d11.c bugcap_frame) hands over what it has at the press: the last seconds of
 * frames from its ring (BGRA, small), the frame itself (full size) and a copy of the guest's 64 MB of RAM.
 * Here they become <data>\NHLHitz2003\reports\Rinkmastered-report-<date>-<time>.zip:
 *   README.txt          what the report holds, the game's build, the mod in play; the tester adds what happened
 *   frames\NNN.jpg      the last seconds, oldest first (every other frame: 30 a second)
 *   frame.jpg           the moment of the press, full size
 *   ram.bin             the guest's RAM (deflated): the state of everything, read with the project's tools
 *   last_run.log        this run's log so far, settings.ini, the mod's mod.ini, the install record
 * The user's name and home folder are taken out of the text files (paths in the log name them).
 * Pictures are stored (JPEG is already packed), the rest deflated (stb_image_write's zlib, its header
 * and checksum taken off for the zip). hitz_report_busy() keeps the autosave disk icon up meanwhile. */
#if defined(_WIN32) || defined(HITZ_LINUX)
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include <sys/stat.h>
#include "hitz_home.h"
#include "hitz_mods.h"
#include "hitz_brand.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#define STBI_WRITE_NO_STDIO
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "../third_party/stb_image_write.h"
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

#include "hitz_report.h"

static volatile LONG s_busy;
int hitz_report_busy(void) { return s_busy != 0; }

/* ------------------------------------------------------------------ zip writer */
typedef struct { char name[64]; uint32_t crc, csize, usize, off; uint16_t method; } ZipEnt;
typedef struct { FILE *f; ZipEnt *e; int n, cap; uint32_t at; uint16_t dtime, ddate; } Zip;

static uint32_t crc32_of(const uint8_t *p, size_t n)
{
    static uint32_t t[256];
    uint32_t c = 0xFFFFFFFFu;
    size_t i;
    if (!t[1]) {
        uint32_t k, j;
        for (k = 0; k < 256; k++) { uint32_t v = k; for (j = 0; j < 8; j++) v = v & 1 ? 0xEDB88320u ^ (v >> 1) : v >> 1; t[k] = v; }
    }
    for (i = 0; i < n; i++) c = t[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v); put16(p + 2, v >> 16); }

/* one entry: deflated when it packs (and deflate is asked for), stored otherwise */
static void zip_add(Zip *z, const char *name, const uint8_t *data, size_t n, int deflate)
{
    uint8_t h[30];
    ZipEnt *e;
    const uint8_t *body = data;
    unsigned char *zl = NULL;
    int zlen = 0;
    size_t blen = n, nl = strlen(name);
    if (!z->f || nl >= sizeof e->name || n > 0x7FFFFFFFu) return;
    if (z->n == z->cap) {
        ZipEnt *ne = (ZipEnt *)realloc(z->e, sizeof *ne * (size_t)(z->cap ? z->cap * 2 : 256));
        if (!ne) return;
        z->e = ne; z->cap = z->cap ? z->cap * 2 : 256;
    }
    e = &z->e[z->n];
    memset(e, 0, sizeof *e);
    memcpy(e->name, name, nl + 1);
    e->crc = crc32_of(data, n); e->usize = (uint32_t)n; e->off = z->at; e->method = 0;
    if (deflate && n > 64 && (zl = stbi_zlib_compress((unsigned char *)data, (int)n, &zlen, 5)) != NULL && zlen > 6 && (size_t)zlen - 6 < n) {
        body = zl + 2; blen = (size_t)zlen - 6; e->method = 8;    /* raw deflate: no zlib header, no Adler-32 */
    }
    e->csize = (uint32_t)blen;
    memset(h, 0, sizeof h);
    put32(h, 0x04034B50u); put16(h + 4, 20); put16(h + 6, 0x0800);     /* UTF-8 names */
    put16(h + 8, e->method); put16(h + 10, z->dtime); put16(h + 12, z->ddate);
    put32(h + 14, e->crc); put32(h + 18, e->csize); put32(h + 22, e->usize); put16(h + 26, (uint32_t)nl);
    fwrite(h, 1, 30, z->f); fwrite(name, 1, nl, z->f); fwrite(body, 1, blen, z->f);
    z->at += 30u + (uint32_t)nl + (uint32_t)blen;
    z->n++;
    if (zl) STBIW_FREE(zl);
}

static void zip_end(Zip *z)
{
    uint8_t h[46], end[22];
    uint32_t cd = z->at, cdlen = 0;
    int i;
    for (i = 0; i < z->n && z->f; i++) {
        ZipEnt *e = &z->e[i];
        size_t nl = strlen(e->name);
        memset(h, 0, sizeof h);
        put32(h, 0x02014B50u); put16(h + 4, 20); put16(h + 6, 20); put16(h + 8, 0x0800);
        put16(h + 10, e->method); put16(h + 12, z->dtime); put16(h + 14, z->ddate);
        put32(h + 16, e->crc); put32(h + 20, e->csize); put32(h + 24, e->usize); put16(h + 28, (uint32_t)nl);
        put32(h + 42, e->off);
        fwrite(h, 1, 46, z->f); fwrite(e->name, 1, nl, z->f);
        cdlen += 46u + (uint32_t)nl;
    }
    memset(end, 0, sizeof end);
    put32(end, 0x06054B50u); put16(end + 8, (uint32_t)z->n); put16(end + 10, (uint32_t)z->n);
    put32(end + 12, cdlen); put32(end + 16, cd);
    if (z->f) { fwrite(end, 1, 22, z->f); fclose(z->f); z->f = NULL; }
    free(z->e); z->e = NULL;
}

/* ------------------------------------------------------------------ pieces */
typedef struct { uint8_t *p; size_t n, cap; } Buf;
static void buf_put(void *ctx, void *data, int size)
{
    Buf *b = (Buf *)ctx;
    if (size <= 0) return;
    if (b->n + (size_t)size > b->cap) {
        size_t nc = b->cap ? b->cap * 2 : 65536;
        uint8_t *np;
        while (nc < b->n + (size_t)size) nc *= 2;
        if (!(np = (uint8_t *)realloc(b->p, nc))) return;
        b->p = np; b->cap = nc;
    }
    memcpy(b->p + b->n, data, (size_t)size); b->n += (size_t)size;
}

static void add_jpeg(Zip *z, const char *name, const HitzReportPic *pic, int quality)
{
    uint8_t *rgb;
    uint32_t x, y;
    Buf b = { 0 };
    if (!pic->px || !pic->w || !pic->h || !(rgb = (uint8_t *)malloc((size_t)pic->w * pic->h * 3))) return;
    for (y = 0; y < pic->h; y++)
        for (x = 0; x < pic->w; x++) {
            uint32_t c = pic->px[(size_t)y * pic->w + x];
            uint8_t *o = rgb + ((size_t)y * pic->w + x) * 3;
            o[0] = (uint8_t)(c >> 16); o[1] = (uint8_t)(c >> 8); o[2] = (uint8_t)c;
        }
    if (stbi_write_jpg_to_func(buf_put, &b, (int)pic->w, (int)pic->h, 3, rgb, quality) && b.n) zip_add(z, name, b.p, b.n, 0);
    free(b.p); free(rgb);
}

static uint8_t *read_file(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    uint8_t *p = NULL;
    long len;
    *n = 0;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) == 0 && (len = ftell(f)) >= 0 && len < (64L << 20) && fseek(f, 0, SEEK_SET) == 0 &&
        (p = (uint8_t *)malloc((size_t)len + 1)) != NULL)
        *n = fread(p, 1, (size_t)len, f);
    fclose(f);
    return p;
}

/* the user's home folder and name out of a text (in place; the text can only get shorter or stay) */
static size_t scrub(char *t, size_t n)
{
    char who[3][MAX_PATH];
    const char *rep[3] = { "<home>", "<home>", "<user>" };
    const char *v;
    int k, m = 0;
    memset(who, 0, sizeof who);
    if ((v = getenv("USERPROFILE")) && strlen(v) > 3) snprintf(who[m++], MAX_PATH, "%s", v);
    if ((v = getenv("HOME")) && strlen(v) > 3) snprintf(who[m++], MAX_PATH, "%s", v);
    while (m < 2) who[m++][0] = 0;
    if (((v = getenv("USERNAME")) || (v = getenv("USER"))) && strlen(v) >= 3) snprintf(who[2], MAX_PATH, "%s", v);
    for (k = 0; k < 3; k++) {
        size_t wl = strlen(who[k]), rl = strlen(rep[k]), i = 0, o = 0;
        if (!wl || wl < rl) continue;
        for (i = 0; i < n; ) {
            if (i + wl <= n && !_strnicmp(t + i, who[k], wl)) { memcpy(t + o, rep[k], rl); o += rl; i += wl; }
            else t[o++] = t[i++];
        }
        n = o;
    }
    return n;
}

static void add_text_file(Zip *z, const char *name, const char *path)
{
    size_t n;
    uint8_t *p = read_file(path, &n);
    if (!p) return;
    n = scrub((char *)p, n);
    zip_add(z, name, p, n, 1);
    free(p);
}

/* ------------------------------------------------------------------ the worker */
static void report_free(HitzReport *r)
{
    int i;
    for (i = 0; i < r->nframes; i++) free(r->frames[i].px);
    free(r->frames); free(r->shot.px); free(r->ram); free(r);
}

static DWORD WINAPI report_thread(LPVOID arg)
{
    HitzReport *r = (HitzReport *)arg;
    char base[MAX_PATH], dir[MAX_PATH + 32], path[MAX_PATH + 96], part[MAX_PATH + 112], modid[128] = "", t[2048];
    Zip z;
    int i;
    size_t n;
    memset(&z, 0, sizeof z);
    if (!hitz_base_a(base, sizeof base) || strlen(base) > MAX_PATH - 96) goto out;
    snprintf(dir, sizeof dir, "%s\\NHLHitz2003\\reports", base);
    CreateDirectoryA(dir, NULL);
    snprintf(path, sizeof path, "%s\\Rinkmastered-report-%04u%02u%02u-%02u%02u%02u.zip", dir, r->st.wYear, r->st.wMonth,
             r->st.wDay, r->st.wHour, r->st.wMinute, r->st.wSecond);
    snprintf(part, sizeof part, "%s.part", path);
    z.f = fopen(part, "wb");
    if (!z.f) goto out;
    z.dtime = (uint16_t)(r->st.wHour << 11 | r->st.wMinute << 5 | r->st.wSecond / 2);
    z.ddate = (uint16_t)((r->st.wYear - 1980) << 9 | r->st.wMonth << 5 | r->st.wDay);
    {   /* README first, so it is the first thing seen */
        extern const wchar_t *hitz_mod_dir(void);
        const wchar_t *md = hitz_mod_dir();
        char title[96] = "", ver[32] = "", line[320], built[32] = "unknown", exe[MAX_PATH];
        struct stat sb;
        if (md) {
            hitz_mod_info(md, "id", modid, sizeof modid);
            hitz_mod_info(md, "title", title, sizeof title);
            hitz_mod_info(md, "version", ver, sizeof ver);
        }
        /* the game program's date (not __DATE__: the app's Zig build refuses it, -Werror=date-time) */
        if (GetModuleFileNameA(NULL, exe, sizeof exe) && stat(exe, &sb) == 0) {
            time_t mt = sb.st_mtime;
            struct tm *tm = localtime(&mt);
            if (tm) strftime(built, sizeof built, "%Y-%m-%d %H:%M", tm);
        }
        if (!modid[0]) snprintf(line, sizeof line, "none (the original game)");
        else if (title[0] && strcmp(title, modid))
            snprintf(line, sizeof line, "%s (%s%s%s)", title, modid, ver[0] ? ", version " : "", ver);
        else snprintf(line, sizeof line, "%s%s%s%s", modid, ver[0] ? " (version " : "", ver, ver[0] ? ")" : "");
        n = (size_t)snprintf(t, sizeof t,
            "%s bug report\r\n"
            "Taken %04u-%02u-%02u %02u:%02u:%02u, game frame %u.\r\n\r\n"
            "Please send this file together with a few words on what you saw: what you were doing,\r\n"
            "what went wrong, and what you expected instead. Where it happened (menu, match, franchise ...)\r\n"
            "and whether it happens again helps a lot.\r\n\r\n"
            "Mod in play: %s\r\n"
            "Game built: %s\r\n\r\n"
            "What is inside:\r\n"
            "  frames\\     the last %d frames before the press, oldest first (30 a second)\r\n"
            "  frame.jpg   the moment of the press, full size\r\n"
            "  ram.bin     the game's memory at the press (for the developers' tools)\r\n"
            "  last_run.log, settings.ini, mod.ini, rinkmastered.json   this run's log and your settings\r\n"
            "Your user name and home folder were taken out of the text files.\r\n",
            HITZ_FULL_NAME, r->st.wYear, r->st.wMonth, r->st.wDay, r->st.wHour, r->st.wMinute, r->st.wSecond,
            (unsigned)r->flip, line,
            built, r->nframes);
        zip_add(&z, "README.txt", (const uint8_t *)t, n < sizeof t ? n : sizeof t - 1, 0);
    }
    for (i = 0; i < r->nframes; i++) {
        char nm[32];
        snprintf(nm, sizeof nm, "frames/%03d.jpg", i);
        add_jpeg(&z, nm, &r->frames[i], 85);
    }
    add_jpeg(&z, "frame.jpg", &r->shot, 92);
    snprintf(t, sizeof t, "%s\\NHLHitz2003\\last_run.log", base);
    add_text_file(&z, "last_run.log", t);
    snprintf(t, sizeof t, "%s\\NHLHitz2003\\settings.ini", base);
    add_text_file(&z, "settings.ini", t);
    if (modid[0] && strlen(modid) < 64) {
        snprintf(t, sizeof t, "%s\\NHLHitz2003\\mods\\%s\\mod.ini", base, modid);
        add_text_file(&z, "mod.ini", t);
    }
    {   /* the app's install record, beside the game or one folder up */
        char exe[MAX_PATH], *sl;
        if (GetModuleFileNameA(NULL, exe, sizeof exe - 32) && (sl = strrchr(exe, '\\')) != NULL) {
            FILE *f;
            strcpy(sl + 1, "rinkmastered.json");
            if (!(f = fopen(exe, "rb"))) {
                *sl = 0;
                if ((sl = strrchr(exe, '\\')) != NULL) strcpy(sl + 1, "rinkmastered.json");
            } else fclose(f);
            add_text_file(&z, "rinkmastered.json", exe);
        }
    }
    if (r->ram) zip_add(&z, "ram.bin", r->ram, r->ram_n, 1);
    zip_end(&z);
    remove(path);
    if (rename(part, path) == 0) fprintf(stderr, "[REPORT] saved %s\n", path);
    else fprintf(stderr, "[REPORT] could not write %s\n", path);
out:
    if (z.f) zip_end(&z);
    report_free(r);
    InterlockedExchange(&s_busy, 0);
    return 0;
}

int hitz_report_submit(HitzReport *r)
{
    HANDLE h;
    if (!r) return 0;
    if (InterlockedCompareExchange(&s_busy, 1, 0) != 0) {   /* one at a time: a second press while writing is dropped */
        fprintf(stderr, "[REPORT] still writing the last one: this press is skipped\n");
        report_free(r);
        return 0;
    }
    h = CreateThread(NULL, 0, report_thread, r, 0, NULL);
    if (!h) { report_free(r); InterlockedExchange(&s_busy, 0); return 0; }
    CloseHandle(h);
    return 1;
}
#endif
