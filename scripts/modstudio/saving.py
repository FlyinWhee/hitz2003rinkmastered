"""Files the Studio hands to the user: saved by this server into their Downloads folder, not downloaded by the
page (the app's own window blocks page downloads, and a large mod gave no sign of life while it was packed).

The mod export is one job at a time: start(), status() (the page polls it), cancel(), show().
"""
import os
import re
import shutil
import subprocess
import sys
import threading
import time

import modpkg

_lock = threading.Lock()
_job = {'state': 'idle'}
_stop = threading.Event()


class Cancelled(Exception):
    pass


def downloads():
    """the user's Downloads folder (wherever they moved it), else their home folder"""
    d = ''
    try:
        if os.name == 'nt':
            import winreg
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER,
                                r'Software\Microsoft\Windows\CurrentVersion\Explorer\User Shell Folders') as k:
                d = os.path.expandvars(winreg.QueryValueEx(k, '{374DE290-123F-4565-9164-39C4925E467B}')[0])
        else:
            d = subprocess.run(['xdg-user-dir', 'DOWNLOAD'], capture_output=True, text=True, timeout=5).stdout.strip()
    except (OSError, subprocess.SubprocessError):
        pass
    home = os.path.expanduser('~')
    for c in (d, os.path.join(home, 'Downloads')):
        if c and os.path.isdir(c):
            return c
    return home


def free_name(name, folder=None):
    """a path in Downloads for this file name; "name (2).ext" when it is taken, as a browser does"""
    folder = folder or downloads()
    stem, ext = os.path.splitext(re.sub(r'[\\/:*?"<>|\x00-\x1f]', '_', name).strip(' .') or 'file')
    p, n = os.path.join(folder, stem + ext), 2
    while os.path.exists(p):
        p = os.path.join(folder, '%s (%d)%s' % (stem, n, ext))
        n += 1
    return p


def save(name, data):
    p = free_name(name)
    with open(p, 'wb') as f:
        f.write(data)
    return {'path': p, 'folder': os.path.dirname(p), 'name': os.path.basename(p), 'size': len(data)}


def status():
    with _lock:
        return dict(_job)


def _set(**k):
    with _lock:
        _job.update(k)


def start(mod):
    with _lock:
        if _job['state'] == 'running':
            if _job['mod'] == mod:
                return dict(_job)
            raise ValueError('Still exporting %s: wait for it, or cancel it.' % _job['mod'])
        _stop.clear()
        _job.clear()
        _job.update(state='running', mod=mod, name=modpkg.package_name(mod), done=0, total=0, file='', started=time.time())
    threading.Thread(target=_run, args=(mod,), daemon=True, name='export').start()
    return status()


def _run(mod):
    part = None
    try:
        dest = free_name(modpkg.package_name(mod))
        part = dest + '.part'

        def progress(done, total, name):
            if _stop.is_set():
                raise Cancelled
            if not done:
                free = shutil.disk_usage(os.path.dirname(dest)).free
                if free < total + (64 << 20):
                    raise ValueError('Not enough free space in %s: up to %d MB are needed.'
                                     % (os.path.dirname(dest), total / 1e6 + 64))
            _set(done=done, total=total, file=name)
        with open(part, 'wb') as f:
            modpkg.export(mod, f, progress)
        os.replace(part, dest)
        _set(state='done', path=dest, folder=os.path.dirname(dest), name=os.path.basename(dest),
             size=os.path.getsize(dest))
    except Cancelled:
        _set(state='cancelled')
    except Exception as e:      # noqa: BLE001 -- told to the page
        _set(state='error', error=str(e) or type(e).__name__)
    finally:
        if part and os.path.exists(part):
            try:
                os.remove(part)
            except OSError:
                pass


def cancel():
    _stop.set()
    return status()


def show():
    """the exported file, in the system's file manager"""
    p = status().get('path')
    if not p or not os.path.exists(p):
        raise ValueError('The file is no longer there.')
    if os.name == 'nt':
        subprocess.Popen('explorer /select,"%s"' % p)
    else:
        subprocess.Popen(['open' if sys.platform == 'darwin' else 'xdg-open', os.path.dirname(p)],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return {}
