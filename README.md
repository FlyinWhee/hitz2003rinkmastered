<p align="center">
  <a href="https://rinkmastered.net"><img src="https://rinkmastered.net/media/lockup_v1_frost.webp" alt="NHL Hitz 2003 Rinkmastered" width="440"></a>
</p>

<p align="center"><b>A free, unofficial fan remaster of NHL Hitz 2003 for Windows, Linux and Steam Deck.</b></p>

<p align="center">
  <a href="https://rinkmastered.net">Website</a> ·
  <a href="https://rinkmastered.net/improvements">Everything that changed</a> ·
  <a href="https://rinkmastered.net/install">Setup guide</a> ·
  <a href="https://github.com/FlyinWhee/hitz2003rinkmastered/issues">Report a problem</a>
</p>

![Rinkmastered gameplay](https://rinkmastered.net/media/hero_poster.webp)

> **Coming soon.** Version 1.0 is not out yet. The downloads will be on the
> [website](https://rinkmastered.net/install) and under Releases here.

## What it is

The skating, hitting and rules are the 2003 game's own. Everything around them is brought up to date:

- **Widescreen**, at up to 5× the original resolution
- **3 on 3 with six players** on the couch, and any modern controller
- **Autosave** for seasons, tourneys, franchise and settings
- **New light, shadows and ice**, each one optional. One switch brings the 2003 picture back.
- **Mods**: rosters, teams, uniforms, faces, menus and sound, added from the app

The Studio, the mod editor, comes later as a free download inside the app.

## What you need

- **Your own copy of the game**: NHL Hitz 2003 for the original Xbox, USA release, as a disc image (`.iso`, `.xiso`) or an
  extracted disc. Other versions do not work.
- Windows 10 or 11, SteamOS 3, or a 64-bit Linux with Vulkan
- About 3.5 GB free during setup

**No game files are in this project or its downloads.** The app reads your disc and builds the game from it, on your computer.

## How it works

Rinkmastered is a static recompilation, not an emulator. During setup, the app translates the program on your disc into C,
adds the project's own renderer, input, saves and menus, and compiles the result into a normal PC program. It does this once.

## For developers

| Start here | For |
|---|---|
| [docs/DEVELOPING.md](docs/DEVELOPING.md) | Building, running, testing and debugging on Windows |
| [docs/LINUX.md](docs/LINUX.md) | The Linux side |
| [docs/ENHANCEMENTS.md](docs/ENHANCEMENTS.md) | Every change to the game, and where its code is |
| [docs/MOD_FORMATS.md](docs/MOD_FORMATS.md) | What a mod can contain |
| [tool/README.md](tool/README.md) | The Rinkmastered app |

You need your own disc to build, too.

## Found a bug?

[Open an issue](https://github.com/FlyinWhee/hitz2003rinkmastered/issues) and say what you were doing and which system you play on.
Attach `last_run.log` from the `NHLHitz2003` folder in your install; it covers your last session. Please do not attach game files.

## Credits

- [nhlhitz2003recomp](https://github.com/dalves408/nhlhitz2003recomp) by dalves408: the recompilation of the game that this
  project started from
- [xboxrecomp](tools/xboxrecomp) by sp00nz: the recompilation toolkit, with sound code from [xemu](https://github.com/xemu-project/xemu)
- [SDL](https://libsdl.org), [DXVK](https://github.com/doitsujin/dxvk), [Zig](https://ziglang.org), [xxHash](https://github.com/Cyan4973/xxHash),
  [stb](https://github.com/nothings/stb), [pl_mpeg](https://github.com/phoboslab/pl_mpeg) and [Kenney's input prompts](https://kenney.nl)
- The people at Midway and Black Box who made the game in the first place

Third-party code keeps its own licence, found beside it.

## Legal

A fan project, made for fun and not for profit. It is not affiliated with, endorsed or sponsored by the NHL, the NHLPA, Midway
Games or Warner Bros. Games. NHL Hitz is a trademark of its owners. You need a legitimately owned copy of the game.
