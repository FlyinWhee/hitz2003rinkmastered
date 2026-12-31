# Developing on this fork

How to build, test, debug and change the enhancements. What the features are and where they live
is in [ENHANCEMENTS.md](ENHANCEMENTS.md); read that first. Keeping these docs current is covered
at the end ("Keeping the docs current").

## Setup (Windows)

- Tools: VS 2022 Build Tools (C++), CMake (`C:\Program Files\CMake\bin`), Python 3.12 with the
  repo venv `.venv` (capstone). fxc for checking shaders:
  `C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64\fxc.exe`.
- Game data: the extracted disc lives in `extracted/`, with junction `native/game` -> `extracted`;
  `game_files/default.xbe` must be the USA retail XBE.
- First `prepare.py` run on a fresh checkout fails because it reads
  `game_files/default_analysis.json` before the parse stage: run the xbe parser once through
  `scripts/tool_runner.py` (tools/xboxrecomp), then `prepare.py`.
- Nothing else to run: the game builds its menu patches itself on first launch (see
  ENHANCEMENTS.md, "The front end"). Keep it that way: anything the game needs at run time is
  made by the exe, not by a script or a launcher, so `play.bat`, the exe and any shortcut behave
  the same.

## Build and run

| What | Command |
|---|---|
| Build and play | `play.bat` (configures once, builds Release, starts the game from `native/`) |
| Build only | `play.bat --build-only`, or `cmake --build native\build --config Release --target nhl_hitz_2003_recomp` |
| After adding/removing a `sub_XXXXXXXX_enter` hook | `.venv\Scripts\python scripts\prepare.py --from-stage recompile` (~2.5 min), then build |
| original 4-player code (no 6-player patches) | `set HITZ_PLAYERS8=0` then `prepare.py --from-stage recompile` and build; the default build has them (docs/SIX_PLAYER.md) |
| List / check the XBE patches | `.venv\Scripts\python scripts\xbe_patches.py` (writes `analysis/patched/default.xbe`) |
| Mod Studio | `modstudio.bat` (its Logos tab renders SVGs with `resvg-py`: `.venv\Scripts\python -m pip install resvg-py`) |
| Team logos into a mod, without the Studio | `.venv\Scripts\python scripts\modstudio\logos.py <mod> [slots]` |
| Team uniforms into a mod | `.venv\Scripts\python scripts\modstudio\jerseys.py <mod> [NHL abbrs] [--refresh-base]` |

- **XBE patches**: the recompile stage reads `analysis/patched/default.xbe`, a copy of the game
  with the operand changes listed in `scripts/xbe_patches.py` (each checks the original value).
  Changing a patch means `prepare.py --from-stage recompile` again. Same-size changes only.
- **Close the game before building** — the exe is locked while it runs.
- The executable runs from `native/` (it loads `game\default.xbe` relative to it).
- Only the renderer files (`backend_d3d11.c`, `hitz_menu.c`) are in the `hitz_renderer` object
  library; overrides and `recomp_manual.c` rebuild with the game target. Generated code
  (`native/src/recomp/gen/`) is never edited by hand.
- HLSL lives in C string literals: `k_hlsl_post`, `k_hlsl_ao` (backend_d3d11.c) and
  `k_hlsl_rc` (d3d11_rc_hlsl.h). Shader compile errors only show at run time in last_run.log,
  so compile the source with fxc first (extract the literal, `fxc /T ps_5_0 /E <entry>`). Avoid
  HLSL keywords as names (`line`, `point`, `sample`).

## settings.ini reference

`%LOCALAPPDATA%\NHLHitz2003\settings.ini`. The in-game menus write it; defaults in parentheses.

| Key | Values |
|---|---|
| `[display] resolution_scale` | 0 Auto (default: the display's lines, at most 1080), 1-5 = 1x-5x internal resolution |
| `[display] widescreen` | 0 off, 1 auto (default: 16:9 or 16:10, the widest that fits the display), 2 16:9, 3 16:10 (21:9 dropped; an old 4 reads as auto) |
| `[display] fullscreen` | 1 (default) / 0 windowed |
| `[display] stretch` | 0 (default) / 1 stretch 4:3 to the window |
| `[controls] vibration1`..`vibration8` | 1 (default) / 0: the rumble the game asks for is dropped for that pad (the controls screen's VIBRATION) |
| `[controls] pad1`..`pad8` | remapped buttons per pad: eight digits, digit i = the button the game sees for physical button i (0 A, 1 B, 2 X, 3 Y, 4 Black/LB, 5 White/RB, 6 LT, 7 RT); default `01234567`. Applied only while a match is played (the match update ran in the last 100 ms), never in menus or the pause menu (`hitz_pads.c` `controls_apply`) |
| `[debug] bug_reports` | the tester keys for this install: 1 on, 0 off; unset: on in developer and test builds (`HITZ_TEST_BUILD`: the app's RC / preview builds, docs/RELEASING.md), off in a release. On: F12 saves a bug report (below) and keeps the last 5 seconds of frames for it (150, every other frame, at most 540 lines tall: about 300 MB of video memory at 16:9), Ctrl+F12 / Ctrl+Shift+F12 take website captures. The environment `RINKMASTERED_BUG_REPORTS=1` / `0` (Steam launch options on Linux: `RINKMASTERED_BUG_REPORTS=1 %command%`) and `--bug-reports` on the game's command line override it; the log says which decided (`[REPORT] bug reports (F12) on: ...`; `backend_d3d11.c` `dev_keys`). No menu row |
| `[clips] enabled`, `[clips] keys`, `[clips] seconds`, `[clips] height`, `[clips] compare_seconds`, `[clips] compare_speed`, `[clips] tour_seconds`, `[clips] tour_settle_ms` | the clip capture (F9, below): on now (F9 / Ctrl+Shift+F9 write it); its keys without the tester keys (0); length of a saved clip, 5-20 (20); most lines of a clip's picture (1080); the longest Original / Enhanced render (12) and its speed in percent, under 100 = slow motion with real in-between frames (100); a jersey take's length (3) and the tour's wait before each (2200). No menu rows |
| `[display] pad_notes` | 1 (default): a note at the bottom right when a controller joins (its number); 0 none |
| `[display] quality_low` | 0 (default) / 1: the quality PRESENTATION > Enhanced was last set to (QUALITY Low), kept so switching back to Enhanced from Original keeps it |
| `[display] hud_edges` | 1 (default) HUD at the screen edges in wide matches / 0 HUD in the 4:3 middle (`RECOMP_WS_TRACE` logs the `[WS] hud cluster` decisions) |
| `[display] wipes` | REPLAY TRANSITIONS in CUSTOMIZE...: 1 (default) the game's masked transitions (ice shards, iris; between replay shots) cut the old picture away, as on the PS2 / 2 a quarter-second crossfade in their place / 0: the picture freezes for half a second, then cuts (`wipe_state`) |
| `[display] wide_menus` | 1 (default) the menu screens laid out for a wide screen (every screen with the arc backdrop) / 0 every menu a pillarboxed 4:3 picture; no menu row yet |
| `[display] model_detail` | 1 (default) players, goalies and fans always drawn with their full model / 0 the game's swaps by size on screen (MODEL DETAIL in CUSTOMIZE...; the Original presentation sets 0) |
| `[display] portraits` | 1 (default) player portraits at their true shape / 0 the game's squeezed boxes (PLAYER PORTRAITS in CUSTOMIZE...; the Original presentation sets 0). The menus are patched at start-up, so a change shows at the next launch |
| `[display] sleeve_numbers` | 1 (default) the mod teams' sleeve numbers shown / 0 hidden (SLEEVE NUMBERS in CUSTOMIZE...; the Original presentation sets 0) |
| `[saves] skip_trivia` | 0 (default) / 1: no trivia question after a match (the settings are still saved then; SKIP TRIVIA) |
| `[teams] nhl` (a mod's `mod.ini`, not settings.ini) | team slots beyond 0-29 that hold NHL teams (the NHL import: `50,54` for Vegas, Seattle); Choose Teams lists them with the league (`hitz_teams.c`) |
| `[teams] order` (a mod's `mod.ini`) | the NHL teams' order in Choose Teams (the import writes them by city) |
| `[teams] season` (a mod's `mod.ini`) | the year its season starts in, for the season's dates and calendar (the Studio writes the import's; none: the game's 2002) |
| `[display] frame_rate` | cap in Hz: 30, 60 (default), 120, 144, 240, 0 uncapped (breaks the game's screen timers) |
| `[display] vsync` | 1 (default) / 0 |
| `[display] msaa` | 1, 2 (default), 4, 8 |
| `[display] anisotropy` | 1 off, 2 (default), 4, 8, 16 |
| `[post] fxaa` | 1 (default) / 0 |
| `[post] sharpen` | 0 off, 1 low (default), 2 medium, 3 high |
| `[post] color` | 0 original (default) / 1 vivid |
| `[post] ssao` | 0 off, 1 low (default), 2 high |
| `[post] bloom` | 1 / 0 (default) |
| `[post] haze` | 1 (default) / 0 |
| `[post] sheen` | 1 (default) / 0 |
| `[post] scratches` | 1 (default) / 0: the scratched-ice base (marks and frost; the sheet turns a cooler white) |
| `[post] reflections` | 0 sharp (original), 1 soft, 2 softer, 3 realistic (the code's "contact": sharp at the skates, gone by the knees, like the PS2 version), 4 modern (default: sharp at the skates, then Soft's full reflection, players, boards and glass) |
| `[post] wear` | 1 (default): what the skaters do to the ice live: brief cuts behind the skates, snow from hard stops, scuffed creases, and more wear where play has been; 0 off. (The ageing over a period is `[post] scratches`; both start fresh at each intermission.) |
| `[ice] mode` | 0 (default) / 1 old experimental enhanced ice |
| `[startup] skip_intro_movie` | 0 (default) / 1: no intro movie, the game's or a mod's: the intro screen is held black and silent while the game is told to skip it (`hitz_movie.c`; SKIP INTRO MOVIE in CUSTOMIZE...; not part of the presets) |
| `[startup] fast_intro` | 1 fast-forwards the boot screens (x6); 2 (default) skip: x12, hidden (black), the Midway and Black Box logo movies skipped, straight to the intro movie; 0 off |
| `[textures] enabled` | upstream hi-res texture pack switch (plus per-category keys) |
| `[input] native_pads` | 1 native controllers (default), 0 through the emulated USB |
| `[input] backend` | sdl (default: SDL3, up to 8 controllers) / xinput (4) |
| `[input] join` | 1 (default): a controller gets a player slot on its first button press (not a stick), which is not passed on; 0: on connect (SDL3 only) |
| `[input] players` | 6 (default, 3v3) / 4 (the original game) / up to 8: controllers past it never connect |
| `[mods] active` | mod folder name under `%LOCALAPPDATA%\NHLHitz2003\mods`, empty = none |
| `[mods_off] <mod folder>` | the parts of that mod the player switched off, comma separated: `title`, `menus` (MODS..., A on the mod in play; read at start-up) |
| `[keys] ...` | upstream keyboard remapping (`keyboard.c`) |

Planned: presets (Original / Enhanced / Custom) that set the `[post]` group together.

## Environment variables added by this fork

Upstream's many `RECOMP_*` switches are documented in its own code comments; these are ours.

| Variable | Effect |
|---|---|
| `RECOMP_WIDESCREEN=<0-3>` | overrides `[display] widescreen` |
| `RECOMP_WS_HUD_LOG=<file>` | every 2D piece the wide HUD places, a line each: frame, texture, box, side (0 middle, else the edge); a panel whose side changes while it moves is a jump on screen |
| `RECOMP_WS_TRACE=<file>` | when the file appears, the next frame's draws are logged once (`[DLOG]`) |
| `RECOMP_FAST_INTRO=<factor>` | boot fast-forward clock factor (0/1 off) |
| `RECOMP_NATIVE_PADS=0/1` | overrides `[input] native_pads` |
| `RECOMP_INPUT_BACKEND=sdl/xinput` | overrides `[input] backend` |
| `RECOMP_PAD_JOIN=0/1` | overrides `[input] join` |
| `RECOMP_PAD_VIRTUAL=<file>` | test controllers made by SDL (no hardware), driven by the file's lines as they are added: `add <vid> <pid>` (hex; numbered from 1), `down`/`up <n> <button>` (SDL_GamepadButton: 0 A, 1 B, 2 X, 3 Y, 4 Back, 6 Start, 11-14 D-pad), `axis <n> <axis> <value>` (4 / 5 triggers), `remove <n>` (`sdl3_pads.c` `virt_poll`) |
| `RECOMP_PLAYERS=<n>` | overrides `[input] players` |
| `RECOMP_USB_HOTPLUG=0` | turns controller hot-plug off (on by default) |
| `RECOMP_MENU_AT=<frame>` | opens the settings menu at frame N (scripted testing) |
| `RECOMP_MENU_MODEL=scale,x,y` | wide main menu: the 3D model's size and spot (x, y: fractions of the screen; default 1.25,0.40,0.45; 1,0,0: the 4:3 place) |
| `RECOMP_NEW_CONTROLS=0` | keeps the game's own Options > Controllers screen. By default the recomp's controls screen replaces it: the game keeps the screen's title, navigation and transitions, its content is moved off screen (`hitz_fe_patch.c` `patch_controllers`) and two panels slide in and out with the game's timing (`backend_d3d11.c` `cc_frame` / `cc_input`, drawn by `hm_controls_region`). A then a button remaps (the two swap; the d-pad or 4 s cancels), Y resets, LB help, LT/RT switch pads, the side panel has vibration, apply to all pads, reset. While it is up the game sees only B (`hitz_pads_screen_input`). The old screen's OCTOFRAME bracket stays, drawn transparent (`HG_CLEAR`), as the "screen is up" marker (`cc_watch`): the pause menu shows a preloaded copy with no package load. The same screen is a page of Rinkmastered Options (CONTROLLERS..., `cc_overlay_open` / `cc_overlay_poll`, read with `hitz_pads_raw` since the game is held). `RECOMP_CC_DELAY_IN` / `RECOMP_CC_DELAY_OUT` retune the slide's start frames (measured: 1 and 0) |
| `RECOMP_AUTOSAVE_TEST=<what>` | on the main menu's first message: `settings` saves the settings, `<name>` saves the season in memory as a new file of that name, `over:<name>` overwrites it, `franchise` saves the franchise teams in memory (FRANCHISE.db is loaded at the first main menu anyway), `slots` only logs the taken season / tourney slots (`hitz_autosave.c`; back up `runtime\SaveData` first). Every save logs `[AUTOSAVE] ... saved (state 4, ...)` |
| `RECOMP_SAVE_STACK=1` | for every file opened on the save drive (`U:`), the guest return addresses on the stack (`[SAVESTACK]`), to find the save / load routines (docs/SAVES.md) |
| `RECOMP_CONTROLS_LOG=1` | logs each remapped press during play (`[CONTROLS] pad N: physical i -> game j`) |
| `RECOMP_MATCH_LOG=1` | match-update calls per 30 frames: about 30 while a match is played, 0 when paused (the remap's "in play" test) |
| `RECOMP_FB_DUMP_BURST=<flag file>` | with `RECOMP_FB_DUMP`: when the file appears, the next 90 presented frames are all dumped (screen transitions frame by frame), and screen changes / B presses are logged with their frame numbers |
| `RECOMP_HEAD_VIEW=1` or `=<control file>` | head viewer (debug, `hitz_headview.c`): helmets off, hair shown, and while a head is on screen (Choose Jerseys, a paused match) the view zoomed onto it. Control file, one line, re-read when it changes: `<yaw> <pitch> <zoom> <right> <up> <helmets off 0/1> <head: 0 middle, n = n-th from the left> [<hair flag>]`; keypad 7/9 1/3 +/- 5 0 . do the same live. Turns past ~20 degrees blank the picture (open) |
| `RECOMP_NO_HELMETS=1` | helmets left out and hair shown, without the viewer |
| `RECOMP_MESH_DUMP=<dir>` (+ `RECOMP_MESH_EVERY=<n>`, default 120; `RECOMP_MESH_FRAMES=<n>`, default 30; `RECOMP_MESH_FROM=<flip>`: not before that frame) | every n-th frame, every GPU draw's data (vertex-program constants, attribute layout, indices, raw vertices) and its textures' keys to `<dir>/mesh_<flip>_<n>.bin`, for up to that many frames; read with `scripts/modstudio/meshdump.py`. How the Studio learned the Choose Jerseys skater and helmet (docs/MOD_FORMATS.md). `RECOMP_MESH_ON_CLIP=1`: only while a Ctrl+Shift+F12 clip records (a moment the player drives to; the log gives the clip's first flip); `RECOMP_MESH_KEY=<hex>`: only the draws with a texture of that key (cheap enough to keep playing). Each file ends with the draw's register-combiner state (`Nv2aCombiner`) after the block |
| `RECOMP_SKEL_DUMP=<file>` (+ `RECOMP_SKEL_FROM=<flip>`, `RECOMP_SKEL_FRAMES=<n>`, default 600) | every skinned draw's skeleton, one 1688-byte record per bone-palette change: flip, draw number, index count, fixed-function flag (4 u32), the first texture's key (u64), constants 96..191 (96 float4), the guest's projection and view (32 floats). How the ice wear learned where the skates are |
| **F12** in game, or `RECOMP_BUGCAP_AT=<flip>` | **a bug report for testers**: one zip, `<data>\NHLHitz2003\reports\Rinkmastered-report-<date>-<time>.zip` (~25 MB), written by a worker thread while the game goes on (the autosave disk icon shows meanwhile; a press while one is written is skipped): README.txt (the mod in play, the build; the tester sends a few words with it), `frames\NNN.jpg` the last 5 seconds (`[debug] bug_reports`), `frame.jpg` the press at full size, `ram.bin` (deflated), last_run.log, settings.ini, the mod's mod.ini, the app's rinkmastered.json; the user's name and home folder taken out of the text files (`hitz_report.c`; JPEG and deflate from `third_party/stb_image_write.h`; the frames read back in `backend_d3d11.c` `bugcap_frame` / `tex_read_px`). With `RECOMP_BUGCAP_RING` or `RECOMP_BUGCAP_AT` set (developers), also the old capture folder `bugcap\<date-time>\`: the ref's draws of the last two minutes or so (one per frame: its vertex-program constants, his skeleton), the guest's 64 MB of RAM, the frame, and the next frame's ref draws whole (`mesh_*.bin`). Always on (cheap). For the ref who slides away at faceoffs in some sessions only (2026-12-11): press F12 while it happens; read with `scripts/refcap.py`. `backend_d3d11.c` `bugcap_frame` / `refcap_draw`. With it, `[REF]` lines in the log: the moves he starts (recomp_manual.c, `sub_00064DC0`), his state fields as they change, and when he stops being drawn; `RECOMP_REF_WATCH_OFF=<offset>` traps a field of his from the drop (`xbox_WatchArmVA`, at most 6 `[WATCH]` reports naming the code that writes it; lifted back on the menus) and `RECOMP_REF_FOLLOW=1` logs his position and animation slots for 45 frames after each drop. The slide itself is fixed (see `RECOMP_REF_ZERO`) |
| `RECOMP_BUGCAP_RING=<n>` | developers: the ring keeps every frame (not every other), n of them (up to 600; 300 = 5 seconds) at half size, and F12 also writes them as `ring_<i>_f<flip>.bmp` to `bugcap\<date-time>-ring\`, to catch a one-frame fault with a press soon after it (the ice blink, 2026-12-19). Off by default: n half-size frames stay on the GPU (a 1080-line target: 1.9 MB each; made by GenerateMips on a copy, no shader pass) and F12 stalls while they are written. `scripts/ring_viewer.py` writes a viewer.html into each capture to step through it frame by frame (arrow keys). With it, the ice blink's own check (`[WEAR] flip N: the ice marks were not drawn`, which also lists that frame's and the last frame's 3D textures, `ICE` for the ice) saves the frames by itself, 3 times a run at most (a short hitch). `[WEAR] ... no longer ice` logs an ice texture losing its tag; `[REFL]` logs a frame with no camera from the ice draw or the guest (the last good one is used) and a frame where CONTACT reflections fall back to the full ones (which part was missing: camera, bare-ice copy, blur, depth; it also starts an automatic capture, 3 a run); `[WS43]` logs menu draws reaching outside the 4:3 picture (at most 60). `bugcap_frame` |
| `RECOMP_REF_ZERO=0` | turns off the ref fix: after his constructor (`sub_00071480`, object new 0x34A0) the span +0x3410..+0x342B is no longer cleared. The game leaves +0x3410..+0x342B unset, a velocity offset among them; on another object's old memory he slid off at every faceoff of the session. With the fix, `[REF] object ... came from used memory: his unset fields cleared` marks a session that would have had the slide |
| `RECOMP_CLOCK_UPTIME=<seconds>` | the guest's clocks (KeTickCount, the performance counter, the interrupt time) start at that uptime instead of the host's (`kernel_hal.c` `clock_base`). Test switch from the ref hunt (2026-12-11): 35 days of uptime did not bring the slide back, 3 runs |
| `RECOMP_ORIGINAL_GLYPHS=1` | keeps the 2002 Xbox button art instead of the modern glyphs (comparison only; the modern glyphs have no menu switch) |
| `RECOMP_MENU_DUMP=<file.bmp>` | writes the in-game settings screen to a BMP on every redraw (frame dumps do not see the overlay; needs a non-minimised window) |
| `RECOMP_NO_PATCHES=1` | ignore the `patches\` layer (original menus) |
| `RECOMP_NO_DEMO_LABEL=1` / `2` | footage for the website: the attract demo without its "demo mode" line (1), and without the HITZ logo in the corner too (2). The menu patch hides them in `demo.fng` (`hitz_fe_patch.c` `patch_demo`); never a setting. Its value is part of the menus stamp, so the next launch without it puts the line back (a 50 ms rebuild). Record with Ctrl+Shift+F12 or `RECOMP_SITE_PAIR` (below) |
| `RECOMP_DEMO_NOW=1` | the title screen's wait for the attract demo runs 12 times faster (black meanwhile): for filming |
| `RECOMP_MOD=<name>` | activate a mod for this run (overrides `[mods] active`) |
| `RECOMP_MOD_LOG=1/2` | log keyed textures (hits, or hits and misses) — for mapping mod textures |
| `RECOMP_BACKS_TRACE=1` | logs the back stamping (`[BACKS]`: each slot's numbers / letters record and the team found, each glyph moved, each sleeve number) and the skater's materials and arm vertices (`hitz_backs.c`) |
| `RECOMP_RESTART_OF=<pid>` | set by the game when it restarts itself (MODS..., RESET PROGRESS): the new run waits for that process to exit before touching its patch files; not for manual use |
| `RECOMP_SSAO_CTL=<file>` | live tuning, re-read every 60 flips: `<dbg> <radius> <strength> <fade> <players> <haze> <bloom> <sheen> <height> <spx> <spy> <shin> <scratch cell> <scratch str>` |
| `RECOMP_SSAO_DEBUG=<n>` | show the AO buffer / debug views instead of the picture |
| `RECOMP_SSAO_RADIUS=<r>` | AO radius override |
| `RECOMP_REFL_TRACE=1` | logs the ice / reflection draw order once (`refl_trace`) |
| `RECOMP_ICE_DEBUG=1/2/3` | old enhanced ice: paint normal / view angle / position |
| `RECOMP_ICE_LOG=1` | old enhanced ice: periodic log |
| `RECOMP_ICE_SCALE`, `RECOMP_ICE_STRENGTH` | old enhanced ice tuning |
| `RECOMP_NO_HLSL=1` | no shader compiles: only what the shader cache holds, as on a Linux PC with no HLSL compiler (checks `scripts/shader_seed.py`'s seed) |
| `RECOMP_NO_ENVMAP=1` | no reflections on the models (menu models, helmets, goalie masks, visors), as before 2026-12-30: for comparing |
| `RECOMP_REFLECTIONS=0..4` | overrides `[post] reflections` for this run (not saved): scripted runs without touching settings.ini |
| `RECOMP_WEAR=0\|1` | the ice wear for this run (overrides `[post] wear`, not saved) |
| `RECOMP_WEAR_TUNE="cut glint life settled snow gain level width scratch scratch-glint tightness"` | the ice wear's look (defaults `0.35 0.35 4 0 0.55 0.55 0.18 0.028 0.22 0.30 900`; a negative value keeps the default): how white a live skate cut is and how much it catches the lights (both 0: no cuts), the seconds a cut lasts, the level it would settle at instead of vanishing, how white snow is, wear to scratch level, the base scratch level with wear on, a cut's width (world units), how white the scratches and frost are, their glint, the glint's exponent |
| `RECOMP_MODEL_DETAIL=0\|1` | the model detail for this run (overrides `[display] model_detail`, not saved) |
| `RECOMP_SCRATCHES=0\|1` | the ice scratches for this run (overrides `[post] scratches`, not saved) |
| `RECOMP_GPU_PROF=1` | the GPU time of each post pass (timestamps, never waited for), logged as averages every 120 frames: `[GPUPROF] ... frame, scene, refl, wear, ao, comp, mark, bloom, present; CPU: skate tracking`. The GPU lowers its clock when it has time to spare, so at a 60 fps cap every pass reads slower than it is; measure with `RECOMP_PRESENT_HZ=0` (uncapped) to compare costs. On the user's laptop (Intel Arc integrated, Enhanced, 2026-12-11), uncapped: scene 5-7.5 ms, marks 1.8-2.0, present 1.1-1.3, reflections 0.8-1.1, AO + composite 1.2, wear under 0.1; 68-84 fps |
| `RECOMP_MARK_VARIANT=<bits>` | test only: the ice marks pass with parts left out, to price them (1 no scratch lines, 2 no glint, 4 no frost noise, 8 nothing past the stencil test; 32 paints the ice green where the scratch table is valid, red where a value is out of range, blue off the table) |
| `RECOMP_REFL_CYCLE=a,b,c` | test aid: the reflections mode cycles through the listed modes every 10 frames, so frame dumps (`RECOMP_FB_WINDOW_DUMP_EVERY=5`) show one moment in each |
| `RECOMP_RCONTACT="scale blur fade amount ratio"` | contact reflections tuning (defaults `2 0.55 0.85 1 0.216`): heights are divided by scale (world units); the reflection blurs fully at blur and fades into the bare ice at fade (fractions of scale), by amount; ratio = the depth buffer's linear depth over the camera's view depth (measured on the shadows, which lie on the ice; used only with `RECOMP_RCONTACT_GUEST=1`, since the camera and the depth now come exactly from the ice draw's own matrices). amount `-2` paints the heights on the ice (red = high, green bands every scale/8) |
| `RECOMP_RCONTACT_GUEST=1` | contact reflections take their camera the old way: the guest's projection at 0x359720 and the measured ratio, not the ice draw's composite (replays broke that way; for comparison) |
| `RECOMP_FRANCHISE_ROUNDS=<1..7>` | franchise testing: the current team's first n rounds count as won when the globe opens (`RECOMP_FRANCHISE_BOOST=1`: level 16, 9999 points); docs/MOD_FORMATS.md "Franchise" |
| `RECOMP_HEXDUMP=<va>[*]:<n>,...` | every 2 s, print guest bytes that changed (`*` follows a pointer first); research tool in `hitz_pads.c` |
| `RECOMP_P8_TRACE=1` | 6-player research: log each human-to-position assignment and the team's controller bindings (`hitz_pads.c`) |
| **Ctrl+F12** / **Ctrl+Shift+F12** in game, or `RECOMP_SITE_PAIR=<flag file>` | website captures (`backend_d3d11.c` `site_pair_frame`). Ctrl+F12: a same-moment pair of what's on screen, the frame with the Original preset then the next six with Enhanced 16:9 (`shot_<time>_orig.bmp`, `_enh_1..6.bmp`); the player's settings are put back after. Ctrl+Shift+F12: start / stop recording every frame with the current settings (`clip_<time>_0000.bmp`..., at most 900 = 30 s). Both into `<data>\NHLHitz2003\sitecap\`. The flag file does the same unattended: its line names a pair, or `clip <name> <frames>` records an Enhanced 16:9 clip, written beside it; use a throwaway `NHLHITZ_BASE`. Turned into site images by `scripts/site_media.py` |
| **F9** and its combinations in game | **clips for trailers** as finished videos (H.264 + AAC) in `<data>\NHLHitz2003\clips\`, each with a `.json` beside it that the Trailer Studio reads. With the tester keys, or `[clips] keys=1`; Windows only. **F9**: turn the capture on (it stays on over restarts), then save the last 20 seconds; L3 + R3 does the same once it is on. **Shift+F9**: start / stop a recording (up to 3 minutes); in the pause menu's Replay the buttons, the target ring and the players' markers are hidden meanwhile, to film with its free camera. The Replay's own **Hide Help** button (LB) now hides the ring and the markers with the buttons, so a plain F9 clip from there is clean too. **F9 on Choose Jerseys** (or L3 + R3): a 3 second clip of the two teams shown, named after them, without the menu's buttons and arrows, for picking the teams by hand. **Ctrl+F9** in the pause menu's Replay: render the moment twice, frame for frame, in Original and in Enhanced 16:9, without the replay's display (`..._compare_original` / `_enhanced`); on Choose Jerseys: the automatic jersey tour, a clip of every NHL team in the mod's order, home and away, then its alternate. Ctrl+F9 again stops either. **Ctrl+Shift+F9**: capture off. Settings in the `[clips]` row above. How it works: `hitz_clips.c` (one Media Foundation encoder that runs on; its last 23 s are kept in memory and written out as they are), `hitz_clips_render.h` (frames, keys, the replay render through `sub_000B8580_enter`), `hitz_clips_tour.c`. `RECOMP_CLIPS_LOG=1` logs the encoder's timing; `RECOMP_CLIPS_KEY=<flag file>` presses the keys unattended (a file with the digit 1 F9, 2 Shift+F9, 3 Ctrl+F9, 4 Ctrl+Shift+F9) |
| `RECOMP_DEBUG_HIDE=<file>` | live draw hiding (re-read file of draw keys) — find which draw is what |

Upstream variables we lean on for testing: `RECOMP_PAD_LIVE`, `RECOMP_PAD_PRESS`,
`RECOMP_FB_DUMP` + `RECOMP_FB_WINDOW_DUMP_EVERY`, `RECOMP_USB_PADS`, `RECOMP_SAVE_DIR`.

## Testing and debugging

- **Read `%LOCALAPPDATA%\NHLHitz2003\last_run.log` first.** Every run without a redirected
  console writes it (stdout + stderr of the latest run). Useful lines: `[OHCI0] periodic slot 0`
  (the game took pad 1), `[FE] screen/pop-up <name>` (which menu package is up), `[POPUP] kind=n "text"`
  (every yes/no pop-up, `sub_000CD800`; docs/SAVES.md), `[MATCH]`,
  shader compile errors.
- **Drive the game without the user**: set `RECOMP_PAD_LIVE=<file>` and append lines such as
  `a`, `down`, `start:300` (see the comment in `usb_gamepad.c`). Look at the result with
  `RECOMP_FB_DUMP=<prefix>` + `RECOMP_FB_WINDOW_DUMP_EVERY=<n>` (renderer frames only). **Never
  screen-capture the desktop** — it can show the user's private windows.
- **Visual tuning**: start with `RECOMP_SSAO_CTL=<file>`, then edit the file while the game runs; when a
  value looks right, copy it into the defaults in `backend_d3d11.c`.
- **Input at boot**: relaunch several times with `RECOMP_PAD_LIVE`, append `start` a few times,
  and count runs whose log reaches `[FE] screen mainmenu.fng` (native pads: 6/6 on 2026-12-01).
  `[PADS]` lines show pads opening and closing. One dead run in ten is a bug.
- Heavy per-frame logging makes the game unplayable and hides timing bugs; prefer one-shot
  traces (`RECOMP_WS_TRACE`, `RECOMP_REFL_TRACE`).
- **Front end work**: `python scripts/mods/feng.py dump <package>.fng` shows objects, guids,
  scripts and message responses; FEHash names in code are computed with `feng.fehash`.

## Pitfalls (each cost real time)

- (USB path only, `native_pads=0`) The boot fast-forward must not run during the USB driver's bring-up, or the pad and keyboard
  are dead for the session. It pauses at the first OHCI write and resumes when the pad is
  taken (`ohci.c`). An early "no XInput pad" resume and an unplug/replug watchdog were both
  tried and made it worse; don't bring them back.
- The projection/view copies at `0x359720` / `0x359760` are rewritten mid-frame (and the
  reflection camera shares the view slot): snapshot them at the draws that use them.
- Depth units from the culling projection are scaled (the rink is ~2-5 units); world-space radii
  that look sensible in metres are far too big.
- `Pad_Back` never reaches the main-menu screen code; package responses (PkgR) do.
- Changing the menu patch without bumping `FE_PATCH_VERSION` in `hitz_fe_patch.c` leaves the old
  patched file in use on machines that already built it.
- Shell heredocs mangle backslash escapes; write patch scripts as files. Several sources are
  CRLF (`kernel_path.c`): keep line endings when editing them with scripts.
- Uncapped frame rates break the game's screen timers (random 20-60 s stalls).

## Keeping the docs current (drift check)

`scripts/docs_check.py` compares the code with these docs:

- every `RECOMP_*` variable added since upstream (`9e8968b`) is documented;
- every `settings.ini` key the code reads is in the settings table;
- every `sub_XXXXXXXX_enter` hook and every wrapper of a generated function is documented;
- every RECOMP SETTINGS row label is mentioned;
- every file named in backticks in the docs still exists;
- which source files changed since the commit recorded on the first line of ENHANCEMENTS.md
  (`docs-reviewed-at`), so the review knows what to reread.

Refresh procedure (also for a new conversation picking up the repo):

1. `.venv\Scripts\python scripts\docs_check.py` — fix every MISSING / STALE line in the docs.
2. Skim the "changed since review" files and their commits (`git log <reviewed>..HEAD`); update
   the feature map, hooks, pitfalls and the in-progress list in `CLAUDE.md`.
3. Commit the doc changes, then `.venv\Scripts\python scripts\docs_check.py --mark` and commit
   that one-line change ("docs: reviewed at <sha>").

The check exits non-zero on gaps, so it can run before every commit.
