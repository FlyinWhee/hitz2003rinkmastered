# Rinkmastered website

Plain static HTML, CSS and JS: open `index.html` in a browser, or serve the folder.

- `index.html`: the home page. `visuals/gameplay/controls/mods/install.html` are written by
  `python site/_page.py` from the bodies in that script (edit there, then rerun).
- `assets/site.css`: the identity (colours, type, angled cuts) and all layout. Its tokens at the
  top are meant to be shared with the app and a future modern in-game interface.
- `assets/site.js`: the shared header and footer, the before/after sliders, scroll reveal.
- `assets/theme-*.css`: candidate themes over site.css, picked with `?theme=` or the footer switch
  (remembered): `overtime` (loud 2003 box-art energy), `rink` (Center Ice: ice, rink lines,
  jumbotron), `arcade` (playful cabinet), `broadcast` (a 2003 telecast package), `clean` (site.css
  alone). Each is scoped to `html[data-theme=...]`; the one chosen stays, the others go.
- `media/`: the before/after pictures. The game writes each pair from one run (Original frame, then
  Enhanced from the next frame; `RECOMP_SITE_PAIR`, see `scripts/site_media.py`), mostly in attract
  mode. They are game screenshots, so git ignores them; the owner approves each one before
  anything is published.

Rules: the site never offers, links or names the NHL mod; no NHL logos in the site's own branding;
the disclaimer stays on every page (the footer).
