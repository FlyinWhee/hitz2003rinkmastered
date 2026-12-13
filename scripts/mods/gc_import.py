"""Import a GameCube NHL Hitz 2003 roster mod (e.g. "NHL Hitz Legacy" / "NHL HITZ 20-27") for the recomp.

GameCube mods replace files on the GameCube disc. The front-end databases (FE/*.db) share the
Xbox layout but store multi-byte numbers big-endian; this converts the ones a roster mod changes
to the Xbox's little-endian form and writes them, laid out like the Xbox disc, into

    %LOCALAPPDATA%\\NHLHitz2003\\mods\\<name>\\

which the game reads instead of the disc files while the mod is active (settings.ini
[mods] active=<name>, or RECOMP_MOD=<name>). Each mod keeps separate save data.

    python gc_import.py <mod.zip or extracted folder> <name> [--activate]

The layouts below were inferred with gc_db_layout.py by comparing the mod's files with the Xbox
originals ('h': a 16-bit field to byte-swap; every other byte is copied as is):
  players.db  140-byte records, 16-bit fields at 0 (player id), 52, 54
  equip.db     88-byte records, 16-bit fields at 4, 6
  rosters.db, lines.db   arrays of 16-bit player ids
  teams.db    bytes and text only
Files a roster mod leaves unchanged (schedule, story, records, trivia) are not imported, and
neither are images, sounds or movies (GameCube texture and audio formats differ).
"""
import argparse
import configparser
import os
import sys
import zipfile

SWAP16 = {  # file -> (record size, offsets of 16-bit fields); size 2 with offset 0 = every word
    'players.db': (140, (0, 52, 54)),
    'equip.db': (88, (4, 6)),
    'rosters.db': (2, (0,)),
    'lines.db': (2, (0,)),
}
COPY = ('teams.db',)
EXPECTED_SIZE = {'players.db': 141400, 'equip.db': 22000, 'rosters.db': 8800, 'lines.db': 880, 'teams.db': 23760}


def find_root_files(src):
    """{lower-case name: bytes} for the FE files of the mod's disc root, from a zip or a folder"""
    found = {}
    wanted = set(SWAP16) | set(COPY)
    if zipfile.is_zipfile(src):
        with zipfile.ZipFile(src) as z:
            for info in z.infolist():
                parts = info.filename.replace('\\', '/').split('/')
                if '__MACOSX' in parts or info.is_dir() or len(parts) < 2:
                    continue
                if parts[-2].lower() == 'fe' and parts[-1].lower() in wanted:
                    found.setdefault(parts[-1].lower(), z.read(info))
    else:
        for root, _, files in os.walk(src):
            if os.path.basename(root).lower() != 'fe' or '__MACOSX' in root:
                continue
            for f in files:
                if f.lower() in wanted:
                    with open(os.path.join(root, f), 'rb') as fh:
                        found.setdefault(f.lower(), fh.read())
    return found


def convert(name, data):
    rs, offs = SWAP16[name]
    if len(data) % rs:
        raise ValueError('%s: %d bytes is not a whole number of %d-byte records' % (name, len(data), rs))
    out = bytearray(data)
    for base in range(0, len(data), rs):
        for off in offs:
            out[base + off], out[base + off + 1] = data[base + off + 1], data[base + off]
    return bytes(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('source', help='the GameCube mod: a .zip or an extracted folder')
    ap.add_argument('name', help='mod name (folder under %%LOCALAPPDATA%%\\NHLHitz2003\\mods)')
    ap.add_argument('--activate', action='store_true', help='make it the active mod in settings.ini')
    a = ap.parse_args()
    if any(c in a.name for c in '\\/:*?"<>|') or '..' in a.name:
        sys.exit('mod name must be a plain folder name')
    base = os.path.join((os.environ.get('NHLHITZ_BASE') or os.environ['LOCALAPPDATA']), 'NHLHitz2003')
    dest = os.path.join(base, 'mods', a.name, 'FE')

    files = find_root_files(a.source)
    if 'players.db' not in files:
        sys.exit('no FE/players.db found in %s: is this a GameCube disc-root mod?' % a.source)
    os.makedirs(dest, exist_ok=True)
    for name, data in sorted(files.items()):
        if EXPECTED_SIZE.get(name) and len(data) != EXPECTED_SIZE[name]:
            print('  skip %s: %d bytes, the game expects %d' % (name, len(data), EXPECTED_SIZE[name]))
            continue
        out = convert(name, data) if name in SWAP16 else data
        with open(os.path.join(dest, name), 'wb') as fh:
            fh.write(out)
        print('  %-11s %s' % (name, 'converted' if name in SWAP16 else 'copied'))

    if a.activate:
        ini = os.path.join(base, 'settings.ini')
        cp = configparser.ConfigParser()
        cp.optionxform = str
        cp.read(ini)
        if not cp.has_section('mods'):
            cp.add_section('mods')
        cp.set('mods', 'active', a.name)
        with open(ini, 'w') as fh:
            cp.write(fh, space_around_delimiters=False)
        print('active mod: %s' % a.name)
    print('installed to %s' % os.path.dirname(dest))


if __name__ == '__main__':
    main()
