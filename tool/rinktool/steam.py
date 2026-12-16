"""Add to Steam: a non-Steam game shortcut in every Steam account on this computer.

Steam keeps them in userdata/<account>/config/shortcuts.vdf (binary VDF) and rewrites that file when it
exits, so the shortcut is written while Steam is closed: the tool asks it to close first. The shortcut
starts the tool with --play, which starts the game and waits for it (Steam sees the game running the
whole time). The library artwork goes to config/grid/<id>*.png: the project's own pictures (tool/art/steamart) with
the logo from the player's imported game files, put together here (steamart.py). A picture the player set in
Steam is never replaced.
"""
import binascii
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
import time
from pathlib import Path

from . import paths, steamart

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


_ART = None


def art_dir():
    """the finished artwork (made by add())"""
    return _ART


def make_art(install):
    """the artwork for this install, in the app's folder; None when the app carries no pictures"""
    d = paths.bundle_dir() / 'steam-art'
    if not d.is_dir() and paths.repo_root():
        d = paths.repo_root() / 'tool' / 'art' / 'steamart'
    if not d.is_dir():
        return None
    out = paths.tool_home() / 'steam-art'
    try:
        steamart.make(d, paths.game_files(install), out)
    except Exception:      # noqa: BLE001 -- the shortcut matters more than its pictures
        return None
    return out


# our file -> Steam's: portrait capsule, wide capsule, the page's banner, the logo over it, the list's icon
ART = (('capsule.png', 'p'), ('header.png', ''), ('hero.png', '_hero'), ('logo.png', '_logo'), ('icon.png', '_icon'))
LOGO_AT = {'nVersion': 1, 'logoPosition': {'pinnedPosition': 'BottomLeft', 'nWidthPct': 34, 'nHeightPct': 60}}


def _digest(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def put_art(grid, sid, ours):
    """the artwork into an account's grid folder; `ours` (file name -> digest) tells our pictures of last time
    from the player's own, which stay. Returns what is ours now."""
    a = art_dir()
    if not a:
        return ours
    grid.mkdir(parents=True, exist_ok=True)
    now = {}
    for src, suffix in ART:
        if not (a / src).is_file():
            continue
        stem = '%d%s' % (sid, suffix)
        own = [f for f in (grid / (stem + e) for e in ('.png', '.jpg', '.jpeg', '.webp'))
               if f.is_file() and _digest(f) not in (ours.get(f.name), _digest(a / src))]
        if own:
            continue
        shutil.copy2(a / src, grid / (stem + '.png'))
        now[stem + '.png'] = _digest(a / src)
    pos = grid / ('%d.json' % sid)
    if '%d_logo.png' % sid in now and not pos.exists():      # where the logo lies on the banner
        pos.write_text(json.dumps(LOGO_AT))
        now[pos.name] = _digest(pos)
    elif pos.exists() and _digest(pos) == ours.get(pos.name):
        now[pos.name] = ours[pos.name]
    return now


def drop_art(grid, ours):
    """our pictures out of the grid folder, unless they were changed since"""
    for name, d in ours.items():
        f = grid / name
        if f.is_file() and _digest(f) == d:
            f.unlink()


def add(install):
    """write the shortcut into every account; returns the accounts touched. Steam must be closed."""
    if running():
        raise RuntimeError('steam_running')
    accs = accounts()
    if not accs:
        raise RuntimeError('No Steam account was found on this computer. Sign in to Steam once, then try again.')
    exe, opts, start = target(install)
    sid = short_id(exe, NAME)
    global _ART
    _ART = make_art(install)
    done = []
    was = paths.read_record(install).get('steam') or {}
    art = {}
    for root, acc in accs:
        f = acc / 'config' / 'shortcuts.vdf'
        m = load(f)
        sc = m.setdefault('shortcuts', {})
        keep = [v for v in sc.values() if not (isinstance(v, dict) and v.get('AppName') == NAME)]
        grid = acc / 'config' / 'grid'
        ours = (was.get('art') or {}).get(acc.name, {})
        if was.get('id') not in (None, sid):      # the app moved: the old id's pictures go
            drop_art(grid, ours)
            ours = {}
        art[acc.name] = put_art(grid, sid, ours)
        icon = grid / ('%d_icon.png' % sid)
        entry = {'appid': _signed(sid), 'AppName': NAME, 'Exe': '"%s"' % exe, 'StartDir': '"%s"' % start,
                 'icon': str(icon) if icon.is_file() else str(exe) if paths.WINDOWS else '', 'ShortcutPath': '', 'LaunchOptions': opts,
                 'IsHidden': 0, 'AllowDesktopConfig': 1, 'AllowOverlay': 1, 'OpenVR': 0, 'Devkit': 0,
                 'DevkitGameID': '', 'DevkitOverrideAppID': 0, 'LastPlayTime': 0, 'FlatpakAppID': '',
                 'tags': {}}
        keep.append(entry)
        m['shortcuts'] = {str(i): v for i, v in enumerate(keep)}
        save(f, m)
        done.append(acc.name)
    rec = paths.read_record(install)
    rec['steam'] = dict(accounts=done, id=sid, art=art, exe=str(exe), added=time.strftime('%Y-%m-%d %H:%M'))
    paths.write_record(install, rec)
    return done


def remove(install):
    if running():
        raise RuntimeError('steam_running')
    ours = (paths.read_record(install).get('steam') or {}).get('art') or {}
    for root, acc in accounts():
        drop_art(acc / 'config' / 'grid', ours.get(acc.name, {}))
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
