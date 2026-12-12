/* The recomp's settings screen drawn the way NHL Hitz 2003 draws its own option screens.
 *
 * Everything on it comes from the game's front-end files, read once from the disc (or mod/patch)
 * copy: the fonts in FE\fonts.cmn (TITLE_18, MED_BOLD_16, MED_ITAL_15: glyph tables + DXT3 atlases)
 * and the arrows and button icons in FE\images.cmn. The layout follows the game's in-game pause menu
 * (PauseMenu_SEASON.fng) in a 640x480 design space centred on the screen: a black panel of rounded,
 * outlined boxes (header, see-through strip, blue side panels, a dark centred list), labels in white,
 * values in cyan between yellow arrows, the highlighted row in yellow, and A / B under the panel.
 *
 * Output is premultiplied BGRA (for UpdateLayeredWindow). No D3D, no game state: backend_d3d11.c
 * supplies the rows and owns the window. */
#include <windows.h>
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hitz_menu.h"
#include "hitz_glyphs.h"
#include "hitz_brand.h"

extern BOOL xbox_translate_path(const char *xbox_path, WCHAR *host_path_buf, DWORD buf_size);

typedef struct { int w, h; uint32_t *px; } HmImage;      /* straight-alpha 0xAARRGGBB */
typedef struct { float x, y, w, h, adv, xo, yo; } HmGlyph;
typedef struct { HmImage tex; HmGlyph g[256]; int have[256]; float line; } HmFont;

enum { F_TITLE, F_BOLD, F_ITAL, F_COUNT };
enum { I_ARROW, I_ACCEPT, I_BACK, I_COUNT };
static const char *const k_font_names[F_COUNT] = { "title_18.tga", "med_bold_16.tga", "med_ital_15.tga" };
static const char *const k_img_names[I_COUNT] = { "arrow_32.tga", "accept_button.tga", "back_button.tga" };

static HmFont s_font[F_COUNT];
static HmImage s_img[I_COUNT];
static HmImage s_arrow_up;           /* arrow_32 turned to point up (scroll hints) */
static int s_state;              /* 0 not tried, 1 ready, -1 unavailable */

/* ---------------------------------------------------------------- files and textures */
static unsigned char *read_disc(const char *xbox_path, size_t *n)
{
    WCHAR host[MAX_PATH];
    HANDLE f;
    DWORD sz, got = 0;
    unsigned char *b;
    if (!xbox_translate_path(xbox_path, host, MAX_PATH)) return NULL;
    f = CreateFileW(host, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return NULL;
    sz = GetFileSize(f, NULL);
    b = (unsigned char *)malloc(sz ? sz : 1);
    if (b && !ReadFile(f, b, sz, &got, NULL)) got = 0;
    CloseHandle(f);
    if (!b || got != sz) { free(b); return NULL; }
    *n = sz;
    return b;
}

static uint32_t rd32(const unsigned char *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static void c565(unsigned v, int *r, int *g, int *b)
{
    *r = ((v >> 11) & 31) * 255 / 31; *g = ((v >> 5) & 63) * 255 / 63; *b = (v & 31) * 255 / 31;
}

/* DXT1 / DXT3 level 0 -> straight ARGB */
static int decode_dxt(const unsigned char *d, size_t n, int w, int h, int dxt3, HmImage *out)
{
    int bx, by, bw = (w + 3) / 4, bh = (h + 3) / 4, bs = dxt3 ? 16 : 8;
    if ((size_t)bw * bh * bs > n) return 0;
    out->w = w; out->h = h;
    out->px = (uint32_t *)calloc((size_t)w * h, 4);
    if (!out->px) return 0;
    for (by = 0; by < bh; by++)
        for (bx = 0; bx < bw; bx++) {
            const unsigned char *b = d + ((size_t)by * bw + bx) * bs, *c = dxt3 ? b + 8 : b;
            unsigned c0 = c[0] | c[1] << 8, c1 = c[2] | c[3] << 8;
            uint32_t idx = rd32(c + 4);
            int pr[4], pg[4], pb[4], pa[4] = { 255, 255, 255, 255 }, i;
            c565(c0, &pr[0], &pg[0], &pb[0]); c565(c1, &pr[1], &pg[1], &pb[1]);
            if (dxt3 || c0 > c1) {
                pr[2] = (2 * pr[0] + pr[1]) / 3; pg[2] = (2 * pg[0] + pg[1]) / 3; pb[2] = (2 * pb[0] + pb[1]) / 3;
                pr[3] = (pr[0] + 2 * pr[1]) / 3; pg[3] = (pg[0] + 2 * pg[1]) / 3; pb[3] = (pb[0] + 2 * pb[1]) / 3;
            } else {
                pr[2] = (pr[0] + pr[1]) / 2; pg[2] = (pg[0] + pg[1]) / 2; pb[2] = (pb[0] + pb[1]) / 2;
                pr[3] = pg[3] = pb[3] = 0; pa[3] = 0;
            }
            for (i = 0; i < 16; i++) {
                int x = bx * 4 + (i & 3), y = by * 4 + (i >> 2), k = (idx >> (2 * i)) & 3, a = pa[k];
                if (x >= w || y >= h) continue;
                if (dxt3) a = ((b[i >> 1] >> ((i & 1) * 4)) & 15) * 17;
                out->px[(size_t)y * w + x] = (uint32_t)a << 24 | (uint32_t)pr[k] << 16 | (uint32_t)pg[k] << 8 | (uint32_t)pb[k];
            }
        }
    return 1;
}

/* the first 'XImg' chunk (bytes "gmIX") named `name` in buf: decoded level 0 */
static int find_texture(const unsigned char *buf, size_t n, const char *name, HmImage *out)
{
    size_t p;
    for (p = 0; p + 48 < n; p++) {
        uint32_t size, nl, w, h;
        const unsigned char *q;
        if (buf[p] != 'g' || memcmp(buf + p, "gmIX", 4)) continue;
        size = rd32(buf + p + 4); nl = rd32(buf + p + 8);
        if (nl > 128 || p + 8 + size > n || p + 12 + nl + 24 > n) continue;
        if (_strnicmp((const char *)buf + p + 12, name, nl) || strlen(name) + 1 > nl ||
            buf[p + 12 + strlen(name)] != 0) continue;
        q = buf + p + 12 + nl;
        w = rd32(q + 4); h = rd32(q + 8);
        if (!memcmp(q + 12, "1TXD", 4) || !memcmp(q + 12, "3TXD", 4))
            return decode_dxt(q + 20, (size_t)(buf + p + 8 + size - (q + 20)), (int)w, (int)h, q[12] == '3', out);
        return 0;
    }
    return 0;
}

/* a font in fonts.cmn: [0x80015011 len] [0x00015010 len: header + 32-byte glyphs] [texture] */
static int load_font(const unsigned char *buf, size_t n, const char *tex_name, HmFont *f)
{
    size_t p;
    for (p = 0; p + 48 < n; p += 4) {
        uint32_t ml, count, i;
        const unsigned char *m;
        if (rd32(buf + p) != 0x80015011u || rd32(buf + p + 8) != 0x00015010u) continue;
        ml = rd32(buf + p + 12);
        m = buf + p + 16;
        {   /* the texture must be this entry's own: [0x80015011, len] spans the whole font */
            size_t end = p + 8 + rd32(buf + p + 4);
            if (p + 16 + ml > n || end > n || end < p + 16 + ml) continue;
            if (!find_texture(m + ml, end - (p + 16 + ml), tex_name, &f->tex)) continue;
        }
        count = rd32(m + 4);
        f->line = 0;
        for (i = 0; i < count && 20 + 32 * (i + 1) <= ml; i++) {
            const unsigned char *g = m + 20 + 32 * i;
            unsigned c = rd32(g) & 0xFFFF;
            if (c > 255) continue;
            memcpy(&f->g[c], g + 4, sizeof(HmGlyph));
            f->have[c] = 1;
            if (f->g[c].h > f->line) f->line = f->g[c].h;
        }
        return 1;
    }
    return 0;
}

static void load(void)
{
    size_t nf = 0, ni = 0;
    unsigned char *fonts, *images;
    int i, ok = 1;
    s_state = -1;
    fonts = read_disc("\\Device\\CdRom0\\fe\\fonts.cmn", &nf);       /* the paths the game itself opens */
    images = read_disc("\\Device\\CdRom0\\fe\\images.cmn", &ni);
    if (fonts)
        for (i = 0; i < F_COUNT; i++) {
            int got = load_font(fonts, nf, k_font_names[i], &s_font[i]);
            if (!got) fprintf(stderr, "[MENU] font %s not found\n", k_font_names[i]);
            ok &= got;
        }
    if (images)
        for (i = 0; i < I_COUNT; i++) {
            int got = find_texture(images, ni, k_img_names[i], &s_img[i]);
            if (!got) fprintf(stderr, "[MENU] image %s not found\n", k_img_names[i]);
            ok &= got;
        }
    free(fonts); free(images);
    if (!fonts || !images || !ok) {
        fprintf(stderr, "[MENU] the game's menu art could not be read (fonts %d, images %d); the plain settings menu is used\n",
                fonts != NULL, images != NULL);
        fflush(stderr);
        return;
    }
    if (hitz_glyphs_on()) {   /* the modern A / B glyphs (hitz_glyphs.c), as the game's own prompts show */
        static const int map[2][2] = { { I_ACCEPT, HG_A }, { I_BACK, HG_B } };
        int k, gw, gh;
        for (k = 0; k < 2; k++) {
            const uint32_t *g = hitz_glyph_px(map[k][1], &gw, &gh);
            if (!g) continue;
            free(s_img[map[k][0]].px);
            s_img[map[k][0]].px = (uint32_t *)malloc((size_t)gw * gh * 4);
            if (!s_img[map[k][0]].px) { s_img[map[k][0]].w = s_img[map[k][0]].h = 0; continue; }
            memcpy(s_img[map[k][0]].px, g, (size_t)gw * gh * 4);
            s_img[map[k][0]].w = gw; s_img[map[k][0]].h = gh;
        }
    }
    {   /* arrow_32 points left; turn it a quarter turn clockwise so it points up */
        HmImage *a = &s_img[I_ARROW];
        int x, y;
        s_arrow_up.w = a->h; s_arrow_up.h = a->w;
        s_arrow_up.px = (uint32_t *)malloc((size_t)a->w * a->h * 4);
        if (s_arrow_up.px)
            for (y = 0; y < a->h; y++)
                for (x = 0; x < a->w; x++)
                    s_arrow_up.px[(size_t)x * s_arrow_up.w + (a->h - 1 - y)] = a->px[(size_t)y * a->w + x];
    }
    fprintf(stderr, "[MENU] menu art loaded from the game's files\n");
    fflush(stderr);
    s_state = 1;
}

int hm_ready(void)
{
    if (!s_state) load();
    return s_state > 0;
}

/* ---------------------------------------------------------------- drawing */
typedef struct { uint32_t *px; int cw, ch; float s, ox, oy; } Canvas;

/* design space (640x480, origin at the centre) -> pixels */
static float SX(const Canvas *c, float x) { return c->ox + (x + 320.0f) * c->s; }
static float SY(const Canvas *c, float y) { return c->oy + (y + 240.0f) * c->s; }

static void blend(uint32_t *d, int r, int g, int b, int a)
{
    uint32_t v = *d;
    int ia = 255 - a;
    int dr = (v >> 16) & 255, dg = (v >> 8) & 255, db = v & 255, da = v >> 24;
    *d = (uint32_t)(a + da * ia / 255) << 24 | (uint32_t)((r * a + dr * ia) / 255) << 16 |
         (uint32_t)((g * a + dg * ia) / 255) << 8 | (uint32_t)((b * a + db * ia) / 255);
}

static void fill(Canvas *c, float x0, float y0, float x1, float y1, int r, int g, int b, int a)
{
    int X0 = (int)floorf(SX(c, x0)), X1 = (int)ceilf(SX(c, x1)), Y0 = (int)floorf(SY(c, y0)), Y1 = (int)ceilf(SY(c, y1)), x, y;
    if (X0 < 0) X0 = 0; if (Y0 < 0) Y0 = 0; if (X1 > c->cw) X1 = c->cw; if (Y1 > c->ch) Y1 = c->ch;
    for (y = Y0; y < Y1; y++)
        for (x = X0; x < X1; x++) blend(&c->px[(size_t)y * c->cw + x], r, g, b, a);
}

/* a region (sx, sy, sw, sh) of img drawn into the design-space box centred at (cx, cy), size (w, h);
 * negative w / h mirror it, like the game's sizes do. Bilinear, tinted by (tr, tg, tb, ta). rot 1 turns
 * the region a quarter turn anticlockwise first (w / h are then the turned box's). */
static void blit_rot(Canvas *c, const HmImage *img, float sx, float sy, float sw, float sh,
                     float cx, float cy, float w, float h, int rot, int tr, int tg, int tb, int ta)
{
    int flipx = w < 0, flipy = h < 0, X0, X1, Y0, Y1, x, y;
    float aw = fabsf(w), ah = fabsf(h), px0 = SX(c, cx - aw / 2), py0 = SY(c, cy - ah / 2);
    float pw = aw * c->s, ph = ah * c->s;
    if (!img->px || pw < 0.5f || ph < 0.5f) return;
    X0 = (int)floorf(px0); X1 = (int)ceilf(px0 + pw); Y0 = (int)floorf(py0); Y1 = (int)ceilf(py0 + ph);
    if (X0 < 0) X0 = 0; if (Y0 < 0) Y0 = 0; if (X1 > c->cw) X1 = c->cw; if (Y1 > c->ch) Y1 = c->ch;
    for (y = Y0; y < Y1; y++) {
        float v = ((y + 0.5f) - py0) / ph;
        if (v < 0 || v > 1) continue;
        if (flipy) v = 1 - v;
        for (x = X0; x < X1; x++) {
            float u = ((x + 0.5f) - px0) / pw, fx, fy, wx, wy;
            int ix, iy, ix1, iy1, k, acc[4] = { 0, 0, 0, 0 };
            uint32_t q[4];
            if (u < 0 || u > 1) continue;
            if (flipx) u = 1 - u;
            if (rot) { fx = sx + (1 - v) * sw - 0.5f; fy = sy + u * sh - 0.5f; }  /* source top -> left edge */
            else { fx = sx + u * sw - 0.5f; fy = sy + v * sh - 0.5f; }
            if (fx < sx) fx = sx; if (fy < sy) fy = sy;
            if (fx > sx + sw - 1) fx = sx + sw - 1; if (fy > sy + sh - 1) fy = sy + sh - 1;
            ix = (int)fx; iy = (int)fy; wx = fx - ix; wy = fy - iy;
            ix1 = ix + 1 < img->w && ix + 1 <= (int)(sx + sw - 1) ? ix + 1 : ix;
            iy1 = iy + 1 < img->h && iy + 1 <= (int)(sy + sh - 1) ? iy + 1 : iy;
            if (ix < 0 || iy < 0 || ix >= img->w || iy >= img->h) continue;
            q[0] = img->px[(size_t)iy * img->w + ix]; q[1] = img->px[(size_t)iy * img->w + ix1];
            q[2] = img->px[(size_t)iy1 * img->w + ix]; q[3] = img->px[(size_t)iy1 * img->w + ix1];
            for (k = 0; k < 4; k++) {
                float f = (k & 1 ? wx : 1 - wx) * (k & 2 ? wy : 1 - wy);
                int a = q[k] >> 24;
                acc[3] += (int)(a * f * 256);
                acc[0] += (int)(((q[k] >> 16) & 255) * a * f);       /* premultiplied while filtering */
                acc[1] += (int)(((q[k] >> 8) & 255) * a * f);
                acc[2] += (int)((q[k] & 255) * a * f);
            }
            {
                int a = acc[3] >> 8, r, g, b;
                if (a <= 0) continue;
                r = acc[0] / a; g = acc[1] / a; b = acc[2] / a;
                if (r > 255) r = 255; if (g > 255) g = 255; if (b > 255) b = 255;
                blend(&c->px[(size_t)y * c->cw + x], r * tr / 255, g * tg / 255, b * tb / 255, a * ta / 255);
            }
        }
    }
}

static void blit(Canvas *c, const HmImage *img, float sx, float sy, float sw, float sh,
                 float cx, float cy, float w, float h, int tr, int tg, int tb, int ta)
{
    blit_rot(c, img, sx, sy, sw, sh, cx, cy, w, h, 0, tr, tg, tb, ta);
}

static void image(Canvas *c, int i, float cx, float cy, float w, float h, int r, int g, int b, int a)
{
    blit(c, &s_img[i], 0, 0, (float)s_img[i].w, (float)s_img[i].h, cx, cy, w, h, r, g, b, a);
}

static float text_width(int f, const char *t, float scale)
{
    float w = 0;
    for (; *t; t++) {
        unsigned ch = (unsigned char)*t;
        if (!s_font[f].have[ch]) ch = s_font[f].have[(unsigned char)toupper(ch)] ? (unsigned char)toupper(ch) : ' ';
        if (s_font[f].have[ch]) w += s_font[f].g[ch].adv * scale;
    }
    return w;
}

/* align: 0 left edge at x, 1 centred on x, 2 right edge at x; y is the line's centre */
static void text(Canvas *c, int f, const char *t, float x, float y, float scale, int align, int r, int g, int b, int a)
{
    HmFont *ft = &s_font[f];
    float pen = x - (align == 1 ? text_width(f, t, scale) / 2 : align == 2 ? text_width(f, t, scale) : 0);
    float top = y - ft->line * scale / 2;
    for (; *t; t++) {
        unsigned ch = (unsigned char)*t;
        HmGlyph *gl;
        if (!ft->have[ch]) ch = ft->have[(unsigned char)toupper(ch)] ? (unsigned char)toupper(ch) : ' ';
        if (!ft->have[ch]) continue;
        gl = &ft->g[ch];
        if (gl->w > 0 && gl->h > 0)
            blit(c, &ft->tex, gl->x, gl->y, gl->w, gl->h, pen + (gl->xo + gl->w / 2) * scale,
                 top + (gl->h / 2) * scale, gl->w * scale, gl->h * scale, r, g, b, a);
        pen += gl->adv * scale;
    }
}

/* the same, turned a quarter turn anticlockwise (reads bottom to top), centred on (x, y): the pause
 * menu's AWAY / HOME watermarks */
static void text_up(Canvas *c, int f, const char *t, float x, float y, float scale, int r, int g, int b, int a)
{
    HmFont *ft = &s_font[f];
    float pen = -text_width(f, t, scale) / 2, top, hmax = 0;
    const char *q;
    for (q = t; *q; q++)                                                         /* centre the letters' band */
        if (ft->have[(unsigned char)toupper((unsigned char)*q)] && ft->g[(unsigned char)toupper((unsigned char)*q)].h > hmax)
            hmax = ft->g[(unsigned char)toupper((unsigned char)*q)].h;
    top = -hmax * scale / 2;
    for (; *t; t++) {
        unsigned ch = (unsigned char)*t;
        HmGlyph *gl;
        if (!ft->have[ch]) ch = ft->have[(unsigned char)toupper(ch)] ? (unsigned char)toupper(ch) : ' ';
        if (!ft->have[ch]) continue;
        gl = &ft->g[ch];
        if (gl->w > 0 && gl->h > 0) {
            float ox = pen + (gl->xo + gl->w / 2) * scale, oy = top + (gl->h / 2) * scale;
            blit_rot(c, &ft->tex, gl->x, gl->y, gl->w, gl->h, x + oy, y - ox, gl->h * scale, gl->w * scale, 1, r, g, b, a);
        }
        pen += gl->adv * scale;
    }
}

/* A rounded box like the pause menu's: (x0, y0)-(x1, y1) in design space, corner radius rad, a fill and
 * a thin light outline just inside the edge. Anti-aliased at any window size (the game's own frame
 * pieces are 16-pixel textures; drawn directly the boxes stay crisp at 4K). */
static void box(Canvas *c, float x0, float y0, float x1, float y1, float rad,
                int fr, int fg, int fb, int fa, int lr, int lg, int lb, int la)
{
    float px0 = SX(c, x0), py0 = SY(c, y0), px1 = SX(c, x1), py1 = SY(c, y1);
    float cx = (px0 + px1) / 2, cy = (py0 + py1) / 2, hw = (px1 - px0) / 2, hh = (py1 - py0) / 2;
    float rr = rad * c->s, lw = 1.25f * c->s;
    int X0 = (int)floorf(px0) - 1, X1 = (int)ceilf(px1) + 1, Y0 = (int)floorf(py0) - 1, Y1 = (int)ceilf(py1) + 1, x, y;
    if (lw < 1.0f) lw = 1.0f;
    if (rr > hw) rr = hw;
    if (rr > hh) rr = hh;
    if (X0 < 0) X0 = 0; if (Y0 < 0) Y0 = 0; if (X1 > c->cw) X1 = c->cw; if (Y1 > c->ch) Y1 = c->ch;
    for (y = Y0; y < Y1; y++)
        for (x = X0; x < X1; x++) {
            float qx = fabsf(x + 0.5f - cx) - (hw - rr), qy = fabsf(y + 0.5f - cy) - (hh - rr);
            float mx = qx > 0 ? qx : 0, my = qy > 0 ? qy : 0, in = qx > qy ? qx : qy;
            float d = sqrtf(mx * mx + my * my) + (in < 0 ? in : 0) - rr;           /* < 0 inside */
            float af = 0.5f - d, al = lw / 2 + 0.5f - fabsf(d + lw / 2);
            uint32_t *p = &c->px[(size_t)y * c->cw + x];
            if (af <= 0) continue;
            if (af > 1) af = 1;
            if (fa) blend(p, fr, fg, fb, (int)(fa * af));
            if (la && al > 0) blend(p, lr, lg, lb, (int)(la * (al > 1 ? 1 : al)));
        }
}

static void setup(Canvas *c, uint32_t *px, int cw, int ch)
{
    int i;
    c->px = px; c->cw = cw; c->ch = ch;
    c->s = (float)cw / 640.0f < (float)ch / 480.0f ? (float)cw / 640.0f : (float)ch / 480.0f;
    c->ox = (cw - 640.0f * c->s) / 2; c->oy = (ch - 480.0f * c->s) / 2;
    for (i = 0; i < cw * ch; i++) px[i] = 0xB4000000u;                          /* the game behind, dimmed */
}

/* the pause menu's colours (sampled from the game's own pause screen) */
#define OUTLINE 175, 178, 184, 255
#define PANEL_BLACK 0, 0, 0, 238      /* the frame between the boxes; opaque enough to hide the game's own
                                         Options screen when opened from Pause > Options */
#define SIDE_BLUE 52, 52, 240, 160
#define LIST_DARK 18, 18, 20, 200

/* The panel: black, rounded, outlined; a header row (left / right text in the title font, where the
 * pause menu has its clock and period) and, when strip is not NULL, the see-through strip under it
 * ("PAUSED BY USER 1") */
static void panel(Canvas *c, float x0, float y0, float x1, float y1, const char *left, const char *right,
                  const char *strip)
{
    float sl = 0.9f, sr = 0.7f;
    box(c, x0, y0, x1, y1, 12, PANEL_BLACK, 120, 122, 128, 255);
    if (right && right[0])                                                       /* keep the two apart */
        while (sl > 0.6f && text_width(F_TITLE, left, sl) + text_width(F_TITLE, right, sr) > x1 - x0 - 46) {
            sl -= 0.05f; sr -= 0.04f;
        }
    if (left && left[0]) text(c, F_TITLE, left, x0 + 13, y0 + 15, sl, 0, 255, 255, 255, 255);
    if (right && right[0]) text(c, F_TITLE, right, x1 - 13, y0 + 15, sr, 2, 255, 255, 255, 255);
    if (!strip) return;
    box(c, x0 + 10, y0 + 30, x1 - 10, y0 + 52, 7, 0, 0, 0, 70, OUTLINE);
    text(c, F_BOLD, strip, (x0 + x1) / 2, y0 + 41.5f, 0.6f, 1, 70, 70, 238, 255);
}

/* A and B under the panel's right edge, where the pause menu puts its A SELECT */
static void prompts(Canvas *c, float right, float y, const char *accept, const char *back)
{
    float x = right;
    if (back) {
        x -= text_width(F_ITAL, back, 0.7f);
        text(c, F_ITAL, back, x, y, 0.7f, 0, 255, 255, 255, 255);
        image(c, I_BACK, x - 14, y, 32, 32, 255, 255, 255, 255);
        x -= 44;
    }
    if (accept) {
        x -= text_width(F_ITAL, accept, 0.7f);
        text(c, F_ITAL, accept, x, y, 0.7f, 0, 255, 255, 255, 255);
        image(c, I_ACCEPT, x - 14, y, 32, 32, 255, 255, 255, 255);
    }
}

void hm_draw_confirm(uint32_t *px, int cw, int ch, const char *title, const char *const *choices, int n, int sel)
{
    Canvas c;
    int i;
    const float lh = 26.0f, y0 = -60.0f, ly0 = y0 + 30, ly1 = ly0 + 16 + lh * n, y1 = ly1 + 10;
    float w = 260.0f;
    char up[64];
    setup(&c, px, cw, ch);
    if (!hm_ready()) return;
    for (i = 0; title[i] && i < 63; i++) up[i] = (char)toupper((unsigned char)title[i]);
    up[i] = 0;
    if (text_width(F_TITLE, up, 0.9f) + 30 > w) w = text_width(F_TITLE, up, 0.9f) + 30;   /* the title fits */
    panel(&c, -w / 2, y0, w / 2, y1, up, NULL, NULL);
    box(&c, -w / 2 + 10, ly0, w / 2 - 10, ly1, 7, LIST_DARK, OUTLINE);
    for (i = 0; i < n; i++) {
        float y = ly0 + 8 + lh * (i + 0.5f);
        if (i == sel) text(&c, F_BOLD, choices[i], 0, y, 1.0f, 1, 255, 240, 0, 255);
        else text(&c, F_BOLD, choices[i], 0, y, 1.0f, 1, 255, 255, 255, 255);
    }
    prompts(&c, w / 2, y1 + 20, "SELECT", "BACK");
}

/* The settings screen in the pause menu's layout: a black panel with the title in its header, the help
 * line in the strip below it, the rows in a centred list box between two blue side panels carrying
 * the edition's name as watermarks (hitz_brand.h; "REIGNITED" / "EDITION") (where the pause menu has AWAY / HOME), and A / B under it. Each row is
 * one centred line: the label (yellow when highlighted), then its value in cyan between yellow arrows. */
void hm_draw(uint32_t *px, int cw, int ch, const HmScreen *sc)
{
    Canvas c;
    int i, first, shown;
    const float X0 = -245, X1 = 245, Y0 = -172, Y1 = 142;          /* the panel */
    const float bt = Y0 + 58, bb = Y1 - 10;                         /* the body boxes */
    const float side = 66, lx0 = X0 + 10 + side + 6, lx1 = X1 - 10 - side - 6;
    const float row_h = sc->count <= 6 ? 30.0f : 25.0f, aw = 18, gap = 6;   /* short lists: the pause list's size */
    const int rows_max = 8;
    float y0;

    setup(&c, px, cw, ch);
    if (!hm_ready()) return;

    panel(&c, X0, Y0, X1, Y1, sc->title, sc->tag, sc->help ? sc->help : "");
    for (i = 0; i < 2; i++) {                                                    /* the side panels */
        const char *const mark[2] = { hitz_caps(HITZ_EDITION), hitz_caps(HITZ_EDITION_WORD) };
        float cx = i ? X1 - 10 - side / 2 : X0 + 10 + side / 2, ms = 1.5f, mw = text_width(F_TITLE, mark[0], 1.0f);
        if (text_width(F_TITLE, mark[1], 1.0f) > mw) mw = text_width(F_TITLE, mark[1], 1.0f);   /* the longer word */
        if (mw * ms > bb - bt - 24) ms = (bb - bt - 24) / mw;                    /* both words the same size */
        box(&c, cx - side / 2, bt, cx + side / 2, bb, 7, SIDE_BLUE, OUTLINE);
        text_up(&c, F_TITLE, mark[i], cx, (bt + bb) / 2, ms, 14, 14, 92, 225);
    }
    box(&c, lx0, bt, lx1, bb, 7, LIST_DARK, OUTLINE);                           /* the list */

    shown = sc->count < rows_max ? sc->count : rows_max;
    first = sc->sel - rows_max / 2;                                             /* keep the highlight in view */
    if (first > sc->count - shown) first = sc->count - shown;
    if (first < 0) first = 0;
    {   /* rows with a value line up on one column (labels end at col, values start after the arrow), the
         * block centred in the list; rows without one (CUSTOMIZE..., EXIT GAME) centre like the pause list */
        float s = sc->count <= 6 ? 1.05f : 0.9f, lw_max = 0, vw_max = 0, col = 0;
        for (;;) {
            lw_max = vw_max = 0;
            for (i = 0; i < sc->count; i++) {
                const HmRow *r = &sc->rows[i];
                float wl = text_width(F_BOLD, r->label, s), wv;
                if (!r->value || !r->value[0]) continue;
                wv = text_width(F_BOLD, r->value, s);
                if (wl > lw_max) lw_max = wl;
                if (wv > vw_max) vw_max = wv;
            }
            if (lw_max + gap + 2 * aw + vw_max <= lx1 - lx0 - 16 || s < 0.6f) break;
            s -= 0.05f;
        }
        col = -(lw_max + gap + 2 * aw + vw_max) / 2 + lw_max;
        y0 = (bt + bb) / 2 - (shown - 1) * row_h / 2;                            /* centred, like the pause list */
        for (i = 0; i < shown; i++) {
            const HmRow *r = &sc->rows[first + i];
            int sel = first + i == sc->sel, a = r->disabled ? 110 : 255, lr = 255, lg = sel ? 240 : 255, lb = sel ? 0 : 255;
            float y = y0 + i * row_h, x;
            if (r->header) {                                                     /* a section's title, with a rule either side */
                float hs = s * 0.78f, hw = text_width(F_BOLD, r->label, hs) / 2 + 10, half = (lx1 - lx0) / 2 - 26;
                text(&c, F_BOLD, r->label, 0, y, hs, 1, 150, 190, 255, 255);
                if (half > hw + 8) {
                    box(&c, -half, y - 1, -hw, y + 1, 1, 150, 190, 255, 110, 150, 190, 255, 0);
                    box(&c, hw, y - 1, half, y + 1, 1, 150, 190, 255, 110, 150, 190, 255, 0);
                }
                continue;
            }
            if (!r->value || !r->value[0]) {
                text(&c, F_BOLD, r->label, 0, y, s, 1, lr, lg, lb, a);
                continue;
            }
            text(&c, F_BOLD, r->label, col, y, s, 2, lr, lg, lb, a);             /* yellow: the game's highlight */
            x = col + gap + aw;
            text(&c, F_BOLD, r->value, x, y, s, 0, 0, 255, 255, a);              /* values: cyan */
            if (r->arrows && sel && !r->disabled) {
                image(&c, I_ARROW, x - aw / 2 - 1, y - 1, 18, 18, 255, 240, 0, 255);
                image(&c, I_ARROW, x + text_width(F_BOLD, r->value, s) + aw / 2 + 1, y - 1, -18, 18, 255, 240, 0, 255);
            }
        }
    }
    if (first > 0)                                                               /* more above / below */
        blit(&c, &s_arrow_up, 0, 0, (float)s_arrow_up.w, (float)s_arrow_up.h, 0, bt + 7, 14, 14, 255, 240, 0, 220);
    if (first + shown < sc->count)
        blit(&c, &s_arrow_up, 0, 0, (float)s_arrow_up.w, (float)s_arrow_up.h, 0, bb - 7, 14, -14, 255, 240, 0, 220);

    prompts(&c, X1, Y1 + 20, sc->accept_text ? sc->accept_text : "SELECT", "BACK");
}

/* ---------------------------------------------------------------- the controls screen (proof of concept) */
/* a glyph (hitz_glyphs.c) centred at (cx, cy), fitted into a size x size box */
static void glyph_at(Canvas *c, int id, float cx, float cy, float size)
{
    int gw, gh;
    const uint32_t *g = hitz_glyph_px(id, &gw, &gh);
    HmImage im;
    if (!g) return;
    im.w = gw; im.h = gh; im.px = (uint32_t *)g;
    blit(c, &im, 0, 0, (float)gw, (float)gh, cx, cy, size, size, 255, 255, 255, 255);
}

/* a prompt: glyph then word, starting at x; returns where the next one starts */
static float prompt_at(Canvas *c, int id, const char *word, float x, float y)
{
    glyph_at(c, id, x + 12, y, 30);
    text(c, F_ITAL, word, x + 26, y, 0.66f, 0, 255, 255, 255, 255);
    return x + 26 + text_width(F_ITAL, word, 0.66f) + 18;
}

static void controls_side(const Canvas *cp, int side, const HmControls *cs)
{
    Canvas c = *cp;
    int i;
    if (side == 0) {   /* the buttons: their glyph, then what each does with and without the puck */
        const float c3 = -264, c1 = -240, c2 = -114, top = -90, step = 35;   /* glyph first, as the game lays it out */
        box(&c, -296, -150, 36, 170, 12, PANEL_BLACK, 120, 122, 128, 255);
        box(&c, -286, -140, 26, -116, 7, 0, 0, 0, 70, OUTLINE);
        text(&c, F_BOLD, "WITH PUCK", c1, -128, 0.62f, 0, 255, 240, 0, 255);
        text(&c, F_BOLD, "WITHOUT PUCK", c2, -128, 0.62f, 0, 255, 240, 0, 255);
        box(&c, -286, -110, 26, 160, 7, LIST_DARK, OUTLINE);
        if (cs->help) {                              /* LB: how it works */
            static const char *const help[] = {
                "HIGHLIGHT AN ACTION AND PRESS A,", "THEN PRESS THE BUTTON YOU WANT", "FOR IT: THE TWO BUTTONS SWAP.", "",
                "THE D-PAD CANCELS.", "Y PUTS THIS CONTROLLER BACK", "TO THE DEFAULT BUTTONS.", "",
                "LT / RT CHOOSE THE CONTROLLER.", "", "NEW BUTTONS WORK IN MATCHES;", "MENUS KEEP A AND B." };
            for (i = 0; i < (int)(sizeof help / sizeof help[0]); i++)
                text(&c, F_BOLD, help[i], -125, -92 + i * 20.5f, 0.6f, 1, 255, 255, 255, 255);
        } else for (i = 0; i < cs->rows; i++) {
            float y = top + i * step;
            int sel = i == cs->sel && cs->focus == 0, wait = i == cs->waiting;
            if (wait) {
                int a = 60 + cs->pulse * 150 / 255;
                box(&c, -281, y - 15, 21, y + 15, 6, 255, 240, 0, a / 3, 255, 240, 0, a);
            } else if (sel) box(&c, -281, y - 15, 21, y + 15, 6, 255, 240, 0, 34, 255, 240, 0, 210);
            else if (i == cs->sel) box(&c, -281, y - 15, 21, y + 15, 6, 0, 0, 0, 0, 120, 122, 128, 160);
            text(&c, F_BOLD, cs->with_puck[i], c1, y, 0.66f, 0, 255, sel || wait ? 240 : 255, sel || wait ? 0 : 255, 255);
            text(&c, F_BOLD, cs->without_puck[i], c2, y, 0.66f, 0, 0, 240, 255, 255);
            if (wait) text(&c, F_BOLD, "?", c3, y, 0.9f, 1, 255, 240, 0, 120 + cs->pulse / 2);
            else glyph_at(&c, cs->glyph[i], c3, y, 30);
        }
        if (cs->waiting >= 0)
            text(&c, F_ITAL, "PRESS A BUTTON  -  D-PAD CANCELS", -290, 188, 0.58f, 0, 255, 240, 0, 255);
        else {
            float x = -292;
            if (!cs->help) x = prompt_at(&c, HG_A, cs->focus ? "SELECT" : "REMAP", x, 188);
            if (!cs->help && !cs->focus) x = prompt_at(&c, HG_Y, "RESET", x, 188);
            prompt_at(&c, HG_LB, cs->help ? "CLOSE HELP" : "HELP", x, 188);
        }
    } else {           /* the pad being set up */
        static const char *const items[3] = { "VIBRATION:", "APPLY TO ALL PADS", "RESET TO DEFAULTS" };
        box(&c, 48, -118, 306, 170, 12, PANEL_BLACK, 120, 122, 128, 255);
        text(&c, F_TITLE, cs->pad, 62, -100, 0.9f, 0, 255, 255, 255, 255);
        glyph_at(&c, HG_LT, 254, -100, 26);
        glyph_at(&c, HG_RT, 284, -100, 26);
        box(&c, 58, -84, 296, -62, 7, 0, 0, 0, 70, OUTLINE);
        text(&c, F_BOLD, cs->device, 177, -73, 0.6f, 1, 70, 70, 238, 255);
        box(&c, 58, -54, 296, 160, 7, LIST_DARK, OUTLINE);
        text(&c, F_BOLD, "LAYOUT:", 72, -30, 0.66f, 0, 255, 255, 255, 255);
        text(&c, F_BOLD, cs->custom ? "CUSTOM" : "DEFAULT", 196, -30, 0.66f, 0, 0, 240, 255, 255);
        for (i = 0; i < 3; i++) {
            float y = 8 + i * 32;
            int sel = cs->focus == 1 && cs->side_sel == i;
            if (sel) box(&c, 64, y - 14, 290, y + 14, 6, 255, 240, 0, 34, 255, 240, 0, 210);
            text(&c, F_BOLD, items[i], 72, y, 0.66f, 0, 255, sel ? 240 : 255, sel ? 0 : 255, 255);
            if (i == 0) text(&c, F_BOLD, cs->vibration ? "ON" : "OFF", 196, y, 0.66f, 0, 0, 240, 255, 255);
        }
        if (cs->note) text(&c, F_ITAL, cs->note, 177, 138, 0.6f, 1, 255, 240, 0, 255);
        else if (!cs->focus) text(&c, F_ITAL, "D-PAD RIGHT TO SELECT", 177, 138, 0.55f, 1, 225, 230, 240, 255);
        prompt_at(&c, HG_B, "BACK", 300 - 26 - text_width(F_ITAL, "BACK", 0.66f) - 4, 188);
    }
}

/* one side into its own buffer (the in-game screen slides these into the frame) */
void hm_controls_region(uint32_t *px, int pw, int ph, float s, float x0, float y0, int side, const HmControls *cs)
{
    Canvas c;
    memset(px, 0, (size_t)pw * ph * 4);
    if (!hm_ready()) return;
    c.px = px; c.cw = pw; c.ch = ph; c.s = s;
    c.ox = -(x0 + 320.0f) * s; c.oy = -(y0 + 240.0f) * s;
    controls_side(&c, side, cs);
}

/* the whole screen over the dimmed game, with the game's own "controllers" title (Reignited Options) */
void hm_draw_controls(uint32_t *px, int cw, int ch, const HmControls *cs)
{
    Canvas c;
    setup(&c, px, cw, ch);
    if (!hm_ready()) return;
    text(&c, F_TITLE, "controllers", 160, -184, 1.1f, 1, 255, 255, 255, 255);
    controls_side(&c, 0, cs);
    controls_side(&c, 1, cs);
}
