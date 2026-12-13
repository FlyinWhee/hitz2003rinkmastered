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

## Lockup tuner

`tune-lockup.html` is a design tool, not a page of the site: sliders drive the home lockup's variables
(`.lockup` in `assets/home.css`, colours per theme on `.ed-tab`) and print the changed values to paste back.
