# Writes the detail pages from their bodies below, inside the shared page shell.
# Run: python site/_page.py   (plain static HTML out; nothing else is needed to serve the site)
import os
# The Mods page's video of the NHL mod: its YouTube address. Its cover is media/mod_video.webp (replace both together).
SHOWCASE = 'https://youtu.be/j8xLn8G907I'
HERE = os.path.dirname(os.path.abspath(__file__))
HEAD = '''<!DOCTYPE html>
<html lang="en" data-theme="frost">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{title} · NHL Hitz 2003 Rinkmastered, a fan remaster</title>
<meta name="description" content="{desc} A free, unofficial fan project.">
<meta property="og:type" content="website">
<meta property="og:site_name" content="NHL Hitz 2003 Rinkmastered, a fan remaster">
<meta property="og:title" content="{title} · NHL Hitz 2003 Rinkmastered">
<meta property="og:description" content="{desc} A free, unofficial fan project.">
<meta property="og:image" content="https://rinkmastered.net/media/hero_poster.webp">
<link rel="preconnect" href="https://fonts.googleapis.com">
<link rel="preconnect" href="https://fonts.gstatic.com" crossorigin>
<link href="https://fonts.googleapis.com/css2?family=Big+Shoulders+Display:wght@700;800;900&family=Barlow+Condensed:ital,wght@0,600;0,700;0,800;1,600;1,700;1,800&family=Inter:wght@400;500;600;700&display=swap" rel="stylesheet">
<link rel="stylesheet" href="assets/site.css">
<link rel="stylesheet" href="assets/theme-frost.css">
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
    t = ''.join('<a href="%s">%s</a>' % (a if '.html' in a else '#' + a, b) for a, b in toc)
    return ('<div class="page-hero"><div class="wrap"><span class="kicker">%s</span><h1 class="chrome">%s</h1>'
            '<p class="lead">%s</p>%s</div></div>') % (kicker, title, lead, ('<div class="toc">%s</div>' % t) if t else '')
def compare(shot, cap):
    return ('<div><div class="compare"><img class="after" src="media/%s_after.webp" alt="Rinkmastered" loading="lazy">'
            '<img class="before" src="media/%s_before.webp" alt="Original" loading="lazy"><div class="handle"></div>'
            '<span class="tag l">Original</span><span class="tag r">Rinkmastered</span>'
            '<input type="range" min="0" max="100" value="50" aria-label="Move to compare"></div>'
            '<p class="compare-cap">%s</p></div>') % (shot, shot, cap)
def table(rows):
    body = ''.join('<tr><td>%s</td><td>%s</td><td>%s</td></tr>' % r for r in rows)
    return '<table class="spec settings"><tr><th>Setting</th><th>What it does</th><th>Enhanced</th></tr>%s</table>' % body
ON, OFF = '<span class="pill on">On</span>', '<span class="pill">Off</span>'
def feature(kicker, title, text, items, side, flip=False, id=''):
    li = ''.join('<li>%s</li>' % i for i in items)
    return ('<div class="feature reveal%s"%s><div><span class="kicker">%s</span><h2 style="margin-top:12px">%s</h2>'
            '<p class="lead" style="margin-top:16px">%s</p><ul>%s</ul></div>%s</div>') % (
            ' flip' if flip else '', (' id="%s"' % id) if id else '', kicker, title, text, li, side)
def sec(inner, alt=False, id=''):
    return '<section%s%s><div class="wrap">%s</div></section>' % (' class="alt"' if alt else '', (' id="%s"' % id) if id else '', inner)

# Pictures: media/<name>.webp. Sizes are given in the markup, so the page does not jump while they load.
def size(name):
    if name.startswith('app_'):
        return 1200, 771
    if name.startswith('jersey_'):
        return 300, 484
    if name in ('options', 'customize', 'controllers', 'mod_ingame'):
        return 1152, 648
    return {'own_mod': (1030, 579)}.get(name, (1600, 900))
def pic(name, alt):
    """A picture that opens full size."""
    return '<a class="zoom" href="media/%s.webp"><img src="media/%s.webp" alt="%s" width="%d" height="%d" loading="lazy"></a>' % ((name, name, alt) + size(name))
def shot(name, cap):
    return '<figure class="shot">%s<figcaption>%s</figcaption></figure>' % (pic(name, cap), cap)
def walk(steps, plain=False):
    """Steps or tools, (title, text, picture, what the picture shows) each. site.js turns the list into a viewer: the titles
    on one side, one picture on the other, so its height stays that of one picture. plain: no numbers."""
    return '<ol class="walk%s">%s</ol>' % (' plain' if plain else '', ''.join(
        '<li><div><h3>%s</h3><p>%s</p></div>%s</li>' % (t, x, pic(n, alt)) for t, x, n, alt in steps))
def tabs(label, panels):
    """Panels behind a switch, (id, name, content) each; #id opens one. Without script they follow each other."""
    return ('<div class="tabs" data-tabs><div class="tab-bar" role="group" aria-label="%s" hidden>%s</div>%s</div>') % (
        label, ''.join('<button data-tab="%s">%s</button>' % (i, n) for i, n, c in panels),
        ''.join('<div class="tab-panel" id="%s">%s</div>' % (i, c) for i, n, c in panels))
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
def grid_table(head, rows, plain=()):
    """A wide table. On a phone each row stacks, and a cell carries its column's name (not the first, nor those in plain)."""
    th = ''.join('<th>%s</th>' % h for h in head)
    td = lambda i, c: '<td%s>%s</td>' % ('' if i == 0 or i in plain else ' data-label="%s"' % head[i], c)
    return '<table class="spec wide"><tr>%s</tr>%s</table>' % (th, ''.join('<tr>%s</tr>' % ''.join(td(i, c) for i, c in enumerate(r)) for r in rows))
def headline(kicker, title, note=''):
    return '<div class="head"><div><span class="kicker">%s</span><h2>%s</h2></div>%s</div>' % (
        kicker, title, ('<p class="muted" style="max-width:440px">%s</p>' % note) if note else '')
def qa(items):
    return '<div class="qa">%s</div>' % ''.join('<details><summary>%s</summary><p>%s</p></details>' % i for i in items)

PAGES = {}

# ---------------------------------------------------------------- Visuals
PAGES['visuals.html'] = ('Visuals', 'NHL Hitz 2003 in widescreen, at your screen\'s resolution, with new light and ice around the original art.',
  hero('Visuals', 'Wide. Sharp.<br>Still Hitz.', 'The players, rinks and menus are the 2003 game\'s own art. What is new is how much of it you see, how sharply, and the light and ice around it. Enhanced is on from the first launch; Original turns all of it off.',
       [('wide', 'Widescreen'), ('res', 'Resolution'), ('post', 'Arena and ice'), ('change', 'Changing it'), ('table', 'Every setting')]) +
  sec(feature('Widescreen', 'More rink, not less', 'A match shows more of the ice to the left and right. Nothing is cut off the top or bottom, and nothing is stretched.',
      ['16:9 and 16:10, picked for your screen by itself', 'The crowd and boards are drawn out to the new edges',
       'Scores and boost meters sit at the sides of the screen, the clock stays in the middle',
       'The main menu and the screens that share its backdrop fill the screen; the rest keep their 4:3 shape'],
      '<div class="stack">' + compare('rink', 'The same moment of play. The rink keeps its height and gains the sides.') + compare('menu', 'The main menu, out to the edges.') + '</div>', id='wide')) +
  sec(headline('Resolution', 'Up to 5× the detail', 'The original drew 480 lines. Rinkmastered draws the same scene again at a multiple of that, with smoother edges and clearer ice in the distance.') +
      band([('480', 'lines in the original'), ('1080', 'lines with Auto, on a 1080p or larger screen'), ('2400', 'lines at most'), ('60', 'frames a second, as in 2003')]) +
      compare('closeup', 'A close-up after a goal. The face, crest and stitching were always in the art; now you can see them.'), alt=True, id='res') +
  sec(headline('Arena and ice', 'Light the building', 'Each of these is a setting of its own, tuned to sit inside the 2003 look.') +
      '<div class="stack">' + compare('faceoff', 'An opening face-off. Players and boards reflect in the ice.') +
      compare('ice', 'A later face-off, from above. The ice carries the marks of the game so far.') + '</div>' +
      fx([('Reflections', 'Players and boards mirrored in the ice. Modern, the usual choice, is sharp at the skates and fades with distance.', ['Sharp', 'Soft', 'Softer', 'Realistic', 'Modern']),
          ('Ice wear', 'Skates cut the ice as they go, hard stops throw snow, and the creases scuff up. Fresh ice at each intermission.', ['Off', 'On']),
          ('Ice scratches', 'A web of old skate marks that builds over a period.', ['Off', 'On']),
          ('Ice sheen', 'The arena lights glint on the ice as the camera moves.', ['Off', 'On']),
          ('Ambient occlusion', 'Soft shadows where things meet: under skates, along the boards, through the crowd.', ['Off', 'Low', 'High']),
          ('Arena haze', 'A faint haze over the far stands and rafters.', ['Off', 'On']),
          ('Bloom', 'A soft glow on the goal light and the arena lights. Off unless you want it.', ['Off', 'Low']),
          ('Color', 'The original colours, or slightly richer ones.', ['Original', 'Vivid'])]), id='post') +
  sec(duo('Changing it', 'All of it, in the game',
          '<p>Press Back (View) on the controller, or F1, to open Rinkmastered Options. Changes show right away behind the menu.</p>'
          '<p><b>Presentation</b> switches between Original, the 2003 picture at its own resolution, and Enhanced. <b>Quality: Low</b> is the lighter version of Enhanced for weaker graphics cards. <b>Customize</b> has every setting by itself.</p>',
          '<div class="stack">' + shot('options', 'Rinkmastered Options, over the main menu.') + shot('customize', 'Customize: every display and graphics setting.') + '</div>'), alt=True, id='change') +
  sec(headline('Reference', 'Every setting', 'The last column is what Enhanced uses. Change one of the picture settings and Presentation shows Custom.') +
      table([('Render scale', 'Auto (your screen, up to 1080 lines), or 1× to 5× the original', 'Auto'),
             ('Widescreen', 'Off, Auto, 16:9 or 16:10', 'Auto'),
             ('HUD at edges', 'Scores and boost meters at the sides of a wide screen', ON),
             ('Frame rate', 'A cap from 30 to 240, or none; 60 is the original', '60'),
             ('Fullscreen, VSync, stretch image', 'How the picture sits on your screen', 'Your choice'),
             ('Anti-aliasing', 'Smoother edges on players and the rink: 2×, 4× or 8×', '2×'),
             ('Texture filter', 'Clearer ice and boards at an angle: 2× to 16×', '2×'),
             ('Smooth edges', 'A light pass over leftover jagged edges (FXAA)', ON),
             ('Sharpening', 'Low, medium or high', 'Low'), ('Color', 'Original or Vivid', 'Original'),
             ('Ambient occlusion', 'Low or high', 'Low'), ('Bloom', 'A soft glow on the brightest lights', OFF),
             ('Arena haze', 'A faint haze over the stands', ON), ('Ice sheen', 'Glints of the arena lights', ON),
             ('Reflections', 'Sharp, Soft, Softer, Realistic or Modern', 'Modern'),
             ('Ice scratches', 'Old marks that build over a period', ON), ('Ice wear', 'Live cuts, snow and scuffs', ON),
             ('Sleeve numbers', 'Numbers on the arms, for mods that have them', ON),
             ('Player portraits', 'Player photos in their true shape; the 2003 game squeezed them', ON),
             ('Fast boot', 'Skips or speeds up the company logos at start-up', 'Skip'),
             ('Skip intro movie', 'Straight to the title screen', 'Your choice'), ('Skip trivia', 'No trivia question after a match', 'Your choice')]), id='table'))

# ---------------------------------------------------------------- Gameplay
PAGES['gameplay.html'] = ('Gameplay', '3 on 3 for six players, any modern controller, seasons that save themselves, and the original game underneath.',
  hero('Gameplay', 'Six players.<br>Zero save screens.', 'The skating, hitting, fighting, computer players and rules are the 2003 game\'s, untouched. What changed is everything around a match.',
       [('six', 'Six players'), ('pads', 'Controllers'), ('saves', 'Autosave'), ('seasons', 'Seasons'), ('teams', 'More teams')]) +
  sec(headline('Couch play', '3 on 3. Six humans.', 'Three a side, and every skater on the ice can be a person.') +
      '<div class="pics">' + shot('six_ice', 'Six players at the opening face-off. Each has a ring, a number and a boost bar in their own colour.') +
      shot('six_teams', 'Choose Teams with six controllers in: three a side.') + '</div>' +
      '<p class="note-line" style="margin-top:26px">Plug a controller in at any time and press a button to join. Mini games are still for up to four. There is no online play: this is a couch game, as it was in 2003.</p>', id='six') +
  sec(duo('Controllers', 'Your pad, your layout',
          '<p>Xbox, PlayStation, Switch and generic pads all work, up to eight connected at once. The buttons on screen are the ones on a modern pad: A B X Y, LB and RB, LT and RT.</p>'
          '<p>Swap any button on any pad, from Options, the pause menu or Rinkmastered Options. Your layout applies during play; menus keep their usual buttons.</p>',
          shot('controllers', 'The controllers screen, for each player.')), alt=True, id='pads') +
  sec(headline('Saves', 'It just saves', 'The memory card screens are gone. A small disk icon shows while the game saves.') +
      when([('After a match', 'Your settings, and the season or tourney you are playing.'), ('Leaving Options', 'Your settings, the moment you back out.'),
            ('Leaving a season', 'Saved on the way out to the main menu.'), ('Franchise', 'Loads by itself and saves after every match.'),
            ('Starting over', 'Reset Progress, in Options.')]), id='saves') +
  sec(duo('Seasons and tourneys', 'Pick up where you left off',
          '<p>Season and Tourney open on a list of your saves, by name and the day you last played. Pick one and you are in Season Central. X deletes one, after asking.</p>',
          shot('season_list', 'Your seasons, on the screen where you start one.'), flip=True), alt=True, id='seasons') +
  sec(headline('Teams', 'Room for more teams', 'The 2003 league had 30 teams. Mods can add more, with their own arenas, names and logos.') +
      grid_table(['Mode', 'Extra teams', 'How'], [
          ('Exhibition', 'Yes', 'Pick them like any other team, at home in their own arena'),
          ('Season', 'Yes, swapped in', 'On Choose User Teams, a new team takes another team\'s place, division and schedule'),
          ('Playoffs and tourney', 'Yes', 'They are among the teams you can pick from'),
          ('Franchise', 'No', 'The franchise tour keeps its own opponents, as designed')]), id='teams'))

# ---------------------------------------------------------------- Improvements (everything we changed)
# The list lives in site/improvements.md: "## key | Title | note" areas, "- new|better|fix|gone: text" lines.
import html as _html
def read_improvements(path=os.path.join(HERE, 'improvements.md')):
    areas = []
    for line in open(path, encoding='utf-8'):
        line = line.rstrip('\n')
        if line.startswith('## '):
            k, t, n = [p.strip() for p in line[3:].split('|', 2)]
            areas.append((k, t, n, []))
        elif line.startswith('- ') and areas:
            kind, text = line[2:].split(':', 1)
            areas[-1][3].append((kind.strip(), _html.escape(text.strip(), quote=False)))
    return areas
L = read_improvements()
KIND = {'new': 'New', 'better': 'Better', 'back': 'Back', 'fix': 'Fixed', 'gone': 'Gone'}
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
  hero('Improvements', 'Everything<br>we changed.', '<a href="visuals.html">Visuals</a>, <a href="gameplay.html">gameplay</a> and <a href="mods.html">mods</a> have their own pages. This is the whole list.') +
  sec(ledger_html(), id='all'))

# ---------------------------------------------------------------- Mods
JERSEYS = 'ANA BOS BUF CGY CAR CHI COL CBJ DAL DET EDM FLA LAK MIN MTL NSH NJD NYI NYR OTT PHI PIT SEA SJS STL TBL TOR UTA VAN VGK WSH WPG'.split()
def wall():
    return ('<div class="wall">%s</div>' % ''.join(
        '<img src="media/jersey_%s_home.webp" data-home="media/jersey_%s_home.webp" data-away="media/jersey_%s_away.webp" '
        'alt="%s" width="300" height="484" loading="lazy">' % (t, t, t, t) for t in JERSEYS))
PAGES['mods.html'] = ('Mods', 'The Studio, a full editor for the teams, players and art of NHL Hitz 2003, and what it can do.',
  hero('Mods', 'Your league.<br>Your rules.', 'The Studio is an editor for everything a Hitz fan would want to change. <span class="if-soon">It is coming after the game, as a free download inside the Rinkmastered app.</span><span class="if-out">It is a free, optional download inside the Rinkmastered app.</span>',
       [('studio', 'The Studio'), ('rosters', 'NHL rosters'), ('showcase', 'What it can do'), ('uniforms', 'Uniforms'), ('play', 'Add a mod'), ('make-a-mod.html', 'Make a mod')]) +
  sec(headline('The Studio<i class="soon if-soon">Coming soon</i>', 'Every tool in one place') +
      walk([
          ('Uniforms', 'Home, away and alternate, on the game\'s own skater, in 3D. Pick stripes, colours, crest, patches and fonts, drag things into place, and watch the skater change.', 'studio_uniforms_wpg', 'The uniform editor, with the 3D skater beside the flat sheet'),
          ('NHL rosters', 'Today\'s NHL in one go, every player rated from real stats and tracking data. You see who comes in and who goes out on every team before you save. <a href="#rosters">A closer look</a>', 'studio_rosters', 'Every team\'s changes on one page: who goes out and who comes in'),
          ('Players', 'Ratings, size, number, position, handedness and photo, with the real stats behind the numbers.', 'studio_players', 'A team\'s player list with one player open'),
          ('Faces', 'A 3D head from a headshot, or from a picture of your own. Turn it around and check it before you play.', 'studio_faces', 'The Faces tab: a 3D head made from a headshot'),
          ('Goalie gear', 'Modern pads, blockers, catchers and masks, coloured part by part.', 'studio_goalie', 'A goalie in the editor with modern gear')], plain=True) +
      '<p class="also"><b>And the rest of the game:</b> logos, the title screen, an intro movie, menu art and fonts, and the announcer\'s calls. <a href="make-a-mod.html#can">Everything you can change</a></p>', id='studio') +
  sec(headline('NHL rosters', 'Build the team you want', 'Fetch today\'s rosters, then make them yours. Nothing in your mod\'s rosters changes until you save, one team or the whole league.') +
      walk([
          ('Pick who plays', 'Eleven players dress. The rest of the roster is right below them, rated too. Choose someone and see both players side by side, with what the swap does to the team.', 'studio_swap', 'Montréal: Arber Xhekaj in, Chris Kreider out, compared side by side'),
          ('Bring back the big hitters', 'In 2003 nearly every team had a tough guy, so every team gets one here too. Go Old-school for more of them and bigger hits, Pure skill to pick on talent alone, or turn the dials yourself. The ratings on screen follow as you move them.', 'studio_dials', 'Edmonton in the Old-school style, with every rating\'s change marked'),
          ('See the real numbers', 'Open a player for the ratings next to the real season behind them: goals, hits, fights, ice time and top speed.', 'studio_player', 'Connor McDavid\'s ratings and NHL numbers')], plain=True), alt=True, id='rosters') +
  sec(headline('What it can do', 'The NHL, 2026-27', 'Made in the Studio by the author of Rinkmastered, to find out how far a mod can go.') +
      '<div class="legal" style="margin-bottom:32px"><b>This mod is not available to download, here or anywhere else.</b> It uses the names, logos and faces of the NHL, its teams and its players, which are not ours to give out. It is here to show what the tools can do.</div>'
      '<div class="show"><a class="video" href="' + SHOWCASE + '" aria-label="Play the video: gameplay with the 2026-27 mod"><img src="media/mod_video.webp" alt="" loading="lazy"><span>▶</span></a>' +
      band([('32', 'teams, on this season\'s rosters'), ('352', 'players, with their photos and ratings from real stats'),
            ('64', 'home and away uniforms'), ('2', 'new arenas, for Vegas and Seattle')]) + '</div>', id='showcase') +
  sec('<div class="wall-head"><div><span class="kicker">Uniforms</span><h2 style="margin-top:12px">All 32, home and away</h2></div>'
      '<div class="wall-tabs"><button data-side="home" aria-pressed="true">Home</button><button data-side="away" aria-pressed="false">Away</button></div></div>' + wall() +
      '<div class="pics">' + shot('studio_compare_wsh', 'Washington: the 2003 uniform beside the new one, in the Studio.') + shot('mod_jerseys', 'Choose Jerseys, in the game.') + '</div>', alt=True, id='uniforms') +
  sec(duo('Faces', 'You know who that is',
          '<p>Every player has their own head, made from their headshot in the Studio, with the same skin tone on the hands. These are all from the game, before the opening face-off.</p>',
          shot('mod_face_mcdavid', 'Connor McDavid, Edmonton.'), flip=True) +
      '<div class="pics three">' + shot('mod_face_crosby', 'Sidney Crosby, Pittsburgh. Visor included.') + shot('mod_face_ovechkin', 'Alex Ovechkin, Washington.') + shot('mod_face_matthews', 'Auston Matthews, Toronto.') + '</div>') +
  sec(headline('Sound and screens', 'Down to the title screen', 'The announcer calls all 352 players by name when they score, save, shoot and hit. They are AI speech, made with a private voice model on its owner\'s own account.') +
      '<div class="pics">' + shot('mod_title', 'The mod\'s title screen.') + shot('mod_menu', 'The main menu, with redrawn art and a new font.') + '</div>', alt=True) +
  sec(headline('Add a mod', 'Playing someone\'s mod', 'A mod comes as one .hitzmod file. This site does not host or link any; they come from the people who make them.') +
      walk([
          ('Add it', 'In the Rinkmastered app, open Mods and choose <b>Add a mod</b>, then pick the .hitzmod file. You can also drop it into the <code>mods</code> folder yourself.', 'app_mods_added', 'The app\'s Mods page after adding a mod called My League'),
          ('Switch it on', 'Press <b>Use this</b>. One mod is active at a time, and Original Game is always in the list.', 'app_mods_active', 'My League is now the active mod'),
          ('Play', 'The Play page names the mod you are about to start. Each mod keeps its own seasons and saves, so nothing you have played is touched.', 'app_play_mod', 'The Play page, ready to start My League'),
          ('Or switch in the game', 'Press Back (View) on the main menu, or F1, and open <b>Mods</b>. The game restarts with the one you pick. If a mod brings its own title screen, menu art or intro movie, you can turn those off here.', 'mod_ingame', 'The Mods page inside the game')]), id='play') +
  sec('<a class="banner" href="make-a-mod.html"><img src="media/own_game.webp" alt="" width="1600" height="900" loading="lazy">'
      '<div><span class="kicker">Make a mod</span><h2>Your first team</h2><p>The Riverside Otters do not exist. See how they got into the game, in six steps.</p><span class="btn">Make a mod</span></div></a>', alt=True, id='make'))
PAGES['make-a-mod.html'] = ('Make a mod', 'Make your own team for NHL Hitz 2003 in the Studio, in six steps, and everything a mod can change.',
  hero('Mods', 'Make a mod.', 'The Riverside Otters do not exist. Here is how they got into the game.', [('steps', 'Your first team'), ('can', 'Everything you can change'), ('mods.html', 'Back to Mods')]) +
  sec(headline('Six steps', 'Your first team') +
      walk([
          ('Get the Studio', '<span class="if-soon">Not out yet. When it is, open Studio in the app and download it.</span><span class="if-out">In the app, open Studio and download it.</span> It is 123 MB on Windows and 191 MB on Linux, and you only need it to make mods.', 'app_studio_get', 'The Studio page in the app'),
          ('Start a mod and name a team', 'Open the Studio and press <b>New</b>, top right. Pick a team to replace, then type its city, name and arena.', 'own_team', 'The team page, now the Riverside Otters'),
          ('Give it a logo', 'On the Logo tab choose <b>Use my own</b> and pick a picture with a transparent background. The Studio makes the 3D logo, the menu tile and centre ice from it.', 'own_logo', 'The Otters\' logo as a 3D logo, a menu tile and centre ice'),
          ('Dress the team', 'On the Uniforms tab pick your colours and stripes, then do the same for the away uniform. Press <b>Save &amp; build</b>.', 'own_uniform', 'The Otters\' home uniform in the editor'),
          ('Play it', 'Press <b>Play this mod</b> and start the game. The Otters are in the team list.', 'own_game', 'The Riverside Otters in the game'),
          ('Share it', 'On the Mod page give it a title, your name and a version, then press <b>Export</b>. You get one .hitzmod file.', 'own_mod', 'The Mod page with a title, author and version')]), id='steps') +
  sec(headline('Reference', 'Everything you can change') +
      grid_table(['Area', 'What you can change', 'In the Studio'], [
          ('Teams', 'City, name, abbreviation, arena and starting line; teams beyond the original thirty', 'Teams › Overview'),
          ('Players', 'Ratings, size, number, handedness, position, photo', 'Teams › Players'),
          ('Faces', 'A 3D head from a headshot or your own picture, and hands to match', 'Teams › Faces'),
          ('Logos', '3D logo, menu tiles, centre ice, pennants', 'Teams › Logo'),
          ('Uniforms', 'Home, away and alternate: stripes, colours, crests, patches, name and number fonts, sleeve numbers', 'Teams › Uniforms'),
          ('Goalies', 'Modern pads, blocker, catcher, stick and mask', 'Teams › Uniforms'),
          ('Today\'s NHL', 'Every team\'s current roster, who dresses, how physical and how fast the league plays', 'NHL Rosters'),
          ('Another mod\'s league', 'Its players and lineups', 'Import'),
          ('Menus', 'Every menu picture and seven fonts', 'Menus'),
          ('Announcer', 'Calls for players and teams', 'Commentator'),
          ('Title screen', 'Picture, logo, placement, the line under it, fire and puck', 'Mod'),
          ('Intro movie', 'Any video up to 5:55, in widescreen, up to 1080p', 'Mod'),
          ('About the mod', 'Title, author, version and description, shown in the game', 'Mod')], plain=(1,)) +
      '<div class="legal" style="margin-top:36px">Mods belong to the people who make them. If you share one, respect the rights of the teams, leagues, players and voices in it.</div>', alt=True, id='can'))

# ---------------------------------------------------------------- Install
PAGES['install.html'] = ('Download', 'Download Rinkmastered and set it up on Windows, Linux or Steam Deck, step by step.',
  hero('Download', 'Your disc.<br>Your build.', 'One app does all of it: it builds the game on your computer from your own disc image, adds it to Steam and manages your mods.',
       [('download', 'Download'), ('win', 'Windows'), ('deck', 'Steam Deck and Linux'), ('help', 'Questions')]) +
  sec('<div data-downloads></div><noscript><p>The downloads are on the <a href="https://github.com/FlyinWhee/hitz2003rinkmastered/releases">project\'s releases page</a>.</p></noscript>'
      '<div class="need" id="need"><div><h3>Your game</h3><p>NHL Hitz 2003 for the original Xbox, USA release: a disc image (.iso or .xiso) or the extracted disc.</p></div>'
      '<div><h3>Your system</h3><p>Windows 10 or 11 with Direct3D 11, a Steam Deck, or Linux with Vulkan (from Ubuntu 22.04, Fedora 36 or Bazzite on). All 64-bit.</p></div>'
      '<div><h3>Space</h3><p>About 2.5 GB, with 3.5 GB free during setup. Setup downloads about 100 MB.</p></div>'
      '<div><h3>Controller</h3><p>Any pad, or the keyboard.</p></div></div>', id='download') +
  sec(headline('Setup', 'Step by step', 'About 20 minutes on a PC, most of it waiting while the app builds the game, once.') +
      tabs('Your system', [
        ('win', 'Windows', walk([
          ('Open the app and pick a folder', 'Rinkmastered.exe is the whole app, so there is no installer. Open it from your Downloads folder. Then choose an empty folder for the game, but not one inside Program Files.', 'app_win_folder', 'The app\'s first screen, with an install folder chosen'),
          ('Pick your disc image', 'Choose <b>Disc image</b> for an .iso or .xiso file, or <b>Folder</b> for an extracted disc. The app checks that it is the right release, then <b>Install</b> lights up.', 'app_win_disc', 'A supported disc image, checked and ready to install'),
          ('Let it build', 'The first time takes about 15 to 20 minutes. Leave the app open. The build tools it downloads are removed when it is done.', 'app_win_build', 'The build in progress'),
          ('Keep the copy in your game folder', 'The app has copied itself next to the game. Use that copy from now on. You can delete the one you downloaded.', 'app_win_done', 'Setup is done, and the app now lives in the game folder'),
          ('Add it to Steam, if you like', 'The Steam page puts the game in your library with its own artwork. Steam closes for a moment and starts again.', 'app_win_steam_done', 'The Steam page after adding the game'),
          ('Play', 'Press <b>Play</b>, or start it from Steam.', 'app_win_play', 'The Play page')])),
        ('deck', 'Steam Deck and Linux', '<p class="tab-note">The same steps work on a Linux PC. On a Deck this is the only time you need Desktop Mode. Plug it in first.</p>' +
      walk([
          ('Open the app in Desktop Mode', 'Download the AppImage, right-click it, open Properties › Permissions and tick <b>Is executable</b>. Then open it and choose an empty folder for the game. The SD card is fine.', 'app_deck_folder', 'The app on Linux, with an install folder chosen'),
          ('Pick your disc image and install', 'It can be on the SD card or a USB drive. The first build takes a while on a Deck, so leave it plugged in and awake.', 'app_deck_build', 'The build in progress on a Steam Deck'),
          ('Keep the copy in your game folder', 'The app has copied itself there. You can delete the AppImage you downloaded.', 'app_deck_done', 'Setup is done, and the app now lives in the game folder'),
          ('Add it to Steam', 'Open Steam in the app\'s menu, press Add to Steam, and let it close Steam for a moment.', 'app_deck_steam_ask', 'The app asks before it closes Steam'),
          ('Go back to Game Mode', 'NHL Hitz 2003 Rinkmastered is in your library, under Non-Steam. You can switch mods inside the game, without coming back to the desktop.', 'app_deck_steam_done', 'The game is in the Steam library')]))]), alt=True, id='setup') +
  sec(headline('Next', 'After setup') +
      '<div class="grid"><a class="card" href="mods.html#play"><h3>Add a mod</h3><p>Four steps, with pictures.</p></a>'
      '<a class="card" href="make-a-mod.html"><h3>Make a mod</h3><p>Your own team, from nothing to the ice.</p></a>'
      '<a class="card" href="visuals.html#change"><h3>Change the picture</h3><p>Original, Enhanced, or your own mix.</p></a></div>') +
  sec(headline('Questions', 'Good to know') + qa([
      ('Why does it build the game?', 'The original only runs on its old console. The app turns your copy into a PC program, on your computer, once. That is also why nothing from the game is included in the download.'),
      ('Where are my game, saves and mods?', 'All in the folder you chose. To back up, copy it.</p><div class="tree">&lt;your folder&gt;/\n  Rinkmastered.exe     <i>the app (AppImage on Linux)</i>\n  game/                <i>the game, built from your disc</i>\n  NHLHitz2003/\n    settings.ini       <i>your settings</i>\n    SaveData/          <i>seasons, franchise, records</i>\n    mods/              <i>your mods</i>\n    last_run.log       <i>send this with a bug report</i></div><p>The Studio, once it is out and you download it, is kept in <code>%LOCALAPPDATA%\\Rinkmastered</code> on Windows and <code>~/.local/share/Rinkmastered</code> on Linux.'),
      ('How do updates, repair and uninstall work?', 'The app looks for a new version when it starts and asks before installing one. Some updates need the game built again; your saves, settings and mods stay. Repair puts back what is missing. Uninstall removes the game and keeps your saves and mods, unless you tick the box.'),
      ('Windows warns me about the app.', 'The app does not have a paid certificate, so Windows SmartScreen may stop it the first time. If you downloaded it from this project\'s releases page, choose More info, then Run anyway.'),
      ('The app says my disc is not supported.', 'It needs the USA release of NHL Hitz 2003 for the original Xbox. Other regions, and the GameCube and PlayStation 2 versions, do not work.'),
      ('Setup stopped or failed.', 'Open the app and install into the same folder again. It keeps what it already downloaded. If the build itself fails, send the build.log it leaves in the build folder.'),
      ('Can I move the game folder?', 'Yes, but the Steam shortcut points to the old place. Open the app from the new folder and add it to Steam again.'),
      ('Nothing happens when I open the AppImage.', 'Right-click it, open Properties › Permissions and tick "Is executable".'),
      ('The game is not in Game Mode after Add to Steam.', 'Steam reads its shortcuts when it starts. Restart Steam once.'),
      ('My controller does nothing.', 'Press a button to join. If that does not help, check that it works in Steam or in your system\'s settings. Rinkmastered Options › Controllers shows which players are connected.'),
      ('A mod does not show up in the game.', 'It has to be in the mods folder, as a .hitzmod file or a folder with a mod.ini in it. Restart the game after adding one.'),
      ('The game runs slowly.', 'In Rinkmastered Options, set Quality to Low.'),
      ('I found a bug.', 'Report it on the <a href="https://github.com/FlyinWhee/hitz2003rinkmastered/issues">project\'s issues page</a>, with last_run.log from the NHLHitz2003 folder. It covers your last session.')]), id='help'))

# ---------------------------------------------------------------- Releases
# The notes live in CHANGELOG.md at the top of the repo (format at its top); newest first.
def read_changelog(path=os.path.join(HERE, '..', 'CHANGELOG.md')):
    rel, fence = [], False
    for line in open(path, encoding='utf-8'):
        line = line.rstrip('\n')
        if line.startswith('```'):
            fence = not fence
            continue
        if fence:
            continue
        if line.startswith('## '):
            ver, date = [p.strip() for p in line[3:].split('|', 1)]
            st = 'now' if date.lower() in ('in development', 'unreleased') else 'past'
            rel.append([ver, date, st, '', [], []])
        elif not rel:
            continue
        elif line.startswith('> '):
            rel[-1][3] = _html.escape(line[2:].strip(), quote=False)
        elif line.startswith('Highlights:'):
            rel[-1][4] = [_html.escape(h.strip(), quote=False) for h in line[11:].split('·') if h.strip()]
        elif line.startswith('### '):
            rel[-1][5].append((line[4:].strip(), []))
        elif line.startswith('- ') and rel[-1][5]:
            rel[-1][5][-1][1].append(_html.escape(line[2:].strip(), quote=False))
    return [tuple(r) for r in rel]
R = read_changelog()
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
  hero('Releases', 'Release<br>notes.', 'What changed in each version, and the log of how the game got to 1.0. The app tells you when a new version is out, and updates itself if you say yes.') +
  sec(release_html()))

for name, (title, desc, body) in PAGES.items():
    with open(os.path.join(HERE, name), 'w', encoding='utf-8', newline='\n') as f:
        f.write(HEAD.format(title=title, desc=desc) + body + FOOT)
    print('wrote', name)
