"""The tool's window: a local web page (ui/) driven through pywebview's JS bridge (window.pywebview.api).

Every method returns plain JSON-able values; errors come back as {"error": "..."} so the page can show
them in words. Long work (setup, an update download) runs on a thread and is read through job().
"""
import json
import os
import sys
import threading
import traceback
import webbrowser
from pathlib import Path

if sys.platform.startswith('linux'):
    # Linux: the Qt web view, bundled in the AppImage (nothing needed on the system). Chromium's sandbox
    # cannot start from an AppImage's read-only mount.
    os.environ.setdefault('PYWEBVIEW_GUI', 'qt')
    os.environ.setdefault('QTWEBENGINE_DISABLE_SANDBOX', '1')
import webview

from . import install as inst, mods, paths, play, steam, studio, update

TITLE = 'Rinkmastered'


def _safe(fn):
    def wrap(*a, **k):
        try:
            return fn(*a, **k)
        except Exception as e:      # noqa: BLE001 -- shown to the player, logged for us
            traceback.print_exc()
            return {'error': str(e) or e.__class__.__name__}
    wrap.__name__ = fn.__name__
    return wrap


class Api:
    def __init__(self):
        self._window = None
        self._job = None
        self._studio_win = None
        self._want_studio = False       # --studio, but the Studio is not downloaded yet

    # -- state ---------------------------------------------------------------------------------------
    @_safe
    def state(self):
        i = paths.current_install()
        d = inst.describe(i)
        return dict(install=d, version=inst.VERSION, platform=paths.WINDOWS and 'windows' or 'linux',
                    default_dir=str(paths.default_install_dir()), can_setup=inst.can_setup(),
                    builds=not inst.prebuilt(), page='studio' if self._want_studio else '',
                    playing=play.running(), steam_accounts=len(steam.accounts()),
                    rebuild=inst.rebuild_needed(i), tool_copy=inst.tool_copy(i))

    # -- the brand ----------------------------------------------------------------------------------
    _brand_lock = threading.Lock()
    _brand_busy = False

    @_safe
    def brand(self):
        """the full logo lockup (the game's HITZ logo + the RINKMASTERED tab) as a data URL, once the player's
        imported game files have given us the logo; made once on a thread (about 7 s) and kept in the app's folder.
        Until then (or without readable game files) None, and the page shows the tab alone (ui/tab.png)."""
        import base64
        out = paths.tool_home() / 'lockup.png'
        if out.is_file():
            return {'lockup': 'data:image/png;base64,' + base64.b64encode(out.read_bytes()).decode()}
        i = paths.current_install()
        with Api._brand_lock:
            if i and not Api._brand_busy:
                Api._brand_busy = True
                threading.Thread(target=self._make_brand, args=(i, out), daemon=True, name='brand').start()
        return {'lockup': None, 'making': bool(i)}

    @staticmethod
    def _make_brand(install, out):
        from . import steamart
        try:
            art = paths.bundle_dir() / 'steam-art'
            if not art.is_dir() and paths.repo_root():
                art = paths.repo_root() / 'tool' / 'art' / 'steamart'
            logo = steamart.game_logo(paths.game_files(install))     # raises when the logo cannot be read
            mark = steamart.trim(steamart.lockup(art, logo))
            out.parent.mkdir(parents=True, exist_ok=True)
            tmp = out.with_suffix('.tmp')
            steamart.write_png(tmp, mark)
            os.replace(tmp, out)
        except Exception:      # noqa: BLE001 -- the tab alone is shown instead
            traceback.print_exc()
        finally:
            with Api._brand_lock:
                Api._brand_busy = False

    # -- dialogs -------------------------------------------------------------------------------------
    @_safe
    def pick_disc_file(self):
        r = self._window.create_file_dialog(webview.FileDialog.OPEN, file_types=(
            'Xbox disc images (*.iso;*.xiso;*.ISO)', 'All files (*.*)'))
        return {'path': r[0] if r else ''}

    @_safe
    def pick_folder(self):
        r = self._window.create_file_dialog(webview.FileDialog.FOLDER)
        return {'path': (r[0] if isinstance(r, (list, tuple)) else r) if r else ''}

    @_safe
    def pick_mod_package(self):
        r = self._window.create_file_dialog(webview.FileDialog.OPEN, allow_multiple=True, file_types=(
            'Rinkmastered mods (*.hitzmod)', 'All files (*.*)'))
        return {'paths': list(r or [])}

    # -- setup ---------------------------------------------------------------------------------------
    @_safe
    def check_dir(self, path):
        p = Path(path).expanduser()
        why = paths.check_install_dir(p)
        if why.startswith('That folder already holds'):
            q = p / paths.APP
            if not paths.check_install_dir(q):
                return {'ok': True, 'path': str(q), 'note': 'A %s folder will be made inside it.' % paths.APP}
        return {'ok': not why, 'path': str(p), 'note': why}

    @_safe
    def check_disc(self, path):
        info = inst.check_disc(path)
        return {'ok': True, 'kind': info['kind'], 'files': info['files'], 'gb': round(info['bytes'] / 1e9, 2)}

    def _run(self, name, fn):
        if self._job and not self._job.finished:
            raise RuntimeError('Something else is still running.')
        job = inst.Job()
        job.name = name
        self._job = job

        def go():
            try:
                job.result = fn(job)
            except Exception as e:      # noqa: BLE001
                traceback.print_exc()
                job.error = str(e) or e.__class__.__name__
            job.finished = True
        threading.Thread(target=go, daemon=True, name=name).start()
        return {'started': name}

    @_safe
    def start_setup(self, install_dir, disc):
        return self._run('setup', lambda job: inst.setup(install_dir, disc or None, job))

    @_safe
    def replace_tool_copy(self):
        i = paths.current_install()
        if not i:
            raise RuntimeError('Set up the game first.')
        return inst.replace_tool_copy(i)

    @_safe
    def job(self):
        if not self._job:
            return {'none': True}
        s = self._job.state()
        s['name'] = getattr(self._job, 'name', '')
        res = getattr(self._job, 'result', None)
        if s['finished'] and res is not None:
            s['result'] = json.loads(json.dumps(res, default=str))
        return s

    @_safe
    def cancel_job(self):
        if self._job:
            self._job.cancel = True
        return {}

    @_safe
    def uninstall(self, keep_data):
        i = paths.current_install()
        if not i:
            raise RuntimeError('Nothing is installed.')
        if paths.read_record(i).get('steam'):
            try:
                steam.remove(i)
            except RuntimeError:
                pass
        studio.remove()
        inst.uninstall(i, keep_data=bool(keep_data))
        return {}

    # -- play ----------------------------------------------------------------------------------------
    @_safe
    def play(self):
        i = paths.current_install()
        if not i:
            raise RuntimeError('Set up the game first.')
        if play.running():
            raise RuntimeError('The game is already running.')
        play.start(i)
        return {}

    @_safe
    def open_folder(self, which):
        i = paths.current_install()
        target = {'mods': paths.mods_dir(i), 'data': paths.data_dir(i), 'install': i,
                  'saves': paths.data_dir(i) / 'SaveData'}.get(which) if i else None
        if not target:
            raise RuntimeError('Set up the game first.')
        Path(target).mkdir(parents=True, exist_ok=True)
        play.open_folder(target)
        return {}

    # -- mods ----------------------------------------------------------------------------------------
    @_safe
    def mods(self):
        i = paths.current_install()
        return mods.listing(i) if i else {'mods': [], 'active': '', 'folder': ''}

    @_safe
    def mod_add(self, files):
        i = paths.current_install()
        added = [mods.add_package(i, f) for f in files]
        return {'added': added}

    @_safe
    def mod_activate(self, mod_id):
        mods.set_active(paths.current_install(), mod_id)
        return {}

    @_safe
    def mod_remove(self, mod_id):
        mods.remove(paths.current_install(), mod_id)
        return {}

    # -- Steam ---------------------------------------------------------------------------------------
    @_safe
    def steam_state(self):
        i = paths.current_install()
        return {'accounts': len(steam.accounts()), 'running': steam.running(),
                'added': paths.read_record(i).get('steam') if i else None}

    @_safe
    def steam_add(self, close_first):
        i = paths.current_install()
        if steam.running():
            if not close_first:
                return {'steam_running': True}
            if not steam.close_steam():
                raise RuntimeError('Steam did not close. Quit it from its menu (Steam > Exit), then try again.')
        done = steam.add(i)
        steam.start_steam()
        return {'accounts': done}

    @_safe
    def steam_remove(self, close_first):
        i = paths.current_install()
        if steam.running():
            if not close_first:
                return {'steam_running': True}
            steam.close_steam()
        steam.remove(i)
        return {}

    # -- Studio --------------------------------------------------------------------------------------
    @_safe
    def studio_state(self):
        return studio.state()

    @_safe
    def studio_available(self):
        return {'available': studio.available()}

    @_safe
    def studio_download(self):
        return self._run('studio', studio.download)

    @_safe
    def studio_remove(self):
        if self._studio_win is not None:
            raise RuntimeError('Close the Studio window first.')
        return studio.remove()

    @_safe
    def studio_open(self, in_browser=False):
        url = studio.start(paths.current_install())
        if in_browser:
            webbrowser.open(url)
        elif self._studio_win is None:
            self._studio_win = webview.create_window('Rinkmastered Studio', url, width=1400, height=900,
                                                     min_size=(900, 600))
            self._studio_win.events.closed += lambda: setattr(self, '_studio_win', None)
        return {'url': url}

    # -- updates -------------------------------------------------------------------------------------
    @_safe
    def update_settings(self, feed=None):
        s = update.settings()
        if feed is not None:
            s['update_feed'] = feed.strip()
            update.save_settings(s)
        return {'feed': s.get('update_feed', ''), 'last_check': s.get('last_check', ''), 'version': inst.VERSION,
                'keyed': bool(update._key()), 'test_feed': bool(s.get('update_feed'))}

    @_safe
    def update_auto(self):
        """the start-up check (at most once a day; quiet when offline)"""
        r = update.auto_check()
        r.pop('asset', None)
        return r

    @_safe
    def update_check(self):
        r = update.check()
        r.pop('asset', None)
        return r

    @_safe
    def update_apply(self):
        info = update.check()
        if info.get('state') != 'available':
            return info

        def go(job):
            part = update.download(info['asset'], job)
            job.stage = 'Restarting with the new version'
            out = update.apply(part)
            if out.get('state') == 'restarting':
                threading.Timer(1.0, lambda: self._window.destroy()).start()
            return out
        return self._run('update', go)


def run(studio_only=False, debug=False):
    api = Api()
    ui = paths.bundle_dir() / 'ui' / 'index.html'
    i = paths.current_install()
    if studio_only and i and studio.state()['installed']:
        url = studio.start(i)
        api._window = webview.create_window('Rinkmastered Studio', url, width=1400, height=900, min_size=(900, 600))
    else:
        api._want_studio = studio_only
        api._window = webview.create_window(TITLE, str(ui), js_api=api, width=1120, height=720, min_size=(860, 600),
                                            background_color='#050a12')
    webview.start(debug=debug, private_mode=False, gui='qt' if sys.platform.startswith('linux') else None)
