# Rinkmastered website

Plain static HTML, CSS and JS: open `index.html` in a browser, or serve the folder.

- `index.html`: the home page. `visuals/gameplay/improvements/mods/make-a-mod/install/releases.html` are written by
  `python site/_page.py` from the bodies in that script (edit there, then rerun).
- `assets/site.css`: the identity (colours, type, angled cuts) and all layout. Its tokens at the
  top are meant to be shared with the app and a future modern in-game interface.
- `assets/site.js`: the shared header and footer, the release settings (download buttons, trailer), the before/after sliders,
  full-size pictures, the jersey wall, scroll reveal, and the two things that keep the long pages short: `steps()` turns every
  `walk` list into a viewer (titles beside one picture; one step at a time on a phone), `tabs()` puts Windows and Steam Deck
  behind a switch (`install.html#win`, `#deck`). Without script both are plain lists.
- `index.html` + `assets/home.css`: the home page, value first (the game playing at once as `media/hero.webm`, made by `scripts/site_webm/`; the
  same-frame comparison right under it, picture tiles, install).
- `assets/theme-frost.css`: the site's theme (chosen 2026-12-13 over Ignition and Grit, which are in git history):
  the rink under arena lights. Scoped to `html[data-theme="frost"]`, set on every page.
- `media/`: every picture and clip. The before/after pairs are written by the game from one run (`RECOMP_SITE_PAIR`, see
  `scripts/site_media.py`). They are game screenshots, so git ignores them; the owner approves them before
  anything is published.

Rules:
- The 2026-27 NHL mod is shown on the Mods page only, as an example of what the Studio can do. It is never offered:
  no download, no link, and the line saying so stays above it. No other mod is hosted or linked.
- No voice clips from the announcer model, no API key, model id or personal path in any picture.
- No NHL logos in the site's own branding; the disclaimer stays on every page (the footer).

## Going live (the download buttons)

Everything is in `SITE` at the top of `assets/site.js`:

- `released: false` shows "Coming soon" on the home and Download pages. Set it to `true` once 1.0.0 is published and is
  GitHub's **Latest** release with `Rinkmastered.exe` and `Rinkmastered-x86_64.AppImage` attached: the buttons go to
  `releases/latest/download/<file>`, which is a 404 until then. Later releases need no change here, but a release without
  those two files (the Studio's, the website media's) must never be marked Latest.
- `studio: false` marks the Studio as coming (`.if-soon` / `.if-out` texts). `true` once its download is public: docs/RELEASING.md,
  "Opening the Studio".
- `trailer: ''` keeps the home page's trailer section hidden. Put a YouTube address (or an .mp4 / .webm) there to show it.
- The sizes under the buttons are in `APPS`, just below; they show only when `released` is true.

Before switching, check both links open: `curl -sIL <repo>/releases/latest/download/Rinkmastered.exe | grep HTTP`.

## Pictures

`_page.py` names pictures with `pic`, `shot` and `walk` (`media/<name>.webp`; sizes in `size()`). There are no
placeholder slots: take the picture first. Where they come from:

- `*_before` / `*_after`, `title`, `celebrate`, `six_*`, `season_list`: the game with no mod (`scripts/site_media.py`).
- `options`, `customize`, `controllers`, `mod_ingame`: the in-game settings (`RECOMP_MENU_DUMP`) laid over the menu behind
  them, as Windows shows them.
- `app_*`: the app's own page (`tool/rinktool/ui`) in headless Edge with a stand-in for the Python side, so no real folders show.
- `studio_*`, `own_*`, `jersey_*`: the Studio in headless Edge on a copy of the mods folder. `own_*` is an invented team.
- `mod_*`: the game with the 2026-27 mod. Mods page only.
- The Mods page's video is on YouTube: its address is `SHOWCASE` at the top of `_page.py`, its cover `media/mod_video.webp`; replace
  both together. It loads after a click. Test it at `http://localhost:<port>`: YouTube may refuse to play on `127.0.0.1` or from disk.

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

## Deploying (Cloudflare, the project's own domain)

`python scripts/site_cloudflare/deploy.py rinkmastered.net` builds `build/site-dist` (pages and the pictures they use, from this computer)
and puts it on the domain. `--build` only builds. It serves `mods.html` as `/mods`; the old addresses redirect.

## Deploying (GitHub Pages)

The pictures and video come from the game, so they never go into git. They travel as one zip attached to a GitHub
Release tagged `site-media`; `.github/workflows/site.yml` downloads it, unpacks it into `site/media` and publishes
the site (pushes to `main` that touch `site/`, or run it by hand). Dev files (`_page.py`, this README,
`tune-lockup.html`) are left out of the published site.

1. `python scripts/site_pack.py` lists what the pages use, what is missing and what is unused (`--prune` deletes
   the unused, `--zip` writes `build/site-media.zip` with exactly the used files).
2. First time: Settings > Pages > Source: GitHub Actions, then
   `gh release create site-media build/site-media.zip --title "Website media" --notes "Pictures for the website"`.
3. After changing pictures: `gh release upload site-media build/site-media.zip --clobber`, then run the workflow.

GitHub Pages on a free account needs a public repository; the release's zip is public there too, as the pictures
are on the live site anyway.
