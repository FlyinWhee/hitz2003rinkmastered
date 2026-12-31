# Changelog

The single source for release notes. One section here is used three times:

- the website's Releases page (built from this file by site/_page.py; a push of this file republishes the site),
- the GitHub release's text (the full section),
- the app's "update available" notice (the summary line and the highlights only).

`scripts/release_notes.py <version>` prints a section the way GitHub shows it, `--short <version>` the way the app
does. How to cut a release: docs/RELEASING.md.

Format of a section:

```
## <X.Y.Z> | <YYYY-MM-DD, or "In development">
> One-line summary: what this release is, for a player.

Highlights: short · tags · for · the card

### Added
- one change per line
### Changed
### Fixed
### Removed
```

The version is the app's version, written in full (1.0.0, 1.0.1). A section dated "In development" shows on
the site as coming; a dated one as built. A release cannot be built from an undated section. Newest first.
Write for players: plain words, no code names, no file paths.

## 1.0.0 | In development
> The first release. Everything on this site, set up from your own disc in one app.

Highlights: Widescreen and up to 5× resolution · 3 on 3 for six players · Autosave everywhere · Rinkmastered Options in game · Mods · Windows, Linux and Steam Deck

### Added
- Rinkmastered app: setup from your disc, play, mods, Add to Steam, signed updates
- Native Linux and Steam Deck build
- Title screen: the Rinkmastered line; mods can bring their own picture, logo and placement
- Choose Season and Choose Tourney list, load and delete saves on one screen
- Extra teams in seasons, playoffs and tourneys
- Announcer calls for a mod's players and teams
- Model Detail: players, goalies and fans keep their best model at any distance, so nothing shifts when the camera closes in
- Live ice wear, and Modern and Realistic reflections, in replays too
- Mods can bring their own intro movie, any length, widescreen and up to 1080p
- Mods can set the season's year: the dates and the calendar follow
- Mods have a version: shown in game and in the app, and part of the exported file's name
- The Studio's NHL Rosters: today's whole rosters rated from real stats, lineups you can swap, and dials for how physical the league plays
- The Studio, the mod editor, is not out yet: it will be a free download on the app's Studio page
- The app updates itself: it offers each new release and asks before building the game again

### Changed
- The replay's Hide Help also hides the green target ring and the player markers, for a clear picture

### Fixed
- The announcer also names players you bring in during a match

## Dec 6 – 12 | Development log
> Franchise autosave, wide menus on every arc-backdrop screen, the team-centred Studio.

Highlights: Wide menus everywhere · Franchise autosave · Studio redesign

### Added
- Wide menus on every screen with the arc backdrop
- Franchise saves and loads by itself
- The title screen takes any face button
- Goalie masks and modern goalie kits in the Studio
- Numbers on the sleeves

### Changed
- The Studio is organised around teams: Overview, Players, Logo, Uniforms

## Dec 1 – 3 | Development log
> Saves without screens, modern controls and the Studio's uniform editor.

Highlights: Autosave · Modern button glyphs · Remapping · Uniform editor in 3D

### Added
- Autosave for settings, seasons and tourneys, with a disk icon
- Reset progress in Options; skip trivia
- Modern button glyphs everywhere
- Controls screen with per-pad remapping
- HUD at the screen edges
- Rinkmastered Options with Original / Enhanced presets
- 3 on 3 for six players by default
- SDL3 controllers: up to eight, any kind
- Uniform editor with a 3D view; .hitzmod packages; the in-game Mods page

### Removed
- Memory card screens and SAVE entries
- The pre-match controller card

## Nov 29 | Development log
> The recompiled game with widescreen, fast boot and the first effects.

Highlights: Widescreen Hor+ · Fast boot · Ambient occlusion · Ice sheen and scratches

### Added
- Widescreen Hor+ with wide render targets
- Fast boot
- Render scale and smart display defaults
- Ambient occlusion, arena haze, low bloom
- Ice sheen and skate scratches
- Mod loader; the first Studio

### Fixed
- Dead controllers on warm starts
