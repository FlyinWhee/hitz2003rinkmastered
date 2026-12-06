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
replaced (the Studio asks first).

`mod.ini [mod]` (UTF-8, free text; `[teams]` is the Studio's, see "More NHL teams"):

| key | |
|---|---|
| `id` | the folder's name |
| `title` | the name on REIGNITED OPTIONS > MODS... and in the Studio (capitals, 26 characters in game) |
| `subtitle` | the title screen's line under the logo: capitals, `' '`..`'Z'`, shrunk to fit 520 units |
| `subtitle_image` | a PNG in the mod (`title/subtitle.png`) in the line's place, 34 units high, at most 420 wide; the Studio also writes it as `textures/title/<key>_subtitle.png` for `title_puck_ps2.tga` (keys `B6FA7ED2CD786FBF`, `ED76EDEEEAB80935`) |
| `author`, `version`, `description` | shown in the Studio |

## The databases (`FE/*.db`)

- **players.db**: 140-byte records; the game's count is the file size / 140 (loader `0x196FC0`), and
  it keeps 372 blank records after them for players created in game. So records can be appended (the
  NHL import does). Fields: `hitzdata.py` (id, names, initial, number, position 0 G 1 C 2 W 3 D,
  height cm / in, weight kg / lb, shoots, ratings). Ids: the game's run 4..3876; imports start at 4000.
- **teams.db**: 216-byte records in slot order (0-29 the NHL, then international, all-stars,
  fictional, legends, mini games, bonus). Text fields to offset 192; then 196 founding year - 1900,
  197.. Stanley Cups and other counts, 200-203 small values (style / division / conference?).
- **rosters.db**: 40 u16 player ids per team slot, 0xFFFF = empty. Only ids with a player record
  count: every NHL team really has 11 (2 goalies, 9 skaters: 2-4 D, at least 1 C); the other ids
  listed (322 on the NHL teams) are players cut from players.db. Ratings by position in those
  lineups: r78 is defence (Lidstrom 96, Pronger 98, Mario 37); r63 looks like power (Chara 95),
  0 for some stars (unset).
- **The overall** (byte 59) is not in the file: `0x1958E0` computes it at load as a weighted mean,
  skaters speed 4, passing 2, shooting 2, checking 2, toughness 1; goalies 3, 3, 3, 3, 1 (weights at
  `0x300358` / `0x30036C`). Defence (r78) and r63 do not count. The game shows ratings as about
  30 + 0.7 x raw; the original NHL teams average 76.6 shown (spread 3.1, COL 82 .. TB 70).

## The name key (portraits, heads, faces)

`0x195860`: over `first + last`, A-Z lowercased, space ' - . become `_`, then
`h = h * 33 + c` from `0xFFFFFFFF` over **signed** chars (`hitzdata.name_key`). It keys:
- `FE/portrait.cmn` (64x128 A1R5G5B5 portraits, 1-bit alpha, uncompressed `XImg` chunks);
- `Heads/Heads.cmn`, `Heads/HeadsNew.cmn` (head models) and `Heads/FacesComp.cmn` (face textures).

So a player with a new name gets a portrait by adding an entry under his key, and could borrow
another player's head and face by adding index entries that point at that player's data.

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
`mod.ini`, written by the Studio on save (`nhl.write_mod_ini`):

    [teams]
    nhl=50,54
    order=0,2,3,...      (by city: ... Seattle 54, St. Louis 25, ... Vegas 50, Washington 29, Winnipeg 1)

and the game lays the NHL teams out together in that order (`hitz_teams.c`). Exhibition only so
far: seasons, playoffs and franchise still use their 30 slots; the stadium list names the arena by
the game's built-in city text ("MONTE CARLO"); the jerseys stay the fictional team's.

## Team logos (what `logos.py` replaces)

Each NHL slot's logo appears as these textures (names per slot in `logos.SLOT_ART`):

| Look | Texture | Size | Where |
|---|---|---|---|
| 3D logo face | `<city>.tga` (`anaheim`, `colorodo`, `new jersey`, `la`, ...) | 128x128 DXT3 | `Fe/3DLogos.cmn` and `Fe/asynch.cmn` (same bytes) |
| menu tile | `<abbr>.tga` | 64x64 DXT3 | `Fe/asynch.cmn`, `Fe/images.cmn`; the logo zoomed in a rounded chrome tile, the same tile alpha for every team |
| records art | `<abbr>_rec_logo.tga` | 128x64 | the logo zoomed, cut off at the bottom |
| schedule | `<abbr>_cal.tga` | 64x32 | the same, smaller |
| ice spot | `logo_spot.tga` in `Stadium/<abbr>.xtp` | 128x128 DXT1 | flat, 1-bit alpha |
| centre ice | `ice_center1..4.tga` in `Stadium/<abbr>.xtp` | 4 x 128x128 | quarters of one 256x256 circle (top left, top right, bottom left, bottom right); the red line's dashes repeat every 22 px, mirrored about the middle |

| division pennant | `b_<abbr><div>.tga` (`at ce ne nw pa se`) | 128x128 DXT3 | `Fe/asynch.cmn`; the season awards screen (`B_%s%s`, with the trophies). Each team's is hand-made (shapes, wordmarks); `logos.py` redraws them plain (its own cloth, the logo, the division in the team's colour) only for teams whose look changed since 2002 (`PENNANT_NEW`, per-team switch in `studio/logos/pennants.json`) |

Not replaced: the throwback-jersey cards (`jersey_<city>_<year>`, 256x128: rewards in the
unlockables table, "1945 MONTREAL JERSEY"), and the crowd's clothing (`Stadium/FanTex/<abbr>_a|h`:
fans in the team's home / away jersey, for the jersey generator).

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

`Sound/BaSpeech.*` (announcers, ~350 MB) and `PlSpeech.*` are "SPEECHMAN" banks (sentence tables,
part ids, lookup tables): names are called by id, not by text. Not decoded yet.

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
placed in the sheet's own pixels, as the originals were painted: no remapping) is painted over it,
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
stripes, Sleeve stripes (with the slant), Shoulders, Stripe preset; then Side panels,
Stripes down the arm, Arm insets and Cloth. A section that is a feature (side panels, stripes down the arm, arm insets, the pants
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

Shoulders (`yoke`, `yoke_paint()`): the band over the shoulders (sheet rows 228..) down the front to
`yoke_front`, the back panel's top `yoke_back` rows, and (`yoke_arm` > 0) down each sleeve from the shoulder
over the back, top and front of the arm (rows 188..310, `YOKE_ARM_Y1`; the underarm, beyond ~310, left;
measured in the Studio's 3D view with a row map); 0 keeps the old small cap. `yoke_round` rounds the cap's
corners toward the cuff (the Oilers'); `yoke_curve` dips the front's lower edge toward the sides.
`yoke_line` / `yoke_line_w`: a line along its lower edge, front and back, and around each sleeve cap.

Slanted sleeve bands (`sleeve_tilt`, `sleeve_hi`, `sleeve_band()`; the Predators'): a sleeve's rows go once
around the arm (back ~208, outside ~250, front ~283, underarm ~308), so a cut tilted around the arm is a
wave across the rows: every band edge moves `sleeve_tilt * cos(2 pi (row - sleeve_hi) / 158)` px up the arm,
highest at `sleeve_hi`; edges at the cuff or the shoulder stay put (a block still reaches the cuff). The
rows run evenly around the arm (measured on the skater), so this is a flat cut through it. `sleeve_slant`
`'straight'`: straight lines instead of the wave, peaking at `sleeve_hi` and falling evenly both ways around
the arm to the opposite side (a V on the sheet).

Arm insets (`inset_*`, `arm_insets()`; the Flyers' cut, measured on their 2003 sheet): the upper arm from
the shoulder (sleeve x 128) to the elbow (`inset_elbow` from the cuff, 2003: ~60) in `inset_col` (default
the jersey), all but the outside band (`inset_top`..`inset_bot`, 2003: 236..290; the back of the arm above,
the underarm below; `inset_top` 188 leaves the underarm alone), the corner at the band and elbow rounded
(`inset_r`, ~22), an optional outline (`inset_line`, `inset_line_w`, 2003: black ~5). Painted over the
sleeve bands, so it cuts into a block sleeve.

Stripes: a template's hem stripes and sleeve bands are its own lists (`hem_stripes`, `sleeve_stripes`:
width px or `rest`, colour role or hex, or `none`: a gap that keeps its width and shows what is under
it, such as an arm band), edited like the socks'; empty, they are its style's, and a
style (`STYLES`) is only a preset of the two lists, picked from a searchable grid. Side panels
(`side_*`, `side_panels()`), measured on the skater: the front column's edges (x 128 / 384) are the
side seams and the armpit is near y 330 on them; the back texture runs 1:1 across (its row 512 - y),
so a panel wraps past the seam onto its edges (`side_back`), down to the bottom edge, the hem stripes drawn over it (a leading `rest` hem stripe is a band from the bottom edge up to `hem_y`, so a thin stripe over a thick one ends the panels there); a sleeve's underarm is rows ~288..336
(`SIDE_ARM_Y` 308), the outside of the arm ~248, its shoulder end x 128 / 384, and the front of the
arm (facing forward with the arm down) rows ~270..285. Arm stripes (`arm_*`, `arm_stripes()`): a line
along row `arm_y` from cuff to shoulder, stripes stacked beside it (`arm_stripes`, [width, colour] from the
line out, the first under the line; none set: the older single `arm_stripe`, `arm_stripe_w`; `arm_list()`;
the Studio calls the section Stripes down the arm), and the line carried on across the chest to meet the
other side's at the neck's tip (256, `arm_vy`; `arm_chest_all`: the stripes beside it too). The Capitals' 2023 drafts use both. `arm_side` `out` puts the stripe on
the line's other side, over the outside of the arm (measured: back of the arm rows ~192..225, outside
~240..260, front ~280..290, underarm ~300..330; the pose is not quite symmetric), and line width 0
leaves it alone: a band down the arm (Winnipeg's away, rows 188..282). The shoulder colour (`yoke`)
reaches down to `yoke_front` on the front (from row 228) and `yoke_back` px down the back.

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

In a match the game builds each player's back on the CPU: the team's `_hBAK` with his name (from
`_hAZ`) and number (from `_h09`) copied in, into a new 16-bit texture per player. The three are read
from memory, never drawn, so the renderer's mod textures cannot reach them (every back stayed the
game's own, also the swapped ones of `keep` teams). The exe writes them into the bundle instead
(`native/src/hitz_jersey_patch.c`, at start-up into the patches layer): every 1555 / 8888 texture
whose level-0 XXH3 has a picture in the mod's `textures/uniforms/` gets it, stored unpacked. The
digits' and letters' entries hold a glyph table before their `gmIX` chunk (256 / 1088 bytes), and
some entries' LZSS streams end short of the stated size (past the texture).

The glyph table (`FONT` chunk; `jerseys.font_table`): u16 first character, count, height, 0, then per
glyph four floats u0 v0 u1 v1 and u16 width, advance. Digits: '0'..'9', all 99 px high, 47..68 wide,
in a different order on every team's texture; letters: from `'` (39), 52 entries of which `'`, `-`
and A-Z are drawn, 28 px high. Since the game reads the boxes from the team's own table, a template's
`font` (another team's `<art>`) is redrawn glyph by glyph into the team's own boxes (`font_refit`: the
box's height and width, so a borrowed font can come out narrower or wider), then recoloured as usual.

Goalies: each team has two gear sets in the same bundle, `<art>_g<item>.tga` and `<art>_g2<item>.tga`
(item: `mask` 256x128, `pads` 256x256, `blocker`, `glove`, `stickblade` 128x128, `stick` 32x256;
DXT1, drawn, so ordinary mod textures replace them). Their entries are not found by hashing these
names: `gear_index()` scans the chunk names (35 s; the keys are cached in `goalie_keys.json`). The
goalie's jersey is the team's own sheet (same bytes, a second entry), so a template covers it. Each
team picks a kit (`goalie` in `uniforms.json`): `original`, or one of `GOALIE_KITS`, the game's own
plain sets (black, white with a wood stick, white with black trim) and `white`, stitched from the
blank pieces of several teams (`GEAR_WHITE`; Carolina's blocker lettering filled in). Default: `white`
for the teams in `logos.PENNANT_NEW`, else `original`. Some sets share a texture with a classic or
alternate set; those change with it.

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
- **The head** is drawn separately (its own model, `Heads/HeadsNew.cmn`, and transform); the
  preview leaves it out.

`jerseys.import_pose(capture, flip, player)` stores one captured player's 28 bone matrices and
helmet matrix in `scripts/modstudio/data/choose_jerseys.json`; `jerseys.figure()` rebuilds that
player from the game's own files with them (what `/api/uniform/model` serves).

