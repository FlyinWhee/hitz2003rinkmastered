# Changelog

The single source for release notes: the website's Releases page is built from this file
(site/_page.py), and `scripts/release_notes.py <version>` prints a section for a GitHub release.

Format of a section:

```
## <version> | <date, or "In development">
> One-line summary.

Highlights: short · tags · for · the card

### Added
- one change per line
```

A section whose date is "In development" shows as coming; the others as built. Newest first.

## 1.0 | In development
> The first release. Everything on this site, set up from your own disc in one app.

Highlights: Widescreen and up to 5× resolution · 3 on 3 for six players · Autosave everywhere · Rinkmastered Options in game · The Mod Studio · Windows, Linux and Steam Deck

### Added
- Rinkmastered app: setup from your disc, play, mods, Add to Steam, the Studio, signed updates
- Native Linux and Steam Deck build (in testing)
- Title screen: the Rinkmastered line; mods can bring their own picture, logo and placement
- Choose Season and Choose Tourney list, load and delete saves on one screen
- Extra teams in seasons, playoffs and tourneys
- Announcer calls for a mod's players and teams
- Live ice wear and Contact reflections

### Changed
- Renamed to Rinkmastered
- Widescreen and render scale default to Auto; 21:9 dropped
- Main menu help laid out as a page

### Fixed
- Seasons saved after leaving could not be loaded
- The referee sliding away at faceoffs
- A crash starting a season with a modded league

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
- The pre-match Xbox controller card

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
