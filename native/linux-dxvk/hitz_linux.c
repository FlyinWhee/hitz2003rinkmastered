/* Linux (DXVK-native) build: the 16-bit wide-string, file, INI, environment and process calls declared
 * in include/hitz_linux.h. Compiled with -fshort-wchar like the rest of the build, so wchar_t is UTF-16. */
#include "hitz_linux.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <limits.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#undef snprintf     /* this file's own calls are glibc's (hl_snprintf below hands off to it) */

/* ---- 16-bit wide strings ---------------------------------------------------------------- */
size_t hl_wcslen(const wchar_t *s) { size_t n = 0; while (s[n]) n++; return n; }
int hl_wcscmp(const wchar_t *a, const wchar_t *b) { while (*a && *a == *b) a++, b++; return (int)*a - (int)*b; }
int hl_wcsncmp(const wchar_t *a, const wchar_t *b, size_t n)
{
    for (; n; n--, a++, b++) { if (*a != *b) return (int)*a - (int)*b; if (!*a) return 0; }
    return 0;
}
static wchar_t lower16(wchar_t c) { return (c >= 'A' && c <= 'Z') ? (wchar_t)(c + 32) : c; }
int hl_wcsicmp(const wchar_t *a, const wchar_t *b)
{
    while (*a && lower16(*a) == lower16(*b)) a++, b++;
    return (int)lower16(*a) - (int)lower16(*b);
}
int hl_wcsnicmp(const wchar_t *a, const wchar_t *b, size_t n)
{
    for (; n; n--, a++, b++) { if (lower16(*a) != lower16(*b)) return (int)lower16(*a) - (int)lower16(*b); if (!*a) return 0; }
    return 0;
}
wchar_t *hl_wcscpy(wchar_t *d, const wchar_t *s) { wchar_t *r = d; while ((*d++ = *s++)) ; return r; }
wchar_t *hl_wcschr(const wchar_t *s, wchar_t c) { for (;; s++) { if (*s == c) return (wchar_t *)s; if (!*s) return NULL; } }
wchar_t *hl_wcsrchr(const wchar_t *s, wchar_t c)
{
    const wchar_t *r = NULL;
    for (;; s++) { if (*s == c) r = s; if (!*s) return (wchar_t *)r; }
}
wchar_t *hl_wcsstr(const wchar_t *h, const wchar_t *n)
{
    size_t k = hl_wcslen(n);
    if (!k) return (wchar_t *)h;
    for (; *h; h++) if (!hl_wcsncmp(h, n, k)) return (wchar_t *)h;
    return NULL;
}
static void narrow_num(char *out, size_t n, const wchar_t *s, const wchar_t **after)
{
    size_t i = 0;
    while (s[i] && s[i] < 128 && i + 1 < n) { out[i] = (char)s[i]; i++; }
    out[i] = 0;
    if (after) *after = s;
}
long hl_wcstol(const wchar_t *s, wchar_t **end, int base)
{
    char b[64], *e; long v;
    narrow_num(b, sizeof b, s, NULL);
    v = strtol(b, &e, base);
    if (end) *end = (wchar_t *)(s + (e - b));
    return v;
}
unsigned long hl_wcstoul(const wchar_t *s, wchar_t **end, int base)
{
    char b[64], *e; unsigned long v;
    narrow_num(b, sizeof b, s, NULL);
    v = strtoul(b, &e, base);
    if (end) *end = (wchar_t *)(s + (e - b));
    return v;
}
errno_t hl_wcscpy_s(wchar_t *d, size_t n, const wchar_t *s)
{
    size_t k = hl_wcslen(s);
    if (!d || !n) return EINVAL;
    if (k >= n) { d[0] = 0; return ERANGE; }
    memcpy(d, s, (k + 1) * sizeof *d);
    return 0;
}
errno_t hl_wcsncpy_s(wchar_t *d, size_t n, const wchar_t *s, size_t count)
{
    size_t k = hl_wcslen(s);
    if (!d || !n) return EINVAL;
    if (count != _TRUNCATE && k > count) k = count;
    if (k >= n) { if (count != _TRUNCATE) { d[0] = 0; return ERANGE; } k = n - 1; }
    memcpy(d, s, k * sizeof *d);
    d[k] = 0;
    return 0;
}
errno_t hl_wcscat_s(wchar_t *d, size_t n, const wchar_t *s)
{
    size_t a = hl_wcslen(d);
    if (a >= n) return EINVAL;
    return hl_wcscpy_s(d + a, n - a, s);
}

/* UTF-16 -> UTF-8 (surrogate pairs joined) */
static size_t to8(char *out, size_t n, const wchar_t *w, int path)
{
    size_t o = 0;
    if (!n) return 0;
    for (; w && *w; w++) {
        unsigned c = *w;
        char b[4]; int k;
        if (c >= 0xD800 && c < 0xDC00 && w[1] >= 0xDC00 && w[1] < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (w[1] - 0xDC00); w++; }
        if (path && c == '\\') c = '/';
        if (c < 0x80) { b[0] = (char)c; k = 1; }
        else if (c < 0x800) { b[0] = (char)(0xC0 | c >> 6); b[1] = (char)(0x80 | (c & 63)); k = 2; }
        else if (c < 0x10000) { b[0] = (char)(0xE0 | c >> 12); b[1] = (char)(0x80 | (c >> 6 & 63)); b[2] = (char)(0x80 | (c & 63)); k = 3; }
        else { b[0] = (char)(0xF0 | c >> 18); b[1] = (char)(0x80 | (c >> 12 & 63)); b[2] = (char)(0x80 | (c >> 6 & 63)); b[3] = (char)(0x80 | (c & 63)); k = 4; }
        if (o + k >= n) break;
        memcpy(out + o, b, k); o += k;
    }
    out[o] = 0;
    return o;
}
static void fix_case8(char *p);
void hl_path8(char *out, size_t n, const wchar_t *w) { to8(out, n, w, 1); fix_case8(out); }   /* letter case as on Windows */
/* Windows ignores letter case in file names; the disc copy keeps the disc's own (FE\players.db asked
 * for as fe\players.db). Each component that does not exist as written is looked up without case in
 * its folder; a component that matches nothing (a file about to be made) is left as it is. */
static void fix_case8(char *p)
{
    char *s = p + (p[0] == '/');
    struct stat st;
    if (!p[0] || !stat(p, &st)) return;
    for (;;) {
        char *e = strchr(s, '/'), keep = 0;
        if (e) { keep = *e; *e = 0; }
        if (*s && stat(p, &st)) {
            DIR *d; struct dirent *de;
            char *slash = s > p ? s - 1 : NULL;
            if (slash) *slash = 0;
            d = opendir(slash ? (p[0] ? p : "/") : ".");
            if (slash) *slash = '/';
            if (d) {
                while ((de = readdir(d)))
                    if (!strcasecmp(de->d_name, s) && strlen(de->d_name) == strlen(s)) { memcpy(s, de->d_name, strlen(s)); break; }
                closedir(d);
            }
        }
        if (!e) break;
        *e = keep; s = e + 1;
    }
}
void hl_fix_case_w(wchar_t *w, size_t n)
{
    char p[PATH_MAX];
    size_t i;
    if (!w || !w[0]) return;
    to8(p, sizeof p, w, 1);
    fix_case8(p);
    hl_utf8_to16(w, n, p);
    for (i = 0; w[i]; i++) if (w[i] == '/') w[i] = '\\';
}
void hl_fix_case8(char *p) { fix_case8(p); }
void hl_utf8_to16(wchar_t *out, size_t n, const char *s)
{
    size_t o = 0;
    const unsigned char *p = (const unsigned char *)s;
    if (!n) return;
    while (p && *p && o + 1 < n) {
        unsigned c = *p++;
        if (c >= 0xF0 && p[0] && p[1] && p[2]) { c = (c & 7) << 18 | (p[0] & 63) << 12 | (p[1] & 63) << 6 | (p[2] & 63); p += 3; }
        else if (c >= 0xE0 && p[0] && p[1]) { c = (c & 15) << 12 | (p[0] & 63) << 6 | (p[1] & 63); p += 2; }
        else if (c >= 0xC0 && p[0]) { c = (c & 31) << 6 | (p[0] & 63); p += 1; }
        if (c >= 0x10000) {
            if (o + 2 >= n) break;
            c -= 0x10000; out[o++] = (wchar_t)(0xD800 + (c >> 10)); out[o++] = (wchar_t)(0xDC00 + (c & 1023));
        } else out[o++] = (wchar_t)c;
    }
    out[o] = 0;
}

/* swprintf with MSVC's rules: in a wide format, %s and %c are wide, %S / %hs / %hc narrow, %ls wide.
 * narrow_fmt: the format is a narrow printf's (fprintf): %s / %c narrow, %S / %C / %ls wide (UTF-16). */
static int vsw_core(wchar_t *d, size_t n, const wchar_t *f, va_list ap, int narrow_fmt);
int hl_vswprintf(wchar_t *d, size_t n, const wchar_t *f, va_list ap) { return vsw_core(d, n, f, ap, 0); }
static int vsw_core(wchar_t *d, size_t n, const wchar_t *f, va_list ap, int narrow_fmt)
{
    size_t o = 0;
    char spec[32], tmp[512];
#define PUT(c) do { if (o + 1 < n) d[o] = (wchar_t)(c); o++; } while (0)
    if (!d || !n) return -1;
    while (*f) {
        if (*f != '%') { PUT(*f++); continue; }
        if (f[1] == '%') { PUT('%'); f += 2; continue; }
        {
            size_t k = 0; int wide = 1, narrow = 0, ll = 0, l = 0, h = 0, z = 0;
            spec[k++] = '%'; f++;
            while (*f && strchr("-+ #0123456789.*", (int)*f) && k < 20) {
                if (*f == '*') { k += (size_t)snprintf(spec + k, sizeof spec - k, "%d", va_arg(ap, int)); f++; continue; }
                spec[k++] = (char)*f++;
            }
            for (;;) {
                if (*f == 'l') { if (f[1] == 'l') { ll = 1; f += 2; } else { l = 1; f++; } }
                else if (*f == 'h') { h = 1; narrow = 1; f++; }
                else if (*f == 'z' || *f == 'j' || *f == 't') { z = 1; f++; }
                else if (*f == 'I' && f[1] == '6' && f[2] == '4') { ll = 1; f += 3; }
                else break;
            }
            if (l) narrow = 0;
            {
                wchar_t c = *f++;
                if (c == 's' || c == 'S' || c == 'c' || c == 'C') {
                    int is_wide = narrow_fmt ? ((c == 'S' || c == 'C') ? !h : l) : ((c == 's' || c == 'c') ? !narrow : l);
                    if (c == 's' || c == 'S') {
                        if (is_wide) { const wchar_t *s = va_arg(ap, const wchar_t *); to8(tmp, sizeof tmp, s ? s : L"(null)", 0); }
                        else { const char *s = va_arg(ap, const char *); snprintf(tmp, sizeof tmp, "%s", s ? s : "(null)"); }
                        spec[k++] = 's'; spec[k] = 0;
                        { char out[600]; wchar_t w[600]; snprintf(out, sizeof out, spec, tmp); hl_utf8_to16(w, 600, out);
                          for (size_t i = 0; w[i]; i++) PUT(w[i]); }
                    } else { int ch = va_arg(ap, int); PUT(is_wide ? ch : (unsigned char)ch); }
                    (void)wide;
                    continue;
                }
                if (ll) { spec[k++] = 'l'; spec[k++] = 'l'; }
                else if (l) spec[k++] = 'l';
                else if (z) spec[k++] = 'z';
                else if (h) spec[k++] = 'h';
                spec[k++] = (char)c; spec[k] = 0;
                if (strchr("diouxX", (int)c)) {
                    if (ll) snprintf(tmp, sizeof tmp, spec, va_arg(ap, long long));
                    else if (l) snprintf(tmp, sizeof tmp, spec, va_arg(ap, long));
                    else if (z) snprintf(tmp, sizeof tmp, spec, va_arg(ap, size_t));
                    else snprintf(tmp, sizeof tmp, spec, va_arg(ap, int));
                } else if (strchr("feEgGaA", (int)c)) snprintf(tmp, sizeof tmp, spec, va_arg(ap, double));
                else if (c == 'p') snprintf(tmp, sizeof tmp, spec, va_arg(ap, void *));
                else tmp[0] = 0;
                for (size_t i = 0; tmp[i]; i++) PUT((unsigned char)tmp[i]);
            }
        }
    }
    d[o < n ? o : n - 1] = 0;
#undef PUT
    return o < n ? (int)o : -1;
}
/* fprintf / vfprintf where the format has %S, %C or %ls: those are UTF-16 here (-fshort-wchar), and
 * glibc reads them as 4-byte characters (a whole line could vanish). Other formats go straight through. */
static int ms_wide_spec(const char *f)
{
    for (; *f; f++) {
        if (*f != '%') continue;
        if (f[1] == '%') { f++; continue; }
        while (f[1] && strchr("-+ #0123456789.*hlzjtLI", f[1])) { if (f[1] == 'l' && (f[2] == 's' || f[2] == 'c')) return 1; f++; }
        if (f[1] == 'S' || f[1] == 'C') return 1;
    }
    return 0;
}
int hl_vfprintf(FILE *out, const char *fmt, va_list ap)
{
    static __thread wchar_t wf[2048], wo[8192];
    static __thread char o8[8192 * 3];
    size_t i;
    if (!ms_wide_spec(fmt)) return (vfprintf)(out, fmt, ap);   /* glibc's, not the macro */
    for (i = 0; fmt[i] && i + 1 < sizeof wf / sizeof wf[0]; i++) wf[i] = (wchar_t)(unsigned char)fmt[i];
    wf[i] = 0;
    vsw_core(wo, sizeof wo / sizeof wo[0], wf, ap, 1);
    to8(o8, sizeof o8, wo, 0);
    return fputs(o8, out) < 0 ? -1 : (int)strlen(o8);
}
/* snprintf where the format has %S, %C or %ls (UTF-16 here): through the formatter above, as fprintf */
int hl_vsnprintf(char *d, size_t n, const char *fmt, va_list ap)
{
    static __thread wchar_t wf[2048], wo[8192];
    static __thread char o8[8192 * 3];
    size_t i, len;
    if (!ms_wide_spec(fmt)) return vsnprintf(d, n, fmt, ap);
    for (i = 0; fmt[i] && i + 1 < sizeof wf / sizeof wf[0]; i++) wf[i] = (wchar_t)(unsigned char)fmt[i];
    wf[i] = 0;
    vsw_core(wo, sizeof wo / sizeof wo[0], wf, ap, 1);
    len = to8(o8, sizeof o8, wo, 0);
    if (d && n) { size_t k = len < n - 1 ? len : n - 1; memcpy(d, o8, k); d[k] = 0; }
    return (int)len;
}
int hl_snprintf(char *d, size_t n, const char *fmt, ...)
{
    va_list ap; int r;
    va_start(ap, fmt); r = hl_vsnprintf(d, n, fmt, ap); va_end(ap);
    return r;
}
int hl_fprintf(FILE *out, const char *fmt, ...)
{
    va_list ap; int r;
    va_start(ap, fmt); r = hl_vfprintf(out, fmt, ap); va_end(ap);
    return r;
}
int hl_swprintf_s(wchar_t *d, size_t n, const wchar_t *fmt, ...)
{
    va_list ap; int r;
    va_start(ap, fmt); r = hl_vswprintf(d, n, fmt, ap); va_end(ap);
    return r;
}
int hl_snwprintf(wchar_t *d, size_t n, const wchar_t *fmt, ...)
{
    va_list ap; int r;
    va_start(ap, fmt); r = hl_vswprintf(d, n, fmt, ap); va_end(ap);
    return r;
}

FILE *hl_wfopen(const wchar_t *path, const wchar_t *mode)
{
    char p[PATH_MAX], m[16];
    hl_path8(p, sizeof p, path);
    to8(m, sizeof m, mode, 0);
    { char *c; while ((c = strchr(m, 't'))) memmove(c, c + 1, strlen(c)); }   /* "rt": text mode is Windows' */
    return fopen(p, m);
}
errno_t hl_wfopen_s(FILE **f, const wchar_t *path, const wchar_t *mode)
{
    *f = hl_wfopen(path, mode);
    return *f ? 0 : errno;
}
errno_t hl_fopen_s(FILE **f, const char *path, const char *mode)
{
    char p[PATH_MAX];
    size_t i;
    snprintf(p, sizeof p, "%s", path);
    for (i = 0; p[i]; i++) if (p[i] == '\\') p[i] = '/';
    *f = fopen(p, mode);
    return *f ? 0 : errno;
}

/* ---- files ---------------------------------------------------------------------------------- */
static void to_filetime(time_t t, FILETIME *ft)
{
    unsigned long long v = ((unsigned long long)t + 11644473600ULL) * 10000000ULL;
    ft->dwLowDateTime = (DWORD)v; ft->dwHighDateTime = (DWORD)(v >> 32);
}
static DWORD attrs_of(const struct stat *st, const char *name)
{
    DWORD a = S_ISDIR(st->st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
    if (!(st->st_mode & S_IWUSR)) a |= FILE_ATTRIBUTE_READONLY;
    if (name && name[0] == '.') a |= FILE_ATTRIBUTE_HIDDEN;
    return a;
}

typedef struct { DIR *dir; char base[PATH_MAX]; char pat[256]; } HlFind;
static int find_next(HlFind *f, LPWIN32_FIND_DATAW fd)
{
    struct dirent *e;
    while ((e = readdir(f->dir))) {
        char full[PATH_MAX];
        struct stat st;
        if (fnmatch(f->pat, e->d_name, FNM_CASEFOLD)) continue;
        snprintf(full, sizeof full, "%s/%s", f->base, e->d_name);
        memset(fd, 0, sizeof *fd);
        if (!stat(full, &st)) {
            fd->dwFileAttributes = attrs_of(&st, e->d_name);
            fd->nFileSizeLow = (DWORD)st.st_size; fd->nFileSizeHigh = (DWORD)((unsigned long long)st.st_size >> 32);
            to_filetime(st.st_mtime, &fd->ftLastWriteTime);
            to_filetime(st.st_ctime, &fd->ftCreationTime);
            to_filetime(st.st_atime, &fd->ftLastAccessTime);
        }
        hl_utf8_to16(fd->cFileName, MAX_PATH, e->d_name);
        return 1;
    }
    return 0;
}
HANDLE FindFirstFileW(LPCWSTR pattern, LPWIN32_FIND_DATAW fd)
{
    char p[PATH_MAX], *slash;
    HlFind *f = (HlFind *)calloc(1, sizeof *f);
    hl_path8(p, sizeof p, pattern);
    slash = strrchr(p, '/');
    if (slash) { *slash = 0; snprintf(f->base, sizeof f->base, "%s", p[0] ? p : "/"); snprintf(f->pat, sizeof f->pat, "%s", slash + 1); }
    else { snprintf(f->base, sizeof f->base, "."); snprintf(f->pat, sizeof f->pat, "%s", p); }
    if (!strcmp(f->pat, "*.*")) snprintf(f->pat, sizeof f->pat, "*");
    f->dir = opendir(f->base);
    if (!f->dir || !find_next(f, fd)) {
        if (f->dir) closedir(f->dir);
        free(f);
        SetLastError(ERROR_FILE_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }
    return (HANDLE)f;
}
BOOL FindNextFileW(HANDLE h, LPWIN32_FIND_DATAW fd)
{
    if (h == INVALID_HANDLE_VALUE || !h) return FALSE;
    if (find_next((HlFind *)h, fd)) return TRUE;
    SetLastError(ERROR_NO_MORE_FILES);
    return FALSE;
}
BOOL FindClose(HANDLE h)
{
    HlFind *f = (HlFind *)h;
    if (h == INVALID_HANDLE_VALUE || !h) return FALSE;
    closedir(f->dir); free(f);
    return TRUE;
}

DWORD GetFileAttributesA(LPCSTR p)
{
    char q[PATH_MAX]; struct stat st; size_t i;
    snprintf(q, sizeof q, "%s", p);
    for (i = 0; q[i]; i++) if (q[i] == '\\') q[i] = '/';
    if (stat(q, &st)) return INVALID_FILE_ATTRIBUTES;
    return attrs_of(&st, strrchr(q, '/') ? strrchr(q, '/') + 1 : q);
}
DWORD GetFileAttributesW(LPCWSTR p) { char q[PATH_MAX]; hl_path8(q, sizeof q, p); return GetFileAttributesA(q); }
BOOL GetFileAttributesExW(LPCWSTR p, GET_FILEEX_INFO_LEVELS lvl, LPVOID out)
{
    char q[PATH_MAX]; struct stat st;
    WIN32_FILE_ATTRIBUTE_DATA *d = (WIN32_FILE_ATTRIBUTE_DATA *)out;
    (void)lvl;
    hl_path8(q, sizeof q, p);
    if (stat(q, &st)) { SetLastError(ERROR_FILE_NOT_FOUND); return FALSE; }
    memset(d, 0, sizeof *d);
    d->dwFileAttributes = attrs_of(&st, NULL);
    d->nFileSizeLow = (DWORD)st.st_size; d->nFileSizeHigh = (DWORD)((unsigned long long)st.st_size >> 32);
    to_filetime(st.st_mtime, &d->ftLastWriteTime);
    to_filetime(st.st_ctime, &d->ftCreationTime);
    to_filetime(st.st_atime, &d->ftLastAccessTime);
    return TRUE;
}
BOOL SetFileAttributesW(LPCWSTR p, DWORD a)
{
    char q[PATH_MAX]; struct stat st;
    hl_path8(q, sizeof q, p);
    if (stat(q, &st)) return FALSE;
    return !chmod(q, (a & FILE_ATTRIBUTE_READONLY) ? (st.st_mode & ~0222) : (st.st_mode | S_IWUSR));
}
BOOL DeleteFileA(LPCSTR p) { char q[PATH_MAX]; size_t i; snprintf(q, sizeof q, "%s", p); for (i = 0; q[i]; i++) if (q[i] == '\\') q[i] = '/'; return !unlink(q); }
BOOL DeleteFileW(LPCWSTR p) { char q[PATH_MAX]; hl_path8(q, sizeof q, p); return !unlink(q); }
BOOL CreateDirectoryA(LPCSTR p, LPSECURITY_ATTRIBUTES sa)
{
    char q[PATH_MAX]; size_t i;
    (void)sa;
    snprintf(q, sizeof q, "%s", p);
    for (i = 0; q[i]; i++) if (q[i] == '\\') q[i] = '/';
    if (!mkdir(q, 0755)) return TRUE;
    SetLastError(errno == EEXIST ? ERROR_ALREADY_EXISTS : ERROR_PATH_NOT_FOUND);
    return FALSE;
}
BOOL CreateDirectoryW(LPCWSTR p, LPSECURITY_ATTRIBUTES sa) { char q[PATH_MAX]; hl_path8(q, sizeof q, p); return CreateDirectoryA(q, sa); }
BOOL RemoveDirectoryW(LPCWSTR p) { char q[PATH_MAX]; hl_path8(q, sizeof q, p); return !rmdir(q); }
static int copy_file8(const char *a, const char *b)
{
    char buf[65536]; ssize_t n; int ok = 1;
    int in = open(a, O_RDONLY), out;
    if (in < 0) return 0;
    out = open(b, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (out < 0) { close(in); return 0; }
    while ((n = read(in, buf, sizeof buf)) > 0) if (write(out, buf, (size_t)n) != n) { ok = 0; break; }
    close(in); close(out);
    return ok && n == 0;
}
BOOL MoveFileExW(LPCWSTR a, LPCWSTR b, DWORD flags)
{
    char x[PATH_MAX], y[PATH_MAX];
    hl_path8(x, sizeof x, a); hl_path8(y, sizeof y, b);
    if (!(flags & MOVEFILE_REPLACE_EXISTING) && !access(y, F_OK)) { SetLastError(ERROR_ALREADY_EXISTS); return FALSE; }
    if (!rename(x, y)) return TRUE;
    if (errno == EXDEV && (flags & MOVEFILE_COPY_ALLOWED) && copy_file8(x, y)) { unlink(x); return TRUE; }
    return FALSE;
}
BOOL MoveFileW(LPCWSTR a, LPCWSTR b) { return MoveFileExW(a, b, MOVEFILE_COPY_ALLOWED); }
BOOL CopyFileW(LPCWSTR a, LPCWSTR b, BOOL failIfExists)
{
    char x[PATH_MAX], y[PATH_MAX];
    hl_path8(x, sizeof x, a); hl_path8(y, sizeof y, b);
    if (failIfExists && !access(y, F_OK)) { SetLastError(ERROR_ALREADY_EXISTS); return FALSE; }
    return copy_file8(x, y);
}
int SHCreateDirectoryExW(HWND h, LPCWSTR p, LPSECURITY_ATTRIBUTES sa)
{
    char q[PATH_MAX]; size_t i;
    (void)h; (void)sa;
    hl_path8(q, sizeof q, p);
    for (i = 1; q[i]; i++) if (q[i] == '/') { q[i] = 0; mkdir(q, 0755); q[i] = '/'; }
    if (!mkdir(q, 0755)) return 0;
    return errno == EEXIST ? ERROR_ALREADY_EXISTS : ERROR_PATH_NOT_FOUND;
}
/* Paths handed back to the game are Windows-style, as the ones it builds itself */
static DWORD win_seps(LPWSTR p) { DWORD k = 0; for (; p[k]; k++) if (p[k] == '/') p[k] = '\\'; return k; }
DWORD GetCurrentDirectoryW(DWORD n, LPWSTR out)
{
    char c[PATH_MAX];
    if (!getcwd(c, sizeof c)) return 0;
    hl_utf8_to16(out, n, c);
    return win_seps(out);
}
DWORD GetFullPathNameW(LPCWSTR p, DWORD n, LPWSTR out, LPWSTR *filePart)
{
    char q[PATH_MAX], full[PATH_MAX];
    hl_path8(q, sizeof q, p);
    if (q[0] == '/') snprintf(full, sizeof full, "%s", q);
    else { char c[PATH_MAX]; if (!getcwd(c, sizeof c)) return 0; snprintf(full, sizeof full, "%s/%s", c, q); }
    { char r[PATH_MAX]; if (realpath(full, r)) snprintf(full, sizeof full, "%s", r); }
    hl_utf8_to16(out, n, full);
    win_seps(out);
    if (filePart) { wchar_t *s = hl_wcsrchr(out, '\\'); *filePart = s ? s + 1 : out; }
    return (DWORD)hl_wcslen(out);
}
DWORD GetModuleFileNameA(HMODULE m, LPSTR out, DWORD n)
{
    ssize_t k;
    (void)m;
    if (!n) return 0;
    k = readlink("/proc/self/exe", out, n - 1);
    if (k < 0) { out[0] = 0; return 0; }
    out[k] = 0;
    /* Windows-style, like every other path the game builds ("<exe dir>\\shadercache"); the file calls
     * turn the separators back (hl_path8, hl_fopen8) */
    for (ssize_t i = 0; i < k; i++) if (out[i] == '/') out[i] = '\\';
    return (DWORD)k;
}
DWORD GetModuleFileNameW(HMODULE m, LPWSTR out, DWORD n)
{
    char p[PATH_MAX];
    if (!GetModuleFileNameA(m, p, sizeof p)) return 0;
    hl_utf8_to16(out, n, p);
    return (DWORD)hl_wcslen(out);
}
static int rm_tree(const char *p)
{
    struct stat st;
    if (lstat(p, &st)) return -1;
    if (S_ISDIR(st.st_mode)) {
        DIR *d = opendir(p); struct dirent *e;
        if (d) {
            while ((e = readdir(d))) {
                char c[PATH_MAX];
                if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
                snprintf(c, sizeof c, "%s/%s", p, e->d_name);
                rm_tree(c);
            }
            closedir(d);
        }
        return rmdir(p);
    }
    return unlink(p);
}
int SHFileOperationW(LPSHFILEOPSTRUCTW op)
{
    const wchar_t *s;
    if (op->wFunc != FO_DELETE) return 1;
    for (s = op->pFrom; s && *s; s += hl_wcslen(s) + 1) {   /* a double-terminated list */
        char q[PATH_MAX]; hl_path8(q, sizeof q, s); rm_tree(q);
    }
    return 0;
}
HRESULT SHGetFolderPathW(HWND h, int csidl, HANDLE tok, DWORD flags, LPWSTR out)
{
    char p[PATH_MAX]; const char *x = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    (void)h; (void)csidl; (void)tok; (void)flags;
    if (x && *x) snprintf(p, sizeof p, "%s", x);
    else snprintf(p, sizeof p, "%s/.local/share", home ? home : ".");
    hl_utf8_to16(out, MAX_PATH, p);
    return 0;
}

/* ---- environment, command line, processes ---------------------------------------------------- */
DWORD GetEnvironmentVariableA(LPCSTR name, LPSTR out, DWORD n)
{
    const char *v = getenv(name);
    size_t k;
    if (!strcmp(name, "LOCALAPPDATA") && !v) {    /* the Windows data folder: XDG's on Linux */
        static char d[PATH_MAX]; const char *x = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
        if (x && *x) snprintf(d, sizeof d, "%s", x); else snprintf(d, sizeof d, "%s/.local/share", home ? home : ".");
        v = d;
    }
    if (!v) { SetLastError(203); return 0; }
    k = strlen(v);
    if (!out || k + 1 > n) return (DWORD)(k + 1);
    memcpy(out, v, k + 1);
    return (DWORD)k;
}
DWORD GetEnvironmentVariableW(LPCWSTR name, LPWSTR out, DWORD n)
{
    char nm[256], v[PATH_MAX * 2]; DWORD k;
    wchar_t w[PATH_MAX * 2];
    to8(nm, sizeof nm, name, 0);
    k = GetEnvironmentVariableA(nm, v, sizeof v);
    if (!k || k >= sizeof v) return 0;
    hl_utf8_to16(w, PATH_MAX * 2, v);
    k = (DWORD)hl_wcslen(w);
    if (!out || k + 1 > n) return k + 1;
    memcpy(out, w, (k + 1) * sizeof *w);
    return k;
}
BOOL SetEnvironmentVariableA(LPCSTR name, LPCSTR value) { return value ? !setenv(name, value, 1) : !unsetenv(name); }
BOOL SetEnvironmentVariableW(LPCWSTR name, LPCWSTR value)
{
    char nm[256], v[PATH_MAX * 2];
    to8(nm, sizeof nm, name, 0);
    if (!value) return SetEnvironmentVariableA(nm, NULL);
    to8(v, sizeof v, value, 0);
    return SetEnvironmentVariableA(nm, v);
}
LPWSTR GetCommandLineW(void)
{
    static wchar_t line[8192];
    char buf[8192], out[8192]; size_t n = 0, o = 0, i;
    FILE *f;
    if (line[0]) return line;
    f = fopen("/proc/self/cmdline", "rb");
    if (f) { n = fread(buf, 1, sizeof buf - 1, f); fclose(f); }
    for (i = 0; i < n && o + 4 < sizeof out; ) {         /* each argument quoted, as Windows would */
        size_t k = strlen(buf + i);
        o += (size_t)snprintf(out + o, sizeof out - o, "%s\"%s\"", o ? " " : "", buf + i);
        i += k + 1;
    }
    out[o < sizeof out ? o : sizeof out - 1] = 0;
    hl_utf8_to16(line, 8192, out);
    return line;
}
BOOL CreateProcessW(LPCWSTR app, LPWSTR cmd, LPSECURITY_ATTRIBUTES pa, LPSECURITY_ATTRIBUTES ta, BOOL inherit,
                    DWORD flags, LPVOID env, LPCWSTR dir, LPSTARTUPINFOW si, LPPROCESS_INFORMATION pi)
{
    /* Our only use is the game restarting itself: run the command line through the shell. */
    char line[8192], cwd[PATH_MAX];
    pid_t pid;
    (void)pa; (void)ta; (void)inherit; (void)flags; (void)env; (void)si;
    if (cmd) to8(line, sizeof line, cmd, 0); else if (app) to8(line, sizeof line, app, 1); else return FALSE;
    for (char *c = line; *c; c++) if (*c == '\\') *c = '/';   /* the exe path came from GetModuleFileName */
    if (dir) hl_path8(cwd, sizeof cwd, dir);
    pid = fork();
    if (pid < 0) return FALSE;
    if (!pid) {
        if (dir && chdir(cwd)) _exit(127);
        execl("/bin/sh", "sh", "-c", line, (char *)NULL);
        _exit(127);
    }
    if (pi) { memset(pi, 0, sizeof *pi); pi->dwProcessId = (DWORD)pid; }
    return TRUE;
}

/* ---- INI files: read whole, small files (settings.ini, mod.ini) ------------------------------------ */
static char *slurp(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb"); char *b; long n;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    b = (char *)malloc((size_t)n + 1);
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    fclose(f);
    if (b) { b[n] = 0; if (len) *len = (size_t)n; }
    return b;
}
static void trim(char *s)
{
    size_t n = strlen(s), i = 0;
    while (n && isspace((unsigned char)s[n - 1])) s[--n] = 0;
    while (s[i] && isspace((unsigned char)s[i])) i++;
    if (i) memmove(s, s + i, n - i + 1);
}
static void ini_path(char *out, size_t n, const char *file)
{
    size_t i;
    snprintf(out, n, "%s", file);
    for (i = 0; out[i]; i++) if (out[i] == '\\') out[i] = '/';
}
/* value of sec/key into out; returns 1 if found */
static int ini_get(const char *file, const char *sec, const char *key, char *out, size_t n)
{
    char p[PATH_MAX], *b, *line, *save = NULL; int in = 0, found = 0;
    ini_path(p, sizeof p, file);
    if (!(b = slurp(p, NULL))) return 0;
    for (line = strtok_r(b, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        char l[1024]; char *eq;
        snprintf(l, sizeof l, "%s", line); trim(l);
        if (l[0] == ';' || l[0] == '#' || !l[0]) continue;
        if (l[0] == '[') { char *e = strchr(l, ']'); if (e) *e = 0; in = !strcasecmp(l + 1, sec); continue; }
        if (!in || !(eq = strchr(l, '='))) continue;
        *eq = 0; trim(l);
        if (strcasecmp(l, key)) continue;
        { char v[1024]; snprintf(v, sizeof v, "%s", eq + 1); trim(v);
          if (v[0] == '"' && strlen(v) > 1 && v[strlen(v) - 1] == '"') { v[strlen(v) - 1] = 0; memmove(v, v + 1, strlen(v)); }
          snprintf(out, n, "%s", v); }
        found = 1; break;
    }
    free(b);
    return found;
}
UINT GetPrivateProfileIntA(LPCSTR sec, LPCSTR key, INT def, LPCSTR file)
{
    char v[64];
    if (!ini_get(file, sec, key, v, sizeof v) || !v[0]) return (UINT)def;
    return (UINT)strtol(v, NULL, 10);
}
DWORD GetPrivateProfileStringA(LPCSTR sec, LPCSTR key, LPCSTR def, LPSTR out, DWORD n, LPCSTR file)
{
    if (!n) return 0;
    if (!sec || !key || !ini_get(file, sec, key, out, n)) snprintf(out, n, "%s", def ? def : "");
    return (DWORD)strlen(out);
}
BOOL WritePrivateProfileStringA(LPCSTR sec, LPCSTR key, LPCSTR val, LPCSTR file)
{
    char p[PATH_MAX], *b, *line, *save = NULL; size_t cap, o = 0; int in = 0, done = 0, seen = 0;
    char *out;
    ini_path(p, sizeof p, file);
    b = slurp(p, NULL);
    cap = (b ? strlen(b) : 0) + strlen(sec) + (key ? strlen(key) : 0) + (val ? strlen(val) : 0) + 64;
    out = (char *)malloc(cap);
    if (!out) { free(b); return FALSE; }
#define EMIT(...) (o += (size_t)snprintf(out + o, cap - o, __VA_ARGS__))
    for (line = b ? strtok_r(b, "\n", &save) : NULL; line; line = strtok_r(NULL, "\n", &save)) {
        char l[1024]; snprintf(l, sizeof l, "%s", line); trim(l);
        if (l[0] == '[') {
            if (in && !done && key && val) { EMIT("%s=%s\n", key, val); done = 1; }
            { char t[1024]; char *e; snprintf(t, sizeof t, "%s", l + 1); e = strchr(t, ']'); if (e) *e = 0; in = !strcasecmp(t, sec); seen |= in; }
            if (in && !key) continue;          /* deleting the section */
        } else if (in) {
            char k[1024]; char *eq;
            if (!key) continue;
            snprintf(k, sizeof k, "%s", l); eq = strchr(k, '=');
            if (eq) { *eq = 0; trim(k); if (!strcasecmp(k, key)) { if (val && !done) { EMIT("%s=%s\n", key, val); done = 1; } continue; } }
        }
        EMIT("%s\n", line[strlen(line) - 1] == '\r' ? (line[strlen(line) - 1] = 0, line) : line);
    }
    if (key && val && !done) { if (!seen) EMIT("[%s]\n", sec); else if (!in) EMIT("[%s]\n", sec); EMIT("%s=%s\n", key, val); }
#undef EMIT
    free(b);
    { FILE *f = fopen(p, "wb"); if (!f) { free(out); return FALSE; } fwrite(out, 1, o, f); fclose(f); }
    free(out);
    return TRUE;
}
UINT GetPrivateProfileIntW(LPCWSTR sec, LPCWSTR key, INT def, LPCWSTR file)
{
    char s[256], k[256], f[PATH_MAX];
    to8(s, sizeof s, sec, 0); to8(k, sizeof k, key, 0); hl_path8(f, sizeof f, file);
    return GetPrivateProfileIntA(s, k, def, f);
}
DWORD GetPrivateProfileStringW(LPCWSTR sec, LPCWSTR key, LPCWSTR def, LPWSTR out, DWORD n, LPCWSTR file)
{
    char s[256], k[256], d[1024], f[PATH_MAX], v[2048];
    if (!n) return 0;
    if (!sec || !key) { out[0] = 0; return 0; }
    to8(s, sizeof s, sec, 0); to8(k, sizeof k, key, 0); to8(d, sizeof d, def ? def : L"", 0); hl_path8(f, sizeof f, file);
    GetPrivateProfileStringA(s, k, d, v, sizeof v, f);
    hl_utf8_to16(out, n, v);
    return (DWORD)hl_wcslen(out);
}
DWORD GetPrivateProfileSectionNamesW(LPWSTR out, DWORD n, LPCWSTR file)
{
    char f[PATH_MAX], *b, *line, *save = NULL; DWORD o = 0;
    hl_path8(f, sizeof f, file);
    if (n < 2) return 0;
    if ((b = slurp(f, NULL))) {
        for (line = strtok_r(b, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
            char l[1024]; char *e; wchar_t w[512]; size_t k;
            snprintf(l, sizeof l, "%s", line); trim(l);
            if (l[0] != '[' || !(e = strchr(l, ']'))) continue;
            *e = 0; hl_utf8_to16(w, 512, l + 1); k = hl_wcslen(w);
            if (o + k + 2 > n) break;
            memcpy(out + o, w, (k + 1) * sizeof *w); o += (DWORD)(k + 1);
        }
        free(b);
    }
    out[o] = 0;            /* the list ends with an empty name */
    return o;
}
BOOL WritePrivateProfileStringW(LPCWSTR sec, LPCWSTR key, LPCWSTR val, LPCWSTR file)
{
    char s[256], k[256], v[2048], f[PATH_MAX];
    to8(s, sizeof s, sec, 0); hl_path8(f, sizeof f, file);
    if (key) to8(k, sizeof k, key, 0);
    if (val) to8(v, sizeof v, val, 0);
    return WritePrivateProfileStringA(s, key ? k : NULL, val ? v : NULL, f);
}

/* ---- handle-based file calls over the toolkit's fd-backed handles ---------------------------- */
#include <sys/statvfs.h>
#include <signal.h>
#include <pthread.h>
BOOL SetFilePointerEx(HANDLE h, LARGE_INTEGER dist, PLARGE_INTEGER newpos, DWORD method)
{
    int fd = w32_handle_fd(h);
    off_t r;
    if (fd < 0) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    r = lseek(fd, (off_t)dist.QuadPart, method == FILE_END ? SEEK_END : method == FILE_CURRENT ? SEEK_CUR : SEEK_SET);
    if (r < 0) return FALSE;
    if (newpos) newpos->QuadPart = (LONGLONG)r;
    return TRUE;
}
BOOL SetEndOfFile(HANDLE h)
{
    int fd = w32_handle_fd(h);
    off_t cur;
    if (fd < 0) return FALSE;
    cur = lseek(fd, 0, SEEK_CUR);
    return cur >= 0 && !ftruncate(fd, cur);
}
BOOL GetFileInformationByHandle(HANDLE h, LPBY_HANDLE_FILE_INFORMATION fi)
{
    int fd = w32_handle_fd(h);
    struct stat st;
    const char *p = w32_handle_path(h);
    if (fd < 0 || fstat(fd, &st)) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    memset(fi, 0, sizeof *fi);
    fi->dwFileAttributes = attrs_of(&st, p ? (strrchr(p, '/') ? strrchr(p, '/') + 1 : p) : NULL);
    to_filetime(st.st_ctime, &fi->ftCreationTime);
    to_filetime(st.st_atime, &fi->ftLastAccessTime);
    to_filetime(st.st_mtime, &fi->ftLastWriteTime);
    fi->dwVolumeSerialNumber = (DWORD)st.st_dev;
    fi->nFileSizeLow = (DWORD)st.st_size; fi->nFileSizeHigh = (DWORD)((unsigned long long)st.st_size >> 32);
    fi->nNumberOfLinks = (DWORD)st.st_nlink;
    fi->nFileIndexLow = (DWORD)st.st_ino; fi->nFileIndexHigh = (DWORD)((unsigned long long)st.st_ino >> 32);
    return TRUE;
}
BOOL SetFileInformationByHandle(HANDLE h, FILE_INFO_BY_HANDLE_CLASS cls, LPVOID info, DWORD size)
{
    int fd = w32_handle_fd(h);
    const char *path = w32_handle_path(h);
    (void)size;
    if (fd < 0) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    if (cls == FileAllocationInfo || cls == FileEndOfFileInfo)
        return !ftruncate(fd, (off_t)((FILE_ALLOCATION_INFO *)info)->AllocationSize.QuadPart);
    if (cls == FileDispositionInfo)       /* Windows deletes at close; an open fd survives unlink here */
        return !((FILE_DISPOSITION_INFO *)info)->DeleteFile || (path && !unlink(path));
    if (cls == FileRenameInfo) {
        FILE_RENAME_INFO *r = (FILE_RENAME_INFO *)info;
        char to[PATH_MAX];
        if (!path) return FALSE;
        hl_path8(to, sizeof to, r->FileName);
        if (!r->ReplaceIfExists && !access(to, F_OK)) { SetLastError(ERROR_ALREADY_EXISTS); return FALSE; }
        if (rename(path, to)) return FALSE;
        w32_handle_set_path(h, to);
        return TRUE;
    }
    return FALSE;
}
DWORD GetFinalPathNameByHandleW(HANDLE h, LPWSTR out, DWORD n, DWORD flags)
{
    const char *p = w32_handle_path(h);
    char full[PATH_MAX];
    (void)flags;
    if (!p) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    if (!realpath(p, full)) snprintf(full, sizeof full, "%s", p);
    hl_utf8_to16(out, n, full);
    return win_seps(out);
}
static time_t from_filetime(const FILETIME *ft)
{
    unsigned long long v = ((unsigned long long)ft->dwHighDateTime << 32) | ft->dwLowDateTime;
    return (time_t)(v / 10000000ULL - 11644473600ULL);
}
BOOL SetFileTime(HANDLE h, const FILETIME *ct, const FILETIME *at, const FILETIME *wt)
{
    int fd = w32_handle_fd(h);
    struct timespec ts[2];
    (void)ct;
    if (fd < 0) return FALSE;
    ts[0].tv_nsec = at && (at->dwLowDateTime | at->dwHighDateTime) ? 0 : UTIME_OMIT;
    ts[1].tv_nsec = wt && (wt->dwLowDateTime | wt->dwHighDateTime) ? 0 : UTIME_OMIT;
    ts[0].tv_sec = ts[0].tv_nsec ? 0 : from_filetime(at);
    ts[1].tv_sec = ts[1].tv_nsec ? 0 : from_filetime(wt);
    return !futimens(fd, ts);
}
BOOL GetDiskFreeSpaceExW(LPCWSTR dir, PULARGE_INTEGER freeToCaller, PULARGE_INTEGER total, PULARGE_INTEGER totalFree)
{
    char p[PATH_MAX];
    struct statvfs v;
    if (dir) hl_path8(p, sizeof p, dir); else snprintf(p, sizeof p, ".");
    if (statvfs(p, &v)) return FALSE;
    if (freeToCaller) freeToCaller->QuadPart = (ULONGLONG)v.f_bavail * v.f_frsize;
    if (total) total->QuadPart = (ULONGLONG)v.f_blocks * v.f_frsize;
    if (totalFree) totalFree->QuadPart = (ULONGLONG)v.f_bfree * v.f_frsize;
    return TRUE;
}
/* OpenProcess: an event the watcher thread sets once the process is gone (kill(pid, 0) fails). */
struct hl_proc { DWORD pid; HANDLE ev; };
static void *proc_watch(void *a)
{
    struct hl_proc *p = (struct hl_proc *)a;
    while (!kill((pid_t)p->pid, 0) || errno == EPERM) usleep(50000);
    SetEvent(p->ev);
    free(p);
    return NULL;
}
HANDLE OpenProcess(DWORD access, BOOL inherit, DWORD pid)
{
    struct hl_proc *p;
    pthread_t t;
    (void)access; (void)inherit;
    if (kill((pid_t)pid, 0) && errno != EPERM) return NULL;
    p = (struct hl_proc *)malloc(sizeof *p);
    p->pid = pid;
    p->ev = CreateEventA(NULL, TRUE, FALSE, NULL);
    { HANDLE ev = p->ev;
      if (pthread_create(&t, NULL, proc_watch, p)) { free(p); return ev; }
      pthread_detach(t);
      return ev; }
}

/* ---- process start-up: environment block, current folder, libraries ------------------------- */
#include <dlfcn.h>
extern char **environ;
#undef fopen
#undef freopen
LPCH GetEnvironmentStringsA(void)
{
    size_t n = 1, o = 0; char **e; char *b;
    for (e = environ; *e; e++) n += strlen(*e) + 1;
    b = (char *)malloc(n);
    if (!b) return NULL;
    for (e = environ; *e; e++) { size_t k = strlen(*e) + 1; memcpy(b + o, *e, k); o += k; }
    b[o] = 0;
    return b;
}
BOOL FreeEnvironmentStringsA(LPCH block) { free(block); return TRUE; }
static void slashes(char *out, size_t n, const char *in)
{
    size_t i;
    snprintf(out, n, "%s", in);
    for (i = 0; out[i]; i++) if (out[i] == '\\') out[i] = '/';
}
BOOL SetCurrentDirectoryA(LPCSTR dir) { char p[PATH_MAX]; slashes(p, sizeof p, dir); return !chdir(p); }
BOOL MoveFileExA(LPCSTR a, LPCSTR b, DWORD flags)
{
    char x[PATH_MAX], y[PATH_MAX];
    slashes(x, sizeof x, a); slashes(y, sizeof y, b);
    if (!(flags & MOVEFILE_REPLACE_EXISTING) && !access(y, F_OK)) return FALSE;
    return !rename(x, y);
}
LPSTR GetCommandLineA(void)
{
    static char line[8192];
    if (!line[0]) to8(line, sizeof line, GetCommandLineW(), 0);
    return line;
}
HMODULE GetModuleHandleA(LPCSTR name) { return name ? NULL : dlopen(NULL, RTLD_NOW); }
HMODULE LoadLibraryA(LPCSTR name)
{
    void *h = dlopen(name, RTLD_NOW | RTLD_LOCAL);
    if (!h) {   /* "SDL3.dll" -> libSDL3.so.0 / libSDL3.so */
        char base[256], try1[300]; const char *dot = strrchr(name, '.');
        size_t k = dot && !strcasecmp(dot, ".dll") ? (size_t)(dot - name) : strlen(name);
        snprintf(base, sizeof base, "%.*s", (int)k, name);
        snprintf(try1, sizeof try1, "lib%s.so.0", base); h = dlopen(try1, RTLD_NOW | RTLD_LOCAL);
        if (!h) { snprintf(try1, sizeof try1, "lib%s.so", base); h = dlopen(try1, RTLD_NOW | RTLD_LOCAL); }
    }
    return (HMODULE)h;
}
FARPROC GetProcAddress(HMODULE m, LPCSTR name) { return m ? (FARPROC)dlsym(m, name) : NULL; }
BOOL FreeLibrary(HMODULE m) { return m && !dlclose(m); }
FILE *hl_fopen8(const char *path, const char *mode)
{
    char p[PATH_MAX], m[16]; char *c;
    if (!strcmp(path, "NUL")) path = "/dev/null";
    slashes(p, sizeof p, path);
    snprintf(m, sizeof m, "%s", mode);
    while ((c = strchr(m, 't'))) memmove(c, c + 1, strlen(c));
    return fopen(p, m);
}
FILE *hl_freopen8(const char *path, const char *mode, FILE *f)
{
    char p[PATH_MAX];
    if (!strcmp(path, "NUL")) path = "/dev/null";
    slashes(p, sizeof p, path);
    return freopen(p, mode, f);
}

/* ---- one-time initialisation (InitOnceBeginInitialize / InitOnceComplete) ----
 * once->Ptr: 0 = not started, 1 = done, 2 = being run by one thread. */
BOOL InitOnceBeginInitialize(PINIT_ONCE once, DWORD flags, BOOL *pending, PVOID *context)
{
    (void)flags; (void)context;
    for (;;) {
        void *expect = NULL;
        if (__atomic_load_n(&once->Ptr, __ATOMIC_ACQUIRE) == (void *)1) { *pending = FALSE; return TRUE; }
        if (__atomic_compare_exchange_n(&once->Ptr, &expect, (void *)2, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            *pending = TRUE; return TRUE;
        }
        sched_yield();
    }
}
BOOL InitOnceComplete(PINIT_ONCE once, DWORD flags, PVOID context)
{
    (void)flags; (void)context;
    __atomic_store_n(&once->Ptr, (void *)1, __ATOMIC_RELEASE);
    return TRUE;
}
