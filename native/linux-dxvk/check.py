"""Compile-check our Windows-side files for Linux (DXVK-native) without a Linux machine.

    .venv/Scripts/python native/linux-dxvk/check.py [file ...] [-v]

Uses Zig's clang (pip install ziglang) targeting x86_64-linux-gnu with -fsyntax-only, the
windows.h stand-in in include/, the toolkit's POSIX layer, and DXVK-native's headers from
LINUX_SDK (default: ../linux-sdk beside the repo). Prints the error count per file.
"""
import os, re, subprocess, sys
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
SDK = os.environ.get('LINUX_SDK') or os.path.join(ROOT, '..', 'linux-sdk')
FILES = ['native/src/' + f for f in ('hitz_autosave.c', 'hitz_teams.c', 'hitz_pads.c', 'hitz_mods.c', 'hitz_fe_patch.c',
         'hitz_menu.c', 'hitz_backs.c', 'hitz_jersey_patch.c', 'hitz_speech_patch.c', 'hitz_glyphs.c', 'recomp_manual.c',
         'main.c', 'backend_d3d11.c')] + ['native/overrides/kernel_path.c', 'native/overrides/keyboard.c',
         'native/overrides/sdl3_pads.c', 'native/overrides/xinput_device.c', 'native/linux-dxvk/hitz_linux.c']
INC = ['native/linux-dxvk/include', 'tools/xboxrecomp/src/platform', 'tools/xboxrecomp/include', 'tools/xboxrecomp/src',
       'tools/xboxrecomp/src/kernel', 'tools/xboxrecomp/src/input', 'tools/xboxrecomp/src/d3d', 'native/src', 'native/overrides',
       'native/src/recomp', 'tools/xboxrecomp/src/audio', 'tools/xboxrecomp/src/apu']
def check(f, verbose):
    cmd = [sys.executable, '-m', 'ziglang', 'cc', '-target', 'x86_64-linux-gnu.2.35', '-fsyntax-only', '-fshort-wchar',
           '-ferror-limit=0', '-w', '-DHITZ_LINUX=1', '-D_GNU_SOURCE',
           '-include', os.path.join(ROOT, 'native/linux-dxvk/include/hitz_linux.h')]
    cmd += ['-I' + os.path.join(ROOT, i) for i in INC]
    cmd += ['-isystem', os.path.join(SDK, 'dxvk-hitz/include')]
    cmd += [os.path.join(ROOT, f)]
    p = subprocess.run(cmd, capture_output=True, text=True, errors='replace')
    errs = [l for l in p.stderr.splitlines() if (': error:' in l or 'fatal error:' in l) and 'failed to rename' not in l]
    if verbose:
        for l in errs: print('  ' + l.replace(ROOT, '').lstrip('\\/'))
    return len(errs), errs
if __name__ == '__main__':
    args = [a for a in sys.argv[1:] if not a.startswith('-')]
    verbose = '-v' in sys.argv
    total = 0
    for f in args or FILES:
        n, errs = check(f, verbose)
        total += n
        print('%4d  %s' % (n, f))
    print('total', total)
    sys.exit(1 if total else 0)
