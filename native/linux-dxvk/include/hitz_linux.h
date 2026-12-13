/* Forced first include (-include) for the Linux (DXVK-native) build of our Windows-side files.
 *
 * Built with -fshort-wchar, so wchar_t, L"..." literals and the toolkit's WCHAR are all 16-bit UTF-16,
 * as on Windows. glibc's wcs* functions assume 32-bit wchar_t, so every wide-string function our files
 * call is mapped here to a 16-bit version (hitz_linux.c), and the W file / INI / path calls convert
 * UTF-16 paths to UTF-8, with '\' read as '/'. The rest of Win32 comes from the toolkit's POSIX layer
 * (win32_compat.h) through include/windows.h. */
#pragma once
#ifndef HITZ_LINUX_H
#define HITZ_LINUX_H

#include <wchar.h>      /* first, so the renames below do not touch glibc's own declarations */
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <windows.h>    /* include/windows.h: the toolkit's POSIX Win32 layer */

#ifdef __cplusplus
extern "C" {
#endif

#ifndef min
#define min(a, b) (((a) < (b)) ? (a) : (b))
#endif
#ifndef max
#define max(a, b) (((a) > (b)) ? (a) : (b))
#endif
#define __declspec(x)
#define _countof(a) (sizeof(a) / sizeof((a)[0]))
typedef int errno_t;

/* ---- 16-bit wide strings ---------------------------------------------- */
size_t   hl_wcslen(const wchar_t *s);
int      hl_wcscmp(const wchar_t *a, const wchar_t *b);
int      hl_wcsncmp(const wchar_t *a, const wchar_t *b, size_t n);
int      hl_wcsicmp(const wchar_t *a, const wchar_t *b);
int      hl_wcsnicmp(const wchar_t *a, const wchar_t *b, size_t n);
wchar_t *hl_wcscpy(wchar_t *d, const wchar_t *s);
wchar_t *hl_wcschr(const wchar_t *s, wchar_t c);
wchar_t *hl_wcsrchr(const wchar_t *s, wchar_t c);
wchar_t *hl_wcsstr(const wchar_t *h, const wchar_t *n);
long     hl_wcstol(const wchar_t *s, wchar_t **end, int base);
unsigned long hl_wcstoul(const wchar_t *s, wchar_t **end, int base);
errno_t  hl_wcscpy_s(wchar_t *d, size_t n, const wchar_t *s);
errno_t  hl_wcsncpy_s(wchar_t *d, size_t n, const wchar_t *s, size_t count);
errno_t  hl_wcscat_s(wchar_t *d, size_t n, const wchar_t *s);
int      hl_vswprintf(wchar_t *d, size_t n, const wchar_t *fmt, va_list ap);   /* MSVC rules: %s is wide */
int      hl_swprintf_s(wchar_t *d, size_t n, const wchar_t *fmt, ...);
int      hl_snwprintf(wchar_t *d, size_t n, const wchar_t *fmt, ...);
FILE    *hl_wfopen(const wchar_t *path, const wchar_t *mode);
errno_t  hl_wfopen_s(FILE **f, const wchar_t *path, const wchar_t *mode);

#define wcslen      hl_wcslen
#define wcscmp      hl_wcscmp
#define wcsncmp     hl_wcsncmp
#define _wcsicmp    hl_wcsicmp
#define _wcsnicmp   hl_wcsnicmp
#define wcscpy      hl_wcscpy
#define wcschr      hl_wcschr
#define wcsrchr     hl_wcsrchr
#define wcsstr      hl_wcsstr
#define wcstol      hl_wcstol
#define wcstoul     hl_wcstoul
#define _wtoi(s)    ((int)hl_wcstol((s), NULL, 10))
#define wcscpy_s    hl_wcscpy_s
#define wcsncpy_s   hl_wcsncpy_s
#define wcscat_s    hl_wcscat_s
#define swprintf_s  hl_swprintf_s
#define _snwprintf  hl_snwprintf
#define _wfopen     hl_wfopen
#define _wfopen_s   hl_wfopen_s
#define _TRUNCATE   ((size_t)-1)

/* UTF-16 <-> UTF-8, '\' -> '/' for paths (out is always terminated) */
void hl_path8(char *out, size_t n, const wchar_t *w);
void hl_utf8_to16(wchar_t *out, size_t n, const char *s);

/* ---- narrow CRT names ---------------------------------------------------- */
#define _snprintf   snprintf
#define _vsnprintf  vsnprintf
#define _strdup     strdup
#define _fileno     fileno
#define _dup2       dup2
#define sprintf_s   snprintf
#define strcpy_s(d, n, s)  ((void)snprintf((d), (n), "%s", (s)))
#define strncpy_s(d, n, s, c) ((void)snprintf((d), (n), "%.*s", (int)(c), (s)))
#define strcat_s(d, n, s)  ((void)(strlen(d) < (n) ? snprintf((d) + strlen(d), (n) - strlen(d), "%s", (s)) : 0))
errno_t hl_fopen_s(FILE **f, const char *path, const char *mode);
#define fopen_s     hl_fopen_s

/* ---- files ------------------------------------------------------------------ */
#ifndef INVALID_FILE_ATTRIBUTES
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)
#endif
#define FILE_ATTRIBUTE_READONLY 0x00000001u
#define FILE_ATTRIBUTE_HIDDEN   0x00000002u
#define FILE_ATTRIBUTE_NORMAL   0x00000080u
#define MOVEFILE_REPLACE_EXISTING 0x1u
#define MOVEFILE_COPY_ALLOWED     0x2u
#define MOVEFILE_WRITE_THROUGH    0x8u
#define ERROR_ALREADY_EXISTS 183
#define ERROR_FILE_NOT_FOUND 2
#define ERROR_PATH_NOT_FOUND 3
#define ERROR_NO_MORE_FILES 18

typedef struct _WIN32_FIND_DATAW {
    DWORD dwFileAttributes;
    FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime;
    DWORD nFileSizeHigh, nFileSizeLow, dwReserved0, dwReserved1;
    WCHAR cFileName[MAX_PATH];
    WCHAR cAlternateFileName[14];
} WIN32_FIND_DATAW, *LPWIN32_FIND_DATAW;
typedef struct _WIN32_FILE_ATTRIBUTE_DATA {
    DWORD dwFileAttributes;
    FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime;
    DWORD nFileSizeHigh, nFileSizeLow;
} WIN32_FILE_ATTRIBUTE_DATA, *LPWIN32_FILE_ATTRIBUTE_DATA;
typedef enum { GetFileExInfoStandard } GET_FILEEX_INFO_LEVELS;

HANDLE FindFirstFileW(LPCWSTR pattern, LPWIN32_FIND_DATAW fd);
BOOL   FindNextFileW(HANDLE h, LPWIN32_FIND_DATAW fd);
BOOL   FindClose(HANDLE h);
DWORD  GetFileAttributesW(LPCWSTR p);
DWORD  GetFileAttributesA(LPCSTR p);
BOOL   GetFileAttributesExW(LPCWSTR p, GET_FILEEX_INFO_LEVELS lvl, LPVOID out);
BOOL   SetFileAttributesW(LPCWSTR p, DWORD a);
BOOL   DeleteFileW(LPCWSTR p);
BOOL   DeleteFileA(LPCSTR p);
BOOL   CreateDirectoryW(LPCWSTR p, LPSECURITY_ATTRIBUTES sa);
BOOL   CreateDirectoryA(LPCSTR p, LPSECURITY_ATTRIBUTES sa);
BOOL   RemoveDirectoryW(LPCWSTR p);
BOOL   MoveFileW(LPCWSTR a, LPCWSTR b);
BOOL   MoveFileExW(LPCWSTR a, LPCWSTR b, DWORD flags);
BOOL   CopyFileW(LPCWSTR a, LPCWSTR b, BOOL failIfExists);
int    SHCreateDirectoryExW(HWND h, LPCWSTR p, LPSECURITY_ATTRIBUTES sa);
DWORD  GetCurrentDirectoryW(DWORD n, LPWSTR out);
DWORD  GetFullPathNameW(LPCWSTR p, DWORD n, LPWSTR out, LPWSTR *filePart);
DWORD  GetModuleFileNameW(HMODULE m, LPWSTR out, DWORD n);
DWORD  GetModuleFileNameA(HMODULE m, LPSTR out, DWORD n);

/* SHFileOperationW: FO_DELETE of a folder tree is all our files use */
#define FO_DELETE 3
#define FOF_SILENT 0x4
#define FOF_NOCONFIRMATION 0x10
#define FOF_NOERRORUI 0x400
typedef WORD FILEOP_FLAGS;
typedef struct _SHFILEOPSTRUCTW {
    HWND hwnd; UINT wFunc; LPCWSTR pFrom; LPCWSTR pTo; FILEOP_FLAGS fFlags;
    BOOL fAnyOperationsAborted; LPVOID hNameMappings; LPCWSTR lpszProgressTitle;
} SHFILEOPSTRUCTW, *LPSHFILEOPSTRUCTW;
int SHFileOperationW(LPSHFILEOPSTRUCTW op);
#define CSIDL_LOCAL_APPDATA 0x001c
#define CSIDL_FLAG_CREATE 0x8000
HRESULT SHGetFolderPathW(HWND h, int csidl, HANDLE tok, DWORD flags, LPWSTR out);

/* ---- environment, command line, processes ---------------------------------------- */
DWORD  GetEnvironmentVariableW(LPCWSTR name, LPWSTR out, DWORD n);
DWORD  GetEnvironmentVariableA(LPCSTR name, LPSTR out, DWORD n);
BOOL   SetEnvironmentVariableW(LPCWSTR name, LPCWSTR value);
BOOL   SetEnvironmentVariableA(LPCSTR name, LPCSTR value);
LPWSTR GetCommandLineW(void);
typedef struct _STARTUPINFOW { DWORD cb; LPWSTR lpReserved, lpDesktop, lpTitle; DWORD dwX, dwY, dwXSize, dwYSize,
    dwXCountChars, dwYCountChars, dwFillAttribute, dwFlags; WORD wShowWindow, cbReserved2; BYTE *lpReserved2;
    HANDLE hStdInput, hStdOutput, hStdError; } STARTUPINFOW, *LPSTARTUPINFOW;
typedef struct _PROCESS_INFORMATION { HANDLE hProcess, hThread; DWORD dwProcessId, dwThreadId; }
    PROCESS_INFORMATION, *LPPROCESS_INFORMATION;
BOOL CreateProcessW(LPCWSTR app, LPWSTR cmd, LPSECURITY_ATTRIBUTES pa, LPSECURITY_ATTRIBUTES ta, BOOL inherit,
                    DWORD flags, LPVOID env, LPCWSTR dir, LPSTARTUPINFOW si, LPPROCESS_INFORMATION pi);

/* ---- INI files (settings.ini, mod.ini) -------------------------------------------- */
UINT  GetPrivateProfileIntW(LPCWSTR sec, LPCWSTR key, INT def, LPCWSTR file);
DWORD GetPrivateProfileStringW(LPCWSTR sec, LPCWSTR key, LPCWSTR def, LPWSTR out, DWORD n, LPCWSTR file);
DWORD GetPrivateProfileSectionNamesW(LPWSTR out, DWORD n, LPCWSTR file);
BOOL  WritePrivateProfileStringW(LPCWSTR sec, LPCWSTR key, LPCWSTR val, LPCWSTR file);
UINT  GetPrivateProfileIntA(LPCSTR sec, LPCSTR key, INT def, LPCSTR file);
DWORD GetPrivateProfileStringA(LPCSTR sec, LPCSTR key, LPCSTR def, LPSTR out, DWORD n, LPCSTR file);
BOOL  WritePrivateProfileStringA(LPCSTR sec, LPCSTR key, LPCSTR val, LPCSTR file);

#ifdef __cplusplus
}
#endif
#endif /* HITZ_LINUX_H */
