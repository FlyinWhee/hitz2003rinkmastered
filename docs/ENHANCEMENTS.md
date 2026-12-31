<!-- docs-reviewed-at: cad1f28 (see scripts/docs_check.py --mark) -->
# Enhancements on this fork

Everything on branch `enhancements/widescreen` after upstream commit `9e8968b`: what each
feature does, where it lives, and how to turn it off. Workflow, debugging and pitfalls are in
[DEVELOPING.md](DEVELOPING.md); the 6-player study is [SIX_PLAYER.md](SIX_PLAYER.md). Every visual change is a toggle; the original look is one menu
away.

## How the recomp works (the 2-minute version)

- `scripts/prepare.py` turns `game_files/default.xbe` into C (`native/src/recomp/gen/*.c`).
  Each guest function becomes `sub_XXXXXXXX`; guest state lives in globals (`g_esp`, `g_eax`, ...)
  and guest memory is at `g_xbox_mem_offset + address`.
- `native/overrides/*.c` replace Xbox kernel/hardware pieces (file paths, timers, USB/OHCI,
  audio). `native/src/backend_d3d11.c` is the renderer: it executes the game's NV2A push buffers
  with D3D11 (vertex programs translated to HLSL in `d3d11_gvs*`, register combiners in
  `d3d11_rc_hlsl.h`).
- **Entry hooks**: defining `void sub_XXXXXXXX_enter(void)` in `native/src/recomp_manual.c`
  makes the generator call it at that function's entry. A new hook needs
  `python scripts/prepare.py --from-stage recompile` (~2.5 min) before building.
- Settings live in `%LOCALAPPDATA%\NHLHitz2003\settings.ini`; every run without a redirected
  console writes `%LOCALAPPDATA%\NHLHitz2003\last_run.log`.

## Feature map

| Feature | Setting (menu row / settings.ini) | Main code | Off switch |
|---|---|---|---|
| Widescreen (Hor+ in matches, 4:3 menus) | WIDESCREEN / `[display] widescreen` 0 off, 1 auto (16:9 or 16:10), 2 16:9, 3 16:10 (no 21:9) | `backend_d3d11.c` (`ws_*`, `rt_phys_w`), hooks `0x23E70`, `0x37210`, `0xA61B0` | widescreen=0 |
| Wide menus (every screen showing the arc backdrop, no per-screen list: a movie played full screen, as in Options > Movies, stays 4:3 with black sides; the swoop arc pinned to the left edge with its glow's tail spread to the right corner, the slider and its movie at the right edge, the screen's own content centred as made for 4:3 (what slides in from beyond the 4:3 edge is seen entering at the screen's edge; what sits still out there, parked, stays hidden: `ws_off_moving`); the main menu also moves its list right and its title and prompts left, and its 3D model (kept whole, scaled 1.25x) sits between; screens without the arcs stay pillarboxed 4:3, unless a mod gives their full-screen backdrop a wide picture: it then covers the screen and the content stays 4:3 in the middle, cut to it so what the game parks outside stays hidden, `mod_pic_aspect`, `s_ws_clip43`) | `[display] wide_menus` 0/1 (default 1), with WIDESCREEN on | `backend_d3d11.c` `ws_menu_on` / `ws_menu_place` / `ws_menu_model` / `ws_swoop_pass` (backdrop pieces known by content hash, `TexEntry.fe`; the swoop drawn in two scissored strips from `be_draw`; draws parked outside the 4:3 picture kept off screen), screen from `hitz_ws_menu_screen` (`recomp_manual.c` `fe_trace`, every package the game loads) | wide_menus=0 |
| HUD at the edges (wide matches: team boxes and boost meters keep their 4:3 distance from the screen edges; the clock and centred panels stay) | HUD AT EDGES / `[display] hud_edges` 0/1 (default 1; Enhanced 1, Original 0) | `backend_d3d11.c` `ws_hud_offset` / `ws_hud_frame_end` (2D boxes clustered per frame; a cluster in the top or bottom quarter, wholly one side of centre and reaching that side's outer quarter, moves out by the pillarbox margin: the clock never does, whatever its digits; a draw outside last frame's clusters takes the side of the cluster its picture was in last frame, `ws_hud_last_pic`; a panel that slid in from above or below at an edge keeps that side where it comes to rest, even past the quarter line: the strategy window (D-pad), which takes the team box's place; a new picture is judged with the touching draws already made this frame; so a menu zooming in (the in-game pause menus) or rising (the goal and penalty cards) stays together, and so does the turbo meter zooming in); the offset is `pad1.y` in the three vertex shaders | hud_edges=0 |
| Replay transitions as drawn: the held picture sits on the pixels, the ice-shard and iris wipes work, as on the PS2 (without this the picture froze, then cut) | REPLAY TRANSITIONS (WIPES / CROSSFADE) / `[display] wipes` 1/2 (default 1; 0 the freeze) | `backend_d3d11.c`: `snap_draw`, `wipe_state` | wipes=0 |
| Modern button glyphs (Xbox One layout in the game's gem style: A B X Y, black -> LB, white -> RB, L/R -> LT/RT; prompt bars, help and tutorial text, the Rinkmastered Options prompts) | always on (no menu switch, by the user's call); `RECOMP_ORIGINAL_GLYPHS=1` for comparison | `hitz_glyphs.c` (+ generated `hitz_glyphs_data.h` from `scripts/make_glyphs.py`, Kenney Input Prompts CC0 in `scripts/assets/kenney_input_prompts`); matched by decoded-texture content hash in `backend_d3d11.c` `glyph_gpu` before the texture pack. Whole textures (`accept_button.tga` ...) become 128x128 glyphs fitted into the original's footprint; the font sheets `help_text` / `med_ital_15` are rebuilt at run time from the game's own pixels at 4x with the button cells redrawn (no game art in the exe). Help-font code 149 (a wide oval no text uses) carries the View glyph; `circle_hilight.tga` (unused) too | RECOMP_ORIGINAL_GLYPHS=1 |
| Loading fade (the pre-match controls card, Duke buttons and "PRESS THE WHITE BUTTON", is never shown; the picture fades to black on BEGIN_LOADING.fng, holds through the card and the spinner screen, and fades the match in once a frame draws the arena) | always on, every presentation | `tip_1.tga` drawn black by hash (`make_glyphs.py` `BLANK_TEXTURES`, `hitz_glyphs.c`); `backend_d3d11.c` `fade_frame` (triggered by `hitz_fe_screen` on the loading package; in when the card is gone and a frame draws over 200 times) | none |
| No intro movie at all, the game's or a mod's: straight to the title screen | SKIP INTRO MOVIE / `[startup] skip_intro_movie` 0/1 (default 0; a preference, not in the presets; read at start-up by `kernel_path.c`, live from the menu) | `hitz_movie.c` (`hitz_movie_set_skip`: on Z_FMV.fng the mod-movie path's black, silent cover and A pulses, with nothing to play) | skip_intro_movie=0 |
| Fast boot screens (FAST: x6; SKIP: x12, hidden, logo movies skipped, ~5 s to the intro movie) | FAST BOOT / `[startup] fast_intro` | `host_time.c` (`xbox_time_ff_*`), `main.c`, `kernel_bridge.c` (ends at the first movie), `recomp_manual.c` (`skip_intro`: Z_MidwayLogo -> Z_FMV), `backend_d3d11.c` (hidden), `ohci.c` (pauses during USB bring-up) | fast_intro=0 |
| Frame rate cap, VSync, render scale (Auto: the display's lines up to 1080; Enhanced uses it), MSAA, anisotropy, fullscreen, stretch | FRAME RATE, VSYNC, RENDER SCALE, ... / `[display]` keys | `backend_d3d11.c`, `config.c` | per row |
| Smart defaults, per-monitor DPI | — | `main.c`, `backend_d3d11.c` defaults | — |
| FXAA / sharpen / colour (final image, includes HUD) | SMOOTH EDGES, SHARPENING, COLOR / `[post] fxaa sharpen color` | `backend_d3d11.c` `k_hlsl_post` | per row |
| Ambient occlusion | AMBIENT OCCLUSION / `[post] ssao` 0-2 | `backend_d3d11.c` 3D post section (`k_hlsl_ao`, `ssao_run`) | ssao=0 |
| Bloom (low) | BLOOM / `[post] bloom` | same | bloom=0 |
| Arena haze | ARENA HAZE / `[post] haze` | same | haze=0 |
| Ice sheen (light-bank glints) | ICE SHEEN / `[post] sheen` | same (`sheen`, `iceworld`) | sheen=0 |
| Ice scratches | ICE SCRATCHES / `[post] scratches` | `backend_d3d11.c`: `scratches()` and the `mark` pass after the AO composite (`ps_mark`): the scratched-ice base, a web of straight skate marks and frost that take the sheet towards cool white; it starts nearly fresh and ages over a period, on game time (`wear_now`: the period's elapsed seconds at 0x004921C8; still while paused, at stoppages and in replays) | scratches=0 |
| Ice wear | ICE WEAR / `[post] wear` | `backend_d3d11.c` (`wear_skate_draw`, `wear_frame`, `wear_passes`, `vs_wline` / `ps_wline`, `vs_wbake` / `ps_wbake`, the `mark` pass), `hitz_wear_reset` (new match, menus, intermission): what the skaters do live: brief cuts behind the skates, snow from hard stops, the goalies' creases scuffed, and the base aged further where play has been | wear=0 |
| Soft ice reflections | REFLECTIONS / `[post] reflections` 0 sharp, 1 soft, 2 softer, 3 realistic (the code's "contact"), 4 modern (the default) | `backend_d3d11.c` (`refl_prepass`, `refl_draw`), `d3d11_rc_hlsl.h` (`irf`) | reflections=0 |
| Experimental "enhanced ice" (old, off) | ICE (F1 list only) / `[ice] mode` | `d3d11_rc_hlsl.h` `ice_post`, `hitz_ice_textures.h` | mode=0 (default) |
| In-game RINKMASTERED OPTIONS screen (the "Rinkmastered" branding for the recomp's options) + exit / clear-progress prompts | Pause > Options > RINKMASTERED OPTIONS, F1, controller Back | `hitz_menu.c` (drawing), `backend_d3d11.c` (`gm_*`, `quit_*`), hooks `0xC7A20`, `0xFB840`, `hitz_fe_patch.c` | F1 menu is the fallback |
| Controls screen with remapping (Options > Controllers, the pause menu's CONTROLLERS, and Rinkmastered Options > CONTROLLERS...): per-pad button swaps applied only during play, vibration per pad, apply to all, help; slides in and out with the game's own transitions | on by default; `RECOMP_NEW_CONTROLS=0` keeps the game's screen; remaps in `[controls] padN`, `vibrationN` | `backend_d3d11.c` (`cc_*`), `hitz_menu.c` (`hm_controls_region`, `hm_draw_controls`), `hitz_pads.c` (`controls_apply`, `hitz_pads_screen_input`, `hitz_pads_raw`), `hitz_fe_patch.c` (`patch_controllers`) | RECOMP_NEW_CONTROLS=0 |
| Title screen takes any face button: on "PRESS START BUTTON" (title.fng) A, B, X or Y press Start too, as modern games do; Back stays the Rinkmastered menu's. A button still held from skipping the intro movie does not count until it is released | always on | `hitz_pads.c` (`hitz_pads_title`, in `hitz_pads_get_state`), `recomp_manual.c` (`fe_trace`: title.fng on; bg.fng / mainmenu.fng load under it; it ends 0.4 s after Start goes through) | - |
| Reset progress (deletes the saves, restarts) | Options > RESET PROGRESS (where SAVE OPTIONS was) | `hitz_fe_patch.c` `patch_options_reset` (sends RECOMP RESET), hook `0xFCA40`, `kernel_path.c` `hitz_clear_progress`, `backend_d3d11.c` `clear_and_restart` | — |
| Autosave: settings after every match (instead of the trivia save prompt) and on leaving Options; the season / tourney when its central screen returns after a match and when it is left for the main menu; a new one takes the first free slot. Franchise: FRANCHISE.db loaded by itself at the first main menu (LOAD FRANCHISE gone, NEW FRANCHISE centred in its box), every franchise team in memory saved after a match, on leaving it and when one is removed; at most 5 teams (the file's slots); leaving asks only "ARE YOU SURE YOU WANT TO LEAVE FRANCHISE?". All three season slots taken: the game's slot screen once. A disk icon (bottom right of the 4:3 picture, fades, at least ~1 s) shows each save. The game's SAVE entries are gone (franchise too) | SKIP TRIVIA / `[saves] skip_trivia` (default 0) | `hitz_autosave.c` (the game's save job, no screens; docs/SAVES.md), hooks `0x11D070` (trivia), `0x135D40` (trivia skipped), `0x2B2631` (pump), FE trace (`hitz_autosave_screen`); `kernel_path.c` `hitz_save_slots_used` / `hitz_save_read`; Choose Franchise wrappers `0xD66C0` / `0xD6530`; `backend_d3d11.c` `save_icon_frame`; `hitz_fe_patch.c` `remove_menu_entry`, `patch_choose_franchise`, `patch_franchise_exit` | — (always on) |
| Menu patches (built by the game at start-up) | — | `hitz_fe_patch.c`, `kernel_path.c` (`s_patch_dir`) | `RECOMP_NO_PATCHES=1` |
| Full models at any distance: the game swaps the skaters (3 versions: 1,467 / 1,849 / 2,602 triangles, at 15% and 40% of the screen's height), goalies (2) and fans (2 and a flat picture) by their size on screen, seen as a jump when the camera closes in | MODEL DETAIL / `[display] model_detail` | `recomp_manual.c` `model_detail()` sets the game's own limits (`0x4DDEF4` / `F8` players, `0x2B9EBC` / `C0` crowd), from `sub_00037210_enter`; the referee, heads and rink have one version only; shadows and the ice reflection keep the small model the game always gives them | model_detail=0 |
| Player portraits at their true shape on every screen (the game stretched them 6-38% wide, most on the in-game goal / penalty panel) | — | `hitz_fe_patch.c` (`patch_portraits`, `HITZ_PORTRAIT_SHAPE` 0.77: each "portrait" object's box narrowed at its height, centred; matchup.fng left alone; the goal / penalty card shows team logos in the same box, so `recomp_manual.c` `card_picture` gives a logo the game's own width back); the Studio cuts portraits to the same shape (`nhl.PORTRAIT_SHAPE`, docs/MOD_FORMATS.md). A setting: PLAYER PORTRAITS / `[display] portraits` (read by `kernel_path.c` before the menus are patched, so a change shows at the next launch) | PLAYER PORTRAITS OFF (the Original presentation) |
| A mod's uniform backs, digits and name letters in matches (the game builds each player's back on the CPU from them, so they are written into its jersey bundle at start-up; docs/MOD_FORMATS.md "Uniforms") | the mod's `textures/uniforms/` | `hitz_jersey_patch.c`, `kernel_path.c` | `RECOMP_NO_PATCHES=1` |
| Bug reports for testers: F12 saves one zip with the last 5 seconds of frames, the moment of the press, the game's RAM, the log and settings (user name taken out), for the tester to send with a few words (docs/DEVELOPING.md, F12) | F12 in game, in test builds (RC / preview); a release only with `[debug] bug_reports=1`, `RINKMASTERED_BUG_REPORTS=1` or `--bug-reports` (`dev_keys`, Ctrl+F12 too) | `hitz_report.c` (zip, JPEG, worker thread), `backend_d3d11.c` `bugcap_frame` (frame ring, read back), the autosave disk icon while writing | bug_reports=0 |
| Clips for trailers: the last 20 seconds saved as a video after the moment has happened (F9), recordings with sound, the same replay rendered in Original and Enhanced, a 3 second clip of the jerseys on Choose Jerseys and a tour that films every NHL team there (docs/DEVELOPING.md, F9). In the pause menu's Replay, Hide Help also hides the target ring and the players' markers on the ice, always (`clips_hide`) | F9 in game with the tester keys (test builds), or `[clips] keys=1`; capturing only after the first F9; Windows only | `hitz_clips.c`, `hitz_clips_render.h`, `hitz_clips_tour.c`, the hook `sub_000B8580_enter`, `hitz_teams.c` `hitz_teams_nhl` | Ctrl+Shift+F9, or `[clips] enabled=0` |
| Boost trails in the mod's colours: the game reads each skater's two trail colours from his jersey texture in guest memory (texels (105, 210) and (8, 210), the sleeve at the shoulder and its outer edge), which a mod's jersey never changes (it replaces the picture on the GPU); the same two places are read from the mod's picture instead (3x3 average, at its scale) | always, when the active mod replaces the jersey | wrapper `sub_0014A0F0` in `recomp_manual.c` (the uniform table 0x491FC8: entry +8 -> +0x14 -> D3D texture, Data +4 (physical: its texels at the 0x80000000 mirror), Format +0xC); `backend_d3d11.c` `hitz_mod_tex_pixels` (key, PNG read, cache); trails drawn by 0x30320 from player +0x1B64 / +0x1B68 | no mod jersey for that uniform |
| A mod's name and number places on each team's back, and font-drawn glyphs in boxes of their own: taller, bolder letters, condensed for long names (the Studio's Numbers tab, Placement; docs/MOD_FORMATS.md "Names and numbers on the back") | the mod's `textures/uniforms/backs.ini` | `hitz_backs.c`, entry hooks `sub_00149A40_enter` / `sub_00149B30_enter` / `sub_00149950_enter` in `recomp_manual.c` | no `backs.ini` |
| Numbers on the arms, per team (the Studio's Numbers tab, "Sleeve numbers"; docs/MOD_FORMATS.md "Sleeve numbers"): the skater's unused arm quads, drawn from rows added below each player's back, at the jersey's own resolution | SLEEVE NUMBERS / `[display] sleeve_numbers` 0/1 (default 1; off in the Original presentation; live, `hitz_backs_set_sleeves`); `arm=1` in the mod's `backs.ini`, the team's back 256x290 | `hitz_backs.c` (the stamp from `sub_00149A40_enter`; the arm materials and texture coordinates from `sub_0001CD90_enter` / `sub_0001C480_enter`), `hitz_jersey_patch.c` (taller backs) | the team's sleeve numbers off |
| Mods (overlay folder, per-mod saves) | `[mods] active=<name>` | `kernel_path.c` (`mod_init`) | active= (empty) |
| Choosing the mod in game: RINKMASTERED OPTIONS > MODS..., a page of its own (the installed mods by title, NONE (ORIGINAL) first, the one in play marked; the help line shows the highlighted one's author, version and description). A on another asks "restart now?": YES saves it and restarts the game, NO goes back to the page | `[mods] active=` | `backend_d3d11.c` (`IT_MOD`, page 3, `mods_refresh`, `mod_help`, `mods_back`, `mod_save_and_restart`, `restart_game`), `hitz_mods.c` (`hitz_mods_list`) | NONE (ORIGINAL) |
| Parts of the mod in play ON / OFF: MODS..., A on the mod in play (CUSTOMIZE): TITLE SCREEN:, MENU PICTURES AND FONTS:, only those the mod has (teams, players and announcer calls are the mod itself: no switch, by the user's call). B with a change asks "restart now?"; NO keeps it for the next launch. INTRO MOVIE: for a mod's own intro movie | `[mods_off] <mod>=title,menus,movie` | `hitz_mods.c` (`hitz_mod_parts`, `hitz_mod_off_load` / `_save`), `backend_d3d11.c` (`PARTS`, page 4, `parts_load`), `kernel_path.c` (`hitz_mod_off`) | all ON |
| A mod's own intro movie in place of the game's (any length up to 5:55, any shape, shown whole with its sound; the game's movie runs hidden under it as the screen's clock, swapped for its 6-minute Mocap.avi when the mod's is longer, and skipped when the mod's ends; a button skips both) | mod file `movies/intro.mpg` (the Studio's Mod page > Intro movie), MODS... INTRO MOVIE: ON / OFF | `hitz_movie.c` (pl_mpeg, `third_party/pl_mpeg.h`; decoding on a worker thread), `backend_d3d11.c` (`movie_frame`), `recomp_manual.c` (`fe_trace`: Z_FMV.fng), `kernel_path.c` (`hitz_movie_init`, the FMV.avi -> Mocap.avi swap), `hitz_pads.c` (A pulsed to skip the game's), `apu_xaudio2.c` / `apu_sdl3.c` (`hitz_movie_audio`); Studio `movie.py`, `pages.js` `introMovie` | the game's movie |
| A mod's see-through menu frames: overlapping tiles drawn as one layer, panels and gap strips in the mod's colours (docs/MOD_FORMATS.md "Menu frames") | mod.ini `menu_frame_layer=1`, `menu_band=`, `menu_panel=` | `backend_d3d11.c` (`s_pack_kit`, `kit_begin`, `kit_flush`, `kit_black`) | off |
| Mod packages (`.hitzmod`, a zip of the mod folder) dropped into `mods\` are unpacked at start-up when new or changed; a folder made in the Studio (no `.package` stamp) is never replaced; of several packages of one mod only the newest file is unpacked | `mods\*.hitzmod` | `hitz_mods.c` (`hitz_mods_unpack`: zip + inflate), `kernel_path.c` (`mod_init`); the Studio's `modpkg.py` | delete the package |
| The title screen's line under the logo, after the intro movie: the RINKMASTERED tab under the game's own logo (the launcher's lockup V1, the project's art: `scripts/make_title_tab.py` -> `hitz_title_tab_data.h`; two layers in FIRE GROUP, the plate behind the puck, the letters in front, through `title_puck_ps2.tga` / `256_128.tga`; the whole logo raised 10 units), the line RINKMASTERED under a mod's logo, or a mod's text or picture; a mod's title pictures load at once (no frame of the game's logo first); a mod's whole title picture (16:9, fills the screen), the fire and the logo can be hidden | mod.ini `[mod] subtitle=` / `subtitle_image=` / `subtitle_show=0` / `title_image=` / `title_logo_image=` / `title_fire=0` / `title_logo=0` / `title_puck=0` / `title_logo_x` `_y` `_scale` / `subtitle_x` `_y`; the Studio's Mod page has a title screen editor (`titleEditor`, pages.js) | `hitz_fe_patch.c` (`patch_title`, `title_tab`, `image_obj`, `hide_obj`, `place_obj`: title.fng), `kernel_path.c` (`mod_init`), `backend_d3d11.c` (`pack_init`: the pictures in place of `256_128.tga` and `TITLE_SCREEN.tga`; `ws_squeeze`: the picture keeps its 16:9 shape and covers the screen, and that frame is presented whole instead of as the menus' 4:3 middle); the editor's sizes and the game font text (`title_asset`, `_font_text`, modpkg.py) are measured from captures | no mod: the edition's line |
| Mod textures (Dolphin pack import) | `mods\<name>\textures` | `backend_d3d11.c` (`mod_tex_key`, `pack_scan`), `scripts/mods/gc_textures.py` | delete/rename the folder |
| Hitz Mod Studio, team-centred (2026-12-11): Teams (`static/teams.js`: a rail of teams, NHL / Others; each team's tabs Overview, Players, Logo, Uniforms in a stage + inspector shell, `static/shell.js`, `teamtabs.js`; each team saves on its own, edits kept while moving between teams, a dot marks unsaved ones; `core.js` the shared state and per-team dirty tracking), NHL Rosters (`static/rosters.js`, `rosters.py`: today's NHL with every team's whole roster rated, what a save changes per team, swaps compared side by side, dials that re-rate the league live, a tough guy on every team; saved for one team or all; sizes, positions, NHL.com portraits, players appended as new records, ratings from the rating model (`ratings.py`: EA SPORTS NHL attributes learned from NHL stats and EDGE, placed on the game's scale; docs/NHL_IMPORT.md)), Import (saved as a whole: players and lineups from another roster mod (`lineups.py`: a GameCube mod's zip or folder, or another mod of this game; its teams, 11 players, positions, starters and ratings kept, each player matched to today's NHL by name for his portrait, number, handedness, height and weight; docs/NHL_IMPORT.md "Another mod's players and lineups")), Tools (rebuild all uniforms / logos, find a player), Mod (`static/pages.js`); `static/app.js` the top bar. Logos: current team logos in the game's style, new 3D logo models; their SVG renders are cached on disk (`logos.source_logo`) and made ready in the background when a mod opens (`server.warm`). Uniforms (keep the game's, swapped dark-at-home, or stripe templates: `jerseys.py`; the editor `static/uniforms.js` / `.css`, kept between teams with its 3D view and recent previews: the flat sheet with draggable hem / cuff / sock / crest handles, regions and compare views, colours with the logo's palette, placement, number colours; a 3D view, the default, `static/model3d.js` with three.js in `static/vendor/`: the skater as the game shows him on Choose Jerseys, from the game's own model, pose and helmet, wearing the live sheet and the team's helmet, studio-lit) | `modstudio.bat` | `scripts/modstudio/` (`nhl.py` the NHL import and portraits, `logos.py` / `logo3d.py` the logos, `ratings.py` the rating model (`ratings.py learn` re-learns `data/rating_model.json`), `nhl_report.py` the same import as Markdown tables for tuning it: `nhl_report.py MTL EDM`, `--league`, `--speed-skill`, `--team-spread`, `--grit`, `--tough`; `hitzdata.py` the database layouts and the game's name key; `faces.py` / `facegen.py` a player's head and face, borrowed from a game player or made from his headshot; each team's Faces tab `static/faces.js` and `static/head3d.js` his head in 3D: docs/MOD_FORMATS.md "Heads and faces") | — |
| Studio Menus page (2026-12-15): every image of the front end replaceable, at any size (2x, 4x ...). Screens draws a menu from its own layout and a click picks the image under the pointer; Images lists them by kind, with the originals as a .zip at 1x / 2x / 4x and edited files loaded back by name. Kept in the mod as `textures/menus/<KEY>_<id>.png` | the Studio, top bar > Menus; docs/MOD_FORMATS.md "Menu pictures" | `scripts/modstudio/menuart.py`, `static/menus.js`, `static/menus.css` | put the image back (nothing replaced: the game's art) |
| Studio Commentator page (2026-12-12, first cut, player calls only): each player's 13 announcer contexts, the game's own take (decoded from `BaSpeech`; a reference player's for ones the announcer never called) next to the mod's new take, made with the user's own Fish Audio voice model (text to speech only; key and model in `%LOCALAPPDATA%\NHLHitz2003\studio\fish.json`, never in a mod), the spoken name as written by default (Fish reads most names well; the NHL pronunciation guide's respelling is a button, written in lower case since s3-pro spells capitals out letter by letter); a Pace (Fish `prosody.speed`, default 1.1) and "match the original's length" (a take off by >10% is remade once at a scaled speed); a Whole roster job (server thread, 3 calls at once, `/api/commentator/batch`) that makes every missing take from each player's saved name and lines; a Teams view for the 10 team calls (city, full name, nickname) of renamed or new teams (the game has calls for every slot), with a spoken city and name per team; takes in the mod's voice library `speech/voice/<nhl id | team abbr>/` with `voice.json`, mapped to game ids by the mod's speech players.txt / teams.txt (a re-import that renumbers players keeps their voices). At start-up the exe writes them into its own copy of the announcer bank (`patches\Sound\BaSpeech.hdr/.dat`, `hitz_speech_patch.c`): new ids appended to the player lookups, one cache entry per context, clips ADPCM-encoded and appended to a one-time copy of the .dat; rebuilt only when the takes change. Each team page has a Commentator tab too (`teamTab`): the team's calls, then its players' calls with counts, the same rows, and a "Make the missing calls" job for that team; the voice settings and league-wide jobs stay on the Commentator page. A "One call" mode on that page lists one context (say p180) for a team's or every player, with the default line in all, Redo all listed and A/B (`/api/commentator/context`). Uploads (2026-12-19): every call row (player, team, one call) takes the user's own recording, any audio file (`POST /api/commentator/upload`, raw body; ffmpeg from the Studio pack, WAV only without it), made into the slot's format like the Fish takes (22050 Hz mono, silence trimmed with the breath edges kept, peak levelled; at most 10 s), its file name kept in voice.json `uploads`. Without a Fish key the page shows only that: a short "Your recordings" card with a link to set Fish up, no Make / Redo / batch controls, no lines | `modstudio.bat`, Commentator tab (`#commentator/<player id>`), team page `#teams/<abbr>/commentator` | `scripts/modstudio/commentator.py`, `static/commentator.js`, `native/src/hitz_speech_patch.c` (called from `kernel_path.c` mod_init); `scripts/speech/` (`speechbank.py` the bank, `fishgen.py` Fish TTS and slot levelling; docs/MOD_FORMATS.md "Speech") | — |
| Native controllers (no USB bring-up; hot-plug; rumble) | `[input] native_pads` | `hitz_pads.c`, XAPI wrappers in `recomp_manual.c` | native_pads=0 |
| 6 players, 3v3 (rings, icons, bars, pause screens for pads 5-6; mini games stay at 4) | `[input] players` | `scripts/xbe_patches.py` / `gen_patches.py` set `players8`, `hitz_pads.c`, `hitz_fe_patch.c` (rings, icons); docs/SIX_PLAYER.md | players=4 (or build with `HITZ_PLAYERS8=0`) |
| SDL3 controllers (up to 8, any kind, Steam Input), each joining on its first button press, with a note on screen | `[input] backend`, `[input] join`, `[display] pad_notes` | `overrides/sdl3_pads.c`, `overrides/xinput_device.c` (SDL3.dll loaded at run time) | backend=xinput |
| Controller hot-plug on the USB path (pads 2-4 follow XInput) | — | `ohci.c` (`s_hotplug`) | `RECOMP_USB_HOTPLUG=0` |
| Controller Back = settings | — | `usb_gamepad.c` (Back hidden from the game), `backend_d3d11.c` `pad_open_poll` | — |
| last_run.log | — | `main.c` | redirect stderr yourself |
| 8 hardware pad slots (6/8-player groundwork) | — | `scripts/xbe_patches.py` (set `pads8`), `hitz_pads.h` (`HITZ_PAD_SLOTS_VA`) | — (4-player play unchanged) |

RINKMASTERED OPTIONS (formerly RECOMP SETTINGS; "Rinkmastered" is the branding for everything the recomp adds) has two pages. The top one: PRESENTATION (ORIGINAL / ENHANCED, CUSTOM when the
customize rows match neither), QUALITY under it while it reads Enhanced (HIGH / LOW: Low is Enhanced with render scale 2x, no
anti-aliasing or smooth edges, no ambient occlusion and Soft reflections, for weak graphics cards; the top page's rows are built by
`gm_top`), FULLSCREEN, CUSTOMIZE..., CONTROLLERS..., EXIT GAME (resetting progress is
Options > RESET PROGRESS in the game's own menu now). CUSTOMIZE... (B goes
back up) is one scrolling page in four sections, each under a title row the highlight passes over
(`IT_HDR_*`, `HmRow.header`): DISPLAY (FULLSCREEN, RENDER SCALE, WIDESCREEN, HUD AT EDGES, STRETCH IMAGE,
FRAME RATE, VSYNC), IMAGE QUALITY (ANTI-ALIASING, SMOOTH EDGES, TEXTURE FILTER, MODEL DETAIL, SHARPENING, COLOR),
ARENA AND ICE (AMBIENT OCCLUSION, BLOOM, ARENA HAZE, ICE SHEEN, ICE SCRATCHES, ICE WEAR, REFLECTIONS) and GAME
(REPLAY TRANSITIONS, SLEEVE NUMBERS, PLAYER PORTRAITS, FAST BOOT, SKIP INTRO MOVIE, SKIP TRIVIA). The lists are `GM_TOP` / `GM_ADV` in `backend_d3d11.c`;
labels and help lines are `gm_label` / `gm_help`. The presets are the `PRESETS` table (columns Original, Enhanced, Enhanced Low; Original: 1x,
4:3, every enhancement off, fast boot off; Enhanced: the user's own settings as of 2026-12-11, including Modern reflections (Realistic until 2026-12-20) and both ice options, and what a new install starts with: the settings defaults equal it). Fullscreen, vsync and replay transitions are
not part of a preset. The F1 screen keeps the flat list of every setting.

## Entry hooks (`native/src/recomp_manual.c`)

| Hook | Guest function | Why |
|---|---|---|
| `sub_00023E70_enter` | projection builder | widen the camera aspect (return address `0x1108C`) during a match session |
| `sub_00037210_enter` | stadium cull-plane builder | widen the 4:3 projection copy at `0x359720` in wide frames, so the crowd is not culled; and the model limits of MODEL DETAIL |
| `sub_000A61B0_enter` | match update callback (defined after the platform `#if`, both builds) | marks the match session (widescreen gating) |
| `sub_000C7A20_enter` | pause screen message handler | FEHash("RECOMP SELECTED") `0x18CC126E` opens RECOMP SETTINGS |
| `sub_000FB840_enter` | main menu message handler (vtable `0x2C52C4` slot 2) | FEHash("RECOMP EXIT") `0xE6C572BF` (the patched package's answer to B) opens "exit game?" |
| `sub_000FCA40_enter` | options screens' message handler (vtable `0x2C5544` slot 2) | FEHash("RECOMP RESET") from Options > RESET PROGRESS opens "reset progress?" |
| `sub_00129140_enter`, `sub_001289F0_enter`, `sub_00128E10_enter`, `sub_001292C0_enter` | the in-game card (olbio.fng) filled with a team's logo (the first) or a player (the others) | its one picture box follows what goes in it: full width for a logo, the portrait shape for a player (`card_picture`) |
| `sub_0011D070_enter` | trivia screen update (this = the screen) | answers the "save your settings?" prompt with a silent save (or skips trivia): `hitz_autosave_trivia` |
| `sub_000DBD90` (wrapper of `_gen`) | Choose Teams builds its team list (this = the screen; +0x168 team numbers, +0x568 count) | the mod's extra NHL teams go in with the league, in the mod's order: `hitz_teams_list_built` (mod.ini `[teams]`, docs/MOD_FORMATS.md) |
| `sub_000DFE40` (wrapper of `_gen`) | Choose User Teams builds its "replace team" list (this = the screen; +0x144 slots, +0x18C count, +0x190 the season) | the mod's extra NHL teams can be swapped into a season, which keeps 30 teams (`hitz_teams_replace_list`) |
| `sub_000FF5F0`, `sub_00116E40` (wrappers of `_gen`) | Playoffs' and Tourney's seeding pools (this = the screen) | the mod's extra NHL teams in the pools, after the NHL teams (`hitz_teams_playoff_pool`, `hitz_teams_tourney_pool`) |
| `sub_0018EE70` (wrapper of `_gen`) | a team's jerseys (thiscall (team, with throwbacks), returns how many) | a team with art 30+ (a mod's Vegas, Seattle) gets the alternate too when its teams.db byte 185 is 3: `hitz_teams_jerseys` (docs/MOD_FORMATS.md "Alternate jerseys") |
| `sub_00149640` (wrapper of `_gen`) | a side's jersey and goalie gear name parts (thiscall (side, kind, team record, art out, letter out, gear out)) | when the side wears the alternate (kind 2) and the mod gives it its own goalie gear (alts.txt lists `<art>_g3mask`), the gear suffix becomes "3": `hitz_jerseys_alt_gear` (docs/MOD_FORMATS.md "Goalie gear") |
| `sub_00135D40_enter` | next full FE screen | `[FE] screen <name>` trace; the first time, `hitz_teams_boot` (franchise unlocks onto the twins, docs/MOD_FORMATS.md "Franchise") |
| `sub_00135D40` (wrapper) | queue the next full FE screen by name | SKIP TRIVIA: the after-match `trivia.fng` is never queued, the front end moves on as trivia's end would: `hitz_autosave_trivia_queue` |
| `sub_000C66F0_enter` | the match's own overlays (this, name) | a `period_*` name (the period summaries, which the two hooks above never see) is an intermission: `hitz_wear_reset`, the ice is fresh again; `[FE] overlay <name>: fresh ice` |
| `sub_001A7990` (wrapper of `_gen`) | franchise: a tour opponent's slot by its nickname (thiscall, one argument) | answered with the 2003 slot (`hitz_teams_franchise_slot`), so a mod's renames cannot break the tour |
| `sub_000D3D40` (wrapper of `_gen`) | the season calendar's page (first and last cell, weekday names' shift) | a mod's season (`season=` in mod.ini) has its own weekdays: `hitz_season_month` (docs/MOD_FORMATS.md "More NHL teams") |
| `sub_001D1980_enter` | the announcer loads the names of a match for one name part (thiscall: part, ids, count) | the calls with player ids get both whole rosters (22), not the line-ups only, so a player brought in during the match is named too (docs/MOD_FORMATS.md "Speech"); `[SPEECH] names for ...` in the log |
| `sub_0003F680_enter`, `sub_000581B0_enter` | a match loads its stadium (pack, rink model, crowd) and its rink size | the mod's extra NHL teams' stadiums as NHL arenas, or junior rinks in franchise (`hitz_teams_stadium`, docs/MOD_FORMATS.md "More NHL teams") |
| `sub_000D66C0` (wrapper of `_gen`) | Choose Franchise's constructor (thiscall, one argument) | full at 5 franchise teams (FRANCHISE.db's slots; the game's limit is 16): `hitz_franchise_screen` |
| `sub_000D6530` (wrapper of `_gen`) | Choose Franchise moves its cursor (thiscall: direction, sound) | steps over the hidden LOAD FRANCHISE row: `hitz_franchise_nav_before` / `_after` |
| `sub_00064DC0` (wrapper of `_gen`) | a player-type object starts a move (thiscall: move, flag, arg; moves 0xB / 0xC are the ref's puck drops, table at 0x2EB2D0) | ref trace (2026-12-11: the ref who slides away at faceoffs): the object that plays a drop is the ref (`g_hitz_ref_obj`), his moves logged as `[REF]` |
| `sub_0001C480`, `sub_0001CD90` (wrappers of `_gen`) | the skinned and rigid model draws (thiscall; 0x1CD90 one stack argument) | head viewer (`hitz_headview.c`, `RECOMP_HEAD_VIEW` / `RECOMP_NO_HELMETS`): notes each head's place and axes, sets the hair material's flag, logs `[PARTS]`. The backs trace's `_enter` hooks still run inside `_gen` |
| `sub_0001E760` (wrapper of `_gen`) | the helmet's draw (Equip.pck he00_0 / he01_0, models at `[0x30B16C]` / `[0x30B250]`), from the equipment draws 0x1B68E0 and 0x1B6BC0 | skipped while helmets are off |
| `sub_00023490`, `sub_00023C50` (wrappers of `_gen`) | set the view matrix (0x23C50: kind 1 -> 0x3597A0, 2 -> 0x359760 view, 3 -> 0x359720 projection) | head viewer: the view turned and zoomed about a head for the call |
| `sub_00071480` (wrapper of `_gen`) | the ref's constructor (after new 0x34A0, one call site) | the ref fix (2026-12-11): clears +0x3410..+0x342B after it (the whole object zeroed first is wrong: not needed, and kept out); the shared base constructor leaves +0x3410..+0x342B unset (a velocity offset), and on reused memory he slid off at every faceoff. `RECOMP_REF_ZERO=0` off |
| `sub_000F39F0_enter` | the franchise globe's constructor | `RECOMP_FRANCHISE_ROUNDS` testing switch (`hitz_teams_globe`) |
| `sub_00176AD0_enter` | FE pop-up package | `[FE] pop-up <name>` trace (save prompts are found this way) |
| `sub_000CDF90_enter` | the shared FE screen message handler (thiscall on the screen, message hash first) | Choose Season's slot rows: focus, load and delete (`hitz_season_msg`, docs/SAVES.md "Choose Season") |

Guest addresses worth knowing: `0x359720` projection copy and `0x359760` view copy (row-major,
world z up; the culling code keeps them; the 3D post passes snapshot them while 3D is drawn),
`0x44D898` FEng manager, `0x2C52C4` main-menu screen vtable, `0x2C0320` pause screen vtable.

## The front end (FEng) and the patches layer

Menus are EA Black Box "FEng" packages inside `FE/packages.cmn` (an RLTE bundle). Names hash with
FEHash (`h = -1; h = h*33 + upper(c)`, guest `sub_00172650`). Objects, scripts and message
responses are decoded by `scripts/mods/feng.py` (`python feng.py dump PAUSE_LIST_OPTIONS.fng`).

The game patches its own menus at start-up (`native/src/hitz_fe_patch.c`, called from
`mod_init` in `kernel_path.c`): it writes `%LOCALAPPDATA%\NHLHitz2003\patches\FE\packages.cmn`
with
- Pause > Options: a RINKMASTERED OPTIONS button cloned from ADVANCED OPTIONS, wired into the list's
  wrap-around; its ACCEPT script fires `RECOMP SELECTED`.
- Main menu: a 2x2 prompt grid, `[A] SELECT [LB] HELP` / `[B] QUIT [View] RINKMASTERED` (BACK_BUTTON.tga
  and the View slot added as resources), and a package response turning Pad_Back into `RECOMP EXIT`.
  Labels there are centred (Sj 5), so copies are placed by text width (`ital_width`, MED_ITAL_15's
  advances) to start 13 units right of their icon, as the originals do.
- Main menu help page (H_MAINMENU): a RINKMASTERED OPTIONS line under OPTIONS, with the View glyph inline
  (help-font code 149). Pause lists (PAUSE_LIST_MAIN, _FRANCHISE): `[View] RINKMASTERED` left of `[A] SELECT`.
  These three are extras: a mod lacking them keeps its own; the first two are required.
- The View glyph has no Duke counterpart: it takes `circle_hilight.tga`'s place (no package names it, no
  session drew it), which the glyph layer draws as View. `clone_object` moves every position any of the
  object's scripts keys (the pause A icon's Init and APPEAR keys differ).

The edition's names live in one header, `native/src/hitz_brand.h` (`HITZ_EDITION`, `HITZ_FULL_NAME`,
`HITZ_OPTIONS_NAME`; "Reignited Edition" until 2026-12-12); menus take `hitz_caps()` of them. They feed the options screen,
the prompts, the pause button, the help line, the Quit help ("CLOSE NHL HITZ 2003
RINKMASTERED") and the window title, and they are part of the menus' cache stamp: renaming the
edition there rebuilds the patched menus on the next launch.

There is nothing to run by hand and no launcher has to know about it: every launch path starts the
same exe. `patches\menus.stamp` records `FE_PATCH_VERSION`, the edition names, the source file, its size and its time;
any change rebuilds the file (well under a second). The source is the active mod's
`FE\packages.cmn` when the mod has one, else the disc's, so the patches layer is served before the
mod layer. If the packages are not what the patch expects, the patched file is deleted and the
original menus are used (F1 and the controller Back button still open the settings). The event
names live in `hitz_fe_patch.h` and are shared with the hooks. **Bump `FE_PATCH_VERSION` whenever
the patch changes.** `RECOMP_NO_PATCHES=1` turns the layer off. `hitz_fe_patch.c` builds on its
own as a test tool (`cl /DHITZ_FE_PATCH_TEST hitz_fe_patch.c`, then `fetest <in.cmn> <out.cmn>`).

The settings screen itself is drawn by the recomp (`hitz_menu.c`) with the game's own fonts
(`FE/fonts.cmn`: TITLE_18, MED_BOLD_16, MED_ITAL_15; glyph table + DXT3 atlas) and arrows / A-B
icons (`FE/images.cmn`), in the in-game pause menu's layout (`PauseMenu_SEASON.fng`; 640x480 design
space, centre origin): a black panel of rounded outlined boxes drawn anti-aliased (header with the
title and a page tag, the blue help strip, no side bands,
a centred list across the panel whose values share one column). The "exit game?" / "reset progress?"
prompts use the same panel. It lives in a layered window over the game; the game is paused while
it is up. Check it with `RECOMP_MENU_DUMP=<file.bmp>` writes the overlay as drawn.

## The 3D post pipeline (`backend_d3d11.c`, "3D post-processing (before the HUD)")

Runs once per frame at the first 2D draw after 3D on a full-size target (or at the flip), so the
HUD and menus are never touched:

1. **Marks**: while drawing, player models (vertex-program draws) set stencil bit `0x80`, ice
   draws `0x40` (the game uses no stencil in matches). Cleared after the pass.
2. **AO** at half resolution from the depth buffer and the snapshotted projection; depth-aware
   4x4 upsample; players keep 25%.
3. **Composite**: `picture * ao * (1 - haze) + haze colour * haze`, plus on ice pixels the sheen
   (camera ray intersected with the ice plane z = 0, from the view snapshotted while the ice was
   drawn by a camera above it — the reflection camera is mirrored below) and the scratches.
4. **Bloom**: threshold 0.9 into quarter size, blurred, added back.

Soft reflections are separate: the game draws ice base, mirrored scene, then the ice again
translucent (`src alpha / 1 - src alpha`). At the first translucent ice draw the picture is
copied, halved and blurred; those draws blend against the copy in the combiner shader.
Contact (3, shown REALISTIC since 2026-12-20; 2026-12-11) also keeps a sharp full-size copy and a half-size height map (`ps_rhgt`):
the mirrored scene writes depth, so each reflected point lies behind the ice along its view ray, and
that distance times the ray's slope is its height above the ice. The combiner then takes the sharp
copy at the skates, the blurred one higher up, and raises the ice layer's alpha with height, so the
reflection fades into a copy of the bare ice taken right after the plain ice draws (`refl_plain`; fading
by covering it with the translucent layer left a silhouette, that layer's colour differs), so it is gone
by the knees (as on the PS2) and the boards' reflection with it: whiter ice. Modern (4, built as "Deep", the Enhanced High default since 2026-12-20) is the
same pipeline tuned toward Soft: heights over 4 units instead of 2 (the players whole, the boards and glass), sharp
where the reflection meets the skates (the players stay planted, not floating as on Soft) and Soft's blur from about
the knee (0.18 of the height scale), faded 15% at most. `irf.x` can carry a floor of blur at the ice (1 + floor;
Modern uses none). The hard stepped grey shapes beside the
players are the game's shadows, drawn over the ice: no reflections mode touches them. The
depth buffer's linear depth is 0.216 of the camera's view depth (the shadows, flat on the ice, give
it). The mirrored players are marked as players in the stencil too, so the stencil cannot tell them
from the real ones.

Scratched ice and ice wear (2026-12-11; they replaced the dark scratch lines and the screen-stamped
skate trails). The look was set with the user from photographs of rink ice: on the white of the sheet
a mark hardly shows, over the paint of a line or a logo it is plain, and the paint itself is a little
milky. The game's art is bold (the jerseys' weave is oversized), so the marks are too.

- The base (ICE SCRATCHES): `scratches()` is a web of skate marks in four sizes, from cuts that cross
  metres of ice down to a grain: straight, at every angle, of many widths and strengths, some with a
  haze of snow along them. Each mark has its own threshold and shows once the spot's level passes it.
  With it comes frost, in clouds and in blotches. The `mark` pass (after the AO composite, same blend:
  dest x (1 - s) + white x s) takes the ice towards a cool white by the marks and the frost; a groove
  also catches the arena light banks where the half vector is square to it (`glint`).
- The scratch table (for speed, 2026-12-11): each scratch's dice (threshold, centre, length, direction,
  bend, width, strength, snow) are rolled once into a small float texture (`ps_cells`, `mk_cells`:
  one row of cells per layer over the rink, three texels a cell, 144 x 164, 369 KB) instead of from
  about ten hashes in every pixel each frame; the layout goes in the constants (`co[4]`, `cy`). A cell
  whose line cannot reach the pixel is skipped before the rest of its maths. On the user's laptop the
  pass went from about 1.9-2.3x the composite's time to 1.5x early in a period and 1.8x at its end.
  The hash is chaotic, so the table's dice differ from the old per-pixel ones in about two cells in
  three: the same kind of ice, the lines in other places.
- Ageing (ICE SCRATCHES): the level starts low on a fresh sheet and rises over the period, all over,
  with the time since the sheet was fresh (two and a half minutes to full; past a used sheet the marks
  and the frost also grow stronger).
- Wear (ICE WEAR, one switch for everything the skaters do live): the sheet ages further where play
  has been. For that the
  skates are followed: each body's first draw is its skates (1017 indices for a skater, 1023 for a
  goalie); its vertex-program constants hold the bone palette (constants 96..179: bone byte b is rows
  96 + b .. 98 + b, model to a space with the ice at z = 0) and the rows that take that space to the
  screen (187..190). Undone with the game's own view and projection (guest 0x359760 and 0x359720) they
  give the player's placement in the rink, so the ends of each blade (fixed points of the foot bones,
  bytes 12 and 21) are known in rink coordinates every frame, on screen or off (`wear_skate_draw`). A
  blade on the ice that moves is a stroke (`wear_foot`), and every finished stroke is added to the wear
  map, a 256 x 512 R8G8 picture of the whole rink: red is wear (it raises the level and dulls the sheen
  a little), green is snow, from hard stops (the blade moving sideways, fast) and from the goalies in their
  creases. (Stop scrapes and crease wear had rows of their own until the user folded them into ICE
  WEAR, 2026-12-11.)
- Fresh ice (`hitz_wear_reset`): when a match loads, on the menus, and at each intermission.
- Skate cuts (with ICE WEAR): each stroke is also drawn live behind its skate, a straight cut between
  the blade's direction and the foot's, bright when made and gone within four seconds (the user:
  cuts that stay draw the eye, smooth or straight; a brief one is an accent, the texture is the wear).
  They live in a ring of 2048 segments, 16 bytes each, drawn as instanced strips at least a pixel wide
  into a full-size R8G8 mask (MAX blend: crossing cuts do not pile up) that the `mark` pass reads.
- The eye: the game's projection has w = z + 1 (m[15] / m[11]), so the eye sits one unit behind the
  view's origin. `ssao_run` adds that to the view's translation; without it a point of the ice lands
  up to 30 pixels off towards the screen's edges and the marks slide against the paint as the camera
  moves (found 2026-12-11; the sheen had the same error).
- The camera comes from the ice draw itself (2026-12-11): a fixed-function draw's constants hold its
  composite matrix (rows 0..3) and its model-view (rows 4..6), and the ice's model is the world, so the
  view, 1 / P00, 1 / P11 and the eye's distance follow from them. The guest's matrices at 0x359720 /
  0x359760 are the same on most frames but blank or stale on the frame of a camera cut (a faceoff, a
  replay): the marks were skipped or misplaced for that frame and the ice blinked. A frame whose marks
  were not drawn after a frame that had them is logged (`[WEAR] flip N: the ice marks were not drawn`).
- The rink is long in world y: about x -8.6..8.6, y -17.6..17.6, the ice at z = 0, a unit about a metre.
- Cost: the wear map (256 KB), the cuts' ring (32 KB, twice: its vertex buffer), a full-size
  two-channel target, one more full-screen pass over the ice, and two small instanced draws a frame.


Depth units: the culling projection's near plane differs from the render projection's, so
reconstructed positions are uniformly scaled (the rink spans ~2-5 units). Radii are tuned in
those units. Live tuning: `RECOMP_SSAO_CTL` (see DEVELOPING.md).

## Controllers (native pads) and USB

The game reads pads through eight statically linked XAPI calls (XPP section). With native
controllers on (the default), wrappers in `recomp_manual.c` answer the gamepad ones from
`native/src/hitz_pads.c`; other device types (memory units) still run the original XAPI code:

| Wrapper | XAPI call |
|---|---|
| `sub_002B2363` | XGetDevices |
| `sub_002B2385` | XGetDeviceChanges |
| `sub_002B23F2` | XInputOpen |
| `sub_002B2448` | XInputClose |
| `sub_002B2454` | XInputGetCapabilities |
| `sub_002B2631` | XInputGetState |
| `sub_002B26A0` | XInputSetState (rumble, now passed to the host pad) |

Each wraps the generated body (`sub_X_gen`), so the original stays one switch away. Pad data is
`usb_gamepad_report()`, the same report the emulated USB pad sends: XInput, the keyboard on pad 1,
scripted pads (`RECOMP_PAD_LIVE`, `p1-`..`p8-`), Back kept for the settings menu, input blocked
behind the overlay. Pad 1 is always present; others while a host controller is connected or a
script uses them (hot-plug: the game's own XGetDeviceChanges polling opens and closes them).
`hitz_pads.c` keeps 8 slots; the game asks for 4 until its loops are widened
([SIX_PLAYER.md](SIX_PLAYER.md)).

The host controllers come from SDL3 (`sdl3_pads.c`): SDL3.dll (vendored in
`native/third_party/SDL3`, copied beside the exe at build time and by the installer) is loaded with
LoadLibrary, and one thread of ours pumps SDL and publishes an XInput-shaped snapshot per slot, so
the input library (`overrides/xinput_device.c`, an override of upstream's) converts it as before. Up to 8 controllers of any kind (XInput, PlayStation,
Switch, generic HID, Steam Input's virtual pads under Steam or Proton). A controller joins (gets a
player slot) only on its first button press (`[input] join`, default 1; 2026-12-17): face buttons, D-pad,
Start, Back, shoulders, or a trigger pulled from rest; never a stick or a stick click. So a paired
controller nobody holds (a dongle with its pad off, a stand-in) never takes a slot. The joining press is
not passed on (nothing reaches the game until it is let go), except the session's first controller's (the player
starting the game: one press at the title). One press seen on two controllers within
40 ms joins only the first (a Steam Input stand-in and the pad behind it). Slots are stable: a controller
that drops out leaves its slot kept for one of the same kind (vendor:product), which takes it back on its
next press; another takes the lowest slot nobody had (User Control then moves it to its team). The slot is
also its player LED (none before joining). Each join but the session's first (the player starting the game) shows a
note at the bottom right: the controller icon of choose teams, in the pad's colour (`hitz_pad_icon`), and its number, sliding in, stacking upwards when several join together, fading after ~2.5 s (`[display]
pad_notes`, `backend_d3d11.c` `pad_note_frame`). Axes resting at an extreme when a controller connects
(sticks, and triggers resting pulled) are ignored for it. The keyboard stays on pad 1 with no join. Without the DLL, or with `[input] backend=xinput` / `RECOMP_INPUT_BACKEND=xinput`, XInput
(4 pads) as before. The log says which: `[SDL3] gamepads on`, `[SDL3] found <name> (<vendor>:<product>)` for every controller seen,
`[SDL3] pad N: <name> joined` / `back in its slot`, `disconnected: the slot is kept`. Test controllers with no
hardware: `RECOMP_PAD_VIRTUAL` (docs/DEVELOPING.md).

With native pads nothing is plugged into the emulated USB controller (`ohci.c`), so there is no
boot-time enumeration to fail and the start-up fast-forward runs straight through. The old path
(`[input] native_pads=0` or `RECOMP_NATIVE_PADS=0`): the keyboard and controller 1 feed one
emulated USB pad, the game must enumerate it at boot (`[OHCI0] periodic slot 0 -> ED` in the log),
and the fast-forward pauses during the USB bring-up because running it at x6 left the pad dead.

## Mods

`%LOCALAPPDATA%\NHLHitz2003\mods\<name>\` mirrors the disc; `[mods] active=<name>` turns it on
(saves go to a per-mod folder). `scripts/mods/gc_import.py` converts a GameCube roster mod's DBs;
`gc_textures.py` maps a Dolphin texture pack onto Xbox texture keys (`<KEY>_name.png`, key =
XXH3 of the texture's level-0 bytes, the renderer's `mod_tex_key`), unpacking LZSS jersey
bundles (`lzss.py`) and checking every picture against both discs (`texcodec.py`). Mod Studio
(`modstudio.bat`, `scripts/modstudio/`) edits teams/players, imports today's NHL (`nhl.py`),
imports another roster mod's players and lineups (`lineups.py`, reading GameCube mods with
`gc_import.py`) and builds team logos (`logos.py`, `logo3d.py`: the Logos tab). A mod's Dolphin art
already imported stays in use; the Studio no longer imports or reviews it (`art.py` remains for the
uniform builder).

A mod's identity and package (`modpkg.py`, the Studio's Mod tab): mod.ini `[mod]` holds `title`
(the MOD menu's name), `subtitle` / `subtitle_image` (the title screen's line), `author`, `version`,
`description`. Export (the Mod page, or Export… in the top bar beside Open…, 2026-12-19) writes the whole folder as `<id>-v<version>.hitzmod` (`<id>.hitzmod` without a version; 2026-12-20) (game files and the Studio's
`studio\` sources, so it stays editable); the game unpacks packages dropped into `mods\` at start-up
(`hitz_mods.c`, into `<id>.unpack` then swapped in, stamped `.package` with the zip's XXH3), and the
Studio's Open... does the same and removes a dropped package of the same id (it would come back over
it). Format in docs/MOD_FORMATS.md "Mod packages". The title line is patched into `title.fng` (a
copy of PRESS START, 28 units above it); a picture is drawn through `title_puck_ps2.tga`, a PS2
texture in the Xbox bundle that nothing draws, which the mod replaces like any texture.

Team logos (`logos.py`): each NHL team's current logo (NHL.com SVG, or the user's own PNG / SVG in
`studio/logos/<abbr>.svg|png`) is drawn in the game's own style at each original texture's size --
the 3D logo's face (embossed, chrome rim), the menu tile, the records / schedule crops, the ice spot
and centre ice (the four `ice_center` quarters, line redrawn, logo washed in) -- and written as
texture replacements in `textures/logos/` (`<KEY>_<abbr>_<look>.png`). The spinning 3D logos get new
models cut to the new logo's outline (`logo3d.py`, format in docs/MOD_FORMATS.md) in the mod's
`FE/3DLogos.cmn`.
