/* The recomp's entries in the game's own menus, patched into the front-end packages
 * (FE/packages.cmn) by the game at start-up -- no separate tool to run, whatever way it is launched.
 *
 *   Pause > Options   a RECOMP SETTINGS button under ADVANCED OPTIONS (a clone of it). Pressing it
 *                     flashes like the others and fires RECOMP SELECTED, which the pause handler hook
 *                     (sub_000C7A20_enter, recomp_manual.c) turns into the recomp's settings screen.
 *   Main menu         a 2x2 prompt grid: [A] SELECT [LB] HELP / [B] QUIT [View] <edition>, and a
 *                     package response turning Pad_Back into RECOMP EXIT for the screen's code
 *                     (sub_000FB840_enter). Its help page (H_MAINMENU) gains a line for the options.
 *   Pause lists       [View] <edition> left of [A] SELECT (PAUSE_LIST_MAIN, its franchise twin).
 * The View glyph is circle_hilight.tga, which the glyph layer draws as View (hitz_glyphs.c); the
 * edition's names come from hitz_brand.h and are part of the cache stamp, so a rename rebuilds.
 *
 * hitz_fe_patch_ensure() writes the result to %LOCALAPPDATA%\NHLHitz2003\patches\FE\packages.cmn,
 * which kernel_path.c serves in place of the disc's. A stamp next to it records the patch version
 * and the source file; a change in either rebuilds it. Bump FE_PATCH_VERSION whenever the patch
 * changes.
 *
 * The format (EA Black Box "FEng"): a package is chunks with a 4-byte tag + u32 length (FEn\xe7
 * holding PkHd, TypS, TLs, Res, Obj, PkgR, Targ, MsgN, EDat; Obj holds Butn and the FOb objects).
 * Inside objects, fields are a 2-byte tag + u16 length, except the nested ObjD, Scrp and MsgR
 * (4-byte tag + u32). scripts/mods/feng.py reads the same format and dumps packages for study. */
#include "hitz_fe_patch.h"
#include "hitz_brand.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stddef.h>

#define FE_PATCH_VERSION 33  /* 33: whole texts cased, sentences in a Title Case font in sentence case, highlights kept on their paragraph's words (franchise welcome page); 32: a word of another parent right next to a list joins it (franchise edit player); 31: the portraits a setting, the demo overlay hidden for captures (RECOMP_NO_DEMO_LABEL); 30: player portraits at their true shape (HITZ_PORTRAIT_SHAPE); 29: its highlight through the code, no yellow flash; 28: NEW SEASON / NEW greyed while the slots are full; 27: a centred column of like-width words is not a list; 26: a word's hole for a picture stays on it; 25: lists of words kept lined up in a mod's font or case; 24: a mod's words' case by font (menu_case); 23: the RINKMASTERED tab under the game's logo; 22: RINKMASTERED on the title screen, a mod's whole title picture; 21: shorter help line; 20: Choose Tourney as Choose Season; 19: RESET PROGRESS lined up; 16-18: Choose Season lists the saved seasons; 15: DELETE FRANCHISE; 14: no LOAD FRANCHISE, franchise exit text; 13: a mod's subtitle on the title screen; 10-12: no SAVE entries (12: franchise too), RESET PROGRESS; 8: copies follow every script's position; 6: labels placed by width; 5: prompt grid, View, help line */
#define VIEW_TEXTURE "\\Project\\Hitz2003\\Art\\FE\\Textures\\circle_hilight.tga"
#define GUID_BASE 0x7EC00u   /* unused by the disc's packages (they stay below 0x20000) */

/* ------------------------------------------------------------------ bytes */
typedef struct { uint8_t *p; size_t n, cap; } Buf;

static int b_put(Buf *b, const void *d, size_t n)
{
    if (b->n + n > b->cap) {
        size_t c = b->cap ? b->cap : 256;
        uint8_t *q;
        while (c < b->n + n) c *= 2;
        q = (uint8_t *)realloc(b->p, c);
        if (!q) return 0;
        b->p = q; b->cap = c;
    }
    if (n) memcpy(b->p + b->n, d, n);
    b->n += n;
    return 1;
}
static void b_u32(Buf *b, uint32_t v) { uint8_t t[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) }; b_put(b, t, 4); }
static void b_u16(Buf *b, uint32_t v) { uint8_t t[2] = { (uint8_t)v, (uint8_t)(v >> 8) }; b_put(b, t, 2); }
static void b_pad4(Buf *b) { static const uint8_t z[4] = { 0 }; b_put(b, z, (4 - b->n % 4) % 4); }
static void b_free(Buf *b) { free(b->p); b->p = NULL; b->n = b->cap = 0; }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

uint32_t hitz_fehash(const char *s)
{
    uint32_t h = 0xFFFFFFFFu;
    for (; *s; s++) {
        uint32_t c = (uint8_t)*s;
        if (c >= 'a' && c <= 'z') c -= 0x20;
        h = h * 33u + c;
    }
    return h;
}

/* ------------------------------------------------------------------ fields */
typedef struct { char tag[4]; int wide; const uint8_t *v; uint32_t n; } Fld;
typedef struct { Fld *f; int n; } Flds;

static int is_wide(const uint8_t *t) { return !memcmp(t, "ObjD", 4) || !memcmp(t, "Scrp", 4) || !memcmp(t, "MsgR", 4); }

static int f_parse(const uint8_t *d, size_t n, Flds *out)
{
    size_t p = 0;
    out->n = 0;
    out->f = (Fld *)malloc(sizeof(Fld) * (n / 4 + 1));
    if (!out->f) return 0;
    while (p + 4 <= n) {
        Fld *f = &out->f[out->n++];
        memset(f, 0, sizeof *f);
        if (is_wide(d + p)) {
            if (p + 8 > n) return 0;
            memcpy(f->tag, d + p, 4); f->wide = 1;
            f->n = rd32(d + p + 4); f->v = d + p + 8;
            if (p + 8 + f->n > n) return 0;
            p += 8 + f->n;
        } else {
            memcpy(f->tag, d + p, 2);
            f->n = (uint32_t)d[p + 2] | (uint32_t)d[p + 3] << 8; f->v = d + p + 4;
            if (p + 4 + f->n > n) return 0;
            p += 4 + f->n;
        }
    }
    return 1;
}
static int f_is(const Fld *f, const char *tag) { return f->wide ? !memcmp(f->tag, tag, 4) : (strlen(tag) == 2 && !memcmp(f->tag, tag, 2)); }
static void f_put(Buf *b, const Fld *f, const void *v, uint32_t n)
{
    b_put(b, f->tag, f->wide ? 4 : 2);
    if (f->wide) b_u32(b, n); else b_u16(b, n);
    b_put(b, v, n);
}
static void f_put_tag(Buf *b, const char *tag, const Buf *v)
{
    Fld f;
    memset(&f, 0, sizeof f);
    f.wide = strlen(tag) == 4;
    memcpy(f.tag, tag, strlen(tag));
    f_put(b, &f, v->p, (uint32_t)v->n);
}

/* ------------------------------------------------------------------ message responses */
typedef struct { uint32_t k, v, t; } Resp;
typedef struct { uint32_t m; int n; Resp r[32]; } Msg;
typedef struct { Msg m[64]; int n; } Msgs;

static int msgr_parse(const uint8_t *d, size_t n, Msgs *out)
{
    Flds fs;
    Msg *cur = NULL;
    uint32_t kind = 0, value = 0;
    int i, ok = f_parse(d, n, &fs);
    out->n = 0;
    for (i = 0; ok && i < fs.n; i++) {
        const Fld *f = &fs.f[i];
        uint32_t v = f->n >= 4 ? rd32(f->v) : 0;
        if (f_is(f, "Mi")) {
            if (out->n >= 64) { ok = 0; break; }
            cur = &out->m[out->n++]; cur->m = v; cur->n = 0;
        } else if (f_is(f, "Ri")) { kind = v; value = 0; }
        else if (f_is(f, "Ru")) value = v;
        else if (f_is(f, "Rt")) {
            if (!cur || cur->n >= 32) { ok = 0; break; }
            cur->r[cur->n].k = kind; cur->r[cur->n].v = value; cur->r[cur->n].t = v; cur->n++;
        }
    }
    free(fs.f);
    return ok;
}
static void msgr_build(Buf *b, const Msgs *ms)
{
    int i, j;
    for (i = 0; i < ms->n; i++) {
        b_put(b, "Mi\x04\x00", 4); b_u32(b, ms->m[i].m);
        b_put(b, "MC\x04\x00", 4); b_u32(b, (uint32_t)ms->m[i].n);
        for (j = 0; j < ms->m[i].n; j++) {
            b_put(b, "Ri\x04\x00", 4); b_u32(b, ms->m[i].r[j].k);
            b_put(b, "Ru\x04\x00", 4); b_u32(b, ms->m[i].r[j].v);
            b_put(b, "Rt\x04\x00", 4); b_u32(b, ms->m[i].r[j].t);
        }
    }
}

/* ------------------------------------------------------------------ packages */
typedef struct { char tag[4]; Buf d; } Node;
typedef struct { Node *v; int n; } Nodes;
typedef struct { Nodes top; Nodes objs; int obj_i; } Pkg;

static int nodes_parse(const uint8_t *d, size_t start, size_t end, Nodes *out)
{
    size_t p = start;
    out->v = NULL; out->n = 0;
    while (p + 8 <= end) {
        uint32_t ln = rd32(d + p + 4);
        Node *nv;
        if (p + 8 + ln > end) return 0;
        nv = (Node *)realloc(out->v, sizeof(Node) * (out->n + 1));
        if (!nv) return 0;
        out->v = nv;
        memcpy(nv[out->n].tag, d + p, 4);
        memset(&nv[out->n].d, 0, sizeof(Buf));
        b_put(&nv[out->n].d, d + p + 8, ln);
        out->n++;
        p += 8 + ln;
    }
    return 1;
}
static void nodes_free(Nodes *ns) { int i; for (i = 0; i < ns->n; i++) b_free(&ns->v[i].d); free(ns->v); ns->v = NULL; ns->n = 0; }
static int nodes_insert(Nodes *ns, int at, const char *tag, Buf *d)   /* takes d */
{
    Node *nv = (Node *)realloc(ns->v, sizeof(Node) * (ns->n + 1));
    if (!nv) return 0;
    ns->v = nv;
    memmove(nv + at + 1, nv + at, sizeof(Node) * (ns->n - at));
    memcpy(nv[at].tag, tag, 4);
    nv[at].d = *d;
    memset(d, 0, sizeof *d);
    ns->n++;
    return 1;
}

static int pkg_parse(const uint8_t *d, size_t n, Pkg *pk)
{
    int i;
    memset(pk, 0, sizeof *pk);
    pk->obj_i = -1;
    if (n < 8 || memcmp(d, "FEn\xe7", 4) || 8 + (size_t)rd32(d + 4) > n) return 0;
    if (!nodes_parse(d, 8, 8 + rd32(d + 4), &pk->top)) return 0;
    for (i = 0; i < pk->top.n; i++)
        if (!memcmp(pk->top.v[i].tag, "Obj\xcc", 4)) {
            Node *o = &pk->top.v[i];
            pk->obj_i = i;
            return nodes_parse(o->d.p, 0, o->d.n, &pk->objs);
        }
    return 0;
}
static void pkg_build(const Pkg *pk, Buf *out)
{
    Buf body = { 0 }, ob = { 0 };
    int i;
    for (i = 0; i < pk->objs.n; i++) {
        b_put(&ob, pk->objs.v[i].tag, 4); b_u32(&ob, (uint32_t)pk->objs.v[i].d.n);
        b_put(&ob, pk->objs.v[i].d.p, pk->objs.v[i].d.n);
    }
    for (i = 0; i < pk->top.n; i++) {
        const Buf *d = i == pk->obj_i ? &ob : &pk->top.v[i].d;
        b_put(&body, pk->top.v[i].tag, 4); b_u32(&body, (uint32_t)d->n); b_put(&body, d->p, d->n);
    }
    b_put(out, "FEn\xe7", 4); b_u32(out, (uint32_t)body.n); b_put(out, body.p, body.n);
    b_free(&body); b_free(&ob);
}
static void pkg_free(Pkg *pk) { nodes_free(&pk->top); nodes_free(&pk->objs); }
static Node *top_find(Pkg *pk, const char *tag)
{
    int i;
    for (i = 0; i < pk->top.n; i++) if (!memcmp(pk->top.v[i].tag, tag, 4)) return &pk->top.v[i];
    return NULL;
}

/* ------------------------------------------------------------------ objects */
static int obj_od(const Buf *o, Flds *od)   /* the ObjD fields of an FOb */
{
    Flds fs;
    int i, ok = 0;
    if (!f_parse(o->p, o->n, &fs)) { free(fs.f); return 0; }
    for (i = 0; i < fs.n; i++)
        if (f_is(&fs.f[i], "ObjD")) { ok = f_parse(fs.f[i].v, fs.f[i].n, od); break; }
    free(fs.f);
    return ok;
}
static int obj_name_is(const Buf *o, const char *name)
{
    Flds od;
    int i, r = 0;
    if (!obj_od(o, &od)) { free(od.f); return 0; }
    for (i = 0; i < od.n; i++)
        if (f_is(&od.f[i], "On")) {
            size_t l = strnlen((const char *)od.f[i].v, od.f[i].n);
            r = l == strlen(name) && !memcmp(od.f[i].v, name, l);
            break;
        }
    free(od.f);
    return r;
}
static uint32_t obj_guid(const Buf *o)
{
    Flds od;
    int i;
    uint32_t g = 0;
    if (!obj_od(o, &od)) { free(od.f); return 0; }
    for (i = 0; i < od.n; i++) if (f_is(&od.f[i], "OP") && od.f[i].n >= 4) { g = rd32(od.f[i].v); break; }
    free(od.f);
    return g;
}
static int find_obj(Pkg *pk, const char *name)
{
    int i;
    for (i = 0; i < pk->objs.n; i++)
        if (!memcmp(pk->objs.v[i].tag, "FOb\xea", 4) && obj_name_is(&pk->objs.v[i].d, name)) return i;
    return -1;
}

/* an ObjD with a new guid/name (and text, and resource index when res >= 0) */
static void od_rebuild(Buf *out, const Fld *odf, uint32_t guid, const char *name, const char *text, int res)
{
    Flds od;
    int i;
    size_t k;
    Buf v = { 0 };
    f_parse(odf->v, odf->n, &od);
    for (i = 0; i < od.n; i++) {
        const Fld *f = &od.f[i];
        v.n = 0;
        if (f_is(f, "On") && name) {                  /* name NULL: the object keeps its name */
            b_put(&v, name, strlen(name) + 1); b_pad4(&v);
        } else if (f_is(f, "OP") && f->n >= 16) {
            b_u32(&v, guid);
            if (name) b_u32(&v, hitz_fehash(name)); else b_put(&v, f->v + 4, 4);
            b_put(&v, f->v + 8, 4);
            if (res >= 0) b_u32(&v, (uint32_t)res); else b_put(&v, f->v + 12, 4);
            b_put(&v, f->v + 16, f->n - 16);
        } else if (f_is(f, "St") && text) {
            for (k = 0; k <= strlen(text); k++) b_u16(&v, (uint8_t)text[k]);
            b_pad4(&v);
        } else if (f_is(f, "Sb") && text) {
            b_u32(&v, (uint32_t)strlen(text) + 1);
        } else {
            b_put(&v, f->v, f->n);
        }
        f_put(out, f, v.p, (uint32_t)v.n);
    }
    free(od.f);
    b_free(&v);
}

/* the Init script's position key (the third Kd of the first script): 8 bytes at +4 */
static int obj_pos(const Flds *fs, uint8_t pos[8])
{
    int i, j, kd = 0;
    for (i = 0; i < fs->n; i++)
        if (f_is(&fs->f[i], "Scrp")) {
            Flds sf;
            int ok = 0;
            if (f_parse(fs->f[i].v, fs->f[i].n, &sf))
                for (j = 0; j < sf.n; j++)
                    if (f_is(&sf.f[j], "Kd") && ++kd == 3 && sf.f[j].n >= 12) { memcpy(pos, sf.f[j].v + 4, 8); ok = 1; break; }
            free(sf.f);
            return ok;
        }
    return 0;
}

/* a copy of any object: new guid/name, optional text and resource, moved by (dx, dy) in every script.
 * Each script keys its own position (the third Kd: id, x, y), and they need not agree (the pause list's
 * A icon sits at y 5 in Init and 6 elsewhere): every position any script keys is moved. */
static int clone_object(const Buf *src, Buf *out, uint32_t guid, const char *name, const char *text,
                        float dx, float dy, int res)
{
    Flds fs;
    uint8_t pos[8][8], np[8][8];
    int i, j, k, npos = 0;
    if (!f_parse(src->p, src->n, &fs) || !obj_pos(&fs, pos[0])) { free(fs.f); return 0; }
    npos = 1;
    for (i = 0; i < fs.n; i++)                       /* the other scripts' positions */
        if (f_is(&fs.f[i], "Scrp")) {
            Flds sf;
            int nk = 0;
            f_parse(fs.f[i].v, fs.f[i].n, &sf);
            for (j = 0; j < sf.n; j++)
                if (f_is(&sf.f[j], "Kd") && ++nk == 3 && sf.f[j].n >= 12) {
                    for (k = 0; k < npos && memcmp(pos[k], sf.f[j].v + 4, 8); k++) {}
                    if (k == npos && npos < 8) memcpy(pos[npos++], sf.f[j].v + 4, 8);
                }
            free(sf.f);
        }
    for (k = 0; k < npos; k++) {
        float x, y;
        memcpy(&x, pos[k], 4); memcpy(&y, pos[k] + 4, 4);
        x += dx; y += dy;
        memcpy(np[k], &x, 4); memcpy(np[k] + 4, &y, 4);
    }
    for (i = 0; i < fs.n; i++) {
        const Fld *f = &fs.f[i];
        Buf v = { 0 };
        if (f_is(f, "ObjD")) od_rebuild(&v, f, guid, name, text, res);
        else if (f_is(f, "Scrp")) {
            Flds sf;
            f_parse(f->v, f->n, &sf);
            for (j = 0; j < sf.n; j++) {
                if (f_is(&sf.f[j], "Kd")) {          /* every occurrence of the position */
                    Buf kv = { 0 };
                    size_t p = 0;
                    b_put(&kv, sf.f[j].v, sf.f[j].n);
                    while (p + 8 <= kv.n) {
                        for (k = 0; k < npos && memcmp(kv.p + p, pos[k], 8); k++) {}
                        if (k < npos) { memcpy(kv.p + p, np[k], 8); p += 8; }
                        else p++;
                    }
                    f_put(&v, &sf.f[j], kv.p, (uint32_t)kv.n);
                    b_free(&kv);
                } else f_put(&v, &sf.f[j], sf.f[j].v, sf.f[j].n);
            }
            free(sf.f);
        } else b_put(&v, f->v, f->n);
        f_put(out, f, v.p, (uint32_t)v.n);
        b_free(&v);
    }
    free(fs.f);
    return 1;
}

/* a copy of a list button: new guid/name/text, moved down by dy, its ACCEPT event renamed, and its
 * Button_Pressed responses replaced by `pressed` */
static int clone_button(const Buf *src, Buf *out, uint32_t guid, const char *name, float dy,
                        const char *event_from, const char *event_to, const Msg *pressed)
{
    Flds fs;
    uint8_t pos[8];
    float x, y;
    int i, j;
    if (!f_parse(src->p, src->n, &fs) || !obj_pos(&fs, pos)) { free(fs.f); return 0; }
    memcpy(&x, pos, 4); memcpy(&y, pos + 4, 4);
    y += dy;
    for (i = 0; i < fs.n; i++) {
        const Fld *f = &fs.f[i];
        Buf v = { 0 };
        if (f_is(f, "ObjD")) od_rebuild(&v, f, guid, name, name, -1);
        else if (f_is(f, "Scrp")) {
            Flds sf;
            f_parse(f->v, f->n, &sf);
            for (j = 0; j < sf.n; j++) {
                const Fld *g = &sf.f[j];
                if (f_is(g, "Kd") && g->n >= 12 && !memcmp(g->v + 4, pos, 8)) {
                    Buf kv = { 0 };
                    b_put(&kv, g->v, g->n);
                    memcpy(kv.p + 4, &x, 4); memcpy(kv.p + 8, &y, 4);
                    f_put(&v, g, kv.p, (uint32_t)kv.n);
                    b_free(&kv);
                } else if (f_is(g, "EV") && g->n >= 4 && rd32(g->v) == hitz_fehash(event_from)) {
                    Buf ev = { 0 };
                    b_u32(&ev, hitz_fehash(event_to)); b_put(&ev, g->v + 4, g->n - 4);
                    f_put(&v, g, ev.p, (uint32_t)ev.n);
                    b_free(&ev);
                } else f_put(&v, g, g->v, g->n);
            }
            free(sf.f);
        } else if (f_is(f, "MsgR")) {
            static Msgs ms;
            uint32_t bp = hitz_fehash("Button_Pressed");
            if (!msgr_parse(f->v, f->n, &ms)) { free(fs.f); b_free(&v); return 0; }
            for (j = 0; j < ms.n; j++)
                if (ms.m[j].m == bp) { ms.m[j].n = pressed->n; memcpy(ms.m[j].r, pressed->r, sizeof(Resp) * pressed->n); }
            msgr_build(&v, &ms);
        } else b_put(&v, f->v, f->n);
        f_put(out, f, v.p, (uint32_t)v.n);
        b_free(&v);
    }
    free(fs.f);
    return 1;
}

/* point an object's focus moves (kind 256) for the given pad messages at guid */
static int retarget_focus(Buf *obj, const uint32_t *msgs, int nm, uint32_t guid)
{
    Flds fs;
    Buf out = { 0 };
    int i, j, k;
    if (!f_parse(obj->p, obj->n, &fs)) { free(fs.f); return 0; }
    for (i = 0; i < fs.n; i++) {
        const Fld *f = &fs.f[i];
        if (f_is(f, "MsgR")) {
            static Msgs ms;
            Buf v = { 0 };
            if (!msgr_parse(f->v, f->n, &ms)) { free(fs.f); b_free(&out); return 0; }
            for (j = 0; j < ms.n; j++)
                for (k = 0; k < nm; k++)
                    if (ms.m[j].m == msgs[k]) {
                        int r;
                        for (r = 0; r < ms.m[j].n; r++) if (ms.m[j].r[r].k == 256) ms.m[j].r[r].v = guid;
                    }
            msgr_build(&v, &ms);
            f_put(&out, f, v.p, (uint32_t)v.n);
            b_free(&v);
        } else f_put(&out, f, f->v, f->n);
    }
    free(fs.f);
    b_free(obj);
    *obj = out;
    return 1;
}

/* append a resource (kind 1 texture) to a package; returns its index, or -1 */
static int add_resource(Pkg *pk, const char *path, uint32_t kind)
{
    Node *res = top_find(pk, "Res\xcc"), *hd = pk->top.n ? &pk->top.v[0] : NULL;
    const uint8_t *d;
    uint32_t nl, rql, count, i, end = 0;
    const uint8_t *names, *rest, *rq;
    Buf out = { 0 }, nb = { 0 }, rb = { 0 };
    if (!res || !hd || memcmp(hd->tag, "PkHd", 4) || hd->d.n < 12 || res->d.n < 16) return -1;
    d = res->d.p;
    if (memcmp(d, "RsNm", 4)) return -1;
    nl = rd32(d + 4);
    if (8 + (size_t)nl + 8 > res->d.n) return -1;
    names = d + 8; rest = d + 8 + nl;
    if (memcmp(rest, "RsRq", 4)) return -1;
    rql = rd32(rest + 4); rq = rest + 8;
    if ((size_t)(rq - d) + rql > res->d.n || rql < 4) return -1;
    count = rd32(rq);
    if (4 + 24 * (size_t)count > rql) return -1;
    for (i = 0; i < count; i++) {
        uint32_t o = rd32(rq + 4 + 24 * i + 4);
        if (o >= nl) return -1;
        o += (uint32_t)strnlen((const char *)names + o, nl - o) + 1;
        if (o > end) end = o;
    }
    b_put(&nb, names, end); b_put(&nb, path, strlen(path) + 1); b_pad4(&nb);
    b_u32(&rb, count + 1);
    b_put(&rb, rq + 4, 24 * (size_t)count);
    b_u32(&rb, hitz_fehash(path)); b_u32(&rb, end); b_u32(&rb, kind); b_u32(&rb, 0); b_u32(&rb, 0); b_u32(&rb, 0);
    b_put(&out, "RsNm", 4); b_u32(&out, (uint32_t)nb.n); b_put(&out, nb.p, nb.n);
    b_put(&out, "RsRq", 4); b_u32(&out, (uint32_t)rb.n); b_put(&out, rb.p, rb.n);
    b_put(&out, rq + rql, res->d.n - (size_t)(rq + rql - d));
    b_free(&nb); b_free(&rb);
    b_free(&res->d);
    res->d = out;
    wr32(hd->d.p + 8, count + 1);
    return (int)count;
}

/* rewrite the Mt lists of the Targ chunks: fn appends targets to a message's list */
typedef void (*TargFn)(uint32_t *vals, int *n, int cap, void *ctx);
static void retarget(Pkg *pk, TargFn fn, void *ctx)
{
    int i, j;
    for (i = 0; i < pk->top.n; i++) {
        Node *c = &pk->top.v[i];
        Flds fs;
        Buf out = { 0 };
        if (memcmp(c->tag, "Targ", 4)) continue;
        if (!f_parse(c->d.p, c->d.n, &fs)) { free(fs.f); continue; }
        for (j = 0; j < fs.n; j++) {
            const Fld *f = &fs.f[j];
            if (f_is(f, "Mt")) {
                uint32_t vals[512];
                int n = (int)(f->n / 4), k;
                Buf v = { 0 };
                if (n > 256) n = 256;
                for (k = 0; k < n; k++) vals[k] = rd32(f->v + 4 * k);
                fn(vals, &n, 512, ctx);
                for (k = 0; k < n; k++) b_u32(&v, vals[k]);
                f_put(&out, f, v.p, (uint32_t)v.n);
                b_free(&v);
            } else f_put(&out, f, f->v, f->n);
        }
        free(fs.f);
        b_free(&c->d);
        c->d = out;
    }
}

/* ------------------------------------------------------------------ the two patches */
typedef struct { uint32_t adv, guid; uint32_t want[7]; } PauseTarg;
static void pause_targ(uint32_t *vals, int *n, int cap, void *ctx)
{
    PauseTarg *t = (PauseTarg *)ctx;
    int k, has = 0, msg = 0;
    if (*n < 1) return;
    for (k = 1; k < *n; k++) if (vals[k] == t->adv) has = 1;
    for (k = 0; k < 7; k++) if (vals[0] == t->want[k]) msg = 1;
    if (has && msg && *n < cap) vals[(*n)++] = t->guid;
}

static int patch_pause_options(Pkg *pk)
{
    int ai = find_obj(pk, "ADVANCED OPTIONS"), gi = find_obj(pk, "GAME OPTIONS"), i;
    uint32_t guid = GUID_BASE + 1;
    uint32_t downs[3] = { hitz_fehash("Pad_Down"), hitz_fehash("Pad_DownLeft"), hitz_fehash("Pad_DownRight") };
    uint32_t ups[3] = { hitz_fehash("Pad_Up"), hitz_fehash("Pad_UpLeft"), hitz_fehash("Pad_UpRight") };
    Msg pressed;
    Buf nb = { 0 };
    PauseTarg t;
    Node *mn;
    if (ai < 0 || gi < 0) return 0;
    t.adv = obj_guid(&pk->objs.v[ai].d);
    t.guid = guid;
    memset(&pressed, 0, sizeof pressed);
    pressed.n = 1; pressed.r[0].k = 1; pressed.r[0].v = hitz_fehash("accept"); pressed.r[0].t = guid;
    /* the new button flashes (its own 'accept') and fires RECOMP SELECTED; the list stays as it is */
    if (!clone_button(&pk->objs.v[ai].d, &nb, guid, hitz_caps(HITZ_OPTIONS_NAME), 24.0f,
                      "ADVANCED OPTIONS SELECTED", HITZ_FE_EVT_SETTINGS, &pressed)) { b_free(&nb); return 0; }
    /* wrap-around: ADVANCED goes down to us, we go down to GAME, GAME goes up to us */
    if (!retarget_focus(&pk->objs.v[ai].d, downs, 3, guid) || !retarget_focus(&pk->objs.v[gi].d, ups, 3, guid)) { b_free(&nb); return 0; }
    if (!nodes_insert(&pk->objs, ai + 1, "FOb\xea", &nb)) { b_free(&nb); return 0; }
    for (i = 0; i < pk->objs.n; i++)
        if (!memcmp(pk->objs.v[i].tag, "Butn", 4) && pk->objs.v[i].d.n >= 4) {
            uint32_t c = rd32(pk->objs.v[i].d.p) + 1;
            pk->objs.v[i].d.n = 4;
            wr32(pk->objs.v[i].d.p, c);
        }
    /* message routing: the button messages, and Pad_Down (we answer it now) */
    t.want[0] = hitz_fehash("accept"); t.want[1] = hitz_fehash("Button_Highlight");
    t.want[2] = hitz_fehash("Button_Pressed"); t.want[3] = hitz_fehash("Button_UnHighlight");
    t.want[4] = downs[0]; t.want[5] = downs[1]; t.want[6] = downs[2];
    retarget(pk, pause_targ, &t);
    for (i = 0; i < pk->top.n; i++) {
        mn = &pk->top.v[i];
        if (!memcmp(mn->tag, "MsgN", 4)) {
            Buf nm = { 0 };
            b_put(&nm, HITZ_FE_EVT_SETTINGS, sizeof HITZ_FE_EVT_SETTINGS); b_pad4(&nm);
            b_put(&mn->d, "MN", 2); b_u16(&mn->d, (uint32_t)nm.n); b_put(&mn->d, nm.p, nm.n);
            b_put(&mn->d, "MC\x04\x00", 4); b_u32(&mn->d, 0);
            b_free(&nm);
        }
    }
    return 1;
}

/* The advances of MED_ITAL_15 (the prompts' font) for ' ' .. 'Z' (FE/fonts.cmn): the game's, or the active
 * mod's when it has a font of its own there (ital_load). */
#define ITAL_N 59
static const unsigned char k_ital_adv[ITAL_N] = {
        6, 9, 8, 16, 14, 25, 20, 5, 9, 9, 14, 17, 8, 9, 8, 10,             /* ' ' .. '/' */
        18, 12, 17, 16, 18, 17, 18, 16, 17, 18, 8, 9, 14, 14, 14, 13,      /* '0' .. '?' */
        14, 23, 20, 17, 21, 18, 18, 18, 20, 10, 13, 19, 15, 25, 20, 20,    /* '@' .. 'O' */
        20, 20, 19, 18, 17, 18, 17, 25, 19, 18, 17 };                      /* 'P' .. 'Z' */
static float s_ital_adv[ITAL_N];
static uint32_t s_ital_sig;              /* 0: the game's; else a sum of the mod's (the menus' stamp) */

/* buf: a fonts.cmn (the mod's), or NULL. Its entry whose sheet is med_ital_15.tga: [0x80015011 len]
 * [0x00015010 len: -1, count, ..., 32-byte glyphs from +20: u16 code, u16, f32 x y w h advance offset, u32] */
static void ital_load(const uint8_t *b, size_t n)
{
    size_t p;
    uint32_t i;
    for (i = 0; i < ITAL_N; i++) s_ital_adv[i] = k_ital_adv[i];
    s_ital_sig = 0;
    for (p = 0; b && p + 64 < n; p += 4) {
        uint32_t id, id2, len, ml, cnt;
        const uint8_t *m, *tex;
        memcpy(&id, b + p, 4); memcpy(&id2, b + p + 8, 4);
        if (id != 0x80015011u || id2 != 0x00015010u) continue;
        memcpy(&len, b + p + 4, 4); memcpy(&ml, b + p + 12, 4);
        if (len > n - p - 8 || ml > len - 8 || ml < 20 || len - 8 - ml < 32) continue;
        m = b + p + 16; tex = m + ml;
        if (memcmp(tex, "gmIX", 4) || memcmp(tex + 12, "med_ital_15.tga", 15)) { p += 4 + (len & ~3u); continue; }
        memcpy(&cnt, m + 4, 4);
        for (i = 0; i < cnt && 20 + 32 * (i + 1) <= ml; i++) {
            uint16_t c;
            float adv;
            memcpy(&c, m + 20 + 32 * i, 2); memcpy(&adv, m + 20 + 32 * i + 20, 4);
            if (c < ' ' || c > 'Z' || !(adv >= 0 && adv < 200)) continue;
            s_ital_adv[c - ' '] = adv;
            s_ital_sig = s_ital_sig * 33u + (uint32_t)(adv * 16.0f) + c;
        }
        if (!s_ital_sig) s_ital_sig = 1;
        return;
    }
}

/* the width of a prompt word at `scale`, so labels can be placed by where their text starts */
static float ital_width(const char *t, float scale)
{
    float w = 0;
    if (s_ital_adv[0] == 0) ital_load(NULL, 0);
    for (; *t; t++) {
        int c = (unsigned char)*t;
        if (c >= 'a' && c <= 'z') c -= 32;
        w += (c >= ' ' && c <= 'Z' ? s_ital_adv[c - ' '] : 14) * scale;
    }
    return w;
}

/* ------------------------------------------------------------------ the title screen: a mod's subtitle */
/* The active mod's subtitle (mod.ini [mod] subtitle=) under the HITZ logo on title.fng (the fire and
 * the logo stay as they are). A copy of PRESS START BUTTON (MED_ITAL_15) made static: only its Init
 * script, no chain to Glow, no message responses; light grey at 0.8 (smaller for long text), 28 units
 * up: between the logo's foot (~ +95) and the prompt (+140). */
static char s_subtitle[96];
void hitz_fe_patch_set_subtitle(const char *s)
{
    size_t i, k = 0;
    for (i = 0; s && s[i] && k + 1 < sizeof s_subtitle; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c >= 'a' && c <= 'z') c -= 32;
        if (c < ' ' || c > 'Z') c = ' ';               /* the font's cells: ' ' .. 'Z' */
        if (c == ' ' && (k == 0 || s_subtitle[k - 1] == ' ')) continue;
        s_subtitle[k++] = (char)c;
    }
    while (k && s_subtitle[k - 1] == ' ') k--;
    s_subtitle[k] = 0;
}
const char *hitz_fe_patch_subtitle(void) { return s_subtitle; }

/* A picture instead (mod.ini subtitle_image=): an Image object (a copy of BACK BLACK, centred on its
 * position) showing title_puck_ps2.tga -- the PS2 build's puck, in the Xbox asynch bundle but never
 * drawn -- which the mod replaces like any texture (textures\<its key>_*.png, the Mod Studio writes
 * it). Sized to the picture's shape: 34 units high (the subtitle line), at most 420 wide. */
#define SUBTITLE_TEX "\\project\\Hitz2003\\Art\\FE\\Asynch\\TITLE_PUCK_PS2.tga"
static int s_sub_w, s_sub_h;
void hitz_fe_patch_set_subtitle_image(int w, int h) { s_sub_w = w > 0 && h > 0 ? w : 0; s_sub_h = w > 0 && h > 0 ? h : 0; }

/* A mod's whole title screen (mod.ini title_image=): an Image object over BACK BLACK showing 256_128.tga
 * (a placeholder in the FE bundles that no screen draws), which the renderer replaces with the mod's
 * picture (backend_d3d11.c, pack_init: key HITZ_TITLE_TEX_KEY). 640 x 480: it fills the screen, wide
 * screens too (a full-width draw is stretched to the edges), so the picture is made 16:9. title_fire=0,
 * title_logo=0 and title_puck=0 hide the fire, the logo and the puck under its year over it; title_logo_image=
 * replaces the logo (backend_d3d11.c). */
#define TITLE_TEX "\\project\\Hitz2003\\Art\\FE\\Asynch\\256_128.tga"
static int s_title_full, s_title_nofire, s_title_nologo, s_title_nopuck;
void hitz_fe_patch_set_title(int full, int fire, int logo, int puck) { s_title_full = full; s_title_nofire = !fire; s_title_nologo = !logo; s_title_nopuck = !puck; }
/* where the logo goes (title_logo_x / _y: its centre's move in screen units, + right / down; title_logo_scale)
 * and where the line under it goes (subtitle_x / _y: the line's centre; default 0, 112). The fire and the
 * puck follow the logo: they are FIRE GROUP's children, and OVER HITZ (the logo's top layer) moves with it. */
static float s_logo_dx, s_logo_dy, s_logo_sc = 1.0f, s_sub_x = 0.0f, s_sub_y = 112.0f;
void hitz_fe_patch_set_title_layout(float lx, float ly, float ls, float sx, float sy)
{
    s_logo_dx = lx; s_logo_dy = ly; s_logo_sc = ls > 0.05f && ls < 8.0f ? ls : 1.0f; s_sub_x = sx; s_sub_y = sy;
}

/* an Image object (a copy of BACK BLACK: its Init only, white) showing resource res, centred at (x, y, z),
 * size w x h, inserted after object `after` */
static int image_obj_of(Pkg *pk, const char *src, int after, uint32_t guid, const char *name, int res, float x, float y, float z, float ww, float hh)
{
    int bi = find_obj(pk, src), i, j, scripts = 0;
    Buf b = { 0 }, out = { 0 };
    Flds fs;
    if (bi < 0 || res < 0) return 0;
    if (!clone_object(&pk->objs.v[bi].d, &b, guid, name, NULL, 0.0f, 0.0f, res) ||
        !f_parse(b.p, b.n, &fs)) { b_free(&b); return 0; }
    for (i = 0; i < fs.n; i++) {
        const Fld *f = &fs.f[i];
        if (f_is(f, "MsgR")) continue;
        if (f_is(f, "Scrp")) {
            Flds sf;
            Buf v = { 0 };
            int kd = 0;
            if (scripts++) continue;
            f_parse(f->v, f->n, &sf);
            for (j = 0; j < sf.n; j++) {
                const Fld *g = &sf.f[j];
                if (f_is(g, "Sc")) continue;
                if (f_is(g, "Kd") && g->n >= 12) {
                    Buf kv = { 0 };
                    b_put(&kv, g->v, g->n);
                    kd++;
                    if (kd == 1 && kv.n >= 20) { wr32(kv.p + 4, 255); wr32(kv.p + 8, 255); wr32(kv.p + 12, 255); wr32(kv.p + 16, 255); }
                    if (kd == 3 && kv.n >= 16) { memcpy(kv.p + 4, &x, 4); memcpy(kv.p + 8, &y, 4); memcpy(kv.p + 12, &z, 4); }
                    if (kd == 5 && kv.n >= 16) { float d = 0.0f; memcpy(kv.p + 4, &ww, 4); memcpy(kv.p + 8, &hh, 4); memcpy(kv.p + 12, &d, 4); }
                    f_put(&v, g, kv.p, (uint32_t)kv.n);
                    b_free(&kv);
                } else f_put(&v, g, g->v, g->n);
            }
            free(sf.f);
            f_put(&out, f, v.p, (uint32_t)v.n);
            b_free(&v);
        } else f_put(&out, f, f->v, f->n);
    }
    free(fs.f);
    b_free(&b);
    if (!nodes_insert(&pk->objs, after + 1, "FOb\xea", &out)) { b_free(&out); return 0; }
    return 1;
}
static int image_obj(Pkg *pk, int after, uint32_t guid, const char *name, int res, float x, float y, float z, float ww, float hh)
{
    return image_obj_of(pk, "BACK BLACK", after, guid, name, res, x, y, z, ww, hh);
}

/* The edition's tab under the game's own HITZ logo, as the launcher's lockup V1 has it (scripts/make_title_tab.py):
 * in place of the RINKMASTERED line when the line would read the edition's name and the logo is the game's (no
 * mod logo picture, the logo shown). A copy of UNDER HITZ (a FIRE GROUP child: it zooms and hides with the logo),
 * deeper than the logo and the puck, showing title_puck_ps2.tga, which the renderer replaces with the tab
 * (patches\FE\title_tab.png, written by hitz_fe_patch_ensure; backend_d3d11.c). */
#include "hitz_title_tab_data.h"
static int s_title_tab = 1;                  /* the logo is the game's (kernel_path.c clears it for a mod's) */
void hitz_fe_patch_set_title_tab(int on) { s_title_tab = on ? 1 : 0; }
static int s_sub_off;                        /* mod.ini subtitle_show=0: nothing under the logo, not even the edition's line */
void hitz_fe_patch_set_subtitle_off(int off) { s_sub_off = off ? 1 : 0; }
static int title_tab_on(void) { return s_title_tab && !s_sub_off && !s_subtitle[0] && !s_title_full && !s_sub_w && !s_title_nologo; }
static char s_tab_png[2][800];               /* the tab's two pictures (plate, letters), when it is in use (for the renderer) */
const char *hitz_title_tab_png(int front) { return s_tab_png[front ? 1 : 0][0] ? s_tab_png[front ? 1 : 0] : NULL; }
#define TITLE_TAB_RAISE 10.0f                /* the whole logo moves up this much with the tab: clear of PRESS START (user) */
static int title_tab(Pkg *pk)
{   /* two layers, as on the lockup: the plate behind the logo and the puck, the letters in front of them; inserted
     * after FIRE GROUP (its children follow it), the letters first so the plate ends up first */
    int fg = find_obj(pk, "FIRE GROUP");
    if (fg < 0) return 0;
    return image_obj_of(pk, "UNDER HITZ", fg, GUID_BASE + 0x44, "RINKMASTERED TAB LETTERS", add_resource(pk, TITLE_TEX, 1),
                        HITZ_TITLE_TAB_X, HITZ_TITLE_TAB_Y, HITZ_TITLE_TAB_ZF, HITZ_TITLE_TAB_W, HITZ_TITLE_TAB_H) &&
           image_obj_of(pk, "UNDER HITZ", fg, GUID_BASE + 0x43, "RINKMASTERED TAB", add_resource(pk, SUBTITLE_TEX, 1),
                        HITZ_TITLE_TAB_X, HITZ_TITLE_TAB_Y, HITZ_TITLE_TAB_Z, HITZ_TITLE_TAB_W, HITZ_TITLE_TAB_H);
}

static int patch_title_line(Pkg *pk);
static int title_image(Pkg *pk, int after)
{
    float hh = 34.0f, ww = hh * (float)s_sub_w / (float)s_sub_h;
    if (ww > 420.0f) { hh *= 420.0f / ww; ww = 420.0f; }
    return image_obj(pk, after, GUID_BASE + 0x41, "MOD SUBTITLE IMAGE", add_resource(pk, SUBTITLE_TEX, 1), s_sub_x, s_sub_y, 100.0f, ww, hh);
}

/* an object made invisible: alpha 0 in every key of every script's colour track (the first track) */
static void hide_obj(Pkg *pk, const char *name)
{
    int oi = find_obj(pk, name), i, j;
    Buf out = { 0 };
    Flds fs;
    if (oi < 0 || !f_parse(pk->objs.v[oi].d.p, pk->objs.v[oi].d.n, &fs)) return;
    for (i = 0; i < fs.n; i++) {
        const Fld *f = &fs.f[i];
        if (f_is(f, "Scrp")) {
            Flds sf;
            Buf v = { 0 };
            int fi = 0;
            f_parse(f->v, f->n, &sf);
            for (j = 0; j < sf.n; j++) {
                const Fld *g = &sf.f[j];
                if (f_is(g, "FI")) fi++;
                if (f_is(g, "Kd") && fi == 1 && g->n >= 20) {   /* keys of 20 bytes: time, B G R A (later keys: changes) */
                    Buf kv = { 0 };
                    size_t k;
                    b_put(&kv, g->v, g->n);
                    for (k = 16; k + 4 <= kv.n; k += 20) wr32(kv.p + k, 0);
                    f_put(&v, g, kv.p, (uint32_t)kv.n);
                    b_free(&kv);
                } else f_put(&v, g, g->v, g->n);
            }
            free(sf.f);
            f_put(&out, f, v.p, (uint32_t)v.n);
            b_free(&v);
        } else f_put(&out, f, f->v, f->n);
    }
    free(fs.f);
    b_free(&pk->objs.v[oi].d);
    pk->objs.v[oi].d = out;
}

/* An object moved and scaled about a pivot, in every script: the position track's first key (the rest
 * are changes from it) becomes pivot + d + (pos - pivot) * sc, the size track's keys are scaled. Tracks
 * by order: colour, (pivot), position, rotation, size. */
static void place_obj(Pkg *pk, const char *name, float px, float py, float dx, float dy, float sc)
{
    int oi = find_obj(pk, name), i, j;
    Buf out = { 0 };
    Flds fs;
    if (oi < 0 || !f_parse(pk->objs.v[oi].d.p, pk->objs.v[oi].d.n, &fs)) return;
    for (i = 0; i < fs.n; i++) {
        const Fld *f = &fs.f[i];
        if (f_is(f, "Scrp")) {
            Flds sf;
            Buf v = { 0 };
            int fi = 0;
            f_parse(f->v, f->n, &sf);
            for (j = 0; j < sf.n; j++) {
                const Fld *g = &sf.f[j];
                if (f_is(g, "FI")) fi++;
                if (f_is(g, "Kd") && (fi == 3 || fi == 5) && g->n >= 16) {
                    Buf kv = { 0 };
                    float x, y;
                    size_t k;
                    b_put(&kv, g->v, g->n);
                    if (fi == 3) {                                  /* position: the first key */
                        memcpy(&x, kv.p + 4, 4); memcpy(&y, kv.p + 8, 4);
                        x = px + dx + (x - px) * sc; y = py + dy + (y - py) * sc;
                        memcpy(kv.p + 4, &x, 4); memcpy(kv.p + 8, &y, 4);
                    } else                                          /* size: every key (16 bytes: time, x y z) */
                        for (k = 0; k + 16 <= kv.n; k += 16) {
                            memcpy(&x, kv.p + k + 4, 4); memcpy(&y, kv.p + k + 8, 4);
                            x *= sc; y *= sc;
                            memcpy(kv.p + k + 4, &x, 4); memcpy(kv.p + k + 8, &y, 4);
                        }
                    f_put(&v, g, kv.p, (uint32_t)kv.n);
                    b_free(&kv);
                } else f_put(&v, g, g->v, g->n);
            }
            free(sf.f);
            f_put(&out, f, v.p, (uint32_t)v.n);
            b_free(&v);
        } else f_put(&out, f, f->v, f->n);
    }
    free(fs.f);
    b_free(&pk->objs.v[oi].d);
    pk->objs.v[oi].d = out;
}

/* The title screen: the mod's whole picture (title_image), the fire and logo hidden (title_fire=0,
 * title_logo=0), and the line under the logo: the mod's text or picture, else the edition's name
 * (none over a mod's whole picture) */
static int patch_title(Pkg *pk)
{
    int bi = find_obj(pk, "BACK BLACK");
    if (s_title_full && bi >= 0 && !image_obj(pk, bi, GUID_BASE + 0x42, "MOD TITLE IMAGE", add_resource(pk, TITLE_TEX, 1),
                                              0.0f, 0.0f, 1100.0f, 640.0f, 480.0f))
        return 0;
    {
        float ldy = s_logo_dy - (title_tab_on() ? TITLE_TAB_RAISE : 0.0f);   /* with the tab under it, the logo sits higher */
        if (s_logo_dx != 0.0f || ldy != 0.0f || s_logo_sc != 1.0f) {
            /* FIRE GROUP sits at (-1, 32.5) (its children: the pucks, the fire, the logo's under layer); OVER HITZ
             * is scaled about the same point so the two layers stay together */
            place_obj(pk, "FIRE GROUP", -1.0f, 32.5f, s_logo_dx, ldy, s_logo_sc);
            place_obj(pk, "OVER HITZ", -1.0f, 32.5f, s_logo_dx, ldy, s_logo_sc);
        }
    }
    if (s_title_nofire) hide_obj(pk, "FE_Flame_Puck(24)");
    if (s_title_nologo) { hide_obj(pk, "OVER HITZ"); hide_obj(pk, "UNDER HITZ"); }
    if (s_title_nopuck) { hide_obj(pk, "puck"); hide_obj(pk, "under puck"); }
    return patch_title_line(pk);
}

static int patch_title_line(Pkg *pk)
{
    int si = find_obj(pk, "START"), i, j, scripts = 0;
    const char *line = s_subtitle[0] ? s_subtitle : s_title_full ? "" : hitz_caps(HITZ_EDITION);
    float scale = 0.8f, w = ital_width(line, 1.0f);
    Buf b = { 0 }, out = { 0 };
    Flds fs;
    if (si < 0) return 0;
    if (s_sub_off) return 1;                           /* the mod shows nothing under its logo */
    if (s_sub_w) return title_image(pk, si);           /* a picture takes the line's place */
    if (title_tab_on()) return title_tab(pk);          /* the edition's tab under the game's logo */
    if (!line[0]) return 1;
    if (w * scale > 520.0f) scale = 520.0f / w;
    if (!clone_object(&pk->objs.v[si].d, &b, GUID_BASE + 0x40, "MOD SUBTITLE", line, s_sub_x, s_sub_y - 140.0f, -1) ||
        !f_parse(b.p, b.n, &fs)) { b_free(&b); return 0; }
    for (i = 0; i < fs.n; i++) {
        const Fld *f = &fs.f[i];
        if (f_is(f, "MsgR")) continue;
        if (f_is(f, "Scrp")) {
            Flds sf;
            Buf v = { 0 };
            int kd = 0;
            if (scripts++) continue;                      /* Init only */
            f_parse(f->v, f->n, &sf);
            for (j = 0; j < sf.n; j++) {
                const Fld *g = &sf.f[j];
                if (f_is(g, "Sc")) continue;              /* no chain to Glow */
                if (f_is(g, "Kd") && g->n >= 16) {
                    Buf kv = { 0 };
                    b_put(&kv, g->v, g->n);
                    kd++;
                    if (kd == 1 && kv.n >= 20) { wr32(kv.p + 4, 225); wr32(kv.p + 8, 225); wr32(kv.p + 12, 225); wr32(kv.p + 16, 255); }   /* B G R A */
                    if (kd == 5) { memcpy(kv.p + 4, &scale, 4); memcpy(kv.p + 8, &scale, 4); }
                    f_put(&v, g, kv.p, (uint32_t)kv.n);
                    b_free(&kv);
                } else f_put(&v, g, g->v, g->n);
            }
            free(sf.f);
            f_put(&out, f, v.p, (uint32_t)v.n);
            b_free(&v);
        } else f_put(&out, f, f->v, f->n);
    }
    free(fs.f);
    b_free(&b);
    if (!nodes_insert(&pk->objs, si + 1, "FOb\xea", &out)) { b_free(&out); return 0; }
    return 1;
}

/* copies are message targets wherever their originals are (shown and hidden with them) */
typedef struct { int n; uint32_t from[8], to[8]; } MainTarg;
static void main_targ(uint32_t *vals, int *n, int cap, void *ctx)
{
    MainTarg *t = (MainTarg *)ctx;
    int k, j, n0 = *n;
    for (k = 1; k < n0; k++)
        for (j = 0; j < t->n; j++)
            if (vals[k] == t->from[j] && *n < cap) vals[(*n)++] = t->to[j];
}

/* clone object `at` into a new object inserted after `after`, and target it where `at` is */
static int add_copy(Pkg *pk, MainTarg *t, int at, int *after, uint32_t guid, const char *name, const char *text,
                    float dx, float dy, int res)
{
    Buf b = { 0 };
    if (!clone_object(&pk->objs.v[at].d, &b, guid, name, text, dx, dy, res)) { b_free(&b); return 0; }
    t->from[t->n] = obj_guid(&pk->objs.v[at].d); t->to[t->n] = guid; t->n++;
    if (!nodes_insert(&pk->objs, *after + 1, "FOb\xea", &b)) { b_free(&b); return 0; }
    (*after)++;
    return 1;
}

static int patch_main_menu(Pkg *pk)
{
    int ii = find_obj(pk, "ACCEPT_BUTTON Copy(59)"), ti = find_obj(pk, "SELECT HELP Copy(60)"), res, vres, i, after;
    MainTarg t;
    if (ii < 0 || ti < 0) return 0;
    res = add_resource(pk, "\\Project\\Hitz2003\\Art\\FE\\Textures\\platSpecific\\xbox\\BACK_BUTTON.tga", 1);
    vres = add_resource(pk, VIEW_TEXTURE, 1);
    if (res < 0 || vres < 0) return 0;
    /* A second row, one line (26) down: [B] QUIT under [A] SELECT and [View] <edition> under [LB] HELP.
     * The labels are centred on their position (Sj 5), so each is placed by its width to start 13 units
     * right of its icon's centre, as SELECT (icon -254, text from -241) and HELP (-124, -111) do. The
     * copies come from the HELP pair: icon at -124, label centred at -80, MED_ITAL_15 at 0.8. */
    {
        const char *quit = "QUIT", *ed = hitz_caps(HITZ_EDITION);
        float qdx = (-241.0f + ital_width(quit, 0.8f) / 2) + 80.0f, edx = (-111.0f + ital_width(ed, 0.8f) / 2) + 80.0f;
        memset(&t, 0, sizeof t);
        after = ti;
        if (!add_copy(pk, &t, ii, &after, GUID_BASE + 2, "RECOMP EXIT BUTTON", NULL, -130.0f, 26.0f, res) ||
            !add_copy(pk, &t, ti, &after, GUID_BASE + 3, "RECOMP EXIT HELP", quit, qdx, 26.0f, -1) ||
            !add_copy(pk, &t, ii, &after, GUID_BASE + 4, "RECOMP OPTIONS BUTTON", NULL, 0.0f, 26.0f, vres) ||
            !add_copy(pk, &t, ti, &after, GUID_BASE + 5, "RECOMP OPTIONS HELP", ed, edx, 26.0f, -1))
            return 0;
    }
    /* B: the package passes Pad_Back on to the screen's code as RECOMP EXIT (kind 2 = to the code);
     * the game never sees Pad_Back on this screen itself */
    for (i = 0; i < pk->top.n; i++)
        if (!memcmp(pk->top.v[i].tag, "PkgR", 4)) {
            static Msgs ms;
            ms.n = 1; ms.m[0].m = hitz_fehash("Pad_Back"); ms.m[0].n = 1;
            ms.m[0].r[0].k = 2; ms.m[0].r[0].v = hitz_fehash(HITZ_FE_EVT_EXIT); ms.m[0].r[0].t = 0;
            msgr_build(&pk->top.v[i].d, &ms);
        }
    retarget(pk, main_targ, &t);   /* wherever the HELP prompt is a message target, so are we */
    return 1;
}

/* the main menu's help page: a line for the edition's options under OPTIONS (the white line and its
 * cyan name, copied 28 units down: the page's own spacing). \x95 is the help font's button cell that
 * the glyph layer draws as View. */
static int patch_help_main(Pkg *pk)
{
    int wi = find_obj(pk, "MED_BOLD_16(1644)"), ci = find_obj(pk, "MED_BOLD_16(1662)"), after;
    char line[160];
    MainTarg t;
    if (wi < 0 || ci < 0) return 0;
    /* short enough to end inside the frame (the page's longest line, EXHIBITION's, is 60 characters) */
    snprintf(line, sizeof line, "%s - PRESS \x95 FOR GRAPHICS AND MODS", hitz_caps(HITZ_OPTIONS_NAME));
    memset(&t, 0, sizeof t);
    after = ci > wi ? ci : wi;
    if (!add_copy(pk, &t, wi, &after, GUID_BASE + 6, "RECOMP HELP LINE", line, 0.0f, 28.0f, -1) ||
        !add_copy(pk, &t, ci, &after, GUID_BASE + 7, "RECOMP HELP NAME", hitz_caps(HITZ_OPTIONS_NAME), 0.0f, 28.0f, -1))
        return 0;
    retarget(pk, main_targ, &t);
    return 1;
}

/* the pause lists: [View] <edition> left of [A] SELECT. Those labels are left-aligned (Sj 0) 13 units right
 * of their icon (A at 137, SELECT from 150, MED_ITAL_15 at 0.7); the copy ends 8 units clear of the A. */
static int patch_pause_list(Pkg *pk)
{
    int ai = find_obj(pk, "ACCEPT_BUTTON(202)"), si = find_obj(pk, "MED_ITAL_15(203)"), vres, after;
    const char *name = hitz_caps(HITZ_EDITION);
    float dx = -(13.0f + ital_width(name, 0.7f) + 8.0f + 12.0f);   /* text end at the A's left edge (-12) - 8 */
    MainTarg t;
    if (ai < 0 || si < 0) return 0;
    vres = add_resource(pk, VIEW_TEXTURE, 1);
    if (vres < 0) return 0;
    memset(&t, 0, sizeof t);
    after = si > ai ? si : ai;
    if (!add_copy(pk, &t, ai, &after, GUID_BASE + 8, "RECOMP OPTIONS BUTTON", NULL, dx, 0.0f, vres) ||
        !add_copy(pk, &t, si, &after, GUID_BASE + 9, "RECOMP OPTIONS HELP", name, dx, 0.0f, -1))
        return 0;
    retarget(pk, main_targ, &t);
    return 1;
}

/* ------------------------------------------------------------------ no save entries
 * The game saves by itself (hitz_autosave.c), so the menus' own SAVE entries go: SAVE SEASON / PLAYOFFS /
 * TOURNEY / SAVE on the central screens, and Options' SAVE OPTIONS becomes RESET PROGRESS (the recomp's
 * confirm prompt; it used to be in the edition's own menu). A central-screen entry is a pair: a text
 * object and an invisible hit-area button (type 1) whose Button_Highlight forwards to the text. The pair
 * is deleted, the routing lists (Targ) forget it, the package's button count (Butn) drops by one, and the
 * entries below it move up one row (text and button alike), so the list has no hole. Focus moves between
 * the middle entries are the engine's own; the explicit wrap-arounds never name these entries. */
static int obj_msgs(const Buf *o, Msgs *ms)   /* an object's message responses; 0 when it has none */
{
    Flds fs;
    int i, ok = 0;
    ms->n = 0;
    if (!f_parse(o->p, o->n, &fs)) { free(fs.f); return 0; }
    for (i = 0; i < fs.n; i++)
        if (f_is(&fs.f[i], "MsgR")) { ok = msgr_parse(fs.f[i].v, fs.f[i].n, ms); break; }
    free(fs.f);
    return ok;
}
static float obj_y(const Buf *o)
{
    Flds fs;
    uint8_t pos[8];
    float y = 0;
    if (f_parse(o->p, o->n, &fs) && obj_pos(&fs, pos)) memcpy(&y, pos + 4, 4);
    free(fs.f);
    return y;
}
static int find_guid(Pkg *pk, uint32_t guid)
{
    int i;
    for (i = 0; i < pk->objs.n; i++)
        if (!memcmp(pk->objs.v[i].tag, "FOb\xea", 4) && obj_guid(&pk->objs.v[i].d) == guid) return i;
    return -1;
}
static int move_obj(Pkg *pk, int i, float dy)
{
    Buf nb = { 0 };
    if (!clone_object(&pk->objs.v[i].d, &nb, obj_guid(&pk->objs.v[i].d), NULL, NULL, 0.0f, dy, -1)) { b_free(&nb); return 0; }
    b_free(&pk->objs.v[i].d);
    pk->objs.v[i].d = nb;
    return 1;
}
static void nodes_remove(Nodes *ns, int at)
{
    b_free(&ns->v[at].d);
    memmove(ns->v + at, ns->v + at + 1, sizeof(Node) * (ns->n - at - 1));
    ns->n--;
}
static void strip_targ(uint32_t *vals, int *n, int cap, void *ctx)
{
    const uint32_t *gone = (const uint32_t *)ctx;
    int k, w = 1;
    (void)cap;
    for (k = 1; k < *n; k++) if (vals[k] != gone[0] && vals[k] != gone[1]) vals[w++] = vals[k];
    if (*n > 0) *n = w;
}

#define MAX_PAIRS 24
static int remove_menu_entry(Pkg *pk, const char *text_name)
{
    static Msgs ms;
    uint32_t hl = hitz_fehash("Button_Highlight"), gone[2];
    int bt[MAX_PAIRS], tx[MAX_PAIRS], np = 0, i, j, k, ti = find_obj(pk, text_name), p0 = -1, p1 = -1;
    float ty0, ty1 = 1e9f;
    if (ti < 0) return 0;
    for (i = 0; i < pk->objs.n && np < MAX_PAIRS; i++) {      /* the menu: buttons and the text each lights */
        if (memcmp(pk->objs.v[i].tag, "FOb\xea", 4) || !obj_msgs(&pk->objs.v[i].d, &ms)) continue;
        for (j = 0; j < ms.n; j++)
            if (ms.m[j].m == hl)
                for (k = 0; k < ms.m[j].n; k++)
                    if (ms.m[j].r[k].k == 1 && ms.m[j].r[k].t && (tx[np] = find_guid(pk, ms.m[j].r[k].t)) >= 0 && tx[np] != i) {
                        bt[np] = i;
                        if (tx[np] == ti) p0 = np;
                        np++;
                        j = ms.n;
                        break;
                    }
    }
    if (p0 < 0) return 0;
    ty0 = obj_y(&pk->objs.v[ti].d);
    for (i = 0; i < np; i++) {                                 /* the entry right below it */
        float y = obj_y(&pk->objs.v[tx[i]].d);
        if (i != p0 && y > ty0 && y < ty1) { ty1 = y; p1 = i; }
    }
    if (p1 >= 0) {
        float dyt = ty0 - ty1, dyb = obj_y(&pk->objs.v[bt[p0]].d) - obj_y(&pk->objs.v[bt[p1]].d);
        for (i = 0; i < np; i++)
            if (i != p0 && obj_y(&pk->objs.v[tx[i]].d) > ty0)
                if (!move_obj(pk, tx[i], dyt) || !move_obj(pk, bt[i], dyb)) return 0;
    }
    gone[0] = obj_guid(&pk->objs.v[ti].d);
    gone[1] = obj_guid(&pk->objs.v[bt[p0]].d);
    for (i = 0; i < pk->top.n; i++)                            /* nothing at package level may point at them */
        if (!memcmp(pk->top.v[i].tag, "PkgR", 4) && msgr_parse(pk->top.v[i].d.p, pk->top.v[i].d.n, &ms))
            for (j = 0; j < ms.n; j++)
                for (k = 0; k < ms.m[j].n; k++)
                    if (ms.m[j].r[k].v == gone[0] || ms.m[j].r[k].v == gone[1] ||
                        ms.m[j].r[k].t == gone[0] || ms.m[j].r[k].t == gone[1]) return 0;
    i = ti > bt[p0] ? ti : bt[p0];
    j = ti > bt[p0] ? bt[p0] : ti;
    nodes_remove(&pk->objs, i);
    nodes_remove(&pk->objs, j);
    retarget(pk, strip_targ, gone);
    for (i = 0; i < pk->objs.n; i++)
        if (!memcmp(pk->objs.v[i].tag, "Butn", 4) && pk->objs.v[i].d.n >= 4 && rd32(pk->objs.v[i].d.p) > 0)
            wr32(pk->objs.v[i].d.p, rd32(pk->objs.v[i].d.p) - 1);
    return 1;
}
static int patch_no_save_season(Pkg *pk) { return remove_menu_entry(pk, "save season"); }
static int patch_no_save_tourney(Pkg *pk) { return remove_menu_entry(pk, "save tourney"); }
static int patch_no_save_playoffs(Pkg *pk) { return remove_menu_entry(pk, "SAVE PLAYOFFS"); }
static int patch_no_save_cup(Pkg *pk) { return remove_menu_entry(pk, "SAVE"); }

static uint32_t obj_parent(const Buf *o);
static int patch_no_save_franchise(Pkg *pk) { return remove_menu_entry(pk, "SAVE FRANCHISE"); }

/* an object's text replaced (and moved by dy) */
static int set_text(Pkg *pk, int i, const char *text, float dy)
{
    Buf nb = { 0 };
    if (!clone_object(&pk->objs.v[i].d, &nb, obj_guid(&pk->objs.v[i].d), NULL, text, 0.0f, dy, -1)) { b_free(&nb); return 0; }
    b_free(&pk->objs.v[i].d);
    pk->objs.v[i].d = nb;
    return 1;
}
/* Choose Franchise: the franchise file loads at boot (hitz_autosave.c), so LOAD FRANCHISE goes. Its
 * object stays (the screen's code finds it by name and lights it) with no text, the cursor steps over
 * it (recomp_manual.c), and NEW FRANCHISE moves down half a row to the middle of their box. */
static int patch_choose_franchise(Pkg *pk)
{
    int ni = find_obj(pk, "NEW FRANCHISE"), li = find_obj(pk, "LOAD FRANCHISE");
    float dy;
    int ri = find_obj(pk, "MED_ITAL_15(12) Copy(471) Copy(1120)");   /* the REMOVE FROM LIST prompt */
    if (ni < 0 || li < 0) return 0;
    dy = (obj_y(&pk->objs.v[li].d) - obj_y(&pk->objs.v[ni].d)) * 0.5f;
    /* removing a team deletes it from the save at once (autosave): say so (user, 2026-12-12) */
    if (ri >= 0 && !set_text(pk, ri, "DELETE FRANCHISE", 0.0f)) return 0;
    return set_text(pk, li, "", 0.0f) && set_text(pk, ni, NULL, dy);
}
/* leaving a franchise: autosave keeps it, so the warning about unsaved information goes */
static int patch_franchise_exit(Pkg *pk)
{
    int ti = find_obj(pk, "EXIT TEXT");
    return ti >= 0 && set_text(pk, ti, "ARE YOU SURE YOU WANT TO\r\nLEAVE FRANCHISE?", 0.0f);
}

/* add focus moves (kind 256) for the given pad messages to an object that has none for them */
static int add_focus(Buf *obj, const uint32_t *msgs, int nm, uint32_t guid)
{
    static Msgs ms;
    Flds fs;
    Buf out = { 0 };
    int i, k, done = 0;
    if (!f_parse(obj->p, obj->n, &fs)) { free(fs.f); return 0; }
    for (i = 0; i < fs.n; i++) {
        const Fld *f = &fs.f[i];
        if (f_is(f, "MsgR") && msgr_parse(f->v, f->n, &ms)) {
            Buf v = { 0 };
            for (k = 0; k < nm && ms.n < 64; k++) {
                ms.m[ms.n].m = msgs[k]; ms.m[ms.n].n = 1;
                ms.m[ms.n].r[0].k = 256; ms.m[ms.n].r[0].v = guid; ms.m[ms.n].r[0].t = 0;
                ms.n++;
            }
            msgr_build(&v, &ms);
            f_put(&out, f, v.p, (uint32_t)v.n);
            b_free(&v);
            done = 1;
        } else f_put(&out, f, f->v, f->n);
    }
    free(fs.f);
    if (!done) { b_free(&out); return 0; }
    b_free(obj);
    *obj = out;
    return 1;
}
typedef struct { uint32_t from, to; const uint32_t *ups; } QuickTarg;
static void quick_targ(uint32_t *vals, int *n, int cap, void *ctx)
{   /* Pad_Up routing that went to the removed entry goes to the new top one; anything else forgets it */
    const QuickTarg *q = (const QuickTarg *)ctx;
    int k, w = 1, up = *n > 0 && (vals[0] == q->ups[0] || vals[0] == q->ups[1] || vals[0] == q->ups[2]);
    (void)cap;
    for (k = 1; k < *n; k++) {
        if (vals[k] != q->from) vals[w++] = vals[k];
        else if (up) vals[w++] = q->to;
    }
    if (*n > 0) *n = w;
}

/* The franchise quick menu (spn_quick menu.fng): its entries are buttons themselves, top to bottom SAVE
 * FRANCHISE, TEAM REPORT, TASK LIST, STATS, OPTIONS, EXIT FRANCHISE, with explicit wrap-around (EXIT goes
 * down to SAVE, SAVE up to EXIT). SAVE goes: EXIT now goes down to the next entry, which goes up to EXIT,
 * and the entries move up a row. */
static int patch_quick_menu(Pkg *pk)
{
    static Msgs ms;
    uint32_t downs[3] = { hitz_fehash("Pad_Down"), hitz_fehash("Pad_DownLeft"), hitz_fehash("Pad_DownRight") };
    uint32_t ups[3] = { hitz_fehash("Pad_Up"), hitz_fehash("Pad_UpLeft"), hitz_fehash("Pad_UpRight") };
    uint32_t hl = hitz_fehash("Button_Highlight"), sg, eg, ng = 0, parent;
    int si = find_obj(pk, "SAVE FRANCHISE"), ei = find_obj(pk, "EXIT FRANCHISE"), ni = -1, i;
    float sy, ny = 1e9f;
    QuickTarg q;
    if (si < 0 || ei < 0) return 0;
    sg = obj_guid(&pk->objs.v[si].d); eg = obj_guid(&pk->objs.v[ei].d);
    parent = obj_parent(&pk->objs.v[si].d);
    sy = obj_y(&pk->objs.v[si].d);
    for (i = 0; i < pk->objs.n; i++) {                         /* the entry right below SAVE */
        int j, is_item = 0;
        float y;
        if (i == si || memcmp(pk->objs.v[i].tag, "FOb\xea", 4) || obj_parent(&pk->objs.v[i].d) != parent) continue;
        if (!obj_msgs(&pk->objs.v[i].d, &ms)) continue;
        for (j = 0; j < ms.n; j++) if (ms.m[j].m == hl) is_item = 1;
        y = obj_y(&pk->objs.v[i].d);
        if (is_item && y > sy && y < ny) { ny = y; ni = i; }
    }
    if (ni < 0) return 0;
    ng = obj_guid(&pk->objs.v[ni].d);
    if (!retarget_focus(&pk->objs.v[ei].d, downs, 3, ng) || !add_focus(&pk->objs.v[ni].d, ups, 3, eg)) return 0;
    for (i = 0; i < pk->objs.n; i++) {                         /* the entries below move up a row */
        int j, is_item = 0;
        if (i == si || memcmp(pk->objs.v[i].tag, "FOb\xea", 4) || obj_parent(&pk->objs.v[i].d) != parent) continue;
        if (!obj_msgs(&pk->objs.v[i].d, &ms)) continue;
        for (j = 0; j < ms.n; j++) if (ms.m[j].m == hl) is_item = 1;
        if (is_item && obj_y(&pk->objs.v[i].d) > sy && !move_obj(pk, i, sy - ny)) return 0;
    }
    q.from = sg; q.to = ng; q.ups = ups;
    retarget(pk, quick_targ, &q);
    nodes_remove(&pk->objs, si);
    for (i = 0; i < pk->objs.n; i++)
        if (!memcmp(pk->objs.v[i].tag, "Butn", 4) && pk->objs.v[i].d.n >= 4 && rd32(pk->objs.v[i].d.p) > 0)
            wr32(pk->objs.v[i].d.p, rd32(pk->objs.v[i].d.p) - 1);
    return 1;
}

/* Options: SAVE OPTIONS -> RESET PROGRESS. The text is renamed (the list's labels are centred on their
 * position with their left edges lined up at x -236, so it moves by half the change in width, plus 6
 * units: this list's font is not the prompts' one and SAVE OPTIONS sat a little left of its neighbours,
 * so the width estimate alone left it 6 units short; measured in the user's capture, 2026-12-12); its
 * button no longer leaves the screen for savesettings.fng but tells the code RECOMP RESET (the options
 * screens' message handler, hooked in recomp_manual.c), which opens the confirm prompt. */
static int patch_options_reset(Pkg *pk)
{
    static Msgs ms;
    const char *old = "SAVE OPTIONS", *nw = "RESET PROGRESS";
    int ti = find_obj(pk, "icon save options"), bi, i, j, done = 0;
    uint32_t bp = hitz_fehash("Button_Pressed");
    Buf nb = { 0 };
    float x0, dx;
    Flds fs;
    uint8_t pos[8];
    if (ti < 0) return 0;
    bi = -1;
    for (i = 0; i < pk->objs.n && bi < 0; i++) {              /* the button that lights it */
        if (memcmp(pk->objs.v[i].tag, "FOb\xea", 4) || i == ti || !obj_msgs(&pk->objs.v[i].d, &ms)) continue;
        for (j = 0; j < ms.n; j++)
            if (ms.m[j].m == bp && ms.m[j].n && ms.m[j].r[ms.m[j].n - 1].t == obj_guid(&pk->objs.v[ti].d)) bi = i;
    }
    if (bi < 0) return 0;
    if (!f_parse(pk->objs.v[ti].d.p, pk->objs.v[ti].d.n, &fs) || !obj_pos(&fs, pos)) { free(fs.f); return 0; }
    free(fs.f);
    memcpy(&x0, pos, 4);
    dx = (x0 + 236.0f) * (ital_width(nw, 1.0f) / ital_width(old, 1.0f) - 1.0f) + 6.0f;
    if (!clone_object(&pk->objs.v[ti].d, &nb, obj_guid(&pk->objs.v[ti].d), NULL, nw, dx, 0.0f, -1)) { b_free(&nb); return 0; }
    b_free(&pk->objs.v[ti].d);
    pk->objs.v[ti].d = nb;
    {   /* the button: Button_Pressed now only sends RECOMP RESET to the code */
        Flds bf;
        Buf out = { 0 };
        if (!f_parse(pk->objs.v[bi].d.p, pk->objs.v[bi].d.n, &bf)) { free(bf.f); return 0; }
        for (i = 0; i < bf.n; i++) {
            const Fld *f = &bf.f[i];
            if (f_is(f, "MsgR") && msgr_parse(f->v, f->n, &ms)) {
                Buf v = { 0 };
                for (j = 0; j < ms.n; j++)
                    if (ms.m[j].m == bp) {
                        ms.m[j].n = 1;
                        ms.m[j].r[0].k = 2; ms.m[j].r[0].v = hitz_fehash(HITZ_FE_EVT_RESET); ms.m[j].r[0].t = 0;
                        done = 1;
                    }
                msgr_build(&v, &ms);
                f_put(&out, f, v.p, (uint32_t)v.n);
                b_free(&v);
            } else f_put(&out, f, f->v, f->n);
        }
        free(bf.f);
        b_free(&pk->objs.v[bi].d);
        pk->objs.v[bi].d = out;
    }
    return done;
}

/* The new controls screen (on unless RECOMP_NEW_CONTROLS=0): Options > Controllers keeps its title,
 * navigation and transitions, but everything else on it (lists, frames, the Duke picture, prompts) is
 * moved far off screen; the renderer draws the recomp's panels in its place, sliding with the game's
 * own timing (backend_d3d11.c, "controls screen"). Only top-level objects move; children follow. */
/* ------------------------------------------------------------------ Choose Season: the saved seasons */
/* Choose Season becomes Choose Franchise's layout (user, 2026-12-12): NEW SEASON in a top box, the three
 * season slots in a box below it, X DELETE SEASON in a strip at the bottom; the old LOAD SEASON screen
 * (memory unit picker) is never opened. The frame is rebuilt from the package's own pieces with Choose
 * Franchise's geometry (same pieces there), shortened to three rows; MAIN_BOTTOM_CORNER and the X icon
 * (SECONDARY_BUTTON) come in as resources. LOAD SEASON is the first slot row, two copies the others.
 * The screen's code no longer moves the cursor: Up / Down / X / a row's A go to the code as RECOMP
 * SEASON ... messages (hitz_autosave.c, seen in the screens' message handler 0xCDF90), and the code
 * moves the focus by posting RECOMP SEASON FOCUS n, which the package turns into a focus move. */
#define CS_GUID (GUID_BASE + 0x100)
#define CS_KEEP 1.0e9f   /* cs_copy: the copy keeps its source's x */
static float obj_x(const Buf *o)
{
    Flds fs;
    uint8_t pos[8];
    float x = 0;
    if (f_parse(o->p, o->n, &fs) && obj_pos(&fs, pos)) memcpy(&x, pos, 4);
    free(fs.f);
    return x;
}
/* the Init script's size key (its fifth Kd: id, w, h) set; a 0 keeps that value */
static int obj_set_size(Buf *o, float w, float h)
{
    Flds fs;
    Buf out = { 0 };
    int i, j, first = 1;
    if (!f_parse(o->p, o->n, &fs)) { free(fs.f); return 0; }
    for (i = 0; i < fs.n; i++) {
        const Fld *f = &fs.f[i];
        if (f_is(f, "Scrp") && first) {
            Flds sf;
            Buf v = { 0 };
            int nk = 0;
            first = 0;
            f_parse(f->v, f->n, &sf);
            for (j = 0; j < sf.n; j++) {
                const Fld *g = &sf.f[j];
                if (f_is(g, "Kd") && ++nk == 5 && g->n >= 12) {
                    Buf kv = { 0 };
                    b_put(&kv, g->v, g->n);
                    if (w != 0.0f) memcpy(kv.p + 4, &w, 4);
                    if (h != 0.0f) memcpy(kv.p + 8, &h, 4);
                    f_put(&v, g, kv.p, (uint32_t)kv.n);
                    b_free(&kv);
                } else f_put(&v, g, g->v, g->n);
            }
            free(sf.f);
            f_put(&out, f, v.p, (uint32_t)v.n);
            b_free(&v);
        } else f_put(&out, f, f->v, f->n);
    }
    free(fs.f);
    b_free(o);
    *o = out;
    return 1;
}
/* Player portraits at their true shape. A portrait is 64 x 128, a picture HITZ_PORTRAIT_SHAPE wide for its height
 * squeezed into it (the game's own measure 0.77 on their faces, the Studio's NHL ones cut to it), but each screen
 * stretches it into its own box: 0.75-0.85 wide for the height in the menus, 0.98 on the in-game goal / penalty
 * panel (olbio.fng, 78 x 80). Every size key of an object named "...portrait..." gets its width scaled so the box
 * is that shape at its height; the pivot is the centre, the sides are see-through, so nothing moves or is cut.
 * matchup.fng (160 x 80) is left alone. */
#define HITZ_PORTRAIT_SHAPE 0.77f
static int name_has_portrait(const Buf *o)
{
    Flds od;
    int i, r = 0;
    if (!obj_od(o, &od)) { free(od.f); return 0; }
    for (i = 0; i < od.n; i++)
        if (f_is(&od.f[i], "On")) {
            size_t l = strnlen((const char *)od.f[i].v, od.f[i].n), j;
            for (j = 0; j + 8 <= l && !r; j++) r = !_strnicmp((const char *)od.f[i].v + j, "portrait", 8);
            break;
        }
    free(od.f);
    return r;
}
static int portrait_shape(Buf *o)
{
    Flds fs;
    Buf out = { 0 };
    int i, j;
    float k = 0.0f;
    if (!f_parse(o->p, o->n, &fs)) { free(fs.f); return 0; }
    for (i = 0; i < fs.n && k == 0.0f; i++)          /* the factor, from the first script's size (its first key) */
        if (f_is(&fs.f[i], "Scrp")) {
            Flds sf;
            int nk = 0;
            f_parse(fs.f[i].v, fs.f[i].n, &sf);
            for (j = 0; j < sf.n; j++)
                if (f_is(&sf.f[j], "Kd") && ++nk == 5 && sf.f[j].n >= 16) {
                    float w, h;
                    memcpy(&w, sf.f[j].v + 4, 4); memcpy(&h, sf.f[j].v + 8, 4);
                    if (w > 1.0f && h > 1.0f && h < 2.0f * w) k = HITZ_PORTRAIT_SHAPE * h / w;
                    break;
                }
            free(sf.f);
            break;
        }
    if (k == 0.0f || fabsf(k - 1.0f) < 0.01f) { free(fs.f); return 0; }
    for (i = 0; i < fs.n; i++) {
        const Fld *f = &fs.f[i];
        if (f_is(f, "Scrp")) {
            Flds sf;
            Buf v = { 0 };
            int nk = 0;
            f_parse(f->v, f->n, &sf);
            for (j = 0; j < sf.n; j++) {
                const Fld *g = &sf.f[j];
                if (f_is(g, "Kd") && ++nk == 5 && g->n >= 16 && g->n % 16 == 0) {   /* keys: time, w, h, depth */
                    Buf kv = { 0 };
                    uint32_t q;
                    b_put(&kv, g->v, g->n);
                    for (q = 0; q < g->n; q += 16) { float w; memcpy(&w, kv.p + q + 4, 4); w *= k; memcpy(kv.p + q + 4, &w, 4); }
                    f_put(&v, g, kv.p, (uint32_t)kv.n);
                    b_free(&kv);
                } else f_put(&v, g, g->v, g->n);
            }
            free(sf.f);
            f_put(&out, f, v.p, (uint32_t)v.n);
            b_free(&v);
        } else f_put(&out, f, f->v, f->n);
    }
    free(fs.f);
    b_free(o);
    *o = out;
    return 1;
}
static int patch_portraits(Pkg *pk)
{
    int i, n = 0;
    for (i = 0; i < pk->objs.n; i++)
        if (!memcmp(pk->objs.v[i].tag, "FOb\xea", 4) && name_has_portrait(&pk->objs.v[i].d)) n += portrait_shape(&pk->objs.v[i].d);
    return n > 0;
}
/* The portraits' shape is a presentation setting (settings.ini [display] portraits, read at start-up by
 * kernel_path.c): 0 leaves the game's squeezed boxes. */
static int s_portraits = 1;
void hitz_fe_patch_set_portraits(int on) { s_portraits = on ? 1 : 0; }

/* Footage without the attract demo's overlay, for the website (RECOMP_NO_DEMO_LABEL; never a setting):
 * 1 hides the "demo mode" line of demo.fng, 2 the HITZ logo in its corner too. */
static int demo_label_off(void)
{
    const char *e = getenv("RECOMP_NO_DEMO_LABEL");
    return e && *e >= '1' && *e <= '9' ? (*e == '1' ? 1 : 2) : 0;
}
static int patch_demo(Pkg *pk)
{
    if (find_obj(pk, "MED_ITAL_15(1)") < 0) return 0;
    hide_obj(pk, "MED_ITAL_15(1)");
    if (demo_label_off() >= 2) hide_obj(pk, "z_HITZ(201)");
    return 1;
}
/* a frame piece moved to y (and resized when w / h are not 0) */
static int cs_place(Pkg *pk, uint32_t guid, float y, float w, float h)
{
    int i = find_guid(pk, guid);
    if (i < 0 || !move_obj(pk, i, y - obj_y(&pk->objs.v[i].d))) return 0;
    return (w == 0.0f && h == 0.0f) || obj_set_size(&pk->objs.v[i].d, w, h);
}
/* a copy of a piece at (x, y), its size and resource optionally changed, inserted at *at */
static int cs_copy(Pkg *pk, uint32_t src, uint32_t guid, const char *name, const char *text, float x, float y,
                   float w, float h, int res, int *at)
{
    int i = find_guid(pk, src);
    Buf nb = { 0 };
    if (i < 0) return 0;
    if (!clone_object(&pk->objs.v[i].d, &nb, guid, name, text, x == CS_KEEP ? 0.0f : x - obj_x(&pk->objs.v[i].d),
                      y - obj_y(&pk->objs.v[i].d), res) ||
        ((w != 0.0f || h != 0.0f) && !obj_set_size(&nb, w, h)) || !nodes_insert(&pk->objs, *at, "FOb\xea", &nb)) {
        b_free(&nb);
        return 0;
    }
    (*at)++;
    return 1;
}
/* a slot row: A flashes it and tells the code RECOMP SEASON LOAD n; its ACCEPTED script no longer
 * fires LAUNCH LOAD (the package's link to the old load screen) */
static int cs_row(Buf *o, uint32_t guid, int n)
{
    static Msgs ms;
    Flds fs;
    Buf out = { 0 };
    char msg[32];
    int i, j;
    uint32_t bp = hitz_fehash("Button_Pressed"), ll = hitz_fehash("LAUNCH LOAD");
    sprintf(msg, "RECOMP SEASON LOAD %d", n);
    if (!f_parse(o->p, o->n, &fs)) { free(fs.f); return 0; }
    for (i = 0; i < fs.n; i++) {
        const Fld *f = &fs.f[i];
        Buf v = { 0 };
        if (f_is(f, "Scrp")) {
            Flds sf;
            f_parse(f->v, f->n, &sf);
            for (j = 0; j < sf.n; j++) {
                const Fld *g = &sf.f[j];
                if (f_is(g, "EV") && g->n >= 4 && rd32(g->v) == ll) {
                    Buf ev = { 0 };
                    b_u32(&ev, hitz_fehash("RECOMP SEASON PICKED")); b_put(&ev, g->v + 4, g->n - 4);
                    f_put(&v, g, ev.p, (uint32_t)ev.n);
                    b_free(&ev);
                } else f_put(&v, g, g->v, g->n);
            }
            free(sf.f);
        } else if (f_is(f, "MsgR") && msgr_parse(f->v, f->n, &ms)) {
            for (j = 0; j < ms.n; j++)
                if (ms.m[j].m == bp) {
                    ms.m[j].n = 3;
                    ms.m[j].r[0].k = 1; ms.m[j].r[0].v = hitz_fehash("BUTTON ACCEPT"); ms.m[j].r[0].t = guid;
                    ms.m[j].r[1].k = 2; ms.m[j].r[1].v = hitz_fehash(msg); ms.m[j].r[1].t = 0;
                    ms.m[j].r[2].k = 2; ms.m[j].r[2].v = hitz_fehash("Disable Inputs"); ms.m[j].r[2].t = 0;
                }
            msgr_build(&v, &ms);
        } else b_put(&v, f->v, f->n);
        f_put(&out, f, v.p, (uint32_t)v.n);
        b_free(&v);
    }
    free(fs.f);
    b_free(o);
    *o = out;
    return 1;
}
/* every script's scale key (each script's fifth track on a text object) set to s: the row texts
 * are longer than LOAD SEASON was */
static int cs_scale(Buf *o, float sc)
{
    Flds fs;
    Buf out = { 0 };
    int i, j;
    if (!f_parse(o->p, o->n, &fs)) { free(fs.f); return 0; }
    for (i = 0; i < fs.n; i++) {
        const Fld *f = &fs.f[i];
        if (f_is(f, "Scrp")) {
            Flds sf;
            Buf v = { 0 };
            int nk = 0;
            f_parse(f->v, f->n, &sf);
            for (j = 0; j < sf.n; j++) {
                const Fld *g = &sf.f[j];
                if (f_is(g, "Kd") && ++nk == 5 && g->n >= 12) {
                    Buf kv = { 0 };
                    b_put(&kv, g->v, g->n);
                    memcpy(kv.p + 4, &sc, 4); memcpy(kv.p + 8, &sc, 4);
                    f_put(&v, g, kv.p, (uint32_t)kv.n);
                    b_free(&kv);
                } else f_put(&v, g, g->v, g->n);
            }
            free(sf.f);
            f_put(&out, f, v.p, (uint32_t)v.n);
            b_free(&v);
        } else f_put(&out, f, f->v, f->n);
    }
    free(fs.f);
    b_free(o);
    *o = out;
    return 1;
}
/* a button tells the code it is lit: its Button_Highlight also sends msg to the code */
static int cs_tell(Buf *o, const char *msg)
{
    static Msgs ms;
    Flds fs;
    Buf out = { 0 };
    int i, j, done = 0;
    uint32_t hl = hitz_fehash("Button_Highlight");
    if (!f_parse(o->p, o->n, &fs)) { free(fs.f); return 0; }
    for (i = 0; i < fs.n; i++) {
        const Fld *f = &fs.f[i];
        if (f_is(f, "MsgR") && msgr_parse(f->v, f->n, &ms)) {
            Buf v = { 0 };
            for (j = 0; j < ms.n; j++)
                if (ms.m[j].m == hl && ms.m[j].n < 32) {
                    Resp *r = &ms.m[j].r[ms.m[j].n++];
                    r->k = 2; r->v = hitz_fehash(msg); r->t = 0;
                    done = 1;
                }
            msgr_build(&v, &ms);
            f_put(&out, f, v.p, (uint32_t)v.n);
            b_free(&v);
        } else f_put(&out, f, f->v, f->n);
    }
    free(fs.f);
    b_free(o);
    *o = out;
    return done;
}
/* NEW SEASON greyed while the three slots are taken (the code skips it then): a script RECOMP GREY, a copy
 * of UNHILIGHT (it changes the colour only: its other tracks keep what they are) that is grey throughout.
 * Its Button_Highlight / Button_UnHighlight no longer run HILIGHT / UNHILIGHT themselves: they tell the code
 * (RECOMP SEASON NEW LIT / UNLIT), which answers with RECOMP NEW HILIGHT / RECOMP NEW WHITE (the game's
 * scripts) or, with the slots full, RECOMP NEW GREY: no yellow flash fading to grey (hitz_autosave.c) */
#define CS_GREY 0x6E      /* B = G = R of the grey: the game's white text at about 43% */
static int cs_grey(Buf *o)
{
    static Msgs ms;
    Flds fs;
    Buf out = { 0 };
    int i, j, made = 0;
    uint32_t unhl = hitz_fehash("UNHILIGHT"), hil = hitz_fehash("HILIGHT"), grey = hitz_fehash("RECOMP GREY");
    uint32_t uh = hitz_fehash("Button_UnHighlight"), bh = hitz_fehash("Button_Highlight");
    if (!f_parse(o->p, o->n, &fs)) { free(fs.f); return 0; }
    for (i = 0; i < fs.n; i++) {
        const Fld *f = &fs.f[i];
        if (f_is(f, "MsgR") && msgr_parse(f->v, f->n, &ms) && ms.n + 3 <= 64) {
            Buf v = { 0 };
            int k, swapped = 0;
            for (j = 0; j < ms.n; j++)
                for (k = 0; k < ms.m[j].n; k++) {
                    Resp *r = &ms.m[j].r[k];
                    if (ms.m[j].m == uh && r->k == 0 && r->v == unhl) { r->k = 2; r->v = hitz_fehash("RECOMP SEASON NEW UNLIT"); r->t = 0; swapped++; }
                    if (ms.m[j].m == bh && r->k == 0 && r->v == hil) { r->k = 2; r->v = hitz_fehash("RECOMP SEASON NEW LIT"); r->t = 0; swapped++; }
                }
            if (swapped != 2) { free(fs.f); b_free(&out); return 0; }
            ms.m[ms.n].m = hitz_fehash("RECOMP NEW HILIGHT"); ms.m[ms.n].n = 1;
            ms.m[ms.n].r[0].k = 0; ms.m[ms.n].r[0].v = hil; ms.m[ms.n].r[0].t = 0; ms.n++;
            ms.m[ms.n].m = hitz_fehash("RECOMP NEW GREY"); ms.m[ms.n].n = 1;
            ms.m[ms.n].r[0].k = 0; ms.m[ms.n].r[0].v = grey; ms.m[ms.n].r[0].t = 0; ms.n++;
            ms.m[ms.n].m = hitz_fehash("RECOMP NEW WHITE"); ms.m[ms.n].n = 1;
            ms.m[ms.n].r[0].k = 0; ms.m[ms.n].r[0].v = unhl; ms.m[ms.n].r[0].t = 0; ms.n++;
            msgr_build(&v, &ms);
            f_put(&out, f, v.p, (uint32_t)v.n);
            b_free(&v);
            continue;
        }
        f_put(&out, f, f->v, f->n);
        if (f_is(f, "Scrp") && !made) {
            Flds sf;
            Buf v = { 0 };
            int fi = 0, is_uh = 0;
            if (!f_parse(f->v, f->n, &sf)) { free(sf.f); continue; }
            for (j = 0; j < sf.n; j++) if (f_is(&sf.f[j], "Sh") && sf.f[j].n >= 4 && rd32(sf.f[j].v) == unhl) is_uh = 1;
            if (is_uh) {
                for (j = 0; j < sf.n; j++) {
                    const Fld *g = &sf.f[j];
                    if (f_is(g, "Sn")) {
                        Buf nm = { 0 };
                        b_put(&nm, "RECOMP GREY", 12); b_pad4(&nm);
                        f_put(&v, g, nm.p, (uint32_t)nm.n);
                        b_free(&nm);
                    } else if (f_is(g, "Sh") && g->n >= 4) {
                        Buf sh = { 0 };
                        b_put(&sh, g->v, g->n); wr32(sh.p, grey);
                        f_put(&v, g, sh.p, (uint32_t)sh.n);
                        b_free(&sh);
                    } else if (f_is(g, "Kd") && ++fi == 1 && g->n >= 20 && g->n % 20 == 0) {
                        /* the colour keys (time, B G R A; the first absolute, the rest changes from it): grey
                         * from the start, no change after */
                        Buf kv = { 0 };
                        size_t k, q;
                        b_put(&kv, g->v, g->n);
                        for (k = 0; k < 3; k++) wr32(kv.p + 4 + 4 * k, CS_GREY);
                        for (q = 20; q + 20 <= kv.n; q += 20)
                            for (k = 0; k < 3; k++) wr32(kv.p + q + 4 + 4 * k, 0);
                        f_put(&v, g, kv.p, (uint32_t)kv.n);
                        b_free(&kv);
                    } else f_put(&v, g, g->v, g->n);
                }
                f_put(&out, f, v.p, (uint32_t)v.n);
                b_free(&v);
                made = 1;
            }
            free(sf.f);
        }
    }
    free(fs.f);
    b_free(o);
    *o = out;
    return made;
}
typedef struct { uint32_t from[4], to[4]; int n; uint32_t pad_up, pad_down; } CsTarg;
static void cs_targ(uint32_t *vals, int *n, int cap, void *ctx)
{   /* lists with an original object get its copy too; Up / Down reach no object any more (the code moves) */
    const CsTarg *t = (const CsTarg *)ctx;
    int k, j, n0 = *n;
    if (n0 < 1) return;
    if (vals[0] == t->pad_up || vals[0] == t->pad_down) { *n = 1; return; }
    for (j = 0; j < t->n; j++)
        for (k = 1; k < n0; k++)
            if (vals[k] == t->from[j] && *n < cap) { vals[(*n)++] = t->to[j]; break; }
}
static void cs_msgname(Pkg *pk, const char *name)
{
    int i;
    for (i = 0; i < pk->top.n; i++)
        if (!memcmp(pk->top.v[i].tag, "MsgN", 4)) {
            Buf nm = { 0 };
            Node *mn = &pk->top.v[i];
            b_put(&nm, name, strlen(name) + 1); b_pad4(&nm);
            b_put(&mn->d, "MN", 2); b_u16(&mn->d, (uint32_t)nm.n); b_put(&mn->d, nm.p, nm.n);
            b_put(&mn->d, "MC\x04\x00", 4); b_u32(&mn->d, 0);
            b_free(&nm);
            return;
        }
}
/* one package response appended raw: Mi, MC 1, Ri, then Ru (or a link's Rs path), Rt */
static void pkgr_add(Buf *b, uint32_t msg, uint32_t kind, uint32_t value, uint32_t target, const char *link)
{
    b_put(b, "Mi\x04\x00", 4); b_u32(b, msg);
    b_put(b, "MC\x04\x00", 4); b_u32(b, 1);
    b_put(b, "Ri\x04\x00", 4); b_u32(b, kind);
    if (link) {
        Buf ps = { 0 };
        b_put(&ps, link, strlen(link) + 1); b_pad4(&ps);
        b_put(b, "Rs", 2); b_u16(b, (uint32_t)ps.n); b_put(b, ps.p, ps.n);
        b_free(&ps);
    } else { b_put(b, "Ru\x04\x00", 4); b_u32(b, value); }
    b_put(b, "Rt\x04\x00", 4); b_u32(b, target);
}
/* Choose Season and Choose Tourney (the same package, other names): what differs */
typedef struct { const char *new_btn, *load_btn, *row, *del, *link_msg, *link_pkg; uint32_t fold; } SlotKind;
static const SlotKind SK_SEASON = { "NEW SEASON", "LOAD SEASON", "SEASON ROW %d", "DELETE SEASON",
    "Go To Playoff Central", "\\project\\Hitz2003\\Art\\FE\\Packages\\playoffcentral.fng", 0xfbc0 };
static const SlotKind SK_TOURNEY = { "NEW", "LOAD", "TOURNEY ROW %d", "DELETE TOURNEY",      /* its "Go To Season */
    "Go To Tourney Central", "\\project\\Hitz2003\\Art\\FE\\Packages\\tourneycentral.fng", 0xfc66 };   /* Central" leads there */
static int patch_choose_slots(Pkg *pk, const SlotKind *sk)
{
    int ni = find_obj(pk, sk->new_btn), li = find_obj(pk, sk->load_btn), bi = find_obj(pk, "BUTTON_SQUARE(5) Copy(470)");
    int hi = find_obj(pk, "MED_ITAL_15(12) Copy(471)"), xbtn, at, i, j, k;
    uint32_t ng, lg, rows[3], bg, hg, fold[3] = { 0x2c80, 0x2c81, sk->fold };
    float bx, by;
    CsTarg t;
    if (ni < 0 || li < 0 || bi < 0 || hi < 0 || find_guid(pk, 0x2c83) < 0) return 0;
    ng = obj_guid(&pk->objs.v[ni].d); lg = obj_guid(&pk->objs.v[li].d);
    bg = obj_guid(&pk->objs.v[bi].d); hg = obj_guid(&pk->objs.v[hi].d);
    bx = obj_x(&pk->objs.v[bi].d); by = obj_y(&pk->objs.v[bi].d);
    xbtn = add_resource(pk, "\\project\\Hitz2003\\Art\\FE\\Textures\\platSpecific\\xbox\\SECONDARY_BUTTON.tga", 1);
    if (xbtn < 0) return 0;
    /* the frame (FRAME LEFT's own coordinates): top band, NEW SEASON box, slot box, prompt strip */
    if (!cs_place(pk, 0x2c76, -110.5f, 0, 0) || !cs_place(pk, 0x2c78, -86.5f, 0, 0) ||
        !cs_place(pk, 0x2c70, -110.5f, 0, 0) || !cs_place(pk, 0x2c6e, -110.5f, 0, 0) ||
        !cs_place(pk, 0x2c84, -99.5f, 0, 0) || !cs_place(pk, 0x2c7f, -89.5f, 0, 0) || !cs_place(pk, 0x2c7d, -89.5f, 0, 0) ||
        !cs_place(pk, 0x2c73, -3.25f, 0, 174.5f) || !cs_place(pk, 0x2c71, -3.25f, 0, 174.5f) ||
        !cs_place(pk, 0x2c83, -5.25f, 0, 194.5f))
        return 0;
    for (j = 0; j < 3; j++)                                    /* the folder bottom under the taller box */
        if (!cs_place(pk, fold[j], 90.0f, 0, 0)) return 0;
    at = find_guid(pk, 0x2c83) + 1;
    if (!cs_copy(pk, 0x2c7d, CS_GUID + 0x10, "CS MID T LEFT", NULL, CS_KEEP, -29.5f, 0, 0, -1, &at) ||
        !cs_copy(pk, 0x2c78, CS_GUID + 0x11, "CS MID LINE", NULL, CS_KEEP, -26.5f, 0, 0, -1, &at) ||
        !cs_copy(pk, 0x2c7f, CS_GUID + 0x12, "CS MID T RIGHT", NULL, CS_KEEP, -29.5f, 0, 0, -1, &at))
        return 0;
    /* X DELETE SEASON at the end of the prompt row (HELP, SELECT, BACK: 100 / 120 apart), a copy of the
     * HELP icon showing the X picture and of its label */
    at = find_obj(pk, "MED_ITAL_15(12) Copy(471)") + 1;
    if (!cs_copy(pk, bg, CS_GUID + 0x20, "CS DELETE BUTTON", NULL, bx + 340.0f, by, 0, 0, xbtn, &at) ||
        !cs_copy(pk, hg, CS_GUID + 0x21, "CS DELETE HELP", sk->del, obj_x(&pk->objs.v[find_guid(pk, hg)].d) + 340.0f,
                 obj_y(&pk->objs.v[find_guid(pk, hg)].d), 0, 0, -1, &at))
        return 0;
    /* the rows: NEW SEASON in the middle of its box, LOAD SEASON the first slot, two copies below */
    ni = find_obj(pk, sk->new_btn); li = find_obj(pk, sk->load_btn);
    if (!move_obj(pk, ni, -72.0f - obj_y(&pk->objs.v[ni].d)) || !set_text(pk, li, "-EMPTY-", -16.0f - obj_y(&pk->objs.v[li].d)))
        return 0;
    rows[0] = lg; rows[1] = CS_GUID + 0x31; rows[2] = CS_GUID + 0x32;
    at = li + 1;
    for (k = 1; k < 3; k++) {
        Buf nb = { 0 };
        char nm[24];
        sprintf(nm, sk->row, k + 1);
        if (!clone_object(&pk->objs.v[li].d, &nb, rows[k], nm, NULL, 0.0f, 34.0f * k, -1) ||
            !nodes_insert(&pk->objs, at++, "FOb\xea", &nb)) { b_free(&nb); return 0; }
    }
    for (k = 0; k < 3; k++)
        if ((i = find_guid(pk, rows[k])) < 0 || !cs_row(&pk->objs.v[i].d, rows[k], k + 1) ||
            !cs_scale(&pk->objs.v[i].d, 1.0f)) return 0;
    if ((i = find_guid(pk, ng)) < 0 || !cs_grey(&pk->objs.v[i].d)) return 0;
    cs_msgname(pk, "RECOMP NEW GREY"); cs_msgname(pk, "RECOMP NEW WHITE"); cs_msgname(pk, "RECOMP NEW HILIGHT");
    cs_msgname(pk, "RECOMP SEASON NEW UNLIT"); cs_msgname(pk, "RECOMP SEASON NEW LIT");
    for (k = 0; k < 4; k++) {
        char nm[32];
        sprintf(nm, "RECOMP SEASON AT %d", k);
        if ((i = find_guid(pk, k ? rows[k - 1] : ng)) < 0 || !cs_tell(&pk->objs.v[i].d, nm)) return 0;
        cs_msgname(pk, nm);
    }
    for (i = 0; i < pk->objs.n; i++)
        if (!memcmp(pk->objs.v[i].tag, "Butn", 4) && pk->objs.v[i].d.n >= 4) {
            uint32_t c = rd32(pk->objs.v[i].d.p) + 2;
            pk->objs.v[i].d.n = 4;
            wr32(pk->objs.v[i].d.p, c);
        }
    memset(&t, 0, sizeof t);
    t.from[0] = lg; t.to[0] = rows[1]; t.from[1] = lg; t.to[1] = rows[2];
    t.from[2] = bg; t.to[2] = CS_GUID + 0x20; t.from[3] = hg; t.to[3] = CS_GUID + 0x21; t.n = 4;
    t.pad_up = hitz_fehash("Pad_Up"); t.pad_down = hitz_fehash("Pad_Down");
    retarget(pk, cs_targ, &t);
    /* the package's responses, edited in place (msgr_build would drop the links' paths): Up / Down go to
     * the code under new names, X too, the code's focus moves come back as focus responses, and the
     * package learns the way to Playoff Central (a loaded playoff save goes there, as from loadseason) */
    for (i = 0; i < pk->top.n; i++)
        if (!memcmp(pk->top.v[i].tag, "PkgR", 4)) {
            Node *pr = &pk->top.v[i];
            Flds fs;
            uint32_t focus[4], want = 0;
            if (!f_parse(pr->d.p, pr->d.n, &fs)) { free(fs.f); return 0; }
            for (j = 0; j < fs.n; j++) {
                const Fld *f = &fs.f[j];
                if (f_is(f, "Mi") && f->n >= 4) want = rd32(f->v) == t.pad_down ? hitz_fehash("RECOMP SEASON DOWN")
                                                     : rd32(f->v) == t.pad_up ? hitz_fehash("RECOMP SEASON UP") : 0;
                else if (f_is(f, "Ru") && want && f->n >= 4) { wr32(pr->d.p + (f->v - pr->d.p), want); want = 0; }
            }
            free(fs.f);
            pkgr_add(&pr->d, hitz_fehash("Pad_Button0"), 2, hitz_fehash("RECOMP SEASON DELETE"), 0, NULL);
            cs_msgname(pk, "Pad_Button0");
            focus[0] = ng; focus[1] = rows[0]; focus[2] = rows[1]; focus[3] = rows[2];
            for (k = 0; k < 4; k++) {
                char nm[32];
                sprintf(nm, "RECOMP SEASON FOCUS %d", k);
                pkgr_add(&pr->d, hitz_fehash(nm), 256, focus[k], 0, NULL);
                cs_msgname(pk, nm);
            }
            pkgr_add(&pr->d, hitz_fehash(sk->link_msg), 512, 0, 0, sk->link_pkg);   /* the load's way on */
            cs_msgname(pk, sk->link_msg);
            pkgr_add(&pr->d, hitz_fehash("Show Warning Overlay"), 513, 0, 0,     /* Choose Franchise's yes / no pop-up */
                     "\\project\\Hitz2003\\Art\\FE\\Packages\\OVERLAY_1A.fng");
            cs_msgname(pk, "Show Warning Overlay");
        }
    {
        static const char *names[] = { "RECOMP SEASON DOWN", "RECOMP SEASON UP", "RECOMP SEASON DELETE",
            "RECOMP SEASON LOAD 1", "RECOMP SEASON LOAD 2", "RECOMP SEASON LOAD 3", "RECOMP SEASON PICKED" };
        for (k = 0; k < (int)(sizeof names / sizeof names[0]); k++) cs_msgname(pk, names[k]);
    }
    return 1;
}
static int patch_choose_season(Pkg *pk) { return patch_choose_slots(pk, &SK_SEASON); }
static int patch_choose_tourney(Pkg *pk) { return patch_choose_slots(pk, &SK_TOURNEY); }

static int controls_poc(void)
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("RECOMP_NEW_CONTROLS"); on = !(e && *e == '0'); }   /* on unless =0 */
    return on;
}

static uint32_t obj_parent(const Buf *o)                /* the parent's guid, 0 at the top level */
{
    Flds od;
    int i;
    uint32_t pa = 0;
    if (!obj_od(o, &od)) { free(od.f); return 0; }
    for (i = 0; i < od.n; i++) if (f_is(&od.f[i], "PA") && od.f[i].n >= 4) pa = rd32(od.f[i].v);
    free(od.f);
    return pa;
}

/* The right group stays (its other children move): its OCTOFRAME bracket is this screen's own art, drawn
 * transparent by the glyph layer, and the renderer takes "it was drawn" as "the screen is up" -- also in
 * the pause menu, where the screen is preloaded and shown without a package load to announce it. */
static int patch_controllers(Pkg *pk)
{
    int i, ti = find_obj(pk, "TITLE(1608)"), gi = find_obj(pk, "RIGHT GROUP"), oi = find_obj(pk, "OCTOFRAME(1469)"), moved = 0;
    uint32_t right;
    if (ti < 0 || gi < 0 || oi < 0) return 0;
    right = obj_guid(&pk->objs.v[gi].d);
    for (i = 0; i < pk->objs.n; i++) {
        Buf nb = { 0 };
        uint32_t pa;
        if (i == ti || i == gi || i == oi || memcmp(pk->objs.v[i].tag, "FOb\xea", 4)) continue;
        pa = obj_parent(&pk->objs.v[i].d);
        if (pa && pa != right) continue;             /* deeper children follow their parents */
        if (!clone_object(&pk->objs.v[i].d, &nb, obj_guid(&pk->objs.v[i].d), NULL, NULL, 4000.0f, 0.0f, -1)) {
            b_free(&nb);
            continue;                                /* no position keys (an event handler): stays */
        }
        b_free(&pk->objs.v[i].d);
        pk->objs.v[i].d = nb;
        moved++;
    }
    return moved > 0;
}

/* ------------------------------------------------------------------ the words' case, by font */
/* A mod's menu_case (mod.ini; the Studio's Fonts): per font, its layout words in UPPER, lower, Title or
 * Sentence case, as "title_18:title med_bold_16:upper". Words of menu_case_keep (and a few the game means in
 * capitals: NHL, CPU, ...) keep their spelling; printf codes (%d, %s) are left alone. Only the four fonts with
 * both cases (the others have no small letters). The words the game's code fills in are the font's business:
 * the Studio points its small letters at the capitals for UPPER (menufonts.py). Same length, changed in place. */
#define CASE_KEEP_BUILTIN "NHL NHLPA CPU MVP HQ OT AI TV II III IV GM PIM GAA HUD DVD PC USA"
static char s_case[256], s_case_keep[512];
void hitz_fe_patch_set_case(const char *spec, const char *keep)
{
    snprintf(s_case, sizeof s_case, "%s", spec ? spec : "");
    snprintf(s_case_keep, sizeof s_case_keep, "%s", keep ? keep : "");
}
static uint32_t case_sig(void)   /* for the rebuild stamp */
{
    uint32_t h = 2166136261u;
    const char *p;
    for (p = s_case; *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
    h = (h ^ '|') * 16777619u;
    for (p = s_case_keep; *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
    return s_case[0] ? h : 0;
}
static int case_mode(const char *font, size_t fl)   /* 1 upper, 2 lower, 3 title, 4 sentence; 0 none */
{
    static const char *const fonts[] = { "title_18", "med_bold_16", "med_ital_15", "med_black_16" };
    static const char *const modes[] = { "upper", "lower", "title", "sentence" };
    const char *p = s_case;
    size_t k, ok = 0;
    for (k = 0; k < 4; k++) if (fl == strlen(fonts[k]) && !_strnicmp(font, fonts[k], fl)) ok = 1;
    if (!ok) return 0;
    while (*p) {
        const char *t = p, *c;
        size_t tl;
        while (*p && *p != ' ' && *p != ',') p++;
        tl = (size_t)(p - t);
        while (*p == ' ' || *p == ',') p++;
        c = memchr(t, ':', tl);
        if (!c || (size_t)(c - t) != fl || _strnicmp(t, font, fl)) continue;
        for (k = 0; k < 4; k++)
            if ((size_t)(t + tl - c - 1) == strlen(modes[k]) && !_strnicmp(c + 1, modes[k], strlen(modes[k]))) return (int)k + 1;
    }
    return 0;
}
static int case_alnum(uint16_t c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '\''; }
static uint16_t case_up(uint16_t c) { return c >= 'a' && c <= 'z' ? (uint16_t)(c - 32) : c; }
static uint16_t case_lo(uint16_t c) { return c >= 'A' && c <= 'Z' ? (uint16_t)(c + 32) : c; }
/* the kept spelling of w[0..n) from a list of words, or NULL */
static const char *case_kept(const char *list, const uint16_t *w, size_t n)
{
    const char *p = list;
    while (*p) {
        const char *t;
        size_t k;
        while (*p == ' ' || *p == ',') p++;
        t = p;
        while (*p && *p != ' ' && *p != ',') p++;
        if ((size_t)(p - t) != n) continue;
        for (k = 0; k < n && case_lo(w[k]) == case_lo((uint8_t)t[k]); k++) ;
        if (k == n) return t;
    }
    return NULL;
}
/* a sentence, not a label: 6 words or more, with 3 or more on one of its lines (the franchise globe's place
 * descriptions, the tutorial, task texts); a font set to Title Case writes these in sentence case (user, 2026-12-20).
 * A column of labels or names over several lines ("SPD\nSHT\nPAS...", "P. KARIYA\nD. RHODES") stays a label. */
static int case_long(const uint16_t *s, size_t n)
{
    size_t i;
    int words = 0, line = 0, most = 0, in = 0;
    for (i = 0; i < n && s[i]; i++) {
        if (s[i] == '\n') { line = 0; in = 0; continue; }
        if (case_alnum(s[i])) { if (!in) { words++; if (++line > most) most = line; } in = 1; } else in = 0;
    }
    return words >= 6 && most >= 3;
}
static void case_text(uint16_t *s, size_t n, int mode)
{
    static const char *const small = "a an and at by for in of on or the to vs";
    size_t i = 0, k;
    int start = 1, first = 1;
    while (i < n && s[i]) {
        uint16_t c = s[i];
        if (c == '%') {                               /* a printf code (%d, %s, %2.1f, %%): as it is */
            size_t j = i + 1;
            while (j < n && s[j] && s[j] < 128 && strchr("-+#0123456789.", (char)s[j])) j++;
            while (j < n && s[j] && s[j] < 128 && strchr("lhL", (char)s[j])) j++;
            if (j < n && s[j] && s[j] < 128 && strchr("diouxXscfeEgGp%", (char)s[j])) { i = j + 1; continue; }
        }
        if (!case_alnum(c)) {
            if (c == '.' || c == '!' || c == '?' || c == ':') start = 1;
            if (c == '\n') {                         /* a wrapped line goes on with its sentence; a blank line starts one */
                size_t j = i + 1;
                first = 1;
                while (j < n && (s[j] == ' ' || s[j] == '\r')) j++;
                if (j < n && s[j] == '\n') start = 1;
            }
            i++;
            continue;
        }
        for (k = i; k < n && s[k] && case_alnum(s[k]); k++) ;
        {
            const char *kept = case_kept(CASE_KEEP_BUILTIN, s + i, k - i);
            size_t j;
            if (!kept) kept = case_kept(s_case_keep, s + i, k - i);
            if (kept) for (j = i; j < k; j++) s[j] = (uint8_t)kept[j - i];
            else for (j = i; j < k; j++) {
                int cap = mode == 1 || ((mode == 3 && (first || !case_kept(small, s + i, k - i))) || (mode == 4 && start)) && j == i;
                s[j] = cap ? case_up(s[j]) : case_lo(s[j]);
            }
        }
        start = first = 0;
        i = k;
    }
    if (mode == 4) {   /* sentence case: proper names the game writes keep their capitals (the legal screens, the welcome texts) */
        static const char *const names[] = { "National Hockey League", "Stanley Cup", "Players' Association", "Hitz", "Midway" };
        size_t q, L, j;
        for (q = 0; q < sizeof names / sizeof names[0]; q++) {
            L = strlen(names[q]);
            for (i = 0; i + L <= n && s[i]; i++) {
                if (i && case_alnum(s[i - 1])) continue;
                for (j = 0; j < L && case_lo(s[i + j]) == case_lo((uint8_t)names[q][j]); j++) ;
                if (j < L || (i + L < n && case_alnum(s[i + L]))) continue;
                for (j = 0; j < L; j++) s[i + j] = (uint8_t)names[q][j];
            }
        }
    }
}
/* Words the game's code writes into the layouts, from its own strings: the main menu's first entry is set to
 * "exhibition" (or "quick start" while that is held) when the menu is built (0x000FBB60, sub_0017F6C0). They take
 * the case of their font (med_bold_16) in the game's memory, checked byte for byte first. */
extern ptrdiff_t g_xbox_mem_offset;
static void case_literals(void)
{
    static const struct { uint32_t va; const char *s; } L[] = { { 0x002CC9F0u, "exhibition" }, { 0x002CC9E4u, "quick start" } };
    int mode = s_case[0] ? case_mode("med_bold_16", 11) : 0;
    size_t k, q, n;
    if (!g_xbox_mem_offset) return;
    for (k = 0; k < sizeof L / sizeof L[0]; k++) {
        char *m = (char *)((uintptr_t)g_xbox_mem_offset + L[k].va);
        uint16_t w[32];
        n = strlen(L[k].s);
        if (_strnicmp(m, L[k].s, n) || m[n]) continue;   /* not this game's build */
        for (q = 0; q < n; q++) w[q] = (uint8_t)L[k].s[q];
        w[n] = 0;
        if (mode) case_text(w, n, mode);
        for (q = 0; q < n; q++) m[q] = (char)w[q];
    }
}

/* The menu fonts' glyph tables, the game's and the active mod's (FE/fonts.cmn), to measure words: an entry is
 * [0x80015011 len][0x00015010 ml: -1, count, kern count, 0x1c, kern offset (+8), 32-byte glyphs from +20: u16 code,
 * u16 kern count, f32 x y w h advance offset, u32 first kern][pairs: u32 before, f32 move] then its gmIX sheet. */
typedef struct { uint16_t p, c; float v; } FKern;
typedef struct { char name[20]; float adv[256], xo[256], w[256], line; uint8_t has[256]; FKern *k; int nk; } FFont;   /* line: a cell's height (the tallest of 32..126), as the Studio's */
static FFont s_ff[2][8];        /* [0] the game's, [1] the mod's */
static int s_nff[2];
static uint32_t s_ff_sig;       /* the mod's tables (the menus' stamp) */
static void fonts_load(int which, const uint8_t *b, size_t n)
{
    size_t p;
    int i;
    for (i = 0; i < s_nff[which]; i++) free(s_ff[which][i].k);
    s_nff[which] = 0;
    if (which) s_ff_sig = 0;
    for (p = 0; b && p + 64 < n && s_nff[which] < 8; p += 4) {
        uint32_t id, id2, len, ml, cnt, nk, ko, g;
        const uint8_t *m, *tex;
        FFont *f;
        size_t l;
        memcpy(&id, b + p, 4); memcpy(&id2, b + p + 8, 4);
        if (id != 0x80015011u || id2 != 0x00015010u) continue;
        memcpy(&len, b + p + 4, 4); memcpy(&ml, b + p + 12, 4);
        if (len > n - p - 8 || ml > len - 8 || ml < 20 || len - 8 - ml < 40) continue;
        m = b + p + 16; tex = m + ml;
        if (memcmp(tex, "gmIX", 4)) continue;
        f = &s_ff[which][s_nff[which]];
        memset(f, 0, sizeof *f);
        for (l = 0; l < sizeof f->name - 1 && tex[12 + l] && tex[12 + l] != '.'; l++) f->name[l] = (char)tex[12 + l];
        memcpy(&cnt, m + 4, 4); memcpy(&nk, m + 8, 4); memcpy(&ko, m + 16, 4);
        f->k = nk && nk < 100000 ? (FKern *)calloc(nk, sizeof(FKern)) : NULL;
        for (g = 0; g < cnt && 20 + 32 * (g + 1) <= ml; g++) {
            const uint8_t *q = m + 20 + 32 * g;
            uint16_t c, cn;
            uint32_t k0, j;
            memcpy(&c, q, 2); memcpy(&cn, q + 2, 2); memcpy(&k0, q + 28, 4);
            if (c > 255) continue;
            f->has[c] = 1;
            memcpy(&f->w[c], q + 12, 4); memcpy(&f->adv[c], q + 20, 4); memcpy(&f->xo[c], q + 24, 4);
            { float h; memcpy(&h, q + 16, 4); if (c < 127 && h > f->line && h < 512.0f) f->line = h; }
            if (which) s_ff_sig = s_ff_sig * 33u + (uint32_t)(f->adv[c] * 16.0f) + (uint32_t)(f->xo[c] * 64.0f) + c;
            for (j = 0; f->k && j < cn && (size_t)k0 + j < nk && ko - 8 + 8 * (k0 + j) + 8 <= ml; j++) {
                FKern *e = &f->k[f->nk++];
                uint32_t pb;
                memcpy(&pb, m + ko - 8 + 8 * (k0 + j), 4); memcpy(&e->v, m + ko - 8 + 8 * (k0 + j) + 4, 4);
                e->p = (uint16_t)pb; e->c = c;
            }
        }
        s_nff[which]++;
        p += 4 + (len & ~3u);
    }
}
static const FFont *font_of(int which, const char *name, size_t nl)
{
    int i;
    if (which && !s_nff[1]) which = 0;
    for (i = 0; i < s_nff[which]; i++)
        if (strlen(s_ff[which][i].name) == nl && !_strnicmp(s_ff[which][i].name, name, nl)) return &s_ff[which][i];
    return which ? font_of(0, name, nl) : NULL;
}
/* a line's width as the game centres it (up to the last glyph's right edge) and its first glyph's offset */
static float font_width(const FFont *f, const uint16_t *t, float *first)
{
    float pen = 0, w = 0;
    int prev = -1, i, k;
    *first = 0;
    for (i = 0; t[i] && t[i] != '\n'; i++) {
        int c = t[i] < 256 && f->has[t[i]] ? t[i] : ' ';
        for (k = 0; k < f->nk; k++) if (f->k[k].c == c && f->k[k].p == prev) { pen += f->k[k].v; break; }
        if (i == 0) *first = f->xo[c];
        w = pen + f->xo[c] + f->w[c];
        pen += f->adv[c];
        prev = c;
    }
    return w;
}
/* the pen after the first n characters (advances and kerning) */
static float font_pen(const FFont *f, const uint16_t *t, int n)
{
    float pen = 0;
    int prev = -1, i, k;
    for (i = 0; i < n && t[i]; i++) {
        int c = t[i] < 256 && f->has[t[i]] ? t[i] : ' ';
        for (k = 0; k < f->nk; k++) if (f->k[k].c == c && f->k[k].p == prev) { pen += f->k[k].v; break; }
        pen += f->adv[c];
        prev = c;
    }
    return pen;
}
static float obj_scale(const Buf *o)   /* the Init script's size key (fifth Kd: id, w, h): a text's scale */
{
    Flds fs;
    float w = 1.0f;
    int i, j, nk = 0;
    if (!f_parse(o->p, o->n, &fs)) { free(fs.f); return w; }
    for (i = 0; i < fs.n; i++)
        if (f_is(&fs.f[i], "Scrp")) {
            Flds sf;
            f_parse(fs.f[i].v, fs.f[i].n, &sf);
            for (j = 0; j < sf.n; j++) if (f_is(&sf.f[j], "Kd") && ++nk == 5 && sf.f[j].n >= 12) memcpy(&w, sf.f[j].v + 4, 4);
            free(sf.f);
            break;
        }
    free(fs.f);
    return w > 0.01f && w < 20.0f ? w : 1.0f;
}

/* Every text object of the package: its words in its font's case (menu_case), then the lists kept lined up.
 * The layouts centre most words (Sj 5), each at the place where its LEFT edge lines up with its neighbours' in the
 * game's font and spelling; a word of another width (a mod's font, another case) moves its left edge by half the
 * difference. So the words of a list (3 or more of one parent, font and size whose left edges are within 4 units,
 * measured as the game had them) are moved to keep their left edge; a lone centred word (a heading) keeps its centre.
 * A word of another parent joins a list when it starts at the list's left edge on the screen, in its font and size,
 * within 40 units (about a row and a half) above or below one of its words: franchise's edit player list
 * (createplayer_02.fng) has five words in a group and APPEARANCE / CONTINUE at the top level under them (2026-12-20).
 * Not any word on the screen with that left edge: the tutorial's centred paragraphs and the jersey number grid's
 * columns would line up by chance. Returns the number of objects changed. */
static int obj_is_group(const Buf *o)   /* ObjD's Ot = 5: a group, whose size scales its children */
{
    Flds od;
    int j, g = 0;
    if (obj_od(o, &od))
        for (j = 0; j < od.n; j++) if (f_is(&od.f[j], "Ot") && od.f[j].n >= 4) g = rd32(od.f[j].v) == 5;
    free(od.f);
    return g;
}
/* an object's place on the screen and the scale its parents give it: each parent adds its place, a group scales
 * what is under it first (as the Studio draws a screen, menuart.screen; turns are left out) */
static float obj_screen_x(Pkg *pk, int i, float *py, float *scale)
{
    float x = obj_x(&pk->objs.v[i].d), y = obj_y(&pk->objs.v[i].d), s = 1.0f;
    uint32_t p = obj_parent(&pk->objs.v[i].d);
    int depth, k;
    for (depth = 0; p && depth < 8; depth++) {
        for (k = 0; k < pk->objs.n; k++)
            if (!memcmp(pk->objs.v[k].tag, "FOb\xea", 4) && obj_guid(&pk->objs.v[k].d) == p) break;
        if (k == pk->objs.n) break;
        if (obj_is_group(&pk->objs.v[k].d)) { float g = obj_scale(&pk->objs.v[k].d); x *= g; y *= g; s *= g; }
        x += obj_x(&pk->objs.v[k].d);
        y += obj_y(&pk->objs.v[k].d);
        p = obj_parent(&pk->objs.v[k].d);
    }
    *py = y;
    *scale = s;
    return x;
}
#define TEXT_MAX 1024   /* a text's characters handled (the franchise welcome page's paragraph has 600; was 127) */
typedef struct { int i; uint32_t parent; const char *font; size_t fl; float x, k, left, dx, sx, sy, sk, sleft; int just, list, in, mode; uint16_t old[TEXT_MAX], now[TEXT_MAX]; } TextObj;
static int patch_text(Pkg *pk)
{
    Node *res = top_find(pk, "Res\xcc");
    const uint8_t *names = NULL, *rq = NULL;
    uint32_t nl = 0, count = 0;
    TextObj *T;
    int i, j, nt = 0, changed = 0;
    if (!res || res->d.n < 16 || memcmp(res->d.p, "RsNm", 4)) return 0;
    nl = rd32(res->d.p + 4);
    if (8 + (size_t)nl + 12 > res->d.n || memcmp(res->d.p + 8 + nl, "RsRq", 4)) return 0;
    names = res->d.p + 8;
    rq = res->d.p + 8 + nl + 8;
    count = rd32(rq);
    if ((size_t)(rq - res->d.p) + 4 + 24 * (size_t)count > res->d.n) return 0;
    T = (TextObj *)calloc((size_t)pk->objs.n + 1, sizeof(TextObj));
    if (!T) return 0;
    for (i = 0; i < pk->objs.n; i++) {
        Flds od;
        const Fld *st = NULL;
        uint32_t r = 0xFFFFFFFFu, o, parent = 0, just = 0;
        int mode;
        const char *nm, *stem, *dot;
        if (memcmp(pk->objs.v[i].tag, "FOb\xea", 4)) continue;
        if (!obj_od(&pk->objs.v[i].d, &od)) { free(od.f); continue; }
        for (j = 0; j < od.n; j++) {
            if (f_is(&od.f[j], "OP") && od.f[j].n >= 16) r = rd32(od.f[j].v + 12);
            else if (f_is(&od.f[j], "St")) st = &od.f[j];
            else if (f_is(&od.f[j], "PA") && od.f[j].n >= 4) parent = rd32(od.f[j].v);
            else if (f_is(&od.f[j], "Sj") && od.f[j].n >= 4) just = rd32(od.f[j].v);
        }
        if (st && r < count && (o = rd32(rq + 4 + 24 * r + 4)) < nl) {
            TextObj *t = &T[nt];
            size_t n = st->n / 2 < TEXT_MAX - 1 ? st->n / 2 : TEXT_MAX - 1, q;
            nm = (const char *)names + o;
            stem = nm;
            for (; *nm && nm < (const char *)names + nl; nm++) if (*nm == '\\' || *nm == '/') stem = nm + 1;
            dot = strchr(stem, '.');
            t->i = i; t->parent = parent; t->just = (int)just; t->font = stem; t->fl = dot ? (size_t)(dot - stem) : strlen(stem);
            for (q = 0; q < n; q++) t->old[q] = t->now[q] = (uint16_t)(st->v[2 * q] | st->v[2 * q + 1] << 8);
            mode = s_case[0] ? case_mode(t->font, t->fl) : 0;
            if (mode == 3 && case_long(t->now, n)) mode = 4;      /* Title Case for labels, sentences in sentence case */
            t->mode = mode;
            if (mode) {
                case_text(t->now, n, mode);
                for (q = 0; q < n; q++) {
                    if (t->old[q] == t->now[q]) continue;
                    ((uint8_t *)st->v)[2 * q] = (uint8_t)t->now[q]; ((uint8_t *)st->v)[2 * q + 1] = (uint8_t)(t->now[q] >> 8);
                    changed++;
                }
            }
            nt++;
        }
        free(od.f);
    }
    /* Highlights laid over a paragraph (the franchise welcome page, spn_NEW_FRANCHISE.fng: a white paragraph, left-aligned
     * over several lines, and coloured words, each its own object, placed on its words in the game's font): each takes
     * the paragraph's own letters there (its case) and moves to where they are in the font shown. Found by place: on one
     * of the paragraph's lines (the font's cell height apart) and at a word's start, within 2 units. */
    for (j = 0; j < nt; j++) {
        TextObj *P = &T[j];
        const FFont *g = font_of(0, P->font, P->fl), *f = font_of(1, P->font, P->fl);
        int nlines = 1, q, h;
        float px, py, kp, lg, lm;
        if (!g || !f || (P->just & 3) || !P->old[0] || g->line < 1.0f) continue;
        for (q = 0; P->old[q]; q++) if (P->old[q] == '\n' && P->old[q + 1]) nlines++;
        if (nlines < 2) continue;
        px = obj_x(&pk->objs.v[P->i].d); py = obj_y(&pk->objs.v[P->i].d); kp = obj_scale(&pk->objs.v[P->i].d);
        lg = g->line; lm = f->line >= 1.0f ? f->line : lg;
        for (h = 0; h < nt; h++) {
            TextObj *H = &T[h];
            float hx, hy, line0, fi, target, best = 3.0f, kh;
            int li, ls, c, bc = -1, len, cut = 0;
            char txt[128];
            Buf nb = { 0 };
            if (h == j || !H->old[0] || (H->just & 3) || (H->just & 4) != (P->just & 4) || H->parent != P->parent ||
                H->fl != P->fl || _strnicmp(H->font, P->font, P->fl)) continue;
            for (len = 0; H->old[len] && H->old[len] != '\n' && H->old[len] != '\r'; len++) ;
            if (H->old[len] || len < 1 || len > 126) continue;                      /* one line */
            kh = obj_scale(&pk->objs.v[H->i].d);
            if (fabsf(kh - kp) > 0.01f) continue;
            hx = obj_x(&pk->objs.v[H->i].d); hy = obj_y(&pk->objs.v[H->i].d);
            line0 = P->just & 4 ? py - (nlines - 1) * lg * kp / 2 : py;
            fi = (hy - line0) / (lg * kp);
            li = (int)floorf(fi + 0.5f);
            if (li < 0 || li >= nlines || fabsf(hy - (line0 + li * lg * kp)) > 2.0f) continue;
            for (ls = 0, q = 0; q < li; ls++) if (P->old[ls] == '\n') q++;           /* the line's first character */
            target = (hx - px) / kp;
            for (c = ls; P->old[c] && P->old[c] != '\n' && P->old[c] != '\r'; c++) {
                float d;
                if (c > ls && P->old[c - 1] != ' ') continue;                       /* a word's start */
                d = fabsf(font_pen(g, P->old + ls, c - ls) - target);
                if (d < best) { best = d; bc = c; }
            }
            if (bc < 0) continue;
            for (q = 0; q < len; q++) {                                              /* the paragraph's letters, else its own */
                uint16_t pc = cut ? 0 : P->old[bc + q];
                if (!pc || pc == '\n' || pc == '\r') cut = 1;
                txt[q] = (char)(!cut && case_lo(pc) == case_lo(H->old[q]) ? P->now[bc + q]      /* past it: the paragraph's case */
                              : P->mode == 1 ? case_up(H->old[q]) : P->mode == 2 || P->mode == 4 ? case_lo(H->old[q]) : H->now[q]);
            }
            txt[len] = 0;
            if (clone_object(&pk->objs.v[H->i].d, &nb, obj_guid(&pk->objs.v[H->i].d), NULL, txt,
                             (font_pen(f, P->now + ls, bc - ls) - font_pen(g, P->old + ls, bc - ls)) * kp,   /* by the fonts' difference */
                             (P->just & 4 ? li - (nlines - 1) / 2.0f : (float)li) * (lm - lg) * kp, -1)) {
                b_free(&pk->objs.v[H->i].d);
                pk->objs.v[H->i].d = nb;
                H->old[0] = 0;                                                       /* done: not part of a list */
                changed++;
            } else b_free(&nb);
        }
    }
    /* A word with a hole for a picture ("PRESS     TO CONTINUE", the A button in the gap: 3 or more spaces): as many
     * spaces as keep the hole's width in the font shown, and the object moved so the hole's middle stays on the picture. */
    for (j = 0; j < nt; j++) {
        TextObj *t = &T[j];
        const FFont *g = font_of(0, t->font, t->fl), *f = font_of(1, t->font, t->fl);
        int a = -1, b = -1, q, n, len;
        float x, k, w0, w1, x0, x1, gap, sp, c0, c1, off0, off1;
        char txt[128];
        Buf nb = { 0 };
        if (!g || !f) continue;
        for (q = 0; t->now[q] && t->now[q] != '\n'; q++)
            if (t->now[q] == ' ' && t->now[q + 1] == ' ' && t->now[q + 2] == ' ') {
                if (a < 0) a = q;
                while (t->now[q + 1] == ' ') q++;
                b = q + 1;
                break;
            }
        if (a <= 0 || !t->now[b] || t->now[b] == '\n') continue;
        for (len = 0; t->now[len]; len++) if (t->now[len] > 255) break;
        if (t->now[len]) continue;
        k = obj_scale(&pk->objs.v[t->i].d);
        x = obj_x(&pk->objs.v[t->i].d);
        gap = font_pen(g, t->old, b) - font_pen(g, t->old, a);          /* the hole, in the game's font */
        sp = f->adv[' '] > 0.5f ? f->adv[' '] : 8.0f;
        n = (int)floorf(gap / sp + 0.5f);
        if (n < 1) n = 1;
        if (len - (b - a) + n > 126) continue;
        for (q = 0; q < a; q++) txt[q] = (char)t->now[q];
        for (q = 0; q < n; q++) txt[a + q] = ' ';
        for (q = b; q <= len; q++) txt[a + n + q - b] = (char)t->now[q];
        w0 = font_width(g, t->old, &x0);
        { uint16_t nw[128]; int L2 = (int)strlen(txt); for (q = 0; q <= L2; q++) nw[q] = (uint8_t)txt[q];
          w1 = font_width(f, nw, &x1);
          c1 = font_pen(f, nw, a) + n * sp / 2; }
        c0 = font_pen(g, t->old, a) + gap / 2;
        off0 = t->just & 1 ? -w0 / 2 : t->just & 2 ? -w0 : 0;
        off1 = t->just & 1 ? -w1 / 2 : t->just & 2 ? -w1 : 0;
        if (clone_object(&pk->objs.v[t->i].d, &nb, obj_guid(&pk->objs.v[t->i].d), NULL, txt, (off0 + c0 - off1 - c1) * k, 0.0f, -1)) {
            b_free(&pk->objs.v[t->i].d);
            pk->objs.v[t->i].d = nb;
            t->old[0] = 0;                                            /* done: not part of a list */
            changed++;
        } else b_free(&nb);
    }
    /* measure the centred ones, as the game had them and as they are now */
    for (j = 0; j < nt; j++) {
        TextObj *t = &T[j];
        const FFont *g = font_of(0, t->font, t->fl), *f = font_of(1, t->font, t->fl);
        float x0, x1, w0, w1, s;
        if (!(t->just & 1) || !g || !f || !t->old[0]) continue;
        t->k = obj_scale(&pk->objs.v[t->i].d);
        t->x = obj_x(&pk->objs.v[t->i].d);
        w0 = font_width(g, t->old, &x0);
        w1 = font_width(f, t->now, &x1);
        t->left = t->x - w0 * t->k / 2 + x0 * t->k;
        t->dx = ((w1 - w0) / 2 - (x1 - x0)) * t->k;
        t->sx = obj_screen_x(pk, t->i, &t->sy, &s);     /* on the screen, for words of another parent */
        t->sk = t->k * s;
        t->sleft = t->sx - w0 * t->sk / 2 + x0 * t->sk;
        t->list = 1;
    }
    for (j = 0; j < nt; j++) {
        int n = 0, q;
        float lo = T[j].x, hi = T[j].x;
        if (!T[j].list) continue;
        for (q = 0; q < nt; q++)
            if (T[q].list && T[q].parent == T[j].parent && T[q].fl == T[j].fl && !_strnicmp(T[q].font, T[j].font, T[j].fl) &&
                fabsf(T[q].k - T[j].k) < 0.01f && fabsf(T[q].left - T[j].left) <= 4.0f) {
                n++;
                if (T[q].x < lo) lo = T[q].x;
                if (T[q].x > hi) hi = T[q].x;
            }
        /* a list's words start together but their centres differ; words of like width that share one
         * centre (the pause menu's STATS CENTRAL, USER CONTROL, CONTROLLERS) are a centred column */
        if (n >= 3 && hi - lo > 4.0f) T[j].in = 1;
    }
    for (;;) {                                          /* words of another parent next to a list join it */
        int more = 0, q;
        for (j = 0; j < nt; j++) {
            if (!T[j].list || T[j].in) continue;
            for (q = 0; q < nt; q++)
                if (T[q].in && T[q].fl == T[j].fl && !_strnicmp(T[q].font, T[j].font, T[j].fl) &&
                    fabsf(T[q].sk - T[j].sk) < 0.01f && fabsf(T[q].sleft - T[j].sleft) <= 4.0f &&
                    fabsf(T[q].sy - T[j].sy) <= 40.0f) { T[j].in = 1; more = 1; break; }
        }
        if (!more) break;
    }
    for (j = 0; j < nt; j++) {
        if (T[j].in && fabsf(T[j].dx) >= 0.25f) {
            Buf nb = { 0 };
            if (clone_object(&pk->objs.v[T[j].i].d, &nb, obj_guid(&pk->objs.v[T[j].i].d), NULL, NULL, T[j].dx, 0.0f, -1)) {
                b_free(&pk->objs.v[T[j].i].d);
                pk->objs.v[T[j].i].d = nb;
                changed++;
            } else b_free(&nb);
        }
    }
    free(T);
    return changed;
}

/* ------------------------------------------------------------------ the bundle (RLTE) */
typedef struct { const char *name; size_t nl; uint32_t h; Buf d; } Ent;

uint8_t *hitz_fe_patch_bundle(const uint8_t *src, size_t n, size_t *out_n)
{
    uint32_t count, k;
    Ent *e;
    int ne = 0, i, done = 0, ok = 1;
    Buf out = { 0 };
    size_t head, off;
    if (n < 0x20 || memcmp(src, "RLTE", 4)) return NULL;
    count = rd32(src + 8);
    if (0x20 + 16 * (size_t)count > n) return NULL;
    e = (Ent *)calloc(count ? count : 1, sizeof(Ent));
    if (!e) return NULL;
    for (k = 0; k < count && ok; k++) {
        const uint8_t *ix = src + 0x20 + 16 * k;
        uint32_t h = rd32(ix), o = rd32(ix + 4), sz = rd32(ix + 8);
        const uint8_t *d = src + o, *fng = NULL;
        size_t p, j;
        if ((size_t)o + sz > n) { ok = 0; break; }
        for (p = 0; p + 5 <= sz; p++) if (!memcmp(d + p, ".fng", 5)) { fng = d + p; break; }
        if (!fng) {                   /* one disc package has no name: kept as it is, in its place */
            e[ne].name = ""; e[ne].nl = 0; e[ne].h = h;
            b_put(&e[ne].d, d, sz);
            ne++;
            continue;
        }
        j = (size_t)(fng - d);
        while (j > 0 && d[j - 1]) j--;
        /* a repeated name keeps its first place and takes the later data (as the tools do) */
        for (i = 0; i < ne; i++)
            if (e[i].nl == (size_t)(fng + 4 - (d + j)) && !memcmp(e[i].name, d + j, e[i].nl)) break;
        if (i == ne) { e[i].name = (const char *)d + j; e[i].nl = (size_t)(fng + 4 - (d + j)); ne++; }
        e[i].h = h; e[i].d.n = 0;
        b_put(&e[i].d, d, sz);
    }
    for (i = 0; i < ne && ok; i++) {
        /* the first two are required (the patch is refused without them); the others are extras a mod's
         * own menus may lack, left as they are then */
        static const struct { const char *name; int (*fn)(Pkg *); int required; } P[] = {
            { "PAUSE_LIST_OPTIONS.fng", patch_pause_options, 1 }, { "mainmenu.fng", patch_main_menu, 1 },
            { "H_MAINMENU.fng", patch_help_main, 0 }, { "PAUSE_LIST_MAIN.fng", patch_pause_list, 0 },
            { "PAUSE_LIST_MAIN_FRANCHISE.fng", patch_pause_list, 0 },
            { "configure_controller.fng", patch_controllers, 0 },
            { "seasoncentral.fng", patch_no_save_season, 0 }, { "tourneycentral.fng", patch_no_save_tourney, 0 },
            { "playoffcentral.fng", patch_no_save_playoffs, 0 }, { "stanleycupcentral.fng", patch_no_save_cup, 0 },
            { "midwaycupcentral.fng", patch_no_save_cup, 0 }, { "options_main.fng", patch_options_reset, 0 },
            { "headquarters.fng", patch_no_save_franchise, 0 }, { "spn_quick menu.fng", patch_quick_menu, 0 },
            { "choosefranchise.fng", patch_choose_franchise, 0 }, { "chooseseason.fng", patch_choose_season, 0 }, { "choosetourney.fng", patch_choose_tourney, 0 }, { "OVERLAY_FRANCHISE_EXIT.fng", patch_franchise_exit, 0 },
            { "title.fng", patch_title, 0 },
            { "olbio.fng", patch_portraits, 0 }, { "chooseplayers.fng", patch_portraits, 0 }, { "rosters.fng", patch_portraits, 0 },
            { "awards.fng", patch_portraits, 0 }, { "tourney_awards.fng", patch_portraits, 0 }, { "freeagency.fng", patch_portraits, 0 },
            { "jerseynumbers.fng", patch_portraits, 0 }, { "spn_create_appearance.fng", patch_portraits, 0 },
            { "spn_fantasystats.fng", patch_portraits, 0 }, { "spn_trade_stats.fng", patch_portraits, 0 },
            { "demo.fng", patch_demo, 0 } };
        int which = -1, k2;
        Pkg pk;
        Buf nb = { 0 };
        for (k2 = 0; k2 < (int)(sizeof P / sizeof P[0]); k2++)
            if (e[i].nl == strlen(P[k2].name) && !memcmp(e[i].name, P[k2].name, e[i].nl)) which = k2;
        if (which < 0 || (P[which].fn == patch_controllers && !controls_poc()) || (P[which].fn == patch_portraits && !s_portraits) ||
            (P[which].fn == patch_demo && !demo_label_off())) continue;
        if (!pkg_parse(e[i].d.p, e[i].d.n, &pk) || !P[which].fn(&pk)) {
            fprintf(stderr, "[PATCH] %.*s: not the package the menu patch expects%s\n", (int)e[i].nl, e[i].name,
                    P[which].required ? "" : " (an extra: left as it is)");
            if (P[which].required) ok = 0;
        } else if (!P[which].required) {
            pkg_build(&pk, &nb);
            b_free(&e[i].d);
            e[i].d = nb;
        } else {
            pkg_build(&pk, &nb);
            b_free(&e[i].d);
            e[i].d = nb;
            done++;
        }
        pkg_free(&pk);
    }
    for (i = 0; i < ne && ok && (s_case[0] || s_nff[1]); i++) {   /* the words' case and lists (after the patches: they find words by name) */
        Pkg pk;
        Buf nb = { 0 };
        if (!e[i].nl || !pkg_parse(e[i].d.p, e[i].d.n, &pk)) continue;
        if (patch_text(&pk)) {
            pkg_build(&pk, &nb);
            b_free(&e[i].d);
            e[i].d = nb;
        }
        pkg_free(&pk);
    }
    if (ok && done == 2) {
        static const uint8_t z[20] = { 0 };
        head = 0x20 + 16 * (size_t)ne;
        b_put(&out, "RLTE", 4); b_u32(&out, (uint32_t)(head - 8)); b_u32(&out, (uint32_t)ne); b_put(&out, z, 20);
        off = head;
        for (i = 0; i < ne; i++) {
            b_u32(&out, e[i].h); b_u32(&out, (uint32_t)off); b_u32(&out, (uint32_t)e[i].d.n); b_u32(&out, 0);
            off += (e[i].d.n + 3) & ~(size_t)3;
        }
        for (i = 0; i < ne; i++) { b_put(&out, e[i].d.p, e[i].d.n); b_pad4(&out); }
    }
    for (i = 0; i < ne; i++) b_free(&e[i].d);
    free(e);
    if (!(ok && done == 2)) { b_free(&out); return NULL; }
    *out_n = out.n;
    return out.p;
}

/* ------------------------------------------------------------------ the patched file on disk */
#if defined(_WIN32) || defined(HITZ_LINUX)
#include <windows.h>

static uint8_t *read_all(const wchar_t *path, size_t *n)
{
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    LARGE_INTEGER sz;
    uint8_t *p = NULL;
    DWORD got;
    if (h == INVALID_HANDLE_VALUE) return NULL;
    if (GetFileSizeEx(h, &sz) && sz.QuadPart > 0 && sz.QuadPart < (1 << 28) && (p = (uint8_t *)malloc((size_t)sz.QuadPart)) != NULL) {
        if (!ReadFile(h, p, (DWORD)sz.QuadPart, &got, NULL) || got != (DWORD)sz.QuadPart) { free(p); p = NULL; }
        else *n = (size_t)sz.QuadPart;
    }
    CloseHandle(h);
    return p;
}
static int write_all(const wchar_t *path, const void *d, size_t n)
{
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD put = 0;
    int ok;
    if (h == INVALID_HANDLE_VALUE) return 0;
    ok = WriteFile(h, d, (DWORD)n, &put, NULL) && put == (DWORD)n;
    CloseHandle(h);
    return ok;
}

#include "hitz_mods.h"
int hitz_fe_patch_ensure(const wchar_t *patch_dir, const wchar_t *game_dir, const wchar_t *mod_dir)
{
    wchar_t src[MAX_PATH], dst[MAX_PATH], tmp[MAX_PATH], stamp_path[MAX_PATH], fe[MAX_PATH];
    char want[3 * MAX_PATH + 64], have[3 * MAX_PATH + 64];
    WIN32_FILE_ATTRIBUTE_DATA fa;
    uint8_t *in, *out, *old;
    size_t n = 0, on = 0, hn = 0;
    DWORD t0 = GetTickCount();
    src[0] = 0;
    if (mod_dir && mod_dir[0]) {   /* a mod's own menus are patched in their place */
        swprintf_s(src, MAX_PATH, L"%s\\FE\\packages.cmn", mod_dir);
        if (GetFileAttributesW(src) == INVALID_FILE_ATTRIBUTES) src[0] = 0;
    }
    if (!src[0]) swprintf_s(src, MAX_PATH, L"%s\\FE\\packages.cmn", game_dir);
    case_literals();
    ital_load(NULL, 0);
    fonts_load(0, NULL, 0); fonts_load(1, NULL, 0);
    swprintf_s(tmp, MAX_PATH, L"%s\\FE\\fonts.cmn", game_dir);   /* the game's fonts: words measured as the layouts were made */
    if ((in = read_all(tmp, &n)) != NULL) { fonts_load(0, in, n); free(in); n = 0; }
    if (mod_dir && mod_dir[0] && !(hitz_mod_off() & HITZ_PART_MENUS)) {   /* a mod's menu fonts: the labels this patch places are measured in them */
        swprintf_s(tmp, MAX_PATH, L"%s\\FE\\fonts.cmn", mod_dir);
        if (GetFileAttributesW(tmp) != INVALID_FILE_ATTRIBUTES && (in = read_all(tmp, &n)) != NULL) { ital_load(in, n); fonts_load(1, in, n); free(in); n = 0; }
    }
    swprintf_s(fe, MAX_PATH, L"%s\\FE", patch_dir);
    s_tab_png[0][0] = s_tab_png[1][0] = 0;
    if (title_tab_on()) {   /* the tab's pictures, for the renderer: written when missing or not this build's */
        static const wchar_t *const nm[2] = { L"title_tab.png", L"title_tab_letters.png" };
        static const unsigned char *const dt[2] = { k_title_tab_png, k_title_tab_front_png };
        static const DWORD sz[2] = { HITZ_TITLE_TAB_PNG_SIZE, HITZ_TITLE_TAB_FRONT_PNG_SIZE };
        int q;
        CreateDirectoryW(patch_dir, NULL);
        CreateDirectoryW(fe, NULL);
        for (q = 0; q < 2; q++) {
            wchar_t tp[MAX_PATH];
            WIN32_FILE_ATTRIBUTE_DATA ta;
            swprintf_s(tp, MAX_PATH, L"%s\\%s", fe, nm[q]);
            if ((GetFileAttributesExW(tp, GetFileExInfoStandard, &ta) && !ta.nFileSizeHigh && ta.nFileSizeLow == sz[q]) ||
                write_all(tp, dt[q], sz[q]))
                WideCharToMultiByte(CP_ACP, 0, tp, -1, s_tab_png[q], (int)sizeof s_tab_png[q], NULL, NULL);   /* the renderer's pack paths are ANSI */
        }
        if (!s_tab_png[0][0] || !s_tab_png[1][0]) s_tab_png[0][0] = s_tab_png[1][0] = 0;
    }
    swprintf_s(dst, MAX_PATH, L"%s\\packages.cmn", fe);
    swprintf_s(tmp, MAX_PATH, L"%s\\packages.cmn.tmp", fe);
    swprintf_s(stamp_path, MAX_PATH, L"%s\\menus.stamp", patch_dir);
    if (!GetFileAttributesExW(src, GetFileExInfoStandard, &fa)) {
        fprintf(stderr, "[PATCH] menus: %S not found; original menus\n", src);
        return 0;
    }
    snprintf(want, sizeof want, "hitz-fe-patch %d %s|%s%s|%s|%dx%d|title %d%d%d%d %.1f %.1f %.3f %.1f %.1f|tab %d %d %d %.2f %.2f %.2f %.1f %.1f %.1f|line %d|font %08X %08X|case %08X|portraits %d|demo %d\n%S\n%lu %lu %lu %lu\n", FE_PATCH_VERSION,
             HITZ_FULL_NAME, HITZ_OPTIONS_NAME, controls_poc() ? " controls-poc" : "", s_subtitle, s_sub_w, s_sub_h,
             s_title_full, s_title_nofire, s_title_nologo, s_title_nopuck, s_logo_dx, s_logo_dy, s_logo_sc, s_sub_x, s_sub_y,
             title_tab_on(), HITZ_TITLE_TAB_PNG_SIZE, HITZ_TITLE_TAB_FRONT_PNG_SIZE, HITZ_TITLE_TAB_X, HITZ_TITLE_TAB_Y, HITZ_TITLE_TAB_W, TITLE_TAB_RAISE, HITZ_TITLE_TAB_Z, HITZ_TITLE_TAB_ZF, !s_sub_off, (unsigned)s_ital_sig, (unsigned)s_ff_sig, case_sig(), s_portraits, demo_label_off(), src,
             fa.nFileSizeHigh, fa.nFileSizeLow, fa.ftLastWriteTime.dwHighDateTime, fa.ftLastWriteTime.dwLowDateTime);
    old = read_all(stamp_path, &hn);
    if (old && hn < sizeof have) { memcpy(have, old, hn); have[hn] = 0; } else have[0] = 0;
    free(old);
    if (!strcmp(want, have) && GetFileAttributesW(dst) != INVALID_FILE_ATTRIBUTES) return 1;

    DeleteFileW(stamp_path);
    DeleteFileW(dst);                 /* stale: never serve it, even if the rebuild fails */
    in = read_all(src, &n);
    out = in ? hitz_fe_patch_bundle(in, n, &on) : NULL;
    free(in);
    if (!out) {
        fprintf(stderr, "[PATCH] menus: could not patch %S; original menus\n", src);
        return 0;
    }
    CreateDirectoryW(patch_dir, NULL);
    CreateDirectoryW(fe, NULL);
    if (!write_all(tmp, out, on) || !MoveFileExW(tmp, dst, MOVEFILE_REPLACE_EXISTING) ||
        !write_all(stamp_path, want, strlen(want))) {
        fprintf(stderr, "[PATCH] menus: could not write %S; original menus\n", dst);
        DeleteFileW(tmp);
        DeleteFileW(dst);
        free(out);
        return 0;
    }
    free(out);
    fprintf(stderr, "[PATCH] menus: built %S from %S (%lu ms)\n", dst, src, GetTickCount() - t0);
    return 1;
}
#endif

#if defined(_WIN32) || defined(HITZ_LINUX)
/* ------------------------------------------------------------------ rings for pads 5-8 */
/* Textures.xbt is a run of 'gmIX' chunks (u32 size; u32 name length, name, u32 name hash
 * h = -1, h = h * 33 + c; u32 width, height; format tag reversed; ff, alpha type, 0, extra mips;
 * pixels). The game ships the on-ice rings indicatoron1..4 / indicatoroff1..4; the 6-player build
 * also asks for 5..8 (generated art, scripts/make_rings.py), appended here as linear BGRA 8888. */
#include "hitz_rings_data.h"
#define RINGS_VERSION 2   /* 2: colours at half intensity (drawn x2) */

static uint32_t name_hash(const char *s)
{
    uint32_t h = 0xFFFFFFFFu;
    while (*s) h = h * 33u + (uint8_t)*s++;
    return h;
}

int hitz_rings_ensure(const wchar_t *patch_dir, const wchar_t *game_dir, const wchar_t *mod_dir)
{
    wchar_t src[MAX_PATH], dst[MAX_PATH], tmp[MAX_PATH], stamp_path[MAX_PATH];
    char want[3 * MAX_PATH + 64], have[3 * MAX_PATH + 64];
    WIN32_FILE_ATTRIBUTE_DATA fa;
    uint8_t *in, *old;
    size_t n = 0, hn = 0;
    Buf out = { 0 };
    int i, k;
    src[0] = 0;
    if (mod_dir && mod_dir[0]) {
        swprintf_s(src, MAX_PATH, L"%s\\Textures.xbt", mod_dir);
        if (GetFileAttributesW(src) == INVALID_FILE_ATTRIBUTES) src[0] = 0;
    }
    if (!src[0]) swprintf_s(src, MAX_PATH, L"%s\\Textures.xbt", game_dir);
    swprintf_s(dst, MAX_PATH, L"%s\\Textures.xbt", patch_dir);
    swprintf_s(tmp, MAX_PATH, L"%s\\Textures.xbt.tmp", patch_dir);
    swprintf_s(stamp_path, MAX_PATH, L"%s\\rings.stamp", patch_dir);
    if (!GetFileAttributesExW(src, GetFileExInfoStandard, &fa)) return 0;
    snprintf(want, sizeof want, "hitz-rings %d\n%S\n%lu %lu %lu %lu\n", RINGS_VERSION, src,
             fa.nFileSizeHigh, fa.nFileSizeLow, fa.ftLastWriteTime.dwHighDateTime, fa.ftLastWriteTime.dwLowDateTime);
    old = read_all(stamp_path, &hn);
    if (old && hn < sizeof have) { memcpy(have, old, hn); have[hn] = 0; } else have[0] = 0;
    free(old);
    if (!strcmp(want, have) && GetFileAttributesW(dst) != INVALID_FILE_ATTRIBUTES) return 1;
    DeleteFileW(stamp_path);
    DeleteFileW(dst);
    in = read_all(src, &n);
    if (!in || n < 8 || memcmp(in, "gmIX", 4)) { free(in); return 0; }
    b_put(&out, in, n);
    free(in);
    for (i = 0; i < HITZ_RING_COUNT; i++) {
        const char *name = k_ring_names[i];
        uint32_t nl = (uint32_t)strlen(name) + 1;
        Buf body = { 0 };
        b_u32(&body, nl); b_put(&body, name, nl);
        b_u32(&body, name_hash(name)); b_u32(&body, 64); b_u32(&body, 64);
        b_put(&body, "8888", 4);
        { static const uint8_t tail[4] = { 0xFF, 2, 0, 0 }; b_put(&body, tail, 4); }   /* full alpha, no mips */
        for (k = 0; k < 64 * 64; k++) {          /* RGBA -> B G R A */
            const unsigned char *p = &k_ring_rgba[i][k * 4];
            uint8_t px[4] = { p[2], p[1], p[0], p[3] };
            b_put(&body, px, 4);
        }
        while ((body.n + 8) % 4) { static const uint8_t z = 0; b_put(&body, &z, 1); }
        b_put(&out, "gmIX", 4); b_u32(&out, (uint32_t)body.n); b_put(&out, body.p, body.n);
        b_free(&body);
    }
    CreateDirectoryW(patch_dir, NULL);
    if (!write_all(tmp, out.p, out.n) || !MoveFileExW(tmp, dst, MOVEFILE_REPLACE_EXISTING) ||
        !write_all(stamp_path, want, strlen(want))) {
        DeleteFileW(tmp); DeleteFileW(dst); b_free(&out);
        return 0;
    }
    b_free(&out);
    fprintf(stderr, "[PATCH] rings: built %S (pads 5-8)\n", dst);
    return 1;
}

/* ------------------------------------------------------------------ controller icons for pads 1-8 */
/* FE/images.cmn, FE/asynch.cmn: "RLTE", u32 0x1698, u32 count, 0x14 zero bytes, then count entries (u32 hash,
 * offset, size, 0), then the 'gmIX' chunks back to back (size = chunk + 8). The disc carries
 * controller_1..4.tga (Duke pads) and controller_5..8.tga as 8x8 placeholders; all eight are redrawn
 * in the modern design (scripts/make_pad_icons.py), appended
 * as 8888 chunks and their entries pointed at them. The index hash is not the name's, so entries are
 * found by the name in the chunk they point to. */
#include "hitz_pad_icons_data.h"
#define PAD_ICONS_VERSION 2   /* 2: all eight pads in the modern design (scripts/make_pad_icons.py) */

/* pad i's icon (128x128 RGBA, straight alpha), for the controller notes (backend_d3d11.c pn_make) */
const unsigned char *hitz_pad_icon(int i) { return i >= 0 && i < HITZ_PAD_ICON_COUNT ? k_pad_icon_rgba[i] : NULL; }

static int pad_icons_one(const wchar_t *patch_dir, const wchar_t *game_dir, const wchar_t *mod_dir, const wchar_t *file)
{
    wchar_t src[MAX_PATH], dir[MAX_PATH], dst[MAX_PATH], tmp[MAX_PATH], stamp_path[MAX_PATH];
    char want[3 * MAX_PATH + 64], have[3 * MAX_PATH + 64];
    WIN32_FILE_ATTRIBUTE_DATA fa;
    uint8_t *in, *old;
    size_t n = 0, hn = 0;
    uint32_t cnt, e, found = 0;
    Buf out = { 0 };
    int i, k;
    src[0] = 0;
    if (mod_dir && mod_dir[0]) {
        swprintf_s(src, MAX_PATH, L"%s\\FE\\%s.cmn", mod_dir, file);
        if (GetFileAttributesW(src) == INVALID_FILE_ATTRIBUTES) src[0] = 0;
    }
    if (!src[0]) swprintf_s(src, MAX_PATH, L"%s\\FE\\%s.cmn", game_dir, file);
    swprintf_s(dir, MAX_PATH, L"%s\\FE", patch_dir);
    swprintf_s(dst, MAX_PATH, L"%s\\%s.cmn", dir, file);
    swprintf_s(tmp, MAX_PATH, L"%s\\%s.cmn.tmp", dir, file);
    swprintf_s(stamp_path, MAX_PATH, L"%s\\icons_%s.stamp", patch_dir, file);
    if (!GetFileAttributesExW(src, GetFileExInfoStandard, &fa)) return 0;
    snprintf(want, sizeof want, "hitz-pad-icons %d\n%S\n%lu %lu %lu %lu\n", PAD_ICONS_VERSION, src,
             fa.nFileSizeHigh, fa.nFileSizeLow, fa.ftLastWriteTime.dwHighDateTime, fa.ftLastWriteTime.dwLowDateTime);
    old = read_all(stamp_path, &hn);
    if (old && hn < sizeof have) { memcpy(have, old, hn); have[hn] = 0; } else have[0] = 0;
    free(old);
    if (!strcmp(want, have) && GetFileAttributesW(dst) != INVALID_FILE_ATTRIBUTES) return 1;
    DeleteFileW(stamp_path);
    DeleteFileW(dst);
    in = read_all(src, &n);
    if (!in || n < 0x20 || memcmp(in, "RLTE", 4) || (cnt = rd32(in + 8)) == 0 || 0x20 + (size_t)cnt * 16 > n) {
        free(in);
        return 0;
    }
    b_put(&out, in, n);
    free(in);
    for (i = 0; i < HITZ_PAD_ICON_COUNT; i++) {
        const char *name = k_pad_icon_names[i];
        uint32_t nl = (uint32_t)strlen(name) + 1, at = (uint32_t)out.n;
        Buf body = { 0 };
        for (e = 0; e < cnt; e++) {   /* the entry whose chunk carries this name */
            uint8_t *ent = out.p + 0x20 + e * 16;
            uint32_t off = rd32(ent + 4);
            if (off + 12 + nl <= n && !memcmp(out.p + off, "gmIX", 4) && rd32(out.p + off + 8) == nl
                && !memcmp(out.p + off + 12, name, nl))
                break;
        }
        if (e == cnt) continue;
        b_u32(&body, nl); b_put(&body, name, nl);
        b_u32(&body, name_hash(name)); b_u32(&body, 128); b_u32(&body, 128);
        b_put(&body, "8888", 4);
        { static const uint8_t tail[4] = { 0xFF, 2, 0, 0 }; b_put(&body, tail, 4); }
        for (k = 0; k < 128 * 128; k++) {        /* RGBA -> B G R A */
            const unsigned char *p = &k_pad_icon_rgba[i][k * 4];
            uint8_t px[4] = { p[2], p[1], p[0], p[3] };
            b_put(&body, px, 4);
        }
        while ((body.n + 8) % 4) { static const uint8_t z = 0; b_put(&body, &z, 1); }
        b_put(&out, "gmIX", 4); b_u32(&out, (uint32_t)body.n); b_put(&out, body.p, body.n);
        wr32(out.p + 0x20 + e * 16 + 4, at);
        wr32(out.p + 0x20 + e * 16 + 8, (uint32_t)body.n + 8);
        b_free(&body);
        found++;
    }
    if (found != HITZ_PAD_ICON_COUNT) {
        fprintf(stderr, "[PATCH] pad icons: %u of %d icons found in %S; not patched\n", found, HITZ_PAD_ICON_COUNT, src);
        b_free(&out);
        return 0;
    }
    CreateDirectoryW(patch_dir, NULL);
    CreateDirectoryW(dir, NULL);
    if (!write_all(tmp, out.p, out.n) || !MoveFileExW(tmp, dst, MOVEFILE_REPLACE_EXISTING) ||
        !write_all(stamp_path, want, strlen(want))) {
        DeleteFileW(tmp); DeleteFileW(dst); b_free(&out);
        return 0;
    }
    b_free(&out);
    fprintf(stderr, "[PATCH] pad icons: built %S (pads 5-8)\n", dst);
    return 1;
}

/* FE/images.cmn (choose teams loads the icons by name) and FE/asynch.cmn (packages such as
 * user_control.fng load them as resources from there) both carry the placeholders. */
int hitz_pad_icons_ensure(const wchar_t *patch_dir, const wchar_t *game_dir, const wchar_t *mod_dir)
{
    int a = pad_icons_one(patch_dir, game_dir, mod_dir, L"images");
    int b = pad_icons_one(patch_dir, game_dir, mod_dir, L"asynch");
    return a && b;
}
#endif

#ifdef HITZ_FE_PATCH_TEST   /* cl /DHITZ_FE_PATCH_TEST hitz_fe_patch.c: patch <in> <out> */
int main(int argc, char **argv)
{
    FILE *f;
    long n;
    uint8_t *in, *out;
    size_t on;
    if (argc < 3 || !(f = fopen(argv[1], "rb"))) return 2;
    if (argc > 3) hitz_fe_patch_set_title(1, 0, 0, 0);    /* a third argument: a mod's whole title picture, no fire, no logo */
    if (argc > 4) hitz_fe_patch_set_title_layout(-200.0f, 30.0f, 0.7f, 150.0f, 180.0f);   /* a fourth: logo and line moved */
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    in = (uint8_t *)malloc((size_t)n);
    fread(in, 1, (size_t)n, f); fclose(f);
    out = hitz_fe_patch_bundle(in, (size_t)n, &on);
    if (!out) { fprintf(stderr, "patch failed\n"); return 1; }
    f = fopen(argv[2], "wb"); fwrite(out, 1, on, f); fclose(f);
    printf("%zu bytes, fehash(RECOMP SELECTED)=%08X fehash(RECOMP EXIT)=%08X\n", on,
           hitz_fehash(HITZ_FE_EVT_SETTINGS), hitz_fehash(HITZ_FE_EVT_EXIT));
    return 0;
}
#endif
