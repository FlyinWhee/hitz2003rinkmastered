# Rinkmastered (the tool)

One program for players: set up NHL Hitz 2003 from your own Xbox disc, play it, manage mods, add it to
Steam, open the Mod Studio, and update. Windows: `Rinkmastered.exe`; Linux / SteamOS / Bazzite:
`Rinkmastered-x86_64.AppImage`. Both are single files; nothing else is installed on the computer.

## What a player does

1. Download the tool and open it (on a Steam Deck: in desktop mode, once).
2. Pick an install folder and the disc (an `.iso` / `.xiso`, or the disc's extracted folder). The tool
   checks the disc against the supported release (`rinktool/supported-disc.json`: file names, sizes and
   the executable's SHA-256; no game data), copies the game program in and imports the game's files.
3. Optionally add a `.hitzmod` (Mods page), then **Add to Steam** (Steam page).
4. Play from Steam or Game Mode. Mods switch in game too: RINKMASTERED OPTIONS > MODS....

## The install (portable)

```
<install>/
  Rinkmastered.exe | Rinkmastered-x86_64.AppImage   the tool (copied in by setup)
  game/                    the game program + data-dir.txt ("..")
    game_files/            imported from the player's disc
  NHLHitz2003/             settings.ini, mods/, SaveData/, patches/, logs: everything the game writes
  rinkmastered.json        the install record
```

`game/data-dir.txt` makes the game keep its folder beside `game/` instead of `%LOCALAPPDATA%`
(`native/src/hitz_home.h`; `NHLHITZ_BASE` overrides it). The Studio, hosted by the tool, gets
`NHLHITZ_BASE` / `NHLHITZ_GAME` for the same folders, so game, Studio and tool share one plain mods
folder. No Flatpak: an AppImage has no sandbox, so the folder is an ordinary folder.

The tool remembers the install in `%LOCALAPPDATA%\Rinkmastered\location.json`
(`~/.local/share/Rinkmastered` on Linux), with its own settings in `tool.json` there.

## Command line

| Command | Does |
|---|---|
| `Rinkmastered` | the window |
| `Rinkmastered --play` | starts the game and waits for it (the Steam shortcut runs this) |
| `Rinkmastered --studio` | the Mod Studio in its own window (the Studio page, when it is not downloaded yet) |
| `Rinkmastered --studio --serve [--port N]` | the Studio without a window, for a browser |
| `Rinkmastered --setup <folder> <disc>` | setup without the window |
| `Rinkmastered --update` | checks the update address and installs a newer version |

From source: `cd tool && ..\.venv\Scripts\python -m rinktool ...`. `RINKMASTERED_INSTALL=<folder>`
points a source run at an install.

## The Studio (an optional download)

The app carries the Studio's own pages and scripts (a few MB), so they always match its version. What they need
to run (Python with numpy, Pillow, OpenCV, MediaPipe) is one pinned pack per system, downloaded from the Studio
page only when the player asks, into `%LOCALAPPDATA%\Rinkmastered\studio\<id>` (`~/.local/share/Rinkmastered`
on Linux), and removable there. The Studio runs as a program of its own (`rinktool/studio.py`) and ends with the
app; its messages go to `studio.log`. Adding and switching mods does not need it.

`scripts/make_studio_pack.py` builds the packs from `scripts/studio_pack.lock.json` (every file pinned by
SHA-256) and writes `rinktool/studio-pack.json`; upload them to the release `studio-<id>`. New packages: change
`WANT`, run it with `lock`, raise `PACK_ID`. `HITZ_STUDIO_ARCHIVE=<file>` tries a pack before it is uploaded.

## Steam

`rinktool/steam.py` writes a non-Steam shortcut (binary `shortcuts.vdf`) into every Steam account on
the computer, with `--play`. Steam rewrites that file when it exits, so the tool closes Steam first
(`steam -shutdown`, after asking) and starts it again. The library artwork (cover, wide cover, banner, logo,
icon) is copied to `config/grid/`; a picture the player set in Steam is kept. The app ships only the project's own
pictures (`tool/art/steamart/`, made by `scripts/make_steam_art.py`: backgrounds cut from `tool/art/steam_bg.jpg`, the RINKMASTERED tab).
`rinktool/steamart.py` reads the HITZ logo from the player's imported game files, puts the tab on it (lockup V1)
and lays it over the backgrounds. To change the backgrounds, replace `steam_bg.jpg` and run the script with `rink`.

## Updates

`rinktool/update.py`. A signed feed (JSON, Ed25519 over the canonical JSON of the feed object) at the
address in `tool.json` `update_feed`. Off until both an address and a release key exist: `UPDATE_KEY`
in `update.py` holds the public half (empty in this first pass). The asset is the tool itself (it
carries the game program): downloaded beside the running one, size and SHA-256 checked, the running
program renamed to `.old`, the new one put in its place and started with `--after-update`, which
copies its game program into `game/` and removes the `.old` file. Saves, settings, mods and the
imported game files are never touched. `update.make_feed()` signs a feed for a release.

## Building

```
.venv\Scripts\python tool\build.py             (Windows: tool\dist\Rinkmastered.exe)
python3 tool/build.py --appimage               (Linux: tool/dist/Rinkmastered-x86_64.AppImage)
```

It needs the release-mode game program first: `native/build-release` (CMake with `-DNHL_RELEASE=ON`)
on Windows; the Linux program is the DXVK-native build (branch `linux/dxvk-native`). PyInstaller bundles
the window (`rinktool/ui`), the Studio's pages and scripts (`scripts/modstudio`, `mods`, `speech`) and the game
program. `--public` leaves the game program out (the app builds it from the player's disc, `rinktool/gamebuild.py`).

## Not yet

- Release key and update address. The swap itself is tested with frozen builds (1.0.0 -> 1.0.1 from a signed local feed: swapped, restarted, game program refreshed, `.old` removed). A windowed build logs to `tool.log` beside location.json.
- The app's own icon (`tool/art/rinkmastered.ico` / `.png`).
- The Linux game program (DXVK-native) and the AppImage build on Linux.
