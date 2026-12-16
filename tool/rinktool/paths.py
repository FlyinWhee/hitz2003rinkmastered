"""Where things live.

An install is one folder the player chose (portable; nothing outside it but the tool's own record):

    <install>/
        Rinkmastered[.exe | .AppImage]   the tool (a copy of itself; the downloaded file can be deleted)
        game/                            the player: the game program, its libraries, data-dir.txt ("..")
            game_files/                  the game's files, imported from the player's own disc
        NHLHitz2003/                     everything the game writes: settings.ini, mods/, SaveData/, logs
        rinkmastered.json                the install record (versions, the disc's kind, Steam shortcut)

data-dir.txt makes the game look for NHLHitz2003/ beside game/ (native/src/hitz_home.h); the Studio is
started with NHLHITZ_BASE / NHLHITZ_GAME pointing at the same folders, so the game, the Studio and the
tool all share one mods folder.

The tool remembers the install in its own small record (location.json): %LOCALAPPDATA%\\Rinkmastered on
Windows, $XDG_DATA_HOME/Rinkmastered (~/.local/share) on Linux.
"""
import json
import os
import sys
from pathlib import Path

APP = 'Rinkmastered'
DATA_DIR = 'NHLHitz2003'          # the game's own name for its folder (kept: settings and saves carry over)
GAME_DIR = 'game'
RECORD = 'rinkmastered.json'
WINDOWS = sys.platform == 'win32'
PLAYER_EXE = 'nhl_hitz_2003.exe' if WINDOWS else 'nhl_hitz_2003'


def frozen():
    return getattr(sys, 'frozen', False)


def bundle_dir():
    """the tool's own files (ui/, supported-disc.json, the Studio, the player payload)"""
    return Path(getattr(sys, '_MEIPASS', Path(__file__).resolve().parent))


def repo_root():
    """the source checkout, when running from it (None in a built tool)"""
    if frozen():
        return None
    return Path(__file__).resolve().parents[2]


def tool_home():
    if WINDOWS:
        base = os.environ.get('LOCALAPPDATA') or str(Path.home() / 'AppData' / 'Local')
    else:
        base = os.environ.get('XDG_DATA_HOME') or str(Path.home() / '.local' / 'share')
    p = Path(base) / APP
    p.mkdir(parents=True, exist_ok=True)
    return p


def self_path():
    """the running tool: the .exe, the AppImage (APPIMAGE), or None from source"""
    if os.environ.get('APPIMAGE'):
        return Path(os.environ['APPIMAGE'])
    if frozen():
        return Path(sys.executable)
    return None


def child_env():
    """the environment for a program of its own (a Python, a compiler) started from the packaged app: without
    the app's library path and PyInstaller's variables, which would make it load the app's libraries"""
    env = dict(os.environ)
    if frozen():
        for k in [k for k in env if k.startswith(('_MEI', '_PYI'))]:
            env.pop(k)
        if not WINDOWS:
            old = env.pop('LD_LIBRARY_PATH_ORIG', None)
            env.pop('LD_LIBRARY_PATH', None)
            if old:
                env['LD_LIBRARY_PATH'] = old
    return env


def find_certificates():
    """Linux: a packaged Python looks for the web's root certificates where its build machine kept them; point
    it (and the programs it starts) at this system's"""
    if WINDOWS or not frozen() or os.environ.get('SSL_CERT_FILE'):
        return
    for p in ('/etc/ssl/certs/ca-certificates.crt', '/etc/pki/tls/certs/ca-bundle.crt', '/etc/ssl/ca-bundle.pem',
              '/etc/ssl/cert.pem', '/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem'):
        if os.path.isfile(p):
            os.environ['SSL_CERT_FILE'] = p
            return


def remembered_install():
    try:
        return Path(json.loads((tool_home() / 'location.json').read_text())['install'])
    except Exception:      # noqa: BLE001 -- none yet, or unreadable: not installed
        return None


def remember_install(path):
    (tool_home() / 'location.json').write_text(json.dumps({'install': str(path)}, indent=1))


def current_install():
    """the install this tool runs from (a tool inside an install manages that one), else the remembered one"""
    me = self_path()
    if me and (me.parent / RECORD).is_file():
        return me.parent
    if os.environ.get('RINKMASTERED_INSTALL'):
        return Path(os.environ['RINKMASTERED_INSTALL'])
    p = remembered_install()
    return p if p and (p / RECORD).is_file() else None


def read_record(install):
    try:
        return json.loads((Path(install) / RECORD).read_text())
    except Exception:      # noqa: BLE001
        return {}


def write_record(install, rec):
    p = Path(install) / RECORD
    tmp = p.with_suffix('.tmp')
    tmp.write_text(json.dumps(rec, indent=1))
    os.replace(tmp, p)


def data_dir(install):
    return Path(install) / DATA_DIR


def mods_dir(install):
    return data_dir(install) / 'mods'


def settings_ini(install):
    return data_dir(install) / 'settings.ini'


def game_dir(install):
    return Path(install) / GAME_DIR


def game_files(install):
    return game_dir(install) / 'game_files'


def player(install):
    return game_dir(install) / PLAYER_EXE


def default_install_dir():
    if WINDOWS:
        return Path(os.environ.get('USERPROFILE', str(Path.home()))) / 'Games' / APP
    return Path.home() / 'Games' / APP


def check_install_dir(path):
    """the reason a folder cannot hold an install, or '' when it can"""
    p = Path(path).expanduser()
    if not p.is_absolute():
        return 'Choose a full folder path.'
    if len(str(p)) > 150:
        return 'Choose a shorter folder path (at most 150 characters).'
    low = str(p).lower()
    if WINDOWS and ('\\program files' in low or '\\windows\\' in low):
        return 'Program Files and Windows folders are read-only for games: choose a folder of your own, like Games.'
    if p.exists() and not p.is_dir():
        return 'That is a file, not a folder.'
    if p.exists() and any(p.iterdir()) and not (p / RECORD).is_file():
        return 'That folder already holds other files: choose an empty one (a new name is created for you).'
    return ''
