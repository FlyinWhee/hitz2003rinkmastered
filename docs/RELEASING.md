# Releasing the Rinkmastered app

How a version of the app gets from this repository to players, and where its notes come from.
(The `RELEASE-1.0.x.md` files beside this one are upstream's old releases, not ours.)

## What a release is

A GitHub release on github.com/FlyinWhee/hitz2003rinkmastered, tagged `vX.Y.Z`, holding:

| File | What it is |
|---|---|
| `Rinkmastered.exe` | the Windows app (no game program in it: it builds the game from the player's disc) |
| `Rinkmastered-x86_64.AppImage` | the Linux / Steam Deck app, the same |
| `feed.json` | the signed update notice: version, date, short notes, each app's address, size and SHA-256 |

Installed apps read `feed.json` from the newest **published** release
(`releases/latest/download/feed.json`), at most once every 20 hours at start-up. A draft is invisible to them.
How the update itself works (signature, swap, game rebuild asked first): tool/README.md "Updates".

## The notes: one source, three places

Write them once, in `CHANGELOG.md` at the top of the repo (its format is explained at the top of that file):

| Where it shows | What of the section | Made by |
|---|---|---|
| The website's Releases page | all of it, marked "Coming" (undated) or "Built" (dated) | `site/_page.py`, when the website is next put out |
| The GitHub release's text | all of it, as Markdown | `scripts/release_notes.py X.Y.Z` in the Public app workflow |
| The app's "update available" notice | the summary line and the highlights | `scripts/release_notes.py --short X.Y.Z` into `feed.json` |

Preview them before releasing:

```
.venv\Scripts\python scripts\release_notes.py 1.0.1
```

```
.venv\Scripts\python scripts\release_notes.py --short 1.0.1
```

Keep the summary to one sentence and the highlights to a few short tags: the app shows them in a small panel on
the Play page, followed by the download size.

## While working

Every player-visible change gets one line in the top section of `CHANGELOG.md`, the one dated
`In development` (start a new `## X.Y.Z | In development` section after each release). The site shows it as
coming as soon as it is pushed. The site's longer list (`site/improvements.md`) and pages are separate:
the site-update skill (`.claude/skills/site-update/SKILL.md`) covers them.

## Cutting a release

1. **Notes.** Finish the section in `CHANGELOG.md`: summary, highlights, the lists. Change its date from
   `In development` to the release date (`## 1.0.1 | 2027-01-10`). The workflow refuses an undated section.
2. **Version.** The app's own version is `VERSION` in `tool/rinktool/install.py`. Set it to the same X.Y.Z:
   the app compares it with the feed's to decide whether an update is newer.
3. **Commit and push** to `main` of the rinkmastered remote. A push builds no app: the next step does. Put
   the website out too (the site-update skill), so the section shows as built.
4. **Build.** Actions > Public app > Run workflow, with tag `v1.0.1` and version `1.0.1`. Or:

   ```
   gh workflow run app-public.yml -R FlyinWhee/hitz2003rinkmastered -f tag=v1.0.1 -f version=1.0.1
   ```

   It builds both apps (about 8 minutes), checks that neither carries the game, writes `feed.json` signed with
   the `UPDATE_SIGNING_KEY` secret, and puts all three into a **draft** release with the notes as its text.
   Running it again with the same tag replaces the files and the text.
5. **Check the draft** on GitHub: the three files, the text. Optionally download an app and try it.
6. **Publish** the draft (Edit > Publish release), with **Set as the latest release** ticked. Apps read the feed
   from whichever release GitHub calls "Latest", so that must be an app release: installed apps then offer it at
   their next start-up check. (The website has no download links yet; when it does, point them at
   `releases/latest`.)

A test build (no version): the same command with only a tag, `-f tag=v1.0.0-rc1` until 1.0.0 is out. The draft gets the
apps and a short "preview" text, no `feed.json`, so it never reaches installed apps. Leave it a draft.
Pushes stopped building a draft of their own (`app-preview`) on 2026-12-29: it was the RC built twice. Each run deletes
the copies it stored on GitHub Actions once the draft has them; a failed run's go after a day.

Tester keys: an app built without a version (a preview, or an RC such as `-f tag=v1.0.0-rc1`) builds the game as a
tester build (`tool/build.py` puts `TEST_BUILD` in its source snapshot; `gamebuild.py` passes `HITZ_TEST_BUILD`), with
F12's bug report and Ctrl+F12's captures on. A release (`-f version=`) builds it without: those keys are off unless a
player turns them on (`[debug] bug_reports=1`, `RINKMASTERED_BUG_REPORTS=1`, `--bug-reports`; docs/DEVELOPING.md). The
two builds have different game source ids, so moving from an RC to the release rebuilds the game.
(The private test builds with a pre-built game, draft release `linux-test`, were dropped on 2026-12-19.)

## Opening the Studio

The Studio comes after the game. The app looks for its download each time the Studio page opens, and says "Not yet
available" while the release `studio-<id>` (the id in `tool/rinktool/studio-pack.json`) is a draft. To open it to
everyone, with no app update:

1. `gh release edit studio-sp2 --draft=false --latest=false` (never Latest: that mark belongs to the app's release).
2. Set `studio: true` in `site/assets/site.js` and put the website out again.

To close it again: `gh release edit studio-sp2 --draft`. Do not replace the files in that release: the app checks them
against the sizes and SHA-256 it was built with. The Studio's own pages are in the app, so changes to them reach players
as an app update. `HITZ_STUDIO_ARCHIVE=<file>` tests the page with a local pack while the release is a draft.

## If something goes wrong

- **A bad release is out.** Publish a fixed one with a higher version (1.0.2): apps only move forward. Deleting a
  release or marking an older one "latest" stops apps that have not updated from getting the bad one, but does not
  move back the ones that did.
- **Apps find no update, or an old one.** The "Latest" release is not an app release. The download releases
  (`toolchain-*`, `studio-*`, `site-media`) were made by hand and `toolchain-tc1` is "Latest" today
  (2026-12-28; the Studio's are drafts until it opens). Make new ones with `gh release create ... --latest=false`, and after publishing an app release check
  that it carries the "Latest" mark (Edit > Set as the latest release).
- **The workflow fails at "Notes from CHANGELOG.md".** The section is missing, or still `In development`, or its
  heading is not `## X.Y.Z | date` with the same X.Y.Z as the version input.
- **The workflow fails at "Signed update feed".** The secret is missing or is not the key whose public half is
  `UPDATE_KEY` in `tool/rinktool/update.py` (the script checks this before signing).
- **The release key.** The private half lives only in the repository secret `UPDATE_SIGNING_KEY` and in the
  owner's backup (`%USERPROFILE%\.rinkmastered\release-signing-key.txt`, plus a copy kept elsewhere). Never print,
  commit or send it. If it is lost, apps already installed can never update again: a new key means a new app that
  everyone downloads by hand once.

## The first releases

- Apps from before 2026-12-19 have no release key: they cannot update themselves. Everyone gets 1.0.0 by hand.
- An install made before the game-source fingerprint existed asks once to build the game again at its first update.
- 1.0.1 is the first real test of updating a packaged app from a published release.
