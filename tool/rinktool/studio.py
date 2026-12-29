"""The Mod Studio: an optional download, run as a program of its own.

The Studio's pages and scripts (scripts/modstudio, mods, speech: a few MB) are in the app, so they always match
its version. What they need (a Python with numpy, Pillow, OpenCV, MediaPipe) is not: it is one pinned pack per
system (studio-pack.json, made by scripts/make_studio_pack.py), downloaded only when the player asks for the
Studio and kept in <app folder>/studio/<id>/. A source checkout uses its own Python.

It is served on a free port of this computer only, pointed at the install's folders (NHLHITZ_BASE: the folder
holding NHLHitz2003/; NHLHITZ_GAME: the imported game files), in a window of its own or the browser. It ends
with the app (its standard input closes).

HITZ_STUDIO_ARCHIVE=<file> uses a local pack instead of downloading it (still checked); either that or
HITZ_STUDIO=download makes a source checkout use the pack too.

The Studio opens to players when the pack's release on GitHub (tag studio-<id>) is made public: while it is a draft its
files are a 404 and the app says "Not yet available". No app update is needed for that (docs/RELEASING.md).
"""
import atexit
import os
import shutil
import socket
import subprocess
import sys
import time
import urllib.error
import urllib.request

from . import paths, toolchain

_PROC = None
_URL = ''
_FOR = None
_ENV_FOR = None


def studio_root():
    b = paths.bundle_dir() / 'studio'
    if b.is_dir():
        return b
    root = paths.repo_root()
    return root / 'scripts' if root else None


# ---------------------------------------------------------------- the download
def _base():
    return paths.tool_home() / 'studio'


def _packed():
    return paths.frozen() or bool(os.environ.get('HITZ_STUDIO') or os.environ.get('HITZ_STUDIO_ARCHIVE'))


def _python():
    """the Studio's Python, or None while the pack is not here"""
    if not _packed():
        return sys.executable
    d = _base() / toolchain.manifest('studio-pack.json')['id']
    if not (d / '.complete').is_file():
        return None
    return str(d / 'python' / ('python.exe' if paths.WINDOWS else 'bin/python3'))


def state():
    """{installed, removable, update (an older pack is here), mb (the download), disk_mb (once unpacked)}"""
    e = toolchain.manifest('studio-pack.json').get(toolchain.OS, {})
    have = _python() is not None
    old = not have and _base().is_dir() and any((d / '.complete').is_file() for d in _base().iterdir())
    return dict(installed=have, removable=_packed() and have, update=old, mb=round(e.get('size', 0) / 1e6),
                disk_mb=round(e.get('unpacked', 0) / 1e6))


def available():
    """can the pack be downloaded? True, False (its release is not public yet), or None (GitHub was not reached)"""
    if _python() is not None or os.environ.get('HITZ_STUDIO_ARCHIVE'):
        return True
    man = toolchain.manifest('studio-pack.json')
    if toolchain.OS not in man:
        return False
    try:
        req = urllib.request.Request(man['url'] + man[toolchain.OS]['file'], method='HEAD')
        with urllib.request.urlopen(req, timeout=10):   # noqa: S310 -- the pinned release
            return True
    except urllib.error.HTTPError as e:
        return False if e.code in (404, 410) else None
    except OSError:
        return None


def download(job):
    if _packed():
        if available() is False:
            raise RuntimeError('The Studio is not yet available.')
        toolchain.fetch_pack(job, toolchain.manifest('studio-pack.json'), _base(), 'the Studio', 'HITZ_STUDIO_ARCHIVE')
    job.stage = 'The Studio is ready'
    return state()


def remove():
    """the pack only: the mods and everything made in the Studio stay"""
    stop()
    if _packed():
        shutil.rmtree(_base(), ignore_errors=True)
    return state()


# ---------------------------------------------------------------- the packages (.hitzmod), without the Studio
def prepare_env(install):
    """point modpkg at this install (it reads the folders when first imported)"""
    global _ENV_FOR
    if install is None:
        return
    install = str(install)
    if _ENV_FOR not in (None, install):
        return      # modules already bound to another install: the tool restarts to switch
    os.environ['NHLHITZ_BASE'] = install
    os.environ['NHLHITZ_GAME'] = str(paths.game_files(install))
    _ENV_FOR = install
    r = studio_root()
    if r and str(r / 'modstudio') not in sys.path:
        sys.path.insert(0, str(r / 'modstudio'))


def modpkg():
    """the Studio's package module: installing a package needs only the standard library and xxhash"""
    import modpkg as m      # noqa: PLC0415 -- after prepare_env
    return m


# ---------------------------------------------------------------- running
def _free_port():
    s = socket.socket()
    s.bind(('127.0.0.1', 0))
    port = s.getsockname()[1]
    s.close()
    return port


def stop():
    global _PROC
    p, _PROC = _PROC, None
    if p and p.poll() is None:
        p.terminate()
        try:
            p.wait(5)
        except subprocess.TimeoutExpired:
            p.kill()


atexit.register(stop)


def start(install, port=0):
    """serve the Studio (once); returns its address"""
    global _PROC, _URL, _FOR
    if _PROC and _PROC.poll() is None and _FOR == str(install):
        return _URL
    stop()
    if not paths.game_files(install).is_dir():
        raise RuntimeError('Set up the game first: the Studio reads the game files imported from your disc.')
    py = _python()
    if not py:
        raise RuntimeError('The Studio is not downloaded yet: get it on the Studio page.')
    env = paths.child_env()
    env.update(NHLHITZ_BASE=str(install), NHLHITZ_GAME=str(paths.game_files(install)), HITZ_STUDIO_HOSTED='1',
               PYTHONIOENCODING='utf-8', PYTHONUNBUFFERED='1')
    if _packed():
        env.update(PYTHONNOUSERSITE='1', PYTHONDONTWRITEBYTECODE='1')      # the app's folder is new at every start
        env.pop('PYTHONHOME', None)
        env.pop('PYTHONPATH', None)
    port = port or _free_port()
    log = paths.tool_home() / 'studio.log'
    with open(log, 'w', encoding='utf-8') as f:
        _PROC = subprocess.Popen([py, str(studio_root() / 'modstudio' / 'server.py'), '--port', str(port), '--no-browser'],
                                 stdin=subprocess.PIPE, stdout=f, stderr=subprocess.STDOUT, env=env,
                                 creationflags=0x08000000 if paths.WINDOWS else 0)
    t = time.time()
    while True:
        if _PROC.poll() is not None:
            tail = log.read_text(encoding='utf-8', errors='replace').strip().splitlines()[-1:]
            raise RuntimeError('The Studio did not start%s. Details: %s' % (' (%s)' % tail[0] if tail else '', log))
        try:
            socket.create_connection(('127.0.0.1', port), 0.5).close()
            break
        except OSError:
            if time.time() - t > 90:
                stop()
                raise RuntimeError('The Studio did not answer. Details: %s' % log) from None
            time.sleep(0.2)
    _URL, _FOR = 'http://127.0.0.1:%d/' % port, str(install)
    return _URL


def wait():
    """block while the Studio serves (--studio --serve)"""
    if _PROC:
        _PROC.wait()
