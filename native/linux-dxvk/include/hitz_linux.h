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
/* __declspec(thread) must stay thread-local (the guest's registers g_eax... are one per thread);
 * dllexport is a visible symbol; anything else used here would fail to compile, on purpose. */
#define __declspec(x) __hl_declspec_##x
#define __hl_declspec_thread __thread
#define __hl_declspec_dllexport __attribute__((visibility("default")))
#define _countof(a) (sizeof(a) / sizeof((a)[0]))
typedef int errno_t;
#include <time.h>
static inline errno_t localtime_s(struct tm *out, const time_t *t) { return localtime_r(t, out) ? 0 : 22; }   /* MSVC argument order */
static inline errno_t gmtime_s(struct tm *out, const time_t *t) { return gmtime_r(t, out) ? 0 : 22; }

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
int      hl_fprintf(FILE *out, const char *fmt, ...);            /* %S / %ls are UTF-16, as on Windows */
int      hl_vfprintf(FILE *out, const char *fmt, va_list ap);
#define fprintf(...)        hl_fprintf(__VA_ARGS__)   /* function-like: "(fprintf)" reaches glibc */
#define vfprintf(o, f, a)   hl_vfprintf(o, f, a)
/* snprintf too: the patches' rebuild stamps hold a path written with %S; glibc's read it as 4-byte
 * characters, failed, and cut every stamp there, so they never changed and nothing was rebuilt when a
 * mod changed (Linux, 2026-12-18: a repainted team kept its old backs, numbers and letters) */
int      hl_snprintf(char *d, size_t n, const char *fmt, ...);
int      hl_vsnprintf(char *d, size_t n, const char *fmt, va_list ap);
#define snprintf(...)       hl_snprintf(__VA_ARGS__)  /* function-like: "(snprintf)" reaches glibc */
#define _snwprintf  hl_snwprintf
#define _wfopen     hl_wfopen
#define _wfopen_s   hl_wfopen_s
#define _TRUNCATE   ((size_t)-1)

/* UTF-16 <-> UTF-8, '\' -> '/' for paths (out is always terminated) */
void hl_path8(char *out, size_t n, const wchar_t *w);
void hl_fix_case_w(wchar_t *w, size_t n);   /* file names without letter case, as on Windows */
void hl_fix_case8(char *p);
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

/* ---- handle-based file calls (the kernel's Win32 file side, kernel_file.c) ---------------- */
#define FILE_BEGIN   0
#define FILE_CURRENT 1
#define FILE_END     2
#ifndef DELETE
#define DELETE                0x00010000u
#endif
#ifndef SYNCHRONIZE
#define SYNCHRONIZE           0x00100000u
#endif
#define FILE_READ_DATA        0x0001u
#define FILE_WRITE_DATA       0x0002u
#define FILE_APPEND_DATA      0x0004u
#define FILE_READ_ATTRIBUTES  0x0080u
#define FILE_WRITE_ATTRIBUTES 0x0100u
#define FILE_FLAG_NO_BUFFERING     0x20000000u
#define FILE_FLAG_BACKUP_SEMANTICS 0x02000000u
#define FILE_NAME_NORMALIZED 0x0u
#define VOLUME_NAME_DOS      0x0u
#define FOF_NO_UI (FOF_SILENT | FOF_NOCONFIRMATION | FOF_NOERRORUI)
typedef struct _OVERLAPPED { ULONG_PTR Internal, InternalHigh; DWORD Offset, OffsetHigh; HANDLE hEvent; } OVERLAPPED, *LPOVERLAPPED;
typedef struct _BY_HANDLE_FILE_INFORMATION {
    DWORD dwFileAttributes; FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime;
    DWORD dwVolumeSerialNumber, nFileSizeHigh, nFileSizeLow, nNumberOfLinks, nFileIndexHigh, nFileIndexLow;
} BY_HANDLE_FILE_INFORMATION, *LPBY_HANDLE_FILE_INFORMATION;
typedef enum { FileBasicInfo = 0, FileRenameInfo = 3, FileDispositionInfo = 4, FileAllocationInfo = 5, FileEndOfFileInfo = 6 } FILE_INFO_BY_HANDLE_CLASS;
typedef struct _FILE_RENAME_INFO { BOOL ReplaceIfExists; HANDLE RootDirectory; DWORD FileNameLength; WCHAR FileName[1]; } FILE_RENAME_INFO;
typedef struct _FILE_DISPOSITION_INFO { BOOL DeleteFile; } FILE_DISPOSITION_INFO;
typedef struct _FILE_ALLOCATION_INFO { LARGE_INTEGER AllocationSize; } FILE_ALLOCATION_INFO;
BOOL  SetFilePointerEx(HANDLE h, LARGE_INTEGER dist, PLARGE_INTEGER newpos, DWORD method);
BOOL  SetEndOfFile(HANDLE h);
BOOL  GetFileInformationByHandle(HANDLE h, LPBY_HANDLE_FILE_INFORMATION fi);
BOOL  SetFileInformationByHandle(HANDLE h, FILE_INFO_BY_HANDLE_CLASS cls, LPVOID info, DWORD size);
DWORD GetFinalPathNameByHandleW(HANDLE h, LPWSTR out, DWORD n, DWORD flags);
BOOL  SetFileTime(HANDLE h, const FILETIME *ct, const FILETIME *at, const FILETIME *wt);
BOOL  GetDiskFreeSpaceExW(LPCWSTR dir, PULARGE_INTEGER freeToCaller, PULARGE_INTEGER total, PULARGE_INTEGER totalFree);
HANDLE OpenProcess(DWORD access, BOOL inherit, DWORD pid);   /* a waitable "is it still running" handle */

/* ---- process start-up (main.c) ------------------------------------------------------------- */
#define _putenv_s(k, v) setenv((k), (v), 1)
typedef intptr_t (*FARPROC)(void);
#define SW_SHOW 5
typedef char *LPCH;
LPCH  GetEnvironmentStringsA(void);              /* "K=V\0K=V\0\0", from environ */
BOOL  FreeEnvironmentStringsA(LPCH block);
BOOL  SetCurrentDirectoryA(LPCSTR dir);
BOOL  MoveFileExA(LPCSTR a, LPCSTR b, DWORD flags);
LPSTR GetCommandLineA(void);
HMODULE GetModuleHandleA(LPCSTR name);           /* NULL: the program; a .dll name: not loaded (NULL) */
#define GetModuleHandle GetModuleHandleA
HMODULE LoadLibraryA(LPCSTR name);               /* dlopen; "x.dll" is looked up as libx.so as well */
FARPROC GetProcAddress(HMODULE m, LPCSTR name);  /* dlsym */
BOOL    FreeLibrary(HMODULE m);
/* paths written with '\' and the Windows null device, for the narrow CRT calls */
FILE *hl_fopen8(const char *path, const char *mode);
FILE *hl_freopen8(const char *path, const char *mode, FILE *f);
#define fopen   hl_fopen8
#define freopen hl_freopen8

/* ---- XInput: no XInput on Linux; SDL3 drives the pads (sdl3_pads.c), these report no device -------- */
#define XUSER_MAX_COUNT 4
#define XINPUT_DEVTYPE_GAMEPAD 0x01
#define XINPUT_DEVSUBTYPE_GAMEPAD 0x01
#ifndef ERROR_DEVICE_NOT_CONNECTED
#define ERROR_DEVICE_NOT_CONNECTED 1167
#endif
typedef struct _XINPUT_VIBRATION { WORD wLeftMotorSpeed, wRightMotorSpeed; } XINPUT_VIBRATION;
typedef struct _XINPUT_CAPABILITIES { BYTE Type, SubType; WORD Flags; XINPUT_GAMEPAD Gamepad; XINPUT_VIBRATION Vibration; } XINPUT_CAPABILITIES;
static inline DWORD XInputSetState(DWORD i, XINPUT_VIBRATION *v) { (void)i; (void)v; return ERROR_DEVICE_NOT_CONNECTED; }
static inline DWORD XInputGetCapabilities(DWORD i, DWORD f, XINPUT_CAPABILITIES *c) { (void)i; (void)f; (void)c; return ERROR_DEVICE_NOT_CONNECTED; }

/* InitOnceBeginInitialize / InitOnceComplete (synchronous use only): one caller at a time runs the
 * initialisation; the others wait until it is complete. */
BOOL InitOnceBeginInitialize(PINIT_ONCE once, DWORD flags, BOOL *pending, PVOID *context);
BOOL InitOnceComplete(PINIT_ONCE once, DWORD flags, PVOID context);
/* host_time.c's high-resolution timer: the compat layer's waitable timer (already fine-grained) */
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
#ifndef TIMER_ALL_ACCESS
#define TIMER_ALL_ACCESS 0x1F0003
#endif
#define CreateWaitableTimerExW(sa, name, flags, access) CreateWaitableTimerW((sa), FALSE, (name))
#include "hitz_linux_win.h"   /* the renderer's window / GDI calls, over SDL3 */
#ifdef __cplusplus
}
#endif
#endif /* HITZ_LINUX_H */
