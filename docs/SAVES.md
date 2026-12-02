# Saving and loading (toward silent saves / autosave)

What the game saves, where it asks, and how to watch it happen. Goal: replace the Xbox memory-unit
flow with something PC-native (silent saves, likely autosave) without losing anything.

## What is saved

Four kinds of save data (`XCreateSaveGame` containers under `UDATA\4d57000b\<id>\`, each with
`SaveMeta.xbx` naming it and a `hitz20-03.db`-style data file):

| Data | Save name | Saved from |
|---|---|---|
| Game settings and user data (profiles, records, options, unlocks) | `SETTINGS` | Options > Save Options (`savesettings.fng`, screen ctor `105520`); a yes/no after trivia (below) |
| Season (also playoffs) | `SEASONS` | Season central "SAVE SEASON", playoff central "SAVE PLAYOFFS", Stanley/Midway Cup central "SAVE" |
| Tourney | `TOURNEYS` | Tourney central "SAVE TOURNEY" |
| Franchise teams | `FRANCHISES` (`FRANCHISE.db`) | Franchise headquarters / globe / quick menu "SAVE FRANCHISE" |

The dev build keeps them in `runtime\SaveData\UDATA\4d57000b\` (installed builds:
`%LOCALAPPDATA%\NHLHitz2003\SaveData`). Settings **load by themselves at boot** (the log shows the
`SETTINGS` container opened during start-up); seasons, tourneys and franchises load from their
"LOAD ..." menus (`loadseason.fng`, `loadfranchise.fng`).

## Where the game asks

- **Manual save menus** (the list above). They open the load/save screens, which show the
  memory-unit picker and these status lines (string block at `0x2C8470`.., pointer table
  `0x2F5A00`..`0x2F5AE4`, shown by `D25A0` / `D2B60`): "Saving season / to memory unit %s / Please
  do not remove memory units or disconnect any controllers", "Saving season ... Please do not turn
  off your Xbox console", "... saved successfully", "Are you sure you want to overwrite %s?",
  "The maximum allowed saved games has been reached", "There is not enough space ... free %d more
  blocks", "Would you like to go to the Xbox Dashboard to free more blocks?", "Memory Unit
  removed", "Save failed", "Load failed", "Continue without saving".
- **A prompt, unasked**: "WOULD YOU LIKE TO SAVE YOUR GAME SETTINGS AND USER DATA NOW?" (table
  `0x2F5C7C`), shown by `11D070` in the trivia screen (`trivia.fng`, ctor `11D1F0`), which then
  opens `savesettings.fng`.
- **Automatic triggers in the packages** (not yet seen in play): `spn_enter_name.fng` "TRIGGER
  SAVE" (after entering a user name), and "goto Memory Management" in `scoreboard.fng`,
  `tourney_options_main.fng`, `playoff_options_main.fng`, `spn_create_TEAM_abbreviation.fng`.
- Leaving Options does **not** ask to save (checked).

## Watching it

The log (`%LOCALAPPDATA%\NHLHitz2003\last_run.log`) shows:
- `[FE] pop-up <package>` for every screen opened (save/load screens: `savesettings.fng`,
  `loadseason.fng`, `loadfranchise.fng`);
- `[POPUP] kind=<n> "<text>"` for every yes/no pop-up (`sub_000CD800`, 73 callers; line breaks as
  ` / `), e.g. the save-settings question;
- `[FILE] U:\<id>\...` for every save-file open (disp 2/5 = written).

## The save code (2026-12-02, traced with `RECOMP_SAVE_STACK=1`)

`RECOMP_SAVE_STACK=1` logs, for every file opened on the save drive (`U:`), the return addresses on
the guest stack (`[SAVESTACK]`). A settings save (Options > Save Options > Xbox Hard Disk >
Overwrite) runs:

- `105A80`: the settings save itself (it names `hitz20-03.db`), a method of the Save Options screen
  (ctor `105520`): it reads that screen's state (the device and slot picked).
- `124E20`: one of four kind-switching routines (`124720`, `124880`, `124AD0`, `124E20` all push
  the names `SEASONS` / `TOURNEYS` / `FRANCHISES` / `FRANCHISE.db` from `0x2C83CC`..`0x2C83FC`; the
  settings name `SETTINGS` is at `0x2C839C`): it finds or creates the save container
  (`U:\<id>`, then `SaveMeta.xbx`, `SaveImage.xbx`).
- The data file (`hitz20-03.db`) is written afterwards by the game's file helpers (`43A00`,
  `44566`) from a queued job (a different stack), so a save finishes asynchronously.
- While the save screens are up they poll the drive constantly (listing saves, free space):
  thousands of `U:\` opens a minute from `105818` / `1059B1` / `10582F`.

The Save Options flow itself: SELECT WHERE TO SAVE (a spinning Xbox console model, "Xbox Hard
Disk / 50000+ free blocks"), then "Are you sure you want to overwrite your settings data?" with
**Continue without saving** first and Overwrite second.

### Seasons (traced with the user, 2026-12-02)

- All seasons share one container named `SEASONS`; a slot is a file in it, named by the game:
  `SEASON A.1`, `SEASON B.1`, ... (221 KB). No name is ever typed.
- `loadseason.fng` is the slot screen for both loading and saving. Season Central's SAVE SEASON
  button only slides the screen out and sends **`Save Season`** to the screen's code (kind 2, like
  our main-menu `RECOMP EXIT`), which opens that screen in save mode.
- **`0x44DA50` holds the current season's file** ("SEASON A.1"): the slot screen writes it with
  `sprintf(0x44DA50, "%s.%d", slot name, slot number)` (`0xFA9E9` / `0xFAA37` / `0xFAA82`) when a
  season is saved or loaded, and it stays set afterwards. Empty: a new season with no slot yet.
- The save is one call on a save / load job object inside the slot screen (`screen + 0x362E8`):
  `job->vtable[3](op, 0x44DA50, previous name)`, op 2 = save, 1 = load; `0x44D8C0` holds the screen's
  mode. Below it: `0x48044` -> `0x124E20` (find / create the container) -> the queued write.
- Saving again over the same slot writes `SEASON A.1` again. EXIT SEASON asks only "DO YOU WANT TO
  LEAVE THIS SEASON?" (no save prompt). LOAD SEASON reads `SEASON A.1` (disp 1).

Design agreed with the user: the slot screen appears once, right after a new season is set up (send
`Save Season` when Season Central first opens with `0x44DA50` empty); afterwards every autosave
writes back to that slot, with no screen. The game's own SAVE menu items go; RESET PROGRESS moves to
Options' save entry (out of Reignited Options); a small disk icon shows while a save is written; the
trivia "save your settings?" prompt is skipped (an option). Saves write only what is relevant: the
settings always, the season / tourney / franchise only in that mode.

Seen with the user after a season match (2026-12-02): back from the match the game shows trivia, then
"WOULD YOU LIKE TO SAVE YOUR GAME SETTINGS AND USER DATA NOW?" -> `savesettings.fng` (device picker,
overwrite question, "saved successfully") -> the same settings save (`105A80`). The season itself is
never offered (leaving Season Central for the main menu asks only to confirm leaving): season progress
is manual-only in the original. Triggers agreed: **after every match** (where trivia asks) save the
settings and the current season / tourney / franchise; **on leaving Options** save the settings.

### A save with no screen (proved 2026-12-02, `RECOMP_TRY_SAVE=1`)

The settings save runs silently with the game's own job object, built outside any screen:

1. construct the job in spare guest memory (`0x620000`): `0x125590` (thiscall) = base ctor `0x123E20`
   + vtable `0x2C8F30` (kind `+4 = 0x1E`, ~`0x5E5B4` bytes with an I/O object at `+0x5E5B4`);
2. setup `job.0x124720(0)` (Save Options' ctor does this), returns 1;
3. save `job->vtable[3]` = `0x124E20(0, "hitz20-03.db", "hitz20-03.db")`, returns 1: this only starts it;
4. drive it: `job.0x123FC0(float dt)` every frame (the screen's "Update Mem Card"); it advances the I/O
   object and calls the job's completion callback (`+0x18`, argument `+0x24`) when done.

Run on the game thread (guest registers are thread-local; the renderer's frame handler is another
thread): the experiment starts from the main-menu message hook and drives the job from the
`XInputGetState` wrapper (the game reads the pads every frame). Result: the container, `SaveMeta.xbx`,
`SaveImage.xbx` and `hitz20-03.db` written exactly as the screen writes them; the next boot loads it
with no complaint.

## Open questions for the design

- Is one autosave point per kind enough (settings: on leaving options / after profile changes;
  season/tourney/franchise: after every game and on leaving the central screen), or do players
  want named slots (the game supports several seasons/franchises)?
- What replaces the memory-unit picker: a single slot per kind, or a PC-style slot list?
