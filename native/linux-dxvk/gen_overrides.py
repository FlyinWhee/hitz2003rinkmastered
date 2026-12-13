"""Write the Linux build's copies of three toolkit files, patched, to native/linux-dxvk/gen/ (git-ignored).

    python native/linux-dxvk/gen_overrides.py

The toolkit (tools/xboxrecomp, a submodule) is never edited. Under HITZ_LINUX:
- kernel.h:        host paths stay UTF-16 (xbox_host_char = WCHAR), as on Windows;
- kernel_file.c:   the Win32 file side is used (over hitz_linux.c), not the POSIX one;
- win32_compat.c:  ReadFile / WriteFile honour an OVERLAPPED offset (pread / pwrite).
The build puts gen/ ahead of the toolkit's folders and compiles these two .c files in place of the
toolkit's. Each replacement must match once: if the toolkit changes, this fails loudly.
"""
import os, sys
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
TK = os.path.join(ROOT, 'tools', 'xboxrecomp', 'src')
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'gen')
OVL = '((DWORD *)((char *)overlapped + 2 * sizeof(ULONG_PTR)))'
PATCHES = {
    'kernel/kernel.h': [
        ('#if defined(_WIN32)\ntypedef WCHAR xbox_host_char;',
         '#if defined(_WIN32) || defined(HITZ_LINUX)   /* HITZ_LINUX: UTF-16 host paths, as on Windows */\ntypedef WCHAR xbox_host_char;'),
    ],
    'kernel/kernel_file.c': [
        ('#if !defined(_WIN32)\n#include <fcntl.h>', '#if !defined(_WIN32) && !defined(HITZ_LINUX)\n#include <fcntl.h>'),
        ('\n#if defined(_WIN32)\n', '\n#if defined(_WIN32) || defined(HITZ_LINUX)   /* HITZ_LINUX: the Win32 side, over hitz_linux.c */\n'),
    ],
    'platform/win32_compat.c': [
        ('    (void)overlapped;\n    int fd = w32_handle_fd(h);\n    if (fd < 0) { if (nread) *nread = 0; SetLastError(ERROR_INVALID_HANDLE); return FALSE; }\n    ssize_t n = read(fd, buf, len);',
         '    int fd = w32_handle_fd(h);\n    if (fd < 0) { if (nread) *nread = 0; SetLastError(ERROR_INVALID_HANDLE); return FALSE; }\n'
         '    /* an OVERLAPPED gives the offset: Internal, InternalHigh, then Offset / OffsetHigh */\n'
         '    ssize_t n = overlapped ? pread(fd, buf, len, (off_t)(((uint64_t)' + OVL + '[1] << 32) | ' + OVL + '[0]))\n'
         '                           : read(fd, buf, len);'),
        ('    (void)overlapped;\n    int fd = w32_handle_fd(h);\n    if (fd < 0) { if (nwritten) *nwritten = 0; SetLastError(ERROR_INVALID_HANDLE); return FALSE; }\n    ssize_t n = write(fd, buf, len);',
         '    int fd = w32_handle_fd(h);\n    if (fd < 0) { if (nwritten) *nwritten = 0; SetLastError(ERROR_INVALID_HANDLE); return FALSE; }\n'
         '    ssize_t n = overlapped ? pwrite(fd, buf, len, (off_t)(((uint64_t)' + OVL + '[1] << 32) | ' + OVL + '[0]))\n'
         '                           : write(fd, buf, len);'),
        # the window title and the message pump are hitz_linux_win.c's (SDL3)
        ('BOOL  SetWindowTextA(HWND h, LPCSTR t)    { (void)h; (void)t; return TRUE; }\n', ''),
        ('BOOL    PeekMessageA(LPMSG m, HWND w, UINT a, UINT b, UINT f)\n{ (void)m; (void)w; (void)a; (void)b; (void)f; return FALSE; }\n'
         'BOOL    TranslateMessage(const MSG *m) { (void)m; return TRUE; }\nLRESULT DispatchMessageA(const MSG *m) { (void)m; return 0; }\n', ''),
    ],
}

def main():
    os.makedirs(OUT, exist_ok=True)
    for rel, reps in PATCHES.items():
        src = open(os.path.join(TK, rel), encoding='utf-8', newline='').read()
        crlf = '\r\n' in src
        text = src.replace('\r\n', '\n')
        for old, new in reps:
            n = text.count(old)
            if n != 1:
                sys.exit('gen_overrides: %s: expected one match, found %d for %r' % (rel, n, old[:60]))
            text = text.replace(old, new)
        if rel == 'platform/win32_compat.c':
            # a failed open hands back INVALID_HANDLE_VALUE (-1); Windows answers calls on it with an
            # error, the file lookups here read through it (the crash on z:\textures.xbt's first run)
            for fn in ('int w32_handle_fd(HANDLE h)', 'const char *w32_handle_path(HANDLE h)',
                       'void w32_handle_set_path(HANDLE h, const char *host_path)'):
                head = fn + '\n{\n    w32_object *o = (w32_object *)h;\n'
                if text.count(head) != 1: sys.exit('gen_overrides: win32_compat.c: %s not found' % fn)
                text = text.replace(head, fn + '\n{\n    w32_object *o = (h == INVALID_HANDLE_VALUE) ? NULL : (w32_object *)h;\n')
            # Windows file names ignore letter case; the disc copy keeps the disc's (FE\\PACKAGES.CMN...)
            old = '    xbox_path_normalize(norm);\n    int fd = open('
            if text.count(old) != 1: sys.exit('gen_overrides: win32_compat.c: CreateFileA open not found')
            text = text.replace(old, '    xbox_path_normalize(norm);\n    hl_fix_case8(norm);\n    int fd = open(')
        if rel == 'kernel/kernel_file.c':
            # the project's memory-only raw disk devices (\\Device\\Harddisk0\\PartitionN), as
            # native/overrides/kernel_file.c adds them on Windows: without them the game finds no hard
            # disk at boot and returns to the dashboard (HalReturnToFirmware)
            text = ('#include "kernel.h"\n'
                    '#ifndef FILE_TYPE_UNKNOWN\n#define FILE_TYPE_UNKNOWN 0\n#define FILE_TYPE_DISK 1\n#endif\n'
                    '#ifndef ERROR_DISK_FULL\n#define ERROR_DISK_FULL 112u\n#endif\n'
                    'DWORD GetFileType(HANDLE h);   /* gen/win32_compat_hitz.c */\n'
                    '#include "../../overrides/hitz_virtual_disk.h"\n') + text
        # the copy lives elsewhere: its own "x.h" includes must still find the toolkit's folder
        text = '/* GENERATED by native/linux-dxvk/gen_overrides.py from tools/xboxrecomp/src/%s: do not edit */\n' % rel + text
        open(os.path.join(OUT, os.path.basename(rel)), 'w', encoding='utf-8', newline='\r\n' if crlf else '\n').write(text)
        print('wrote gen/%s' % os.path.basename(rel))
    # the project's mapping adapter (native/overrides/win32_compat.c), around the patched copy
    ad = open(os.path.join(ROOT, 'native', 'overrides', 'win32_compat.c'), encoding='utf-8').read()
    inc = '#include "../../tools/xboxrecomp/src/platform/win32_compat.c"'
    if ad.count(inc) != 1: sys.exit('gen_overrides: native/overrides/win32_compat.c: toolkit include not found')
    ad = ad.replace(inc, '#include "win32_compat.c"   /* gen/: the patched copy */')
    ad = ad.replace('#include "linux_guest_mapping.h"', '#include "../../overrides/linux_guest_mapping.h"')
    ad += ('\n/* GetFileType for hitz_virtual_disk.h: a file is a disk file; a mapping (the raw disk\'s open\n'
           ' * description) or anything else is "unknown", as on Windows */\n'
           'DWORD GetFileType(HANDLE h)\n{\n'
           '    w32_object *o = (w32_object *)h;\n'
           '    if (!h || h == INVALID_HANDLE_VALUE) return 0;\n'
           '    return o->kind == K_FILE ? 1 : 0;\n}\n')
    open(os.path.join(OUT, 'win32_compat_hitz.c'), 'w', encoding='utf-8', newline='\n').write(
        '/* GENERATED by native/linux-dxvk/gen_overrides.py from native/overrides/win32_compat.c: do not edit */\n' + ad)
    print('wrote gen/win32_compat_hitz.c')

if __name__ == '__main__':
    main()
