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

Open issues:
- Native controllers (2026-12-01) replace the USB bring-up that made boot input unreliable;
  scripted runs 6/6; the user confirmed hot-plug with a real pad (off at boot, on, off again).
  Untested: several real pads at once, rumble.
- Saves: franchise autosave untested in a real franchise (docs/SAVES.md).
- 4 separate pads as separate players; a real scratched-ice texture.
- Mod Studio (2026-12-02, user's priorities): 1 NHL roster + portrait import DONE (Studio Import tab);
  4) logos DONE (Logos tab, logos.py / logo3d.py: every NHL team's current logo in the game's style,
  new 3D logo models, centre ice; seen in game); 3) 32 teams DONE for exhibition (Vegas in slot 50,
  Seattle in 54 -- the fictional teams first built as Las Vegas / Seattle; mod.ini [teams], hitz_teams.c;
  list by city; a match played in Vegas' arena). Still 30 teams: season, playoffs, franchise; arena
  name "MONTE CARLO" in stadium select. Next: the leftover logo art (pennants, photo cards, crowd signs),
  5) jersey generator, 2) face picker (heads/faces keyed by the player name), then name calls
  (speech) / AI voices and arenas. The user wants a cohesive look: no HD art until all of it is.
