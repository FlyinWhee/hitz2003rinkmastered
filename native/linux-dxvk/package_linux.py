"""Make the Linux test package from the cross-built game (build_linux.py --link first).

    python native/linux-dxvk/package_linux.py [--cache DIR] [--sdk DIR]

Writes native/linux-dxvk/build/dist/rinkmastered-linux-test.tar.gz, made on Windows with the
Unix file modes set in the archive (the program and run.sh executable):

    rinkmastered-linux-test/
      nhl_hitz_2003            the game (looks for its libraries in lib/)
      lib/                     DXVK-native's d3d11 and dxgi
      shadercache-seed/        compiled shaders from a Windows run (same keys on both systems)
      run.sh                   checks what is needed, seeds the shader cache, starts the game
      README-TEST.txt          what to copy in and what to report

No game data is packaged: the tester copies game_files/ from their own install.
"""
import argparse
import io
import os
import sys
import tarfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, '..', '..'))
NAME = 'rinkmastered-linux-test'

RUN_SH = r'''#!/bin/sh
# Starts the Linux test build of NHL Hitz 2003 Rinkmastered from this folder.
here="$(cd "$(dirname "$0")" && pwd)"
cd "$here" || exit 1

if [ ! -f game_files/default.xbe ]; then
    echo "game_files/default.xbe is missing."
    echo "Copy the game_files folder (or native/game, renamed game_files) from your Windows install here."
    exit 1
fi

missing=""
have_lib() { ldconfig -p 2>/dev/null | grep -q "$1" || [ -e "/usr/lib64/$1" ] || [ -e "/usr/lib/$1" ] \
             || [ -e "/usr/lib/x86_64-linux-gnu/$1" ]; }
have_lib libSDL3.so.0 || missing="$missing SDL3"
have_lib libvulkan.so.1 || missing="$missing vulkan-loader"
if [ -n "$missing" ]; then
    echo "Missing system libraries:$missing"
    echo "On Bazzite / Fedora:  rpm-ostree install SDL3 (then reboot), or run this in a distrobox."
    exit 1
fi
have_lib libvkd3d-utils.so.1 || echo "Note: vkd3d not found; shaders missing from the cache cannot be compiled (the log says [D3DC])."

data="${XDG_DATA_HOME:-$HOME/.local/share}/NHLHitz2003"
mkdir -p "$data/shadercache"
# seed once: never overwrite what the game has stored itself
for f in shadercache-seed/*; do
    [ -e "$data/shadercache/$(basename "$f")" ] || cp "$f" "$data/shadercache/"
done

log="$data/last_run.log"
[ -f "$log" ] && mv -f "$log" "$data/last_run.prev.log"
echo "Log: $log"
./nhl_hitz_2003 "$@" 2>&1 | tee "$log"
'''

README = '''NHL Hitz 2003 Rinkmastered - Linux test build ({date})
=============================================================

This is the first native Linux build (DXVK-native + SDL3). It has never been run: it was
cross-compiled on Windows. Expect it to fail somewhere; the log is what helps.

1. Unpack this folder anywhere in your home (e.g. ~/Games/rinkmastered-linux-test).
2. Copy your game data in, as a folder named game_files next to run.sh:
   from the Windows checkout that is nhlhitz2003recomp/native/game (rename it game_files).
3. In a terminal in this folder:   ./run.sh
   Optional for the first try:     RECOMP_AUDIO_MUTE=1 ./run.sh   (rules out the audio path)
4. Send back ~/.local/share/NHLHitz2003/last_run.log (and last_run.prev.log for the run
   before), and say how far it got: crashed at once / window opened black / splash / menus.

Needed on the system: SDL3 and the Vulkan loader (Bazzite has Vulkan; SDL3 may need
`rpm-ostree install SDL3` or a distrobox). Optional: vkd3d (libvkd3d-utils.so.1) compiles
shaders the seeded cache does not have.

Saves and settings go to ~/.local/share/NHLHitz2003, not to your Windows install.
'''


def add_bytes(tar, name, data, mode):
    info = tarfile.TarInfo(name)
    info.size = len(data)
    info.mode = mode
    info.mtime = int(time.time())
    tar.addfile(info, io.BytesIO(data))


def add_file(tar, name, path, mode):
    with open(path, 'rb') as f:
        add_bytes(tar, name, f.read(), mode)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--cache', default=os.path.join(REPO, 'native', 'build', 'Release', 'shadercache'),
                    help='compiled shader cache to seed from (a Windows run\'s)')
    ap.add_argument('--sdk', default=os.path.normpath(os.path.join(REPO, '..', 'linux-sdk')))
    a = ap.parse_args()

    exe = os.path.join(HERE, 'build', 'nhl_hitz_2003')
    if not os.path.isfile(exe):
        sys.exit('no build: run build_linux.py --link first')
    libs = os.path.join(a.sdk, 'dxvk', 'usr', 'lib')
    out_dir = os.path.join(HERE, 'build', 'dist')
    os.makedirs(out_dir, exist_ok=True)
    out = os.path.join(out_dir, NAME + '.tar.gz')

    seeds = []
    if os.path.isdir(a.cache):
        seeds = sorted(n for n in os.listdir(a.cache) if n.endswith('.bin'))
    with tarfile.open(out, 'w:gz') as tar:
        add_file(tar, NAME + '/nhl_hitz_2003', exe, 0o755)
        for so in ('libdxvk_d3d11.so.0', 'libdxvk_dxgi.so.0'):
            add_file(tar, NAME + '/lib/' + so, os.path.join(libs, so), 0o755)
        for n in seeds:
            add_file(tar, NAME + '/shadercache-seed/' + n, os.path.join(a.cache, n), 0o644)
        add_bytes(tar, NAME + '/run.sh', RUN_SH.encode().replace(b'\r\n', b'\n'), 0o755)
        add_bytes(tar, NAME + '/README-TEST.txt',
                  README.format(date=time.strftime('%Y-%m-%d')).encode(), 0o644)
    print('package: %s (%d KB, %d cached shaders)' % (out, os.path.getsize(out) // 1024, len(seeds)))


if __name__ == '__main__':
    main()
