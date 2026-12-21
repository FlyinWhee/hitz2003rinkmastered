"""Build the Rinkmastered tool as one file: Rinkmastered.exe on Windows, Rinkmastered-x86_64.AppImage on Linux.

    .venv/Scripts/python tool/build.py [--player DIR] [--version X.Y.Z] [--appimage]

It carries (PyInstaller, one file): the window (rinktool/ui), the supported-disc list, the Mod Studio's own
pages and scripts (scripts/modstudio, mods, speech; what they need to run is a download, rinktool/studio.py) and the game program built in release mode (the payload: on Windows
native/build-release/Release: nhl_hitz_2003.exe + SDL3.dll; on Linux the DXVK-native build). No game data
is ever bundled: the tool imports it from the player's own disc.

On Linux, --appimage wraps the one-file program into an AppImage with appimagetool (downloaded once into
tool/.cache when it is not on PATH).
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
WIN = sys.platform == 'win32'
SEP = ';' if WIN else ':'
HEAVY = ('numpy', 'PIL', 'cv2', 'mediapipe', 'resvg_py', 'fontTools', 'sounddevice',      # the Studio's pack
         'torch', 'torchaudio', 'speechbrain', 'faster_whisper', 'ctranslate2', 'transformers', 'scipy',
         'matplotlib', 'tkinter', 'IPython', 'pytest')


def stage_studio(dst):
    if dst.exists():
        shutil.rmtree(dst)
    ign = shutil.ignore_patterns('__pycache__', '*.pyc', 'cache', '*.log')
    for sub in ('modstudio', 'mods', 'speech'):
        shutil.copytree(ROOT / 'scripts' / sub, dst / sub, ignore=ign)


def stage_source(dst, test=False):
    """the public app's source snapshot (what gamebuild.py builds the game from): only files git tracks, so
    nothing from the game (no generated C, no game data) can slip in"""
    sys.path.insert(0, str(HERE))
    from rinktool import gamebuild
    if dst.exists():
        shutil.rmtree(dst)
    out = subprocess.run(['git', 'ls-files', '--recurse-submodules'], cwd=ROOT, capture_output=True, text=True,
                         check=True).stdout.split('\n')
    n = 0
    for f in out:
        parts = f.split('/')
        if not f or (f not in gamebuild.SOURCE_FILES and not (
                any(f.startswith(d + '/') for d in gamebuild.SOURCE_DIRS)
                and not set(parts[:-1]) & (gamebuild.SKIP_DIRS | {'conformance'}))):   # the toolkit's own test xbe
            continue
        if (ROOT / f).is_file():
            (dst / f).parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(ROOT / f, dst / f)
            n += 1
    sid = gamebuild.game_source_id(dst)
    if test:    # an RC / preview app: the game built as a tester build; its own id, so the release builds it again
        (dst / gamebuild.TEST_MARK).write_text('F12 bug reports on by default (backend_d3d11.c dev_keys)\n')
        sid += '-test'
    (dst / gamebuild.SOURCE_ID_FILE).write_text(sid)   # updates: does the game need building again
    return n


def stage_payload(src, dst, public=False):
    if dst.exists():
        shutil.rmtree(dst)
    dst.mkdir(parents=True)
    names = ('nhl_hitz_2003.exe', 'SDL3.dll') if WIN else ('nhl_hitz_2003', 'libSDL3.so.0', 'libdxvk_d3d11.so.0',
                                                           'libdxvk_dxgi.so.0')
    if public:      # the libraries only (SDL3 built for the player's system); the game is built on their PC
        names = () if WIN else ('libSDL3.so.0',)
    got = []
    for n in names:
        for f in (src / n, src / 'lib' / n):      # the Linux test package keeps the libraries in lib/
            if f.is_file():
                shutil.copy2(f, dst / n)
                got.append(n)
                break
    if not WIN and (src / 'shadercache-seed').is_dir():
        shutil.copytree(src / 'shadercache-seed', dst / 'shadercache-seed')
        got.append('shadercache-seed/')
    if public:
        if any(n in ('nhl_hitz_2003.exe', 'nhl_hitz_2003') for n in got):
            sys.exit('A public build must not carry the game program.')
        return got
    if not got or got[0] not in ('nhl_hitz_2003.exe', 'nhl_hitz_2003'):
        sys.exit('No game program in %s: build the release player first.' % src)
    return got


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--player', type=Path, default=ROOT / 'native' / ('build-release/Release' if WIN else 'build-linux'))
    ap.add_argument('--version', default='')
    ap.add_argument('--appimage', action='store_true')
    ap.add_argument('--public', action='store_true',
                    help='no game program: the app builds the game on the player\'s PC (source snapshot + toolchain manifest)')
    ap.add_argument('--out', type=Path, default=HERE / 'dist')
    a = ap.parse_args()

    if a.version:
        p = HERE / 'rinktool' / 'install.py'
        s = p.read_text(encoding='utf-8')
        p.write_text(re.sub(r"VERSION = '[^']*'", "VERSION = '%s'" % a.version, s), encoding='utf-8')

    work = HERE / 'build'
    stage = work / 'stage'
    stage_studio(stage / 'studio')
    got = stage_payload(a.player, stage / 'payload', a.public)
    print('payload:', ', '.join(got) or '(none)')
    datas = [(HERE / 'rinktool' / 'ui', 'ui'), (HERE / 'rinktool' / 'supported-disc.json', '.'),
             (HERE / 'rinktool' / 'toolchain.json', 'rinktool'),
             (HERE / 'rinktool' / 'studio-pack.json', 'rinktool'), (stage / 'studio', 'studio')]
    if got:
        datas.append((stage / 'payload', 'payload'))
    if a.public:
        print('source:', stage_source(stage / 'source', test=not a.version), 'files', '(tester build)' if not a.version else '')
        datas.append((stage / 'source', 'source'))
    art = HERE / 'art' / 'steamart'      # the project's own pictures (scripts/make_steam_art.py)
    if art.is_dir():
        datas.append((art, 'steam-art'))
    onedir = a.appimage and not WIN       # an AppImage is already one file: no unpacking at every start
    cmd = [sys.executable, '-m', 'PyInstaller', '--noconfirm', '--clean', '--onedir' if onedir else '--onefile',
           '--name', 'Rinkmastered',
           '--distpath', str(a.out), '--workpath', str(work / 'pyi'), '--specpath', str(work),
           '--paths', str(HERE)]
    if WIN:
        cmd.append('--windowed')
    icon = HERE / 'art' / ('rinkmastered.ico' if WIN else 'rinkmastered.png')
    if icon.is_file():
        cmd += ['--icon', str(icon)]
    for src, dst in datas:
        cmd += ['--add-data', '%s%s%s' % (src, SEP, dst)]
    for m in ('xxhash', 'webview', 'http.server', 'wave', 'csv', 'statistics', 'unicodedata', 'concurrent.futures', 'filecmp', 'glob', 'base64', 'zipfile', 'datetime', 'collections',
              'math', 'warnings', 'webbrowser', 'argparse', 'json', 'struct', 'io', 'urllib.request', 'urllib.parse'):
        cmd += ['--hidden-import', m]
    if not WIN:      # the Qt web view (app.py); pyinstaller-hooks-contrib brings QtWebEngine's process and data
        for m in ('webview.platforms.qt', 'qtpy', 'PyQt6.QtWebEngineWidgets', 'PyQt6.QtWebEngineCore',
                  'PyQt6.QtWebChannel', 'PyQt6.QtNetwork'):
            cmd += ['--hidden-import', m]
    for m in HEAVY:
        cmd += ['--exclude-module', m]
    cmd.append(str(HERE / 'rinkmastered.py'))
    print(' '.join(cmd[:6]), '...')
    subprocess.run(cmd, check=True, cwd=HERE)
    if onedir:
        appimage(a.out / 'Rinkmastered', a.out)
        return
    exe = a.out / ('Rinkmastered.exe' if WIN else 'Rinkmastered')
    print('built', exe, '%.1f MB' % (exe.stat().st_size / 1e6))


def appimage(folder, out):
    """the program's folder (PyInstaller --onedir) in an AppDir, packed by appimagetool"""
    cache = HERE / '.cache'
    cache.mkdir(exist_ok=True)
    tool = shutil.which('appimagetool') or str(cache / 'appimagetool-x86_64.AppImage')
    if not Path(tool).exists():
        url = 'https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage'
        print('downloading appimagetool')
        urllib.request.urlretrieve(url, tool)
        os.chmod(tool, 0o755)
    appdir = HERE / 'build' / 'Rinkmastered.AppDir'
    if appdir.exists():
        shutil.rmtree(appdir)
    (appdir / 'usr').mkdir(parents=True)
    shutil.copytree(folder, appdir / 'usr' / 'rinkmastered', symlinks=True)
    prune_system_libs(appdir / 'usr' / 'rinkmastered')
    (appdir / 'AppRun').write_text('#!/bin/sh\nexec "$(dirname "$(readlink -f "$0")")/usr/rinkmastered/Rinkmastered" "$@"\n')
    os.chmod(appdir / 'AppRun', 0o755)
    (appdir / 'rinkmastered.desktop').write_text(
        '[Desktop Entry]\nType=Application\nName=Rinkmastered\nComment=NHL Hitz 2003 Rinkmastered: setup, play, mods\n'
        'Exec=Rinkmastered\nIcon=rinkmastered\nCategories=Game;\nTerminal=false\n')
    icon = HERE / 'art' / 'rinkmastered.png'
    if icon.is_file():
        shutil.copy2(icon, appdir / 'rinkmastered.png')
    else:      # appimagetool needs an icon file
        (appdir / 'rinkmastered.png').write_bytes(_blank_png())
    target = out / 'Rinkmastered-x86_64.AppImage'
    env = dict(os.environ, ARCH='x86_64', APPIMAGE_EXTRACT_AND_RUN='1')
    subprocess.run([tool, str(appdir), str(target)], check=True, env=env)
    print('built', target, '%.1f MB' % (target.stat().st_size / 1e6))


# Libraries an AppImage must take from the system, never bundle: the C++ runtime (the system's graphics driver
# needs its own, newer one: a bundled old libstdc++ made Mesa's radeonsi fail and Qt find no OpenGL / Vulkan),
# and the graphics, display and font stack, which belong with the system's drivers (AppImage excludelist).
SYSTEM_LIBS = ('libstdc++.so', 'libgcc_s.so', 'libEGL.so', 'libEGL_mesa', 'libGL.so', 'libGLX', 'libGLdispatch',
               'libOpenGL.so', 'libGLESv2.so', 'libgbm.so', 'libdrm', 'libvulkan.so', 'libwayland-client',
               'libwayland-cursor', 'libwayland-egl', 'libwayland-server', 'libX11.so', 'libX11-xcb', 'libxcb',
               'libxkbcommon', 'libfontconfig', 'libfreetype', 'libexpat', 'libasound', 'libpulse', 'libdbus-1',
               'libudev', 'libva', 'libnvidia', 'libcuda')


def prune_system_libs(root):
    """only plain system copies: a wheel's vendored libraries (pillow.libs/libfreetype-57f805ba.so...) are linked by
    their exact hashed names and stay, and so do Qt's plugins"""
    removed = []
    for f in sorted(root.rglob('*.so*')):
        if any(p.endswith('.libs') or p == 'plugins' for p in f.parent.parts) or re.search(r'-[0-9a-f]{8}\.so', f.name):
            continue
        if f.name.startswith(SYSTEM_LIBS) and (f.is_file() or f.is_symlink()):
            f.unlink()
            removed.append(f.name)
    print('left to the system:', ', '.join(removed) or 'nothing')


def _blank_png():
    import struct
    import zlib

    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xFFFFFFFF)
    raw = b''.join(b'\0' + b'\x4c\xc9\xff' * 64 for _ in range(64))
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', 64, 64, 8, 2, 0, 0, 0)) +
            chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))


if __name__ == '__main__':
    main()
