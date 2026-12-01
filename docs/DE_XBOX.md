# De-Xbox inventory

Everything Xbox-specific noticed while working on other features, to replace or remove for a
PC-native feel (the user's goal: no Xbox prompts, controller art, button glyphs or save flow).
Add to this list whenever something turns up; note where it lives so the replacement is quick.

## Art (FE/images.cmn, FE packages)

| What | Where seen | Asset / location | Notes |
|---|---|---|---|
| Controller icons (Duke pad with Xbox logo) | choose teams (USER1-8) | `images.cmn`: `controller_1..4.tga` (disc), `controller_5..8.tga` (ours, `scripts/make_pad_icons.py`, recoloured from 1) | keep the coloured outline per pad; generic pad shape |
| Large Xbox controller picture | pause > controllers (button layout screen) | `images.cmn`: `controller_right.tga` (256x256) | generic pad, or the pad SDL3 reports (type known) |
| Button glyphs A/B/X/Y in Xbox colours, black and white buttons, L/R triggers | every prompt bar (SELECT, BACK, HELP, LOCK, TOGGLE STATS, USER NAME, ACCEPT), pause > controllers mapping list | FE packages (button images), `BACK_BUTTON.tga` (`\Project\Hitz2003\Art\FE\Textures\platSpecific\xbox\`) | match the connected pad (SDL3 gives the type); the "black" button is HELP |
| "PRESS (A) TO CONTINUE" | choose teams, end of period | FE packages | glyph swap |

## Text and flow

| What | Where seen | Notes |
|---|---|---|
| Memory-card style save prompts, "memory unit" / "Xbox Dashboard" / "free blocks" texts | every save/load screen, a settings prompt after trivia | silent saves / autosave: map in [SAVES.md](SAVES.md) |
| "CTR1".."CTR8" labels | pause > controllers (`CTR%d`, `sub_000E0AA0`) | maybe "PAD 1" or the controller's name |
| "USER1".."USER8" default names | choose teams, stats | the game's profile names; keep, see SIX_PLAYER.md |
| VIBRATION ON/OFF wording | pause > controllers | fine as is; works through SDL3 rumble |
