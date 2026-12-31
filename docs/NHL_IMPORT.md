# The NHL import: rosters and ratings

The Mod Studio's NHL Rosters page gives each NHL team its current 11-player lineup (2 goalies and
9 skaters, like the game's own lineups), with today's names, numbers, positions, sizes, handedness and
NHL.com portraits. This page explains where the **ratings** come from, and the dials a modder has.

Code: `scripts/modstudio/rosters.py` (who dresses, the page's data), `ratings.py` (the model, the settings, the scale), `nhl.py` (`import_current`:
rosters, portraits, the staged league), `static/rosters.js` (the page), `nhl_report.py` (the same import as Markdown tables, for tuning).

## The idea in one paragraph

EA SPORTS NHL already rates real players carefully, but it only publishes its top ~360 (overall 84 and up,
34 goalies), so a third of our lineups (depth players, most backup goalies) have no EA ratings. The import
therefore never uses EA ratings directly. Instead it **learns** how the NHL's own numbers (stats and NHL
EDGE tracking) predict each EA attribute, using EA's published players as worked examples. Any player's
EA-style ratings can then be estimated from his stats alone. Those estimates are turned into Hitz ratings
by **rank**: the best shooter at a position gets what the original game's best shooters have, and so on.
That keeps NHL Hitz's own balance whatever the season.

## Step by step

1. **Lineups** (`rosters.pick_lineup`). Each team's whole roster from the NHL; 2 goalies and 9 skaters dress (2-3
   defencemen, at least one centre), by points per game and ice time over this season and last
   (`nhl.lineup_value`), then two rules for the physical game ("Lineups" below).
2. **Inputs** (`ratings.skater_features`, `goalie_features`), per player:
   - skaters, this season and last: goals, assists and points per 60 minutes, power-play points, shots and
     shot attempts per 60, shooting %, ice time, +/-, hits, blocks, takeaways and giveaways per 60,
     penalty minutes, minors, majors (fights) and penalties drawn per game, faceoff %, shot-attempt share,
     offensive-zone starts, height, weight, age, draft position, games played;
   - NHL EDGE for skaters (the season with the most tracked games): top speed (mph), bursts over 20 mph and
     distance skated per game, hardest shot (mph), offensive and defensive zone time;
   - goalies, over three seasons (save % needs more shots to settle): save %, even-strength save %, GAA,
     starts, wins, quality starts, shots against, shutouts; NHL EDGE: goals saved above the league average
     **for where the shots came from** (high-danger, mid, long range), per 100 shots and per season, and
     high-danger save %. Location-adjusted numbers depend less on the team in front of the goalie.
3. **The model** (`data/rating_model.json`, made by `ratings.learn`): one ridge regression per EA attribute
   and group (forwards, defencemen, goalies), trained on EA's published players matched to the NHL by name
   (294 of them for NHL 27). The strength of each regression is chosen by 5-fold cross-validation, and the
   cross-validated quality of every attribute is saved with it (`cv`).
4. **Hitz ratings from EA attributes** (`ratings.scores`): each Hitz rating is a recipe of EA attributes
   (the settings below). Goalies: every rating starts from EA's overall and leans toward the goalie
   attributes its name suggests (speed: agility, speed, recovery; shooting: the four save zones; toughness:
   durability, endurance, poise ...), by what the overall doesn't already say, weighted 0.5 + how well the
   stats predict those attributes (their `cv`); the shape step then gives them the original's correlations.
5. **The original game's profile shape** (`ratings.rate`, `game_shape`). Stats mostly tell how *good* a player
   is, so the scores alone make good players good at everything. The original game has trade-offs: fast
   players are less physical (speed vs checking -0.28 / -0.42 / -0.13 for C / W / D, speed vs toughness
   -0.32 / -0.53 / -0.28), enforcers are about 9% of skaters. At each position (`ratings._shape`):
   - speed keeps its own order; shooting and passing go 70% of the way to the game's (looser) links with
     speed and each other (`shape_skill`): the stats see one "scores a lot" signal, which would make every
     good centre good at all three, and a slow star (Ovechkin) isn't made slower for scoring a lot;
   - checking, toughness and defence go 75% of the way (`shape_physical`) to what the game's ratings say
     they share with those three (fast = less physical); the rest is the player's own physical stats.
     Defencemen go all the way (`shape_physical_d`): their stats tie speed and physical play harder than the
     game does, so taking the game's links keeps fast defencemen physical;
   - big hits are the game: defencemen's checking and toughness lean up their scale (`physical_d`, 0.25: the
     rank r is placed at r^0.75, a typical defenceman about 3 points more checking than the original's);
   - `r63` (meaning unknown) takes the game's links fully: in the original it is nearly independent;
   - goalies: all their ratings take the game's goalie correlations.
   So the mod keeps the game's trade-offs and archetypes.
   The scale is set by the players the rules dress (`ref`); everyone else on a roster is placed among them. So every
   rostered player has ratings, and a lineup changed by hand changes nobody's.
6. **Onto the game's scale**: players are ranked at their position on each rating and given the original
   game's value at that rank (the game's own NHL lineups, per position and rating; never the mod's data, or a
   re-import would measure itself against its last import). The character dial sets how much of the game's
   range is used.
7. **Team spread** (`ratings.spread_teams`): the teams' overalls are stretched or pulled together so their
   spread matches the original game's (or a multiple of it), each player moving with his team and keeping
   his profile (`nhl._shift_to`), and no team further from the middle than the original's best and worst
   teams (x the dial; repeated so the spread still lands on target). Team results (standings, playoffs) are
   **not** used: a team is as good as its players.
8. **The game's limits** (character 1 or less): every rating stays within the original's range at its
   position, and no overall goes past the original's best at the position (91 shown).

Each imported player keeps what his ratings came from in the mod's `studio/players.json`: his NHL lines,
EDGE numbers, rank at his position, the model's estimate of his EA overall (`ea_est`), the EA-scale scores
behind each Hitz rating (`scores`), and EA's own overall where EA publishes one (`ref_ovr`).

## How good is it

Measured against EA's own ratings for the lineup players EA rates (each one predicted by a model that never
saw his EA ratings; December 2026, NHL 27):

| | Rank agreement with EA (1 = same order) | Average gap, Hitz rating points |
|---|---|---|
| Speed (EDGE matters most here: 0.75 without it) | 0.91 | 4.5 |
| Shooting | 0.91 | 4.5 |
| Passing | 0.89 | 5.2 |
| Checking | 0.72 | 9.0 |
| Toughness | 0.61 | 10.1 |
| Defence (r78) | 0.53 | 12.8 |
| **Skater overall, as the game shows it** | **0.88** | **2.4** (77% within 3) |
| Goalie overall | 0.67 | 5.0 (48% within 3) |

Skill ratings are reliable. The physical side is rougher: nothing in the NHL's data measures how hard a
player hits or how well he fights (hit counts are how often, not how hard), so checking and toughness come
from hits, fights, penalties, size and draft position. Defence is the hardest: the NHL has no real measure
of defensive play. Goalies are limited by how few EA rates (28 to learn from) and by how much save % depends
on the team.

## The dials (import settings)

Defaults are in `ratings.DEFAULTS`; a mod keeps the dials it was last imported with in
`<mod>/studio/import.json` (only what differs from the defaults).

The NHL Rosters page re-rates the whole fetched league (about 800 players) as a dial moves, in about 0.1 s: the
server keeps the fetch (`nhl.import_prepare`), `rosters.view` answers `/api/nhl/preview`, `nhl.import_finish` builds
the league on a save (all teams, or one). Nothing is written to the mod before a save, except the dials and lineups
themselves (`studio/import.json`).

- **All teams**: who goes out and who comes in on each team, against the mod as it is now.
- **A team**: its 11 as cards, the rest of its roster below. Click a player on the bench (or drag him onto a card):
  the two side by side, the team's overall before and after, Swap. Click a card: who could take his spot.
- **The small + and -**: what the last dial move or swap changed.

## Lineups

- **A tough guy on every team** (`heavy_spots`, default 1, 0-3): a team that would dress fewer real hitters or fighters
  than this gives one the place of its lowest-valued skater. "Real": 1 standard deviation above the average of his
  position group (`rosters.HEAVY`) in body checking, fighting, strength and aggression as the model estimates them.
  He may be a fourth defenceman. The original does this: 27 of its 30 NHL teams dress a bruiser, 1.13 a team;
  the import had none on 8 teams before (2026-12-31), and dresses one on every team now.
- **Hits and fights earn a spot** (`grit`, 0..1, default 0.25): physical play added to a skater's value. Only what is more
  than half a deviation above average counts, and nobody loses value for being soft.
- **Hot right now** (`form`, off; 0.6 when on): value and EA estimates lean to this season's numbers alone (in full from 20 games).
- **Most defencemen** (`max_D`, 3), **Games to prove himself** (`trust_games`, 40).
- **Lineups set by hand** (`picks`: {team: the 11's NHL ids}) stay whatever the dials say; a player traded away since
  leaves a place the rules fill.

A dial can be switched off (`off`: a list of settings; what off means: `ratings.NEUTRAL`) and keeps its place.
With `grit`, `heavy_spots`, `form`, `hits` and `size` off the import is exactly what it was before 2026-12-31.

The rating dials:

- **Speed: skating + skill** (`speed_skill`, 0..1, default 0.75). The game's overall counts speed four times,
  so speed decides who feels like a star. 0: speed is skating only (EA speed, acceleration, agility); 1: half
  skating, half offensive skill (offensive awareness, puck control, deking), so a slow star still plays like
  one. The default gives skill 37.5%.
- **Teams** (`team_spread`, default 1): how far apart the teams' overalls are, as a multiple of the original
  game's spread.
- **Character** (`character`, 0..1.5, default 1): how far ratings reach. 1: the original game's own range (its
  30s and 99s). 0: everyone stays inside the game's 5th..97th percentiles (tamer). Above 1 ratings are
  stretched around the game's median past its range (1.5: 1.25x, floor 25, ceiling 99), for more dramatic
  players; the EA comparison shows the cost (at 1.5 skaters are about 1 point further from EA's order).

- **Bigger hits all around** (`hits`, off; 0.3 when on, 0..0.6): every skater's checking and toughness lean up their scale, as
  `physical_d` does for defencemen (on top of it).
- **Big bodies hit harder** (`size`, off; 0.5 when on, 0..1): weight (70%) and height (30%) at his position, added to the
  scores behind checking and toughness.
- Under More dials: `physical_d`, `shape`, `goalie_variety` (below).

The styles are starting points: Balanced (the defaults), Old-school (two tough guys, grit 0.6, `hits` and `size` on),
Pure skill (no lineup or rating help for physical play).

In the file, or under More dials:

- `recipes`: each Hitz rating's EA attributes and weights (shooting: wrist and slap shot accuracy and power;
  passing: passing, offensive awareness, puck control; checking: body checking, strength, aggression;
  toughness: strength, balance, fighting, durability; r78 defence: defensive awareness, stick checking,
  shot blocking; r63: strength, durability, balance; `r63`'s meaning in the game is unknown, and in the
  original it follows the physical side, not shooting).
- `skating`, `skill`: what speed is made of.
- `goalie`: what goalies' ratings start from (EA's overall); `goalie_recipes`: the attributes each goalie
  rating leans toward; `goalie_variety` (default 1): how far it leans (0: every rating follows the overall).
- `shape` (default 1): how fully profiles take the original game's trade-offs (0: the scores' own);
  `shape_skill` (0.7), `shape_physical` (0.75), `shape_physical_d` (1) and `physical_d` (0.25): the parts of
  it described in step 5.

## Re-learning the model

Once a season (when EA publishes the new game's ratings) or when EA updates them:

    .venv\Scripts\python scripts\modstudio\ratings.py learn

It reads EA's ratings site and the NHL's API (cached under `%LOCALAPPDATA%\NHLHitz2003\modstudio\cache`),
prints how well each group is predicted, and writes `scripts/modstudio/data/rating_model.json`. Imports
then need no EA data at all; EA's site is read again only to show EA's own overall beside ours.

## Tuning without the Studio

    .venv\Scripts\python scripts\modstudio\nhl_report.py MTL EDM [--speed-skill 0.5] [--team-spread 1.25] [--grit 0.5] [--tough 2]
    .venv\Scripts\python scripts\modstudio\nhl_report.py --league

prints each team's lineup with NHL lines, EDGE top speed and shot speed, rank, the Hitz ratings, the overall,
the model's EA estimate and EA's own overall. Nothing is written.

## Another mod's players and lineups

The Import page takes someone else's roster work instead of the rating model: a GameCube
roster mod (its zip or extracted folder, e.g. NHL Hitz Legacy's "Root" zip, read by `scripts/mods/gc_import.py`)
or another mod of this game, by name (`scripts/modstudio/lineups.py`).

- **Kept from the mod:** which NHL team each of its team slots holds (the current team most of the slot's
  players are on, so a mod that put Winnipeg in Atlanta's slot or Seattle in a national team's is read
  right), the 11 players on it, their positions, their starters (where they still dress) and every rating.
- **From the NHL:** each player is matched by last name, position kind (goalie or skater) and a compatible
  first name (nicknames, cut-off names, "John-Jason" / "JJ"), on today's rosters first, then the NHL's player
  search for players on no roster (traded, in the minors, retired). A match gives the NHL.com portrait, the
  name as the NHL spells it, number, handedness, height and weight. Teams get their NHL names, abbreviations
  and arenas, in the NHL import's slots (Vegas 50, Seattle 54).
- **Review:** each team shows the mod's slot it came from, its players with portraits, and the players to
  check: those now on another NHL team, and any not found (they keep the mod's own details, no portrait).
- **Not in the source:** teams it does not have stay as the mod has them.

The rating model and its dials do not apply here: the ratings are the other mod's own.
