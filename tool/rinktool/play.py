"""Starting the game from an install, and waiting for it (so Steam sees it running the whole time)."""
import os
import subprocess
import time

from . import paths
from .install import copy_shader_seed, prebuilt


def command(install):
    exe = paths.player(install)
    if not exe.is_file():
        raise FileNotFoundError('The game is not set up in ' + str(install))
    env = dict(os.environ)
    env.pop('NHLHITZ_BASE', None)
    env.pop('NHLHITZ_GAME', None)
    for k in [k for k in env if k.startswith(('_MEI', '_PYI'))]:
        env.pop(k)       # the game finds its folder through game/data-dir.txt
    if not paths.WINDOWS:
        # the app's library path stays in it: this is what the user's PC played with, from Steam too (2026-12-14).
        # Without it (2026-12-16) the game closed at once from Steam: do not change it untested there
        gd = str(paths.game_dir(install))
        env['LD_LIBRARY_PATH'] = gd + (':' + env['LD_LIBRARY_PATH'] if env.get('LD_LIBRARY_PATH') else '')
    return [str(exe)], str(paths.game_dir(install)), env


def start(install):
    cmd, cwd, env = command(install)
    if not paths.WINDOWS and not prebuilt():      # an install made before the app carried the shaders gets them here
        copy_shader_seed(install)
    if paths.WINDOWS:
        return subprocess.Popen(cmd, cwd=cwd, env=env)
    log = paths.data_dir(install) / 'launch.log'      # what the system says when the game cannot even start
    log.parent.mkdir(parents=True, exist_ok=True)
    with open(log, 'w', encoding='utf-8') as f:
        f.write(time.strftime('%Y-%m-%d %H:%M:%S ') + ' '.join(cmd) + '\n')
        for k in sorted(env):
            if k.startswith(('LD_', 'SDL_', 'DXVK_', 'VK_', 'XDG_SESSION_TYPE', 'DISPLAY', 'WAYLAND_DISPLAY', 'GAMESCOPE', 'SteamGameId')):
                f.write('%s=%s\n' % (k, env[k]))
        f.flush()
        return subprocess.Popen(cmd, cwd=cwd, env=env, stdout=f, stderr=f)


def play_and_wait(install):
    t = time.time()
    code = start(install).wait()
    if not paths.WINDOWS:
        with open(paths.data_dir(install) / 'launch.log', 'a', encoding='utf-8') as f:
            f.write('ended after %d s, code %d\n' % (time.time() - t, code))
    return code


def running():
    try:
        if paths.WINDOWS:
            o = subprocess.run(['tasklist', '/FI', 'IMAGENAME eq ' + paths.PLAYER_EXE, '/NH'], capture_output=True,
                               text=True, creationflags=0x08000000).stdout
            return paths.PLAYER_EXE.lower() in o.lower()
        return bool(subprocess.run(['pgrep', '-x', paths.PLAYER_EXE], capture_output=True, text=True).stdout.strip())
    except OSError:
        return False


def open_folder(path):
    path = str(path)
    if paths.WINDOWS:
        os.startfile(path)       # noqa: S606
    else:
        subprocess.Popen(['xdg-open', path], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
