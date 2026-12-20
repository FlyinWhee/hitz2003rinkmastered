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
`SETTINGS` container opened during start-up); seasons and tourneys load from their
"LOAD ..." menus (`loadseason.fng`); franchises load by themselves at the first main menu (below).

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
Options' save entry (out of Rinkmastered Options); a small disk icon shows while a save is written; the
trivia "save your settings?" prompt is skipped (an option). Saves write only what is relevant: the
settings always, the season / tourney / franchise only in that mode.

Seen with the user after a season match (2026-12-02): back from the match the game shows trivia, then
"WOULD YOU LIKE TO SAVE YOUR GAME SETTINGS AND USER DATA NOW?" -> `savesettings.fng` (device picker,
overwrite question, "saved successfully") -> the same settings save (`105A80`). The season itself is
never offered (leaving Season Central for the main menu asks only to confirm leaving): season progress
is manual-only in the original. Triggers agreed: **after every match** (where trivia asks) save the
settings and the current season / tourney / franchise; **on leaving Options** save the settings.

### A save with no screen (proved 2026-12-02)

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

## Autosave as built (2026-12-02, `native/src/hitz_autosave.c`)

- **The job's routines** (vtable `0x2C8F30`): `[1]` `0x124880` (job op 3: most likely the delete; the
  I/O object does nothing itself for op 3, unverified), `[2]` `0x124AD0` the load (op 2, the I/O
  object's read; done: state `0x1A`), `[3]` `0x124E20` the save (op 1 new / 4 overwrite). Setup
  `0x124720` is the container listing (op 5); a load needs it finished first, a save does not.
- **The engine.** One job, built once in guest heap memory (`xbox_HeapAlloc`), reused for every save:
  setup `0x124720(type)`, then `0x124E20(type, name, previous)` (previous = the name: overwrite; 0: a
  new file), then `0x123FC0` once a frame until the job's operation (`+0x5E5AC`) is 0 again. The
  result is `+4` (4 = saved; 5 / 0xB / 0xC / 0x11 = no device, full, failed). The flag at `0x2F5B58`
  that the save code clears while writing is put back afterwards. Saves queue and run one at a time.
  A save takes 2 frames (~40 ms) on this drive.
- **What and when.** Settings (type 0): when trivia ends after a match (the prompt is answered no,
  "Forward Delay" / "Leave All" posted as the no button does, `+0x178` asked / `+0x179` answer of the
  trivia screen) and when Options is left for the main menu. Season / playoffs (type 1, `SEASONS`) and
  tourney (type 2, `TOURNEYS`): half a second after a central screen opens following a match (the
  central screen's code sets the slot mode after the screen trace), and when the main menu comes
  back (then `0x44DA50` is cleared: no slot is current any more). Which one: the game mode
  (`[0x4911D4]+0x1C`: 1 franchise, 2 season, 4 tourney) and the slot mode `0x44D8C0` (which the
  slot screen and the central screens' constructors set: 0/1 load/save season, 2/3 playoffs, 4/5
  tourney). Playoffs started on their own (Season menu > Playoffs) are not game mode 2: slot mode 3 alone
  makes them a season-type save named "PLAYOFF A" (2026-12-19; before that they were never saved).
  The trivia check runs before the game's update, which takes the frame's time off the answer timer and asks in
  that same frame, so the check subtracts it too (without that the prompt always came first; fixed 2026-12-16).
- **New seasons / tourneys.** A central screen with `0x44DA50` empty gets the first free slot of
  three (slots are the files' ".N" suffix in the container folder, `kernel_path.c`
  `hitz_save_slots_used`), named as the slot screen names a new slot (`"SEASON %c"` / `"PLAYOFF %c"` /
  `"TOURNEY %c"`, letter A + slot) plus `.N`, written to `0x44DA50` so the game uses it from then on.
  All three taken: the game's slot screen opens once (`LAUNCH SAVE SEASON` / `LAUNCH SAVE PLAYOFFS` /
  `LAUNCH SAVE` posted to the central screen's package, which links it to `loadseason.fng`; the
  central screen's constructor has already set the save mode), so the player picks one to overwrite;
  offered once until the main menu.
- **Only what is in memory** (fixed 2026-12-12). The save `0x124E20` sets the buffer's checksum dword
  to `0xFFFFFFFF`, serializes (season / playoffs `0x193590` into `job+0x28`, tourney `0x1938C0` into
  `job+0x3608C`; both end with the checksum: the sum of the dwords after it) and writes the buffer. The
  serializers do nothing when there is nothing loaded (season `[0x4B4FB8]`, or the bracket `[0x4B4F64]`
  with kind `[0x4B4F68]` 1 playoffs / 0 tourney), and the job writes its stale buffer anyway with the
  checksum still `0xFFFFFFFF`: LOAD SEASON reads it and fails. The save on returning to the main menu
  did exactly that (the season is torn down before the main menu appears). Now a season / tourney save
  is skipped when nothing is in memory (`progress_live`), and the leave prompt saves instead: any yes/no
  pop-up while a central screen is up (`hitz_autosave_popup`, from `hitz_popup_trace`). A file damaged
  this way is repaired by writing the dword sum of the rest at offset 0x18 (it holds the last state
  serialized in that run).
- **The menus.** The central screens' SAVE entries are deleted from their packages; Options' SAVE
  OPTIONS is RESET PROGRESS; SKIP TRIVIA (`[saves] skip_trivia`) never opens the trivia screen: back from
  a match the front end's state 15 (in `132AB0`) queues `bg.fng` and `trivia.fng` (`133708`, the only place trivia is
  opened; queue call `135D40`), and trivia's end sets state 0x10 (`132190`), which brings the mode's screens back
  (`138A20`). The wrapper of `135D40` drops the trivia request and sets state 0x10 itself, with the settings save
  (`hitz_autosave_trivia_queue`; before 2026-12-17 the screen was answered on its first frame, so it still slid in and out).
  Leaving a match from the pause menu (EXIT GAME) never goes through trivia. The disk icon: `backend_d3d11.c` `save_icon_frame`, while `hitz_autosave_active()`.
- **Franchise** (built 2026-12-02; reworked 2026-12-11). One `FRANCHISE.db` holds up to five franchise
  teams (on disk a 0x18-byte header, size and signature, then the game's block: a checksum dword, then
  five `0xE04`-byte slots; empty: first dword 0). The game keeps up to 16 franchise teams in memory (the
  list at `[[0x4B4F9C]+0x28]`: first team `+0x1C`, count `+0x20`); LOAD FRANCHISE's loader `0x1948F0`
  empties that list and adds the file's non-empty slots in order. With autosave:
  - **Loaded at boot**: at the first main menu the exe reads the file from disk (`kernel_path.c`
    `hitz_save_read`) and hands it to `0x1948F0`. From then on the list in memory is the whole truth.
    A file that will not load (wrong size, bad checksum) turns franchise saves off for the run, so it is
    never written over.
  - **Saved whole**: every save serializes each team in the list (`0x193260(team, slot)`) into slots
    1..n, checksums (`0x193150`) and writes the file with the game's job. When: after a match, when
    globe.fng / headquarters.fng comes back (game mode 1), when the main menu comes back after a hub
    was up, and when a team is removed on Choose Franchise (the count drops).
  - **Choose Franchise** (`choosefranchise.fng`; screen ctor `0xD66C0`, rows `+0x108` NEW, LOAD,
    TEAM 1..6; cursor `+0x128`, scroll `+0x12C`, `+0x131` room for a new team): LOAD FRANCHISE keeps
    its object (the code finds it by name) with no text, the cursor steps over it (wrapper of the move
    `0xD6530`), NEW FRANCHISE sits in the middle of the box. Full at 5 teams (wrapper of the ctor), as
    the game makes it at 16, so no team goes unsaved.
  - SAVE FRANCHISE is gone from headquarters and the quick menu (whose wrap-around now joins EXIT
    FRANCHISE and TEAM REPORT). Leaving (`OVERLAY_FRANCHISE_EXIT.fng`) asks only "ARE YOU SURE YOU
    WANT TO / LEAVE FRANCHISE?" (no more "ANY UNSAVED INFORMATION WILL BE LOST").

## Season files and loading (traced 2026-12-12)

A season file (`SEASONS\SEASON A.1`, 0x3607C bytes) is the 0x18-byte header (size, signature) and the
game's block (0x36064 bytes, offsets below from its start):

| Offset | What |
|---|---|
| 0x0 | checksum: the sum of every dword after it (0xD818 of them) |
| 0x4 | the save's name ("SEASON A.1") |
| 0x44 | user teams: a bitmask of season indexes (season `+0x7C`; playoffs: the bracket's `+0x54`) |
| 0x48 / 0x4A | u16 1 = playoffs / u16 1 = ... (`0x193590`) |
| 0x4C | the 30 team slots, in season order (season `+4`) |
| 0xC4 | standings: 30 records of 0x3C bytes in that order (season `+0x170`, `0x19C3B0(slot)` finds one); bytes 0x30..0x35 the games, W = `+0x30 + +0x33`, L = `+0x31 + +0x32 + +0x34 + +0x35` (the team screen `0x1130C0` shows them so; no ties) |
| 0x15EE8 | the 30 teams' rosters (0x5DC each), then franchise slots (0x20EB0), players, user records |

Team names are not in the file: slot N's teams.db record is at `[[0x4B4F7C]+0x88] + N*0xD8` in memory
(`0x18F1C0`), abbreviation at `+0x6C`.

Loading (the slot screen `loadseason.fng`, ctor `0xF9AC0`, messages `0xFA120`): its job (screen
`+0x362E8`) reads the file (`0x124AD0`, checksum checked by `0x193A30`), then season / playoffs
`0x194A40(job+0x28)` (on `[0x4B4F9C]`; checks the checksum again and builds the season, `0x19CC00`) or
tourney `0x194DD0(job+0x3608C)`, and it posts "Go To Season Central" (or "Go To Playoff Central" when
only a bracket was loaded). After a load `0x44DA50` holds "SEASON A" without the ".1": autosave looks the
file up by that name.

## Choose Season: new, load and delete on one screen (2026-12-12, user-tested)

`chooseseason.fng` is patched (`patch_choose_season`, `hitz_fe_patch.c`) into Choose Franchise's shape:
NEW SEASON in the top box, the three save slots as rows in a box below ("SEASON A  DEC 12", the date
the file was last saved, or "SEASON A  PLAYOFFS"; "-EMPTY-"), and X DELETE SEASON in the prompt row.
The rows are LOAD SEASON plus two copies; the old `loadseason.fng` screen (console model, free blocks)
is no longer reached from here.

`choosetourney.fng` gets the same treatment (2026-12-12; `patch_choose_tourney`, the same code with
a `SlotKind` / `CsKind` per screen): NEW TOURNEY, rows "TOURNEY A  DEC 12", X DELETE TOURNEY, a row
loads through `0x194DD0` (block 0x16038, slot mode 4) and links to Tourney Central (a "Go To Tourney
Central" link is added: the package's own "Go To Season Central" is a leftover of the copy). The screen
is seen in game; loading and deleting a real tourney save is not tested yet.

The native side (`hitz_season_msg` / `cs_pump`, `hitz_autosave.c`) sees every message to a live screen
through the entry hook `sub_000CDF90_enter` (the shared FE screen handler):

- **Focus.** The game moves the highlight itself; each row's Button_Highlight reports "RECOMP SEASON AT
  n" and the code follows it. A lit row that cannot be used (an empty slot, or NEW SEASON with all three
  slots taken) passes the focus on in the move's direction. Never move the focus from code as well:
  doing both made the code's row drift from the lit one (the wrong season was deleted).
- **Full.** With all three slots taken NEW SEASON (NEW on Choose Tourney) is skipped and greyed (2026-12-19).
  The patch gives it a script RECOMP GREY (a copy of UNHILIGHT, which changes only the colour, ending at
  0x6E grey) and the object messages RECOMP NEW GREY / RECOMP NEW WHITE (run it, or UNHILIGHT); its
  Button_UnHighlight also tells the code (RECOMP SEASON NEW UNLIT), which greys it while the slots are full.
  Its Button_Highlight / Button_UnHighlight go through the code too (RECOMP SEASON NEW LIT / UNLIT), which
  answers RECOMP NEW HILIGHT / WHITE (the game's scripts) or GREY, so it never flashes yellow. The screen's
  slide-on (600 ms) ends by highlighting NEW SEASON and the code moves the focus on; the code's own focus fix
  waits 750 ms, since a script run on a row mid-slide cancels its slide. A delete that frees a slot sends WHITE.
- **Load.** A row's press posts "RECOMP SEASON LOAD n"; the file is read whole, its checksum checked,
  unpacked by `0x194A40`, the name put in `0x44DA50`, and the screen links to Season Central (or Playoff
  Central, by the block's +0x48 flag).
- **Delete.** X opens the game's own yes/no pop-up (`OVERLAY_1A.fng`, as Choose Franchise's DELETE
  FRANCHISE: `0xCD070`, "Show Warning Overlay", `0xCD800` sets the text); OVERLAY_PAD_ACCEPT deletes the
  file (`hitz_save_delete`, `kernel_path.c`) and the rows are refilled. The game keeps running under it
  (the recomp's own overlay paused the game and the sound).
- Choose Franchise's "REMOVE FROM LIST" is now DELETE FRANCHISE with "DELETE THIS FRANCHISE? / THIS
  CANNOT BE UNDONE." (autosave deletes the team from the save at once).

## Open questions for the design


- Is one autosave point per kind enough (settings: on leaving options / after profile changes;
  season/tourney/franchise: after every game and on leaving the central screen), or do players
  want named slots (the game supports several seasons/franchises)?
- What replaces the memory-unit picker: a single slot per kind, or a PC-style slot list?
