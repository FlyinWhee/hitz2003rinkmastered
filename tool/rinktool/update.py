"""Updates: a signed feed, then the new tool swapped in (and the game built again when its source changed).

The feed is one small JSON file, feed.json, published with every release (scripts/make_update_feed.py in the
Public app workflow); the app reads it from the newest published release (FEED_URL; tool.json "update_feed"
overrides it, for a test). The window checks at start-up, at most once a day:

    {"feed": {"schema": 1, "version": "1.0.1", "date": "2027-01-10", "notes": "...",
              "assets": {"win32": {"url": "...", "sha256": "...", "size": 123},
                         "linux": {"url": "...", "sha256": "...", "size": 456}}},
     "sig": "<hex Ed25519 signature of the feed object as canonical JSON>"}

Only a feed signed with the release key (its public half is UPDATE_KEY, or tool.json "update_key" for a
test) is believed; the download must match the feed's size and SHA-256. An asset is the tool itself
(the .exe or the AppImage, which carries the game program): it is written beside the running one, the
running one is renamed aside (.old: Windows cannot replace a running program), the new one takes its
name and starts with --after-update, which copies its game program into game/ (saves, settings, mods
and the imported game files stay) and removes the .old file.

The public app carries no game program: after an update the window compares the game's source fingerprint
with the install's (install.rebuild_needed) and asks before building the game again (about 15 minutes).
The signing key's private half is the repository secret UPDATE_SIGNING_KEY, never in git.
"""
import hashlib
import json
import os
import subprocess
import sys
import time
import urllib.request
from pathlib import Path

from . import ed25519, install as inst, paths

UPDATE_KEY = '9861fdf9bf5fa709468161b92bcfb66195c83e4e6bd2d5afabffb00a6634f611'   # hex public key of the release signing key
FEED_URL = 'https://github.com/FlyinWhee/hitz2003rinkmastered/releases/latest/download/feed.json'
AUTO_HOURS = 20                 # the start-up check: at most this often
PLATFORM = 'win32' if paths.WINDOWS else 'linux'


def settings():
    try:
        return json.loads((paths.tool_home() / 'tool.json').read_text())
    except Exception:      # noqa: BLE001
        return {}


def save_settings(s):
    (paths.tool_home() / 'tool.json').write_text(json.dumps(s, indent=1))


def _key():
    return settings().get('update_key') or UPDATE_KEY


def _vt(v):
    try:
        return tuple(int(x) for x in v.split('.'))
    except ValueError:
        return (0,)


def canonical(obj):
    return json.dumps(obj, sort_keys=True, separators=(',', ':'), ensure_ascii=False).encode('utf-8')


def check():
    """the newer release on the feed, or None; raises with a reason when the feed cannot be believed"""
    s = settings()
    url = s.get('update_feed') or FEED_URL
    key = _key()
    if not key:
        return dict(state='off', reason='This build has no release key, so it cannot check updates.')
    with urllib.request.urlopen(url, timeout=20) as r:      # noqa: S310 -- the address the owner set
        doc = json.loads(r.read(1 << 20))
    feed, sig = doc.get('feed'), doc.get('sig', '')
    if not isinstance(feed, dict) or not ed25519.verify(bytes.fromhex(key), canonical(feed), bytes.fromhex(sig)):
        raise ValueError('The update information is not signed by the release key: ignored.')
    s['last_check'] = time.strftime('%Y-%m-%d %H:%M')
    save_settings(s)
    asset = feed.get('assets', {}).get(PLATFORM)
    if _vt(feed.get('version', '0')) <= _vt(inst.VERSION) or not asset:
        return dict(state='current', version=inst.VERSION)
    return dict(state='available', version=feed['version'], notes=feed.get('notes', ''), date=feed.get('date', ''),
                size=asset.get('size', 0), asset=asset)


def auto_check():
    """the window's start-up check: at most every AUTO_HOURS, never an error (offline, no release yet: quiet)"""
    s = settings()
    now = time.time()
    if now - s.get('last_auto', 0) < AUTO_HOURS * 3600:
        return dict(state='skipped')
    s['last_auto'] = now
    save_settings(s)
    try:
        return check()
    except Exception as e:      # noqa: BLE001
        return dict(state='error', reason=str(e))


def download(asset, job):
    """the new tool, checked, beside the running one (or in the tool's folder from source)"""
    me = paths.self_path()
    dest_dir = me.parent if me else paths.tool_home()
    part = dest_dir / ('Rinkmastered.update.part')
    h = hashlib.sha256()
    got = 0
    with urllib.request.urlopen(asset['url'], timeout=30) as r, open(part, 'wb') as f:     # noqa: S310
        while True:
            if job.cancel:
                raise InterruptedError('Update cancelled.')
            b = r.read(1 << 20)
            if not b:
                break
            f.write(b)
            h.update(b)
            got += len(b)
            job.done, job.total, job.stage = got, asset.get('size', 0), 'Downloading the update'
    if got != asset.get('size', got) or h.hexdigest() != asset['sha256'].lower():
        part.unlink(missing_ok=True)
        raise ValueError('The download does not match the update information: discarded.')
    return part


def apply(part):
    """swap the downloaded tool in and start it (from source: only report, a checkout is updated with git)"""
    me = paths.self_path()
    if not me:
        return dict(state='downloaded', path=str(part), note='Running from source: nothing swapped.')
    old = me.with_name(me.name + '.old')
    if old.exists():
        old.unlink()
    os.replace(me, old)
    os.replace(part, me)
    if not paths.WINDOWS:
        os.chmod(me, 0o755)
    env = dict(os.environ, PYINSTALLER_RESET_ENVIRONMENT='1')     # a fresh one-file program, not this one's unpacked copy
    subprocess.Popen([str(me), '--after-update'], close_fds=True, env=env)
    return dict(state='restarting')


def after_update():
    """in the new tool: refresh the game program from this tool, tidy the old one away"""
    me = paths.self_path()
    if me:
        old = me.with_name(me.name + '.old')
        for _ in range(20):
            try:
                if old.exists():
                    old.unlink()
                break
            except OSError:
                time.sleep(0.5)
    install = paths.current_install()
    if install and me and me.parent.resolve() == Path(install).resolve():      # the copy in the game folder updated
        rec = paths.read_record(install)
        rec.update(tool=me.name, tool_version=inst.VERSION)
        paths.write_record(install, rec)
    if install and inst.prebuilt():                 # a private test build: it carries the game program
        job = inst.Job()
        inst.copy_player(install, job)
        rec = paths.read_record(install)
        rec.update(version=inst.VERSION, updated=time.strftime('%Y-%m-%d %H:%M'))
        paths.write_record(install, rec)
    return install


def make_feed(version, notes, assets, seed_hex):
    """for the release script: a signed feed (assets: platform -> (url, file))"""
    feed = {'schema': 1, 'version': version, 'date': time.strftime('%Y-%m-%d'), 'notes': notes, 'assets': {}}
    for plat, (url, f) in assets.items():
        data = Path(f).read_bytes()
        feed['assets'][plat] = {'url': url, 'sha256': hashlib.sha256(data).hexdigest(), 'size': len(data)}
    sig = ed25519.sign(bytes.fromhex(seed_hex), canonical(feed))
    return {'feed': feed, 'sig': sig.hex()}


if __name__ == '__main__':
    print(json.dumps(check(), indent=1))
    sys.exit(0)
