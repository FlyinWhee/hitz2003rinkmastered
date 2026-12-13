"""Mods: the install's NHLHitz2003/mods folder, the same one the game and the Studio use.

A mod stays a plain folder anyone can open and edit. The tool only adds a package (.hitzmod) by copying
it in and unpacking it the way the game does (the Studio's modpkg), switches the active mod in
settings.ini ([mods] active, also switchable in game: RINKMASTERED OPTIONS > MODS...), and removes one by
moving it aside (mods-removed/), never deleting it.
"""
import configparser
import shutil
import time
from pathlib import Path

from . import paths, studio


def _ini(install):
    cp = configparser.ConfigParser(interpolation=None)
    cp.optionxform = str
    cp.read(paths.settings_ini(install), encoding='utf-8')
    return cp


def active(install):
    return _ini(install).get('mods', 'active', fallback='')


def set_active(install, mod_id):
    if mod_id and not (paths.mods_dir(install) / mod_id).is_dir():
        raise ValueError('No such mod: ' + mod_id)
    cp = _ini(install)
    if not cp.has_section('mods'):
        cp.add_section('mods')
    cp.set('mods', 'active', mod_id)
    paths.settings_ini(install).parent.mkdir(parents=True, exist_ok=True)
    with open(paths.settings_ini(install), 'w', encoding='utf-8') as fh:
        cp.write(fh, space_around_delimiters=False)


def _info(folder):
    cp = configparser.ConfigParser(interpolation=None)
    try:
        cp.read(folder / 'mod.ini', encoding='utf-8')
    except (configparser.Error, OSError):
        pass
    g = lambda k: cp.get('mod', k, fallback='').strip()      # noqa: E731
    size = 0
    files = 0
    for f in folder.rglob('*'):
        if f.is_file():
            files += 1
            size += f.stat().st_size
    return dict(id=folder.name, title=g('title') or g('name') or folder.name, author=g('author'),
                version=g('version'), description=g('description'), files=files, mb=round(size / 1e6, 1))


def listing(install):
    studio.prepare_env(install)
    try:
        studio.modpkg().unpack_drops()          # packages dropped straight into the folder, as the game does
    except Exception:      # noqa: BLE001 -- a broken package must not hide the others
        pass
    d = paths.mods_dir(install)
    d.mkdir(parents=True, exist_ok=True)
    out = [_info(f) for f in sorted(d.iterdir())
           if f.is_dir() and not f.name.endswith(('.unpack', '.old')) and (f / 'mod.ini').is_file()]
    return dict(mods=out, active=active(install), folder=str(d))


def add_package(install, package):
    """unpack a .hitzmod into the mods folder (replacing an older copy of the same mod); returns its id"""
    p = Path(package)
    if p.suffix.lower() != '.hitzmod' or not p.is_file():
        raise ValueError('Choose a .hitzmod package.')
    paths.mods_dir(install).mkdir(parents=True, exist_ok=True)
    studio.prepare_env(install)
    return studio.modpkg().install(p.read_bytes(), p.name, replace=True)


def remove(install, mod_id):
    d = paths.mods_dir(install) / mod_id
    if not d.is_dir() or '/' in mod_id or '\\' in mod_id or '..' in mod_id:
        raise ValueError('No such mod: ' + mod_id)
    bin_ = paths.data_dir(install) / 'mods-removed'
    bin_.mkdir(exist_ok=True)
    shutil.move(str(d), str(bin_ / ('%s-%s' % (mod_id, time.strftime('%Y%m%d-%H%M%S')))))
    for pkg in paths.mods_dir(install).glob('*.hitzmod'):
        try:
            if studio.modpkg()._drop_id(pkg.read_bytes(), str(pkg)) == mod_id:
                shutil.move(str(pkg), str(bin_ / pkg.name))
        except Exception:      # noqa: BLE001
            pass
    if active(install) == mod_id:
        set_active(install, '')
