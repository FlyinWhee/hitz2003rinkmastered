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

Adding NHL teams beyond 30 (Vegas, Seattle) means teaching the game two more NHL slots: open.

## Speech

`Sound/BaSpeech.*` (announcers, ~350 MB) and `PlSpeech.*` are "SPEECHMAN" banks (sentence tables,
part ids, lookup tables): names are called by id, not by text. Not decoded yet.
