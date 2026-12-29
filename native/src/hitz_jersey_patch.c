/* The active mod's uniform backs, digits and name letters, written into the jersey bundle.
 *
 * In a match the game builds each player's back on the CPU: the team's back (<art>_hBAK, 1555) with
 * his name (letters from <art>_hAZ) and number (digits from <art>_h09) copied in, into a new 16-bit
 * texture. Those three are read from guest memory, never drawn, so the renderer's mod textures (keyed
 * by their bytes when drawn, backend_d3d11.c mod_tex_key) cannot reach them: a mod's new back showed
 * only on Choose Jerseys, and in a match every back stayed the game's own (2026-12-03).
 *
 * So at start-up the game writes them into its own copy of Jerseys\JerseysComp.cmn in the patches
 * layer (kernel_path.c): every 1555 / 8888 texture in the bundle whose level-0 bytes have a picture in
 * the mod's textures\uniforms\ (named <XXH3 of those bytes, 16 hex>_<anything>.png, as the Studio's
 * jerseys.py writes them) gets that picture, stored unpacked. Everything else is copied as it is.
 *
 * Bundle ('RLTE', docs/MOD_FORMATS.md "Bundles"): u32 'RLTE', u32 header size - 8, u32 count, zeros to
 * 0x20, then count x (u32 hash, offset, unpacked size, packed size: 0 = stored), then the entries
 * (LZSS, scripts/mods/lzss.py). An entry holds one 'gmIX' texture chunk (the digits' and letters' after a
 * glyph table): u32 size, u32 name length, name,
 * u32 crc, w, h, 4-byte format tag (reversed: "1555" is stored "5551"), 4 bytes, then level 0.
 *
 * Twins: many entries hold byte-identical textures (Vegas' and Seattle's helmets, a team's home and
 * away name letters), so a picture keyed by those bytes reaches every twin and the last one loaded
 * wins. The Studio lists the twins it paints in textures/uniforms/salt.txt ("<entry hash, 8 hex> <n>"
 * per line) and keys their pictures as if one byte of level 0 were XORed with n: the low byte of the
 * last pixel (1555, 8888) or the last byte (DXT: the last block's last index row). Each listed entry
 * is written here with that byte changed, so its bytes, and so its keys, are its own
 * (jerseys.py salt_list).
 *
 * Alternates: a team whose teams.db byte 185 is 3 offers a third jersey, <art>_3 (its five textures as
 * the home ones: _3, _3BAK, _309, _3AZ, HE<art>3A). 14 teams have them in the bundle; for any other
 * team the Studio lists them in textures/uniforms/alts.txt ("<new hash> <home hash> <name>" per line) and
 * each is added here as a new index row (the index is searched linearly: a row at the end is found like
 * any other) holding a copy of the home entry, salted as salt.txt says so that a picture can tell it
 * from the home one (jerseys.py alt_lines). The source can be any jersey of the bundle: a throwback picked
 * as the team's alternate (<art>_80 ...), its digits' and letters' glyph tables with it. Where the bundle
 * has the alternate already, its row then holds the picked one instead.
 *
 * Alternate goalie gear: a team whose alternate has gear of its own lists its six gear entries the same
 * way, <art>_g3<item> as copies of <art>_g<item> (jerseys.py alt_gear_lines). The game names a side's gear
 * from the same parts as its jersey (sub_00149640: "%s_G%sPads", the suffix "" or "2"); the wrapper in
 * recomp_manual.c asks hitz_jerseys_alt_gear() and makes the suffix "3" when that side wears the
 * alternate, so the game loads <art>_g3<item> through its own path. The list is read on every start
 * (also when the bundle is already up to date). */
#if defined(_WIN32) || defined(HITZ_LINUX)
#define COBJMACROS
#include <windows.h>
#ifndef HITZ_LINUX
#include <wincodec.h>
#else   /* Linux: PNGs decode with native/linux-dxvk/hitz_png.c; the COM / WIC set-up below does nothing */
typedef void IWICImagingFactory;
#define IWICImagingFactory_Release(f) ((void)(f))
#define CoInitializeEx(a, b) ((HRESULT)1)
#define CoUninitialize() ((void)0)
#define CoCreateInstance(clsid, outer, ctx, iid, out) (*(out) = (void *)1, (HRESULT)0)
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "texture_memory_hash.h"

#define JERSEYS_VERSION 8   /* 3: the digits' and letters' chunk follows their glyph table; 4: taller backs; 5: their outer chunk grows too; 6: twins salted; 7: alternates added (alts.txt); 8: or replaced */

typedef struct { uint64_t key; wchar_t path[MAX_PATH]; } Pic;
typedef struct { uint32_t hash; uint8_t x; } Salt;
typedef struct { uint32_t hash, src; } Alt;

/* the arts whose alternate has its own goalie gear (alts.txt names <art>_g3mask), for the hook */
static char g_alt_gear[64][8];
static int g_n_alt_gear;

int hitz_jerseys_alt_gear(const char *art)
{
    int i;
    for (i = 0; i < g_n_alt_gear; i++) if (!strcmp(g_alt_gear[i], art)) return 1;
    return 0;
}

static uint8_t *jp_read(const wchar_t *path, size_t *n)
{
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    LARGE_INTEGER sz;
    uint8_t *p = NULL;
    DWORD got;
    if (h == INVALID_HANDLE_VALUE) return NULL;
    if (GetFileSizeEx(h, &sz) && sz.QuadPart > 0 && sz.QuadPart < (1 << 30) && (p = (uint8_t *)malloc((size_t)sz.QuadPart)) != NULL) {
        if (!ReadFile(h, p, (DWORD)sz.QuadPart, &got, NULL) || got != (DWORD)sz.QuadPart) { free(p); p = NULL; }
        else *n = (size_t)sz.QuadPart;
    }
    CloseHandle(h);
    return p;
}

static int jp_write(const wchar_t *path, const void *d, size_t n)
{
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD put = 0;
    int ok;
    if (h == INVALID_HANDLE_VALUE) return 0;
    ok = WriteFile(h, d, (DWORD)n, &put, NULL) && put == (DWORD)n;
    CloseHandle(h);
    return ok;
}

/* the game's LZSS (how many bytes it gave; some entries' streams end short of their stated size, past
 * the texture: the rest is left zero): 4 KB window from 0, 16-bit big-endian flag words read LSB first (1 = match: length
 * (b0 & 15) + 3 from window position ((b0 & 0xF0) << 4) | b1) */
static size_t jp_unlzss(const uint8_t *s, size_t n, uint8_t *out, size_t want)
{
    uint8_t win[4096] = { 0 };
    size_t i = 0, o = 0;
    unsigned wp = 0, flags = 1;
    while (o < want && i < n) {
        if (flags == 1) {
            if (i + 2 > n) break;
            flags = ((unsigned)s[i] << 8 | s[i + 1]) | 0x10000;
            i += 2;
        }
        if (flags & 1) {
            unsigned ln, sp, k;
            if (i + 2 > n) break;
            ln = (s[i] & 15) + 3; sp = ((s[i] & 0xF0u) << 4) | s[i + 1];
            i += 2;
            for (k = 0; k < ln && o < want; k++) {
                uint8_t c = win[sp];
                win[wp] = c; out[o++] = c;
                sp = (sp + 1) & 0xFFF; wp = (wp + 1) & 0xFFF;
            }
        } else {
            uint8_t c = s[i++];
            win[wp] = c; out[o++] = c;
            wp = (wp + 1) & 0xFFF;
        }
        flags >>= 1;
    }
    return o;
}

/* a picture as 8-bit B G R A, w x h */
#ifdef HITZ_LINUX
uint32_t *hitz_png_load(const char *path, int *w, int *h);
static uint8_t *jp_png(IWICImagingFactory *fac, const wchar_t *path, UINT *w, UINT *h)
{
    char p8[1024];
    int W = 0, H = 0;
    uint32_t *px;
    (void)fac;
    hl_path8(p8, sizeof p8, path);
    px = hitz_png_load(p8, &W, &H);
    if (px && (W <= 0 || H <= 0 || W > 4096 || H > 4096)) { free(px); px = NULL; }
    if (px) { *w = (UINT)W; *h = (UINT)H; }
    return (uint8_t *)px;           /* B G R A bytes, as WIC's 32bppBGRA */
}
#else
static uint8_t *jp_png(IWICImagingFactory *fac, const wchar_t *path, UINT *w, UINT *h)
{
    IWICBitmapDecoder *dec = NULL;
    IWICBitmapFrameDecode *fr = NULL;
    IWICFormatConverter *cv = NULL;
    uint8_t *px = NULL;
    if (FAILED(IWICImagingFactory_CreateDecoderFromFilename(fac, path, NULL, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec))) goto out;
    if (FAILED(IWICBitmapDecoder_GetFrame(dec, 0, &fr))) goto out;
    if (FAILED(IWICBitmapFrameDecode_GetSize(fr, w, h)) || !*w || !*h || *w > 4096 || *h > 4096) goto out;
    if (FAILED(IWICImagingFactory_CreateFormatConverter(fac, &cv))) goto out;
    if (FAILED(IWICFormatConverter_Initialize(cv, (IWICBitmapSource *)fr, &GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom))) goto out;
    px = (uint8_t *)malloc((size_t)*w * *h * 4);
    if (px && FAILED(IWICFormatConverter_CopyPixels(cv, NULL, *w * 4, *w * *h * 4, px))) { free(px); px = NULL; }
out:
    if (cv) IWICFormatConverter_Release(cv);
    if (fr) IWICBitmapFrameDecode_Release(fr);
    if (dec) IWICBitmapDecoder_Release(dec);
    return px;
}
#endif

static int jp_hex16(const wchar_t *s, uint64_t *v)
{
    int i;
    *v = 0;
    for (i = 0; i < 16; i++) {
        wchar_t c = s[i];
        int d = c >= L'0' && c <= L'9' ? c - L'0' : c >= L'A' && c <= L'F' ? c - L'A' + 10 : c >= L'a' && c <= L'f' ? c - L'a' + 10 : -1;
        if (d < 0) return 0;
        *v = *v << 4 | (uint64_t)d;
    }
    return s[16] == L'_';
}

/* textures/uniforms/salt.txt: the twins to salt (see the top); its bytes join the fingerprint */
static int jp_salts(const wchar_t *mod_dir, Salt **out, uint64_t *fp)
{
    wchar_t path[MAX_PATH];
    size_t n = 0, i = 0;
    uint8_t *t;
    int cnt = 0, cap = 0;
    *out = NULL;
    swprintf_s(path, MAX_PATH, L"%s\\textures\\uniforms\\salt.txt", mod_dir);
    t = jp_read(path, &n);
    if (!t) return 0;
    *fp += XXH3_64bits(t, n);
    while (i < n) {
        unsigned long h, x;
        char line[64];
        size_t k = 0;
        while (i < n && t[i] != '\n' && k < sizeof line - 1) line[k++] = (char)t[i++];
        while (i < n && t[i] != '\n') i++;
        i++;
        line[k] = 0;
        if (sscanf(line, "%lx %lu", &h, &x) == 2 && x > 0 && x < 256) {
            if (cnt == cap) {
                Salt *g;
                cap = cap ? cap * 2 : 64;
                g = (Salt *)realloc(*out, cap * sizeof **out);
                if (!g) break;
                *out = g;
            }
            (*out)[cnt].hash = (uint32_t)h; (*out)[cnt].x = (uint8_t)x; cnt++;
        }
    }
    free(t);
    return cnt;
}

/* textures/uniforms/alts.txt: the alternates to add as copies of the home entries (see the top); its
 * bytes join the fingerprint */
static int jp_alts(const wchar_t *mod_dir, Alt **out, uint64_t *fp)
{
    wchar_t path[MAX_PATH];
    size_t n = 0, i = 0;
    uint8_t *t;
    int cnt = 0, cap = 0;
    *out = NULL;
    swprintf_s(path, MAX_PATH, L"%s\\textures\\uniforms\\alts.txt", mod_dir);
    t = jp_read(path, &n);
    if (!t) return 0;
    *fp += XXH3_64bits(t, n) * 3;
    while (i < n) {
        unsigned long h, sh;
        char line[128], name[64];
        size_t k = 0;
        while (i < n && t[i] != '\n' && k < sizeof line - 1) line[k++] = (char)t[i++];
        while (i < n && t[i] != '\n') i++;
        i++;
        line[k] = 0;
        name[0] = 0;
        if (line[0] != ';' && sscanf(line, "%lx %lx %63s", &h, &sh, name) >= 2) {
            size_t ln = strlen(name);
            if (ln > 7 && ln - 7 < sizeof g_alt_gear[0] && !strcmp(name + ln - 7, "_g3mask") && g_n_alt_gear < 64) {
                memcpy(g_alt_gear[g_n_alt_gear], name, ln - 7); g_alt_gear[g_n_alt_gear][ln - 7] = 0; g_n_alt_gear++;
            }
            if (cnt == cap) {
                Alt *g;
                cap = cap ? cap * 2 : 32;
                g = (Alt *)realloc(*out, cap * sizeof **out);
                if (!g) break;
                *out = g;
            }
            (*out)[cnt].hash = (uint32_t)h; (*out)[cnt].src = (uint32_t)sh; cnt++;
        }
    }
    free(t);
    return cnt;
}

static void jp_remove(const wchar_t *dst, const wchar_t *stamp)
{
    if (GetFileAttributesW(dst) != INVALID_FILE_ATTRIBUTES) {
        if (DeleteFileW(dst)) fprintf(stderr, "[PATCH] jerseys: no uniform art in the mod; the game's own\n");
        else fprintf(stderr, "[PATCH] jerseys: could not remove %S (error %lu): a mod's backs stay in use\n", dst, GetLastError());
    }
    DeleteFileW(stamp);
}

int hitz_jerseys_ensure(const wchar_t *patch_dir, const wchar_t *game_dir, const wchar_t *mod_dir)
{
    wchar_t src[MAX_PATH], dir[MAX_PATH], dst[MAX_PATH], tmp[MAX_PATH], stamp_path[MAX_PATH], pat[MAX_PATH];
    char want[3 * MAX_PATH + 96], have[3 * MAX_PATH + 96];
    WIN32_FILE_ATTRIBUTE_DATA fa;
    WIN32_FIND_DATAW fd;
    HANDLE fh;
    Pic *pics = NULL;
    Salt *salts = NULL;
    Alt *alts = NULL;
    uint32_t *rows = NULL, *rhash = NULL;     /* per output row: the input row it copies, its hash */
    int npic = 0, cap = 0, i, patched = 0, nsalt = 0, salted = 0, nalt = 0, added = 0;
    uint64_t list = 0;
    uint8_t *in = NULL, *old, *out = NULL;
    size_t n = 0, hn = 0, on = 0, ocap;
    uint32_t count, count2;
    DWORD t0 = GetTickCount();

    swprintf_s(dir, MAX_PATH, L"%s\\Jerseys", patch_dir);
    swprintf_s(dst, MAX_PATH, L"%s\\JerseysComp.cmn", dir);
    swprintf_s(tmp, MAX_PATH, L"%s\\JerseysComp.cmn.tmp", dir);
    swprintf_s(stamp_path, MAX_PATH, L"%s\\jerseys.stamp", patch_dir);
    g_n_alt_gear = 0;
    if (!mod_dir || !mod_dir[0]) { jp_remove(dst, stamp_path); return 1; }

    /* the mod's uniform pictures, and a fingerprint of them (names, sizes, times) */
    swprintf_s(pat, MAX_PATH, L"%s\\textures\\uniforms\\*.png", mod_dir);
    fh = FindFirstFileW(pat, &fd);
    if (fh != INVALID_HANDLE_VALUE) {
        do {
            uint64_t k;
            struct { uint64_t k; DWORD a, b, c; } fp;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY || !jp_hex16(fd.cFileName, &k)) continue;
            if (npic == cap) { cap = cap ? cap * 2 : 256; pics = (Pic *)realloc(pics, cap * sizeof *pics); if (!pics) { FindClose(fh); return 0; } }
            pics[npic].key = k;
            swprintf_s(pics[npic].path, MAX_PATH, L"%s\\textures\\uniforms\\%s", mod_dir, fd.cFileName);
            npic++;
            fp.k = k; fp.a = fd.nFileSizeLow; fp.b = fd.ftLastWriteTime.dwLowDateTime; fp.c = fd.ftLastWriteTime.dwHighDateTime;
            list += XXH3_64bits(&fp, sizeof fp);         /* order-free */
        } while (FindNextFileW(fh, &fd));
        FindClose(fh);
    }
    if (!npic) { free(pics); jp_remove(dst, stamp_path); return 1; }
    nsalt = jp_salts(mod_dir, &salts, &list);
    nalt = jp_alts(mod_dir, &alts, &list);

    swprintf_s(src, MAX_PATH, L"%s\\Jerseys\\JerseysComp.cmn", mod_dir);
    if (GetFileAttributesW(src) == INVALID_FILE_ATTRIBUTES) swprintf_s(src, MAX_PATH, L"%s\\Jerseys\\JerseysComp.cmn", game_dir);
    if (!GetFileAttributesExW(src, GetFileExInfoStandard, &fa)) { free(pics); free(salts); free(alts); return 0; }
    snprintf(want, sizeof want, "hitz-jerseys %d\n%S\n%lu %lu %lu %lu\n%d %016llX\n", JERSEYS_VERSION, src,
             fa.nFileSizeHigh, fa.nFileSizeLow, fa.ftLastWriteTime.dwHighDateTime, fa.ftLastWriteTime.dwLowDateTime,
             npic, (unsigned long long)list);
    old = jp_read(stamp_path, &hn);
    if (old && hn < sizeof have) { memcpy(have, old, hn); have[hn] = 0; } else have[0] = 0;
    free(old);
    if (!strcmp(want, have) && GetFileAttributesW(dst) != INVALID_FILE_ATTRIBUTES) { free(pics); free(salts); free(alts); return 1; }
    DeleteFileW(stamp_path);
    DeleteFileW(dst);

    in = jp_read(src, &n);
    if (!in || n < 0x20 || memcmp(in, "RLTE", 4)) goto fail;
    memcpy(&count, in + 8, 4);
    if (!count || 0x20 + 16ull * count > n) goto fail;
    rows = (uint32_t *)malloc((count + (size_t)nalt) * sizeof *rows);
    rhash = (uint32_t *)malloc((count + (size_t)nalt) * sizeof *rhash);
    if (!rows || !rhash) goto fail;
    for (count2 = 0; count2 < count; count2++) { rows[count2] = count2; memcpy(&rhash[count2], in + 0x20 + 16ull * count2, 4); }
    for (i = 0; i < nalt; i++) {          /* an alternate: a new row, or the bundle's own holding another jersey */
        uint32_t r, have = UINT32_MAX, from = count;
        for (r = 0; r < count2; r++) {
            if (rhash[r] == alts[i].hash) have = r;
            if (r < count && rhash[r] == alts[i].src) from = r;
        }
        if (from == count) continue;
        if (have != UINT32_MAX) { rows[have] = from; added++; continue; }
        rows[count2] = from; rhash[count2] = alts[i].hash; count2++; added++;
    }
    {
        IWICImagingFactory *fac = NULL;
        size_t data0 = (0x20 + 16ull * count2 + 31) & ~(size_t)31;
        HRESULT co = CoInitializeEx(NULL, COINIT_MULTITHREADED);
        if (FAILED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&fac))) fac = NULL;
        ocap = n + (16u << 20);
        out = (uint8_t *)malloc(ocap);
        if (!out) { if (fac) IWICImagingFactory_Release(fac); goto fail; }
        memcpy(out, in, 0x20);
        { uint32_t hs = (uint32_t)(0x20 + 16ull * count2 - 8); memcpy(out + 4, &hs, 4); memcpy(out + 8, &count2, 4); }
        memset(out + 0x20, 0, data0 - 0x20);
        on = data0;
        for (i = 0; i < (int)count2; i++) {
            uint8_t *ix = out + 0x20 + 16ull * i;
            const uint8_t *sx = in + 0x20 + 16ull * rows[i];
            uint32_t off, un, pk, nl, w, h;
            const uint8_t *body;
            uint8_t *raw = NULL, *newb = NULL;
            size_t blen, newlen = 0;
            memcpy(ix, &rhash[i], 4);
            memcpy(&off, sx + 4, 4);
            memcpy(&un, sx + 8, 4);
            memcpy(&pk, sx + 12, 4);
            memcpy(ix + 12, &pk, 4);
            blen = pk ? pk : un;
            if ((size_t)off + blen > n) goto fail_fac;
            body = in + off;
            int si, salt_done = 0;
            for (si = 0; si < nsalt; si++) if (salts[si].hash == rhash[i]) break;
            /* a texture this mod redraws (only the CPU-read ones: 1555 / 8888), or a twin to salt? */
            if ((fac || si < nsalt) && un >= 64 && un < (64u << 20)) {
                size_t got = 0;
                raw = (uint8_t *)calloc(1, un);
                if (raw) got = pk ? jp_unlzss(body, pk, raw, un) : (memcpy(raw, body, un), un);
                size_t at = 0;                  /* the chunk: first in most entries; the digits' and letters'
                                                   come after their glyph table */
                while (raw && at + 64 <= got && memcmp(raw + at, "gmIX", 4)) at += 4;
                if (raw && at + 64 <= got) {
                    memcpy(&nl, raw + at + 8, 4);
                    if (nl < 256 && at + 12 + nl + 20 <= got) {
                        const uint8_t *q = raw + at + 12 + nl, *tag = q + 12;
                        int bpp = !memcmp(tag, "5551", 4) ? 2 : !memcmp(tag, "8888", 4) ? 4 : 0;
                        memcpy(&w, q + 4, 4); memcpy(&h, q + 8, 4);
                        if (si < nsalt && w && h && w <= 4096 && h <= 4096) {      /* a twin: one byte of its own */
                            size_t lv = bpp ? (size_t)w * h * bpp : !memcmp(tag, "1TXD", 4) ? (size_t)w * h / 2
                                      : (!memcmp(tag, "3TXD", 4) || !memcmp(tag, "5TXD", 4)) ? (size_t)w * h : 0;
                            size_t l0 = (size_t)(q + 20 - raw);
                            if (lv && l0 + lv <= got) {
                                raw[l0 + (bpp ? lv - (size_t)bpp : lv - 1)] ^= salts[si].x;
                                salt_done = 1;
                                salted++;
                            }
                        }
                        if (fac && bpp && w && h && w <= 4096 && h <= 4096 && (size_t)(q + 20 - raw) + (size_t)w * h * bpp <= got) {
                            uint8_t *lvl = (uint8_t *)q + 20;
                            uint64_t key = XXH3_64bits(lvl, (size_t)w * h * bpp);
                            int k;
                            for (k = 0; k < npic; k++) if (pics[k].key == key) break;
                            if (k < npic) {
                                UINT pw = 0, ph = 0;
                                uint8_t *px = jp_png(fac, pics[k].path, &pw, &ph);
                                if (px && pw == w && ph > h && ph <= h + 64 && bpp == 2) {
                                    /* a taller back: the same picture with rows below it (the sleeve numbers'
                                     * window, hitz_backs.c); the chunk grows (its size, its height) */
                                    size_t lv0 = (size_t)(lvl - raw), old = (size_t)w * h * bpp, nw = (size_t)w * ph * bpp;
                                    size_t tail = got > lv0 + old ? got - lv0 - old : 0;
                                    uint8_t *g = (uint8_t *)calloc(1, lv0 + nw + tail);
                                    if (g) {
                                        uint32_t csz, h32 = ph;
                                        memcpy(g, raw, lv0);
                                        memcpy(g + lv0 + nw, raw + lv0 + old, tail);
                                        memcpy(&csz, g + at + 4, 4); csz += (uint32_t)(nw - old); memcpy(g + at + 4, &csz, 4);
                                        if (at >= 8) {      /* inside an outer chunk (the digits' and letters':
                                                               its size at +4 counts the rest of the entry) */
                                            memcpy(&csz, g + 4, 4);
                                            if ((size_t)csz + 8 == got) { csz += (uint32_t)(nw - old); memcpy(g + 4, &csz, 4); }
                                        }
                                        memcpy(g + (q - raw) + 8, &h32, 4);
                                        free(raw); raw = g; got = lv0 + nw + tail; un = (uint32_t)got;
                                        lvl = raw + lv0; h = ph;
                                        fprintf(stderr, "[PATCH] jerseys: %S: %ux%u, %u rows taller than the game's\n", pics[k].path, pw, ph, ph - (uint32_t)(old / ((size_t)w * bpp)));
                                    }
                                }
                                if (px && pw == w && ph == h) {
                                    size_t p;
                                    for (p = 0; p < (size_t)w * h; p++) {
                                        const uint8_t *c = px + 4 * p;              /* B G R A */
                                        if (bpp == 2) {
                                            uint16_t v = (uint16_t)((c[3] >= 128 ? 0x8000 : 0) | ((c[2] * 31 + 127) / 255) << 10 |
                                                                    ((c[1] * 31 + 127) / 255) << 5 | ((c[0] * 31 + 127) / 255));
                                            memcpy(lvl + 2 * p, &v, 2);
                                        } else memcpy(lvl + 4 * p, c, 4);
                                    }
                                    newb = raw; newlen = un; raw = NULL;
                                    patched++;
                                } else if (px)
                                    fprintf(stderr, "[PATCH] jerseys: %S is %ux%u, the game's texture %ux%u; skipped\n", pics[k].path, pw, ph, w, h);
                                free(px);
                            }
                        }
                    }
                }
            }
            if (salt_done && !newb && raw) { newb = raw; newlen = un; raw = NULL; }   /* stored, even with no picture */
            free(raw);
            if (on + (newb ? newlen : blen) + 32 > ocap) {
                uint8_t *g;
                ocap = (on + (newb ? newlen : blen) + 32) * 2;
                g = (uint8_t *)realloc(out, ocap);
                if (!g) { free(newb); goto fail_fac; }
                out = g; ix = out + 0x20 + 16ull * i;
            }
            memcpy(out + on, newb ? newb : body, newb ? newlen : blen);
            { uint32_t o32 = (uint32_t)on, z = 0, u32 = newb ? (uint32_t)newlen : un;
              memcpy(ix + 4, &o32, 4); memcpy(ix + 8, &u32, 4);
              if (newb) memcpy(ix + 12, &z, 4); }
            on += newb ? newlen : blen;
            while (on & 31) out[on++] = 0;
            free(newb);
            continue;
fail_fac:
            if (fac) IWICImagingFactory_Release(fac);
            if (SUCCEEDED(co)) CoUninitialize();
            goto fail;
        }
        if (fac) IWICImagingFactory_Release(fac);
        if (SUCCEEDED(co)) CoUninitialize();
    }
    free(in); in = NULL;
    if (!patched && !salted && !added) {   /* nothing of the mod's is CPU-read, salted or added: the renderer's mod textures cover it */
        free(out); free(pics); free(salts); free(alts); free(rows); free(rhash);
        jp_remove(dst, stamp_path);
        return 1;
    }
    CreateDirectoryW(patch_dir, NULL);
    CreateDirectoryW(dir, NULL);
    if (!jp_write(tmp, out, on) || !MoveFileExW(tmp, dst, MOVEFILE_REPLACE_EXISTING) || !jp_write(stamp_path, want, strlen(want))) {
        DeleteFileW(tmp); DeleteFileW(dst); DeleteFileW(stamp_path);
        free(out); free(pics); free(salts); free(alts); free(rows); free(rhash);
        return 0;
    }
    fprintf(stderr, "[PATCH] jerseys: %d texture(s) from the mod, %d of %d twin(s) salted, %d of %d alternate texture(s) added, written into %S (%lu ms)\n",
            patched, salted, nsalt, added, nalt, dst, GetTickCount() - t0);
    free(out); free(pics); free(salts); free(alts); free(rows); free(rhash);
    return 1;
fail:
    fprintf(stderr, "[PATCH] jerseys: could not build %S; the game's own backs\n", dst);
    free(in); free(out); free(pics); free(salts); free(alts); free(rows); free(rhash);
    DeleteFileW(tmp);
    return 0;
}
#else
int hitz_jerseys_alt_gear(const char *art) { (void)art; return 0; }
#endif
