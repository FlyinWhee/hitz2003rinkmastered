"""Cross-build the Linux (DXVK-native) game from Windows with Zig's clang.

    .venv/Scripts/python native/linux-dxvk/build_linux.py [--only toolkit|game|gen] [--link] [-j N] [-O 0..3]

Builds the toolkit's libraries as static archives (the same split as tools/xboxrecomp's CMake, with
the project's overrides in place, as native/CMakeLists.txt does on Windows), the game's own files and
the generated guest code, then links native/linux-dxvk/build/nhl_hitz_2003 against DXVK-native and
SDL3. The flags are check.py's (HITZ_LINUX, the windows.h stand-in, the shipped player build).

Shared libraries to link against come from LINUX_SDK (default ../linux-sdk): DXVK-native's from its
release (dxvk/usr/lib), the others (SDL3, vkd3d-utils for D3DCompile) as link stubs made from the
symbols the objects use (stubs/), since only their names are needed to link; the real ones load at run
time. Object files are rebuilt when the source, a header it read or any flag changes.
"""
import argparse, concurrent.futures as cf, hashlib, os, re, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
sys.path.insert(0, HERE)
import check   # noqa: E402  (flags and include folders)
SDK = check.SDK
TK = 'tools/xboxrecomp/src'
OV = 'native/overrides'
OUT = os.path.join(HERE, 'build')

def tk(d, *names): return [f'{TK}/{d}/{n}' for n in names]
def ov(*names): return [f'{OV}/{n}' for n in names]

KERNEL = ['kernel_pool.c', 'kernel_rtl.c', 'kernel_memory.c', 'kernel_missing.c', 'kernel_thread.c', 'kernel_sync.c',
          'kernel_guest_cpu.c', 'kernel_xbox.c', 'kernel_ob.c', 'kernel_io.c', 'kernel_crypto.c', 'guest_vmem.c',
          'icall_feedback.c', 'recomp_trace.c', 'nv2a_flip_hold.c']
LIBS = {
    'platform': ['native/linux-dxvk/gen/win32_compat_hitz.c'] + tk('platform', 'recomp_exit_hook.c') + ov('host_time.c'),
    'kernel': tk('kernel', *KERNEL) + ['native/linux-dxvk/gen/kernel_file.c'] +
              ov('kernel_path.c', 'nv2a_pb_exec.c', 'nv2a_pb_scan.c', 'nv2a_vsh_interp.c', 'nv2a_combiner.c',
                 'kernel_bridge.c', 'kernel_hal.c', 'xbox_memory_layout.c', 'kernel_thunks.c'),
    'apu': tk('apu', 'apu_core.c', 'apu_mmio_hook.c', 'apu_wav.c') + ov('apu_vp.c', 'apu_dsp.c'),
    'dsound': tk('audio', 'dsound_device.c', 'wma_decoder.c'),
    'input': ov('xinput_device.c', 'keyboard.c', 'sdl3_pads.c') + tk('input', 'input_map.c'),
    'usb': ov('ohci.c', 'usb_gamepad.c'),
    'nv2a': tk('nv2a', 'nv2a_core.c', 'nv2a_pb_replay.c', 'nv2a_mmio_hook.c'),
    'video': tk('video', 'video_player.c', 'video_pump.c', 'fb_present.c'),
}
GAME = ['native/src/' + f for f in ('main.c', 'recomp_manual.c', 'hitz_nis.c', 'hitz_pads.c', 'hitz_autosave.c',
        'hitz_teams.c', 'backend_d3d11.c', 'hitz_menu.c', 'hitz_fe_patch.c', 'hitz_jersey_patch.c',
        'hitz_speech_patch.c', 'hitz_backs.c', 'hitz_headview.c', 'hitz_glyphs.c', 'hitz_mods.c', 'hitz_movie.c', 'hitz_report.c', 'hitz_clips.c', 'hitz_clips_tour.c',
        'mmio_linux.c', 'linux_gpu_wait.c')] + \
       ['native/linux-dxvk/' + f for f in ('hitz_linux.c', 'hitz_png.c', 'hitz_linux_win.c', 'apu_sdl3.c', 'hitz_linux_stubs.c', 'hitz_linux_d3dc.c')]
EXTRA_INC = ['tools/xboxrecomp/src/apu', 'tools/xboxrecomp/src/usb', 'tools/xboxrecomp/src/input/mapping']

def gen_sources():
    """The generated guest code, with native/CMakeLists.txt's two build-copy edits (NIS, rumble)."""
    gdir = os.path.join(ROOT, 'native/src/recomp/gen')
    os.makedirs(os.path.join(OUT, 'gensrc'), exist_ok=True)
    out = []
    for n in sorted(os.listdir(gdir)):
        if not n.endswith('.c'): continue
        p = os.path.join(gdir, n)
        if n in ('recomp_0029.c', 'recomp_0021.c'):
            s = open(p, encoding='utf-8', newline='').read()
            if n == 'recomp_0029.c':
                a = 'void sub_00147AE0(void)\n{'
                if a not in s.replace('\r\n', '\n'): sys.exit('build_linux: NIS function not found in ' + n)
                s = s.replace('\r\n', '\n').replace(a, 'void hitz_original_00147AE0(void)\n{')
            else:
                a = '    MEM8(edi + esi + 0x2E8) = LO8(eax);'
                s = s.replace('\r\n', '\n')
                if a not in s: sys.exit('build_linux: rumble toggle not found in ' + n)
                s = s.replace(a, a + '''
    /* Use the same controller mapping as the menu's rumble preview. */
    {
        uint32_t selection = MEM32(esi + 0x320);
        uint32_t slot = (int32_t)selection < SMEM32(esi + 0x31C)
            ? MEM32(esi + 0x324) : (uint32_t)SMEM8(esi + 0x120 + edi * 0xB);
        uint32_t pads = MEM32(0x491420);
        if (pads && slot < 4) {
            uint32_t pad = MEM32(pads + slot * 4);
            if (pad) MEM8(pad + 0xDC) = LO8(eax);
        }
    }''', 1)
            q = os.path.join(OUT, 'gensrc', n)
            if not os.path.exists(q) or open(q, encoding='utf-8').read() != s:
                open(q, 'w', encoding='utf-8', newline='\n').write(s)
            out.append(os.path.relpath(q, ROOT).replace('\\', '/'))
        else:
            out.append('native/src/recomp/gen/' + n)
    return out

def flags(opt, gen=False):
    f = ['-target', 'x86_64-linux-gnu.2.35', '-c', '-fshort-wchar', '-w', '-DHITZ_LINUX=1', '-D_GNU_SOURCE',
         '-DHITZ_PLAYER_BUILD=1', '-DNHL_RELEASE=1', '-DWIN32_LEAN_AND_MEAN', '-DNOMINMAX',
         '-fno-strict-aliasing', '-fwrapv', '-ffp-contract=off', '-fno-omit-frame-pointer', '-fPIC',
         '-O%d' % opt, '-ferror-limit=50', '-fno-autolink',   # no MSVC #pragma comment(lib)
         # the compiler turns plain loops into calls to glibc's wcslen / wcscpy / wmemset..., which count
         # 4-byte characters: with -fshort-wchar every such call measured half a string ("Rinkma")
         '-fno-builtin-wcslen', '-fno-builtin-wcsnlen', '-fno-builtin-wcscpy', '-fno-builtin-wcsncpy',
         '-fno-builtin-wcscmp', '-fno-builtin-wcsncmp', '-fno-builtin-wcschr', '-fno-builtin-wcsrchr',
         '-fno-builtin-wmemcpy', '-fno-builtin-wmemmove', '-fno-builtin-wmemset', '-fno-builtin-wmemcmp',
         '-fno-builtin-wmemchr',
         '-include', os.path.join(ROOT, 'native/linux-dxvk/include/hitz_linux.h'),
         '-include', os.path.join(ROOT, 'native/src/player_environment.h')] \
        + (['-DHITZ_TEST_BUILD=1'] if os.environ.get('HITZ_TEST_BUILD') == '1' else [])   # a tester build (gamebuild.py)
    if gen: f += ['-g0']
    f += ['-I' + os.path.join(ROOT, i) for i in check.INC + EXTRA_INC]
    f += ['-isystem', os.path.join(SDK, 'dxvk-hitz/include'), '-isystem', os.path.join(SDK, 'sdl3src/SDL3-3.4.22/include')]
    return f

def obj_path(src):
    return os.path.join(OUT, 'obj', re.sub(r'[\\/:]', '_', src) + '.o')

def deps_of(o):
    """The headers the last compile of this object read (clang's -MD file)."""
    try:
        txt = open(o + '.d', encoding='utf-8', errors='replace').read()
    except OSError:
        return None
    txt = txt.replace('\\\r\n', ' ').replace('\\\n', ' ')
    if ': ' not in txt:
        return []
    # "obj.o: a.c b.h ..."; spaces inside a path are escaped as "\ "
    return [os.path.join(ROOT, t.replace('\\ ', ' '))     # relative ones: to ROOT, the compile's cwd
            for t in re.findall(r'(?:\\ |\S)+', txt.split(': ', 1)[1])]

def key_of(src, fl, deps):
    h = hashlib.sha1((' '.join(fl)).encode())
    h.update(open(os.path.join(ROOT, src), 'rb').read())
    for d in deps:
        try:
            h.update(open(d, 'rb').read())
        except OSError:
            h.update(b'missing:' + d.encode())
    return h.hexdigest()

def compile_one(src, fl):
    o = obj_path(src)
    path = os.path.join(ROOT, src)
    stamp = o + '.hash'
    deps = deps_of(o)
    if deps is not None and os.path.exists(o) and os.path.exists(stamp) \
            and open(stamp).read() == key_of(src, fl, deps):
        return src, 0, []
    cmd = check.ZIG + ['cc'] + fl + ['-MD', '-MF', o + '.d', path, '-o', o]
    p = subprocess.run(cmd, capture_output=True, text=True, errors='replace', cwd=ROOT)
    errs = [l.replace(ROOT, '').lstrip('\\/') for l in p.stderr.splitlines()
            if (': error:' in l or 'fatal error:' in l or 'error:' in l[:12]) and 'failed to rename' not in l]
    if p.returncode == 0 and os.path.exists(o):
        open(stamp, 'w').write(key_of(src, fl, deps_of(o) or []))
        return src, 0, []
    return src, max(1, len(errs)), errs or p.stderr.splitlines()[-5:]

def run(jobs, items):
    bad = 0
    with cf.ThreadPoolExecutor(jobs) as ex:
        for src, n, errs in ex.map(lambda t: compile_one(*t), items):
            if n:
                bad += 1
                print('%4d  %s' % (n, src))
                for e in errs[:12]: print('        ' + e)
    return bad

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--only', choices=['toolkit', 'game', 'gen'])
    ap.add_argument('--link', action='store_true')
    ap.add_argument('-j', type=int, default=max(2, (os.cpu_count() or 4) - 2))
    ap.add_argument('-O', type=int, default=2)
    a = ap.parse_args()
    os.makedirs(os.path.join(OUT, 'obj'), exist_ok=True)
    subprocess.run([sys.executable, os.path.join(HERE, 'gen_overrides.py')], check=True, capture_output=True)
    items = []
    if a.only in (None, 'toolkit'):
        items += [(s, flags(a.O)) for lib in LIBS.values() for s in lib]
    if a.only in (None, 'game'):
        items += [(s, flags(a.O)) for s in GAME]
    if a.only in (None, 'gen'):
        items += [(s, flags(a.O, gen=True)) for s in gen_sources()]
    bad = run(a.j, items)
    print('compiled: %d files, %d failed' % (len(items), bad))
    if bad: sys.exit(1)
    if a.link: sys.exit(link())

def link():
    import link_linux
    return link_linux.link(OUT, LIBS, GAME, gen_sources(), obj_path)

if __name__ == '__main__':
    main()
