"""Add to Steam: a non-Steam game shortcut in every Steam account on this computer.

Steam keeps them in userdata/<account>/config/shortcuts.vdf (binary VDF) and rewrites that file when it
exits, so the shortcut is written while Steam is closed: the tool asks it to close first. The shortcut
starts the tool with --play, which starts the game and waits for it (Steam sees the game running the
whole time). Artwork, when the tool carries some, goes to config/grid/<id>*.png.
"""
import binascii
import os
import shutil
import struct
import subprocess
import sys
import time
from pathlib import Path

from . import paths

NAME = 'NHL Hitz 2003 Rinkmastered'


# --- binary VDF -------------------------------------------------------------------------------------
def _read_str(b, i):
    j = b.index(b'\0', i)
    return b[i:j].decode('utf-8', 'replace'), j + 1


def _read_map(b, i):
    out = {}
    while True:
        t = b[i]
        i += 1
        if t == 8:
            return out, i
        key, i = _read_str(b, i)
        if t == 0:
            out[key], i = _read_map(b, i)
        elif t == 1:
            out[key], i = _read_str(b, i)
        elif t == 2:
            out[key] = struct.unpack_from('<i', b, i)[0]
            i += 4
        else:
            raise ValueError('unknown VDF field type %d' % t)


def load(path):
    try:
        b = Path(path).read_bytes()
    except OSError:
        return {'shortcuts': {}}
    if not b:
        return {'shortcuts': {}}
    m, _ = _read_map(b, 0)
    return m


def _write_map(m):
    out = bytearray()
    for k, v in m.items():
        kb = str(k).encode('utf-8') + b'\0'
        if isinstance(v, dict):
            out += b'\0' + kb + _write_map(v)
        elif isinstance(v, int):
            out += b'\2' + kb + struct.pack('<i', v)
        else:
            out += b'\1' + kb + str(v).encode('utf-8') + b'\0'
    return bytes(out) + b'\x08'


def save(path, m):
    p = Path(path)
    p.parent.mkdir(parents=True, exist_ok=True)
    tmp = p.with_suffix('.tmp')
    tmp.write_bytes(_write_map(m))
    if p.exists():
        shutil.copy2(p, p.with_suffix('.vdf.rinkmastered-backup'))
    os.replace(tmp, p)


# --- Steam on this computer -----------------------------------------------------------------------------
def steam_roots():
    roots = []
    if paths.WINDOWS:
        try:
            import winreg
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r'Software\Valve\Steam') as k:
                roots.append(Path(winreg.QueryValueEx(k, 'SteamPath')[0]))
        except OSError:
            pass
        roots.append(Path(os.environ.get('ProgramFiles(x86)', r'C:\Program Files (x86)')) / 'Steam')
    else:
        h = Path.home()
        roots += [h / '.steam' / 'steam', h / '.local' / 'share' / 'Steam',
                  h / '.var' / 'app' / 'com.valvesoftware.Steam' / '.local' / 'share' / 'Steam']
    seen, out = set(), []
    for r in roots:
        try:
            rr = r.resolve()
        except OSError:
            continue
        if rr not in seen and (rr / 'userdata').is_dir():
            seen.add(rr)
            out.append(rr)
    return out


def accounts():
    """(steam root, userdata/<id>) for every account that has signed in here"""
    out = []
    for r in steam_roots():
        for d in sorted((r / 'userdata').iterdir()):
            if d.is_dir() and d.name.isdigit() and d.name != '0':
                out.append((r, d))
    return out


def running():
    try:
        if paths.WINDOWS:
            o = subprocess.run(['tasklist', '/FI', 'IMAGENAME eq steam.exe', '/NH'], capture_output=True, text=True,
                               creationflags=0x08000000).stdout
            return 'steam.exe' in o.lower()
        o = subprocess.run(['pgrep', '-x', 'steam'], capture_output=True, text=True).stdout
        return bool(o.strip())
    except OSError:
        return False


def close_steam(wait=40):
    """ask Steam to exit, and wait for it (it writes its files as it goes)"""
    exe = None
    if paths.WINDOWS:
        for r in steam_roots():
            if (r / 'steam.exe').is_file():
                exe = str(r / 'steam.exe')
    else:
        exe = shutil.which('steam')
    if exe:
        try:
            subprocess.Popen([exe, '-shutdown'], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        except OSError:
            pass
    t = time.time()
    while running() and time.time() - t < wait:
        time.sleep(1)
    time.sleep(2)
    return not running()


def start_steam():
    try:
        if paths.WINDOWS:
            os.startfile('steam://open/games')        # noqa: S606 -- the user's own Steam
        else:
            subprocess.Popen(['xdg-open', 'steam://open/games'], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    except OSError:
        pass


# --- the shortcut -------------------------------------------------------------------------------------
def target(install):
    """what the shortcut starts: the tool in the install, with --play"""
    rec = paths.read_record(install)
    me = paths.self_path()
    if rec.get('tool') and (Path(install) / rec['tool']).is_file():
        exe = Path(install) / rec['tool']
    elif me:
        exe = me
    else:      # from source: the source tool (a developer's Steam test)
        exe = Path(sys.executable)
        return exe, '-m rinktool --play', paths.repo_root() / 'tool'
    return exe, '--play', exe.parent


def short_id(exe, name):
    """Steam's id for a non-Steam shortcut (also the artwork's file names)"""
    crc = binascii.crc32((('"%s"' % exe) + name).encode('utf-8')) & 0xFFFFFFFF
    return crc | 0x80000000


def _signed(u):
    return u - (1 << 32) if u >= 1 << 31 else u


def art_dir():
    d = paths.bundle_dir() / 'steam-art'
    return d if d.is_dir() else None


def add(install):
    """write the shortcut into every account; returns the accounts touched. Steam must be closed."""
    if running():
        raise RuntimeError('steam_running')
    accs = accounts()
    if not accs:
        raise RuntimeError('No Steam account was found on this computer. Sign in to Steam once, then try again.')
    exe, opts, start = target(install)
    sid = short_id(exe, NAME)
    done = []
    for root, acc in accs:
        f = acc / 'config' / 'shortcuts.vdf'
        m = load(f)
        sc = m.setdefault('shortcuts', {})
        keep = [v for v in sc.values() if not (isinstance(v, dict) and v.get('AppName') == NAME)]
        entry = {'appid': _signed(sid), 'AppName': NAME, 'Exe': '"%s"' % exe, 'StartDir': '"%s"' % start,
                 'icon': str(exe) if paths.WINDOWS else '', 'ShortcutPath': '', 'LaunchOptions': opts,
                 'IsHidden': 0, 'AllowDesktopConfig': 1, 'AllowOverlay': 1, 'OpenVR': 0, 'Devkit': 0,
                 'DevkitGameID': '', 'DevkitOverrideAppID': 0, 'LastPlayTime': 0, 'FlatpakAppID': '',
                 'tags': {}}
        keep.append(entry)
        m['shortcuts'] = {str(i): v for i, v in enumerate(keep)}
        save(f, m)
        a = art_dir()
        if a:
            g = acc / 'config' / 'grid'
            g.mkdir(parents=True, exist_ok=True)
            for src, suffix in (('capsule.png', 'p'), ('header.png', ''), ('hero.png', '_hero'), ('logo.png', '_logo')):
                if (a / src).is_file():
                    shutil.copy2(a / src, g / ('%d%s.png' % (sid, suffix)))
        done.append(acc.name)
    rec = paths.read_record(install)
    rec['steam'] = dict(accounts=done, id=sid, exe=str(exe), added=time.strftime('%Y-%m-%d %H:%M'))
    paths.write_record(install, rec)
    return done


def remove(install):
    if running():
        raise RuntimeError('steam_running')
    for root, acc in accounts():
        f = acc / 'config' / 'shortcuts.vdf'
        if not f.is_file():
            continue
        m = load(f)
        sc = m.get('shortcuts', {})
        keep = [v for v in sc.values() if not (isinstance(v, dict) and v.get('AppName') == NAME)]
        if len(keep) != len(sc):
            m['shortcuts'] = {str(i): v for i, v in enumerate(keep)}
            save(f, m)
    rec = paths.read_record(install)
    rec.pop('steam', None)
    paths.write_record(install, rec)
