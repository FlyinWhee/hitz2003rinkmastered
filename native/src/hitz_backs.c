/* The name and number on a player's back, moved per team; and the sleeve-number test.
 *
 * In a match the game builds each player's back on the CPU (docs/MOD_FORMATS.md "Names and numbers on
 * the back"): sub_00149A40 (the number) and sub_00149B30 (the name) work out where each glyph goes and
 * sub_00149950 stamps one: ecx = x, the stack's second argument = y (y counts up from the hem, as
 * worn), eax = its glyph record. Entry hooks (recomp_manual.c) move each glyph by the mod's
 * textures\uniforms\backs.ini, written by the Studio (jerseys.py backs_ini; the same rule as its
 * preview, jerseys.back_layout):
 *
 *   [<art>_<h|a>]      the game's texture names, e.g. [col_h]
 *   num_x / num_y      px (y up)        name_x / name_y
 *   num_gap            the digits' gap (game 4): e = gap - 4, the first digit e/2 left, the second e - e/2 right
 *   name_gap           each step's gap (game 1): e = gap - 1 more per character, the name -(e x its characters
 *                      in the letter table)/2 (rounded down) to stay centred
 *
 * A team is recognised by its texture's name hash (the loader's: h = h * 33 + c, from -1, upper case
 * lowered) among the first words of the slot's numbers / letters record. The first calls are logged
 * ([BACKS]) so a capture can confirm it.
 *
 * Sleeve numbers (docs/MOD_FORMATS.md; jerseys.py "numbers on the arms"): the skater models' NUMBER_10 /
 * NUMBER_01 parts (two quads on each upper arm, the tens and the ones) have no texture and are skipped
 * by the model draw (sub_0001CD90 / sub_0001C480: a part whose material has bit 0 at +4 set is not
 * drawn). For a team with arm=1 in backs.ini:
 *   - its back (<art>_<s>BAK) is ARM_BACK_H rows tall, not 256 (the Studio adds rows, the bundle patch
 *     takes them: hitz_jersey_patch.c). The back is a linear texture, its texture coordinates in texels,
 *     and the stamp counts rows from the start of its memory (its x is mirrored across the width): the
 *     rows below change nothing of the back. They hold the arm window, cols 1..38, rows 257..288 (38 x 32
 *     texels, ~12 x 10 cm at the jersey's own ~3.2 texels a cm), clear round it;
 *   - when its number is stamped (sub_00149A40 enter), its sleeve number is stamped into the window too,
 *     with the game's own stamp (sub_00149950), digit by digit from the arm digits the Studio drew into
 *     its digits texture (digit d at x = 38 d + 1, y = 200, arm_h tall, arm_w[d] wide). Seen from outside
 *     the arm reads a (0 at the tens' outer edge .. 38 at the ones') by b (0 at the top .. 32), the
 *     window holding it turned half round (col 38 - a, row 288 - b) as the stamp turns glyphs: a digit
 *     at (a, b) is stamped at x = 217 + a, y = 289 - b - h;
 *   - each skater instance whose back it is (the "numbers" material's texture: the stamp's
 *     destination) gets both arm parts drawn with that texture, the arm quads' texture coordinates
 *     pointing at the window (u = 39 - a, v = 289 - b; the two quads share their middle edge, so each
 *     arm shows one stretch of texture: the whole number).
 * Glyph boxes (jerseys.py glyph_layout): a team drawn from a font file has boxes of its own, as wide as each
 * glyph, its letters name_h tall (num_h / num_box, name_h / name_box: "code x0 y0 x1 y1" texels); before
 * its number / name is laid out they are written into the font's glyph table (tab_apply), so the game
 * centres and spaces them itself. A name wider than name_fit (each character's width + name_gap) takes
 * the condensed letters (name_cond) instead: they live in the digits texture (no texture grows: a taller
 * letters texture crashed the match's loader), so for that name the letters' font points at the digits'
 * texture ([font] = the number font's), put back at the next number / name.
 * RECOMP_BACKS_TRACE=1 logs the model materials and the arm vertices. */
#if defined(_WIN32) || defined(HITZ_LINUX)
#include <windows.h>
#include "hitz_defaults.h"
#include "hitz_home.h"   /* the data folder: %LOCALAPPDATA% or a portable install */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern ptrdiff_t g_xbox_mem_offset;
#define GM8(a)  (*(volatile uint8_t  *)((uintptr_t)g_xbox_mem_offset + (uint32_t)(a)))
#define GM16(a) (*(volatile uint16_t *)((uintptr_t)g_xbox_mem_offset + (uint32_t)(a)))
#define GM32(a) (*(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + (uint32_t)(a)))
#define GUEST_OK(a) ((a) >= 0x10000u && (a) < 0x4000000u)

typedef struct { int h, n; uint8_t code[64]; int16_t box[64][4], adv[64]; } GTab;   /* glyph boxes, texels; steps */

typedef struct {
    char key[24]; uint32_t h09, haz; int num_x, num_y, num_gap, name_x, name_y, name_gap;
    int arm, arm_h, arm_w[10], arm_gap, arm_x, arm_y;
    GTab num, name, cond; int name_fit;
} Back;

extern __declspec(thread) uint32_t g_eax, g_ebx, g_ecx, g_edx, g_esi, g_edi, g_ebp, g_esp;
extern void sub_00149950(void);         /* stamp one glyph: ecx x, eax its record, esi the font; (dest, y) */
extern void sub_00022CD0(void);         /* copy a rect: ecx dest; (src, sx, sy, dx, dy, w, h), ret 28 */

#define ARM_A 38                        /* the arm window: texels along the patch */
#define ARM_B 32                        /* down it */
#define ARM_CELL_Y 200                  /* the arm digits' row in the digits texture */
#define ARM_BACK_H 290                  /* the back's height with the window */
static uint32_t s_armtex[64];           /* the backs stamped with sleeve numbers (their textures) */
static int s_narmtex;
static int s_armok;                     /* -1: a skater's arm vertices were not where expected (stopped) */
static int s_refits;                    /* backs copied again (logged) */
static void armtex_drop(uint32_t dest);

/* SLEEVE NUMBERS ([display] sleeve_numbers, the in-game menu; off in the Original presentation): off,
 * the arm quads go back to having no texture (skipped, as the game shipped). The window is stamped
 * all the same, so switching on in a match shows them at once. */
static int s_sleeves = -1;
void hitz_backs_set_sleeves(int on) { s_sleeves = on ? 1 : 0; }
static int sleeves_on(void)
{
    if (s_sleeves < 0) {
        char ini[MAX_PATH];
        DWORD n = hitz_base_a(ini, MAX_PATH);
        s_sleeves = 1;
        if (n && n < MAX_PATH - 40) {
            strcat(ini, "\\NHLHitz2003\\settings.ini");
            s_sleeves = (int)GetPrivateProfileIntA("display", "sleeve_numbers", ENH_SLEEVES, ini) != 0;
        }
    }
    return s_sleeves;
}

static Back *s_backs;
static int s_nbacks, s_loaded, s_trace, s_logged;
static const Back *s_cur;               /* the team whose number / name is being stamped */
static int s_mode;                       /* 1 the number, 2 the name */
static int s_digits;                     /* the number's digit count */
static int s_letter, s_nletters, s_shift0, s_e;
static int s_pos[64];                    /* the name: each stamped letter's index in the string */

static uint32_t name_hash(const char *s)
{
    uint32_t h = 0xFFFFFFFFu;
    for (; *s; s++) {
        int c = (unsigned char)*s;
        if (c >= 'A' && c <= 'Z') c += 32;
        h = h * 33u + (uint32_t)(int32_t)(int8_t)c;
    }
    return h;
}

/* "code x0 y0 x1 y1 step,..." (backs.ini num_box / name_box / name_cond; the step, the glyph's width in
 * the table: the box's width but a slanted font's lean, which it overhangs: the stamp copies the box,
 * u0..u1, and never reads the width) */
static void tab_load(GTab *t, const WCHAR *sec, const WCHAR *key, int h, const WCHAR *ini)
{
    static WCHAR buf[4096];
    WCHAR *q;
    t->n = 0; t->h = h;
    GetPrivateProfileStringW(sec, key, L"", buf, 4096, ini);
    for (q = buf; *q && t->n < 64;) {
        long v[6];
        int k;
        for (k = 0; k < 6; k++) {
            WCHAR *e;
            while (*q == L' ') q++;
            if (*q == L',' || !*q) break;
            v[k] = wcstol(q, &e, 10);
            if (e == q) break;
            q = e;
        }
        if (k < 5) break;
        if (k == 5) v[5] = v[3] - v[1];
        if (v[0] > 0 && v[0] < 256 && v[3] > v[1] && v[4] > v[2] && v[5] > 0) {
            t->code[t->n] = (uint8_t)v[0];
            t->box[t->n][0] = (int16_t)v[1]; t->box[t->n][1] = (int16_t)v[2];
            t->box[t->n][2] = (int16_t)v[3]; t->box[t->n][3] = (int16_t)v[4];
            t->adv[t->n] = (int16_t)v[5];
            t->n++;
        }
        while (*q == L',' || *q == L' ') q++;
    }
    if (h < 8 || h > 128) t->n = 0;
}

/* a team's own glyph boxes into the font's glyph table (records at [font+4], 20 bytes: u0 v0 u1 v1, u16
 * width, advance; its height at +0xC), normalised to its texture ([font] +0x18 / +0x1C): the game then
 * lays the name / number out with them */
static void tab_apply(const GTab *t, uint32_t font)
{
    uint32_t src, recs, W, H;
    int first, count, i;
    if (!t->n || !GUEST_OK(font)) return;
    src = GM32(font); recs = GM32(font + 4u);       /* (the condensed letters: src is the digits') */
    if (!GUEST_OK(src) || !GUEST_OK(recs)) return;
    W = GM32(src + 0x18u); H = GM32(src + 0x1Cu);
    if (!W || !H || W > 4096 || H > 4096) return;
    first = GM8(font + 8u); count = (int16_t)GM16(font + 0xAu);
    for (i = 0; i < t->n; i++) {
        int k = t->code[i] - first;
        uint32_t r;
        float uv[4];
        if (k < 0 || k >= count) continue;
        r = recs + 20u * (uint32_t)k;
        uv[0] = (float)t->box[i][0] / (float)W; uv[1] = (float)t->box[i][1] / (float)H;
        uv[2] = (float)t->box[i][2] / (float)W; uv[3] = (float)t->box[i][3] / (float)H;
        memcpy((void *)((uintptr_t)g_xbox_mem_offset + r), uv, sizeof uv);
        GM16(r + 16u) = (uint16_t)t->adv[i];
        GM16(r + 18u) = (uint16_t)t->adv[i];
    }
    GM16(font + 0xCu) = (uint16_t)t->h;
}

/* the letters' fonts whose texture the hook swapped for the digits' (the condensed letters live there):
 * their own texture, put back before anything else lays them out */
static struct { uint32_t font, wrap; } s_azwrap[64];
static int s_nazwrap;

static uint32_t az_own_wrap(uint32_t font)
{
    int i;
    for (i = 0; i < s_nazwrap; i++) if (s_azwrap[i].font == font) return s_azwrap[i].wrap;
    return 0;
}

static void az_restore(uint32_t font)
{
    uint32_t w = az_own_wrap(font);
    if (w && GM32(font) != w) GM32(font) = w;
}

static void az_swap(uint32_t font, uint32_t wrap)
{
    if (!az_own_wrap(font)) {
        if (s_nazwrap == 64) { memmove(s_azwrap, s_azwrap + 1, 63 * sizeof *s_azwrap); s_nazwrap = 63; }
        s_azwrap[s_nazwrap].font = font; s_azwrap[s_nazwrap].wrap = GM32(font); s_nazwrap++;
    }
    GM32(font) = wrap;
}

static void az_restore_all(void)
{
    int i;
    for (i = 0; i < s_nazwrap; i++) az_restore(s_azwrap[i].font);
}

static int floordiv2(int v) { return v >= 0 ? v / 2 : -((-v + 1) / 2); }

static void backs_load(void)
{
    extern const WCHAR *hitz_mod_dir(void);
    const WCHAR *dir;
    WCHAR ini[MAX_PATH], *names, *p;
    s_loaded = 1;
    s_trace = getenv("RECOMP_BACKS_TRACE") && atoi(getenv("RECOMP_BACKS_TRACE"));
    dir = hitz_mod_dir();
    if (!dir || !dir[0]) return;
    swprintf_s(ini, MAX_PATH, L"%s\\textures\\uniforms\\backs.ini", dir);
    if (GetFileAttributesW(ini) == INVALID_FILE_ATTRIBUTES) return;
    names = (WCHAR *)calloc(16384, sizeof(WCHAR));
    if (!names) return;
    GetPrivateProfileSectionNamesW(names, 16384, ini);
    for (p = names; *p; p += wcslen(p) + 1) s_nbacks++;
    s_backs = (Back *)calloc(s_nbacks ? s_nbacks : 1, sizeof(Back));
    s_nbacks = 0;
    for (p = names; *p && s_backs; p += wcslen(p) + 1) {
        Back *b = &s_backs[s_nbacks];
        char buf[32];
        if (WideCharToMultiByte(CP_ACP, 0, p, -1, b->key, (int)sizeof b->key - 4, NULL, NULL) <= 0) continue;
        snprintf(buf, sizeof buf, "%s09", b->key); b->h09 = name_hash(buf);
        snprintf(buf, sizeof buf, "%sAZ", b->key); b->haz = name_hash(buf);
        b->num_x = GetPrivateProfileIntW(p, L"num_x", 0, ini);
        b->num_y = GetPrivateProfileIntW(p, L"num_y", 0, ini);
        b->num_gap = GetPrivateProfileIntW(p, L"num_gap", 4, ini);
        b->name_x = GetPrivateProfileIntW(p, L"name_x", 0, ini);
        b->name_y = GetPrivateProfileIntW(p, L"name_y", 0, ini);
        b->name_gap = GetPrivateProfileIntW(p, L"name_gap", 1, ini);
        b->arm = GetPrivateProfileIntW(p, L"arm", 0, ini);
        if (b->arm) {
            WCHAR ws[128], *q;
            int k = 0;
            b->arm_h = GetPrivateProfileIntW(p, L"arm_h", 14, ini);
            b->arm_gap = GetPrivateProfileIntW(p, L"arm_gap", 2, ini);
            b->arm_x = GetPrivateProfileIntW(p, L"arm_x", 0, ini);
            b->arm_y = GetPrivateProfileIntW(p, L"arm_y", 0, ini);
            GetPrivateProfileStringW(p, L"arm_w", L"", ws, 128, ini);
            for (q = ws; *q && k < 10; k++) {
                b->arm_w[k] = (int)wcstol(q, &q, 10);
                while (*q == L',' || *q == L' ') q++;
            }
            if (b->arm_h < 8 || b->arm_h > ARM_B) b->arm = 0;
        }
        tab_load(&b->num, p, L"num_box", GetPrivateProfileIntW(p, L"num_h", 0, ini), ini);
        tab_load(&b->name, p, L"name_box", GetPrivateProfileIntW(p, L"name_h", 0, ini), ini);
        tab_load(&b->cond, p, L"name_cond", b->name.h, ini);
        b->name_fit = GetPrivateProfileIntW(p, L"name_fit", 224, ini);
        s_nbacks++;
    }
    free(names);
    fprintf(stderr, "[BACKS] %d team back(s) with moved names / numbers (%S)\n", s_nbacks, ini);
}

/* the team whose texture record this is: its name hash among the record's first words */
static const Back *backs_find(uint32_t rec, int letters)
{
    int i, k;
    if (!GUEST_OK(rec)) return NULL;
    for (k = 0; k < 16; k++) {
        uint32_t w = GM32(rec + 4u * k);
        for (i = 0; i < s_nbacks; i++)
            if (w == (letters ? s_backs[i].haz : s_backs[i].h09)) return &s_backs[i];
    }
    return NULL;
}

static void backs_log_rec(const char *what, uint32_t rec, const Back *b)
{
    char line[256];
    int k, n = 0;
    if (s_logged >= 12 || !GUEST_OK(rec)) return;
    s_logged++;
    for (k = 0; k < 12; k++) n += snprintf(line + n, sizeof line - n, " %08X", GM32(rec + 4u * k));
    fprintf(stderr, "[BACKS] %s rec %08X:%s -> %s\n", what, rec, line, b ? b->key : "(game's)");
}

/* the arm digits of a number into the back's arm window, each with the game's stamp (its record: the
 * digit in the digits texture, u0 v0 u1 v1 of the font's 512 x 256) */
static void backs_arm(const Back *b, uint32_t value, uint32_t dest, uint32_t font)
{
    int dig[2], n = 0, i, total = 0, a0, b0;
    uint32_t r_eax = g_eax, r_ebx = g_ebx, r_ecx = g_ecx, r_edx = g_edx, r_esi = g_esi, r_edi = g_edi,
             r_ebp = g_ebp, r_esp = g_esp, rec;
    if (value > 99 || !GUEST_OK(dest)) return;
    if (GM32(dest + 0x18u) != 256u || GM32(dest + 0x1Cu) < ARM_BACK_H) {   /* not a back with the window */
        armtex_drop(dest);
        if (s_trace && s_logged < 40) {
            s_logged++;
            fprintf(stderr, "[BACKS] sleeve number %u: back %08X is %ux%u, not 256x%d: none\n", value, dest,
                    GM32(dest + 0x18u), GM32(dest + 0x1Cu), ARM_BACK_H);
        }
        return;
    }
    if (value >= 10 || value == 0) dig[n++] = (int)(value / 10);
    dig[n++] = (int)(value % 10);
    for (i = 0; i < n; i++) {
        if (b->arm_w[dig[i]] <= 0) return;
        total += b->arm_w[dig[i]];
    }
    total += b->arm_gap * (n - 1);
    if (total > ARM_A) return;                          /* never outside the window */
    a0 = (ARM_A - total) / 2 + b->arm_x;
    if (a0 < 0) a0 = 0;
    if (a0 > ARM_A - total) a0 = ARM_A - total;
    b0 = (ARM_B - b->arm_h) / 2 - b->arm_y;
    if (b0 < 0) b0 = 0;
    if (b0 > ARM_B - b->arm_h) b0 = ARM_B - b->arm_h;
    g_esp -= 0x100;
    rec = g_esp + 0x40;                                 /* the glyph record, above the callee's stack */
    for (i = 0; i < n; i++) {
        int w = b->arm_w[dig[i]];
        float uv[4];
        uv[0] = (float)(38 * dig[i] + 1) / 512.0f;
        uv[1] = (float)ARM_CELL_Y / 256.0f;
        uv[2] = (float)(38 * dig[i] + 1 + w) / 512.0f;
        uv[3] = (float)(ARM_CELL_Y + b->arm_h) / 256.0f;
        memcpy((void *)((uintptr_t)g_xbox_mem_offset + rec), uv, sizeof uv);
        GM32(rec + 16u) = (uint32_t)w;
        g_esp -= 4; GM32(g_esp) = (uint32_t)(289 - b0 - b->arm_h);  /* y */
        g_esp -= 4; GM32(g_esp) = dest;
        g_esp -= 4; GM32(g_esp) = 0x00149950u;                      /* the return address */
        g_ecx = (uint32_t)(217 + a0);                               /* x */
        g_eax = rec; g_esi = font;
        sub_00149950();
        g_esp = r_esp - 0x100;
        a0 += w + b->arm_gap;
    }
    if (s_trace && s_logged < 40) {
        s_logged++;
        fprintf(stderr, "[BACKS] sleeve number %u on %08X (%s)\n", value, dest, b->key);
    }
    for (i = 0; i < s_narmtex && s_armtex[i] != dest; i++) {}
    if (i == s_narmtex) {
        if (s_narmtex < 64) s_armtex[s_narmtex++] = dest;
        else { memmove(s_armtex, s_armtex + 1, 63 * sizeof *s_armtex); s_armtex[63] = dest; }
    }
    g_eax = r_eax; g_ebx = r_ebx; g_ecx = r_ecx; g_edx = r_edx; g_esi = r_esi; g_edi = r_edi; g_ebp = r_ebp; g_esp = r_esp;
}

static void armtex_drop(uint32_t dest)
{
    int i;
    for (i = 0; i < s_narmtex; i++)
        if (s_armtex[i] == dest) { memmove(s_armtex + i, s_armtex + i + 1, (size_t)(s_narmtex - i - 1) * sizeof *s_armtex); s_narmtex--; return; }
}

/* A player's back is made once from his team's (sub_00149E60: TexMgr sub_00044E30, at the team back's
 * size) and later refreshed from whichever team's back he wears (sub_000448F0: a rect copy at the size
 * of the back he has, which fails outright when that rect is taller than the team's back: he keeps the
 * old one, another side's or another team's, with this number stamped over it). The sleeve numbers' backs
 * are 290 rows, the game's 256: when the two differ, the copy again at the smaller height. */
static void backs_refit(uint32_t self, uint32_t slot, uint32_t dest)
{
    uint32_t brec = GM32(self + slot * 0xF0u + 0x94u), base, bh, dh;
    uint32_t r_eax = g_eax, r_ebx = g_ebx, r_ecx = g_ecx, r_edx = g_edx, r_esi = g_esi, r_edi = g_edi,
             r_ebp = g_ebp, r_esp = g_esp;
    if (!GUEST_OK(brec) || !GUEST_OK(dest)) return;
    base = GM32(brec + 0x14u);
    if (!GUEST_OK(base) || base == dest) return;
    bh = GM32(base + 0x1Cu); dh = GM32(dest + 0x1Cu);
    if (bh == dh || GM32(base + 0x18u) != GM32(dest + 0x18u) || !bh || !dh || bh > 4096 || dh > 4096) return;
    g_esp -= 0x40;
    g_esp -= 4; GM32(g_esp) = bh < dh ? bh : dh;       /* h */
    g_esp -= 4; GM32(g_esp) = GM32(dest + 0x18u);       /* w */
    g_esp -= 4; GM32(g_esp) = 0;
    g_esp -= 4; GM32(g_esp) = 0;
    g_esp -= 4; GM32(g_esp) = 0;
    g_esp -= 4; GM32(g_esp) = 0;
    g_esp -= 4; GM32(g_esp) = base;
    g_esp -= 4; GM32(g_esp) = 0x0004490Eu;               /* the return address (as sub_000448F0's) */
    g_ecx = dest;
    sub_00022CD0();
    g_eax = r_eax; g_ebx = r_ebx; g_ecx = r_ecx; g_edx = r_edx; g_esi = r_esi; g_edi = r_edi; g_ebp = r_ebp; g_esp = r_esp;
    if (s_refits < 8) {
        s_refits++;
        fprintf(stderr, "[BACKS] back %08X is 256x%u, its team's %08X 256x%u: copied again at %u rows\n", dest, dh, base, bh, bh < dh ? bh : dh);
    }
}

/* sub_00149A40 enter: (number, slot, dest); this = the jersey loader */
void hitz_backs_number(uint32_t self, uint32_t esp)
{
    uint32_t value = GM32(esp + 4), slot = GM32(esp + 8), rec;
    if (!s_loaded) backs_load();
    s_mode = 0;
    if (slot > 16 || !GUEST_OK(self)) return;
    rec = GM32(self + slot * 0xF0u + 0xBCu);
    s_cur = backs_find(rec, 0);
    if (s_trace || s_cur || s_nbacks) backs_log_rec("number", rec, s_cur);
    backs_refit(self, slot, GM32(esp + 12));
    if (!(s_cur && s_cur->arm)) armtex_drop(GM32(esp + 12));   /* no sleeve numbers on this one now */
    s_digits = (value < 10 && value != 0) ? 1 : 2;
    s_mode = s_cur ? 1 : 0;
    az_restore_all();
    if (s_cur && GUEST_OK(rec)) tab_apply(&s_cur->num, GM32(rec + 0x14u));
    if (s_cur && s_cur->arm && GUEST_OK(rec) && GUEST_OK(GM32(rec + 0x14u)))
        backs_arm(s_cur, value, GM32(esp + 12), GM32(rec + 0x14u));
}

/* sub_00149B30 enter: (name, slot, dest) */
void hitz_backs_name(uint32_t self, uint32_t esp)
{
    uint32_t str = GM32(esp + 4), slot = GM32(esp + 8), rec, font;
    int first, count, i, ntab = 0;
    if (!s_loaded) backs_load();
    s_mode = 0;
    if (slot > 16 || !GUEST_OK(self) || !GUEST_OK(str)) return;
    rec = GM32(self + slot * 0xF0u + 0xD0u);
    s_cur = backs_find(rec, 1);
    if (s_trace || s_cur || s_nbacks) backs_log_rec("name", rec, s_cur);
    if (!s_cur || !GUEST_OK(rec) || !GUEST_OK(GM32(rec + 0x14u))) return;
    font = GM32(rec + 0x14u);
    first = GM8(font + 8u); count = (int16_t)GM16(font + 0xAu);
    az_restore_all();
    tab_apply(&s_cur->name, font);
    if (s_cur->cond.n && GUEST_OK(GM32(font + 4u))) {      /* too wide: the condensed letters */
        int span = 0;
        for (i = 0; i < 63; i++) {
            int c = GM8(str + (uint32_t)i), u;
            if (!c) break;
            u = (c >= 'a' && c <= 'z') ? c - 32 : c;
            if (u - first >= 0 && u - first < count)
                span += (int16_t)GM16(GM32(font + 4u) + 20u * (uint32_t)(u - first) + 16u) + s_cur->name_gap;
        }
        if (span > s_cur->name_fit) {                   /* they live in the digits' texture */
            uint32_t r09 = GM32(self + slot * 0xF0u + 0xBCu), f09 = GUEST_OK(r09) ? GM32(r09 + 0x14u) : 0;
            uint32_t w09 = GUEST_OK(f09) ? GM32(f09) : 0;
            if (!GUEST_OK(w09) || GM32(w09 + 0x18u) != 512u || GM32(w09 + 0x1Cu) != 256u) goto no_cond;
            az_swap(font, w09);
            tab_apply(&s_cur->cond, font);
            if (s_trace && s_logged < 40) { s_logged++; fprintf(stderr, "[BACKS] name %d px wide: condensed (%s)\n", span, s_cur->key); }
        }
    }
no_cond:
    s_nletters = 0;
    for (i = 0; i < 63; i++) {
        int c = GM8(str + (uint32_t)i), u;
        if (!c) break;
        u = (c >= 'a' && c <= 'z') ? c - 32 : c;
        if (u - first >= 0 && u - first < count) ntab++;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) s_pos[s_nletters++] = i;
    }
    s_e = s_cur->name_gap - 1;
    s_shift0 = -floordiv2(s_e * ntab);
    s_letter = 0;
    s_mode = 2;
}

/* sub_00149950 enter: one glyph; *ecx = its x, the stack's second argument its y */
void hitz_backs_stamp(uint32_t esp, uint32_t *ecx)
{
    uint32_t ret = GM32(esp);
    int dx = 0, dy = 0;
    if (!s_mode || !s_cur) return;
    if (s_mode == 1 && (ret == 0x00149AF5u || ret == 0x00149B1Cu)) {
        int e = s_cur->num_gap - 4;
        dx = s_cur->num_x; dy = s_cur->num_y;
        if (s_digits == 2) dx += (ret == 0x00149AF5u) ? -floordiv2(e) : e - floordiv2(e);
    } else if (s_mode == 2 && ret == 0x00149BD2u && s_letter < s_nletters) {
        dx = s_cur->name_x + s_shift0 + s_e * s_pos[s_letter++];
        dy = s_cur->name_y;
    } else {
        return;
    }
    if (s_trace && s_logged < 40) {
        s_logged++;
        fprintf(stderr, "[BACKS] stamp from %08X at %d,%d moved %+d,%+d (%s)\n", ret, (int)*ecx, (int)GM32(esp + 8), dx, dy, s_cur->key);
    }
    *ecx = (uint32_t)((int)*ecx + dx);
    GM32(esp + 8) = (uint32_t)((int)GM32(esp + 8) + dy);
}

/* sub_0001CD90 / sub_0001C480 enter (this = a model instance: +0x20 material count, +0x24 materials,
 * 0x40 each: +0 texture hash, +4 flags (bit 0: not drawn), +8 texture, +0xC name) */
/* The arm quads of each skater model (Player/player.pck "player", playerx.pck "player15" / "player33",
 * told apart by their vertex counts): vertex, s (0 the tens' outer edge, 1 the shared edge, 2 the ones'
 * outer edge), t (0 the top, 1 the bottom). Read from the meshes (jerseys.arm_strip). */
typedef struct { uint32_t verts; uint16_t v[12]; uint8_t s[12], t[12]; } ArmModel;
static const ArmModel s_armmodels[] = {
    { 2237, { 781, 782, 783, 784, 785, 786, 787, 788, 789, 790, 791, 792 },
            { 1, 1, 2, 2, 2, 1, 1, 2, 0, 0, 0, 0 }, { 0, 1, 0, 1, 0, 0, 1, 1, 0, 1, 0, 1 } },
    { 1392, { 440, 441, 442, 443, 444, 445, 446, 447, 448, 449, 450, 451 },
            { 1, 1, 2, 2, 2, 1, 1, 2, 0, 0, 0, 0 }, { 0, 1, 0, 1, 0, 0, 1, 1, 0, 0, 1, 1 } },
    { 1712, { 576, 577, 578, 579, 580, 581, 582, 583, 584, 585, 586, 587 },
            { 2, 1, 1, 1, 1, 2, 2, 2, 0, 0, 0, 0 }, { 0, 0, 1, 0, 1, 0, 1, 1, 1, 0, 0, 1 } },
};

/* where an arm vertex's u v are: the instance's vertex copy (the draw copies it to the buffer each frame),
 * else the vertex buffer itself (its data at +4, in the 0x80000000 alias of RAM, as the game's lock
 * gives it); 0 if neither */
static uint32_t arm_uv_at(uint32_t recs, uint32_t nb, uint32_t v)
{
    uint32_t k, base = 0, at;
    for (k = 0; k < nb; k++) {
        uint32_t c = GM16(recs + k * 0x14u);
        if (v < base + c) break;
        base += c;
    }
    if (k >= nb) return 0;
    at = GM32(recs + k * 0x14u + 0x10u);
    if (GUEST_OK(at)) return at + (v - base) * 36u + 0x1Cu;
    at = GM32(recs + k * 0x14u + 8u);
    if (!GUEST_OK(at)) return 0;
    at = GM32(at + 4u) & 0x7FFFFFFFu;
    if (at >= 0x04000000u) return 0;
    return (at | 0x80000000u) + (v - base) * 36u + 0x1Cu;
}

/* point an instance's arm quads at the back's arm window (batches at +0x38, 0x14 each: +0 u16 vertex
 * count, +8 the vertex buffer, +0x10 the vertex copy or 0; 36-byte vertices, u v at +0x1C). The buffer
 * holds them in texels (the model's 0.996 stands there as 255), the copy 0..1: the shared edge's
 * vertex tells which (it holds the model's 0.996 or ours, else the vertices are not where expected). */
static int backs_arm_uvs(uint32_t self, int log)
{
    uint32_t nb = GM32(self + 0x34u), recs = GM32(self + 0x38u), total = 0, k, at;
    const ArmModel *am = NULL;
    int i, done = 0;
    float o[2], scale = 0.0f;
    if (s_armok < 0) return 0;
    if (nb == 0 || nb > 64 || !GUEST_OK(recs)) return 0;
    for (k = 0; k < nb; k++) total += GM16(recs + k * 0x14u);
    for (i = 0; i < (int)(sizeof s_armmodels / sizeof *s_armmodels); i++)
        if (s_armmodels[i].verts == total) am = &s_armmodels[i];
    if (!am) {
        if (log) fprintf(stderr, "[BACKS] model %08X: %u vertices, not a known skater\n", self, total);
        return 0;
    }
    for (i = 0; i < 12; i++) {
        if (am->s[i] != 1) continue;
        at = arm_uv_at(recs, nb, am->v[i]);
        if (!at) return 0;
        memcpy(o, (const void *)((uintptr_t)g_xbox_mem_offset + at), sizeof o);
        if (o[0] > 0.99f && o[0] < 1.0f) scale = 1.0f;                       /* the model's, 0..1 */
        else if (o[0] > 254.0f && o[0] < 256.0f) scale = 256.0f;              /* the model's, texels */
        else if (o[0] > 0.077f && o[0] < 0.079f && o[1] > 0.8f && o[1] < 1.0f) scale = 1.0f;  /* ours, 0..1 */
        else if (o[0] == 20.0f && o[1] >= 257.0f && o[1] <= 289.0f) scale = 256.0f;          /* ours, texels */
        else {
            fprintf(stderr, "[BACKS] model %08X vertex %u (at %08X) uv %.3f %.3f: not the arm quad, sleeve numbers off\n",
                    self, am->v[i], at, o[0], o[1]);
            s_armok = -1;
            return 0;
        }
        break;
    }
    if (scale == 0.0f) return 0;
    for (i = 0; i < 12; i++) {
        float uv[2];
        at = arm_uv_at(recs, nb, am->v[i]);
        if (!at) continue;
        uv[0] = (39.0f - ARM_A * 0.5f * (float)am->s[i]) * scale / 256.0f;
        uv[1] = (289.0f - ARM_B * (float)am->t[i]) * scale / (scale == 1.0f ? (float)ARM_BACK_H : 256.0f);
        if (log) {
            memcpy(o, (const void *)((uintptr_t)g_xbox_mem_offset + at), sizeof o);
            fprintf(stderr, "[BACKS] model %08X arm vertex %u at %08X (s %d t %d) uv %.3f %.3f -> %.4f %.4f\n", self,
                    am->v[i], at, am->s[i], am->t[i], o[0], o[1], uv[0], uv[1]);
        }
        memcpy((void *)((uintptr_t)g_xbox_mem_offset + at), uv, sizeof uv);
        done++;
    }
    return done;
}

void hitz_backs_model(uint32_t self)
{
    static int logged, armlogged;
    uint32_t n, mats, i, back = 0, flags = 0;
    int on = 0;
    if (!s_loaded) backs_load();
    if ((!s_narmtex && !s_trace) || !GUEST_OK(self)) return;
    n = GM32(self + 0x20u); mats = GM32(self + 0x24u);
    if (n < 10 || n > 16 || !GUEST_OK(mats)) return;
    for (i = 0; i < n; i++)
        if (GM8(mats + i * 0x40u + 0xCu) == 'n' && !memcmp((const void *)((uintptr_t)g_xbox_mem_offset + mats + i * 0x40u + 0xCu), "numbers", 8)) {
            back = GM32(mats + i * 0x40u + 8u);
            flags = GM32(mats + i * 0x40u + 4u);
        }
    if (!back) return;                                   /* not the skater */
    if (s_trace && logged < 3) {
        logged++;
        for (i = 0; i < n; i++)
            fprintf(stderr, "[BACKS] model %08X material %u %-12.12s hash %08X flags %08X tex %08X\n", self, i,
                    (const char *)((uintptr_t)g_xbox_mem_offset + mats + i * 0x40u + 0xCu), GM32(mats + i * 0x40u),
                    GM32(mats + i * 0x40u + 4u), GM32(mats + i * 0x40u + 8u));
    }
    for (i = 0; i < (uint32_t)s_narmtex && !on; i++) on = s_armtex[i] == back;
    if (on && !sleeves_on()) {                           /* switched off: the quads untextured again */
        for (i = 0; i < n; i++) {
            uint32_t m = mats + i * 0x40u;
            const char *nm = (const char *)((uintptr_t)g_xbox_mem_offset + m + 0xCu);
            if ((!memcmp(nm, "NUMBER_10", 10) || !memcmp(nm, "NUMBER_01", 10)) && GM32(m + 8u) == back) {
                GM32(m + 8u) = 0;
                GM32(m + 4u) |= 1u;
            }
        }
        return;
    }
    if (!on) {
        if (s_trace && s_narmtex && armlogged < 6) {
            armlogged++;
            fprintf(stderr, "[BACKS] model %08X back %08X: no sleeve numbers (%d backs have them, first %08X)\n", self, back,
                    s_narmtex, s_armtex[0]);
        }
        return;
    }
    for (i = 0; i < n; i++) {
        uint32_t m = mats + i * 0x40u;
        const char *nm = (const char *)((uintptr_t)g_xbox_mem_offset + m + 0xCu);
        if ((!memcmp(nm, "NUMBER_10", 10) || !memcmp(nm, "NUMBER_01", 10)) && GM32(m + 8u) != back) {
            GM32(m + 8u) = back;
            GM32(m + 4u) = flags & ~1u;                  /* drawn as the back is */
        }
    }
    /* the texture coordinates (the draw copies the vertex copy each frame; writing them each time is cheap) */
    backs_arm_uvs(self, s_trace && armlogged < 4);
    armlogged++;
}
#endif
