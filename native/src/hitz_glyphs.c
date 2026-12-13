/* Modern button glyphs.
 *
 * NHL Hitz 2003 draws Xbox (Duke) button art in two ways: whole 32x32 textures on the menus' prompt
 * bars (accept_button.tga ...) and characters of two font sheets inline in help and tutorial text
 * (help_text codes 140-148, med_ital_15 codes 140-141). Both are replaced at texture upload, matched by
 * the content hash of the decoded texture (the texture pack's key): a whole texture by a 128x128 glyph,
 * a font sheet by a 4x copy of the game's own sheet (smooth upscale) with the button cells redrawn.
 *
 * The glyphs (scripts/make_glyphs.py -> hitz_glyphs_data.h) are Xbox One layout in the game's gem style,
 * shapes and letters from Kenney's Input Prompts (CC0): black -> LB and white -> RB, as the input layer
 * maps them; L / R triggers -> LT / RT. RECOMP_ORIGINAL_GLYPHS=1 keeps the 2002 art (comparison only). */
#define COBJMACROS
#include <windows.h>
#ifndef HITZ_LINUX
#include <wincodec.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hitz_glyphs.h"
#include "hitz_glyphs_data.h"

static uint32_t *s_px[HG_COUNT];
static int s_w[HG_COUNT], s_h[HG_COUNT], s_tried[HG_COUNT];

int hitz_glyphs_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_ORIGINAL_GLYPHS");
        on = !(e && *e && *e != '0');
    }
    return on;
}

/* PNG bytes -> straight BGRA, with Windows Imaging Component */
#ifdef HITZ_LINUX
/* Linux (DXVK-native): no WIC; the same BGRA from native/linux-dxvk/hitz_png.c */
uint32_t *hitz_png_decode(const unsigned char *png, size_t size, int *w, int *h);
static uint32_t *decode_png(const unsigned char *png, unsigned size, int *w, int *h)
{
    return hitz_png_decode(png, size, w, h);
}
#else
static uint32_t *decode_png(const unsigned char *png, unsigned size, int *w, int *h)
{
    IWICImagingFactory *fac = NULL;
    IWICStream *st = NULL;
    IWICBitmapDecoder *dec = NULL;
    IWICBitmapFrameDecode *fr = NULL;
    IWICFormatConverter *cv = NULL;
    UINT W = 0, H = 0;
    uint32_t *px = NULL;
    HRESULT co = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&fac))) goto out;
    if (FAILED(IWICImagingFactory_CreateStream(fac, &st))) goto out;
    if (FAILED(IWICStream_InitializeFromMemory(st, (BYTE *)png, size))) goto out;
    if (FAILED(IWICImagingFactory_CreateDecoderFromStream(fac, (IStream *)st, NULL, WICDecodeMetadataCacheOnDemand, &dec))) goto out;
    if (FAILED(IWICBitmapDecoder_GetFrame(dec, 0, &fr))) goto out;
    if (FAILED(IWICBitmapFrameDecode_GetSize(fr, &W, &H)) || !W || !H || W > 4096 || H > 4096) goto out;
    if (FAILED(IWICImagingFactory_CreateFormatConverter(fac, &cv))) goto out;
    if (FAILED(IWICFormatConverter_Initialize(cv, (IWICBitmapSource *)fr, &GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom))) goto out;
    px = (uint32_t *)malloc((size_t)W * H * 4);
    if (px && FAILED(IWICFormatConverter_CopyPixels(cv, NULL, W * 4, W * H * 4, (BYTE *)px))) { free(px); px = NULL; }
    if (px) { *w = (int)W; *h = (int)H; }
out:
    if (cv) IWICFormatConverter_Release(cv);
    if (fr) IWICBitmapFrameDecode_Release(fr);
    if (dec) IWICBitmapDecoder_Release(dec);
    if (st) IWICStream_Release(st);
    if (fac) IWICImagingFactory_Release(fac);
    if (SUCCEEDED(co)) CoUninitialize();
    return px;
}
#endif

const uint32_t *hitz_glyph_px(int id, int *w, int *h)
{
    if (id < 0 || id >= HG_COUNT) return NULL;
    if (!s_tried[id]) {
        s_tried[id] = 1;
        s_px[id] = decode_png(HG_PNG[id].png, HG_PNG[id].size, &s_w[id], &s_h[id]);
        if (!s_px[id]) { fprintf(stderr, "[GLYPH] glyph %d could not be decoded\n", id); fflush(stderr); }
    }
    if (!s_px[id]) return NULL;
    *w = s_w[id]; *h = s_h[id];
    return s_px[id];
}

/* premultiplied bilinear sample of a straight-alpha BGRA picture at (u, v) in its pixels */
static void sample(const uint32_t *p, int w, int h, float u, float v, float acc[4])
{
    int x0, y0, x1, y1, k;
    float fx, fy;
    if (u < 0) u = 0; if (v < 0) v = 0;
    if (u > w - 1) u = (float)(w - 1); if (v > h - 1) v = (float)(h - 1);
    x0 = (int)u; y0 = (int)v; fx = u - x0; fy = v - y0;
    x1 = x0 + 1 < w ? x0 + 1 : x0; y1 = y0 + 1 < h ? y0 + 1 : y0;
    acc[0] = acc[1] = acc[2] = acc[3] = 0;
    for (k = 0; k < 4; k++) {
        uint32_t c = p[(size_t)(k & 2 ? y1 : y0) * w + (k & 1 ? x1 : x0)];
        float f = (k & 1 ? fx : 1 - fx) * (k & 2 ? fy : 1 - fy), a = (float)(c >> 24) * f;
        acc[0] += (float)(c & 255) * a; acc[1] += (float)((c >> 8) & 255) * a; acc[2] += (float)((c >> 16) & 255) * a;
        acc[3] += a;
    }
}

static uint32_t pack_px(const float acc[4], float n)
{
    float a = acc[3] / n;
    uint32_t r, g, b;
    if (a <= 0.01f) return 0;
    b = (uint32_t)(acc[0] / acc[3] + 0.5f); g = (uint32_t)(acc[1] / acc[3] + 0.5f); r = (uint32_t)(acc[2] / acc[3] + 0.5f);
    if (b > 255) b = 255; if (g > 255) g = 255; if (r > 255) r = 255;
    return (uint32_t)(a + 0.5f) << 24 | r << 16 | g << 8 | b;
}

/* the visible part of glyph id's picture (alpha > 40): x, y, w, h in its pixels */
static void glyph_visible(const uint32_t *g, int gw, int gh, int *bx, int *by, int *bw, int *bh)
{
    int x, y, x0 = gw, y0 = gh, x1 = -1, y1 = -1;
    for (y = 0; y < gh; y++)
        for (x = 0; x < gw; x++)
            if ((g[(size_t)y * gw + x] >> 24) > 40) {
                if (x < x0) x0 = x; if (x > x1) x1 = x;
                if (y < y0) y0 = y; if (y > y1) y1 = y;
            }
    if (x1 < 0) { *bx = *by = 0; *bw = gw; *bh = gh; return; }
    *bx = x0; *by = y0; *bw = x1 - x0 + 1; *bh = y1 - y0 + 1;
}

/* the visible part of glyph id fitted (aspect kept, centred) into the dst rectangle (x, y, w, h): the
 * old glyph's footprint, so the new one sits where it did. Area-filtered. */
static void draw_glyph(uint32_t *dst, int dw, int id, int x, int y, int w, int h)
{
    int gw, gh, i, j, bx, by, bw, bh;
    const uint32_t *g = hitz_glyph_px(id, &gw, &gh);
    float s, ox, oy;
    if (!g) return;
    glyph_visible(g, gw, gh, &bx, &by, &bw, &bh);
    s = (float)w / bw < (float)h / bh ? (float)w / bw : (float)h / bh;          /* dst pixels per glyph pixel */
    ox = x + (w - bw * s) / 2 - bx * s; oy = y + (h - bh * s) / 2 - by * s;     /* where glyph pixel 0,0 lands */
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++) {
            float acc[4] = { 0, 0, 0, 0 }, t[4];
            int sx, sy, taps = 4;
            for (sy = 0; sy < taps; sy++)
                for (sx = 0; sx < taps; sx++) {
                    float u = (x + i + (sx + 0.5f) / taps - ox) / s - 0.5f, v = (y + j + (sy + 0.5f) / taps - oy) / s - 0.5f;
                    if (u < -0.5f || v < -0.5f || u > gw - 0.5f || v > gh - 0.5f) continue;
                    sample(g, gw, gh, u, v, t);
                    acc[0] += t[0]; acc[1] += t[1]; acc[2] += t[2]; acc[3] += t[3];
                }
            dst[(size_t)(y + j) * dw + x + i] = pack_px(acc, (float)(taps * taps));
        }
}

static int s_clear_on;
void hitz_glyphs_set_clear(int on) { s_clear_on = on; }

int hitz_glyphs_is_clear(uint64_t hash)
{
    int i;
    for (i = 0; i < (int)(sizeof HG_CLEAR / sizeof HG_CLEAR[0]); i++) if (HG_CLEAR[i] == hash) return 1;
    return 0;
}

int hitz_glyphs_is_blank(uint64_t hash)
{
    int i;
    for (i = 0; i < (int)(sizeof HG_BLANK / sizeof HG_BLANK[0]); i++) if (HG_BLANK[i] == hash) return 1;
    return 0;
}

uint32_t *hitz_glyphs_replace(uint64_t hash, uint32_t w, uint32_t h, const uint32_t *src, uint32_t *ow, uint32_t *oh)
{
    int i, k;
    if (!hash || !hitz_glyphs_on()) return NULL;
    if (hitz_glyphs_is_blank(hash) || (s_clear_on && hitz_glyphs_is_clear(hash))) {   /* plain black / clear, 4x4 */
        uint32_t *out = (uint32_t *)malloc(16 * 4), px = hitz_glyphs_is_blank(hash) ? 0xFF000000u : 0;
        if (!out) return NULL;
        for (i = 0; i < 16; i++) out[i] = px;
        *ow = *oh = 4;
        return out;
    }
    for (i = 0; i < (int)(sizeof HG_TEX / sizeof HG_TEX[0]); i++)
        if (HG_TEX[i].hash == hash) {
            int gw, gh;
            const uint32_t *g = hitz_glyph_px(HG_TEX[i].glyph, &gw, &gh);
            uint32_t *out;
            if (!g || !(out = (uint32_t *)malloc((size_t)gw * gh * 4))) return NULL;
            memcpy(out, g, (size_t)gw * gh * 4);
            *ow = (uint32_t)gw; *oh = (uint32_t)gh;
            return out;
        }
    for (i = 0; i < (int)(sizeof HG_SHEET / sizeof HG_SHEET[0]); i++)
        if (HG_SHEET[i].hash == hash && HG_SHEET[i].w == (int)w && HG_SHEET[i].h == (int)h && src) {
            const int K = 4;                                       /* the sheet at 4x: crisp buttons */
            uint32_t W = w * K, H = h * K, x, y, *out = (uint32_t *)malloc((size_t)W * H * 4);
            if (!out) return NULL;
            for (y = 0; y < H; y++)                                /* the game's sheet, smoothly upscaled */
                for (x = 0; x < W; x++) {
                    float acc[4];
                    sample(src, (int)w, (int)h, (x + 0.5f) / K - 0.5f, (y + 0.5f) / K - 0.5f, acc);
                    out[(size_t)y * W + x] = pack_px(acc, 1.0f);
                }
            for (k = 0; k < HG_SHEET[i].n; k++) {                  /* the button cells: cleared, the new */
                const HgCell *c = &HG_SHEET[i].cell[k];            /* glyph drawn in the old one's footprint */
                for (y = (uint32_t)(c->y * K); y < (uint32_t)((c->y + c->h) * K) && y < H; y++)
                    memset(out + (size_t)y * W + c->x * K, 0, (size_t)c->w * K * 4);
                draw_glyph(out, (int)W, c->glyph, c->fx * K, c->fy * K, c->fw * K, c->fh * K);
            }
            *ow = W; *oh = H;
            return out;
        }
    return NULL;
}
