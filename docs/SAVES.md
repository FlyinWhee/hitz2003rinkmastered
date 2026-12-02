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

## Open questions for the design

- Is one autosave point per kind enough (settings: on leaving options / after profile changes;
  season/tourney/franchise: after every game and on leaving the central screen), or do players
  want named slots (the game supports several seasons/franchises)?
- What replaces the memory-unit picker: a single slot per kind, or a PC-style slot list?
