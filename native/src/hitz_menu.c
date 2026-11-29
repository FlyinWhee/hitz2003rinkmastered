/* The recomp's settings screen drawn the way NHL Hitz 2003 draws its own option screens.
 *
 * Everything on it comes from the game's front-end files, read once from the disc (or mod/patch)
 * copy: the fonts in FE\fonts.cmn (TITLE_18, MED_BOLD_16, MED_ITAL_15: glyph tables + DXT3 atlases)
 * and the frame pieces, arrows and button icons in FE\images.cmn. The layout follows the game's
 * Display Options package (options_display.fng): a 640x480 design space centred on the screen, a
 * black panel with bevelled sides and folder strips, labels in white, values in cyan between yellow
 * arrows, the highlighted row in yellow, and an A / B help bar under the frame.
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

extern BOOL xbox_translate_path(const char *xbox_path, WCHAR *host_path_buf, DWORD buf_size);

typedef struct { int w, h; uint32_t *px; } HmImage;      /* straight-alpha 0xAARRGGBB */
typedef struct { float x, y, w, h, adv, xo, yo; } HmGlyph;
typedef struct { HmImage tex; HmGlyph g[256]; int have[256]; float line; } HmFont;

enum { F_TITLE, F_BOLD, F_ITAL, F_COUNT };
enum { I_SIDE, I_TOPF_OUT, I_TOPF_MID, I_BOTF_OUT, I_BOTF_MID, I_TVERT, I_TTOP, I_TBOT, I_ARROW, I_ACCEPT, I_BACK,
       I_COUNT };
static const char *const k_font_names[F_COUNT] = { "title_18.tga", "med_bold_16.tga", "med_ital_15.tga" };
static const char *const k_img_names[I_COUNT] = {
    "main_side.tga", "main_top_folder_outer.tga", "main_top_folder_middle.tga", "main_bot_folder_outer.tga",
    "main_bot_folder_mid.tga", "main_t_vertical.tga", "main_t_top_2.tga", "main_t_bottom.tga", "arrow_32.tga",
    "accept_button.tga", "back_button.tga" };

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
 * negative w / h mirror it, like the game's sizes do. Bilinear, tinted by (tr, tg, tb, ta). */
static void blit(Canvas *c, const HmImage *img, float sx, float sy, float sw, float sh,
                 float cx, float cy, float w, float h, int tr, int tg, int tb, int ta)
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
            fx = sx + u * sw - 0.5f; fy = sy + v * sh - 0.5f;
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

/* The frame of options_display.fng around a panel centred at (fx, fy), w x h. The numbers are the
 * package's own (its 520x260 panel is centred at (0, -6)): MAIN_SIDE bars at +-258, the folder strips
 * 4 above / 6 below the panel, the outer folder pieces at +-250 / +-258, and the T divider's caps
 * 3 inside the top and 1 inside the bottom with a black patch hiding the bottom strip's edge under it. */
static void frame(Canvas *c, float fx, float fy, float w, float h, float divider)
{
    float l = fx - w / 2, r = fx + w / 2, t = fy - h / 2, b = fy + h / 2;
    fill(c, l, t, r, b, 0, 0, 0, 236);                                         /* polygon_black (200 in the game; the pause list is behind ours) */
    image(c, I_SIDE, l + 2, fy + 1, 16, h - 20, 255, 255, 255, 255);           /* MAIN_SIDE x2 */
    image(c, I_SIDE, r - 2, fy + 1, -16, h - 20, 255, 255, 255, 255);
    image(c, I_TOPF_MID, fx, t - 4, w - 40, 32, 255, 255, 255, 255);          /* top folder strip */
    image(c, I_TOPF_OUT, l + 10, t - 4, 32, 32, 255, 255, 255, 255);
    image(c, I_TOPF_OUT, r - 10, t - 4, -32, 32, 255, 255, 255, 255);
    image(c, I_BOTF_MID, fx, b + 6, w - 20, 32, 255, 255, 255, 255);          /* bottom folder strip */
    image(c, I_BOTF_OUT, l + 2, b + 6, -16, 32, 255, 255, 255, 255);
    image(c, I_BOTF_OUT, r - 2, b + 6, 16, 32, 255, 255, 255, 255);
    if (divider > -1000) {                                                    /* the T divider */
        image(c, I_TVERT, divider, fy, 32, h + 10, 255, 255, 255, 255);
        image(c, I_TTOP, divider, t + 3, 32, 16, 255, 255, 255, 255);
        image(c, I_TBOT, divider, b - 1, 32, 16, 255, 255, 255, 255);
        fill(c, divider - 16, b + 2, divider + 16, b + 14, 0, 0, 0, 255);   /* polygon_black(1657) */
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

/* the help bar: a dark band over the game's own prompts (the pause list keeps drawing its SELECT /
 * BACK there), then ours where Display Options puts them */
static void prompts(Canvas *c, const char *accept, const char *back)
{
    fill(c, -320, 158, 320, 196, 0, 0, 0, 150);
    fill(c, -320, 162, 320, 192, 0, 0, 0, 120);
    if (accept) {
        image(c, I_ACCEPT, -112, 175, 32, 32, 255, 255, 255, 255);
        text(c, F_ITAL, accept, -94, 175, 0.7f, 0, 255, 255, 255, 255);
    }
    if (back) {
        image(c, I_BACK, 163, 175, 32, 32, 255, 255, 255, 255);
        text(c, F_ITAL, back, 181, 175, 0.7f, 0, 255, 255, 255, 255);
    }
}

void hm_draw_confirm(uint32_t *px, int cw, int ch, const char *title, const char *const *choices, int n, int sel)
{
    Canvas c;
    int i;
    const float fy = -6.0f, ph = 30.0f + 28.0f * n;
    setup(&c, px, cw, ch);
    if (!hm_ready()) return;
    frame(&c, 0, fy, 300, ph, -10000);
    text(&c, F_TITLE, title, 0, fy - ph / 2 - 30, 1.0f, 1, 255, 255, 255, 255);
    for (i = 0; i < n; i++) {
        float y = fy - (n - 1) * 14.0f + i * 28.0f;
        if (i == sel) {
            text(&c, F_BOLD, choices[i], 0, y, 1.0f, 1, 255, 240, 0, 255);
            image(&c, I_ARROW, -70, y - 1, -22, 22, 255, 240, 0, 255);       /* pointing at the choice */
            image(&c, I_ARROW, 70, y - 1, 22, 22, 255, 240, 0, 255);
        } else text(&c, F_BOLD, choices[i], 0, y, 1.0f, 1, 255, 255, 255, 255);
    }
    prompts(&c, "SELECT", "BACK");
}

void hm_draw(uint32_t *px, int cw, int ch, const HmScreen *sc)
{
    Canvas c;
    int i, first, shown;
    const float row_h = 25.0f, label_x = -40.0f, val_x = 121.0f, arrow_l = -5.0f, arrow_r = 247.0f;
    const float fx = 0.0f, fy = -6.0f, pw = 520.0f, ph = 260.0f, divider = -18.0f;
    const int rows_max = 8;
    float y0;

    setup(&c, px, cw, ch);
    if (!hm_ready()) return;

    frame(&c, fx, fy, pw, ph, divider);
    text(&c, F_TITLE, sc->title, fx, fy - ph / 2 - 30, 1.0f, 1, 255, 255, 255, 255);

    shown = sc->count < rows_max ? sc->count : rows_max;
    first = sc->sel - rows_max / 2;                                             /* keep the highlight in view */
    if (first > sc->count - shown) first = sc->count - shown;
    if (first < 0) first = 0;
    y0 = -89.0f;                                                                /* the game's first row */
    for (i = 0; i < shown; i++) {
        const HmRow *r = &sc->rows[first + i];
        int sel = first + i == sc->sel, a = r->disabled ? 110 : 255;
        float y = y0 + i * row_h;
        if (sel) text(&c, F_BOLD, r->label, label_x, y, 0.9f, 2, 255, 240, 0, a);   /* the game's highlight */
        else text(&c, F_BOLD, r->label, label_x, y, 0.9f, 2, 255, 255, 255, a);
        text(&c, F_BOLD, r->value, val_x, y, 0.9f, 1, 0, 255, 255, a);             /* values: cyan */
        if (sel && r->arrows && !r->disabled) {
            image(&c, I_ARROW, arrow_l, y - 1, 22, 22, 255, 240, 0, 255);
            image(&c, I_ARROW, arrow_r, y - 1, -22, 22, 255, 240, 0, 255);
        }
    }
    if (first > 0)                                                               /* more above / below */
        blit(&c, &s_arrow_up, 0, 0, (float)s_arrow_up.w, (float)s_arrow_up.h, val_x, y0 - row_h * 0.75f, 16, 16, 255, 240, 0, 200);
    if (first + shown < sc->count)
        blit(&c, &s_arrow_up, 0, 0, (float)s_arrow_up.w, (float)s_arrow_up.h, val_x, y0 + (shown - 0.25f) * row_h, 16, -16, 255, 240, 0, 200);

    if (sc->help && sc->help[0])                                                  /* in the bottom folder strip */
        text(&c, F_ITAL, sc->help, fx, fy + ph / 2 + 6, 0.62f, 1, 225, 230, 240, 255);

    prompts(&c, sc->accept_text ? sc->accept_text : "SELECT", "BACK");
}
