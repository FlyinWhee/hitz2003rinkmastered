"""Link step of build_linux.py: toolkit archives + the game's objects -> build/nhl_hitz_2003 (x86_64 Linux).

DXVK-native's own .so files (LINUX_SDK/dxvk/usr/lib) are linked as they are. SDL3 and vkd3d-utils (the
HLSL compiler behind D3DCompile) are linked through stubs: a tiny .so with each library's real soname that
exports the symbols our objects take from it. The stubs are never shipped; at run time the dynamic loader
finds the real libraries by that soname (from the AppImage or the system).
"""
import os, re, subprocess, sys
import check   # noqa: E402  (ZIG)
HERE = os.path.dirname(os.path.abspath(__file__))
TARGET = 'x86_64-linux-gnu.2.35'

def zig(*args):
    return subprocess.run(check.ZIG + list(args), capture_output=True, text=True, errors='replace')

STUBS = {   # soname -> symbol prefixes it provides
    'libSDL3.so.0': ('SDL_',),
    'libvkd3d-utils.so.1': ('D3DCompile', 'D3DCreateBlob', 'D3DReflect', 'D3DDisassemble', 'D3DPreprocess',
                            'D3DGetBlobPart', 'D3DStripShader'),
}

def make_stubs(out, undefined):
    os.makedirs(os.path.join(out, 'stubs'), exist_ok=True)
    made = []
    for soname, prefixes in STUBS.items():
        syms = sorted(s for s in undefined if s.startswith(prefixes))
        if not syms: continue
        c = os.path.join(out, 'stubs', soname + '.c')
        open(c, 'w').write('/* link stub: never shipped */\n' + ''.join('void %s(void) {}\n' % s for s in syms))
        so = os.path.join(out, 'stubs', soname)
        r = zig('cc', '-target', TARGET, '-shared', '-fPIC', '-o', so, c, '-Wl,-soname,' + soname)
        if r.returncode: sys.exit('stub %s failed:\n%s' % (soname, r.stderr))
        made.append(so)
        print('stub %s: %d symbols' % (soname, len(syms)))
    return made

def link(out, libs, game, gen, obj_path):
    sdk = os.environ.get('LINUX_SDK') or os.path.join(HERE, '..', '..', '..', 'linux-sdk')
    dx = os.path.join(sdk, 'dxvk', 'usr', 'lib')
    archives = []
    for name, srcs in libs.items():
        a = os.path.join(out, 'lib%s.a' % name)
        if os.path.exists(a): os.remove(a)
        r = zig('ar', 'rcs', a, *[obj_path(s) for s in srcs])
        if r.returncode: sys.exit('ar %s failed:\n%s' % (name, r.stderr))
        archives.append(a)
    objs = [obj_path(s) for s in game + gen]
    exe = os.path.join(out, 'nhl_hitz_2003')
    base = ['cc', '-target', TARGET, '-o', exe] + objs + ['-Wl,--start-group'] + archives + ['-Wl,--end-group',
            os.path.join(dx, 'libdxvk_d3d11.so.0'), os.path.join(dx, 'libdxvk_dxgi.so.0'),
            '-lpthread', '-ldl', '-lm', '-rdynamic', '-Wl,-rpath,$ORIGIN/lib']
    # first pass: what is still undefined (SDL3, vkd3d-utils) -> stubs, then the real link
    und = set()
    r2 = zig(*base)
    for l in r2.stderr.splitlines():
        m = re.search(r"undefined symbol: ([A-Za-z_][A-Za-z0-9_]*)", l)
        if m: und.add(m.group(1))
    if r2.returncode == 0:
        print('linked: %s (%d KB)' % (exe, os.path.getsize(exe) // 1024))
        return 0
    stubs = make_stubs(out, und)
    r3 = zig(*(base + stubs))
    if r3.returncode == 0:
        print('linked: %s (%d KB)' % (exe, os.path.getsize(exe) // 1024))
        return 0
    left = sorted({re.search(r"undefined symbol: (\S+)", l).group(1) for l in r3.stderr.splitlines() if 'undefined symbol:' in l})
    other = [l for l in r3.stderr.splitlines() if 'undefined symbol' not in l and l.strip() and 'referenced by' not in l and '>>>' not in l]
    print('link failed: %d undefined symbols' % len(left))
    for s in left: print('   ' + s)
    for l in other[:40]: print(' ! ' + l)
    return 1
