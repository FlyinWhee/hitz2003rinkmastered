# NHL Hitz 2003 recomp — enhancements fork

Static recompilation of the Xbox NHL Hitz 2003 (USA) to Windows, plus a modernization layer:
widescreen, fast boot, in-game RECOMP SETTINGS menus in the game's own style, and a 3D post
suite (AO, bloom, haze, ice sheen and scratches, soft reflections). Every enhancement is a
toggle back to the original look.

Start here:
- [docs/ENHANCEMENTS.md](docs/ENHANCEMENTS.md) — what each feature is, where its code lives,
  entry hooks, the FE (menu) patching, the 3D post pipeline, USB input, mods.
- [docs/MOD_FORMATS.md](docs/MOD_FORMATS.md) — the game data the Mod Studio edits: databases, the name
  key for portraits / heads / faces, bundles, how team art is chosen.
- [docs/NHL_IMPORT.md](docs/NHL_IMPORT.md) — the Mod Studio's NHL import: how ratings are made, the dials.
- [docs/DEVELOPING.md](docs/DEVELOPING.md) — build/run, settings.ini and env var reference,
  testing without the user, pitfalls, and the docs refresh procedure.
- [docs/RELEASING.md](docs/RELEASING.md) — cutting an app release; CHANGELOG.md is the one source of notes
  (website, GitHub release, the app's update notice).
- [docs/FIX_LOG.md](docs/FIX_LOG.md) — the running list of what the user reports while testing and its fix; add a row for each.
- Upstream's docs: `STATUS.md`, `docs/` (Linux, installers, textures). README.md is the public repo's front page (keep it in step with the website: `site-update` skill); upstream's was removed from the history (2026-12-13).

## Rules of the road

- Work branch `linux/dxvk-native` (it holds everything; its history was rewritten 2026-12-13 without README.md,
  so `enhancements/widescreen` and `rinkmaster-tool` are old copies). Push only when the user approves, and only
  to the `rinkmastered` remote (github.com/FlyinWhee/hitz2003rinkmastered, `main`); `origin` is upstream, never
  pushed. Upstream base `9e8968b` (before the rewrite).
- Close the game before building (exe lock). New `sub_XXXXXXXX_enter` hooks need
  `prepare.py --from-stage recompile` first. Never edit `native/src/recomp/gen/`.
- One entry point: anything the game needs at run time is made by the exe itself (the menu
  patches are: `hitz_fe_patch.c`), never by a script or launcher step.
- Read `%LOCALAPPDATA%\NHLHitz2003\last_run.log` before guessing at a runtime problem.
- See the game through renderer frame dumps (`RECOMP_FB_DUMP`), never desktop screenshots.
- New visual features: subtle, authentic to the original art, each behind its own setting.
- After changing features, env vars, settings keys, hooks or menu rows, run
  `.venv\Scripts\python scripts\docs_check.py` and update the docs (it exits 1 on gaps).

## Status (update with the docs)

Done: everything in the ENHANCEMENTS.md feature map.

Next, in order:
1. 6-player support, 3v3: DONE and the default build (2026-12-01; docs/SIX_PLAYER.md). `[input]
   players=4` gives the original game; `HITZ_PLAYERS8=0` builds without the patches. Still to do:
   the user's test with 5-6 real pads at once (deferred by the user, 2026-12-12).
2. Presets: DONE (2026-12-01): RINKMASTERED OPTIONS > PRESENTATION Original / Enhanced (Custom), every
   option under CUSTOMIZE.... The menu now uses the pause menu's look.
3. De-Xbox: DONE so far (2026-12-01, user-tested): modern gem button glyphs everywhere, the View
   prompt (main menu grid, pause), HUD at the edges, loading fade instead of the controls card, and
   the remappable controls screen (Options, pause menu, Rinkmastered Options; docs/ENHANCEMENTS.md).
   Choose-teams controller icons done too. Save flow: autosave DONE for settings, seasons and
   tourneys (2026-12-02, docs/SAVES.md; disk icon, no prompts, SAVE entries removed, Options >
   RESET PROGRESS, SKIP TRIVIA), franchise too; user-tested 2026-12-12 (after a match, during
   navigation, franchise). The edition's name lives in native/src/hitz_brand.h
   (renamed to "Rinkmastered" 2026-12-12).

Toward 1.0 (user, 2026-12-11): fewer new features; experience polish and the important ones.
Planned (state 2026-12-12; the installer and Linux are high priority but come last):
1. Widescreen front-end menus: DONE (user-tested 16:9 and 16:10, 2026-12-12). Some screens have no
   wide art and stay 4:3 (franchise's globe backdrop, maybe others): accepted for 1.0, new assets later.
   21:9 dropped (user, 2026-12-12): widescreen Auto = 16:9 or 16:10, the widest that fits; Render
   Scale Auto = the display's lines up to 1080 (2.25x), the Enhanced preset's choice. User-checked.
2. Load Season screen: DONE (user-tested 2026-12-12). Choose Season lists the saved seasons, loads one
   directly, X deletes with the game's own pop-up (docs/SAVES.md "Choose Season"). NEW SEASON greyed when
   full (2026-12-19, not yet seen). Choose Tourney done the same way (a tourney loaded and deleted by the user, 2026-12-19).
2b. Extra NHL teams in season / playoffs / tourney (user, 2026-12-12): a season KEEPS 30 teams (a true
   32-team season is a weeks-long engine rewrite, flagged for after 1.0 "if ever"); Vegas / Seattle are
   swapped in through Choose User Teams' replace list, and added to the playoff and tourney pools.
   User-tested on the selection screens (2026-12-12) and past them: a season and a tourney with the new
   teams (user, 2026-12-19).
3. Rebrand "Reignited Edition" -> "Rinkmastered": DONE (user-tested 2026-12-12). Names in
   native/src/hitz_brand.h ("NHL Hitz 2003 Rinkmastered", RINKMASTERED OPTIONS); the options screen has
   no side bands now; the main menu help page laid out as a page over the wide main menu.
3b. Title screen: DONE (user-tested 2026-12-12). RINKMASTERED under the logo by default; a mod sets its own
   line, a full-screen 16:9 picture (covers the screen, sides cut on 16:10), its own HITZ logo, logo / puck /
   fire on or off, and where the logo (fire following) and the line go: mod.ini (docs/MOD_FORMATS.md), edited
   in the Studio's title screen editor (Mod page; sizes and font measured from captures). The puck's place
   checked by the user (2026-12-14); not yet checked: the fire / puck with the logo scaled.
4-6. The Rinkmastered app, installer and Linux (user, 2026-12-12: one app like the Def Jam recomp's; portable
   folders, mods stay a plain folder, no Flatpak; native Linux via DXVK-native preferred over Proton).
   FIRST PASS (2026-12-13, branch rinkmaster-tool, not yet seen by the user): tool/ (pywebview + PyInstaller, one
   exe): setup from the ISO (the prebuilt release player + the disc import, not a build on the machine), play,
   mods, Add to Steam, the Studio inside it and alone (--studio), repair / uninstall, signed self-update (off until
   a key and a feed address exist). Tested on Windows; Linux AppImage untested. Data folder via hitz_home.h
   (NHLHITZ_BASE, data-dir.txt). Website first pass in site/ (static; images from scripts/site_media.py, not in
   git). Linux port on branch linux/dxvk-native: the whole game cross-compiles from Windows and links for Linux
   (DXVK-native + SDL3; native/linux-dxvk/README.md); a test package for the user's Bazzite PC is made by
   package_linux.py. RUNS NATIVELY on the user's Bazzite PC (2026-12-14, user-tested): AppImage from the
   private draft release linux-test, setup from the ISO, a full match, Rinkmastered menus and options, a
   .hitzmod installed through the app. Left: no sound in Desktop Mode (fine in Game Mode), pad order (a pad
   with pinned sticks is ignored), no HLSL compiler on Bazzite (overlay shaders ship pre-compiled in the
   seeded cache; bundle vkd3d if more are needed). Proton stays the fallback.
   Distribution (user, 2026-12-13): the pre-built game in the tool is for PRIVATE testing only (Linux AppImage on the
   draft release linux-test; that workflow was dropped 2026-12-19, the Public app workflow builds both apps, by hand only since 2026-12-29,
   docs/RELEASING.md). Before any public release, move to the Def Jam
   recomp's model: the public app has no game code and builds the game on the player's PC from their disc.
   IN PROGRESS (2026-12-14): the Windows game builds with Zig (x86_64-windows-gnu, no MSVC; native/CMakeLists.txt's
   GNU-Windows branch), boots to the attract demo; prepare.py --xbe/--work/--gen runs anywhere and a fresh run
   from the disc's xbe reproduces the 84 generated files byte for byte (9 min). Build tools (2026-12-14): one pinned download per OS
   (scripts/make_toolchain.py -> release toolchain-tc1; tool/rinktool/toolchain.py fetches, checks, unpacks into the app folder):
   Python 3.12 + capstone, Zig, CMake + Ninja (Windows) or DXVK / SDL3 headers + libs (Linux); Windows 103 MB, Linux 97 MB.
   tool/build.py --public = no game program (git-tracked source snapshot instead); scripts/check_public_app.py guards it;
   .github/workflows/app-public.yml builds both apps into a draft release. TESTED on Windows: the packaged public app
   set up a fresh install from the ISO in 15.7 min with only the toolchain. Not yet: the toolchain release uploaded, the
   workflow run, the Linux public AppImage on the user's Bazzite PC. The Studio's uniform base and modern
   goalie pads (data/base/uniform_base*.png, goalie/modern/baseline/pads*.png) are the project's own
   transformative art (user, 2026-12-14): they stay in git and ship.
Mod Studio refactor: DONE, accepted for 1.0 (user, 2026-12-12). Team-centred layout: Teams / Import /
   Tools / Mod; each team's tabs Overview (name, city, abbreviation, arena), Players, Logo, Uniforms;
   saved per team. Remaining Studio items are to be rediscussed with the user. Tunable import step 1 DONE (2026-12-11): ratings from a model
   learned from EA's published ratings, run on NHL stats + EDGE only (docs/NHL_IMPORT.md), shaped to the
   original game's trade-offs (fast = less physical; defencemen lean physical); Tune card with live EA
   comparison and watched players; dials speed + skill, character, team spread. Players and lineups from
   another roster mod (lineups.py, filled from the NHL API) replaced the Dolphin art tool (2026-12-11).
   NHL Rosters page (2026-12-31; user-approved, not yet played in a match): its own section; whole rosters rated, swaps compared side by
   side, what a save changes per team, live dials, a tough guy on every team (`rosters.py`, docs/NHL_IMPORT.md).
   Next: flags and locks on the Players tab;
   optional: too many elite centres (26% at 85+ vs 17%).

Open issues:
- Native controllers (2026-12-01) replace the USB bring-up that made boot input unreliable;
  scripted runs 6/6; the user confirmed hot-plug with a real pad (off at boot, on, off again).
  Rumble works (user, 2026-12-12). Untested: several real pads at once.
- 4 separate pads as separate players; a real scratched-ice texture.
- Mod Studio: DONE and seen in game: NHL roster + portrait import, logos (3D logos, centre ice,
  pennants), uniforms (templates, TTF numbers and names, sleeve numbers, crowd shirts), the modern
  goalie kit (pad sets and mask designs: good enough for 1.0, no more sets for now), .hitzmod packages.
  32 teams (Vegas slot 50, Seattle 54) in exhibition with full NHL arenas, arena names and crowds;
  franchise keeps its tour (the fictional twins in slots 104 / 108 stand in; docs/MOD_FORMATS.md
  "Franchise"), a franchise created and reloaded by the user (2026-12-14). Starting lines (lines.db) written by the Studio.
  Twin textures in the jersey bundle salted (textures/uniforms/salt.txt). Still 30 teams: season,
  playoffs. Not started: match-by-name, photo cards and crowd signs, face picker, the
  non-NHL teams, free-agent management (user, 2026-12-11: choose a mod's free agents, at most 35; today a save
  keeps only the game's own 35 and drops cut players, docs/MOD_FORMATS.md). Goalies' catching hand
  shows correctly in game (user, 2026-12-12). Announcer name calls (2026-12-12): the Studio's
  Commentator page makes a mod's player calls (the user's own Fish Audio model, or uploaded recordings); the exe
  builds them into its copy of the speech bank (hitz_speech_patch.c). Team calls too (renamed / new
  teams). Takes live in the mod's voice library keyed by NHL id (speech/voice/, players.txt). Player
  calls heard in a match by the user (2026-12-14).
  The user wants a cohesive look: no HD art until all of it is.

Player heads and faces (user, 2026-12-14; docs/MOD_FORMATS.md "Heads and faces"): a head and face made from a
headshot (`scripts/modstudio/facegen.py`: texture warped into the game's fixed layout, hair and sides from the
nearest game texture, the average head bent to the photo's proportions), 11 Canadiens made in the test mod
nhl-test; the Studio's Faces tab per team (Make / Remake / donor choice; the user judged the Canadiens: most good,
beards and jaws fixed since; Edmonton made from the tab too). opencv + mediapipe are in the dev .venv (the app's Studio
will be a download, below). Hands' skin (byte 57) and visors (byte 81) mapped and set by the Studio (2026-12-14; seen in game: value 4,
the game's most common, shows no visor, so Plain (3) is the Studio's visor, user 2026-12-19); a face's own reference picture (Faces tab)
and a hand-set portrait (Players tab), kept apart. To do: a run during NHL import,
beards' edges, a no-head player's fallback, bundle size with ~700 new faces (+120 MB).

Menu pictures (user, 2026-12-15; docs/MOD_FORMATS.md "Menu pictures"): the Studio's Menus page replaces any front-end
image at any size, picked on a drawing of the screen or from a list, one by one or many files by name. Double-size
pictures seen in game (main menu, choose teams). Not covered: button prompts. Menu fonts (2026-12-15): the page draws screens
in the game's own fonts and any of the seven can be replaced (`menufonts.py`; seen in game). A mod's title screen and menu art + fonts
can each be switched off in game (MODS..., A on the mod in play; `[mods_off]`), never its teams, players or announcer calls (user: core); a mod's own intro movie (movies/intro.mpg, any length; the Studio converts any video) with its switch: built 2026-12-19, tested by scripts, not yet by the user.
See-through menu frames (2026-12-15, from the user's design; docs/MOD_FORMATS.md "Menu frames"): `menu_frame_layer=1`
plus a band and a panel colour in mod.ini, tiles by `scripts/menu_frames.py` (a prototype, not in the Studio; nhl-test put back to the game's frames).
PAUSED (user, 2026-12-15): modding the menus and UI is out of 1.0, a deep rabbit hole. What exists stays (Menus page, fonts,
the dormant frame layer); no more work on it until after 1.0.
After 1.0: drag to focus a custom logo's framing. The menus' movie (bg.avi, in the
arc at the right) can be switched off per mod (mod.ini menu_movie=0); the arc's picture then fills its place.

Next (user, 2026-12-14), after the public build model (the Def Jam way, in progress):
- Website (user, 2026-12-19): only the style and logos are DONE; all copy and content are to be reviewed. Earlier notes: sections rewritten (some items read as commits, not improvements); sell the mod
  tools (roster + jersey modernisation) with screenshots of the user's NHL 27 mod (shown, never distributed);
  link the user's YouTube video of the mod.
- Studio: commentator clips uploaded per call: DONE (2026-12-19; without a Fish key the page shows only uploads); low priority, a
  whole custom commentator (every clip); uniforms for non-NHL teams (a scope choice: the uniform / logo
  pipeline is keyed by NHL abbreviation, not a technical wall); Export in the top bar beside Open… (DONE 2026-12-19).
- The Studio as a download in the app: BUILT (2026-12-15, tested on Windows; not uploaded, not run on Linux). The app
  carries only the Studio's scripts; its Python + numpy, Pillow, OpenCV, MediaPipe are a pinned pack
  (scripts/make_studio_pack.py -> release studio-sp2, rinktool/studio-pack.json), fetched from the Studio page
  and run as its own process (tool/rinktool/studio.py). Steam library artwork too (2026-12-16): the app ships only our
  own pictures (tool/art/steamart: the user's generated arena picture tool/art/steam_bg.jpg, the V1 tab); the HITZ logo is read from the player's game files at
  Add to Steam (tool/rinktool/steamart.py).
- The app (user, 2026-12-16): when setup ends, it says that the app now lives in the game folder and the download can be
  deleted, with a button that opens the folder (built 2026-12-19, not yet seen). No Start menu / desktop shortcut.
- What stays on disk (user, 2026-12-16: playing plus a mod must not need a large app; the Studio may be heavy): setup
  removes the build tools and build/ after a good build (gamebuild.clean, about 1 GB). After 1.0 (user, 2026-12-19): the Linux app (221 MB,
  mostly QtWebEngine) gets a launcher window without a browser engine, the engine moving into the Studio download.
- The app updating itself (user, 2026-12-16): ON since 2026-12-19 (tool/README.md "Updates"): release key (secret
  UPDATE_SIGNING_KEY), the feed from the newest published GitHub release, a start-up check, and a game rebuild only when
  the update changed the game's source, asked first (user). Works from the first published release with a version (v1.0.0);
  the first real update test is v1.0.1. The app copy in the game folder (what Steam starts) is replaced
  on offer when the app that runs is newer (2026-12-19, keeps its file name; tested from source).
- Controllers: phantom pads (the user's Linux PC shows 3 with 1-2 real ones). BUILT (2026-12-17, tested with SDL test
  pads on Windows; not yet with real pads or on Linux): a pad joins only on a button press (not sticks), the press only
  wakes it, a dropped pad's slot is kept for its kind, a note stacks at the bottom right ([input] join, [display] pad_notes;
  docs/ENHANCEMENTS.md). The note's look is a first pass, to be made to suit the game once the behaviour is agreed (user).
- Linux has no HLSL compiler: the app ships native/linux-dxvk/shadercache-seed.tar.xz (scripts/shader_seed.py; keyed by the
  HLSL text, so renew it after ANY HLSL change; check_public_app.py --linux fails a build without it). It was missing from
  the first public AppImage: sound and controls, no picture (2026-12-16). RECOMP_NO_HLSL=1 plays the Windows build that way.
- Linux, no sound in our game only: the system's per-app mute (PipeWire remembers it, Desktop and Game Mode share it). The
  user's was muted in Desktop Mode; unmuting it there fixed Game Mode (2026-12-16). Check the [SDL3] audio lines of last_run.log
  first: a peak above 0, gain 1.00 and the right device mean the game is fine. How it got muted is unknown. Idea: name the
  stream before audio starts (the name is set with the window, after it), so the mixer shows the game by its own name.
- Linux public AppImage, user-tested on Bazzite (2026-12-16): built the game from the ISO, picture from the launcher and from
  Steam Game Mode, sound. Never change how play.py starts the game without a test from Steam there.
