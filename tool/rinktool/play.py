"""Starting the game from an install, and waiting for it (so Steam sees it running the whole time)."""
import os
import subprocess

from . import paths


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
        gd = str(paths.game_dir(install))
        env['LD_LIBRARY_PATH'] = gd + (':' + env['LD_LIBRARY_PATH'] if env.get('LD_LIBRARY_PATH') else '')
    return [str(exe)], str(paths.game_dir(install)), env


def start(install):
    cmd, cwd, env = command(install)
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
