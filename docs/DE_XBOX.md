# De-Xbox inventory

Everything Xbox-specific noticed while working on other features, to replace or remove for a
PC-native feel (the user's goal: no Xbox prompts, controller art, button glyphs or save flow).
Add to this list whenever something turns up; note where it lives so the replacement is quick.

## Art (FE/images.cmn, FE packages)

| What | Where seen | Asset / location | Notes |
|---|---|---|---|
| DONE (2026-12-01): controller icons, now a modern pad with an outline in the pad colour, all 8 (`scripts/make_pad_icons.py`) | choose teams (USER1-8) | `images.cmn`: `controller_1..4.tga` (disc), `controller_5..8.tga` (ours, `scripts/make_pad_icons.py`, recoloured from 1) | keep the coloured outline per pad; generic pad shape |
| DONE (2026-12-01): large Xbox controller picture, no longer shown (the new controls screen replaces that screen) | pause > controllers (button layout screen) | `images.cmn`: `controller_right.tga` (256x256) | generic pad, or the pad SDL3 reports (type known) |
| DONE (2026-12-01): button glyphs A/B/X/Y in Xbox colours, black and white buttons, L/R triggers (modern gem glyphs) | every prompt bar (SELECT, BACK, HELP, LOCK, TOGGLE STATS, USER NAME, ACCEPT), pause > controllers mapping list | FE packages (button images), `BACK_BUTTON.tga` (`\Project\Hitz2003\Art\FE\Textures\platSpecific\xbox\`) | match the connected pad (SDL3 gives the type); the "black" button is HELP |
| DONE (2026-12-01): "PRESS (A) TO CONTINUE" (the glyph swap covers it) | choose teams, end of period | FE packages | glyph swap |

### Button glyph inventory (2026-12-01; DONE: all rows below but help 149 now show the modern glyphs, see ENHANCEMENTS.md)

Two places draw them: textures in `FE/images.cmn` + `FE/asynch.cmn` (prompt bars; package counts
from the packages' resource lists), and special characters in `FE/fonts.cmn` (inline in help and
tutorial text: `help_text` font codes 140-149, `med_ital_15` codes 140-141). The modern button is
what our input layer maps the Duke button to (`xinput_device.c`: black = LB, white = RB).

| Duke button | Texture (packages using it) | Font char | Modern (Xbox One) |
|---|---|---|---|
| A | `accept_button.tga` (152) | help 140, ital 140 | A |
| B | `back_button.tga` (145) | help 141, ital 141 | B |
| X | `secondary_button.tga` (77) | help 143 | X |
| Y | `secondary_2.tga` (55) | help 142 | Y |
| Black | `help_button.tga` (90) | help 147 | LB |
| White | `tertiary_left.tga` (36) | help 148 | RB |
| L trigger | `left_trigger.tga` (36) | help 144 | LT |
| R trigger | `right_trigger.tga` (36) | help 145 | RT |
| L+R together | `toggle_button.tga` (66) | help 146 | LT + RT |
| ? (black oval, wide) | none | help 149 | to identify (Start or Back?) |

Also: the controller icons and `controller_right.tga` above, `octoframe.tga` (configure_controller
frame), and help-font `<` `>` `\` (direction marks, not Xbox-specific). In-match textures (outside
the FE files) are not yet checked.

## Text and flow

| What | Where seen | Notes |
|---|---|---|
| Memory-card style save prompts, "memory unit" / "Xbox Dashboard" / "free blocks" texts | every save/load screen, a settings prompt after trivia | DONE (2026-12-02) for settings, seasons, tourneys: autosave with a disk icon, no prompts, SAVE entries gone, RESET PROGRESS in Options; franchise built, untested ([SAVES.md](SAVES.md)) |
| (fine as is, user 2026-12-02; no longer shown on the controls screen) "CTR1".."CTR8" labels | pause > controllers (`CTR%d`, `sub_000E0AA0`) | maybe "PAD 1" or the controller's name |
| "USER1".."USER8" default names | choose teams, stats | the game's profile names; keep, see SIX_PLAYER.md |
| VIBRATION ON/OFF wording | pause > controllers | fine as is; works through SDL3 rumble |
