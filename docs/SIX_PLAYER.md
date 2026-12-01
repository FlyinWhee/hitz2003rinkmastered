# 6-player support: evaluation (2026-12-01)

Question: the PS2 version supports more than 4 players (multitap); can this Xbox recomp get 6
players (3 vs 3, all human) without starting a PS2 recomp?

**Verdict: feasible on the Xbox recomp, with a moderate, well-bounded amount of work.** The game
code shared with the PS2 is built for 8 pads; the 4-controller limit is a compile-time constant in
the controller layer plus the Xbox's own pad code, both of which a recomp can widen. A PS2 recomp
would be a whole new project (EE/VU/GS) for the same result.

## What is already there (shared with the PS2 build)

- **Front end is 8-wide.** `choosesides_1/2/4CTRL.fng` each have 8 controller slots
  (`PAD 1`..`PAD 8`, `USER NAME n`, `SIDE ARROWS n`, `READY n`, `DUPLICATE n`). The pause
  controller overlay (`sub_000C93E0`) loops over 8 `PAD n` objects in 8-wide arrays and only hides
  slots >= 4; the overlay layout switch (`sub_000C9660`, `sub_0011F500`) has cases for 2..8 pads.
- **The match is not capped at 4 humans.** On-ice players (`[0x441B24]`, count at `+0x10`) each
  have a human binding at `+0x345C` (its `+8` = controller index) and an indicator slot at
  `+0x35A4` taken from the controller's port; CPU players fill the remaining of 8 slots
  (`sub_001846C0`, `sub_00186CB0`). Any skater can be human-driven.
- The per-pad user records (`[0x4B4FFC]`, 0x68 bytes each) live in a dynamic array.

## Where the 4 is

| Layer | Where | What |
|---|---|---|
| Hardware pads (Xbox only) | `0x43FF30`, 4 slots x `0xB8` (to `0x440210`), count `0x44021C`, init flag `0x440220` | `sub_00040C80` opens ports 0-3 through XAPI (XPP section); other globals follow the array directly |
| Xbox controller class | vtable `0x2BA66C` (`sub_00040F40`..`sub_000415E0`, ctor `sub_00041A20`, rumble `sub_00040D90`) | port at `+0xE4`, hardware slot at `+0xF0` (-1 none), in-match assignment at `+0xD0` |
| Controller manager (shared) | `[0x491420]`, allocated 0x14 bytes in `sub_0008F210` | 4 controller pointers + a flag at `+0x10`; filled by `sub_00139C60` (`cmp esi, 4`) |
| Loops | ~40 functions referencing `[0x491420]` compare a counter with 4 (e.g. `sub_001802E0` "first active controller") | compile-time controller count |
| XAPI / XInput | XAPI numbers pads by the 4 front ports; Windows XInput is also limited to 4 | pads 5-6 cannot arrive through either |

## Plan, if we go ahead

1. **Host input for 6 pads**: read gameplay pads directly from the host (Windows.Gaming.Input or
   SDL3; XInput stops at 4). SDL3 also gives the controller type, which the controller-matched
   button prompts need.
2. **Replace the Xbox pad layer** (the vtable `0x2BA66C` methods and the init/poll functions
   around `0x40C80`-`0x41600`) with native code over a 6-slot array in fresh guest memory,
   fed by step 1. This sidesteps the USB/OHCI emulation for gameplay pads (and its boot-time
   flakiness).
3. **Controller manager with 6 pointers**: override `sub_00139C60` to allocate a bigger block
   (keep the flag at a known offset; no code was found reading `[mgr + 0x10]` directly).
4. **Raise the loop bounds 4 -> 6** in the ~40 functions, each checked by hand (some 4s are not
   controller counts). Done as XBE byte patches applied before recompiling, or entry hooks.
5. **Find other per-controller `[4]` arrays** in game structs (the choose-sides screen object has
   per-pad byte arrays at `+0x5C0`/`+0x5C4` that may be 4 wide) and move them. This is the main
   risk: a missed one corrupts memory only when pad 5 or 6 is used. Guard-page or watchpoint runs
   with 6 scripted pads (`RECOMP_PAD_LIVE`) would catch them.
6. FE check: the 4CTRL choose-sides screen already lays out 8 slots; verify slots 5-6 show and
   accept input, and the in-match indicator arrows for players 5-6.

Rough size: steps 1-3 a session or two; steps 4-5 the bulk (careful reading of ~40-60 functions);
step 6 testing with real pads. Each step can land behind a setting (`[input] players=4|6`) so
4-player stays the default until it is solid.

## Progress

- **A. Native controllers: done** (`hitz_pads.c`, XAPI wrappers; 8 slots; hot-plug confirmed with a
  real pad). Host pads come from XInput for now (4 max); **SDL3** is the chosen library for 5-8
  (Steam / Proton / Steam Input compatibility is the priority).
- **B1. Hardware slots: done.** `scripts/xbe_patches.py` (set `pads8`, applied to the copy of the
  XBE that only the recompile stage reads) moves the 4 slots at `0x43FF30` to 8 at `0x600000`
  (free guest memory, checked at start-up) and widens the pad layer's bounds and open loop. The
  game opens ports 0-7; a scripted pad 5 is opened; 4-player play is unchanged (scripted run into
  a match).
- **B2-B4. Controllers: in progress.** These patches change shared game code, and a compiled loop
  bound is 8 for everyone, so they go in a separate, opt-in patch set until 6/8 players work end
  to end; the default build keeps 4 controllers.

### B2-B4 site survey (functions using the controller manager `[0x491420]`, compares with 4)

Controller loops / guards to widen (index walks `[mgr + i*4]` or "slot < 4 has a controller"):
`0C6C40`, `0C6CC0` (x2), `0C7620`, `0C9660`, `0CD690`, `0D90F0` @`0D9154`, `0DBB70`, `0E04A0`,
`11D650`, `11F500`, `131690`, the `1802E0` family (`1802E0`, `1805D0`, `180660`, `1806E0`,
`180760`, `1807E0`, `180860`, `1808E0`, `180990`, `180A40`, `1812B0`, `1814B0`, `181C20`,
`181DD0`: "first active controller"), FE guards `0C93E0` @`0C942F`, `0DBBE0` @`0DBC34`,
`11EE70` @`11EF1E`; the factory `139C60` (and its 0x14-byte allocation in `08F210`; nothing reads
the manager's flag at `+0x10`, so it can move to `+0x20`).

Fixed 4-wide per-controller data (must be moved or proven unused for 4-7 before widening):
- `sub_000C7A20` @`0C7A81`: copies 4 bytes `0x44D88C` -> game setup `[0x4B4F7C] + 0x18`.
- pause handler pad-mask scans over 4 bits @`0C80DC`, `0C8481` (PADMASK).
- `0D90F0`: 4-entry arrays at `+0x14` and `+0x148` (stride by `[+0x11C]`).
- `182481` / `18250E` (in `1821A0`) and `184DD0` loops: still to classify.

Not controller counts (leave): `[0x440FF0]` compares (game mode: `059CCB`, `06B980`, `1808E0`..),
`070D38` (state switch), `07CFB6` / `07D2ED` / `07D2FD` (4 players per team, array at `+0x18`),
`059A8C`, `080393`, `0C8178` / `0C852D` (`[0x4911D4] + 0x18` state).

### Findings, round 2 (2026-12-01)

Already 8 wide (shared PS2 code/data, nothing to do):
- session struct `setup + 0x6C` (= `[0x4B4F80]`, 0xF8 bytes, getter `sub_0018DDB0`): per-controller
  team at `+0x14`, 8 dwords (3 = none); the attract demo writes all 8.
- per-port player colours `0x2F65A0` (8 ARGB values), used by `12B770` / `12D0A0`.
- player flags `+0x180`: bit `1 << port` for the controlling pad, cleared with `0xFFF77F00`
  (bits 0-7).
- FE packages: 8 PAD slots (choose sides, choose teams, pause overlay).

The match side:
- team object: human bindings at `team + 0x18`, **4 per team**, count at `+0x5C`; a binding is
  0x30 bytes (ctor `526B0(controller)`, `+8` controller index, `+0xC` player, `+0x10` slot).
- `07D100` (team update): drops bindings whose controller's team (`ctrl + 0xD0`) is not this
  team (`team + 0x6C`), then for controllers 0-3 (`07D2ED`, widen to 8) adds a binding for each on
  this team. Needs a "team full" guard once more than 4 pads can pick one side.
- `07CFB0(slot, binding)`: gives player `slot` (< 4: 3 skaters + goalie) the binding; vtable slot
  `0x20` of every player class (`sub_0005FD70`) stores it at `+0x345C`.
- controller base class vtable `0x2CD1CC` (ctor `1398C0`); `ctrl + 0xD0` team, `+0xD4..+0xE0`
  reset by `0CD290`. Who sets `+0xD0` from the sides: not found yet (next).

Still 4 wide (must move or be rewritten for 8):
- `0x44D888[4]`, `0x44D88C[4]` (choose-sides state and side; `0x44D890`/`0x44D891` are flags
  right after) - absolute, relocatable by operand patches.
- setup `[0x4B4F7C] + 0x18` side bytes `[4]` (followed by live data at `+0x1C`); ctor
  `192230` sets `0x03030303`; users `C6C40 C6CA0 C6CC0 C7620 C7840 C7A20 11D910 11DAE0 CDB30
  158620` - register-relative, needs generated-C patches (redirect to a fixed address).
- choose-teams screen (alloc 0xB58 at `136D6A`, ctor `DE690`, code `0xDB8F0-0xDF100`): per-pad
  bytes `+0x5BC`, `+0x5C0`, `+0x5C4`, 24-byte records `+0x5C8..+0x627`, plus 4 x 0x12C groups
  and 0xC-stride entries; ~25 loops to 4; `DC220`/`DC380` unrolled for 4 pads. The biggest job.

**Probe (2026-12-01): the game caps a team at 3 humans.** Four scripted pads on choose teams:
pads 1-3 moved to the away team, pad 4's "up" was refused and "down" put it on the home team. So
the 4-per-team binding array is just sized for the Xbox's 4 controllers; goalies are never
human-assigned from this screen. **6 players (3v3) is the target**; the 8-slot pad layer stays as
harmless headroom. Layout: each team panel shows 3 pad icons, and the middle row has room for 8
(4 icons sit right-aligned with the left half empty), so 6 pads fit on screen as is.

Option under consideration: leave the choose-teams screen at 4 and let pads 5-8 join through a
small recomp overlay that writes their team into the (already 8-wide) session struct, if the
match side builds bindings from it.

### Round 3: the players8 patch set (2026-12-01)

Build it with `HITZ_PLAYERS8=1 .venv\Scripts\python scripts\prepare.py --from-stage recompile`, then
build as usual; without the variable the default 4-controller game is generated. Patches:
`scripts/xbe_patches.py` (set `players8`, ~155 operand changes) and `scripts/gen_patches.py`
(rewritten `DC220`/`DC380`, extended inits in `DE690`/`18F010`, icon reuse in `CE350`).

Working (scripted pads): 8 controller objects; pads 5-6 are connected, get their own slots on
choose teams (left of pad 1, from the menu file's PAD 5/6 positions), with up/down arrows; names
USER1-4 shown. Lessons: some loops walk the controller list by byte offset (`cmp x, 0x10`); one
address is hidden in arithmetic (`DBF70`: `(i + 0xAE) << 4`); code walking state[] reaches the
other per-pad arrays at fixed distances (`[state - 8]`, `[state - 4]`); the Xbox build squeezed a
4-wide array into the upper half of an 8-wide one (`+0x5BC`/`+0x5C0`).

Round 4 (same day): user slots 5-8 initialised (USER5/USER6 named). Correction: the session
struct is **not** 8 wide - the reset `18EC80` (unrolled for 4 pads) shows per-pad arrays at
`+0x14` team, `+0x24` ?, `+0x34` user (0xFF), `+0x44` ?, `+0x64` bits, `+0x68` float (100.0),
`+0x78` bytes, then team slots `+0x80..`. They are reached with 8-bit offsets (no room to grow
in place), ~70 sites. Pads 5-6 still cannot steer: FEng's input took 4 pads (`134070`, now 8 as
an experiment), and the game's input module (`0x131xxx`) keeps every per-pad table 4 wide:
records 4 x 0x38 at `0x490DB8`, `0x490F78`, `0x491058`; bits `0x491138` (unrolled 1,2,4,8 in
`1315C0`/`131610`); sticks `0x491148`, `0x491158`; button words `0x491168`, `0x491178`,
`0x491188`, `0x491198` (cleared unrolled in `1313D0`), read by FEng through `134530`.

Round 5: the input module moved 8 wide to `0x600800-0x600FE0` (`INPUT_MOVES` in
xbe_patches.py; unrolled setup in gen_patches.py). **Pads 5-6 now steer: 3v3 on choose teams
(scripted), and a match starts and runs.** Pads 5-6 do not ready up and are not humans on choose
players / in the match yet. Also fixed: `1399F0` reads the controller manager's flag (`+0x10` ->
`+0x20`; round 3 wrongly said nothing did).

Round 6 findings (dumps with 6 scripted pads; research hook stores the choose-players screen at
`0x601000`):
- session teams **are** 8 wide (`+0x14..+0x33`): pads 5-6's teams land at `+0x24`/`+0x28`, and
  `CD590` (pads on a team, bits 1..0x80) walks 8. The reset only initialises 4.
- 4 wide in the session: `+0x34` (user, 0xFF), `+0x44` (0), `+0x54` (-1: the pad's position),
  `+0x68` (float 100.0), `+0x78` (bytes); `+0x64` is an 8-bit pad mask (0x3F with 6 pads).
  `+0x80..+0xBF`: per team, 4 position slots -> pad (9 = CPU), fine.
- choose players: its arrays (`+0x148`, `+0x168`, `+0x178`, `+0x188`) are per **position**
  (C/W/D/G), not per pad - no change needed. `D9E20` places each pad on the team into a position:
  it walks pads with an offset register `0x54..0x64` (4 pads) and touches `+0x34/+0x44/+0x54`
  (`[edx + ebp - 0x20/-0x10/0]`). That is where pads 5-6 drop out.

Round 7: session pads 5-8 split into an extension block (`0x601100`, gen_patches.py
`SESSION_SITES`: pads 1-4 keep their place, every indexed access chooses by pad); 16 walks over the
session teams `0x14..0x24` widened to `0x34` (this made pads 5-6 READY on choose teams); `D9E20`
places 8 pads; the controller manager's team assignment `sub_00139AB0` (unrolled for 4) rewritten
as an 8-controller loop. **Result (scripted): 3v3 READY on choose teams, pads 5-6 placed in
positions on choose players, and in the match six turbo meters (blue, red, green / orange,
magenta, yellow) and indicator markers for pads 5-6.** Pads 5-6's sticks do not move their
players yet; their on-ice ring and choose-players bar have no art (Xbox package carries 1-4 only).
Tools: `RECOMP_WATCH=<va>` found the team writer; `RECOMP_HEXDUMP` takes chains like
`0x491420*+0x10*+0xD0:8`.

Round 8 (RECOMP_P8_TRACE logs each human-to-position assignment and the team's bindings): in the
match, team 1 had 6 bindings (controllers 0,1,2,4,5,6) and team 0 had controllers 3 and 7. **The
session's team array is 4 wide after all**: `+0x24..+0x30` are game settings written by many
screens (`[session + 0x24]`, `+0x28`, `+0x2C`), and pads 5-8's teams were landing on them (and
the settings, rewritten later, came back as teams). The round-6 "8 wide" reading and the 16 walk
bounds (`0x24` -> `0x34`) built on it were wrong as they stand.

Round 9: pads 5-8's teams moved to the extension (`0x601140`). In 44 team functions every memory
access goes through `hitz_team()` (gen_patches.py `TEAM_FUNCS`: an address in session
`+0x24..+0x33` is a team entry of pads 5-8 there), plus `FDEC0` by hand and the hand-written
functions. **Result (scripted 3v3): teams 3 + 3 with the right controllers, and pads 5 and 6
move their players in the match.** Remaining: rings for pads 5-8 (`indicatoron5..8.tga` /
`indicatoroff5..8.tga`, generated, plus the name table), the choose-players bars, other modes.

Round 10: on-ice rings for pads 5-8. `scripts/make_rings.py` draws them (our art: a ring in the
pad's colour, the number in Orbitron Bold, SIL OFL) into `native/src/hitz_rings_data.h`; the exe
appends them to `patches\Textures.xbt` as 8888 chunks (`hitz_rings_ensure`, `hitz_fe_patch.c`,
stamp `rings.stamp`). gen_patches.py `RING_LOAD` (replaces `sub_000B70D0`) builds a 17-entry ring
table at `0x601200` (names at `0x601440`) and `RING_GET` (replaces `sub_000B7060`) maps pad bits
1..0x80 to it. The rings are drawn as texture x white x 2 (combiner output shifted left by one;
the originals are stored at full saturation and clip), so the generated pad colour is stored at
half intensity. **Result (scripted 3v3): rings 5 and 6 in orange and purple; the user's 3v3 test
with a real pad on pad 1 looked right (2026-12-01).**

Round 11: host controllers through SDL3 (`overrides/sdl3_pads.c`, ENHANCEMENTS.md "Native
controllers"): up to 8 real pads of any kind, Steam Input included, instead of XInput's 4.
Scripted 3v3 runs on it; real pads 5-6 still to be tested by the user.

Round 12: choose-teams icons and choose-players frames for pads 5-8. The frames are one grey/white
image tinted by FE script events sent per controller from a 4-entry table at `0x2F35E0` ("SET BLUE"
.."SET YELLOW"); past it, pads 5-6 sent junk and their frames stayed hidden. The packages already
answer SET ORANGE / PURPLE / CYAN / MAGENTA (PS2 shared code), so `hitz_pads.c` writes an 8-entry
table at `0x601600` (strings after it, to `0x6016A0`) and xbe_patches.py points the four readers
(`D832E`, `D8D08`, `D8F7F`, `11C950`) at it. The icons: FE/images.cmn holds `controller_5..8.tga` as
8x8 placeholders; `scripts/make_pad_icons.py` recolours icon 1's outline (orange, purple, cyan,
magenta) into `native/src/hitz_pad_icons_data.h` and the exe appends them to `patches\FE\images.cmn`
(`hitz_pad_icons_ensure`; the file is an `RLTE` index of (hash, offset, size, 0) entries, then the
chunks). The CE350 "reuse 1-4" patch is gone. **Result (scripted 3v3): USER5/USER6 orange and
purple controllers; pad 5's and 6's frames orange and purple.**

Round 13: modes and screens. Season goes through the same choose teams / choose players and plays
3v3 (scripted). Choose teams drew pads 5-6 on the away row (pad 5 hidden under 6) at the start:
the per-pad update `DDEB0` (and `DD210`, `DEFCE`) read pads 5-8's teams from the session settings at
`+0x24`; now in `TEAM_FUNCS`. The middle row's records (`+0x1610`, from PAD 1..8's package positions:
1-4 right, 5-8 leftwards) are picked right-aligned in pad order (`DBB70`), so 4 pads look as before
and 6 read USER1..USER6. Pause > Controllers (`E04A0`..`E1200`, a 24-entry user list) stopped at
4 pads: `E04E7`, `E1022` (4 -> 8) and `E0C91` (control configs 0x110 -> 0x220); it now cycles
CTR1..CTR6. Research: the choose-teams constructor stores the screen at `0x601004`
(`RECOMP_HEXDUMP=0x601004*+0xB58:24`: connected, flag, state).

Round 14: pause > User Control (`user_control.fng`, object 0x1D8 -> 0x1E8, code `11EE70`..`120400`).
connected[]/state[] move 8 wide (xbe_patches.py `UC_MOVES`; +0x1A4..+0x1D4 are four 3-slot lists, not
per pad); five 4-counters; team walks redirected; `11F750` and the team-full checks in `11FA20` count
8 pads; `11F7F0`'s +0x44 walk split. Found on the way: the new arrays lie past the old object (heap
garbage: the constructor zeroes them); `11EE70` (8 wide in the original) read pads 5-8's state from
the teams; `FE/asynch.cmn` also holds the `controller_5..8` placeholders (packages load icons from
it); and every FE screen's base class keeps 4 per-pad event masks at +0xF4: `CD1A0` wrote pads 5-8's
past them (here onto the session pointer at +0x108). Their events were never consumed (`CD330` walks
4), so pads 5-8 skip the write. Two index+1 tricks were mis-patched where arrays touch (`DD225` choose
teams, `11FA3A` user control): patched by hand. **Result (scripted): User Control shows pads 5-6 with
icons on their team, moves and accepts keep the session intact.** Research: the constructor stores
the screen at `0x601008`; `RECOMP_WATCH=[0x601008]+0x108` resolves the chain at run time.

Round 15: other modes. Franchise (one user team, 3 humans) and tourney reuse choose teams / choose
players / User Control: 3v3 tourney plays (scripted); franchise checked by the user. Mini games take
2-4 players (as on the PS2) and stay at 4: their choose-sides screens (`choosesides_1/2/4CTRL.fng`,
base class `0C9xxx`, constructors `CAD80` `CB830` `CC830`) showed pads 5-6 because round 3 widened
`C942F` / `C96BA` (thought to be a pause overlay). They stay at 8 (`C93E0` then writes all 8
"connected" bytes at +0x12C, which other widened code reads; at 4 those bytes held garbage and the
screen never finished) and `C93E0` reports pads 5-8 absent (gen_patches.py), so only USER1-4 show.
Starting a mini game from this screen is unreliable with scripted pads (also with 4 pads, also on
the previous build); the user started one with a real pad (Start on pad 1).

Round 16: the default. The players8 sets apply unless `HITZ_PLAYERS8=0`; `[input] players` (default
6, `RECOMP_PLAYERS`) caps the controllers reported connected (4 = the original game). Match stats
(`1909D0`): 25 `cmp <pad>, 4 / jae` guards on the pad's user slot widened, and its team-to-users walk
(`190F13`, team read from the extension), so pads 5-6 get stats. `191186` loops a team's players by
count: fine. (Mini-game start: it starts as soon as the last side readies; the earlier scripted
stalls came from pressing both pads within a second.)

Done (kept for reference), was:
1. teams for pads 5-8 in the extension (`0x601140`): 53 indexed accesses in 32 functions (scan:
   session pointer tracking, `[base + idx*4 + 0x14]`), the 16 offset walks (keep the `0x34` bounds,
   rewrite each `[base + reg]` access to use the extension for `reg >= 0x24`), the pointer walks
   (`DBB20`, `182F70`, `1897E0`, `1901B0`), `CD590`'s team mask, `sub_00139AB0` (read the
   extension), the reset and the choose-teams constructor (`DE8B2`: back to 4, init the extension).
   Also the team object's binding array is 4 wide (`team + 0x18`): with teams right, at most 3.
2. art for pads 5-8 (rings, bars, icons) with the de-Xbox work.
3. `1909D0`, `191186` (setup loops over teams 0x14..0x24 with other offsets: check), choose-sides
   init `CA200` (other modes), the pause controller overlay.
2. the session struct's per-pad arrays (table above): generated-C rewrites of each access to a
   8-wide copy, plus the reset.
3. the FEng app object's per-pad bytes/dwords (`+0x38`, `+0x68`, `+0x78`, init loop `13408F`).
3. icons for pads 5-8: the Xbox packages carry `controller_1..4.tga` only (now reused); new icons
   come with the de-Xbox work (player colours for 5-8: orange, purple, teal, magenta, `0x2F65A0`).
4. drive 6 scripted pads into a 3v3 match; then the in-match per-controller data.
5. SDL3 host input for real pads 5-6.

## Tools used (scratchpad, recreate as needed)

XBE section map and string-to-address lookup, a capstone disassembler over function ranges taken
from the generated `sub_XXXXXXXX` names, a cross-reference scan over the generated C for address
constants, and a scan of calls from `.text` into the XPP (XAPI input) section, which locates the
game's pad layer.
