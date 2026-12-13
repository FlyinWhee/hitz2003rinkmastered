# Rinkmastered website

Plain static HTML, CSS and JS: open `index.html` in a browser, or serve the folder.

- `index.html`: the home page. `visuals/gameplay/controls/mods/install.html` are written by
  `python site/_page.py` from the bodies in that script (edit there, then rerun).
- `assets/site.css`: the identity (colours, type, angled cuts) and all layout. Its tokens at the
  top are meant to be shared with the app and a future modern in-game interface.
- `assets/site.js`: the shared header and footer, the before/after sliders, scroll reveal.
- `media/`: the before/after pictures, made by `scripts/site_media.py` from two frame-dump runs
  (Original and Enhanced presets; frame N of one run matches frame N of the other in attract
  mode). They are game screenshots, so git ignores them; the owner approves each one before
  anything is published.

Rules: the site never offers, links or names the NHL mod; no NHL logos in the site's own branding;
the disclaimer stays on every page (the footer).
