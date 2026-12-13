# Linux build through DXVK-native (first pass, not yet building)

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
| `check.py` | compile-checks our files for `x86_64-linux-gnu` from Windows with Zig's clang (`pip install ziglang`), no Linux machine needed; prints errors per file |

The SDK lives outside the repo, by default in `../linux-sdk` beside it (`LINUX_SDK` to move it):
`dxvk/usr/include/dxvk` and `dxvk/usr/lib/libdxvk_{d3d11,dxgi}.so.0` from a DXVK-native release,
SDL3 and vkd3d sources.

## State (2026-12-13)

`check.py` errors per file. 0 means the file compiles for Linux (it has not been linked or run):

| File | Errors | What is left |
|---|---|---|
| hitz_autosave, hitz_teams, hitz_pads, hitz_mods, hitz_fe_patch, hitz_menu, hitz_backs, hitz_jersey_patch, hitz_speech_patch, recomp_manual, keyboard, sdl3_pads, hitz_linux.c | 0 | link and run |
| `kernel_path.c` | 10 | **the main decision**: the toolkit's kernel uses `char` host paths on POSIX (`xbox_host_char`, `kernel.h`), our path layer (mods overlay, patches, saves) is written for `WCHAR`. Either the toolkit's kernel takes `WCHAR` paths under `HITZ_LINUX` too (its file calls then go through `CreateFileW`, which `win32_compat.c` has), or our layer gets a `char` version. The first keeps one path layer; it touches toolkit files. Also `OpenProcess` (single-instance check), `FOF_NO_UI` |
| `main.c` | 1+ | include paths for the toolkit headers (`nv2a_state.h`, ...), then the crash handler (`dbghelp`) and the console log redirect |
| `xinput_device.c` | 1+ | the SDL3 pad path is taken; it still includes `xinput.h` for types |
| `hitz_glyphs.c` | 61 | decodes its PNGs with WIC: needs a small PNG decoder (stb_image, or the inflate already in `hitz_mods.c`) |
| `backend_d3d11.c` | 733 | the window and its message loop (`CreateWindowExA`, `wndproc`, placement, fullscreen, monitors) move to SDL3, whose window DXVK-native takes as the HWND; GDI text and the layered overlay window (`CreateDIBSection`, `DrawTextA`, `UpdateLayeredWindow`) need another way to draw (the D3D11 overlay already used in game, or SDL_ttf); WIC texture-pack decoding as above; `D3DCompile` from vkd3d-utils (same signature); PDH, toolhelp and `GetThreadTimes` profiling kept out on Linux |

Rough size of what is left: the renderer's window / overlay move to SDL3 is the largest piece (days),
the path-layer decision next, then the PNG decoder; the rest is small.

## How it will build (planned)

```
python native/linux-dxvk/prepare_sdk.py
cmake -S native -B build-linux -DHITZ_LINUX=ON -DCMAKE_C_FLAGS="-fshort-wchar" \
      -DDXVK_INCLUDE=<sdk>/dxvk-hitz/include -DDXVK_LIB=<sdk>/dxvk/usr/lib
```

The CMake side is not written yet. Either build on the Linux PC in a distrobox (Bazzite has it:
`distrobox create -i ubuntu:22.04`; Ubuntu 22.04's glibc keeps the AppImage running on older systems
too), or cross-compile from Windows with Zig (`-target x86_64-linux-gnu.2.35`, as `check.py` does).

## Testing on the Bazzite PC (when it builds)

1. Copy the AppImage over and run it from a terminal: `./Rinkmastered-x86_64.AppImage`.
2. The game's log is `~/.local/share/NHLHitz2003/last_run.log` unless the tool set a portable folder.
3. `DXVK_HUD=fps,devinfo` shows that DXVK is the renderer; `DXVK_LOG_LEVEL=info` for its log.
4. Check: boot past the splash, the menus wide, a match with the Enhanced preset, a pad hot-plugged,
   then Game Mode through the tool's Add to Steam.

## Why not Proton

Proton runs the Windows build with no work, but on a Deck it needs a compatibility tool forced on the
shortcut (Steam's config edited while Steam is closed), and outside Steam it needs Lutris or Bottles. A
native build is a plain Steam shortcut and a plain AppImage. Proton stays the fallback if this stalls.
