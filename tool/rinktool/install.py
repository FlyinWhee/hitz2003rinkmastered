"""Set up, repair and remove an install (paths.py has the layout).

Setup: check the disc first (nothing is written for a disc that is not the supported one), copy the
player in, import the game's files from the disc into a staging folder, then move it in place, so a
failed or cancelled import never leaves half a game. Saves, settings and mods are never touched here.
"""
import hashlib
import json
import os
import shutil
import sys
import tarfile
import time
from pathlib import Path

from . import disc, paths

VERSION = '1.0.0'


def payload_dir():
    """the player files this tool installs: bundled in a built tool, the release build from source"""
    b = paths.bundle_dir() / 'payload'
    if b.is_dir():
        return b
    root = paths.repo_root()
    if root:
        for cand in (root / 'native' / 'build-release' / 'Release', root / 'native' / 'build-release'):
            if (cand / paths.PLAYER_EXE).is_file():
                return cand
    return None


def prebuilt():
    """a private test build of the app carries the game program; the public app builds it from the disc"""
    d = payload_dir()
    return d is not None and (d / paths.PLAYER_EXE).is_file()


def can_setup():
    return prebuilt() or (paths.bundle_dir() / 'source').is_dir() or paths.repo_root() is not None


PAYLOAD_FILES = ('nhl_hitz_2003.exe', 'SDL3.dll', 'nhl_hitz_2003', 'libSDL3.so.0', 'libdxvk_d3d11.so.0',
                 'libdxvk_dxgi.so.0')
SHADER_SEED = 'shadercache-seed'    # Linux: shaders compiled on Windows (same cache keys), so few compile here


def payload_files(src):
    return [src / f for f in PAYLOAD_FILES if (src / f).is_file()]


def supported():
    return paths.bundle_dir() / 'supported-disc.json'


def check_disc(source, report=lambda text: None):
    """validate a disc image or folder without writing anything; returns its summary"""
    return disc.validate(source, supported(), report)


class Job:
    """progress of a long operation, read by the window while it runs"""
    def __init__(self):
        self.stage, self.done, self.total, self.error, self.finished, self.cancel = '', 0, 0, '', False, False
        self.started = time.time()

    def state(self):
        return dict(stage=self.stage, done=self.done, total=self.total, error=self.error, finished=self.finished,
                    seconds=round(time.time() - self.started))


def copy_player(install, job):
    src = payload_dir()
    if not src:
        raise RuntimeError('This copy of the tool has no game program in it (build the release player first).')
    gd = paths.game_dir(install)
    gd.mkdir(parents=True, exist_ok=True)
    files = payload_files(src)
    if not any(f.name == paths.PLAYER_EXE for f in files):
        raise RuntimeError('The game program is missing from ' + str(src))
    for f in files:
        job.stage = 'Copying the game program (%s)' % f.name
        tmp = gd / (f.name + '.new')
        shutil.copy2(f, tmp)
        os.replace(tmp, gd / f.name)
        if not paths.WINDOWS:
            os.chmod(gd / f.name, 0o755)
    (gd / 'data-dir.txt').write_text('..\n')
    copy_shader_seed(install, src / SHADER_SEED)
    return [f.name for f in files]


def copy_shader_seed(install, seed=None):
    """Linux: the shaders compiled on Windows (our own HLSL, the same cache keys), so few compile here and none
    needs the HLSL compiler a Linux PC may lack; never over what the game has stored itself"""
    (paths.game_dir(install)).mkdir(parents=True, exist_ok=True)
    (paths.game_dir(install) / 'data-dir.txt').write_text('..\n')
    if paths.WINDOWS:
        return
    cache = paths.data_dir(install) / 'shadercache'
    cache.mkdir(parents=True, exist_ok=True)
    if seed is None:      # the public app: one archive in the source snapshot (scripts/shader_seed.py)
        from . import gamebuild
        with tarfile.open(gamebuild.source_root() / 'native' / 'linux-dxvk' / (SHADER_SEED + '.tar.xz')) as t:
            for m in t:
                if m.isfile() and Path(m.name).name == m.name and not (cache / m.name).exists():
                    (cache / m.name).write_bytes(t.extractfile(m).read())
        return
    if not seed.is_dir():
        return
    for f in seed.iterdir():
        if f.is_file() and not (cache / f.name).exists():
            shutil.copy2(f, cache / f.name)


def import_disc(install, source, job):
    gf = paths.game_files(install)
    stage = paths.game_dir(install) / 'game_files.importing'
    if stage.exists():
        shutil.rmtree(stage)

    def copied(done, total, name):
        job.done, job.total, job.stage = done, total, 'Importing the game from your disc: ' + name

    info = disc.validate(source, supported(), lambda t: setattr(job, 'stage', t), destination=stage,
                         copy_progress=copied, cancelled=lambda: job.cancel)
    old = paths.game_dir(install) / 'game_files.old'
    if old.exists():
        shutil.rmtree(old)
    if gf.exists():
        os.replace(gf, old)
    os.replace(stage, gf)
    if old.exists():
        shutil.rmtree(old, ignore_errors=True)
    return info


def game_ok(install):
    """the imported game is whole: every file of the supported disc, the right sizes, the right executable"""
    try:
        disc.validate(paths.game_files(install), supported())
        return True
    except Exception:      # noqa: BLE001
        return False


def setup(install, source, job, copy_tool=True):
    """a new install, or a repair of an existing one (source may be None when the game files are whole)"""
    install = Path(install).expanduser().resolve()
    why = paths.check_install_dir(install)
    if why:
        raise ValueError(why)
    if source:
        job.stage = 'Checking your disc'
        check_disc(source, lambda t: setattr(job, 'stage', t))
    elif not game_ok(install):
        raise ValueError('Choose your NHL Hitz 2003 disc image or game folder.')
    probe = install            # the volume the install goes on: its nearest existing folder (not the path's root:
    while not probe.exists() and probe != probe.parent:       # on Bazzite / SteamOS "/" is the read-only system
        probe = probe.parent                                     # and home is another volume)
    free = shutil.disk_usage(probe).free
    if source and free < 3_500_000_000:      # 2.1 GB of game, and about 1.2 GB of tools and build files until it is built
        raise ValueError('Not enough free space: setup needs about 3.5 GB (the installed game takes about 2.3 GB).')
    install.mkdir(parents=True, exist_ok=True)
    rec = paths.read_record(install)
    paths.write_record(install, rec)      # the folder is ours from here: a setup that stops halfway can run again in it
    # the public app carries no game program: it builds one here from the disc (gamebuild.py); a private test
    # build of the app may still carry a pre-built one (the payload)
    ready = prebuilt()
    player = copy_player(install, job) if ready else None
    info = import_disc(install, source, job) if source else None
    if not ready:
        from . import gamebuild
        player = gamebuild.build(install, job)
        copy_shader_seed(install)
        if paths.frozen():      # a source checkout keeps its build, for the next one
            gamebuild.clean(install, job)
    for sub in ('mods',):
        (paths.data_dir(install) / sub).mkdir(parents=True, exist_ok=True)
    me = paths.self_path()
    if copy_tool and me and me.is_file() and me.parent.resolve() != install:
        job.stage = 'Copying the tool into the install folder'
        dest = install / me.name
        shutil.copy2(me, dest)
        if not paths.WINDOWS:
            os.chmod(dest, 0o755)
        rec['tool'] = dest.name
    rec.update(version=VERSION, player=player, platform=sys.platform, updated=time.strftime('%Y-%m-%d %H:%M'))
    if not ready:
        rec['game_source'] = gamebuild.game_source_id()      # what this game was built from (rebuild_needed)
    if info:
        rec['disc'] = dict(kind=info['kind'], files=info['files'])
    paths.write_record(install, rec)
    paths.remember_install(install)
    job.stage = 'Ready to play'
    return rec


def uninstall(install, keep_data=True):
    """remove the program and the imported game; the NHLHitz2003 folder (saves, settings, mods) stays unless asked"""
    install = Path(install)
    if not (install / paths.RECORD).is_file():
        raise ValueError('That folder is not a Rinkmastered install.')
    shutil.rmtree(paths.game_dir(install), ignore_errors=True)
    shutil.rmtree(install / 'build', ignore_errors=True)
    shutil.rmtree(paths.tool_home() / 'toolchain', ignore_errors=True)      # the downloaded build tools
    (paths.tool_home() / 'lockup.png').unlink(missing_ok=True)               # the app's logo, made from the game files
    (install / paths.RECORD).unlink(missing_ok=True)
    if not keep_data:
        shutil.rmtree(paths.data_dir(install), ignore_errors=True)
    try:
        if paths.remembered_install() == install:
            (paths.tool_home() / 'location.json').unlink()
    except OSError:
        pass


def sha256(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            h.update(block)
    return h.hexdigest()


def rebuild_needed(install):
    """the public app, updated: the game in place was built from other source than this app carries. The app asks
    the player before building it again (about 15 minutes); the old game plays meanwhile"""
    if not install or prebuilt() or not paths.player(install).is_file():
        return False
    from . import gamebuild
    try:
        return paths.read_record(install).get('game_source') != gamebuild.game_source_id()
    except Exception:      # noqa: BLE001 -- no snapshot to compare with (a broken app): nothing to offer
        return False


def describe(install):
    if not install:
        return None
    rec = paths.read_record(install)
    return dict(path=str(install), version=rec.get('version', ''), game=paths.player(install).is_file(),
                game_files=paths.game_files(install).is_dir(), steam=rec.get('steam', {}), record=rec)


if __name__ == '__main__':      # python -m rinktool.install <install> <disc>: setup without the window
    j = Job()
    print(json.dumps(setup(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else None, j), indent=1))
