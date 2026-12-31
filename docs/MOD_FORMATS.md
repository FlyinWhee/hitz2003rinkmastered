# Game data formats for modding (teams, players, art)

What the Mod Studio (`scripts/modstudio/`) relies on, and what the planned tools (32 teams, 3D logos,
jerseys, faces, name calls, arenas) start from. Addresses are guest VAs in `default.xbe`.

## Mod packages (`.hitzmod`, `modpkg.py`)

A mod is its folder, `%LOCALAPPDATA%\NHLHitz2003\mods\<id>\`; a package is that folder as a zip
(`.hitzmod`), `mod.ini` at its top (or inside one top folder). Pictures are stored, the rest
deflated; no zip64 or encryption (the game's reader, `hitz_mods.c`, is a small inflate of its own).
The id is `[mod] id=`, else the file's name. Unpacking writes `<id>.unpack\`, then swaps it in
(`<id>.old` on the way), and stamps `.package` = `hitzmod <XXH3 of the zip, 16 hex>`: a drop
whose hash matches the stamp is skipped, a folder without a stamp (made in the Studio) is never
replaced (the Studio asks first). Of several packages of one id in `mods\` (`mod-v1.0.hitzmod` beside
`mod-v1.1.hitzmod`), only the newest file (by its date) is unpacked, in the game and in the Studio; the older
ones are skipped with a `[MODS] ... an older package` line in last_run.log.

The file's name: the Studio exports `<id>-v<version>.hitzmod` (`modpkg.package_name`: the Version field as
typed, a leading v dropped, characters a file name cannot hold made `_`), or `<id>.hitzmod` without a version.
The name is only a label; the id inside decides the folder.

`mod.ini [mod]` (UTF-8, free text; `[teams]` is the Studio's, see "More NHL teams"):

| key | |
|---|---|
| `id` | the folder's name |
| `title` | the name on RINKMASTERED OPTIONS > MODS... and in the Studio (capitals, 26 characters in game) |
| `subtitle` | the title screen's line under the logo: capitals, `' '`..`'Z'`, shrunk to fit 520 units; without one, under the game's own logo, the edition's tab (the launcher's lockup V1; the logo then sits 10 units higher), under a mod's `title_logo_image` the line RINKMASTERED |
| `subtitle_show` | `0`: nothing under the logo, neither the mod's line or picture nor the edition's line or tab (the Studio's title editor, Show > line) |
| `subtitle_image` | a PNG in the mod (`title/subtitle.png`) in the line's place, 34 units high, at most 420 wide; the Studio also writes it as `textures/title/<key>_subtitle.png` for `title_puck_ps2.tga` (keys `B6FA7ED2CD786FBF`, `ED76EDEEEAB80935`) |
| `title_image` | the whole title screen: a PNG in the mod (e.g. `title/title.png`), made 16:9 (any size; 1920x1080 is plenty). It covers the screen over the black, under the fire and the logo, keeping its shape (a 16:10 or 4:3 screen shows its middle); no line under the logo then unless `subtitle` is set. The exe draws the FE placeholder `256_128.tga` full screen and puts the picture in its place (key `857CD32F93618DB1`) |
| `title_logo_image` | the HITZ logo replaced: a PNG in the mod (`title/logo.png`, the Studio makes the upload 1260x735, the 420:245 quad the game draws it on: a square PNG is stretched like the game's own square, sideways-squeezed 256x256 texture; any other shape is trimmed and fitted with its proportions kept). The exe puts it in place of `TITLE_SCREEN.tga` (key `F1D422F84530A325`) |
| `title_fire`, `title_logo`, `title_puck` | `0` hides the title screen's fire, its HITZ logo, or the puck under the logo's year (with or without a `title_image`) |
| `menu_case` | the menus' words' case by font, e.g. `title_18:upper med_bold_16:title` (`upper`, `lower`, `title`, `sentence`; the Studio's Menus > Fonts > Case). The exe rewrites the layouts' words (`patch_case`, hitz_fe_patch.c); see "Menu fonts" |
| `menu_case_keep` | words kept as written whatever the case, e.g. `NHL McDavid` (NHL, CPU, MVP, OT and a few more are kept anyway) |
| `menu_movie` | `0`: the menus' moving picture (`Movies/bg.avi`, inside the arc at the right of the backdrop) is not drawn (`menu_movie_off`, backend_d3d11.c). The arc's picture, `d_slider` (drawn 300 x 480), covers the same part of the screen: what a mod paints inside the arc shows instead, black where it is see-through |
| (file) `movies/intro.mpg` | the mod's intro movie, in place of the game's (`Movies/FMV.avi`; no mod.ini key: the file is enough). MPEG-1 video + MP2 sound (48 kHz stereo) in an MPEG program stream, any size and shape (the Studio makes it fit 1280 x 720 or 1920 x 1080), any length up to 5:55. Played by `hitz_movie.c` (pl_mpeg): drawn whole over the frame (black bars), its sound in place of the game's; the game's own movie runs hidden under it as the screen's clock (Mocap.avi, 6 min, when the mod's is longer than 74 s) and is skipped when it ends; a button skips both. The Studio's Mod page > Intro movie converts any video (`movie.py`, ffmpeg from imageio-ffmpeg), with `movies/intro.jpg` (a frame) and `intro.json` (source, length, size, volume) beside it. Its sound is brought to the loudness of the game's own intro (`GAME_LUFS`; videos are mastered 10 to 20 dB louder) and the card's Volume moves it around that: only the sound is rewritten, always from `intro_sound.mp2`, the sound as it came (not in packages). Players switch it off in MODS... (INTRO MOVIE:, `[mods_off] <mod>=movie`) |
| `title_logo_x`, `title_logo_y`, `title_logo_scale` | the logo moved (screen units from where it sits, + right / down; a 16:9 screen is 853 x 480) and scaled; the puck and the fire follow it (they are FIRE GROUP's children, OVER HITZ is moved with them about the group's point -1, 32.5) |
| `subtitle_x`, `subtitle_y` | the line's centre (default 0, 112; PRESS START is at 0, 140) |
| `title_crop` | the Studio's own: the picture's pan (pixels at 1920x1080) and zoom over `title/source.png`, which it cuts into `title/title.png` |
| `author`, `version`, `description` | shown in the Studio, the app's mod list and the game's MODS... page (BY author - Vversion - description); `version` also names the exported file |

## The databases (`FE/*.db`)

- **players.db**: 140-byte records; the game's count is the file size / 140 (loader `0x196FC0`), and
  it keeps 372 blank records after them for players created in game. So records can be appended (the
  NHL import does). Fields: `hitzdata.py` (id, names, initial, number, position 0 G 1 C 2 W 3 D,
  height cm / in, weight kg / lb, shoots, ratings). Ids: the game's run 4..3876; imports start at 4000.
  **Free agents**: season mode builds its free-agent pool from every player on no roster, in a
  236-record stack array with no bound check (`sub_0019CA80`, and `sub_0018B930` from season setup's
  list), then copies it into a 236-record table (`[0x4B4FB0]+0x18`, count at `+0xC748`). The game has 35
  such players; an import that left the 2002 players teamless (316) overran the array into the heap
  header and crashed later (Season > Choose User Teams, then Choose Players). So the Studio's save drops
  cut players (`hitzdata.drop_cut`: on no roster though the game had them on one) and refuses more than
  35 on no roster (`TEAMLESS_MAX`); rosters and lines list ids and portraits go by name, so the records
  can move. The mod's game save (`hitz20-03.db`) does not move with them: after a save that dropped
  players, the old save made Choose Teams stall about 17 s (user, 2026-12-11); clearing the mod's save
  (`runtime\SaveData\mods\<mod>\UDATA`) fixed it. A stale save also put goalies in skater slots: after a roster import (2026-12-11 16:56) the Flyers and Senators started two goalies as forwards although lines.db was right; moving the save aside fixed it. Not handled yet in the Studio or the game.
- **teams.db**: 216-byte records in slot order (0-29 the NHL, then international, all-stars,
  fictional, legends, mini games, bonus). Text fields: location is 152..183 (32 bytes); 184 is the
  division (0-5; 0-2 one conference, 3-5 the other), 185-191 small values. A season sorts the 30 NHL
  slots by division into two 15-team conference lists (`0x19CC00`): six divisions of five are required,
  or one list overflows, the other keeps an unset slot and simulating games crashes (`0x19C6A0`; an older
  Studio wrote 40-byte locations and zeroed 184-191; `hitzdata.fix_team_tail` restores them from the disc
  on load, 2026-12-12). Then 196 founding year - 1900,
  197.. Stanley Cups and other counts, 200-203 small values (style / division / conference?).
- **rosters.db**: 40 u16 player ids per team slot, 0xFFFF = empty. Only ids with a player record
  count: every NHL team really has 11 (2 goalies, 9 skaters: 2-4 D, at least 1 C); the other ids
  listed (322 on the NHL teams) are players cut from players.db. Ratings by position in those
  lineups: r78 is defence (Lidstrom 96, Pronger 98, Mario 37); r63 looks like power (Chara 95),
  0 for some stars (unset).
- **lines.db**: 4 u16 player ids per team slot (880 bytes): the three starting skaters and the goalie,
  also shown as the team's "STAR PLAYERS". Read at load by `sub_00192850` (table at `[0x4B4F98]`);
  `sub_00192720` fills a 0xFFFF entry (skaters: the best by overall of the first 9 skaters; goalie:
  the first). At match setup `sub_00191FA0` finds each id on the dressed roster (`sub_0019A1E0`: the
  goalies, then the first 9 skaters in roster order); an id not there falls back to the first free
  skater in roster order, and the goalie to the better of the first two (`sub_0019A180`). Choose
  Players (`chooseplayers.fng`) shows and edits that line. The game's NHL lines are hand-picked,
  mostly C, W, D, G. An import that changes a roster leaves the old ids stale, so it starts whoever
  is listed first: the Studio writes a line per team (`hitzdata.line_fill`: best C, W, D, G by
  overall, on import; `hitzdata.fix_lines` re-picks stale entries on load, save and the logo build;
  the Teams tab's Starters column).
- **The overall** (byte 59) is not in the file: `0x1958E0` computes it at load as a weighted mean,
  skaters speed 4, passing 2, shooting 2, checking 2, toughness 1; goalies 3, 3, 3, 3, 1 (weights at
  `0x300358` / `0x30036C`). Defence (r78) and r63 do not count. The game shows ratings as about
  30 + 0.7 x raw; the original NHL teams average 76.6 shown (spread 3.1, COL 82 .. TB 70).

## The name key (portraits, heads, faces)

`0x195860`: over `first + last`, A-Z lowercased, space ' - . become `_`, then
`h = h * 33 + c` from `0xFFFFFFFF` over **signed** chars (`hitzdata.name_key`). It keys:
- `FE/portrait.cmn` (64x128 A1R5G5B5 portraits, 1-bit alpha, uncompressed `XImg` chunks). A portrait holds a
  picture 0.77 wide for its height squeezed to 64x128 (the game's own measure that on their faces); the Studio cuts
  its pictures to that shape (`nhl.PORTRAIT_SHAPE`: headshots, hand-set ones, `PORTRAIT_CROP`) and the exe draws every
  portrait box at it (`hitz_fe_patch.c` `patch_portraits`: the game's boxes were 0.75-0.98, the goal / penalty panel
  `olbio.fng` 78x80 the widest). Portraits cut before 2026-12-20 (0.707) are cut again once from their headshots at
  the next Save & build (`nhl.recut_portraits`, marked by `studio/portraits/shape.txt`);
- `Heads/Heads.cmn`, `Heads/HeadsNew.cmn` (head models) and `Heads/FacesComp.cmn` (face textures).

So a player with a new name gets a portrait by adding an entry under his key, and could borrow
another player's head and face by adding index entries that point at that player's data.

## Heads and faces

Learned 2026-12-14 (`scripts/modstudio/faces.py`). The exe reads `Heads/Heads.cmn` and `Heads/FacesComp.cmn`
(not HeadsNew.cmn, which no code names; a mod's copy is held open while the game runs, so close the game
before writing it). Heads.cmn: 601 LZSS entries on 4 KB boundaries, 575 of them `ksPX`
heads (the skater model's format), every one the same mesh: 546 vertices, the same triangles and the same uvs
(materials phair, pface, pmouth, pteeth), only the positions differ (about 3 mm across the NHL heads on the face,
5 mm on the hair cap; ~72 fictional heads form a second family). FacesComp.cmn: 565 stored 512x512 DXT1 `gmIX`
textures (pixels at 0x20, mips to 4x4), so eyes, nose and mouth sit on the same texels in every face. A mod's
player borrows a head and face by adding entries under his name key (`faces.py borrow`); seen in game.
A vertex is 36 bytes: position (3 floats), 4 bone bytes, 4 weights, the normal packed in a u32 (x 11 bits,
y 11, z 10, signed; `facegen.py` takes its direction from the head it copies), uv (2 floats).

A head and face from a headshot (`scripts/modstudio/facegen.py`, 2026-12-14; needs opencv and mediapipe,
installed in the dev `.venv`; the app's Studio will be a download, CLAUDE.md):

- **Template** (`data/face_template.npz`, `facegen.py template`): every game head rendered from the front,
  MediaPipe's 478 face landmarks found on it (558 / 558), each landmark's home in the uv layout and on the
  mesh taken as the median (471 have one; they sit within 2.5 px of it across the heads, 512 texture).
- **Texture**: the photo is warped triangle by triangle from its landmarks to their homes; the forehead's arc
  is pushed out from the point between the eyes (`ARC_REACH`) so the warp reaches over the hairline and the
  player keeps his own; the jaw's arc is pushed out from the nose's base (`JAW_REACH`) so the photo runs
  under the jaw, thinning with the distance (first cut: the photo stopped 25-37 texels inside the landmarks'
  outline and ended in a point at the chin, which read as a narrow jaw and cut side beards, though by
  landmarks the made heads' jaw widths matched the photos'). The rest (hair, ears, neck, collar) is the game texture nearest in skin and hair colour
  (glaring ones avoided, and ones more bearded than the photo; a bald photo, skin 0.2-0.5 face widths above the
  hairline landmark (`_bald`), goes to the game's bald heads, Yushkevich, Messier, Demitra, by their bare crown,
  weighed above skin), its skin tinted to the photo's tone, its hair to the photo's hair colour
  (MediaPipe's hair mask), its hairline slid to the photo's. A margin around the photo's outline is left out
  (shaded pixels the layout stretches over the side of the head), and the photo's low-frequency light is
  pulled half-way (nearly all the way on the sides) to the game texture's, except in a beard: darker than the
  skin and grainy (`BEARD_GRAIN`: fine contrast 1.6-2.4 on clean jaws, 3.9-5.0 on beards), which also runs on
  past the photo's edge over the donor's skin (each texel the nearest photo texel's, fading). Made at 1024 (kept as
  `<mod>/studio/faces/<key>.png`, for the day mods may carry larger textures), written at 512 as DXT1.
- **Smiles** (most NHL.com headshots): the game's faces have a closed mouth, so `smile()` (mouth opening and
  width as shares of the face's width: at rest about 0 and 0.38, broad smiles 0.06-0.10 and 0.46-0.51) switches on:
  the lips warped on their own, each onto its half of the layout's lips, the teeth left out (`_lip_tris`; the lips' thin pale ends too, `LIP_ENDS`, the fuller middle spread over the whole mouth); the game texture's own line between the lips and corner shadows put on them (`_lip_line`: without them the mouth reads as a small pale shape); teeth still
  showing filled in from the lip or skin around (`_no_teeth`); the folds round the mouth and the bunched cheeks
  taken out of the fold-sized detail (`_uncrease`, `CREASE`, `FOLDS`), not in a beard or stubble, and not between
  the mouth's corners (a moustache stays, however light); and the mouth's and cheeks' landmarks left out of the shape. A big smile still reads a little: the
  cheeks' broad shading and the squinted eyes stay.
- **Shape**: the average NHL-style head, bent: each landmark's offset from where the average headshot puts it
  (`facegen.py calibrate <folder of headshots>`; 422 used) moves the mesh around its home through a smooth
  kernel (22 mm), depth trusted half, an offset capped at 3 population deviations. Tried first and dropped:
  fitting the main directions in which the game's heads differ; on 100 held-out game heads it did no better
  than the average head (4.3 mm against 4.6), the game's heads do not carry the face's proportions in their
  vertices. Check (`facegen.py test <folder>`): a made head rendered with its texture shows landmarks 0.56 mm
  from the photo's (the average head: 1.22), 11 headshots.
- `facegen.py make <mod> "First Last=photo.png" ...` writes both bundles (`faces.add`; the mod's other heads
  kept). Known weak spots: the sides of the head (a frontal photo does not show them: a beard thins before the
  ear, the donor's own shading shows), an open-mouth smile paints the teeth on the lips,
  NHL.com's headshots are 336 px (the face about 150 px wide: below the texture's own sharpness).

The Studio: each team's **Faces** tab (`static/faces.js`) has a row per player: his NHL.com headshot (by NHL id,
`/api/face/photo.png`), his head from the front, three-quarter and side (still pictures from one shared WebGL
renderer, `head3d.snapshots`), Make / Remake / Remove, and Make the missing / Remake all for the team (a background
job, `/api/face/make`, `/api/face/job`; about 2.5 s a player once the models are loaded). Picking a player shows his
head to turn and the eight closest game faces; picking one remakes him with its hair and sides and is kept on
remakes (`chosen`) until "Back to the automatic choice". What was made is kept in `<mod>/studio/faces.json`
(name, NHL id, donor, the closest donors, when); `/api/face/forget` puts a player back on the shared head. A write
fails while the game holds the bundles open: the job says so. The Players tab shows the head to turn too.
A player's face can be made from a picture of your own in place of his NHL.com headshot (a smile, glasses, a player
with no NHL id): "Use another picture…" in the Faces tab's inspector (`/api/face/photo`, `facegen.set_photo`) cuts it
square around the face the way NHL.com frames its headshots (at most 1024 px), keeps it as
`<mod>/studio/faces/photos/<key>.png` (listed in `photos.json`) and remakes him from it; a remake uses it whenever it
is there (`own` in faces.json). It warns if the face is turned, tilted or small; "Back to the headshot" forgets it.
Only the face: the portrait is apart. "Change portrait…" on the Players tab (`/api/portrait/set`,
`facegen.set_portrait`) cuts his portrait from a picture with NHL.com's framing (its crop in face widths,
`PORTRAIT_CROP`, measured on 21 headshots; the background cleared by the segmenter) into `studio/portraits` (hand-set
ones listed in its `own.json`), which the game gets at the next Save & build; "Back to the NHL portrait" (shown for
any hand-set portrait) fetches NHL.com's again by the player's NHL id (saved players carry the id, not the headshot
address) and says so if it cannot. (For a few hours on 2026-12-14 one button did both: a face picture replaced the
portrait, and undoing it left none, the headshot address being missing.)

Drawing (0x1B94C0): the head's materials get the player's face texture (pface and phair), the mouth and teeth;
phair's flag (+4) is 1 = hidden for a player wearing a helmet, 0 when he has none (`[player+0x11C]+0x2D`, or the
object's `+0x59`, likely the helmet lost in play). The helmet is a separate model, `Equip.pck` he00_0 / he01_0,
drawn by 0x1E760. **Hands**: players.db byte 57 picks the hand texture (`sub_00149C00`: name table `0x2F901C`,
index byte - 1): 1 newhand (the usual), 2 newhand_light, 3 newhand3, 4 newhand4 (darkest; all in Textures.xbt). The
game sets it sparsely (833 of its players 1; 4 for Grier, Brashear, Laraque, Carter, Weekes...). **Visor**: byte 81,
read by the helmet draw (0x1BA3F5): 0 none, else `visor[v & 3]` from `0x30B2CC`: 1 visor2 (yellow clips), 2 visor3
(chequered sides), 3 visor4 (plain), 4: 368 of the game's players, but it shows NO visor in game (user, 2026-12-19: the entry
`v & 3` = 0 of the table, filled at run time, draws nothing); 496 have 0. 1-3: the same clear shield, different decals. Imported players used to take both from a random template player of their position.
Now: the import gives the usual hands (or those of the face made for him) and every skater visor 3 (plain; it was 4 until 2026-12-19, which shows none); a made face
records its hands (`facegen._hands`: tone L - 1.5 (b - 142) averaged over the photo's forehead and its cheeks under
the eyes, face skin only, thresholds `HANDS` from 20 headshots; `photo_hands` does it from a photo alone in about
0.2 s), which the Faces tab puts on the player (saved with the team); the Players tab edits both ("Skin (hands)",
"Visor"). Tools > Builds: Visors gives every skater of the mod one visor (`/api/players/visor`), Hands gives every
player with a made face its hands, measuring faces made before hands were recorded from their headshot without
making them again (`/api/players/hands`; 21 faces in 4 s). Both write players.db directly and reload the Studio's
data, so they refuse to run over unsaved team edits (a team's save sends the whole league's players). Seen in game: not yet (bare hands show in a fight).

## Bundles (`RLTE`)

`'RLTE', u32 header size - 8, u32 count`, then 16-byte index entries (hash, offset, unpacked size,
packed size: 0 = stored) from 0x20. The game searches the index linearly; order does not matter.
`texcodec.build_bundle` writes one. Front-end packages use FEHash (uppercased); the name key above
does not uppercase.

## Team art

Art is chosen by team **slot**, through tables in the code, never by the team's text in teams.db
(renaming a team is safe):
- `0x300AB8`: a NULL-terminated list of 150 art names ("ana", "atl", ... per slot, then the
  centre-ice names "cana", "catl", ...), searched by name (`0x1AAB80`);
- `0x2D0F74`..: city names in capitals (ANAHEIM, ATLANTA, ...), `0x2D0BB0`..: arena models: only a
  dozen (`f1_ana`, `f4_buf`, `f5_cgy`, `f10_dal`, `f15_min`, `f23_phx`, `f25_sj`, `f26_stl`,
  `f29_van`, `f31_mid`, `f32_bbx`, ...), shared between teams, each team with its own centre-ice
  texture (`c<abbr>`);
- `FE/3DLogos.cmn` (the spinning logos) is keyed by the team's city (or abbreviation for a few).

## More NHL teams (Vegas, Seattle)

Team slots: 0-29 NHL, 30-35 national teams, 36-39 all-stars, 40-47 and 56-63 a fictional world
league (twice), 48-55 and 102-109 a fictional North American one (twice), 64-75 and 99-101 legends,
76-86 mini-games, 87-98 bonus teams. The fictional 48-55 were first built as North American cities
and renamed; their arena packs and 3D logos keep the old names: 49 Montego Bay `j_halif`, **50 Monte
Carlo `j_lv` (Las Vegas; 3D logo `JLV`)**, 52 Sydney `j_sand`, **54 Hong Kong `j_seat` (Seattle; 3D
logo `JSEA`)**. Their art names (`0x300AB8`) are `jmc` and `jhk`. They are complete teams (arena,
jerseys, logos, roster), so the NHL import makes 50 the Golden Knights and 54 the Kraken
(`nhl.EXTRA_SLOTS`).

Choose Teams' list is built by `sub_000DBD90`: teams 0..35, then the unlocked ones (`[0x4B4FEC]`
+0x1C first, +0x20 count, and more). A mod lists its extra NHL slots and the league's order in
`mod.ini`, written by the Studio on a Teams or Mod page save and at the export (`nhl.write_mod_ini`):

    [teams]
    nhl=50,54
    order=0,2,3,...      (by city: ... Seattle 54, St. Louis 25, ... Vegas 50, Washington 29, Winnipeg 1)

    arena50=VEGAS        (the stadium list's name for the team's arena: its city, in capitals)
    arena54=SEATTLE
    arena1=WINNIPEG      (and of a team whose city is not the game's: slot 1 was Atlanta, 22 Phoenix)
    arena22=UTAH
    season=2026          (the year the season starts in: the import's, from its players' notes)

and the game lays the NHL teams out together in that order (`hitz_teams.c`). The stadium list
(exhibition's arena select) names arenas from a table in the code, by stadium number (`0x30AC30`,
88 pointers: a team's home arena has its slot's number, "MONTE CARLO" at 50); the game points the
entries of the mod's `arena<slot>` names (any slot, up to 38) at them (kept in free guest memory, `0x601A00`).

The season's dates are the game's (`FE/schedule.db`: 1,230 games, "Oct 9 02", two slots each), their year is in
the code: `season=` changes the years by month (`0x2CC3C4`), the calendar's title texts (`0x2C1930`), two screens'
constants (gen_patches.py) and the calendar's pages, whose weekdays are built in for 2002-03 (`sub_000D3D40`).

Each stadium number also picks its arena pack (`0x30A7C8`, `Stadium/<name>.xtp`), rink model
(`0x30A650`), rink size (`0x30ADB8`), crowd (`0x30AF30`) and the stadium list's preview and icon
(`0x30AAB8`, `0x30A940`). The NHL stadiums use `rink`, `rink_lrg.txt`, `defcrowd`; 48-55 are junior rinks
(`jnr_rink`, `rink_jnr.txt`, `jnr_crd`: smaller, no team crowd) for the franchise tour. An NHL arena pack
differs from another only in its centre ice (`ice_center1..4`) and ice logo (`logo_spot`); the rest is
shared arena dressing that the junior packs lack. So the Studio's logo build writes
`Stadium/<abbr>.xtp` into the mod for each extra team (`logos.arena_pack`: a copy of an NHL team's pack,
`NHL_ARENA`, its five own textures' last block changed so their renderer keys are new, and the team's
centre ice and logo written for those keys; the junior pack keeps the fictional team's), and mod.ini
names it (`pack50=vgk`; `nhl.sync_teams` writes mod.ini [teams] and the franchise twins on the Teams
save and again after the logo build). The renderer finds ice draws by the original pixels' hashes
(`hitz_ice_textures.h`), which those new copies don't match, so a mod picture named
`<key>_<team>_ice<n>.png` marks its texture as ice too (`PackFile.ice`, backend_d3d11.c): the ice
shading, scratches and reflections reach the extra teams' centre ice. When that file is in the mod the game points the stadium's six entries at the
NHL ones at each match load outside franchise, and back at the junior ones in franchise
(`hitz_teams_stadium`; the game's mode at `[0x4911D4]+0x1C`, 1 = franchise).
Seasons, playoffs and tourneys (2026-12-12): a season keeps the game's 30 teams (its engine, schedule
and save file are built for 30: two conferences of 15, six divisions of 5; a 32-team season is kept for
after 1.0). Choose User Teams' "replace team" list offers the extra NHL teams, and taking one swaps it
into the season in the dropped team's place, division and schedule (the game's own swap for slots above
30; the dropped team's players go to free agency). Playoffs' and Tourney's seeding pools list them after
the NHL teams (playoffs by conference: teams.db byte 184, 50 and 54 are 5, the West). `hitz_teams.c`.

### Franchise

Franchise is a world tour of eight rounds, five cities each: four stops, then a boss once they are
beaten. Rounds 1-2 are the fictional North American teams (round 1 Silicons 54, Hazard 53, Seagulls
55, Kahunas 51, boss Gladiators 46; round 2 High Rollers 50, Brawlers 48, Lobsters 49, Piranha 52, boss
Blizzard 41), rounds 3-8 four of a fixed five NHL teams each and a world-league boss. A new franchise
team draws its opponents once (`sub_001A6470`), each found by nickname (46 strings at `0x2CFF70`)
among the teams' names (`sub_001A7990`, first match by slot). A mod's renames broke that (Jets, Ducks,
Mammoth: no THRASHERS, MIGHTY DUCKS, COYOTES); the game now answers each nickname with its 2003 slot
(`hitz_teams.c`). The fictional teams exist twice: 48-55 weak (the tour) and 102-109 strong (unlocked
for exhibition by beating the weak ones). A slot of 48-55 that a mod made an NHL team plays its twin
(slot + 54) on the tour; the Studio gives the twin the weak roster the slot had (`nhl.franchise_twins`,
on save; the players are still in the mod's players.db), and the unlocks asking for a franchise win
over the slot (table `0x3065E8`, 151 records of `0x6C`, type 3, team at +7) ask for one over the twin.
So exhibition's unlockable High Rollers and Silicons are the weak ones in such a mod. The globe's
markers and city names are its own (`0x2F5508`, `FE/location.cty`), not the teams'.

Testing: `RECOMP_FRANCHISE_ROUNDS=<1..7>` marks the current franchise team's first n rounds won when
the globe opens (the team's story record at `[0x4B4FE4] + 0x1F4 + team * 0xB0`: per round `0x14`
bytes, +5..+9 each city's state, `0x80` beaten); `RECOMP_FRANCHISE_BOOST=1` also sets its level 16 and
points 9999. The autosave keeps it. The rewards a real win gives are skipped.

## Team logos (what `logos.py` replaces)

Each NHL slot's logo appears as these textures (names per slot in `logos.SLOT_ART`):

| Look | Texture | Size | Where |
|---|---|---|---|
| 3D logo face | `<city>.tga` (`anaheim`, `colorodo`, `new jersey`, `la`, ...) | 128x128 DXT3 | `Fe/3DLogos.cmn` and `Fe/asynch.cmn` (same bytes) |
| menu tile | `<abbr>.tga` | 64x64 DXT3 | `Fe/asynch.cmn`, `Fe/images.cmn`; the logo zoomed in a rounded chrome tile, the same tile alpha for every team |
| records art | `<abbr>_rec_logo.tga` | 128x64 | a strip of the logo squeezed to half its width: the game draws it about 4:1. Framed per team (`REC_FOCUS`) |
| schedule | `<abbr>_cal.tga` | 64x32 | the top of the logo at the left, 1.25 times too wide: the game draws it 64x40 |
| ice spot | `logo_spot.tga` in `Stadium/<abbr>.xtp` | 128x128 DXT1 | flat, 1-bit alpha |
| centre ice | `ice_center1..4.tga` in `Stadium/<abbr>.xtp` | 4 x 128x128 | quarters of one 256x256 circle (top left, top right, bottom left, bottom right); the red line's dashes repeat every 22 px, mirrored about the middle |

| division pennant | `b_<abbr><div>.tga` (`at ce ne nw pa se`) | 128x128 DXT3 | `Fe/asynch.cmn`; the season awards screen (`B_%s%s`, with the trophies). Each team's is hand-made (shapes, wordmarks); `logos.py` redraws them plain (its own cloth, the logo, the division in the team's colour) only for teams whose look changed since 2002 (`PENNANT_NEW`, per-team switch in `studio/logos/pennants.json`) |

Not replaced: the throwback-jersey cards (`jersey_<city>_<year>`, 256x128: rewards in the
unlockables table, "1945 MONTREAL JERSEY").

The crowd's clothing is `Stadium/FanTex/<art>_<h|a>.xbt` (one 256x128 DXT3 picture each, the 30 NHL
teams of 2003 only: the extra teams' arts `jmc` / `jhk` have none): a jersey drawn for the fan's body at
x 0..114 (a sleeve along the top, x 3..76, y 0..25, its cuff at the right; the body under it, the crest
at about 71, 66; skin in the collar's V), then the fan's jeans, hands and face, each team its own. The
uniform build paints them from each team's template (`jerseys.paint_fan()`: the cloth of the game's own
white fans, `fan_base()`, in the template's colours with its hem and sleeve stripes, crest, collar and
shoulder zone; the rest of the picture kept) and writes them with the uniforms
(`textures/uniforms/<key>_<ABBR>_fan_<h|a>.png`); a team that keeps the game's jerseys gets its two fan
pictures swapped, as its jerseys are (dark at home). The game opens the file by the team's
abbreviation in teams.db, lower case (`stadium\fantex\<abbr>_<h|a>.xbt`, `sub_00052A90`), so a team
whose abbreviation changed (WPG, CBJ, LAK, NJD, UTA, SJS, TBL) gets its 2003 file copied under the new
name into the mod's `Stadium/FanTex/` (the same pixels, so the same keys and the picture written for
them), and a team the game has none for (VGK, SEA) gets Anaheim's with its last block changed, keys of
its own (`jerseys.fan_file`). Either way the texture inside is renamed `<abbr>_<h|a>.tga`, with the
header's name hash after the name (`sub_001DE170`: -1, then h*33 + each byte): the crowd finds its
shirts by that name (`sub_00044B10` on the name `sub_00052A90` builds), and a file still holding
`ana_h.tga` loads but no fan wears it (`jerseys.fan_renamed`).
Placing on the shirt (2026-12-16, `jerseys.fan_rows`): round the crest the sheet's rows go at the crest's
scale, so a chest band (Montreal, Florida, Minnesota) stays behind the logo; near the hem they go bolder
and dip about 7 texels in the middle, a V measured on 34 of the game's own fans. The collar is a drawn V
in the player's two collar colours; the shoulder patches go where Chicago's 2003 fans have theirs.

## Menu pictures (`menuart.py`)

The Studio's Menus page replaces any image of the front end. The images are the named chunks of `Fe/images.cmn`,
`asynch.cmn`, `stadicon.cmn` and `3DLogos.cmn` (about 1,620 different ones once the copies two bundles share are
merged). A replacement is `textures/menus/<KEY>_<id>.png`, KEY as for the other art; `<id>` is the game's name for
the image (`background`, `orb_frame`), with its size added when two images share a name (`can_64x64` the tile,
`can_128x128` the 3D logo's face). Pictures with the same pixels have one key and change together.

- **Any size.** The renderer takes the PNG as it is and makes its mips; texture coordinates are relative, so a 2x or
  4x picture covers the same area, sharper (seen in game 2026-12-15: `background` at 1024, `d_slider` at 1024,
  `orb_frame` at 512 x 128; the wide menu layout stays, it knows the pieces by the original's pixels). The Studio
  reduces anything past 2048.
- **Shape.** Many images are stretched: `background` is 512 x 512 drawn 640 x 480. The page gives the size a layout
  draws each at, and the pixels that is at 1080 lines.
- **Not replaceable there:** button prompts and controller icons (drawn for the pad in use, `hitz_glyphs.c`), fonts
  (the same page's Fonts list, below), the title logo and line (Mod page), a team logo the mod already
  has in `textures/logos/` (Logo tab). The moving picture at the menus' right is a movie (`Movies/bg.avi`): a mod can switch it off (`menu_movie=0`, the page's Menu video box) and paint inside `d_slider`.

**The layouts** (`Fe/packages.cmn`, `.fng`; `feng.py`): `Res` holds `RsNm` (file names) and `RsRq` (count, then 24
bytes each: hash, name offset, type ...), and an object's `OP` field's 4th word is its index there. Object types: 1
image, 2 text (`Sj`: 1 centred, 2 right, 4 vertically centred), 3 model, 5 group (children add to its place, size
and turn). A script's `FI` / `Kd` pairs are its tracks, in this order: colour (4 ints), pivot, place, turn (a
quaternion), size, then an image's two texture corners (past 0..1 they repeat; a negative size mirrors). A track is a base value
(time -1), then keys **added** to it: a slide-in ends at base + its last key. Units: 640 x 480, 0, 0 the centre, y
down, a larger z behind. `menuart.screen()` poses each object at the end of its Init or appearing script; four
packages in an older format (`FEN\xc7`) are left out.

## Menu frames

The menus' boxes are built from some 20 small tiles (`main_*`, `plus_01`, `mini_folder`, `t_horizontal_small`), shared by
about 150 screens, that overlap each other: harmless in black, but see-through tiles would show each overlap twice as
dense. A mod that makes them see-through sets in mod.ini:

| key | |
|---|---|
| `menu_frame_layer=1` | the frame tiles are drawn as one layer (`backend_d3d11.c`, `s_pack_kit`): a pixel is covered once however many tiles lie on it |
| `menu_band=RRGGBBAA` | the colour of the thin black strips that plug gaps between tiles: the band's own colour and density |
| `menu_panel=RRGGBBAA` | the panels' fill; the layouts draw most of them at half strength |

`polygon_black` is the strips, the panels AND the screen's own black (640 x 480), so replacing that picture recolours the
whole background; the two colours above leave the full-screen black alone. Strip or panel goes by size: up to 34 units thin
is a strip. Without `menu_frame_layer` nothing changes in how the menus are drawn. The tiles are known by the names the Studio gives their files.
`scripts/menu_frames.py <mod>` draws a glass set (prototype). Seen in game: main menu, its help page, choose teams, options,
game options, choose season, season setup, choose user teams and its pop-up.

A full-screen backdrop (`background`, `background2`, ...) can be 16:9. On the screens with the arcs it fills the wide
screen anyway; on the screens that stay 4:3 (the franchise globe's) the renderer draws a mod's wide picture covering the
screen and presents that frame whole, the screen's own content squeezed into the 4:3 middle as before (`ws_squeeze`,
`mod_pic_aspect`: the picture's shape from its PNG header, 1.5 or wider).

## Menu fonts (`menufonts.py`)

The menus' words are drawn with the seven fonts of `Fe/fonts.cmn`. Two do most of it: `title_18` (Headings, the
name of each screen) and `med_bold_16` (Menu items); then `med_ital_15` (Italic labels, prompts), `med_black_16`
(Black on white), `help_text`, `copy_10` (Small print), `fixed_scroll` (Ticker). The Studio draws every screen with
them; a click on a word opens its font, and any font file (bundled, library, the mod's own) can take its place, for one
of them or all seven, with size, width, weight, lean, outline, spacing, height and colours.

An entry of the bundle: `[0x80015011 len][0x00015010 len: -1, count, kern count, 0x1c, kern offset (+8), then
32-byte glyphs: u16 character, u16 kern count, f32 x y w h advance offset, u32 first kern][pairs: u32 the character
before, f32 move]`, then a `gmIX` DXT3 sheet. One texel is one unit of the 640 x 480 layouts. A glyph is drawn at
pen + offset, the pen moves by its advance and the next one's kerning; a line is one cell high.

A mod's fonts are three things, all written by the Studio:
- `FE/fonts.cmn`: the whole bundle, with new tables and game-size sheets for the changed fonts (the game reads it).
  A sheet is never larger than the game's own (2026-12-19; a wide font once came out on sheets twice the size): the cells
  are packed with 2-texel gaps, then 1, then the letters are drawn narrower in 3 % steps (to 70 %, about their middle,
  their advance kept so lines stay as long); only a font that still does not fit gets a larger sheet.
- `textures/menufonts/<KEY>_<font>.png`: the same sheets at 4x, put in by the renderer. KEY is the new sheet's.
- `studio/menufonts.json`: the choices, to redraw from.

The layouts are made for the game's word lengths: "main" and "menu" are two objects, and the help page lays a yellow
QUICK START over the white one. So "Words as long as the game's" (on by default) narrows a wide font, or widens a narrow
one by up to 15 % and then spaces it out, until the usual letters add up to the original's width. It is an average: a word may
still be a unit or two off. The pad's buttons inside the fonts and the (TM) (C) (R) marks stay the game's
(`data/buttons/`, made by `scripts/make_glyphs.py`). The exe measures the labels it adds to the menus in the mod's font
(`hitz_fe_patch.c` `ital_load`).

The words' case (Case: As written, UPPER, lower, Title, Sentence) is a choice per font, for the four with both cases
(`title_18`, `med_bold_16`, `med_ital_15`, `med_black_16`; the other three have capitals only). Two parts:
- The layouts' words: the exe rewrites the text of every object in that font as it patches the menus (`menu_case`,
  `patch_case`): same length, in place. Title leaves a, an, and, at, by, for, in, of, on, or, the, to, vs small (not the
  first word); Sentence capitalises the first word, the one after `.` `!` `?` `:` and the first after a blank line (a
  wrapped line goes on with its sentence), and keeps National Hockey League, Stanley Cup, Players' Association, Hitz and
  Midway in capitals. In a Title font, a sentence (6 words or more, 3 or more on one line: the globe's place
  descriptions, messages, the tutorial) is written in sentence case; labels and columns of labels or names stay Title.
  Kept words (`menu_case_keep`, plus NHL, NHLPA, CPU, MVP, HQ, OT, AI, TV, II, III, IV, GM, PIM, GAA, HUD, DVD, PC, USA)
  keep their spelling; printf codes (`%d`, `%s`) are left alone. Whole texts (up to 1023 characters; was 127: the
  franchise welcome page's paragraph changed case for its first lines only).
- Highlights over a paragraph (the franchise welcome page, the help pages: coloured words, each its own object, laid on
  a left-aligned paragraph's words in the game's font): each takes the paragraph's letters at its place (so its case)
  and moves by the difference the font shown makes there (`patch_text`).
- The words the game's code fills in (names, teams, values) are not in the layouts. For UPPER and lower the Studio points
  the font's other letters at these in the mod's `FE/fonts.cmn` (the game's own sheet when the font is not redrawn), so
  they follow; for Title and Sentence they stay as the game writes them.
The main menu's first entry is one of those: its code sets it to "exhibition" (or "quick start") from the game's own
strings, so the exe gives those two strings the Menu items font's case in memory (`case_literals`).
The menus switch (below) turns both off.

Lists stay lined up (`patch_text`, hitz_fe_patch.c; the Studio's drawings do the same, `lineUp` in menus.js). Most words
are centred objects (Sj 5) placed so that, in the game's font and spelling, a list's left edges meet; a word of another
width (a mod's font, or a case) moves its left edge by half the difference. So the exe measures each centred word as the
game had it (the game's `fonts.cmn`) and as it is now (the mod's), and moves the words of a list (3 or more of one parent,
font and size whose left edges were within 4 units) to keep their left edge. A lone centred word (a heading) keeps its centre, and so do words that share one centre (the pause menu: like-width words whose left edges meet by chance).
A word of another parent joins a list when, on the screen, it starts at the list's left edge in its font and size within 40
units above or below one of its words: franchise's edit player screen (`createplayer_02.fng`) has five words in a group and
APPEARANCE and CONTINUE at the top level under them. Only next to a list: the tutorial's centred paragraphs and the jersey
number grid have words that start together by chance.
Some words leave a hole for a picture: Choose Teams' `PRESS     TO CONTINUE` has the A button in its run of spaces. For a
word with 3 or more spaces in a row, the exe sets as many spaces as keep the hole's width in the font shown and moves the
word so the hole's middle stays where it was.

## Parts a player can switch off

RINKMASTERED OPTIONS > MODS..., A on the mod in play: the title screen (mod.ini `title_*`, `subtitle*`) and menu pictures and
fonts (`textures/menus`, `textures/menufonts`, `FE/fonts.cmn`, `menu_movie`, `menu_case`). Only the parts a mod has are listed. Teams,
players and what belongs to them (rosters, logos, uniforms, faces, announcer calls) are the mod itself: no switch. The choice is the player's, in settings.ini (`[mods_off]`), never in the mod.

## 3D logo models (`logo3d.py`)

Model chunks in `Fe/3DLogos.cmn` ('xoB\xd8' total-8, 'ptSX' total-16; offsets below are from 0x18):
- 0x10: u32 material count, u32 vertex block offset; 0x18: model name (64 bytes, "Montreal").
- 0x58: materials, 0x50 bytes each: u32 hash of the texture name (as the bundle's index),
  texture name (60), u32 render flags (0x1470BA2C on faces, 0xC44F511A on black / registered),
  u32 kind (4 mostly), u32 1, u32 offset of its draw record.
- draw records, 12 bytes: u32 index count, u16 first / last vertex, u32 offset of the indices
  (u16 triangle strips; degenerate triangles join pieces).
- vertex block: u32 count, u32 stride 32, then x y z, normal, u v (floats); then the bounding box
  (6 floats), padded to 4 bytes.

A logo is its outline extruded: the face flat at z = -11 (normal -z), its texture mapped planar
(u = 0.5 + x/170, v = 0.5 + y/170: v runs down the picture with +y), a black 45-degree chamfer from
the face's edge out ~4 units to z = -7.2, and black sides back to z = +11; no back face, and the
game draws them without culling (the originals' windings are mixed). Most have a small `registered`
disc beside them. New Jersey has two models of the same name (the game shows the second); New Jersey
and Phoenix use `refmap.tga` on their sides. The bundle's entries can be replaced in place (the
index order kept; the game searches it linearly).

## Speech

`Sound/BaSpeech.*` (announcers, ~350 MB) and `PlSpeech.*` (players' on-ice chatter) are "SPEECHMAN"
banks, decoded 2026-12-12 (`scripts/speech/speechbank.py` has the byte layout; `xadpcm.c` decodes).
The `.dat` is a run of RIFF/WAVE clips (Xbox ADPCM, format 0x69, 22050 Hz mono, 36-byte blocks of
65 samples), 2 KB aligned; the `.hdr` indexes them:

- **Sentences** (696 in BaSpeech): a list of parts played in order.
- **Parts** (702): one slot of a sentence, with N takes (elements) the game picks between. 5,939
  fixed clips, about 3.9 h: everything that is not a name.
- **Name slots**: parts flagged `0x4000` have runtime cache elements instead of clips; the clip is
  looked up by id in a **cache table** (key = `0x4000 | lookup << 10 | part`), entry j being the
  clip for the lookup's j-th id (**QLKP** lists the ids that have clips, ascending). 13,675 clips:
  - player id (the `players.db` id): 897 ids, 13 contexts each (parts 3, 66, 78, 80, 90, 177-182,
    178, 255, 598): name before a phrase (3, 90, 598), after one (78, 80, 255), alone (66, 177-182).
    641 of the ids are in the game's players.db; 256 are not (cut players, ids 2162+).
  - team id (`teams.db`): 10 contexts. Part 8 ("Tonight from Detroit!", ids 0..94); parts 9, 11,
    13, 14, 22, 54, 65, 93, 332 (215 ids up to 228): "The Detroit Red Wings", "FOR THE RED WINGS!",
    "For your Detroit Red Wings!", "THE RED WINGS!" (opening or closing a call), "Welcome to Detroit!".
  `speechbank.CONTEXTS` describes each context. All are the play-by-play announcer.
- **Speakers** (`speakers.py`, voiceprints): the bank stores one speaker after the other. Parts
  0-371 and 599+ are the play-by-play announcer (3,537 clips, 1.66 h), 372-597 the colour
  commentator (2,402 clips, 2.33 h). `sessions.py` joins one speaker's clips into listen-and-repeat
  recording sessions and cuts a recorded take back into clips.

`scripts/modstudio/data/pronunciations.json` is the NHL's 2026-27 pronunciation guide (1,521 players,
UPI phonetic respellings such as "KRAWZ-bee"), parsed by `scripts/speech/pronunciations.py`: the
spelling a voice model needs for a name the announcer never recorded.

**How the game names a player** (read from the code, 2026-12-12): the header's u32 fields at 0x100
give the main block's size (0x100, read whole: sentences, parts, lookups; QLKP TABL 0x130, count
0x134, QLKP ELEM 0x13C) and the cache block's file offset and size (0x148, 0x164; CACH TABL 0x14C,
count 0x154, CACH ELEM 0x158, offsets relative to the block). A cache entry is u32 .dat offset, u32
clip size, u16 60 (the RIFF header's size), u16 pad. At a match's start the announcer code
(`sub_00150080`) hands bSpeech (`sub_001D1980`) the player ids it may name, once per name part; each
id is found by a **linear** scan of the lookup list, and the cache entry at the same position is
copied into one of the part's 32 slots (the clip streams from the .dat when it plays). Ids missing
from the list get no name. The game hands over the two line-ups only, and a substitution during the
match (`sub_00059960` builds the teams again) loads no names: a player brought in was never named.
`sub_001D1980_enter` (recomp_manual.c) hands over both whole rosters, 22 ids, instead (2026-12-30;
`[SPEECH] names for 22 players` in the log).

**A mod's name calls** live in its voice library, keyed by who is called rather than by game id (a
re-import may renumber players): `speech/voice/<key>/pNNN.wav` (PCM, any rate; the Studio writes
22050 Hz mono 16-bit) and `voice.json` there (name, spoken name, each take's line and speed, the
Fish model: the Studio's only). `<key>` is `nhl<NHL player id>` for imported players (from
`studio/players.json`), `id<game id>` for others, `team<ABBR>` for a team. `speech/players.txt` and
`speech/teams.txt` ("<game id or team slot> <key>" per line) say which ids use which folder; the
Studio rewrites them whenever it saves (`commentator.write_map`, `write_team_map`). The first layout
(`speech/players/<id>/`, `lines.json`) is moved into the library when the Commentator page opens.

**Team calls**: 10 contexts keyed by the team's slot: city (8 "Tonight from Detroit!", 65 "Welcome to
Detroit!"), full name (9, 11 "The Detroit Red Wings", 14 "For your Detroit Red Wings!"), nickname
(13 "FOR THE RED WINGS!", 22, 54, 93 "THE RED WINGS!", 332 "The Red Wings."). Every slot of the game
has its takes (lookup 2: slots 0-94; 3 and 4: 215 slots up to 228), so a renamed or new team keeps
the old team's calls until the mod has its own. The announcer never names an arena (no name slot, no
fixed line).

At start-up the exe writes the mod's calls into its own copy of the bank in the patches layer
(`native/src/hitz_speech_patch.c`): player ids appended to lookups 0 and 1, one entry per player cache
at the same position (a player the announcer already calls is repointed instead), the main block
grown at its end and the cache block moved after it (4 KB aligned); a team's slot repointed in place
in the 10 team caches. Clips are Xbox-ADPCM encoded and appended 2 KB aligned to a copy of the .dat
made once (each rebuild cuts it back to the original size), capped at the longest original take of
the context. A context without a take uses the nearest one (`k_fallback`, `k_tfallback`). Rebuilt
when the takes change (`patches\speech.stamp`); a mod without takes removes the copy.

## Uniforms (`jerseys.py`)

`Jerseys/JerseysComp.cmn`: LZSS-compressed bundle entries named by the lowercase x33 hash of
`<art>_h` / `<art>_a` (512x512 uniform sheet; `_h` is worn by the home team), `<art>_hBAK` (256x256
back for the name and number), `<art>_h09` (512x256 digits), `<art>_hAZ` (256x128 name letters),
`HE<art>hA` (128x128 helmet); `<art>` as `logos.SLOT_ART`. The sheet's layout (a numbered grid in a
match) is in `jerseys.py`'s docstring: the jersey front in the middle bottom (the model stretches
its lower rows: `FRONT_F2Y`), the back above it upside down, sleeves at the sides (cuff outside),
pants top left, socks top right, gloves bottom left. The 256x256 back (the model's `numbers` panel)
is upside down too: a front row y is its row 512 - y (its hem near the top, the shoulders at the
bottom edge). A sleeve's block (the block style's main stripe) runs from its bands to `sleeve_top`
(px from the cuff; 128 = the shoulder).

The all-white uniform every template is painted over is the Studio's own asset:
`scripts/modstudio/data/base/uniform_base.png` (512) and `uniform_base_back.png` (256), greyscale
cloth shading, refined by hand from then on. `make_base.py build` made the first version: 54 of the 76
team sheets share one shading layer pixel for pixel (a few, cze / van / tor, were redrawn with other
folds), so each pixel is copied from the plainest of that family with clean white cloth there; holes
where every team has a mark take a one-colour patch of any sheet, fitted on the cloth around it.
`export` / `apply` / `fill` hand a zoomed crop to an image editor and fold the fix back in (only drawn
texels that changed). The models draw: pants top left (and the skater's lower pants bottom right),
socks top right, the sleeve band, the front column below the collar, gloves bottom left; the sheet's
top middle is never drawn. Without the files `jerseys.py` falls back to the old median of every
team's white. A template (`DEFAULTS`: a stripe style from `STYLES` with colour roles body / c2 / c3 /
c4, collar, shoulders, pants, gloves, socks, number colours; hem, sleeve and sock bands and the crest
placed in the sheet's own pixels (a hem stripe whose third item is `'front'` is on the front only,
the back plain under it: a band at the crest's height, lifted there by `body` stripes below it), as the originals were painted: no remapping) is painted over it,
the crest printed in (the NHL's dark-background logo on dark jerseys), the digits and letters
recoloured. Per mod, `studio/uniforms.json` keeps each team's mode (`template`, or `keep`: the game's
uniforms with home and away swapped, as today's NHL wears the dark one at home) and its two
templates; the Studio's Uniforms tab edits them live against the game's own sheet. Save & build
writes the team shown (`/api/uniform/save`); Rebuild all teams, under the team list, writes every
team's saved uniforms again (`/api/uniform/build_all`, about a minute: after a change that touches
them all, such as the blend). The tab has a
Jersey / Pants / Socks / Gear (gloves and helmet) / Numbers / Goalies tab each: pants take side stripes
(`pant_stripes`, width px and colour, centred on `pant_x` across the leg, first toward the back;
`pant_stripes()`), measured on the skater: the shell `ppants` (x 0..126, y 0..192, both legs) runs back
at x 0, outside ~54..72 (default 63), front at 126, y down the leg; the waist piece `cooperalls`
(x 384..512, y 344..512, mostly under the jersey) wraps the leg down the sheet (back ~352, outside
~428..440, `waist_y` default 434) at twice the texels (`WAIST_SCALE`), so the bands there are twice as
wide. A picture down the leg (`pant_img`: '' none, `logo`, or a crest picture; `pant_img_x/y` on the
shell, `pant_img_w` its longest side, `pant_img_rot`, squeezed across by `PANT_ASPECT` 2.2 (the shell's texels
are ~2.2x wider around the leg than down it, measured per triangle) times `pant_img_aspect` (1 = true shape), `pant_img_flip` left-right (the shell runs back to front, x 0 to 126), `pant_img_col` one colour for all of it;
`print_pant`, kept to the shell; the other leg shows it mirrored, as the shell is shared). Team colours:
the Jersey tab's four (`TEAM_ROLES` body, c2, c3, c4) sit on top of the inspector; any other colour
(`COLOUR_KEYS`) may hold one of their names instead of a hex and follows it (`_full` resolves them
before painting); the logo's colours beside them only copy a hex. The Jersey tab is laid out by part of the body,
each section with its own colours and placement, the everyday ones first: Colours, Crest & patches, Hem
stripes, Sleeve stripes (with the slant), Shoulder zone, Collar, Stripe preset; then Side panels and
Cloth. A section that is a feature (the shoulder zone, side panels, the pants
picture) has an On/Off switch in its header: off, it stays shut; switched on, it opens. The inspector's left edge drags it wider, the « / » button in its top right
corner toggles it (from 640 px every tab shows two columns); its width, the open sections and the stage's view are
kept in localStorage (`ue-insp-w`, `ue-insp-wide`, `ue-open`, `ue-view`). Gear: an automatic helmet takes
the jersey's colour. The collar (`collar_paint()`, measured on the skater): the strip's rows 129..144 lie
around the neck, row 129 the inner edge, x 389 the back of the neck and ~511 the front (both halves share it);
`collar_in` / `collar_in_w` a band along the inner edge (the game's own Columbus collar has one). `tab_on`: the
modern collar's insert, part of the collar at its front (the strip's x 512 is the front centre), in `tab_col`
(default the jersey's): `TAB_TOP` px around the neck at the neck edge, widening to `TAB_BOT` at the outer
edge, both the collar's colours stopping at it. `collar_nhl` prints the NHL's shield on it, centred on the
front (each half of the collar shows its half, mirrored; row `NHL_Y`, `NHL_W` px; its own silver and black
from assets.nhle.com, `nhl_shield()`). The sizes are fixed (set by the user in the Studio), the same on
every jersey; only the tab, its colour and the shield are options. Socks take their own stripe list (`sock_stripes`, width and
colour role or hex, from `sock_y` down; none = the jersey's hem stripes), gloves a hand, cuff and finger
colour painted over fixed areas of the sheet (`GLOVE_CUFF`, `GLOVE_FINGERS`, drawn by the user; the
cuff's shading is flattened there, the game's glove carries a maker's mark).

The blend (`Paint`): the base's folds (it blurred, two 9 px box passes) multiply the colours, and its
fine detail (the weave and vent holes) is added on top at the same strength on every colour, softly
capped at +-0.11 (`WEAVE_CAP`; the sheet's region edges reach +-0.47 and are not cloth), times the
template's `weave` (default 1.4; 1 = the game's own, about +-7.5 levels on 37 original sheets, light and
dark alike). A plain multiply had let it fade with the colour, to +-1 on navy.

The shoulder zone (`zone_*`, `ZONE_DEFAULTS`, `zone_paint()` / `zone_flare()` / `zone_back_paint()`;
2026-12-06, it replaced the shoulders' yoke, the stripes down the arm and the arm insets, three takes on
one design): the tops of the shoulders and the outside of the arms, `zone_col` inside ('' none), a line
(`zone_line`, `zone_line_w`, inside the outline) and stripes (`zone_stripes`, [width, colour], outside the
zone or inside: `zone_stripe_side`) along its edges: all round (`zone_edges` `both`: the chest, the arm,
its end, the back) or the front edge only (`front`). Across the chest (`zone_chest`): `flat` to row
`zone_front` dipping `zone_curve` toward the sides (the old yoke), `v` straight from the arm's front edge
at the seam down to the neck's tip (256, `zone_front`), or `none`. On each sleeve `zone_arm` px down from
the shoulder (128 the cuff, 0 a cap alone) between rows `zone_arm_back` and `zone_arm_front` (back of the
arm ~208, top ~245, front ~283, underarm ~308; 188 all the way round the back), its end rounded
(`zone_round`) or, `zone_end` `flare` (the Flyers'), the upper arm around it back in the jersey's colour
over the sleeve stripes, flaring into them with concave corners. A flat chest whose edge at the seam runs
below the arm's front edge gets the old yoke's cap to join them (sleeve x 100..128, rows 228 to the
chest's edge). The back (name-and-number texture): down to `zone_back` at the middle and at the sides
`zone_back_side`, 0 = meeting the arm's back edge at the armhole, the curve between following the chest's
shape. Measured on the skater: a sleeve's row at the seam is the front's same row (~245..300); on the
back the armhole runs from the shoulder top (sleeve row 245 = the back's 244.4) to the armpit (sleeve
rows 188 / 346 = the back's 191.7; `SEAM_BACK`). The old settings (`yoke_*`, `arm_*`, `inset_*`) are moved
over by `migrate()` when a template is read (`_full`, `team_state`); every saved jersey paints the same
(checked pixel by pixel, 2026-12-06), but the Flyers' 60 px at the shoulder seam that the old inset
outline had left orange. The Studio's Shoulder zone section: shapes to start from (Yoke, Rounded cap, V
to the neck, Down to the cuff, To the elbow), then the colours, the edges and the placement; FRONT, ARM,
END and BACK handles on the sheet.

Slanted sleeve bands (`sleeve_tilt`, `sleeve_hi`, `sleeve_band()`; the Predators'): a sleeve's rows go once
around the arm (back ~208, outside ~250, front ~283, underarm ~308), so a cut tilted around the arm is a
wave across the rows: every band edge moves `sleeve_tilt * cos(2 pi (row - sleeve_hi) / 158)` px up the arm,
highest at `sleeve_hi`; edges at the cuff or the shoulder stay put (a block still reaches the cuff). The
rows run evenly around the arm (measured on the skater), so this is a flat cut through it. `sleeve_slant`
`'straight'`: straight lines instead of the wave, peaking at `sleeve_hi` and falling evenly both ways around
the arm to the opposite side (a V on the sheet).

Pointed hem (`hem_peak`, `hem_peak_back`, `hem_band()`; the Avalanche's): the hem stripes rise to a point at the
middle of the front (and the back), `hem_peak` px at the centre and straight down to the side seams, anti-aliased
along the slope. A band that reaches the bottom edge (a leading `rest`) keeps its straight bottom; only its top
rises. 0: straight stripes, drawn as before. The crowd shirts follow the front's (`paint_fan`: the same rise in
sheet rows, on top of their usual hem dip). The Studio: Hem stripes > Point; the HEM line on the sheet is drawn as
a chevron.

Stripes: a template's hem stripes and sleeve bands are its own lists (`hem_stripes`, `sleeve_stripes`:
width px or `rest`, colour role or hex, or `none`: a gap that keeps its width and shows what is under
it, such as an arm band), edited like the socks'; empty, they are its style's, and a
style (`STYLES`) is only a preset of the two lists, picked from a searchable grid. Side panels
(`side_*`, `side_panels()`), measured on the skater: the front column's edges (x 128 / 384) are the
side seams and the armpit is near y 330 on them; the back texture runs 1:1 across (its row 512 - y),
so a panel wraps past the seam onto its edges (`side_back`), down to the bottom edge, the hem stripes drawn over it (a leading `rest` hem stripe is a band from the bottom edge up to `hem_y`, so a thin stripe over a thick one ends the panels there); a sleeve's underarm is rows ~288..336
(`SIDE_ARM_Y` 308), the outside of the arm ~248, its shoulder end x 128 / 384, and the front of the
arm (facing forward with the arm down) rows ~270..285. The stripes down the arm and across the chest are the shoulder zone's edges (above).

Crests and shoulder patches: each jersey picks its crest picture (`crest_img`) and, when shown
(`shoulder_on`), its shoulder patches' (`shoulder_img`): '' = the team's logo (the Logos tab's, light or
dark version by the cloth under it), `nhl:<variant>` one of the versions the NHL publishes
(`logos.nhl_variants`: logo and its dark-jersey version for every team, a secondary logo for a few, and every past one from the NHL records site's logo table, `logos.nhl_history`; which
exist is checked once a month and kept in the cache), or one of the team's own pictures, `.png` / `.svg` kept in the mod
at `studio/uniform_art/<abbr>/` (`art_list` / `art_add`; packages carry them). A picture with no
transparency loses the plain colour round it (`logos.key_background`). The patches sit as the game's own
did (tor_h, can_h, wsh_h ...): centred at (`shoulder_x`, `shoulder_y`) = (140, 263) by default and
mirrored at 512 - x, the logo fitted in a `shoulder_w` square and turned a quarter so its top points at
the neck: on the model the sheet's +x runs to the neck at the left patch (measured on the skater's UVs),
so the left one turns clockwise, the right one anticlockwise (not mirrored).
`shoulder_at` 'sleeve' (Crest & patches > Shoulder patches > On the sleeves; 2026-12-18, for the rare
jerseys with a logo between their sleeve stripes) puts the same patches on the sleeves instead: centred at
(`sleeve_logo_x` px from the cuff, row `sleeve_logo_y` = 250, the outside of the arm) and at 512 - x on the
other sleeve, turned as on the shoulders (a sleeve's row at the shoulder seam is the shoulder band's row:
one strip from the cuff to the neck, so its top points at the shoulder). "Centre on the stripes" sets x to
the middle of the sleeve stripes at that row, a tilt included (`jerseys.sleeve_centre`); the crowd shirts
put it on their sleeve strip.

In a match the game builds each player's back on the CPU: the team's `_hBAK` with his name (from
`_hAZ`) and number (from `_h09`) copied in, into a new 16-bit texture per player. The three are read
from memory, never drawn, so the renderer's mod textures cannot reach them (every back stayed the
game's own, also the swapped ones of `keep` teams). The exe writes them into the bundle instead
(`native/src/hitz_jersey_patch.c`, at start-up into the patches layer): every 1555 / 8888 texture
whose level-0 XXH3 has a picture in the mod's `textures/uniforms/` gets it, stored unpacked. The
digits' and letters' entries hold a glyph table before their `gmIX` chunk (256 / 1088 bytes), and
some entries' LZSS streams end short of the stated size (past the texture).

Twins: 647 of the bundle's 2842 textures are byte-identical to another (200 groups: Vegas' and
Seattle's helmets, a team's home and away letters, CHI's and TB's home letters, one helmet on 64
teams), so a picture keyed by their bytes reaches every twin and the last one loaded shows on all of
them (2026-12-08: Vegas in Seattle's navy helmet, Buffalo's home names in its away letters). The
Studio salts the twins it paints (`jerseys.salt_list`: the NHL teams' uniform parts and goalie gear,
102): one byte of level 0 XORed with the entry's rank in its group + 1 (the low byte of the last pixel
for 1555 / 8888, the last byte for DXT), keyed so, and listed in `textures/uniforms/salt.txt`
(`<entry hash, 8 hex> <n>`); the exe writes each listed entry so changed (stored unpacked) into the
patched bundle, so its bytes, and its keys, are its own.

The glyph table (`FONT` chunk; `jerseys.font_table`): u16 first character, count, height, 0, then per
glyph four floats u0 v0 u1 v1 and u16 width, advance. Digits: '0'..'9', all 99 px high, 47..68 wide,
in a different order on every team's texture; letters: from `'` (39), 52 entries of which `'`, `-`
and A-Z are drawn, 28 px high. Since the game reads the boxes from the team's own table, every glyph
is drawn into the team's own boxes (the box sets its size on the back).

`jerseys.glyph_texture` makes the finished digits / letters. With a font file (`num_font`,
`name_font`) each glyph is drawn from it by `draw_glyphs`: supersampled 4x, the outlines grown around
it in sheet px (`num_in_w`, `num_out_w`, `name_out_w`), as tall as its box (`num_size` / `name_size`,
% of the box, the outlines included) and `num_width` / `name_width` % wide, squeezed to fit; alpha is
all or nothing, as the game's 1555. Font ids: `b:<file>` one bundled in
`scripts/modstudio/data/fonts/` (Google Fonts, OFL, licences beside them), `u:<file>` one of the
user's font library, `%LOCALAPPDATA%\NHLHitz2003\fonts\` (every mod's; for fonts that may not be
shipped with the Studio, e.g. fan-made team lettering licensed for personal use only: never in the
repo). A mod carries the library fonts its templates use: build and package export copy them into
`<mod>/studio/fonts/library/` (`jerseys.keep_lib_fonts`), so a `.hitzmod` stays editable anywhere; a
`u:` font is read from the library, else from that copy, `m:<file>` one of the
mod's own in `<mod>/studio/fonts/` (added through POST `/api/uniform/font`; GET `/api/uniform/fontfile` serves a font to the picker, which
shows every font in its own face: a pop-up font browser with a search box, grouped bundled / library /
the mod's own; arrows and Enter pick, Esc closes). `num_font` '' uses the
game's glyphs, recoloured: the team's own (`font`, another team's `<art>` redrawn into the team's
boxes by `font_refit`, is still read but no longer offered); `name_font` '' follows the numbers, `'game'` keeps the game's letters.
An outline's colour `'none'` leaves it out (in a recoloured sheet an inner outline takes the colour
inside it, an outer one turns see-through).

### Alternate jerseys

The game offers each team its regular jerseys, then the throwbacks a player has unlocked
(`sub_0018EE70(team, with throwbacks)` counts them; read from the code, 2026-12-18). The regular ones are
teams.db byte 185 of the team's art record (in-memory record +0xD1): 2 = home and away, 3 = home, away
and the alternate (kind 2, the five textures `<art>_3`, `_3BAK`, `_309`, `_3AZ`, `HE<art>3A`). The
alternate needs no unlock. The throwbacks are counted after the regular jerseys (Choose Jerseys: an index
past them is kind `index - regular + 3`), so one more regular jersey leaves them as they are. On the disc,
14 teams have 3 (bos buf chi col edm fla la nsh nyr ott phx sj tor van; Utah's is the 2003 Coyotes'
green); Pittsburgh has the textures but 2. A team whose art is 30 or more (a mod's Vegas and Seattle)
always got 2. The wrapper `sub_0018EE70` (`hitz_teams_jerseys`) gives it the third when its byte 185 is 3.

The Studio's Uniforms tab has a third side, Alternate, with its own choice (`alt_mode` in
`studio/uniforms.json`; `alt` holds its template, the home one to start with):

- `off`: no alternate (byte 185 = 2);
- `game`: one of the game's own jerseys for the team: its alternate, or the one picked (`alt_pick`, below);
- `template`: drawn from the template like home and away, painted over the game's own alternate where
  there is one.

The default is what the game does (`jerseys.alt_default`). A build writes byte 185 into the mod's
`FE/teams.db` for each team built, and the alternate's back moves into `backs.ini` as `[<art>_3]`.

For the 17 teams with no alternate in the bundle (`jerseys.alt_arts`), the textures are added. The Studio
lists them in `textures/uniforms/alts.txt` (`<new hash> <home hash> <name>` per line). The exe
(`hitz_jersey_patch.c`) adds each as a new index row at the end of the index, holding a copy of the home
entry. The game searches the index linearly, so the new rows are found like any other; the header's
count and index size grow with them. Each copy is salted through `salt.txt` like a twin, with a byte of
its own art (`jerseys.alt_salt`: 0xA5 plus the art's place, above the twins' 1..64). That way its keys
are its own even where two teams' home textures are twins. `jerseys.texture()` reads such a name as the
home texture keyed with that salt, so the Studio paints it like any other.

The game's jerseys as an alternate (2026-12-29). The bundle holds 64 throwbacks, `<art>_<yy>` (`_<yy>BAK`,
`_<yy>09`, `_<yy>AZ`, `HE<art><yy>A`), for 28 teams (none for Florida and Nashville). Players unlock 53; 11 are in no
list of the game's (`jerseys.UNOFFERED`: ana 95 98, car 79 93 (Hartford), cgy 81, col 81 (Quebec), phx 94 (Winnipeg),
pit 91 92 95, stl 92). The Alternate side shows them all with the 2003 pair and alternate (`jerseys.game_jerseys`);
a click only looks, a button uses one (`alt_pick` = `h`, `a` or the year; none: `<art>_3`). The build copies
its five pictures into the mod as the alternate's, the same way as a template's (over the game's own, or over the
added copy of the home ones), and writes its digits' and letters' places to `backs.ini` `[<art>_3]` (`num_box`,
`name_box`: `jerseys.game_glyph_ini`), since each jersey's glyph table differs. All 139 have the same five sizes and
formats. The unlockable throwback stays, so a picked one is there twice once unlocked.
`alt_kit` (`{<jersey>: {gloves, glove_cuff, glove_fingers, helmet}}`, hex colours) repaints the gloves' area of the
sheet and the helmet, as a template's; a key left out: the game's.
`alt_num` (`{<jersey>: {on, num_* / name_* / anum_* keys, body, c2, c3, c4}}`, a template's Numbers keys) changes its
numbers, name and sleeve numbers; without it, or `on` false, they are copied as they are, none on the sleeves. It
starts from the jersey's own colours (`jerseys.num_start`, read by `_glyph_layers`: up to three, inside out; the blur
between two is not counted as one). With no font picked, `jerseys.recolour_own` repaints the jersey's own digits and
letters: a colour not changed keeps its pixels, so all 139 jerseys come out the same when nothing is. With a font
they are drawn as a template's. Places and sleeve digits go to `backs.ini` `[<art>_3]`, so the game needs nothing new.
The editor's picture of all this: `POST /api/uniform/game_preview` (`jerseys.game_preview`).

### Names and numbers on the back

In a match the game builds each player's back on the CPU (read from the code, 2026-12-06): the team's
`<art>_<s>BAK` (256x256) with his number (`sub_00149A40`) and name (`sub_00149B30`) stamped on, each
glyph copied 1:1 from its box (`sub_00149950`, which calls the copy at `sub_00022CD0`; opaque pixels
only), so a box's size is the glyph's size on the back. The back texture is stored turned half round
(its top row at the hem); seen as worn, x counts from the left and y up from the hem, a glyph's
bottom-left corner at (x, y):

- number: `'%d'` (`'%02d'` for 0); one digit at x = 128 - w/2, two at x = 128 - (w1 + w2 + 4)/2, the
  second w1 + 4 after the first; y = 135 - height/2 (the table's height, 99).
- name: x = 128 - W/2 with W the sum of (width + 1) over its characters inside the letter table (upper
  case: `'` and `-` count; `sub_00134DD0`); then each A-Z is stamped and steps width + 1, anything else
  steps 4 unstamped (so `'` and `-` are never drawn); y = 210 - height/2 (28).

w and width are the table's per-glyph width; halves round down. `jerseys.back_layout` / `compose_back`
do the same for the Studio's previews (the Numbers tab, and Name & number on the 3D model).

A template moves them (Numbers tab, Placement; px, y up): `num_x`, `num_y`, `num_gap` (the digits'
gap, game 4: e = gap - 4, the first digit e/2 left, the second e - e/2 right), `name_x`, `name_y`,
`name_gap` (each step's gap, game 1: e = gap - 1 more per character, the whole name -(e x its
characters in the table)/2, rounded down). `build()` writes them, where they differ from the game's,
to the mod's `textures/uniforms/backs.ini`, one section per `<art>_<h|a>`; `hitz_backs.c` applies them
from entry hooks on the three functions, recognising the team by its texture's name hash (the
loader's: h = h * 33 + c from -1, letters lowered) in the slot's numbers / letters record (the loader
object + slot x 0xF0 + 0xBC / 0xD0; +0x14 its font: +8 first character, +0xA count, +0xC height).

**A box around the name** (2026-12-29; `name_plate`, off by default): `jerseys.name_plate` paints it into the back's
picture before the game stamps the name: `name_plate_w` px wide (one width for every player, as it is in the
picture), as tall as the letters + `name_plate_pad` above and below, moving with `name_x` / `name_y`; its fill
`name_plate_fill` ('' the colour the letters show best on, `none` only the outline) and outline `name_plate_line`
('' the letters' colour, `none`), `name_plate_line_w` px. On one of the game's jerseys (`alt_num`): `jerseys.plate_on`.

**Glyph boxes of the mod's own** (2026-12-06). The game's letters are 28 px tall against a 99 px
number (real jerseys: ~38 %), and a font's glyphs squeezed into the game's boxes keep the game's
spacing. Drawn from a font file, a template's glyphs get boxes of their own (`jerseys.glyph_layout`):
each as wide as its glyph with its outlines and weight, packed row by row; the digits keep the game's
99 px (real size, ~30 cm) and stay above the arm digits; the letters are `name_h` px tall (default 36,
24..38). `num_wt` / `name_wt` (px) grow the fill before the outlines: bolder. `num_slant` /
`name_slant` (degrees, 0..20) lean the glyphs (italic, any font): each box grows by the lean, but its
step (the table's width, which the game lays out with; the stamp copies u0..u1 and never reads it) is
the upright width, so the glyphs overhang and sit as close as upright ones; the number and name move
half the lean left (in backs.ini's `num_x` / `name_x`) to stay centred. Glyphs too wide for the
texture are narrowed (6 % a step) until they fit. A name whose span (each
character's width + `name_gap`) passes 224 px is set in condensed letters (72 % wide). No texture
grows (a 256x192 letters texture crashed the match's loader, 2026-12-06): the letters keep the game's
256x128, and the condensed ones go into the digits texture's free room (right of the digits' last row,
above the arm digits); for such a name the hook points the letters' font (`[font]`) at the digits'
texture and puts it back at the next number / name. backs.ini carries the boxes: `num_h` / `num_box`, `name_h` / `name_box`, `name_cond`,
`name_fit` (`code x0 y0 x1 y1 step` in texels, comma separated). Before a team's number / name is laid out,
`hitz_backs.c` writes them into the font's glyph table (records at `[font+4]`, 20 bytes: u0 v0 u1 v1
floats normalised by the texture's size at `[font]` +0x18 / +0x1C, u16 width, u16 advance; the
height at +0xC), so the game centres and spaces them itself. The game's own glyphs (no font file)
keep the game's boxes: enlarging them would only upscale them.

### Sleeve numbers

The skater (`player.pck` "player", `playerx.pck` "player15" / "player33") has two more parts,
`NUMBER_10` and `NUMBER_01`: on each upper arm two quads side by side (the tens, the ones), about 6 cm
wide and 10 cm tall each, sharing their middle edge and its vertices. Their materials have no texture
(hash 0) and the game never draws them. A model's runtime materials are its file's, 0x40 each from the
chunk's 0x58: +0 texture hash, +4 flags, +8 texture (set at load, `sub_0001CA90`), +0xC name. Their
texture coordinates are placeholders (the shared edge's all 0.996).

The back has no room for arm art (the model uses 94% of it), but it is a linear texture: no mipmaps,
texture coordinates in texels (the model file stores them so; the vertex buffer holds them in texels,
the 0..1 file values x 256), and the game's stamp (`sub_00022CD0`) counts rows from the start of its
memory, mirroring x across its width. So rows added below it change nothing of the back. A team with
sleeve numbers (Numbers tab, "Sleeve numbers") gets a back 256x290 (and then every back the mod writes
does, both sides of every team: a player's back is made once, `sub_00149E60` via TexMgr
`sub_00044E30` at his team back's size, and refreshed from whichever team's back he wears with
`sub_000448F0`, a D3D rect copy at the size of the back he has, which fails outright when that rect is
taller than the team's back: he kept a stale back, another side's or another team's, with the new
number stamped over it, 2026-12-06. `hitz_backs.c` `backs_refit` copies again at the smaller height
when the two differ, from the `sub_00149A40` enter (the team back: loader + slot x 0xF0 + 0x94, +0x14),
for teams outside the mod; a back too short gets no sleeve number) (the bundle patch takes a 1555 picture
up to 64 rows taller than the game's and grows the chunk: its size at +4, its height; the word after
the format tag is the row pitch - 1, unchanged). Each player's copy of it (made by `sub_00044E30` /
refreshed by `sub_000448F0` from `sub_00149E60`) carries his arm window: cols 1..38, rows 257..288,
38 x 32 texels, clear round it. At the jersey's own resolution (~3.2 texels a cm on the sleeve and on
the back's number alike, measured on the meshes) that is the two quads' 12 x 10 cm.

When the game stamps a player's number (`sub_00149A40`, its third argument the back), `hitz_backs.c`
stamps his sleeve number into the window with the same stamp (a glyph record of its own: u0 v0 u1 v1 of
the digits texture, the width), digit by digit from the arm digits the Studio draws into the team's
digits texture below its glyph boxes (digit d at x = 38 d + 1, y = 200, `arm_h` tall, `arm_w` wide).
Seen from outside, the arm reads a (0 at the tens' outer edge .. 38 at the ones') by b (0 at the top ..
32); the digits sit (38 - total)/2 + `arm_x` from the tens' edge (total: the widths and `arm_gap`),
(32 - `arm_h`)/2 - `arm_y` from the top. The window holds the picture turned half round (col 38 - a,
row 288 - b), as the stamp turns glyphs: a digit at (a, b) is stamped at x = 217 + a, y = 289 - b - h.
On each draw of a skater whose back has a window (`sub_0001CD90` / `sub_0001C480`, the "numbers"
material's texture), both arm parts take that texture (flags as "numbers", bit 0 clear) and the arm
vertices point at the window (u = 39 - a, v = 289 - b), in the batch's vertex copy or else its vertex
buffer (batches at +0x38, 0x14 each: +0 u16 vertex count, +8 the buffer, its data at +4 in the
0x80000000 alias of RAM, +0x10 the copy; 36-byte vertices, u v at +0x1C). The arm vertices per model
are in `hitz_backs.c` (from `jerseys.arm_strip`); the hook first checks the shared edge still holds
the model's value or its own. The quads alpha-test, so the sleeve shows round the digits (the rows
under them are also painted in the sleeve's colour and grain). `backs.ini`: `arm=1`, `arm_h`, `arm_w`
(the ten digits' widths), `arm_gap`, `arm_x`, `arm_y`.

The back has little other room: free are about 85x9 px at the hem's middle and 16x38 at a corner.

### Goalie gear

Goalies: each team has two gear sets in the same bundle, `<art>_g<item>.tga` and `<art>_g2<item>.tga`
(item: `mask` 256x128, `pads` 256x256, `blocker`, `glove`, `stickblade` 128x128, `stick` 32x256;
DXT1, drawn, so ordinary mod textures replace them). Their entries are keyed by the name without
`.tga`, as the uniforms' are (`mtl_gpads`, `mtl_g2pads`: the x33 hash of the lower-case name); the
Studio's `gear_index()` still scans the chunk names (35 s; the keys are cached in `goalie_keys.json`).
How the game picks them (traced 2026-12-18): one loader sets a
side's jersey and its goalie gear together, `sub_0014A4D0` (Choose Jerseys on every change, match setup:
about 20 callers) or `sub_0014A8F0`; both ask `sub_00149640(side, kind, team record, art out, letter
out, gear out)` for the name parts: the art (`0x300AB8[record +0xD1]`), the jersey letter (kind 0 `H`,
1 `A`, 2 `3`, a throwback its year from the unlock record's +0x48) and the gear suffix: "" unless the
side's flag at `[this+0x1E0] + side*0x1C + 0x34`, +0x18 is 1, then "2" (likely the second goalie). The
names are then `%s_G%sMask` / `Pads` / `Blocker` / `Glove` / `Stick` / `StickBlade` (0x2CD744..), each
loaded by its hash into the side's slot (`sub_0014A2B0`); at match setup `sub_001B5E80` puts them on the
goalie model's parts by name (`mask`, `glove`, `blocker`, `pads`). The suffix never depends on the
jersey. An alternate's own gear (2026-12-18; the Goalies tab on the Alternate side: Team's gear / Its own
gear, `alt_gear` 'own' and its design `alt_goalie`, the goalie keys, kept when switched off; its team colours
the alternate's when drawn from a template): the Studio writes six `<art>_g3<item>` copies of the first
goalie's set into alts.txt (`jerseys.alt_gear_lines`), each salted `ALT_GEAR_SALT` (0xC8) + the art's place
among the 32 NHL arts, and paints them (`alt_gear_keys`); the exe's wrapper on `sub_00149640` makes the
suffix "3" when the side wears the alternate and alts.txt lists `<art>_g3mask` (`hitz_jerseys_alt_gear`), so
both goalies wear it with the alternate and the game loads it through its own path. Home, away and the
throwbacks keep the team's gear. The
goalie's jersey is the team's own sheet (same bytes, a second entry), so a template covers it. Each
team picks a kit (`goalie` in `uniforms.json`): `original`, or one of `GOALIE_KITS`, the game's own
plain sets (black, white with a wood stick, white with black trim) and `white`, stitched from the
blank pieces of several teams (`GEAR_WHITE`; Carolina's blocker lettering filled in). Default: `white`
for the teams in `logos.PENNANT_NEW`, else `original`. Some sets share a texture with a classic or
alternate set; those change with it.

`modern` is the Studio's own set, in styles whose layers are only coloured, never drawn per team
(`goalie_styles`, `_modern_art`, `modern_kit`). A style is a pad's build, a folder
`data/goalie/modern/<style>/` with a `style.json` (`name`, `order`, `pattern`: its usual sub-style): `baseline` (a sleek pad:
one flat face broken at the knee and the boot) and `tstyle` (thigh ribs, three flat knee rolls, a
stitched shin). Its `pads.png` is its own art for the columns it covers (x 0..185; measured on
goalie.pck's pad mesh: x 0..33 the inner side, 36..137 the front, 137..153 the outer roll, 153..186 the
outer side, the back beyond; both pads share it, mirror pairs), the `white` kit's elsewhere;
`pads_clean.png` its clean twin. Both are painted by `data/goalie/modern/paint_pads.py` (run by hand)
from the white kit's own leather: whole seam-free pieces of it moved into the new panels, the seams
drawn to the original's profile. A pattern (the Studio's sub-style) is a set of colour regions, shared by every
style: `data/goalie/modern/patterns/patterns.json`, `<key>` = `{name, pads: [[layer, label, default
colour]], blocker, glove}` (the gloves' lists optional), its masks `patterns/<pattern>/<item>_<layer>.png`
(grey, 255 = all the layer's colour; `base` if not drawn is all of the style's columns). So far: `plain`
(base); `classic` (the T-Style's usual: `roll` the outer roll and side, `knee` the outer knee rolls,
`centre` the middle one, and on the gloves `band` and `trim`, a band across the blocker's board and
round the catcher's cuff with a thin trim on both edges: both glove textures run along the arm, the cuff
end at the left, so the band is a column, blocker x 47..58, catcher x 11..24); `chevron` (redrawn
2026-12-08 from renders and game photos of one maker's set: `main` an arrowhead on the outer side, from
the pad's top outer corner in to a point mid-face above the knee and back out to the roll above the
boot; `upper` all of the pad above a diagonal from the inner edge at the point's height to the roll at
the boot, round the arrowhead; `line` a thin swoosh beside the arrowhead, thickest at the point; `lower`
a triangle in the inner bottom corner; the base a diagonal band between them. Looks: "Main colour and
a line" (base + upper, main + lower, line) and "Coloured upper panel"; the board and the catcher's cuff
carry the same drawing); `panels` (a pad of zones, each its own colour, so one drawing gives many real sets'
looks: `col` a column down the outer side ending in a point below the knee; `stripe` a wide stripe
beside it that bends into a diagonal band out to the roll; `line` piping along the stripe; `band` the
diagonal band under it; `face` the lower face; `stripe2` a short stripe into the boot's outer block; the
base is the inner upper panel); `bolt` (`outer` a dark panel down
the outer side, from a point high on the roll, spreading across the lower face to the toe; `bolt` beside
it, its edge against the base a zigzag down the face; on the catcher both sit on the wrist cover); `slash` (a pad cut on one long diagonal: `wedge` all that lies outside / below a line from the roll's top across the face to the inner edge below the knee; in it `stripe`, a long stripe from high on the roll to the toe, and `dart`, a narrow dart beside it; `outer` the roll outside the stripe; in the inner panel, the base, `arrow`, an arrow outline, and `corner`, the corner it cuts off); `diagonals` (Baseline only: diagonal bands running from the roll down toward the inner edge: `tri` a triangle in the inner top corner, `line` a thin line beside it, `band` a band from the roll at the knee to the toe's inner corner, `toe` the face below it, `roll` the outer roll; the blocker's board and the catcher's wrist cover carry the same drawing the same way round); `crossbands` (T-Style only: `roll`; `band1` and `band2` straight across the face, the first and the third knee roll (the Classic set's `knee`, one colour each), `mid` the roll between them, its own colour (the base's by default); `diag` two triangles below them; on the catcher `body` is all of the glove beyond the cuff); on the catcher `slash` sits on the wrist cover, and `body` is the back of the hand (the upper half beyond the cuff). `chevron`,
`panels`, `bolt`, `slash`, `diagonals` and `crossbands` are drawn by
rule, each traced from a photo of a real set (`data/goalie/modern/paint_regions.py`, run by hand: the
pads on a unit pad, the gloves their own drawings: on the model the board's texture y grows toward its
outer edge, the left of a photo from the front; the catcher's upper half, y 0..61, is the back of the
hand, the lower the palm side, the cuff x 0..44 on both. `panels` on the catcher: on the wrist
cover `col` at the cuff's end, then `stripe`, `band` and the piping, their ends cut to a point toward the
hand; the body `face`). What the goalie model shows of each texture (measured: every texel's triangle against the piece's front direction, `goalie_figure()`): the pads' front is x 27..150 (flat on in rows ~26..215), x 12..27 the inner side wall, which a stance turns to the front, x 154..186 the outer side; the blocker's front is x 25..123, y 2..61, with a bevel round it (x 20..125, y 0..66). A drawing must fill the front and carry its colours across the pad's inner side wall and the board's bevel, or a strip of the base colour shows at the edge (`diagonals` and `crossbands` do: `wide()`, `SIDE0`, `board()`; the older patterns stop at x 43 on the pad and x 40 on the board). The helmet has its own designs, chosen apart from the pads' style (`goalie_masks()`: `data/goalie/modern/masks/masks.json`, masks `masks/<design>/mask_<primary|secondary>.png` over the shell's `base`, drawn by `paint_masks.py`: `plain`, `rays` (stripes fanning out from the face opening), `sweep` (bands swept back from the opening), `crown` (a jagged crown and chin), `arcs` (a wide band over the crown from the brow to the back with a thinner line each side, an arc a side from behind the ear to the chin close under the opening, the jaw and chin under a gap; its `secondary` thin stripes along their edges, its `extra` (a helmet-only layer, `mask_extra.png`, unpainted until given a colour) one more line a side over the crown: five bands), `stripes` ("Front stripes": the arcs' bands over the crown carried on under the opening straight down the chin, nothing on the sides), `bolts` (the shell coloured but for a band round the opening, edged with a few large lightning teeth)). The texture is not an even unwrap (a line straight on the picture bends on the helmet), (above the ears a texel covers a third of the height it does below them), so every design is drawn on the model: `jerseys.mask_surface()` gives each point of the picture its place on it (up, forward, lateral, from `Equipg.pck`, 4 samples a texel, cached in the Studio's cache as `mask_surface.npy`); `crown` spaces its spikes along the edge's own length on the helmet. A logo (`mask_stamp()`, `MASK_LOGO`: on the forehead or on both side panels; the team's logo or one of its pictures, optionally outlined in the helmet's `outline` colour) is laid on the model like a decal: its size in metres is fixed by its box at the usual spot and its plane fitted to the shell round its centre, so moving it keeps its shape where the picture is squeezed. The logo's size and place: `goalie_mask_size` (times the usual box), `goalie_mask_dx`, `goalie_mask_dy` (texels: across, the side logos mirrored so both move toward the back of the shell, and down); it is kept off the back plate. Saved as `goalie_mask`, `goalie_mask_logo` (`top` / `sides`), `goalie_mask_img`, `goalie_mask_outline`, and those three when off the usual. The helmet's texture (256x128): x 0..180 the shell unwrapped round the opening (the half disc x 52..130, y 60..100), the crown at the top, the chin at the bottom; x 182..256 the back plate. A pattern may name the `styles` that offer it (`classic`: the T-Style only) and its `looks`: ways to colour the whole set with a few colours, as real sets do (`pattern_looks()`: each look a list of groups `[label, default colour, regions]`, a region a layer name, meaning every piece's, or `item:layer`; a pattern without any gets one group per layer name). The Goalies tab's Colours select picks a look, whose groups are its colour rows (a row sets all its regions on the pads, the blocker and the catcher; choosing a look writes its defaults onto them), or Every region; saved as `goalie_look` (the look's number or `custom`); only the regions' colours reach the build. The pieces a pattern does not name (the helmet; the blocker and the catcher
of `plain`; `MODERN_ITEMS`) have the layers `base`, `primary`, `secondary` (`MODERN_LAYERS`, masks
`<style>/<item>_<layer>.png`), the helmet a `cage` too; the stick (`stick`, the shaft, and `stickblade`,
the paddle above and the blade below, whose colours it takes: `COLS_OF`) has `base` and `tape`, the
blade's pale tape (`BLADE_TAPE`; the stick's dark grey art is lifted to white so its colour shows at
full strength) (`ITEM_LAYERS`; `style_layers` lists a style/pattern's). In `uniforms.json`:
`goalie_style`, `goalie_pattern`, `goalie_wear` (the Scuffs slider, 0..1: the art blended toward its
clean twin, for the pieces without one their pale texels lifted to white) and `goalie_cols`, `{item:
{layer: colour}}`, a home team colour `body` / `c2` / `c3` / `c4`, `away` for the away jersey, or a hex;
a layer left out follows its default (`goalie_raw` reads the first format, `{pads, gloves, mask:
colour}`, as base colours). Those pieces' base layer, if not drawn, is every pale, unsaturated texel of
the art, less `BASE_KEEP` (the blocker's glove inside, its fingers); their stripe layers only ever come
drawn. The cage: its bars all
sample one point of the mask texture (`CAGE_TEXEL`, 218.3 x 70.5, on the backplate's cross), so the
`cage` layer is a small disc there (a dot of the cross takes the cage's colour). Painting is the
jersey's: colour x the art's broad shading plus its fine detail, so drawn texture shows through any
colour. The Goalies tab shows the goalie in the 3D view (`goalie_figure`), as a match draws him,
learned from a renderer capture of a match (`import_goalie_pose`, `data/goalie_pose.json`): the model is
goalie.pck's `Player33` (its vertex bytes are the draws'; `Player`, 2804 vertices, numbers its bones
otherwise and skins wrong with a match's palette), all his draws one bone palette (rows 96..179); the
pose is flip 2400's relaxed stance (head straight ahead). His mask (Equipg.pck `Ghe00_0`, the team's
`_gmask`, scaled 1.104) and stick (`stick`: `_gstick`, `_gstickblade`) are fixed-function draws whose
model matrices are undone with the body's camera, as the skater's helmet; the mask rides bone 30 (the
head: the same offset from it in every frame), the stick no single bone (taken from the pose's frame).
The goalie is turned to the camera by his catch glove (on his left) and blocker.

## The skater and his helmet (for the Studio's 3D preview)

Learned from a renderer capture of Choose Jerseys (`RECOMP_MESH_DUMP`, `scripts/modstudio/meshdump.py`),
by finding each draw's vertex bytes in the game files and projecting the files' models with the
captured matrices onto the captured frame (an exact overlay):

- **The skater** is `Player/player.pck`'s "player" `ksPX` chunk (the in-game detailed model;
  `Player/playerx.pck` holds lower levels of detail, "player15" / "player33"). 0x04 chunk size - 8,
  0x08 material count (13: pskateL phair ppants psocks pskateR cooperalls numbers pjersey NUMBER_01
  NUMBER_10 pgloveL pgloveR pface), 0x0C bone count (28), 0x10 batch count, 0x14 the vertex block's
  offset (from 0x18). Materials at 0x64 (0x40 bytes, the name first), then the bones. Each batch
  record: (u16 its vertex count, u8 id, u8 parts, u32 offset of its parts, 12 zero bytes); a part:
  (u16 index count, u8 material, u8 1 = triangle strip, u32 offset of u16 indices, counted from the
  batch's first vertex). Then each batch's vertices, 36 bytes: position (floats, metres, z up, in the
  model's skating stance), 4 bone bytes, 4 s16 weights (32767 = 1), 4 bytes, uv (0..1, or texel units
  /256); in player.pck each batch's vertices are followed by 12 more bytes per vertex (the chunk's size
  tells). The game draws each part as one call: the uniform parts (pjersey, ppants, psocks,
  cooperalls, pgloveL / R) with the uniform sheet, `numbers` with the name-and-number back.
- **Skinning**: the vertex program reads bone byte b as constant 96 + b (rows of a 3x4 matrix, three
  per bone, 28 bones in 96..179), blends by the weights, then 187..190 project and 58 / 59 are the
  viewport. The skater's model space and the bones match only for the model actually drawn.
- **The helmet** is `Player/Equipment/Equip.pck`'s `he00_0` (an `xoB` chunk, `logo3d.parse`; `he01_0`
  the other style): a shell in material heatlaa.tga, drawn with the team's `HE<art><h|a>A` (its uvs
  are that texture's layout: crests on the sides, vents, ear holes, chin strap), and a visor
  (visor.tga) for players who wear one. It is drawn fixed-function: constants 0..3 are its whole
  model-to-screen matrix (screen = rows 0, 1 / row 3, + constant 74); undoing the body's camera
  (187..190 and the viewport) gives its world matrix, a turn and a uniform scale of about 1.1.
- **The head** is drawn separately (its own model, `Heads/Heads.cmn`, see "Heads and faces", and transform); the
  preview leaves it out.

`jerseys.import_pose(capture, flip, player)` stores one captured player's 28 bone matrices and
helmet matrix in `scripts/modstudio/data/choose_jerseys.json`; `jerseys.figure()` rebuilds that
player from the game's own files with them (what `/api/uniform/model` serves).

