"""Build the game on this PC from the player's own disc: the public model (the app carries no game code).

    <install>/build/
        src/        a copy of the project's source (native/, tools/xboxrecomp, the pipeline scripts), where
                    everything runs with its usual paths: the recompiler writes the generated C into
                    src/native/src/recomp/gen and its analysis into src/analysis
        win/        Windows: the CMake + Ninja build (Zig's clang for x86_64-windows-gnu)
        state.json  what the last build was made from (the disc's program, the source), so Repair and an
                    unchanged Update skip the recompile

The packaged app removes this folder and the build tools once the game is in place (clean(), about 1 GB); a failed
build keeps them, so trying again is quicker. A later Repair or update downloads the tools and builds afresh.

The steps: copy the source, recompile the disc's default.xbe (scripts/prepare.py: parse, disasm,
identify, abi, recompile; about 9 minutes), compile it with Zig (a minute or two), and put the program
in <install>/game/. A fresh recompile reproduces the generated C the project tests, byte for byte.

The tools are a pinned download the app fetches on the first build (toolchain.py, toolchain.json: a
Python with capstone, Zig, and CMake + Ninja on Windows or DXVK / SDL3 headers and libraries on Linux).
Run from the source checkout, the developer's own are used (.venv's ziglang, Visual Studio's CMake and
Ninja, ../linux-sdk) unless HITZ_TOOLCHAIN=download.
"""
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

from . import paths

# what the build needs from the project, relative to its root
SOURCE_DIRS = ['native', 'tools/xboxrecomp']
SOURCE_FILES = ['scripts/prepare.py', 'scripts/tool_runner.py', 'scripts/xbe_patches.py', 'scripts/gen_patches.py',
                'analysis/seeds_manual.json']
SKIP_DIRS = {'.git', '__pycache__', 'build', 'build-release', 'build-debug', 'dist', 'game', 'gen', 'texture_pack',
             'docs'}
GEN_PARENT = ('native', 'src', 'recomp')    # its gen/ is the recompiler's output, never copied in
LINUX_GEN = ('native', 'linux-dxvk')        # its gen/ is gen_overrides.py's output, made again


def source_root():
    root = paths.repo_root()
    return root if root else paths.bundle_dir() / 'source'


TEST_MARK = 'TEST_BUILD'          # in the app's source snapshot of an RC / preview app (tool/build.py, no version)


def test_build():
    """the game is built as a tester build (F12 bug reports on by default, backend_d3d11.c dev_keys): an app made
    without a version (RC, preview) carries TEST_MARK in its snapshot; run from the repository, always"""
    return paths.repo_root() is not None or (source_root() / TEST_MARK).is_file()


def _vs_cmake():
    """Visual Studio's CMake and Ninja (a developer's machine, run from source)"""
    for base in (os.environ.get('ProgramFiles(x86)', r'C:\Program Files (x86)'), os.environ.get('ProgramFiles', r'C:\Program Files')):
        for ed in ('BuildTools', 'Community', 'Professional', 'Enterprise'):
            for year in ('2022', '2019'):
                d = Path(base) / 'Microsoft Visual Studio' / year / ed / 'Common7/IDE/CommonExtensions/Microsoft/CMake'
                if (d / 'CMake/bin/cmake.exe').is_file():
                    return d / 'CMake/bin/cmake.exe', d / 'Ninja/ninja.exe'
    return None, None


def toolchain(job=None):
    """{zig, cmake, ninja, linux_sdk, python}: the pinned download (toolchain.py) in the packaged app, or with
    HITZ_TOOLCHAIN=download / HITZ_TOOLCHAIN_DIR / HITZ_TOOLCHAIN_ARCHIVE; else the developer's own tools"""
    if paths.frozen() or any(os.environ.get(k) for k in ('HITZ_TOOLCHAIN', 'HITZ_TOOLCHAIN_DIR', 'HITZ_TOOLCHAIN_ARCHIVE')):
        from . import toolchain as tcmod
        tc = tcmod.layout(tcmod.ensure(job or _NoJob()))
    else:
        tc = {}
        exe = '.exe' if paths.WINDOWS else ''
        try:
            import ziglang      # noqa: F401  (pip install ziglang)
            tc['zig'] = Path(ziglang.__file__).parent / ('zig' + exe)
        except ImportError:
            tc['zig'] = None
        if paths.WINDOWS:
            tc['cmake'], tc['ninja'] = _vs_cmake()
        else:
            root = paths.repo_root()
            tc['linux_sdk'] = root.parent / 'linux-sdk' if root else None
        tc['python'] = [sys.executable]
    missing = [k for k, v in tc.items() if k != 'python' and not (v and Path(v).exists())]
    if missing:
        raise RuntimeError('The build tools are missing: ' + ', '.join(missing))
    return tc


class _NoJob:
    stage, done, total, cancel = '', 0, 0, False


def _copy_source(src_root, dest, job):
    """the project's source into dest, changed files only (the generated C and the analysis stay)"""
    job.stage = 'Preparing the source'
    n = 0
    for d in SOURCE_DIRS:
        for top, dirs, files in os.walk(src_root / d):
            rel = Path(top).relative_to(src_root)
            dirs[:] = [x for x in dirs if x not in SKIP_DIRS]   # tests/ too: the CMake files name them
            for f in files:
                s, t = Path(top) / f, dest / rel / f
                st = s.stat()
                if t.is_file() and t.stat().st_size == st.st_size and int(t.stat().st_mtime) == int(st.st_mtime):
                    continue
                t.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(s, t)
                n += 1
    for f in SOURCE_FILES:
        t = dest / f
        t.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src_root / f, t)
    (dest / 'game_files').mkdir(exist_ok=True)       # prepare.py writes the parse there
    return n


def _sha256(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            h.update(block)
    return h.hexdigest()


def _source_id(src):
    """a fingerprint of what decides the generated C: the pipeline scripts, the seeds and the recompiler"""
    h = hashlib.sha256()
    for f in sorted(SOURCE_FILES) + ['native/src/recomp_manual.c']:
        h.update(f.encode()); h.update((src / f).read_bytes())
    for top, dirs, files in sorted(os.walk(src / 'tools/xboxrecomp/tools')):
        dirs.sort()
        for f in sorted(files):
            if f.endswith('.py'):
                p = Path(top) / f
                h.update(str(p.relative_to(src)).encode()); h.update(p.read_bytes())
    return h.hexdigest()


SOURCE_ID_FILE = 'GAME_SOURCE'     # in the app's source snapshot: game_source_id(), written by tool/build.py
_source_ids = {}


def game_source_id(root=None):
    """a fingerprint of everything the game program is built from (what _copy_source copies): an app update whose
    fingerprint differs from the install's (its record's game_source) needs the game built again. The app's
    snapshot carries it ready-made (a few seconds of hashing otherwise)"""
    root = Path(root) if root else source_root()
    f = root / SOURCE_ID_FILE
    if f.is_file():
        return f.read_text().strip()
    if root in _source_ids:
        return _source_ids[root]
    h = hashlib.sha256()
    for d in SOURCE_DIRS:
        for top, dirs, files in os.walk(root / d):
            dirs[:] = sorted(x for x in dirs if x not in SKIP_DIRS | {'conformance'})
            for name in sorted(files):
                p = Path(top) / name
                h.update(str(p.relative_to(root)).replace(os.sep, '/').encode()); h.update(p.read_bytes())
    for name in sorted(SOURCE_FILES):
        h.update(name.encode()); h.update((root / name).read_bytes())
    _source_ids[root] = h.hexdigest()
    return _source_ids[root]


def _run(cmd, job, cwd, env=None, log=None, progress=None):
    """run a step, its output to log; progress(line) may update job; a failure raises with the last lines"""
    tail = []
    with open(log, 'a', encoding='utf-8', errors='replace') as lf:
        lf.write('\n$ %s\n' % ' '.join(str(c) for c in cmd))
        p = subprocess.Popen([str(c) for c in cmd], cwd=str(cwd), env=env, stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, text=True, errors='replace',
                             creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
        for line in p.stdout:
            lf.write(line)
            tail = (tail + [line.rstrip()])[-25:]
            if progress:
                progress(line)
            if job.cancel:
                p.kill()
                raise RuntimeError('Cancelled.')
        p.wait()
    if p.returncode:
        raise RuntimeError('The build failed (%s). Its log: %s\n%s' % (Path(str(cmd[0])).name, log, '\n'.join(tail[-12:])))


def _recompile(src, xbe, tc, job, log):
    stages = ['parse', 'disasm', 'identify', 'abi', 'recompile']

    def seen(line):
        m = re.match(r'(\w+): ', line)
        if m and m.group(1) in stages:
            job.done, job.total = stages.index(m.group(1)), len(stages)
            job.stage = 'Recompiling the game from your disc (%d of %d: %s)' % (job.done + 1, len(stages), m.group(1))
    env = dict(paths.child_env(), PYTHONUNBUFFERED='1', PYTHONIOENCODING='utf-8')
    # the disc's program beside its parse, where the disassembler looks for it (<stem>_analysis.json)
    shutil.copy2(xbe, src / 'game_files' / 'default.xbe')
    _run(tc['python'] + ['-u', src / 'scripts' / 'prepare.py'], job, src, env, log, seen)


def _zig_wrappers(d, zig):
    """cc / ar / ranlib / rc commands for CMake (one program each), on Zig"""
    d.mkdir(parents=True, exist_ok=True)
    z = str(zig)
    for name, sub in (('zcc', 'cc -target x86_64-windows-gnu'), ('zar', 'ar'), ('zranlib', 'ranlib'), ('zrc', 'rc')):
        (d / (name + '.cmd')).write_text('@"%s" %s %%*\r\n' % (z, sub), encoding='utf-8')
    return {k: (d / (k + '.cmd')).as_posix() for k in ('zcc', 'zar', 'zranlib', 'zrc')}


def _compile_windows(install, src, tc, job, log):
    bdir = install / 'build' / 'win'
    w = _zig_wrappers(install / 'build' / 'zig', tc['zig'])
    env = paths.child_env()
    env['PATH'] = str(Path(tc['ninja']).parent) + os.pathsep + env.get('PATH', '')
    job.stage, job.done, job.total = 'Compiling the game: configuring', 0, 0
    _run([tc['cmake'], '-S', (src / 'native').as_posix(), '-B', bdir.as_posix(), '-G', 'Ninja',
          '-DCMAKE_MAKE_PROGRAM=' + Path(tc['ninja']).as_posix(),
          '-DCMAKE_C_COMPILER=' + w['zcc'], '-DCMAKE_AR=' + w['zar'], '-DCMAKE_RANLIB=' + w['zranlib'],
          '-DCMAKE_RC_COMPILER=' + w['zrc'], '-DCMAKE_BUILD_TYPE=Release', '-DNHL_RELEASE=ON',
          '-DHITZ_TEST_BUILD=' + ('ON' if test_build() else 'OFF')], job, install, env, log)

    def seen(line):
        m = re.match(r'\[(\d+)/(\d+)\]', line)
        if m:
            job.done, job.total = int(m.group(1)), int(m.group(2))
            job.stage = 'Compiling the game (%d of %d)' % (job.done, job.total)
    _run([tc['cmake'], '--build', bdir.as_posix(), '--target', 'nhl_hitz_2003_recomp', '--', '-j', str(max(2, (os.cpu_count() or 4) - 1))],
         job, install, env, log, seen)
    return [bdir / 'nhl_hitz_2003.exe', bdir / 'SDL3.dll']


def _compile_linux(install, src, tc, job, log):
    env = dict(paths.child_env(), HITZ_ZIG=str(tc['zig']), LINUX_SDK=str(tc['linux_sdk']),
               HITZ_TEST_BUILD='1' if test_build() else '0')
    job.stage, job.done, job.total = 'Compiling the game', 0, 0
    _run(tc['python'] + ['-u', src / 'native/linux-dxvk/build_linux.py', '-O2', '--link',
                         '-j', str(max(2, (os.cpu_count() or 4) - 1))], job, src, env, log)
    libs = Path(tc['linux_sdk']) / 'dxvk' / 'usr' / 'lib'
    outs = [src / 'native/linux-dxvk/build/nhl_hitz_2003', libs / 'libdxvk_d3d11.so.0', libs / 'libdxvk_dxgi.so.0']
    sdl = paths.bundle_dir() / 'payload' / 'libSDL3.so.0'     # built for the player's system with the app
    if sdl.is_file():
        outs.append(sdl)
    return outs


def build(install, job, force=False):
    """recompile and compile the game from the imported disc; the program lands in <install>/game/"""
    install = Path(install)
    xbe = paths.game_files(install) / 'default.xbe'
    if not xbe.is_file():
        raise RuntimeError('Import your disc first: its default.xbe is missing.')
    tc = toolchain(job)
    work = install / 'build'
    src = work / 'src'
    work.mkdir(parents=True, exist_ok=True)
    log = work / 'build.log'
    log.write_text('Rinkmastered build, %s\n' % time.strftime('%Y-%m-%d %H:%M:%S'), encoding='utf-8')
    _copy_source(source_root(), src, job)
    state_path = work / 'state.json'
    try:
        state = json.loads(state_path.read_text())
    except Exception:      # noqa: BLE001
        state = {}
    want = {'xbe': _sha256(xbe), 'source': _source_id(src)}
    gen = src.joinpath(*GEN_PARENT, 'gen')
    if force or state.get('recompiled') != want or not (gen / 'recomp_dispatch.c').is_file():
        _recompile(src, xbe, tc, job, log)
        state['recompiled'] = want
        state_path.write_text(json.dumps(state, indent=1))
    outs = (_compile_windows if paths.WINDOWS else _compile_linux)(install, src, tc, job, log)
    gd = paths.game_dir(install)
    gd.mkdir(parents=True, exist_ok=True)
    job.stage = 'Installing the game program'
    for f in outs:
        if not f.is_file():
            raise RuntimeError('The build did not make ' + f.name)
        dest = gd / f.name
        tmp = gd / (f.name + '.new')
        shutil.copy2(f, tmp)
        os.replace(tmp, dest)
        if not paths.WINDOWS:
            os.chmod(dest, 0o755)
    state['built'] = time.strftime('%Y-%m-%d %H:%M')
    state_path.write_text(json.dumps(state, indent=1))
    return [f.name for f in outs]


def clean(install, job):
    """after a good build: remove the build folder and the downloaded tools, which playing and mods never need"""
    job.stage = 'Removing the build tools'
    for d in (Path(install) / 'build', paths.tool_home() / 'toolchain'):
        shutil.rmtree(d, ignore_errors=True)


if __name__ == '__main__':      # python -m rinktool.gamebuild <install> [--force]: build without the window
    from .install import Job
    j = Job()
    print(build(sys.argv[1], j, force='--force' in sys.argv))
