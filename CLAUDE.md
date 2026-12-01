# NHL Hitz 2003 recomp — enhancements fork

Static recompilation of the Xbox NHL Hitz 2003 (USA) to Windows, plus a modernization layer:
widescreen, fast boot, in-game RECOMP SETTINGS menus in the game's own style, and a 3D post
suite (AO, bloom, haze, ice sheen and scratches, soft reflections). Every enhancement is a
toggle back to the original look.

Start here:
- [docs/ENHANCEMENTS.md](docs/ENHANCEMENTS.md) — what each feature is, where its code lives,
  entry hooks, the FE (menu) patching, the 3D post pipeline, USB input, mods.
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
1. 6-player support, 3v3 (the game caps a team at 3 humans; docs/SIX_PLAYER.md): opt-in build
   (`HITZ_PLAYERS8=1 prepare.py --from-stage recompile`) plays 3v3 with rings 5-8 (user-checked);
   SDL3 host pads (up to 8) done, awaiting the user's test with 5-6 real pads. Then: choose-players
   bars for 5-8, other modes' screens, making players8 the default.
2. Presets for the visual settings (Original / Enhanced / Custom).

Open issues:
- Native controllers (2026-12-01) replace the USB bring-up that made boot input unreliable;
  scripted runs 6/6; the user confirmed hot-plug with a real pad (off at boot, on, off again).
  Untested: several real pads at once, rumble.
- Memory-card style save prompts still appear; find them with the `[FE] pop-up` trace and
  answer them silently.
- Main-menu B → "exit game?" needs a confirmation pass; controller-matched button prompts;
  4 separate pads as separate players; a real scratched-ice texture.
- Mod Studio / GameCube roster mod: tabled (no voice clips for new names, art style mismatch).
