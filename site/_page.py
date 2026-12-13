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
<link href="https://fonts.googleapis.com/css2?family=Anton&family=Russo+One&family=Barlow+Condensed:ital,wght@0,600;0,700;0,800;1,600;1,700;1,800&family=Inter:wght@400;500;600;700&family=Graduate&family=VT323&family=Bebas+Neue&family=Bungee&display=swap" rel="stylesheet">
<link rel="stylesheet" href="assets/site.css">
<link rel="stylesheet" href="assets/theme-overtime.css">
<link rel="stylesheet" href="assets/theme-rink.css">
<link rel="stylesheet" href="assets/theme-arcade.css">
<link rel="stylesheet" href="assets/theme-broadcast.css">
<script>/* theme before first paint: ?theme=overtime|rink|arcade|broadcast|clean, then the last pick, then overtime */
(function(){{var q=(location.search.match(/theme=(\\w+)/)||[])[1],t=q||localStorage.getItem('rm-theme')||'overtime';
if(q)localStorage.setItem('rm-theme',q);document.documentElement.setAttribute('data-theme',t);}})();</script>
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

PAGES = {}
PAGES['visuals.html'] = ('Visuals', 'Widescreen, high resolution and a post-processing suite built on the original art.',
  hero('Visuals', 'Wide. Sharp.<br>Still Hitz.', 'Every visual change keeps the original art and is a setting of its own. The Enhanced preset turns them on; Original turns them all off.',
       [('wide', 'Widescreen'), ('res', 'Resolution'), ('post', 'Post suite'), ('ice', 'The ice'), ('table', 'Every setting')]) +
  sec(feature('Widescreen', 'Hor+, the right way', 'Matches see more of the rink to the sides instead of cropping the top and bottom. The crowd is drawn out to the new edges, the HUD moves out with the screen, and the menus spread across it too.',
      ['16:9 and 16:10, or Auto for the widest that fits your screen', 'Team boxes and boost meters at the screen edges; the clock stays centred',
       'Menus with the arc backdrop go wide; the rest stay 4:3 rather than stretch', 'The title screen fills the screen (and mods can replace it)'],
      '<div class="stack">' + compare('rink', 'Same frame, Original against widescreen: the rink keeps its height and gains the sides.') + compare('menu', 'The main menu: the backdrop runs to the edges.') + '</div>', id='wide')) +
  sec(feature('Resolution', 'Up to 5× the pixels', 'The game drew 480 lines on an Xbox. Rinkmastered renders at a multiple of that, with the textures filtered properly.',
      ['Render scale Auto: your screen\'s lines, up to 1080 (2.25×)', '1× to 5× for big screens and supersampling',
       'MSAA anti-aliasing and up to 16× anisotropic filtering', 'FXAA and a light sharpen on the final picture', 'Frame rate cap and VSync options'],
      compare('goalie', 'A goalie close-up: 640×480 against 1080p with anti-aliasing and ambient occlusion.'), flip=True, id='res'), alt=True) +
  sec(feature('Post suite', 'Light the arena', 'A set of 3D effects applied before the HUD, tuned to sit inside the 2003 look rather than over it.',
      ['Ambient occlusion: contact shadows under skaters, on the boards and in the crowd', 'Arena haze in the lights over the rink',
       'A low bloom on the brightest lights', 'Colour, kept close to the original grade'],
      compare('crowd', 'The arena from above: haze over the stands, sharper crowd and boards, and the wider view.'), id='post')) +
  sec(feature('The ice', 'Ice that lives', 'The ice was a flat white sheet. Now it reacts to the game.',
      ['Ice sheen: glints of the arena\'s light banks', 'Soft reflections of the players, from sharp to contact shadows',
       'Ice scratches: a web of skate marks that builds through the game', 'Ice wear: fresh cuts behind every skate, snow from hard stops, scuffed creases',
       'Fresh ice again at every intermission'],
      compare('zone', 'Same frame of play: sheen, reflections and scratches on the ice.'), flip=True, id='ice'), alt=True) +
  sec('<div class="head"><div><span class="kicker">Reference</span><h2>Every setting</h2></div><p class="muted" style="max-width:420px">All in Rinkmastered Options, in game. Change one and the preset shows Custom.</p></div>' +
      table([('Widescreen', 'Off, Auto, 16:9 or 16:10', 'Auto'), ('Wide menus', 'Menus spread across a wide screen', ON),
             ('HUD at edges', 'Team boxes and meters at the screen edges', ON), ('Render scale', 'Auto (up to 1080 lines) or 1× to 5×', 'Auto'),
             ('Anti-aliasing', 'MSAA 2× / 4× / 8×', '2×'), ('Texture filtering', 'Anisotropic 2× to 16×', '2×'),
             ('Smooth edges', 'FXAA on the final picture', ON), ('Sharpening', 'Low, medium or high, after FXAA', 'Low'),
             ('Ambient occlusion', 'Contact shadows, two strengths', ON), ('Bloom', 'A low glow on the brightest lights', OFF),
             ('Arena haze', 'Light haze over the rink', ON), ('Ice sheen', 'Glints of the light banks', ON),
             ('Reflections', 'Sharp, soft, softer or contact', 'Contact'), ('Ice scratches', 'Skate marks that build up', ON),
             ('Ice wear', 'Live cuts, snow and scuffs', ON), ('Sleeve numbers', 'Numbers on the arms, for mods that set them', ON),
             ('Fast boot', 'Skips or speeds up the logo movies', ON)]), id='table'))

PAGES['gameplay.html'] = ('Gameplay', '3 on 3 for six players, seasons that save themselves, and the original game underneath.',
  hero('Gameplay', 'Six players.<br>Zero save screens.', 'The physics, AI and rules are the 2003 game\'s. What changed is everything around a match.',
       [('six', '3 on 3 for six'), ('saves', 'Autosave'), ('seasons', 'Seasons'), ('teams', 'More teams')]) +
  sec(feature('Couch play', '3 on 3, six humans', 'Hitz was always 3 on 3. Now every skater can be a person: up to six pads at once, with the rings, icons and pause screens to match.',
      ['Player rings, icons and boost bars for pads 5 and 6', 'Pause screens for every pad', 'Mini games stay at four players, as designed', 'One setting goes back to the original four'],
      panel('3<br>vs<br>3'), id='six')) +
  sec(feature('Saves', 'It just saves', 'No more memory card screens. Settings, seasons, tourneys and franchise save by themselves, with a small disk icon when they do.',
      ['Settings after every match and when you leave Options', 'Seasons and tourneys after each match and when you leave them',
       'Franchise loads by itself and saves after every match', 'Reset progress from the Options menu', 'Optional: skip the trivia screen'],
      panel('Auto<br>save'), flip=True, id='saves'), alt=True) +
  sec(feature('Seasons and tourneys', 'Pick up where you left off', 'Choose Season and Choose Tourney list your saves right on the screen, the same way Choose Franchise does.',
      ['Each save by name and the day it was last played', 'Load straight into Season or Tourney Central', 'Delete with one button, confirmed by the game\'s own prompt'],
      panel('Season A<br><span style="font-size:24px;color:var(--muted)">Dec 12</span>'), id='seasons')) +
  sec(feature('Teams', 'Room for more teams', 'Mods can add teams beyond the original thirty, with their own arenas, names and crowds.',
      ['Extra teams in exhibition with full arenas', 'Swap them into a season from Choose User Teams', 'Seed them in playoffs and tourneys', 'Franchise keeps its tour'],
      panel('30<span style="color:var(--heat)">+</span>'), flip=True, id='teams'), alt=True))

PAGES['controls.html'] = ('Controls', 'Modern controllers, modern button glyphs, rumble and remapping.',
  hero('Controls', 'Plug in.<br>Play.', 'Rinkmastered talks to your controllers directly. No more Xbox buttons on screen, no more unplugging to fix pad order.',
       [('pads', 'Controllers'), ('glyphs', 'Button glyphs'), ('remap', 'Remapping')]) +
  sec(feature('Controllers', 'Any pad, any time', 'Up to eight controllers of any kind, including Steam Input on a Steam Deck.',
      ['Xbox, PlayStation, Switch and generic pads', 'Plug in and out during play', 'Rumble passed through to your pad', 'Back opens Rinkmastered Options anywhere'],
      panel('8<br><span style="font-size:24px;color:var(--muted)">pads</span>'), id='pads')) +
  sec(feature('On screen', 'Buttons you actually have', 'The Duke\'s black and white buttons are gone. Every prompt, help page and tutorial shows modern buttons, drawn in the game\'s own gem style.',
      ['A B X Y, LB / RB and LT / RT', 'The View button for Rinkmastered Options', 'Any face button starts from the title screen', 'The pre-match controller card becomes a clean fade'],
      panel('A&nbsp;B<br>X&nbsp;Y'), flip=True, id='glyphs'), alt=True) +
  sec(feature('Remapping', 'Your layout', 'A controls screen in Options, the pause menu and Rinkmastered Options, in the game\'s own style.',
      ['Swap any buttons, per pad', 'Vibration on or off, per pad', 'Apply one layout to every pad', 'Only applied during play, so menus stay predictable'],
      panel('Remap'), id='remap')))

PAGES['mods.html'] = ('Mods', 'What Rinkmastered mods can change, and the Studio that makes them.',
  hero('Mods', 'Your league.<br>Your rules.', 'Rinkmastered comes with the Studio, a full editor for the game\'s teams, players and art. Mods are plain folders, packed as .hitzmod files to share, and switched on from the game\'s own menu.',
       [('studio', 'The Studio'), ('teams', 'Teams and players'), ('looks', 'Logos and uniforms'), ('title', 'Title screen'), ('voice', 'Announcer'), ('play', 'Playing mods')]) +
  sec('<div class="legal">This site does not host, link or name any mod. Mods are made and shared by their authors. Respect the rights of the teams, leagues and players you depict.</div>') +
  sec(feature('The Studio', 'A real editor', 'Open the Studio from the Rinkmastered app, or on its own. Pick a team and work through its tabs; every save is checked against the game\'s limits.',
      ['Team-centred: Overview, Players, Logo, Uniforms, Commentator', 'A live 3D view of your uniform on the game\'s own skater model',
       'Exported as a .hitzmod package in one click', 'Mods stay plain folders: edit them, launch, see the change'],
      panel('Studio'), id='studio')) +
  sec(feature('Teams and players', 'Rosters, ratings, lines', 'Edit every team\'s name, city, abbreviation and arena, and every player\'s ratings, size, number and portrait.',
      ['Import rosters from today\'s league data, with ratings shaped to Hitz\'s balance', 'Dials for speed, skill and team spread',
       'Starting lines written for the game', 'Add teams beyond the original thirty'],
      panel('Rosters'), flip=True, id='teams'), alt=True) +
  sec(feature('Logos and uniforms', 'Look the part', 'New logos and uniforms drawn at the game\'s own texture density, so they sit right next to the original art.',
      ['3D logos, centre ice, pennants', 'Uniform templates, stripes and colours with a draggable flat sheet',
       'Numbers and names on the back from TrueType fonts, numbers on the sleeves', 'Modern goalie pads, blockers and masks'],
      panel('Uniforms'), id='looks')) +
  sec(feature('Title screen', 'Make an entrance', 'The title screen editor places everything on a 16:9 canvas with 16:10 and 4:3 guides.',
      ['Your own full-screen picture', 'Your own Hitz logo, moved and scaled, the fire following', 'Your own line under the logo, text or picture', 'Logo, puck and fire on or off'],
      panel('Title'), flip=True, id='title'), alt=True) +
  sec(feature('Announcer', 'Names he can call', 'Give new players their play-by-play calls, recorded by you or made with a voice model you own. The game builds them into its announcer bank at start-up.',
      ['Every call context for each player, next to the game\'s own take', 'Calls for renamed and new teams', 'Whole-roster jobs for the missing calls'],
      panel('On the call'), id='voice')) +
  sec(feature('Playing mods', 'On and off in game', 'Put a .hitzmod in the mods folder, or add it in the Rinkmastered app. Choose it in Rinkmastered Options > Mods; the game restarts with it.',
      ['Each mod keeps its own saves', 'None (original) is always first', 'The mod\'s author, version and description in the menu'],
      panel('Mods...'), flip=True, id='play'), alt=True))

PAGES['install.html'] = ('Install', 'Set up Rinkmastered on Windows, Linux and Steam Deck.',
  hero('Install', 'Ready in<br>minutes.', 'The Rinkmastered app sets up the game from your own disc image, adds it to Steam, manages mods and opens the Studio.',
       [('need', 'What you need'), ('win', 'Windows'), ('deck', 'Steam Deck and Linux'), ('mods', 'Mods'), ('update', 'Updates')]) +
  sec('<div class="head"><div><span class="kicker">Before you start</span><h2>What you need</h2></div></div>'
      '<div class="grid"><div class="card"><h3>Your disc image</h3><p>NHL Hitz 2003 for the original Xbox (USA), as an .iso or an extracted folder. Rinkmastered checks it before setting up.</p></div>'
      '<div class="card"><h3>A PC or a Deck</h3><p>Windows 10 or 11, or a 64-bit Linux with Vulkan, including SteamOS and Bazzite. About 2.5 GB free.</p></div>'
      '<div class="card"><h3>A controller</h3><p>Any pad your system knows. Keyboard works too.</p></div></div>', id='need') +
  sec('<div class="head"><div><span class="kicker">Windows</span><h2>On Windows</h2></div></div><div class="steps">'
      '<div class="step"><h3>Download</h3><p>Get Rinkmastered.exe. No installer: it is the whole app.</p></div>'
      '<div class="step"><h3>Pick your disc</h3><p>Choose your disc image and a folder for the game (not Program Files).</p></div>'
      '<div class="step"><h3>Set up</h3><p>The app checks the image and copies the game\'s files. A minute or two.</p></div>'
      '<div class="step"><h3>Play</h3><p>Play from the app, or add it to Steam.</p></div></div>', alt=True, id='win') +
  sec('<div class="head"><div><span class="kicker">Steam Deck · Linux</span><h2>On a Steam Deck</h2></div><p class="muted" style="max-width:420px">Desktop Mode once, then Game Mode forever.</p></div><div class="steps">'
      '<div class="step"><h3>Desktop Mode</h3><p>Download Rinkmastered.AppImage. In its properties, tick "Is executable", then open it.</p></div>'
      '<div class="step"><h3>Disc and mods</h3><p>Pick your disc image (the SD card is fine) and any .hitzmod files.</p></div>'
      '<div class="step"><h3>Set up and add</h3><p>Set up, then Add to Steam. The app restarts Steam for you.</p></div>'
      '<div class="step"><h3>Game Mode</h3><p>NHL Hitz 2003 Rinkmastered is in your library, with artwork.</p></div></div>', id='deck') +
  sec(feature('Mods', 'Plain folders', 'Everything lives in the one folder you chose: the game, your saves, your mods. Nothing hides in a sandbox.',
      ['Add a .hitzmod from the app, or drop it into mods/', 'Open the mods folder from the app', 'Choose the active mod in game: Rinkmastered Options > Mods'],
      panel('mods/'), id='mods'), alt=True) +
  sec(feature('Updates', 'Stays current', 'The app checks for a new version, verifies its signature, and updates itself. Your saves, settings and mods are kept.',
      ['Signed releases only', 'Repair from the app re-checks the game files', 'Uninstall keeps your saves unless you ask'],
      panel('Update'), flip=True, id='update')))

for name, (title, desc, body) in PAGES.items():
    with open(os.path.join(HERE, name), 'w', encoding='utf-8', newline='\n') as f:
        f.write(HEAD.format(title=title, desc=desc) + body + FOOT)
    print('wrote', name)
