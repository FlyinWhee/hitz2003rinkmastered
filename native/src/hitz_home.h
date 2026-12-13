/* hitz_home.h: where the game keeps its own files (settings.ini, mods\, saves, patches\, logs).
 *
 * Every place that used to read %LOCALAPPDATA% and append "\NHLHitz2003" asks hitz_base_a / _w for
 * the folder above NHLHitz2003 instead; the return value works like GetEnvironmentVariable's (the
 * length written, 0 when there is none). The base is, first match wins:
 *   1. NHLHITZ_BASE (environment): a folder, used as is.
 *   2. data-dir.txt beside the exe: its first line, a folder, relative to the exe's folder when it
 *      is not absolute. The Rinkmastered tool's portable install writes ".." there, so the data sits
 *      in <install>\NHLHitz2003\ beside <install>\game\.
 *   3. %LOCALAPPDATA% (the default; an installed copy without the tool behaves as before).
 * Header only, so each user (renderer, kernel overrides, main) gets it without a link change. */
#ifndef HITZ_HOME_H
#define HITZ_HOME_H

#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#ifdef HITZ_LINUX
#include <limits.h>
#include <stdlib.h>
#include <unistd.h>
#endif

static DWORD hitz_base_w(WCHAR *out, DWORD n)
{
    WCHAR buf[MAX_PATH], exe[MAX_PATH], *slash;
    DWORD len = GetEnvironmentVariableW(L"NHLHITZ_BASE", buf, MAX_PATH);
    if (!len || len >= MAX_PATH) {
        len = 0;
#ifdef HITZ_LINUX
        {   /* Linux: the same rule with POSIX paths. The Windows branch below built its path with
             * wide-string calls that came out as "<exe dir>/data-dir.txt/NHLHitz2003" here. */
            char exe8[PATH_MAX], line[PATH_MAX], joined8[PATH_MAX], res[PATH_MAX], *sl, *c;
            ssize_t k = readlink("/proc/self/exe", exe8, sizeof exe8 - 1);
            (void)slash;
            if (k > 0) {
                exe8[k] = 0;
                if ((sl = strrchr(exe8, '/')) != NULL) {
                    FILE *f;
                    *sl = 0;
                    snprintf(joined8, sizeof joined8, "%s/data-dir.txt", exe8);
                    f = fopen(joined8, "rb");
                    if (f) {
                        if (fgets(line, sizeof line, f)) {
                            size_t m = strlen(line);
                            while (m && (line[m - 1] == '\n' || line[m - 1] == '\r' || line[m - 1] == ' ')) line[--m] = 0;
                            if (line[0]) {
                                if (line[0] == '/') snprintf(joined8, sizeof joined8, "%s", line);
                                else snprintf(joined8, sizeof joined8, "%s/%s", exe8, line);
                                if (!realpath(joined8, res)) snprintf(res, sizeof res, "%s", joined8);
                                for (c = res; *c; c++) if (*c == '/') *c = '\\';   /* the game's own separators */
                                len = (DWORD)MultiByteToWideChar(CP_UTF8, 0, res, -1, buf, MAX_PATH);
                                if (len) len--;
                            }
                        }
                        fclose(f);
                    }
                }
            }
        }
#else
        if (GetModuleFileNameW(NULL, exe, MAX_PATH) && (slash = wcsrchr(exe, L'\\')) != NULL) {
            WCHAR txt[MAX_PATH];
            FILE *f;
            *slash = 0;
            swprintf_s(txt, MAX_PATH, L"%s\\data-dir.txt", exe);
            if (_wfopen_s(&f, txt, L"rb") == 0 && f) {
                char line[MAX_PATH * 2] = {0};
                WCHAR rel[MAX_PATH];
                size_t k;
                if (fgets(line, sizeof line, f)) {
                    for (k = strlen(line); k && (line[k - 1] == '\n' || line[k - 1] == '\r' || line[k - 1] == ' '); k--) line[k - 1] = 0;
                    if (line[0] && MultiByteToWideChar(CP_UTF8, 0, line, -1, rel, MAX_PATH)) {
                        WCHAR joined[MAX_PATH];
                        int absolute = (rel[0] && rel[1] == L':') || (rel[0] == L'\\' && rel[1] == L'\\');
#ifdef HITZ_LINUX
                        if (rel[0] == L'/') absolute = 1;   /* a Linux absolute path */
#endif
                        if (absolute) wcscpy_s(joined, MAX_PATH, rel);
                        else swprintf_s(joined, MAX_PATH, L"%s\\%s", exe, rel);
                        len = GetFullPathNameW(joined, MAX_PATH, buf, NULL);
                        if (len >= MAX_PATH) len = 0;
                    }
                }
                fclose(f);
            }
        }
#endif
        if (!len) len = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
        if (!len || len >= MAX_PATH) return 0;
    }
    while (len > 3 && (buf[len - 1] == L'\\' || buf[len - 1] == L'/')) buf[--len] = 0;
    if (len >= n) return 0;
    memcpy(out, buf, (len + 1) * sizeof(WCHAR));
    return len;
}

static DWORD hitz_base_a(char *out, DWORD n)
{
    WCHAR w[MAX_PATH];
    int k;
    if (!hitz_base_w(w, MAX_PATH)) return 0;
    k = WideCharToMultiByte(CP_ACP, 0, w, -1, out, (int)n, NULL, NULL);
    return k > 0 ? (DWORD)(k - 1) : 0;
}

#endif
