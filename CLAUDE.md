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
- Upstream's docs: `README.md`, `STATUS.md`, `docs/` (Linux, installers, textures).

## Rules of the road

- Branch `enhancements/widescreen`; commits stay local (never push). Upstream base `9e8968b`.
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
   the user's test with 5-6 real pads at once.
2. Presets: DONE (2026-12-01): REIGNITED OPTIONS > PRESENTATION Original / Enhanced (Custom), every
   option under CUSTOMIZE.... The menu now uses the pause menu's look.
3. De-Xbox: DONE so far (2026-12-01, user-tested): modern gem button glyphs everywhere, the View
   prompt (main menu grid, pause), HUD at the edges, loading fade instead of the controls card, and
   the remappable controls screen (Options, pause menu, Reignited Options; docs/ENHANCEMENTS.md).
   Choose-teams controller icons done too. Save flow: autosave DONE for settings, seasons and
   tourneys (2026-12-02, docs/SAVES.md; disk icon, no prompts, SAVE entries removed, Options >
   RESET PROGRESS, SKIP TRIVIA), franchise built too; waiting on the user's playtest (post-match,
   new season, franchise). Next idea: DELETE SEASON + NEW SEASON greyed when the slots are full. The edition's name lives in native/src/hitz_brand.h
   (a rename is planned).

Toward 1.0 (user, 2026-12-11): fewer new features; experience polish and the important ones.
Planned, in the user's order:
1. Widescreen front-end menus (the screens outside a match): investigate and plan first.
2. An installer: a Windows app that takes the user's own ISO and prepares a ready-to-play game.
3. Linux / SteamOS made easy: the Windows build through Proton only (user, 2026-12-11: the native
   Linux renderer is to be dropped, not maintained); an "add to Steam" option, and mods that are
   simple to install there (Flatpak sandboxing, where the mods folder lives under the Proton prefix).
4. Mod Studio refactor: a team-centred layout (the Uniforms tab's shell for everything), then a roster
   import a modder can tune (presets, EA NHL comparison, review with per-player locks). Step 1 DONE
   (2026-12-11, awaiting the user's look): Teams / Import / Tools / Mod; each team's tabs Overview,
   Players, Logo, Uniforms; saved per team. Tunable import step 1 DONE (2026-12-11): ratings from a model
   learned from EA's published ratings, run on NHL stats + EDGE only (docs/NHL_IMPORT.md), shaped to the
   original game's trade-offs (fast = less physical; defencemen lean physical); Tune card with live EA
   comparison and watched players; dials speed + skill, character, team spread. Players and lineups from
   another roster mod (lineups.py, filled from the NHL API) replaced the Dolphin art tool (2026-12-11).
   Next: the Import page's per-player "why" and league checks, then flags and locks on the Players tab;
   optional: too many elite centres (26% at 85+ vs 17%).

Open issues:
- Native controllers (2026-12-01) replace the USB bring-up that made boot input unreliable;
  scripted runs 6/6; the user confirmed hot-plug with a real pad (off at boot, on, off again).
  Untested: several real pads at once, rumble.
- Saves: franchise autosave untested in a real franchise (docs/SAVES.md).
- 4 separate pads as separate players; a real scratched-ice texture.
- Mod Studio: DONE and seen in game: NHL roster + portrait import, logos (3D logos, centre ice,
  pennants), uniforms (templates, TTF numbers and names, sleeve numbers, crowd shirts), the modern
  goalie kit (pad sets and mask designs: good enough for 1.0, no more sets for now), .hitzmod packages.
  32 teams (Vegas slot 50, Seattle 54) in exhibition with full NHL arenas, arena names and crowds;
  franchise keeps its tour (the fictional twins in slots 104 / 108 stand in; docs/MOD_FORMATS.md
  "Franchise"), built but not yet played by the user. Starting lines (lines.db) written by the Studio.
  Twin textures in the jersey bundle salted (textures/uniforms/salt.txt). Still 30 teams: season,
  playoffs. Not started: match-by-name, photo cards and crowd signs, face picker, name calls, the
  non-NHL teams, free-agent management (user, 2026-12-11: choose a mod's free agents, at most 35; today a save
  keeps only the game's own 35 and drops cut players, docs/MOD_FORMATS.md). Unknown: whether the game shows a goalie's catching hand (the data is imported).
  The user wants a cohesive look: no HD art until all of it is.
