/* Mods as drop-in packages (.hitzmod: the mod's folder as a zip) and the list of installed mods.
 * See hitz_mods.h. Unpacked by the game itself at start-up (kernel_path.c mod_init), before the
 * active mod is picked, so a package dropped into mods\ is playable on the next launch.
 *
 * The zip reader takes stored and deflated entries (any zip tool's output; the Mod Studio stores
 * pictures and deflates the rest); no zip64, no encryption. Names are checked: no absolute paths,
 * drive letters or "..". Every entry's CRC is checked before the new folder replaces the old one. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wctype.h>
#include "texture_memory_hash.h"   /* XXH3_64bits */
#include "hitz_mods.h"

/* ------------------------------------------------------------------ inflate (RFC 1951) */
typedef struct {
    const uint8_t *in; size_t n, pos;
    uint32_t bits; int nb;
    uint8_t *out; size_t on, cap;
    int err;
} Inf;
typedef struct { short count[16], sym[320]; } Huff;

static int inf_bits(Inf *s, int need)
{
    uint32_t v = s->bits;
    while (s->nb < need) {
        if (s->pos >= s->n) { s->err = 1; return 0; }
        v |= (uint32_t)s->in[s->pos++] << s->nb;
        s->nb += 8;
    }
    s->bits = v >> need; s->nb -= need;
    return (int)(v & ((1u << need) - 1));
}
static int inf_decode(Inf *s, const Huff *h)
{
    int code = 0, first = 0, index = 0, len;
    for (len = 1; len < 16; len++) {
        int count;
        code |= inf_bits(s, 1);
        if (s->err) return -1;
        count = h->count[len];
        if (code - count < first) return h->sym[index + (code - first)];
        index += count; first += count;
        first <<= 1; code <<= 1;
    }
    s->err = 1;
    return -1;
}
static int inf_build(Huff *h, const short *len, int n)
{
    short offs[16];
    int i, left = 1;
    memset(h->count, 0, sizeof h->count);
    for (i = 0; i < n; i++) h->count[len[i]]++;
    if (h->count[0] == n) return 0;
    for (i = 1; i < 16; i++) { left <<= 1; left -= h->count[i]; if (left < 0) return -1; }
    offs[1] = 0;
    for (i = 1; i < 15; i++) offs[i + 1] = (short)(offs[i] + h->count[i]);
    for (i = 0; i < n; i++) if (len[i]) h->sym[offs[len[i]]++] = (short)i;
    return left;
}
static int inf_put(Inf *s, uint8_t c) { if (s->on >= s->cap) { s->err = 1; return 0; } s->out[s->on++] = c; return 1; }
static int inf_codes(Inf *s, const Huff *lc, const Huff *dc)
{
    static const short lbase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59,
                                     67, 83, 99, 115, 131, 163, 195, 227, 258 };
    static const short lext[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
    static const short dbase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769,
                                     1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
    static const short dext[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
    for (;;) {
        int sym = inf_decode(s, lc);
        if (s->err) return 0;
        if (sym < 256) { if (!inf_put(s, (uint8_t)sym)) return 0; }
        else if (sym == 256) return 1;
        else {
            int len, dist;
            sym -= 257;
            if (sym >= 29) { s->err = 1; return 0; }
            len = lbase[sym] + inf_bits(s, lext[sym]);
            sym = inf_decode(s, dc);
            if (s->err || sym < 0 || sym >= 30) { s->err = 1; return 0; }
            dist = dbase[sym] + inf_bits(s, dext[sym]);
            if (s->err || (size_t)dist > s->on) { s->err = 1; return 0; }
            while (len--) if (!inf_put(s, s->out[s->on - dist])) return 0;
        }
    }
}
static int inflate_raw(const uint8_t *in, size_t n, uint8_t *out, size_t cap, size_t *got)
{
    Inf s;
    int last;
    memset(&s, 0, sizeof s);
    s.in = in; s.n = n; s.out = out; s.cap = cap;
    do {
        int type;
        last = inf_bits(&s, 1);
        type = inf_bits(&s, 2);
        if (s.err) return 0;
        if (type == 0) {                                /* stored */
            unsigned len, nlen;
            s.bits = 0; s.nb = 0;
            if (s.pos + 4 > s.n) return 0;
            len = s.in[s.pos] | s.in[s.pos + 1] << 8; nlen = s.in[s.pos + 2] | s.in[s.pos + 3] << 8;
            s.pos += 4;
            if (len != (~nlen & 0xFFFFu) || s.pos + len > s.n || s.on + len > s.cap) return 0;
            memcpy(s.out + s.on, s.in + s.pos, len);
            s.pos += len; s.on += len;
        } else if (type == 1) {                         /* fixed codes */
            static Huff lc, dc;
            static int ready;
            if (!ready) {
                short l[288];
                int i;
                for (i = 0; i < 144; i++) l[i] = 8;
                for (; i < 256; i++) l[i] = 9;
                for (; i < 280; i++) l[i] = 7;
                for (; i < 288; i++) l[i] = 8;
                inf_build(&lc, l, 288);
                for (i = 0; i < 30; i++) l[i] = 5;
                inf_build(&dc, l, 30);
                ready = 1;
            }
            if (!inf_codes(&s, &lc, &dc)) return 0;
        } else if (type == 2) {                         /* dynamic codes */
            static const short order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
            short lens[320];
            Huff lc, dc;
            int nlen = inf_bits(&s, 5) + 257, ndist = inf_bits(&s, 5) + 1, ncode = inf_bits(&s, 4) + 4, i = 0;
            if (s.err || nlen > 286 || ndist > 30) return 0;
            memset(lens, 0, sizeof lens);
            for (i = 0; i < ncode; i++) lens[order[i]] = (short)inf_bits(&s, 3);
            if (s.err || inf_build(&lc, lens, 19) != 0) return 0;
            i = 0;
            while (i < nlen + ndist) {
                int sym = inf_decode(&s, &lc), rep, val = 0;
                if (s.err) return 0;
                if (sym < 16) { lens[i++] = (short)sym; continue; }
                if (sym == 16) { if (!i) return 0; val = lens[i - 1]; rep = 3 + inf_bits(&s, 2); }
                else if (sym == 17) rep = 3 + inf_bits(&s, 3);
                else rep = 11 + inf_bits(&s, 7);
                if (s.err || i + rep > nlen + ndist) return 0;
                while (rep--) lens[i++] = (short)val;
            }
            if (!lens[256]) return 0;
            if (inf_build(&lc, lens, nlen) < 0 || inf_build(&dc, lens + nlen, ndist) < 0) return 0;
            if (!inf_codes(&s, &lc, &dc)) return 0;
        } else return 0;
    } while (!last);
    *got = s.on;
    return !s.err;
}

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

/* ------------------------------------------------------------------ files */
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static uint8_t *read_file(const wchar_t *path, size_t *n)
{
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    LARGE_INTEGER sz;
    uint8_t *p = NULL;
    DWORD got;
    if (h == INVALID_HANDLE_VALUE) return NULL;
    if (GetFileSizeEx(h, &sz) && sz.QuadPart > 0 && sz.QuadPart < (1ll << 31) && (p = (uint8_t *)malloc((size_t)sz.QuadPart)) != NULL) {
        size_t done = 0;
        while (done < (size_t)sz.QuadPart) {
            DWORD want = (DWORD)((size_t)sz.QuadPart - done < ((size_t)1 << 24) ? (size_t)sz.QuadPart - done : ((size_t)1 << 24));
            if (!ReadFile(h, p + done, want, &got, NULL) || !got) break;
            done += got;
        }
        if (done != (size_t)sz.QuadPart) { free(p); p = NULL; } else *n = done;
    }
    CloseHandle(h);
    return p;
}
static int write_file(const wchar_t *path, const void *d, size_t n)
{
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    size_t done = 0;
    DWORD put;
    if (h == INVALID_HANDLE_VALUE) return 0;
    while (done < n) {
        DWORD want = (DWORD)(n - done < ((size_t)1 << 24) ? n - done : ((size_t)1 << 24));
        if (!WriteFile(h, (const uint8_t *)d + done, want, &put, NULL) || !put) break;
        done += put;
    }
    CloseHandle(h);
    return done == n;
}
static void make_dirs(wchar_t *path)               /* every folder on the way to path's last part */
{
    wchar_t *p;
    for (p = path + 3; *p; p++)
        if (*p == L'\\') { *p = 0; CreateDirectoryW(path, NULL); *p = L'\\'; }
}
static void remove_tree(const wchar_t *dir)
{
    wchar_t pat[MAX_PATH], sub[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    swprintf_s(pat, MAX_PATH, L"%s\\*", dir);
    h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            swprintf_s(sub, MAX_PATH, L"%s\\%s", dir, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) remove_tree(sub);
            else { SetFileAttributesW(sub, FILE_ATTRIBUTE_NORMAL); DeleteFileW(sub); }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(dir);
}

/* ------------------------------------------------------------------ zip */
typedef struct { const uint8_t *name; int nlen; uint16_t method; uint32_t crc, csize, usize, loff; } ZEnt;

static int zip_entries(const uint8_t *z, size_t n, ZEnt **out)
{
    size_t e, p, i, cnt;
    ZEnt *v;
    if (n < 22) return -1;
    for (e = n - 22;; e--) {                        /* the end record, past any comment */
        if (le32(z + e) == 0x06054b50u) break;
        if (e == 0 || n - e > 22 + 65535) return -1;
    }
    cnt = le16(z + e + 10);
    p = le32(z + e + 16);
    v = (ZEnt *)calloc(cnt ? cnt : 1, sizeof(ZEnt));
    if (!v) return -1;
    for (i = 0; i < cnt; i++) {
        if (p + 46 > n || le32(z + p) != 0x02014b50u) { free(v); return -1; }
        v[i].method = le16(z + p + 10);
        v[i].crc = le32(z + p + 16); v[i].csize = le32(z + p + 20); v[i].usize = le32(z + p + 24);
        v[i].nlen = le16(z + p + 28);
        v[i].loff = le32(z + p + 42);
        v[i].name = z + p + 46;
        if ((le16(z + p + 8) & 1) || v[i].csize == 0xFFFFFFFFu || v[i].usize == 0xFFFFFFFFu ||
            p + 46 + v[i].nlen > n) { free(v); return -1; }   /* encrypted, zip64, cut short */
        p += 46 + v[i].nlen + le16(z + p + 30) + le16(z + p + 32);
    }
    *out = v;
    return (int)cnt;
}
static const uint8_t *zip_data(const uint8_t *z, size_t n, const ZEnt *e)
{
    size_t p = e->loff;
    if (p + 30 > n || le32(z + p) != 0x04034b50u) return NULL;
    p += 30 + le16(z + p + 26) + le16(z + p + 28);
    return p + e->csize <= n ? z + p : NULL;
}
static uint8_t *zip_read(const uint8_t *z, size_t n, const ZEnt *e)   /* malloc'd, CRC checked */
{
    const uint8_t *d = zip_data(z, n, e);
    uint8_t *out;
    size_t got = 0;
    if (!d || (e->method != 0 && e->method != 8)) return NULL;
    out = (uint8_t *)malloc(e->usize ? e->usize : 1);
    if (!out) return NULL;
    if (e->method == 0) { if (e->csize != e->usize) { free(out); return NULL; } memcpy(out, d, e->usize); got = e->usize; }
    else if (!inflate_raw(d, e->csize, out, e->usize, &got)) { free(out); return NULL; }
    if (got != e->usize || crc32_of(out, got) != e->crc) { free(out); return NULL; }
    return out;
}
static int name_safe(const uint8_t *s, int n)
{
    int i;
    if (!n || s[0] == '/' || s[0] == '\\') return 0;
    for (i = 0; i < n; i++) {
        if (s[i] == ':' || s[i] < 32) return 0;
        if (s[i] == '.' && i + 1 < n && s[i + 1] == '.' && (i == 0 || s[i - 1] == '/' || s[i - 1] == '\\')) return 0;
    }
    return 1;
}

/* the [mod] key of an ini held in memory (UTF-8) */
static void ini_get(const char *ini, size_t n, const char *key, char *out, size_t on)
{
    size_t p = 0, kl = strlen(key);
    int in_mod = 0;
    out[0] = 0;
    while (p < n) {
        size_t e = p, a, b;
        while (e < n && ini[e] != '\n') e++;
        a = p; b = e;
        while (a < b && (ini[a] == ' ' || ini[a] == '\t' || ini[a] == '\r' || (unsigned char)ini[a] == 0xEF ||
                         (unsigned char)ini[a] == 0xBB || (unsigned char)ini[a] == 0xBF)) a++;
        while (b > a && (ini[b - 1] == ' ' || ini[b - 1] == '\t' || ini[b - 1] == '\r')) b--;
        if (b > a && ini[a] == '[') in_mod = b - a == 5 && !_strnicmp(ini + a, "[mod]", 5);
        else if (in_mod && b - a > kl && !_strnicmp(ini + a, key, kl)) {
            size_t q = a + kl;
            while (q < b && (ini[q] == ' ' || ini[q] == '\t')) q++;
            if (q < b && ini[q] == '=') {
                q++;
                while (q < b && (ini[q] == ' ' || ini[q] == '\t')) q++;
                if (b - q >= on) b = q + on - 1;
                memcpy(out, ini + q, b - q); out[b - q] = 0;
                return;
            }
        }
        p = e + 1;
    }
}
static int id_ok(const wchar_t *s)
{
    if (!s[0]) return 0;
    for (; *s; s++) if (!(iswalnum(*s) || *s == L'-' || *s == L'_' || *s == L'.') || (*s == L'.' && s[1] == L'.')) return 0;
    return 1;
}

/* the ids already handled this start: the packages are taken newest first, so an older package of the same mod
 * (mod-1.0.hitzmod beside mod-1.1.hitzmod, now that exports carry the version in their name) is skipped */
static wchar_t s_seen[64][64];
static int s_nseen;

static int unpack_one(const wchar_t *mods_dir, const wchar_t *file)
{
    wchar_t zpath[MAX_PATH], id[64], dir[MAX_PATH], tmp[MAX_PATH], old[MAX_PATH], stamp_path[MAX_PATH], path[MAX_PATH];
    char stamp[96], have[96] = { 0 }, cid[64];
    size_t n = 0, hn = 0;
    uint8_t *z, *h;
    ZEnt *ents = NULL;
    int cnt, i, root = -1, ok = 1, files = 0;
    size_t pre = 0;
    DWORD fa;
    swprintf_s(zpath, MAX_PATH, L"%s\\%s", mods_dir, file);
    z = read_file(zpath, &n);
    if (!z) return 0;
    snprintf(stamp, sizeof stamp, "hitzmod %016llx\n", (unsigned long long)XXH3_64bits(z, n));
    cnt = zip_entries(z, n, &ents);
    if (cnt < 0) { fprintf(stderr, "[MODS] %S: not a zip the game can read\n", file); free(z); return 0; }
    for (i = 0; i < cnt; i++) {                     /* mod.ini at the top, or inside one top folder */
        const uint8_t *s = ents[i].name;
        int l = ents[i].nlen, k, slashes = 0;
        for (k = 0; k < l; k++) slashes += s[k] == '/';
        if (l >= 7 && !_strnicmp((const char *)s + l - 7, "mod.ini", 7) && (l == 7 || s[l - 8] == '/') && slashes <= 1 &&
            (root < 0 || slashes == 0)) { root = i; pre = (size_t)(l - 7); }
    }
    cid[0] = 0;
    if (root >= 0 && (h = zip_read(z, n, &ents[root])) != NULL) { ini_get((const char *)h, ents[root].usize, "id", cid, sizeof cid); free(h); }
    if (cid[0]) MultiByteToWideChar(CP_UTF8, 0, cid, -1, id, 64);
    else {
        const wchar_t *dot = wcsrchr(file, L'.');
        swprintf_s(id, 64, L"%.*s", (int)(dot ? dot - file : (ptrdiff_t)wcslen(file)), file);
    }
    if (!id_ok(id)) { fprintf(stderr, "[MODS] %S: mod id \"%S\" is not a folder name\n", file, id); free(ents); free(z); return 0; }
    for (i = 0; i < s_nseen; i++)
        if (!_wcsicmp(s_seen[i], id)) {
            fprintf(stderr, "[MODS] %S: an older package of mods\\%S; the newest one is used\n", file, id);
            free(ents); free(z); return 0;
        }
    if (s_nseen < 64) wcscpy_s(s_seen[s_nseen++], 64, id);
    swprintf_s(dir, MAX_PATH, L"%s\\%s", mods_dir, id);
    swprintf_s(stamp_path, MAX_PATH, L"%s\\.package", dir);
    fa = GetFileAttributesW(dir);
    if (fa != INVALID_FILE_ATTRIBUTES) {
        uint8_t *s = read_file(stamp_path, &hn);
        if (!s) {                                       /* the user's own (Studio) mod: never replaced */
            fprintf(stderr, "[MODS] %S: a mod folder \"%S\" exists that is not from a package; left alone\n", file, id);
            free(ents); free(z); return 0;
        }
        if (hn < sizeof have) memcpy(have, s, hn);
        free(s);
        if (!strcmp(have, stamp)) { free(ents); free(z); return 0; }   /* already unpacked */
    }
    swprintf_s(tmp, MAX_PATH, L"%s\\%s.unpack", mods_dir, id);
    swprintf_s(old, MAX_PATH, L"%s\\%s.old", mods_dir, id);
    remove_tree(tmp); remove_tree(old);
    CreateDirectoryW(tmp, NULL);
    for (i = 0; i < cnt && ok; i++) {
        const ZEnt *e = &ents[i];
        wchar_t rel[MAX_PATH];
        int l = e->nlen, k, wl;
        uint8_t *d;
        if ((size_t)l <= pre || (pre && memcmp(e->name, ents[root].name, pre))) continue;   /* outside the mod's folder */
        if (!name_safe(e->name + pre, l - (int)pre)) { ok = 0; fprintf(stderr, "[MODS] %S: unsafe name in the package\n", file); break; }
        wl = MultiByteToWideChar(CP_UTF8, 0, (const char *)e->name + pre, l - (int)pre, rel, MAX_PATH - 1);
        if (wl <= 0) { ok = 0; break; }
        rel[wl] = 0;
        for (k = 0; k < wl; k++) if (rel[k] == L'/') rel[k] = L'\\';
        if (swprintf_s(path, MAX_PATH, L"%s\\%s", tmp, rel) < 0) { ok = 0; break; }
        if (rel[wl - 1] == L'\\') { make_dirs(path); continue; }      /* a folder entry */
        if (!_wcsicmp(rel, L".package")) continue;
        make_dirs(path);
        d = zip_read(z, n, e);
        if (!d || !write_file(path, d, e->usize)) { ok = 0; fprintf(stderr, "[MODS] %S: could not unpack %S\n", file, rel); }
        free(d);
        files++;
    }
    if (ok) {
        swprintf_s(path, MAX_PATH, L"%s\\.package", tmp);
        ok = write_file(path, stamp, strlen(stamp));
    }
    if (ok && fa != INVALID_FILE_ATTRIBUTES) ok = MoveFileW(dir, old);
    if (ok) ok = MoveFileW(tmp, dir);
    if (!ok) {
        if (fa != INVALID_FILE_ATTRIBUTES && GetFileAttributesW(dir) == INVALID_FILE_ATTRIBUTES) MoveFileW(old, dir);
        remove_tree(tmp);
        fprintf(stderr, "[MODS] %S: not unpacked; %s\n", file, fa != INVALID_FILE_ATTRIBUTES ? "the installed copy stays" : "nothing installed");
    } else {
        remove_tree(old);
        fprintf(stderr, "[MODS] %S: unpacked to mods\\%S (%d files)\n", file, id, files);
    }
    free(ents); free(z);
    return ok;
}

static int newest_first(const void *a, const void *b)
{
    const FILETIME *x = &((const WIN32_FIND_DATAW *)a)->ftLastWriteTime, *y = &((const WIN32_FIND_DATAW *)b)->ftLastWriteTime;
    unsigned long long tx = ((unsigned long long)x->dwHighDateTime << 32) | x->dwLowDateTime,
                       ty = ((unsigned long long)y->dwHighDateTime << 32) | y->dwLowDateTime;
    return tx < ty ? 1 : tx > ty ? -1 : 0;
}

int hitz_mods_unpack(const wchar_t *mods_dir)
{
    wchar_t pat[MAX_PATH];
    static WIN32_FIND_DATAW fds[64];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int done = 0, n = 0, i;
    swprintf_s(pat, MAX_PATH, L"%s\\*.hitzmod", mods_dir);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && n < 64) fds[n++] = fd;
    while (FindNextFileW(h, &fd));
    FindClose(h);
    qsort(fds, (size_t)n, sizeof *fds, newest_first);
    s_nseen = 0;
    for (i = 0; i < n; i++) done += unpack_one(mods_dir, fds[i].cFileName);
    return done;
}

/* ------------------------------------------------------------------ installed mods */
void hitz_mod_info(const wchar_t *mod_dir, const char *key, char *out, size_t n)
{
    wchar_t ini[MAX_PATH];
    size_t sz = 0;
    uint8_t *d;
    out[0] = 0;
    swprintf_s(ini, MAX_PATH, L"%s\\mod.ini", mod_dir);
    d = read_file(ini, &sz);
    if (d) { ini_get((const char *)d, sz, key, out, n); free(d); }
}

static const wchar_t *const PART_NAME[HITZ_PARTS] = { L"title", L"menus", L"movie" };

static int has_files(const wchar_t *mod_dir, const wchar_t *rel)
{
    wchar_t pat[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int any = 0;
    swprintf_s(pat, MAX_PATH, L"%s\\%s", mod_dir, rel);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do any = fd.cFileName[0] != L'.'; while (!any && FindNextFileW(h, &fd));
    FindClose(h);
    return any;
}

unsigned hitz_mod_parts(const wchar_t *mod_dir)
{
    static const char *const title[] = { "subtitle", "subtitle_image", "title_image", "title_logo_image", "title_fire", "title_logo",
                                         "title_puck", "title_logo_x", "title_logo_y", "title_logo_scale", "subtitle_x", "subtitle_y",
                                         "subtitle_show" };
    char v[96];
    unsigned p = 0;
    size_t k;
    for (k = 0; k < sizeof title / sizeof title[0] && !p; k++) {
        hitz_mod_info(mod_dir, title[k], v, sizeof v);
        if (v[0]) p = HITZ_PART_TITLE;
    }
    hitz_mod_info(mod_dir, "menu_case", v, sizeof v);
    if (v[0]) p |= HITZ_PART_MENUS;
    hitz_mod_info(mod_dir, "menu_movie", v, sizeof v);
    if (v[0] == '0' || has_files(mod_dir, L"textures\\menus\\*") || has_files(mod_dir, L"textures\\menufonts\\*") ||
        has_files(mod_dir, L"FE\\fonts.cmn")) p |= HITZ_PART_MENUS;
    if (has_files(mod_dir, L"movies\\intro.mpg")) p |= HITZ_PART_MOVIE;
    return p;
}

unsigned hitz_mod_off_load(const wchar_t *ini, const wchar_t *id)
{
    wchar_t v[96];
    unsigned off = 0;
    int k;
    v[0] = 0;
    GetPrivateProfileStringW(L"mods_off", id, L"", v, 96, ini);
    for (k = 0; k < HITZ_PARTS; k++) if (wcsstr(v, PART_NAME[k])) off |= 1u << k;
    return off;
}

void hitz_mod_off_save(const wchar_t *ini, const wchar_t *id, unsigned off)
{
    wchar_t v[96];
    int k;
    v[0] = 0;
    for (k = 0; k < HITZ_PARTS; k++) if (off >> k & 1) { if (v[0]) wcscat_s(v, 96, L","); wcscat_s(v, 96, PART_NAME[k]); }
    WritePrivateProfileStringW(L"mods_off", id, v, ini);
}

static int by_title(const void *a, const void *b) { return _stricmp(((const HitzMod *)a)->title, ((const HitzMod *)b)->title); }

int hitz_mods_list(const wchar_t *mods_dir, HitzMod *out, int max)
{
    wchar_t pat[MAX_PATH], dir[MAX_PATH], probe[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int n = 0;
    swprintf_s(pat, MAX_PATH, L"%s\\*", mods_dir);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        static const wchar_t *const mark[3] = { L"mod.ini", L"FE", L"textures" };
        int k, is_mod = 0;
        size_t l = wcslen(fd.cFileName);
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.' || l >= 64 ||
            (l > 7 && !_wcsicmp(fd.cFileName + l - 7, L".unpack")) || (l > 4 && !_wcsicmp(fd.cFileName + l - 4, L".old")))
            continue;
        swprintf_s(dir, MAX_PATH, L"%s\\%s", mods_dir, fd.cFileName);
        for (k = 0; k < 3 && !is_mod; k++) {
            swprintf_s(probe, MAX_PATH, L"%s\\%s", dir, mark[k]);
            is_mod = GetFileAttributesW(probe) != INVALID_FILE_ATTRIBUTES;
        }
        if (!is_mod || n >= max) continue;
        wcscpy_s(out[n].id, 64, fd.cFileName);
        hitz_mod_info(dir, "title", out[n].title, sizeof out[n].title);
        if (!out[n].title[0]) WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, out[n].title, sizeof out[n].title, NULL, NULL);
        n++;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    qsort(out, (size_t)n, sizeof *out, by_title);
    return n;
}
