# Linux build through DXVK-native (builds and links; not yet run)

Goal: a native Linux program (shipped as an AppImage by the Rinkmastered tool) that runs our Direct3D 11
renderer unchanged through DXVK-native (D3D11 on Vulkan), so Linux gets every enhancement without a
second renderer to maintain. Upstream's OpenGL Linux build has none of our work and is not the path.

Branch: `linux/dxvk-native`. Nothing here changes the Windows build: every change is behind
`HITZ_LINUX`, which only this build defines.

## What is here

| File | What |
|---|---|
| `include/windows.h` | stand-in for `<windows.h>`: the toolkit's POSIX Win32 layer (`win32_compat.h`) plus DXVK-native's COM types (`windows_base.h`, `unknwn.h`) |
| `include/hitz_linux.h` | forced first include: 16-bit wide strings (built with `-fshort-wchar`, so `wchar_t`, `L"..."` and `WCHAR` are UTF-16 as on Windows), the W file / INI / path / environment / process calls, MSVC CRT names |
| `hitz_linux.c` | their implementations on POSIX: UTF-16 paths to UTF-8 with `\` read as `/`, `FindFirstFileW` on `opendir` + `fnmatch`, an INI reader / writer for `settings.ini` and `mod.ini`, `LOCALAPPDATA` = `$XDG_DATA_HOME` (or `~/.local/share`), MSVC `swprintf` rules (`%s` is wide) |
| `include/*.h` (others) | empty stand-ins for Windows-only headers; what is used from them is in `hitz_linux.h` or kept out with `#ifndef HITZ_LINUX` |
| `prepare_sdk.py` | copies DXVK-native's headers to `<sdk>/dxvk-hitz/include`, with the few Win32 structs the toolkit also defines (POINT, RECT, SIZE, LARGE_INTEGER, GUID, ...) left to the toolkit |
| `check.py` | compile-checks single files for `x86_64-linux-gnu` from Windows with Zig's clang (`pip install ziglang`), no Linux machine needed; prints errors per file |
| `include/hitz_linux_win.h`, `hitz_linux_win.c` | the renderer's window, message, GDI and system calls over SDL3. The main window's HWND is its `SDL_Window*` (DXVK's SDL3 WSI, `DXVK_WSI_DRIVER=SDL3`); the layered overlay windows (quit / settings) keep their pixels and the renderer draws them over the frame |
| `gen_overrides.py` | patched build copies of a few toolkit files in `gen/` (UTF-16 host paths as on Windows, the Win32 file side, no message-pump stubs); the `tools/xboxrecomp` submodule is never edited |
| `apu_sdl3.c` | the audio output contract (`xa2_*`) over an SDL3 audio stream |
| `hitz_linux_d3dc.c` | `D3DCreateBlob`; `D3DCompile` through vkd3d-utils, loaded on first use (optional: the shader cache covers known shaders) |
| `hitz_linux_stubs.c` | the Windows-only framebuffer window and mouse layer, as no-ops |
| `build_linux.py` | cross-builds everything from Windows (toolkit, the 82 generated files, our files); rebuilds an object when its source, a header it read, or a flag changes |
| `link_linux.py` | archives the toolkit, links against DXVK-native and SDL3 (an SDL3 stub `.so` with the real soname stands in at link time) |
| `package_linux.py` | the test package: the program, DXVK's two libraries, a shader cache seeded from a Windows run, `run.sh`, a README |

The SDK lives outside the repo, by default in `../linux-sdk` beside it (`LINUX_SDK` to move it):
`dxvk/usr/include/dxvk` and `dxvk/usr/lib/libdxvk_{d3d11,dxgi}.so.0` from a DXVK-native release,
SDL3 and vkd3d sources.

## State (2026-12-13)

The whole game cross-compiles (151 files, 0 errors) and links into a Linux x86-64 program that needs
`libdxvk_d3d11.so.0`, `libdxvk_dxgi.so.0` (shipped beside it in `lib/`), `libSDL3.so.0` and glibc 2.35+.
**It has never run.** The Windows build is unaffected (rebuilt and booted to the main menu after the
shared-file changes).

Known risks for the first run:
- vkd3d's HLSL compiler may reject some of our shaders. The package seeds the shader cache with a
  Windows run's compiled shaders (the cache key is the same on both systems), so only shaders that run
  never saw need it.
- Paths: the game sees Windows-style paths (`\`) and they are converted at the file calls; absolute
  Linux paths (`/home/...`) through the emulated kernel are the least checked part.
- The window layer, keyboard mapping and fullscreen are new code with no run behind them.
- Not done: the AppImage, Linux in the Rinkmastered tool, the crash handler (Windows-only).

## Building (from Windows)

```
python native/linux-dxvk/prepare_sdk.py          # once: the SDK headers
python native/linux-dxvk/build_linux.py -O2 -j 14 --link
python native/linux-dxvk/package_linux.py        # -> build/dist/rinkmastered-linux-test.tar.gz
```

`build/` is git-ignored. The release AppImage will be built the same way, or in a distrobox
(`distrobox create -i ubuntu:22.04`) on the Linux PC.

## Testing on the Bazzite PC

1. Unpack `rinkmastered-linux-test.tar.gz` in your home, copy `native/game` from the Windows checkout
   next to `run.sh` as `game_files`.
2. `./run.sh` in a terminal (`RECOMP_AUDIO_MUTE=1 ./run.sh` rules the audio out). It checks for SDL3
   and the Vulkan loader, seeds `~/.local/share/NHLHitz2003/shadercache`, and writes the log to
   `~/.local/share/NHLHitz2003/last_run.log`.
3. `DXVK_HUD=fps,devinfo` shows DXVK is the renderer; `DXVK_LOG_LEVEL=info` for its log.
4. Report how far it got (at once / black window / splash / menus) with the log. Later checks: the menus
   wide, a match with the Enhanced preset, a pad hot-plugged, Game Mode through the tool's Add to Steam.

## Why not Proton

Proton runs the Windows build with no work, but on a Deck it needs a compatibility tool forced on the
shortcut (Steam's config edited while Steam is closed), and outside Steam it needs Lutris or Bottles. A
native build is a plain Steam shortcut and a plain AppImage. Proton stays the fallback if this stalls.
