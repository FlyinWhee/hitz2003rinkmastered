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
void hl_path8(char *out, size_t n, const wchar_t *w) { to8(out, n, w, 1); }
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

/* swprintf with MSVC's rules: in a wide format, %s and %c are wide, %S / %hs / %hc narrow, %ls wide. */
int hl_vswprintf(wchar_t *d, size_t n, const wchar_t *f, va_list ap)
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
                    int is_wide = (c == 's' || c == 'c') ? !narrow : l;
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
DWORD GetCurrentDirectoryW(DWORD n, LPWSTR out)
{
    char c[PATH_MAX];
    if (!getcwd(c, sizeof c)) return 0;
    hl_utf8_to16(out, n, c);
    return (DWORD)hl_wcslen(out);
}
DWORD GetFullPathNameW(LPCWSTR p, DWORD n, LPWSTR out, LPWSTR *filePart)
{
    char q[PATH_MAX], full[PATH_MAX];
    hl_path8(q, sizeof q, p);
    if (q[0] == '/') snprintf(full, sizeof full, "%s", q);
    else { char c[PATH_MAX]; if (!getcwd(c, sizeof c)) return 0; snprintf(full, sizeof full, "%s/%s", c, q); }
    { char r[PATH_MAX]; if (realpath(full, r)) snprintf(full, sizeof full, "%s", r); }
    hl_utf8_to16(out, n, full);
    if (filePart) { wchar_t *s = hl_wcsrchr(out, '/'); *filePart = s ? s + 1 : out; }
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
