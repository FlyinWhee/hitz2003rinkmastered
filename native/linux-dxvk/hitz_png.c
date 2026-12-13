/* Linux (DXVK-native) build: a small PNG decoder in place of Windows' WIC, for the button glyphs
 * (hitz_glyphs.c) and the texture packs (backend_d3d11.c). Output matches what WIC gave those files:
 * 32bpp BGRA, straight alpha, top row first, as one uint32_t per pixel (0xAARRGGBB).
 *
 * Supported: colour types 0 (grey), 2 (RGB), 3 (palette, with tRNS), 4 (grey + alpha), 6 (RGBA);
 * bit depths 1/2/4/8 for grey and palette, 8 and 16 otherwise; not interlaced (Adam7 returns NULL). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- inflate (RFC 1950 zlib wrapper around RFC 1951) ------------------------------------------- */
typedef struct { const uint8_t *p; size_t n, pos; uint32_t bit, cnt; } Bits;
static int getbit(Bits *b)
{
    if (!b->cnt) { if (b->pos >= b->n) return -1; b->bit = b->p[b->pos++]; b->cnt = 8; }
    { int v = (int)(b->bit & 1); b->bit >>= 1; b->cnt--; return v; }
}
static int getbits(Bits *b, int k)
{
    int v = 0, i;
    for (i = 0; i < k; i++) { int x = getbit(b); if (x < 0) return -1; v |= x << i; }
    return v;
}
typedef struct { uint16_t count[16], sym[320]; } Huff;
static int build(Huff *h, const uint8_t *len, int n)
{
    int off[16], i, left = 1;
    memset(h->count, 0, sizeof h->count);
    for (i = 0; i < n; i++) h->count[len[i]]++;
    h->count[0] = 0;
    for (i = 1; i < 16; i++) { left <<= 1; left -= h->count[i]; if (left < 0) return -1; }
    off[1] = 0;
    for (i = 1; i < 15; i++) off[i + 1] = off[i] + h->count[i];
    for (i = 0; i < n; i++) if (len[i]) h->sym[off[len[i]]++] = (uint16_t)i;
    return 0;
}
static int decode(Bits *b, const Huff *h)
{
    int code = 0, first = 0, index = 0, l;
    for (l = 1; l < 16; l++) {
        int x = getbit(b); if (x < 0) return -1;
        code |= x;
        { int c = h->count[l]; if (code - c < first) return h->sym[index + (code - first)]; index += c; first += c; }
        first <<= 1; code <<= 1;
    }
    return -1;
}
typedef struct { uint8_t *d; size_t n, cap; } Out;
static int put(Out *o, uint8_t c)
{
    if (o->n == o->cap) {
        size_t nc = o->cap ? o->cap * 2 : 65536; uint8_t *nd = (uint8_t *)realloc(o->d, nc);
        if (!nd) return -1;
        o->d = nd; o->cap = nc;
    }
    o->d[o->n++] = c;
    return 0;
}
static const uint16_t LBASE[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
static const uint8_t  LEXT[29]  = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
static const uint16_t DBASE[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
static const uint8_t  DEXT[30]  = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
static int codes(Bits *b, Out *o, const Huff *lh, const Huff *dh)
{
    for (;;) {
        int s = decode(b, lh);
        if (s < 0) return -1;
        if (s < 256) { if (put(o, (uint8_t)s)) return -1; continue; }
        if (s == 256) return 0;
        s -= 257;
        if (s >= 29) return -1;
        {
            int e = getbits(b, LEXT[s]), len, ds, de; size_t dist, i;
            if (e < 0) return -1;
            len = LBASE[s] + e;
            ds = decode(b, dh); if (ds < 0 || ds >= 30) return -1;
            de = getbits(b, DEXT[ds]); if (de < 0) return -1;
            dist = (size_t)DBASE[ds] + (size_t)de;
            if (dist > o->n) return -1;
            for (i = 0; i < (size_t)len; i++) if (put(o, o->d[o->n - dist])) return -1;
        }
    }
}
static int zinflate(const uint8_t *in, size_t n, Out *o)
{
    Bits b = { in + 2, n > 2 ? n - 2 : 0, 0, 0, 0 };   /* the 2-byte zlib header; the Adler-32 is not checked */
    int last;
    if (n < 2 || (in[0] & 15) != 8) return -1;
    do {
        int type;
        last = getbit(&b); type = getbits(&b, 2);
        if (last < 0 || type < 0) return -1;
        if (type == 0) {                                   /* stored */
            unsigned len;
            b.cnt = 0;
            if (b.pos + 4 > b.n) return -1;
            len = b.p[b.pos] | b.p[b.pos + 1] << 8; b.pos += 4;
            if (b.pos + len > b.n) return -1;
            while (len--) if (put(o, b.p[b.pos++])) return -1;
        } else if (type == 1) {                            /* fixed codes */
            static Huff lh, dh; static int ready;
            if (!ready) {
                uint8_t l[288]; int i;
                for (i = 0; i < 144; i++) l[i] = 8;
                for (; i < 256; i++) l[i] = 9;
                for (; i < 280; i++) l[i] = 7;
                for (; i < 288; i++) l[i] = 8;
                build(&lh, l, 288);
                for (i = 0; i < 30; i++) l[i] = 5;
                build(&dh, l, 30);
                ready = 1;
            }
            if (codes(&b, o, &lh, &dh)) return -1;
        } else if (type == 2) {                            /* dynamic codes */
            static const uint8_t ORD[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
            uint8_t l[320]; Huff lh, dh, ch; int nl, nd, nc, i;
            nl = getbits(&b, 5) + 257; nd = getbits(&b, 5) + 1; nc = getbits(&b, 4) + 4;
            if (nl > 286 || nd > 30) return -1;
            memset(l, 0, sizeof l);
            for (i = 0; i < nc; i++) { int v = getbits(&b, 3); if (v < 0) return -1; l[ORD[i]] = (uint8_t)v; }
            if (build(&ch, l, 19)) return -1;
            for (i = 0; i < nl + nd; ) {
                int s = decode(&b, &ch), rep, v = 0;
                if (s < 0) return -1;
                if (s < 16) { l[i++] = (uint8_t)s; continue; }
                if (s == 16) { if (!i) return -1; v = l[i - 1]; rep = 3 + getbits(&b, 2); }
                else if (s == 17) rep = 3 + getbits(&b, 3);
                else rep = 11 + getbits(&b, 7);
                if (i + rep > nl + nd) return -1;
                while (rep--) l[i++] = (uint8_t)v;
            }
            if (build(&lh, l, nl) < 0 || build(&dh, l + nl, nd) < 0) return -1;
            if (codes(&b, o, &lh, &dh)) return -1;
        } else return -1;
    } while (!last);
    return 0;
}

/* ---- PNG ---------------------------------------------------------------------------------- */
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static int paeth(int a, int b, int c)
{
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return (pa <= pb && pa <= pc) ? a : (pb <= pc) ? b : c;
}

uint32_t *hitz_png_decode(const unsigned char *png, size_t size, int *w, int *h)
{
    static const uint8_t SIG[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    uint32_t W = 0, H = 0, pal[256]; int depth = 0, ctype = -1, interlace = 0, chans, bpp, have_trns = 0;
    uint16_t trns_key[3] = {0, 0, 0};
    uint8_t *idat = NULL; size_t idat_n = 0, pos = 8, stride, y;
    Out raw = {0};
    uint32_t *px = NULL;
    int i;
    for (i = 0; i < 256; i++) pal[i] = 0xFF000000u;
    if (size < 8 || memcmp(png, SIG, 8)) return NULL;
    while (pos + 8 <= size) {
        uint32_t len = be32(png + pos); const uint8_t *type = png + pos + 4, *d = png + pos + 8;
        if (pos + 12 + (size_t)len > size) break;
        if (!memcmp(type, "IHDR", 4) && len >= 13) {
            W = be32(d); H = be32(d + 4); depth = d[8]; ctype = d[9]; interlace = d[12];
        } else if (!memcmp(type, "PLTE", 4)) {
            for (i = 0; i < (int)(len / 3) && i < 256; i++) pal[i] = 0xFF000000u | (uint32_t)d[i*3] << 16 | (uint32_t)d[i*3+1] << 8 | d[i*3+2];
        } else if (!memcmp(type, "tRNS", 4)) {
            have_trns = 1;
            if (ctype == 3) for (i = 0; i < (int)len && i < 256; i++) pal[i] = (pal[i] & 0xFFFFFFu) | (uint32_t)d[i] << 24;
            else if (ctype == 0 && len >= 2) trns_key[0] = (uint16_t)(d[0] << 8 | d[1]);
            else if (ctype == 2 && len >= 6) for (i = 0; i < 3; i++) trns_key[i] = (uint16_t)(d[i*2] << 8 | d[i*2+1]);
        } else if (!memcmp(type, "IDAT", 4)) {
            uint8_t *nb = (uint8_t *)realloc(idat, idat_n + len);
            if (!nb) goto fail;
            idat = nb; memcpy(idat + idat_n, d, len); idat_n += len;
        } else if (!memcmp(type, "IEND", 4)) break;
        pos += 12 + (size_t)len;
    }
    if (!W || !H || W > 8192 || H > 8192 || interlace || !idat) goto fail;
    chans = ctype == 0 ? 1 : ctype == 2 ? 3 : ctype == 3 ? 1 : ctype == 4 ? 2 : ctype == 6 ? 4 : 0;
    if (!chans || !(depth == 1 || depth == 2 || depth == 4 || depth == 8 || depth == 16)) goto fail;
    if (depth < 8 && ctype != 0 && ctype != 3) goto fail;
    if (zinflate(idat, idat_n, &raw)) goto fail;
    stride = ((size_t)W * chans * depth + 7) / 8;
    bpp = (chans * depth + 7) / 8;
    if (raw.n < (stride + 1) * H) goto fail;
    for (y = 0; y < H; y++) {                              /* undo the row filters in place */
        uint8_t *row = raw.d + y * (stride + 1), *cur = row + 1, *prev = y ? row - stride : NULL;
        size_t x;
        for (x = 0; x < stride; x++) {
            int a = x >= (size_t)bpp ? cur[x - bpp] : 0, b = prev ? prev[x] : 0, c = (prev && x >= (size_t)bpp) ? prev[x - bpp] : 0;
            switch (row[0]) {
            case 1: cur[x] = (uint8_t)(cur[x] + a); break;
            case 2: cur[x] = (uint8_t)(cur[x] + b); break;
            case 3: cur[x] = (uint8_t)(cur[x] + ((a + b) >> 1)); break;
            case 4: cur[x] = (uint8_t)(cur[x] + paeth(a, b, c)); break;
            default: break;
            }
        }
    }
    px = (uint32_t *)malloc((size_t)W * H * 4);
    if (!px) goto fail;
    for (y = 0; y < H; y++) {
        const uint8_t *s = raw.d + y * (stride + 1) + 1;
        uint32_t x;
        for (x = 0; x < W; x++) {
            uint32_t r, g, b, a = 255, v;
            if (depth < 8) {
                int per = 8 / depth, sh = (per - 1 - (int)(x % (uint32_t)per)) * depth;
                v = (uint32_t)(s[x / (uint32_t)per] >> sh) & ((1u << depth) - 1);
                if (ctype == 3) { px[y * W + x] = pal[v]; continue; }
                if (have_trns && v == trns_key[0]) a = 0;
                v = v * 255 / ((1u << depth) - 1); r = g = b = v;
            } else {
                int k = depth / 8;                          /* 16-bit: the high byte */
                const uint8_t *q = s + (size_t)x * chans * k;
                if (ctype == 3) { px[y * W + x] = pal[q[0]]; continue; }
                if (ctype == 0 || ctype == 4) {
                    r = g = b = q[0];
                    if (ctype == 4) a = q[k];
                    else if (have_trns && (uint32_t)(k == 2 ? (q[0] << 8 | q[1]) : q[0]) == trns_key[0]) a = 0;
                } else {
                    r = q[0]; g = q[k]; b = q[2 * k];
                    if (ctype == 6) a = q[3 * k];
                    else if (have_trns && (k == 2 ? (uint32_t)(q[0] << 8 | q[1]) : r) == trns_key[0] &&
                             (k == 2 ? (uint32_t)(q[2] << 8 | q[3]) : g) == trns_key[1] &&
                             (k == 2 ? (uint32_t)(q[4] << 8 | q[5]) : b) == trns_key[2]) a = 0;
                }
            }
            px[y * W + x] = a << 24 | r << 16 | g << 8 | b;
        }
    }
    free(raw.d); free(idat);
    *w = (int)W; *h = (int)H;
    return px;
fail:
    free(raw.d); free(idat); free(px);
    return NULL;
}

uint32_t *hitz_png_load(const char *path, int *w, int *h)
{
    FILE *f = fopen(path, "rb");
    unsigned char *b; long n; uint32_t *px;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n <= 0 || !(b = (unsigned char *)malloc((size_t)n))) { fclose(f); return NULL; }
    if (fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); fclose(f); return NULL; }
    fclose(f);
    px = hitz_png_decode(b, (size_t)n, w, h);
    free(b);
    return px;
}
