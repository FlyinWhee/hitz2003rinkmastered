# Game data formats for modding (teams, players, art)

What the Mod Studio (`scripts/modstudio/`) relies on, and what the planned tools (32 teams, 3D logos,
jerseys, faces, name calls, arenas) start from. Addresses are guest VAs in `default.xbe`.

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

`jerseys.py` builds an all-white uniform (the shading every team's sheet shares) from the user's game
files, cached. A template (`DEFAULTS`: a stripe style from `STYLES` with colour roles body / c2 / c3 /
c4, collar, shoulders, pants, gloves, socks, number colours; hem, sleeve and sock bands and the crest
placed in the sheet's own pixels, as the originals were painted: no remapping) is painted over it,
the crest printed in (the NHL's dark-background logo on dark jerseys), the digits and letters
recoloured. Per mod, `studio/uniforms.json` keeps each team's mode (`template`, or `keep`: the game's
uniforms with home and away swapped, as today's NHL wears the dark one at home) and its two
templates; the Studio's Uniforms tab edits them live against the game's own sheet.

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

