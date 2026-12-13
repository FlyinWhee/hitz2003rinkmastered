# Writes the detail pages from their bodies below, inside the shared page shell.
# Run: python site/_page.py   (plain static HTML out; nothing else is needed to serve the site)
import os
HERE = os.path.dirname(os.path.abspath(__file__))
HEAD = '''<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{title} · NHL Hitz Rinkmastered</title>
<meta name="description" content="{desc}">
<link rel="preconnect" href="https://fonts.googleapis.com">
<link rel="preconnect" href="https://fonts.gstatic.com" crossorigin>
<link href="https://fonts.googleapis.com/css2?family=Big+Shoulders+Display:wght@700;800;900&family=Barlow+Condensed:ital,wght@0,600;0,700;0,800;1,600;1,700;1,800&family=Inter:wght@400;500;600;700&family=Archivo:ital,wdth,wght@1,100..125,900&display=swap" rel="stylesheet">
<link rel="stylesheet" href="assets/site.css">
<link rel="stylesheet" href="assets/lockup.css">
<link rel="stylesheet" href="assets/theme-ignition.css">
<link rel="stylesheet" href="assets/theme-frost.css">
<link rel="stylesheet" href="assets/theme-grit.css">
<script>/* theme before first paint: ?theme=ignition|frost|grit, then the last pick, then ignition */
(function(){{var q=(location.search.match(/theme=(\\w+)/)||[])[1],t=q||localStorage.getItem('rm-theme')||'ignition';
if(['ignition','frost','grit'].indexOf(t)<0)t='ignition';
if(q)localStorage.setItem('rm-theme',t);document.documentElement.setAttribute('data-theme',t);}})();</script>
</head>
<body>
<header class="top"></header>
'''
FOOT = '''
<footer></footer>
<script src="assets/site.js"></script>
</body>
</html>
'''
def hero(kicker, title, lead, toc=()):
    t = ''.join('<a href="#%s">%s</a>' % (a, b) for a, b in toc)
    return ('<div class="page-hero"><div class="wrap"><span class="kicker">%s</span><h1 class="chrome">%s</h1>'
            '<p class="lead">%s</p>%s</div></div>') % (kicker, title, lead, ('<div class="toc">%s</div>' % t) if t else '')
def compare(shot, cap):
    return ('<div><div class="compare"><img class="after" src="media/%s_after.jpg" alt="Rinkmastered">'
            '<img class="before" src="media/%s_before.png" alt="Original"><div class="handle"></div>'
            '<span class="tag l">Original</span><span class="tag r">Rinkmastered</span>'
            '<input type="range" min="0" max="100" value="50" aria-label="Move to compare"></div>'
            '<p class="compare-cap">%s</p></div>') % (shot, shot, cap)
def table(rows):
    body = ''.join('<tr><td>%s</td><td>%s</td><td>%s</td></tr>' % r for r in rows)
    return '<table class="spec"><tr><th>Setting</th><th>What it does</th><th>Enhanced</th></tr>%s</table>' % body
ON, OFF = '<span class="pill on">On</span>', '<span class="pill">Off</span>'
def feature(kicker, title, text, items, side, flip=False, id=''):
    li = ''.join('<li>%s</li>' % i for i in items)
    return ('<div class="feature reveal%s"%s><div><span class="kicker">%s</span><h2 style="margin-top:12px">%s</h2>'
            '<p class="lead" style="margin-top:16px">%s</p><ul>%s</ul></div>%s</div>') % (
            ' flip' if flip else '', (' id="%s"' % id) if id else '', kicker, title, text, li, side)
def sec(inner, alt=False, id=''):
    return '<section%s%s><div class="wrap">%s</div></section>' % (' class="alt"' if alt else '', (' id="%s"' % id) if id else '', inner)
def panel(text):
    return '<div class="panel"><span class="display chrome" style="font-size:44px;text-align:center;padding:20px">%s</span></div>' % text

# More layouts than image + bullets: a screenshot slot, stat bands, a timeline, effect cards, tables.
def shot(name, cap, todo, ext='jpg'):
    """A screenshot; until media/<name>.<ext> exists, a slot naming the capture to take (site.js)."""
    return ('<figure class="shot"><img src="media/%s.%s" alt="%s" data-todo="%s" loading="lazy">'
            '<figcaption>%s</figcaption></figure>') % (name, ext, cap, todo, cap)
def duo(kicker, title, text, side, flip=False, id=''):
    return ('<div class="duo reveal%s"%s><div><span class="kicker">%s</span><h2 style="margin-top:12px">%s</h2>%s</div>%s</div>') % (
        ' flip' if flip else '', (' id="%s"' % id) if id else '', kicker, title, text, side)
def band(items):
    return '<div class="band">%s</div>' % ''.join('<div><strong>%s</strong><span>%s</span></div>' % i for i in items)
def when(items):
    return '<div class="when">%s</div>' % ''.join('<div><b>%s</b><span>%s</span></div>' % i for i in items)
def fx(items):
    return '<div class="fx">%s</div>' % ''.join(
        '<div><h3>%s</h3><p>%s</p>%s</div>' % (a, b, ''.join('<code>%s</code>' % v for v in c)) for a, b, c in items)
def grid_table(head, rows):
    th = ''.join('<th>%s</th>' % h for h in head)
    return '<table class="spec"><tr>%s</tr>%s</table>' % (th, ''.join('<tr>%s</tr>' % ''.join('<td>%s</td>' % c for c in r) for r in rows))
def headline(kicker, title, note=''):
    return '<div class="head"><div><span class="kicker">%s</span><h2>%s</h2></div>%s</div>' % (
        kicker, title, ('<p class="muted" style="max-width:440px">%s</p>' % note) if note else '')
def qa(items):
    return '<div class="qa">%s</div>' % ''.join('<details><summary>%s</summary><p>%s</p></details>' % i for i in items)

PAGES = {}

# ---------------------------------------------------------------- Visuals
PAGES['visuals.html'] = ('Visuals', 'Widescreen, high resolution and a post-processing suite built on the original art.',
  hero('Visuals', 'Wide. Sharp.<br>Still Hitz.', 'Every visual change keeps the original art and is a setting of its own. The Enhanced preset turns them on; Original turns them all off.',
       [('wide', 'Widescreen'), ('res', 'Resolution'), ('post', 'Arena and ice'), ('table', 'Every setting')]) +
  sec(feature('Widescreen', 'Hor+, the right way', 'Matches see more of the rink to the sides instead of cropping the top and bottom. The crowd is drawn out to the new edges, the HUD moves out with the screen, and the menus spread across it too.',
      ['16:9 and 16:10, or Auto for the widest that fits your screen', 'Team boxes and boost meters at the screen edges; the clock stays centred',
       'Menus with the arc backdrop go wide; the rest stay 4:3 rather than stretch', 'The title screen fills the screen (and mods can replace it)'],
      '<div class="stack">' + compare('rink', 'Same frame, Original against widescreen: the rink keeps its height and gains the sides.') + compare('menu', 'The main menu: the backdrop runs to the edges.') + '</div>', id='wide')) +
  sec(headline('Resolution', 'Up to 5× the pixels', 'The Xbox drew 480 lines. Rinkmastered renders at a multiple of that and filters the textures properly.') +
      band([('480', 'lines on the Xbox'), ('1080', 'lines with Render Scale Auto'), ('5×', 'the most you can ask for'), ('16×', 'anisotropic filtering')]) +
      compare('goalie', 'A goalie close-up: 640×480 against 1080p with anti-aliasing and ambient occlusion.'), alt=True, id='res') +
  sec(headline('Arena and ice', 'Light the building', 'Applied to the 3D picture before the HUD, tuned to sit inside the 2003 look rather than over it.') +
      compare('zone', 'Same frame of play: sheen, reflections and scratches on the ice, contact shadows under the skaters.') +
      fx([('Ambient occlusion', 'Contact shadows under skaters, along the boards and through the crowd.', ['Off', 'On', 'Strong']),
          ('Arena haze', 'A light haze in the air under the rafters lights.', ['Off', 'On']),
          ('Bloom', 'A low glow around the brightest lights only.', ['Off', 'On']),
          ('Ice sheen', 'The arena\'s light banks glint on the ice as the camera moves.', ['Off', 'On']),
          ('Reflections', 'Players reflected in the ice, from mirror-sharp to a soft contact shadow.', ['Sharp', 'Soft', 'Softer', 'Contact']),
          ('Ice scratches', 'A web of skate marks that builds up through the game.', ['Off', 'On']),
          ('Ice wear', 'Fresh cuts behind every skate, snow from hard stops, scuffed creases. Fresh ice at each intermission.', ['Off', 'On']),
          ('Final picture', 'FXAA, a light sharpen and colour kept close to the original grade.', ['FXAA', 'Sharpen', 'Colour'])]), id='post') +
  sec(headline('Reference', 'Every setting', 'All in Rinkmastered Options, in game. Change one and the preset shows Custom.') +
      table([('Widescreen', 'Off, Auto, 16:9 or 16:10', 'Auto'), ('Wide menus', 'Menus spread across a wide screen', ON),
             ('HUD at edges', 'Team boxes and meters at the screen edges', ON), ('Render scale', 'Auto (up to 1080 lines) or 1× to 5×', 'Auto'),
             ('Anti-aliasing', 'MSAA 2× / 4× / 8×', '2×'), ('Texture filtering', 'Anisotropic 2× to 16×', '2×'),
             ('Smooth edges', 'FXAA on the final picture', ON), ('Sharpening', 'Low, medium or high, after FXAA', 'Low'),
             ('Ambient occlusion', 'Contact shadows, two strengths', ON), ('Bloom', 'A low glow on the brightest lights', OFF),
             ('Arena haze', 'Light haze over the rink', ON), ('Ice sheen', 'Glints of the light banks', ON),
             ('Reflections', 'Sharp, soft, softer or contact', 'Contact'), ('Ice scratches', 'Skate marks that build up', ON),
             ('Ice wear', 'Live cuts, snow and scuffs', ON), ('Sleeve numbers', 'Numbers on the arms, for mods that set them', ON),
             ('Fast boot', 'Skips or speeds up the logo movies', ON)]), alt=True, id='table'))

# ---------------------------------------------------------------- Gameplay
PAGES['gameplay.html'] = ('Gameplay', '3 on 3 for six players, seasons that save themselves, and the original game underneath.',
  hero('Gameplay', 'Six players.<br>Zero save screens.', 'The physics, AI and rules are the 2003 game\'s. What changed is everything around a match.',
       [('six', '3 on 3 for six'), ('saves', 'Autosave'), ('seasons', 'Seasons'), ('teams', 'More teams')]) +
  sec(headline('Couch play', '3 on 3. Six humans.', 'Hitz was always 3 on 3. Now every skater on the ice can be a person.') +
      band([('6', 'pads in a match'), ('3v3', 'every skater human'), ('8', 'controllers recognised'), ('1', 'setting back to the original four')]) +
      duo('On the ice', 'Everyone gets a ring', '<p>Pads 5 and 6 get their own on-ice rings, icons, boost bars and pause screens, drawn to match the game\'s own. Mini games stay at four players, as designed.</p>',
          shot('teams_after', 'Choose Teams with room for every pad.', 'Choose Teams with five or six pads joined (Ctrl+F12 with six pads in)')), id='six') +
  sec(headline('Saves', 'It just saves', 'No memory card screens. A small disk icon shows each save, then fades.') +
      when([('After a match', 'Settings, and the season or tourney you are playing.'), ('Leaving Options', 'Your settings, the moment you back out.'),
            ('Leaving a season', 'Saved while it is still loaded, so nothing is lost.'), ('Franchise', 'Loads by itself, saves after every match.'),
            ('Reset progress', 'One entry in Options, where SAVE OPTIONS was.')]), alt=True, id='saves') +
  sec(duo('Seasons and tourneys', 'Pick up where you left off',
          '<p>Choose Season and Choose Tourney list your saves right on the screen: each by name and the day it was last played. Pick one to go straight to Season Central; press X to delete it, confirmed by the game\'s own pop-up.</p>',
          shot('season_after', 'Choose Season: new, load and delete on one screen.', 'Choose Season with two or three saves (Ctrl+F12)'), flip=True), id='seasons') +
  sec(headline('Teams', 'Room for more teams', 'Mods can add teams beyond the original thirty, with their own arenas, names and crowds.') +
      grid_table(['Mode', 'Extra teams', 'How'], [
          ('Exhibition', 'Yes, as full teams', 'Pick them like any other, with their own arena'),
          ('Season', 'Yes, swapped in', 'Choose User Teams: replace a team; it takes that team\'s division and schedule'),
          ('Playoffs', 'Yes', 'In the seeding pool for their conference'),
          ('Tourney', 'Yes', 'In the seeding pool'),
          ('Franchise', 'Tour as designed', 'The franchise tour keeps its own opponents')]), alt=True, id='teams'))

# ---------------------------------------------------------------- Improvements (everything we changed)
L = []   # (area key, area title, note, [(kind, text)])
L.append(('controls', 'Controls', 'Any pad, modern buttons', [
  ('new', 'Native controller support: no more pad-order or detection problems at boot'),
  ('new', 'Up to 8 controllers of any kind: Xbox, PlayStation, Switch, generic; Steam Input on a Deck'),
  ('new', 'Plug pads in and out during play'),
  ('new', 'Rumble passed through to your controller'),
  ('new', 'Controls screen with remapping, per pad, in Options, the pause menu and Rinkmastered Options'),
  ('new', 'Vibration on or off per pad; apply one layout to every pad'),
  ('better', 'Modern button glyphs everywhere, drawn in the game\'s gem style: A B X Y, LB / RB, LT / RT'),
  ('better', 'Any face button starts from the title screen'),
  ('better', 'Back (View) opens Rinkmastered Options from anywhere'),
  ('better', 'Choose Teams shows a modern controller for every pad')]))
L.append(('menus', 'Menus and screens', 'Less Xbox, less waiting', [
  ('new', 'Rinkmastered Options: every setting in game, in the pause menu\'s style, with Original / Enhanced presets'),
  ('new', 'Choose Season and Choose Tourney list your saves; load or delete in one press'),
  ('new', 'Mods page in game: pick the active mod, see its author and version'),
  ('better', 'Menus spread across a wide screen'),
  ('better', 'Main menu help laid out as a proper page'),
  ('better', 'Fast boot: logo movies sped up or skipped'),
  ('better', 'A clean fade into the match instead of the Xbox controller card'),
  ('better', 'Clear delete prompts: DELETE FRANCHISE, DELETE SEASON, with "this cannot be undone"'),
  ('gone', 'Memory card screens and SAVE entries'),
  ('gone', 'Duke black and white buttons on screen')]))
L.append(('saves', 'Saves', 'It just saves', [
  ('new', 'Autosave for settings, seasons, tourneys and franchise, with a disk icon'),
  ('new', 'Reset progress from Options'),
  ('new', 'Optional: skip the trivia screen after a match'),
  ('fix', 'Seasons saved after leaving them could not be loaded: fixed'),
  ('fix', 'A loaded season saved to a second copy: it now saves back to its own file')]))
L.append(('display', 'Display', 'Your screen, your resolution', [
  ('new', 'Widescreen Hor+ in matches: 16:9, 16:10 or Auto'),
  ('new', 'HUD at the screen edges in wide matches; the clock stays centred'),
  ('new', 'Render scale Auto (your screen up to 1080 lines) or 1× to 5×'),
  ('new', 'MSAA, anisotropic filtering, FXAA and sharpening'),
  ('new', 'Frame rate cap, VSync, fullscreen and per-monitor DPI'),
  ('better', 'Smart defaults for your display on first run')]))
L.append(('look', 'Arena and ice', 'Subtle, and each one optional', [
  ('new', 'Ambient occlusion, arena haze and a low bloom'),
  ('new', 'Ice sheen, soft reflections, skate scratches and live ice wear'),
  ('new', 'Numbers on the sleeves, for mods that set them'),
  ('fix', 'The referee no longer slides away at some faceoffs')]))
L.append(('play', 'Gameplay', 'The 2003 game underneath', [
  ('new', '3 on 3 with six human players; mini games stay at four'),
  ('new', 'Extra teams in exhibition, seasons, playoffs and tourneys (from mods)'),
  ('better', 'Every enhancement can be turned off; Original puts the 2003 look back')]))
L.append(('mods', 'Mods', 'Plain folders, one click', [
  ('new', 'The Mod Studio: teams, players, logos, uniforms, goalie kits, title screen, announcer calls'),
  ('new', '.hitzmod packages: drop one in the mods folder, or add it from the app'),
  ('new', 'Each mod keeps its own saves'),
  ('new', 'Mods can replace the title screen picture, logo and line')]))
L.append(('app', 'The app', 'Set up and stay set up', [
  ('new', 'Rinkmastered app: setup from your disc image, play, mods, Add to Steam, the Studio'),
  ('new', 'Portable install: the game, saves and mods in the one folder you choose'),
  ('new', 'Signed updates that keep your saves, settings and mods')]))
KIND = {'new': 'New', 'better': 'Better', 'fix': 'Fixed', 'gone': 'Gone'}
def ledger_html():
    chips = '<button data-area="all" aria-pressed="true">All</button>' + ''.join(
        '<button data-area="%s">%s</button>' % (k, t) for k, t, n, it in L)
    secs = ''.join('<section data-area="%s"><h3>%s<small>%s</small></h3><ul>%s</ul></section>' % (
        k, t, n, ''.join('<li><span class="mk %s">%s</span><span>%s</span></li>' % (c, KIND[c], x) for c, x in it))
        for k, t, n, it in L)
    total = sum(len(it) for k, t, n, it in L)
    return ('<div class="ledger-tools">%s<input type="search" placeholder="Search %d changes" aria-label="Search the changes"></div>'
            '<div class="ledger">%s</div>') % (chips, total, secs)
PAGES['improvements.html'] = ('Improvements', 'Everything Rinkmastered changes in NHL Hitz 2003, in one list.',
  hero('Improvements', 'Everything<br>we changed.', 'The big things have their own pages. This is the whole list: every fix and every quality-of-life change, by area.',
       [('pads', 'Controls'), ('all', 'The full list')]) +
  sec(duo('Controls', 'Your pad, your layout',
          '<p>A controls screen in the game\'s own style, in Options, the pause menu and Rinkmastered Options. Swap any button per pad, turn vibration on or off, or apply one layout to everyone. Remaps only apply during play, so the menus stay predictable.</p>',
          shot('controls_after', 'The remappable controls screen.', 'The controls screen: Options &gt; Controllers (Ctrl+F12)')), id='pads') +
  sec(headline('The full list', 'Every change', 'Filter by area or search. New, Better, Fixed and Gone mark what kind of change it is.') + ledger_html(), alt=True, id='all'))

# ---------------------------------------------------------------- Mods
PAGES['mods.html'] = ('Mods', 'What Rinkmastered mods can change, and the Studio that makes them.',
  hero('Mods', 'Your league.<br>Your rules.', 'Rinkmastered comes with the Studio, a full editor for the game\'s teams, players and art. Mods are plain folders, packed as .hitzmod files to share, and switched on from the game\'s own menu.',
       [('can', 'What a mod can change'), ('studio', 'The Studio'), ('play', 'Playing mods')]) +
  sec('<div class="legal">This site does not host, link or name any mod. Mods are made and shared by their authors. Respect the rights of the teams, leagues and players you depict.</div>') +
  sec(headline('Capabilities', 'What a mod can change', 'Everything below is edited in the Studio and saved into the mod\'s folder; the game applies it when it starts.') +
      grid_table(['Area', 'What you can change', 'In the Studio'], [
          ('Teams', 'Name, city, abbreviation, arena; teams beyond the original thirty', 'Team › Overview'),
          ('Players', 'Ratings, size, number, handedness, position, portrait; starting lines', 'Team › Players'),
          ('Rosters', 'A whole league at once, with ratings shaped to Hitz\'s balance and dials to tune them', 'Import'),
          ('Logos', '3D logos, centre ice, pennants', 'Team › Logo'),
          ('Uniforms', 'Templates, stripes, colours, crests, patches; names and numbers from fonts; sleeve numbers', 'Team › Uniforms'),
          ('Goalies', 'Modern pads, blockers and masks', 'Team › Uniforms'),
          ('Announcer', 'Player and team calls, recorded or from a voice model you own', 'Commentator'),
          ('Title screen', 'Full-screen picture, your own Hitz logo, placement, the line under it; fire and puck on or off', 'Mod › Title screen'),
          ('Identity', 'Title, author, version, description shown in the game\'s Mods page', 'Mod')]), id='can') +
  sec(duo('The Studio', 'A real editor',
          '<p>Open the Studio from the Rinkmastered app, or on its own with <code>--studio</code>. Pick a team and work through its tabs. Uniforms show live on the game\'s own skater model in 3D, and every save is checked against the game\'s limits.</p>',
          shot('studio_uniforms', 'The uniform editor with its live 3D view.', 'The Studio\'s uniform editor on a fictional team (browser capture)'), flip=True, id='studio'), alt=True) +
  sec(headline('Playing mods', 'Three steps') +
      '<div class="steps" style="grid-template-columns:repeat(3,1fr)">'
      '<div class="step"><h3>Add it</h3><p>Add a .hitzmod in the Rinkmastered app, or drop it into the <code>mods</code> folder.</p></div>'
      '<div class="step"><h3>Pick it</h3><p>In game: Rinkmastered Options › Mods. None (original) is always first.</p></div>'
      '<div class="step"><h3>Play</h3><p>The game restarts with it. Each mod keeps its own saves.</p></div></div>', id='play'))

# ---------------------------------------------------------------- Install
PAGES['install.html'] = ('Install', 'Set up Rinkmastered on Windows, Linux and Steam Deck.',
  hero('Install', 'Ready in<br>minutes.', 'One app sets up the game from your own disc image, adds it to Steam, manages mods and opens the Studio. Nothing else gets installed on your computer.',
       [('need', 'Requirements'), ('how', 'What setup does'), ('win', 'Windows'), ('deck', 'Steam Deck'), ('where', 'Where things live'), ('help', 'Troubleshooting')]) +
  sec(headline('Before you start', 'Requirements') +
      grid_table(['', 'Windows', 'Linux', 'Steam Deck'], [
          ('System', 'Windows 10 or 11, 64-bit', '64-bit, glibc 2.35+ (Ubuntu 22.04, Fedora 36, Bazzite...)', 'SteamOS 3'),
          ('Graphics', 'Direct3D 11', 'Vulkan', 'Built in'),
          ('The app', 'Rinkmastered.exe', 'Rinkmastered-x86_64.AppImage', 'Same AppImage'),
          ('Space', 'About 2.5 GB', 'About 2.5 GB', 'About 2.5 GB, SD card fine'),
          ('Your game', 'NHL Hitz 2003, original Xbox, USA: .iso, .xiso or the extracted disc folder', 'Same', 'Same'),
          ('Controller', 'Any pad, or keyboard', 'Any pad, or keyboard', 'Built in')]), id='need') +
  sec(headline('Setup', 'What the app does', 'No game files come with Rinkmastered. Everything is taken from your disc, on your machine.') +
      '<div class="flow"><div><b>Your disc</b><span>Pick the image or folder.</span></div>'
      '<div><b>Check</b><span>File names, sizes and the game\'s executable are verified against the supported release.</span></div>'
      '<div><b>Import</b><span>The game\'s files are copied into your install folder.</span></div>'
      '<div><b>Steam</b><span>Optional: a shortcut with artwork, in Game Mode too.</span></div>'
      '<div><b>Play</b><span>The first launch builds its menu patches and shader cache.</span></div></div>', alt=True, id='how') +
  sec('<div class="cols2"><div id="win">' + headline('Windows', 'On Windows') +
      '<div class="steps" style="grid-template-columns:1fr 1fr">'
      '<div class="step"><h3>Download</h3><p>Rinkmastered.exe is the whole app. No installer.</p></div>'
      '<div class="step"><h3>Pick</h3><p>Your disc image and a folder for the game (not Program Files).</p></div>'
      '<div class="step"><h3>Set up</h3><p>A minute or two.</p></div>'
      '<div class="step"><h3>Play</h3><p>From the app, or Add to Steam.</p></div></div></div>'
      '<div id="deck">' + headline('Steam Deck · Linux', 'On a Steam Deck') +
      '<div class="steps" style="grid-template-columns:1fr 1fr">'
      '<div class="step"><h3>Desktop Mode</h3><p>Download the AppImage. Properties › tick "Is executable", then open it.</p></div>'
      '<div class="step"><h3>Pick</h3><p>Your disc image (the SD card is fine) and any .hitzmod files.</p></div>'
      '<div class="step"><h3>Add to Steam</h3><p>The app closes and restarts Steam for you.</p></div>'
      '<div class="step"><h3>Game Mode</h3><p>NHL Hitz 2003 Rinkmastered is in your library. Mods switch in game.</p></div></div></div></div>') +
  sec(headline('Your files', 'Where things live', 'One folder, chosen by you. No sandbox, nothing hidden: back it up by copying it.') +
      '<div class="cols2"><div class="tree">&lt;your folder&gt;/\n  Rinkmastered.exe     <i>the app (AppImage on Linux)</i>\n  game/                <i>the game program</i>\n    game_files/        <i>imported from your disc</i>\n  NHLHitz2003/\n    settings.ini       <i>your settings</i>\n    SaveData/          <i>seasons, franchise, records</i>\n    mods/              <i>plain folders and .hitzmod files</i>\n    last_run.log       <i>what to send with a bug report</i></div>'
      '<div><p>Mods are ordinary folders: open one, change it, launch the game, see the change. The Studio, the app and the game all use the same <code>mods</code> folder.</p>'
      '<p>The app remembers where you installed in <code>%LOCALAPPDATA%\\Rinkmastered</code> on Windows and <code>~/.local/share/Rinkmastered</code> on Linux.</p></div></div>', alt=True, id='where') +
  sec(headline('Updates', 'Staying current') +
      '<p style="max-width:780px;color:#c5d0de">The app checks for a new version, verifies its signature and replaces itself, then refreshes the game program. Your saves, settings, mods and imported game files are never touched. Repair re-checks the install; Uninstall keeps your saves unless you ask.</p>') +
  sec(headline('Troubleshooting', 'If something goes wrong') + qa([
      ('The app says my disc is not supported.', 'Rinkmastered supports the USA release of NHL Hitz 2003 for the original Xbox. Other regions and the GameCube or PlayStation 2 versions will not pass the check.'),
      ('Nothing happens when I open the AppImage on my Deck.', 'In Desktop Mode, right-click it, open Properties › Permissions and tick "Is executable". Opening it once from Desktop Mode is all that is needed.'),
      ('The game is not in Game Mode after Add to Steam.', 'Steam reads shortcuts when it starts. The app restarts Steam for you; if Steam was not running, start it once.'),
      ('My controller does nothing.', 'Make sure it works in Steam or your system first. Pads can be plugged in during play. Rinkmastered Options › Controllers shows what the game sees.'),
      ('A mod does not show in the Mods page.', 'It needs to be in the mods folder, as a folder with a mod.ini or a .hitzmod file. The game unpacks new packages when it starts.'),
      ('Reporting a bug.', 'Include last_run.log from the NHLHitz2003 folder; it holds everything from the last session.')]), alt=True, id='help'))

# ---------------------------------------------------------------- Releases
R = [
 ('1.0', 'In development', 'now', 'The first release. Everything on this site, set up from your own disc in one app.',
  ['Widescreen and up to 5× resolution', '3 on 3 for six players', 'Autosave everywhere', 'Rinkmastered Options in game', 'The Mod Studio', 'Windows, Linux and Steam Deck'],
  [('Added', ['Rinkmastered app: setup from your disc, play, mods, Add to Steam, the Studio, signed updates',
              'Native Linux and Steam Deck build (in testing)',
              'Title screen: the Rinkmastered line; mods can bring their own picture, logo and placement',
              'Choose Season and Choose Tourney list, load and delete saves on one screen',
              'Extra teams in seasons, playoffs and tourneys',
              'Announcer calls for a mod\'s players and teams',
              'Live ice wear and Contact reflections']),
   ('Changed', ['Renamed to Rinkmastered', 'Widescreen and render scale default to Auto; 21:9 dropped', 'Main menu help laid out as a page']),
   ('Fixed', ['Seasons saved after leaving could not be loaded', 'The referee sliding away at faceoffs', 'A crash starting a season with a modded league'])]),
 ('Dec 6 – 12', 'Development log', 'past', 'Franchise autosave, wide menus on every arc-backdrop screen, the team-centred Studio.',
  ['Wide menus everywhere', 'Franchise autosave', 'Studio redesign'],
  [('Added', ['Wide menus on every screen with the arc backdrop', 'Franchise saves and loads by itself', 'The title screen takes any face button',
              'Goalie masks and modern goalie kits in the Studio', 'Numbers on the sleeves']),
   ('Changed', ['The Studio is organised around teams: Overview, Players, Logo, Uniforms'])]),
 ('Dec 1 – 3', 'Development log', 'past', 'Saves without screens, modern controls and the Studio\'s uniform editor.',
  ['Autosave', 'Modern button glyphs', 'Remapping', 'Uniform editor in 3D'],
  [('Added', ['Autosave for settings, seasons and tourneys, with a disk icon', 'Reset progress in Options; skip trivia',
              'Modern button glyphs everywhere', 'Controls screen with per-pad remapping', 'HUD at the screen edges',
              'Rinkmastered Options with Original / Enhanced presets', '3 on 3 for six players by default',
              'SDL3 controllers: up to eight, any kind', 'Uniform editor with a 3D view; .hitzmod packages; the in-game Mods page']),
   ('Removed', ['Memory card screens and SAVE entries', 'The pre-match Xbox controller card'])]),
 ('Nov 29', 'Development log', 'past', 'The recompiled game with widescreen, fast boot and the first effects.',
  ['Widescreen Hor+', 'Fast boot', 'Ambient occlusion', 'Ice sheen and scratches'],
  [('Added', ['Widescreen Hor+ with wide render targets', 'Fast boot', 'Render scale and smart display defaults',
              'Ambient occlusion, arena haze, low bloom', 'Ice sheen and skate scratches', 'Mod loader; the first Studio']),
   ('Fixed', ['Dead controllers on warm starts'])]),
]
def release_html():
    out = []
    for ver, date, st, lead, hl, groups in R:
        notes = ''.join('<h3 style="font-size:20px;margin-top:14px">%s</h3><ul>%s</ul>' % (g, ''.join('<li>%s</li>' % i for i in items)) for g, items in groups)
        out.append('<article class="release reveal"><header><h2>%s</h2><span class="status%s">%s</span><span class="when-tag">%s</span></header>'
                   '<p>%s</p><div class="hl">%s</div><details%s><summary>Full notes</summary>%s</details></article>' % (
                   ver, '' if st == 'now' else ' past', 'Coming' if st == 'now' else 'Built', date, lead,
                   ''.join('<span>%s</span>' % h for h in hl), ' open' if st == 'now' else '', notes))
    return ''.join(out)
PAGES['releases.html'] = ('Releases', 'Release notes for NHL Hitz Rinkmastered.',
  hero('Releases', 'Release<br>notes.', 'What changed in each version, and the development log on the way to 1.0. The app tells you when a new version is out and updates itself.') +
  sec(release_html()))

for name, (title, desc, body) in PAGES.items():
    with open(os.path.join(HERE, name), 'w', encoding='utf-8', newline='\n') as f:
        f.write(HEAD.format(title=title, desc=desc) + body + FOOT)
    print('wrote', name)
