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
1. Evaluate 6-player support (the PS2 version has it; the Xbox one has 4 ports) — evaluation
   only, against starting a PS2 recomp.
2. Presets for the visual settings (Original / Enhanced / Custom).

Open issues:
- Boot-time input is still occasionally dead (pad not taken during USB bring-up) — not
  reliable enough to ship.
- Memory-card style save prompts still appear; find them with the `[FE] pop-up` trace and
  answer them silently.
- Main-menu B → "exit game?" needs a confirmation pass; controller-matched button prompts;
  4 separate pads as separate players; a real scratched-ice texture.
- Mod Studio / GameCube roster mod: tabled (no voice clips for new names, art style mismatch).
