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

## Tools used (scratchpad, recreate as needed)

XBE section map and string-to-address lookup, a capstone disassembler over function ranges taken
from the generated `sub_XXXXXXXX` names, a cross-reference scan over the generated C for address
constants, and a scan of calls from `.text` into the XPP (XAPI input) section, which locates the
game's pad layer.
