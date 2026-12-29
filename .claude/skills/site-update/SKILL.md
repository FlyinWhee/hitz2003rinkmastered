---
name: site-update
description: Update the Rinkmastered website (site/) and release notes after a feature lands or a release is cut. Use when the user asks to update the site, add release notes, put a change on the website, cut a release, or refresh the site's screenshots.
---

# Updating the website

The site is static HTML in `site/`, deployed to https://rinkmastered.net (Cloudflare) from this computer by `scripts/site_cloudflare/deploy.py`.
Text comes from two files; pictures come from the game and are never committed.

## Sources of truth

| What | File | Format |
|---|---|---|
| Release notes (Releases page, GitHub release text, the app's update notice) | `CHANGELOG.md` (repo root) | `## <X.Y.Z> \| <YYYY-MM-DD or In development>`, `> summary`, `Highlights: a · b`, `### Added` / `Changed` / `Fixed` / `Removed`, `- item` |
| The full change list (Improvements page) | `site/improvements.md` | `## key \| Title \| note`, `- new\|better\|fix\|gone: text` |
| Everything else on the pages | `site/_page.py` (detail pages), `site/index.html` (home) | hand-written |
| Pictures and video | `site/media/` (git-ignored) | zip on the `site-media` GitHub release |

## Routine

1. **Changelog.** Add the change under the "In development" section of `CHANGELOG.md` (newest section first).
   One line per change, in plain words a player understands. No code names, no file paths.
2. **Improvements.** If it is a player-visible change, add one line to the right area of `site/improvements.md`.
3. **Feature pages.** Only if the change is a headline feature: edit the matching section in `site/_page.py`
   or `site/index.html`. Keep claims true: describe only what works and has been tested. Prefer tables,
   timelines, stat rows over yet another picture + bullet list. Keep the Mods and Download pages short: steps and
   tools go in a `walk` (one picture at a time), making a mod has its own page (`make-a-mod.html`).
4. **Screenshots.** Ask the user to capture in game, they drive the game (never take desktop screenshots):
   - Ctrl+F12: a same-moment Original / Enhanced pair. Ctrl+Shift+F12: record a clip (up to 30 s).
   - Files land in `%LOCALAPPDATA%\NHLHitz2003\sitecap\`; convert them with `scripts/site_media.py`.
   - Use a run with no mod active, except for the Mods page's showcase of the user's NHL mod (`mod_*`, `studio_*`, `jersey_*`).
   - No personal path, API key or voice model id in a picture; no announcer voice clips on the site.
   - There are no placeholder slots: add a picture to a page only once it exists.
5. **Build.** `cd site && python _page.py`. Open the changed pages in headless Edge at about 1150 px and 900 px
   wide and check nothing overlaps or breaks.
6. **Media.** If pictures changed: `python scripts/site_pack.py` (lists missing and unused files),
   then `python scripts/site_pack.py --zip` to write `build/site-media.zip`.
7. **Commit** on the current work branch.
8. **Publish: ask first.** Never push, upload or create a release without the user's go-ahead for that action.
   - Site: `python scripts/site_cloudflare/deploy.py rinkmastered.net`, then push the commit to `main` (`rinkmastered` remote).
   - New pictures: `gh release upload site-media build/site-media.zip --clobber`, as a backup (the deploy takes them from `site/media`).
   - A release: follow docs/RELEASING.md (date the CHANGELOG section, set the app version, push, run the Public app
     workflow with tag and version; it takes the release text and the app's update notice from CHANGELOG.md).

## Rules

- The user's NHL mod is shown on the Mods page only, never offered: no download, no link, and the line that says so stays (legal).
- Download buttons and the trailer are switched in one place: `SITE` at the top of `site/assets/site.js` (site/README.md, "Going live").
- Game art, screenshots and the video stay out of git; only the zip on the release carries them.
- The logo lockups (V1 hero, V2 mark) are locked: `site/media/lockup_v*_frost.webp`, made with `site/tune-lockup.html`.
- Frost is the only theme.
