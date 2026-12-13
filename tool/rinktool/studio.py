"""The Mod Studio, hosted by the tool.

The Studio is the same Python web app as scripts/modstudio (bundled into a built tool under studio/).
The tool points it at the install's folders (NHLHITZ_BASE: the folder holding NHLHitz2003/;
NHLHITZ_GAME: the imported game files) before its modules are first imported, then serves it on a free
port of this computer only, in a window of its own (or the browser).
"""
import os
import socket
import sys
import threading

from . import paths

_SERVER = None
_URL = ''
_ENV_FOR = None


def studio_root():
    b = paths.bundle_dir() / 'studio'
    if b.is_dir():
        return b
    root = paths.repo_root()
    return root / 'scripts' if root else None


def prepare_env(install):
    """point the Studio's modules at this install (they read the folders when first imported)"""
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
    if r:
        for sub in ('speech', 'mods', 'modstudio'):
            p = str(r / sub)
            if p not in sys.path:
                sys.path.insert(0, p)


def modpkg():
    import modpkg as m      # noqa: PLC0415 -- after prepare_env
    return m


def _free_port():
    s = socket.socket()
    s.bind(('127.0.0.1', 0))
    port = s.getsockname()[1]
    s.close()
    return port


def start(install, port=0):
    """serve the Studio (once); returns its address"""
    global _SERVER, _URL
    if _SERVER:
        return _URL
    if not paths.game_files(install).is_dir():
        raise RuntimeError('Set up the game first: the Studio reads the game files imported from your disc.')
    prepare_env(install)
    import server       # noqa: PLC0415 -- the Studio's server module (scripts/modstudio/server.py)
    from http.server import ThreadingHTTPServer
    ThreadingHTTPServer.allow_reuse_address = False
    port = port or _free_port()
    _SERVER = ThreadingHTTPServer(('127.0.0.1', port), server.Handler)
    threading.Thread(target=_SERVER.serve_forever, daemon=True, name='studio').start()
    _URL = 'http://127.0.0.1:%d/' % port
    return _URL


def wait():
    """block while the Studio serves (--studio --serve)"""
    import time
    while _SERVER:
        time.sleep(1)
