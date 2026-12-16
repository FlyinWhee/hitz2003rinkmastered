"""Starting the game from an install, and waiting for it (so Steam sees it running the whole time)."""
import os
import subprocess

from . import paths
from .install import copy_shader_seed, prebuilt


def command(install):
    exe = paths.player(install)
    if not exe.is_file():
        raise FileNotFoundError('The game is not set up in ' + str(install))
    env = paths.child_env()      # never the packaged app's own libraries: the game uses the system's
    env.pop('NHLHITZ_BASE', None)      # the game finds its folder through game/data-dir.txt
    env.pop('NHLHITZ_GAME', None)
    if not paths.WINDOWS:
        gd = str(paths.game_dir(install))
        env['LD_LIBRARY_PATH'] = gd + (':' + env['LD_LIBRARY_PATH'] if env.get('LD_LIBRARY_PATH') else '')
    return [str(exe)], str(paths.game_dir(install)), env


def start(install):
    cmd, cwd, env = command(install)
    if not paths.WINDOWS and not prebuilt():      # an install made before the app carried the shaders gets them here
        copy_shader_seed(install)
    return subprocess.Popen(cmd, cwd=cwd, env=env)


def play_and_wait(install):
    return start(install).wait()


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
