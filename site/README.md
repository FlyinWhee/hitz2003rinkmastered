# Rinkmastered website

Plain static HTML, CSS and JS: open `index.html` in a browser, or serve the folder.

- `index.html`: the home page. `visuals/gameplay/improvements/mods/install/releases.html` are written by
  `python site/_page.py` from the bodies in that script (edit there, then rerun).
- `assets/site.css`: the identity (colours, type, angled cuts) and all layout. Its tokens at the
  top are meant to be shared with the app and a future modern in-game interface.
- `assets/site.js`: the shared header and footer, the before/after sliders, scroll reveal.
- `index.html` + `assets/home.css`: the home page, value first (the game playing at once as `media/hero.webm`, made by `scripts/site_webm/`; the
  same-frame comparison right under it, picture tiles, install).
- `assets/theme-*.css`: candidate themes, picked with `?theme=` or the footer switch (remembered):
  `ignition` (the title screen brought forward: smoke, grain, embers, lit metal), `frost` (the rink
  under arena lights), `grit` (boards, rubber, stick tape). Scoped to `html[data-theme=...]`.
- `media/`: the before/after pictures. The game writes each pair from one run (Original frame, then
  Enhanced from the next frame; `RECOMP_SITE_PAIR`, see `scripts/site_media.py`), mostly in attract
  mode. They are game screenshots, so git ignores them; the owner approves each one before
  anything is published.

Rules: the site never offers, links or names the NHL mod; no NHL logos in the site's own branding;
the disclaimer stays on every page (the footer).

## Screenshot slots

A `shot()` in `_page.py` names a picture (`media/<name>.jpg`) and the capture it needs. Until the file
exists the page shows a "Screenshot to come" slot with that note. Take them in a normal run with
Ctrl+F12 (a same-moment Original / Enhanced pair into `%LOCALAPPDATA%\NHLHitz2003\sitecap\`) and save
the Enhanced frame under the slot's name. Open now: `controls_after` (Options > Controllers),
`season_after` (Choose Season with saves), `studio_uniforms` (the Studio, on a fictional team).

## The game's logo

`media/hitz_logo.webp` (hero) and `media/hitz_logo_small.webp` (header, footer) are the game's own title
logo (TITLE_SCREEN.tga, at the game's wider shape), from the owner's 1472 x 699 upscale with a clean
transparent edge (`hitz_title_logo_upscaled.png` next to the game folder; the small one is it at 400 px wide).
Not in git, like all game art; without them the pages fall back to the words "NHL Hitz".

## Lockup (locked 2026-12-13)

The logo with the RINKMASTERED edition tab comes in two versions, both final: V1 (tab under the 20 03 band, the
puck dropping into it) in the home hero, V2 (tab beside NHL) as the mark in the header and footer. The site shows
them as pictures, one per theme: `media/lockup_v1_<theme>.webp` (1000 px) and `media/lockup_v2_<theme>.webp`
(header size, 2.5x). Full-size transparent PNGs sit next to the game folder (`rinkmastered_logo_v1*.png`, `_v2*`).
`?lockup=nhl` on the home page shows V2 in the hero.

`tune-lockup.html` is the design tool that made them, kept for changes: sliders drive the live lockup's variables
(`assets/lockup.css`, colours per theme on `.ed-tab`) and print the changed values; after a change the pictures are
rendered again from it at the logo's full size (headless Edge, transparent background).
