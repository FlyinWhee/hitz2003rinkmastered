"""The menus' pictures for a mod: every image of the game's front end (backgrounds, panels, cursors, icons,
trophies, arena and unlockable pictures, logos, the menus' 3D icons), replaced one by one.

The images are the named chunks of Fe/images.cmn, asynch.cmn, stadicon.cmn and 3DLogos.cmn. A replacement is
mods/<mod>/textures/menus/<KEY>_<id>.png, KEY the renderer's (gc_textures.xbox_keys): the renderer swaps it in
wherever the game draws that image, at any size (the game's texture coordinates are relative), so a picture of
two or four times the original's size simply shows sharper.

The screens are the layouts of Fe/packages.cmn (feng.py). screen() gives a layout's pictures and words in their
places, so the Studio can draw the screen and find the image under the pointer.

Left out: the button prompts and the controllers (the game draws those for the pad in use, hitz_glyphs.c), and
the title screen's logo and line (the Mod page has them). The fonts are menufonts.py's.
"""
import base64
import collections
import io
import math
import os
import re
import struct
import sys
import threading
import zipfile

import numpy as np
from PIL import Image, ImageOps

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'mods'))
import feng  # noqa: E402
import gc_textures  # noqa: E402
import hitzdata  # noqa: E402
import texcodec  # noqa: E402

REPO = os.path.normpath(os.path.join(HERE, '..', '..'))
GAME = os.environ.get('NHLHITZ_GAME') or os.path.join(REPO, 'extracted')
BUNDLES = ('images.cmn', 'asynch.cmn', 'stadicon.cmn', '3DLogos.cmn')
MAX_SIDE = 2048                     # a larger picture is reduced to this: no menu shows more

GROUPS = [('back', 'Backgrounds'), ('frames', 'Panels and frames'), ('cursor', 'Buttons and cursors'),
          ('icons', 'Icons and pictures'), ('trophy', 'Trophies'), ('arena', 'Arena pictures'),
          ('unlock', 'Unlockables'), ('tiles', 'Team logo tiles'), ('logos', 'Team logos, large'),
          ('records', 'Records and schedule logos'), ('badges', 'Create-a-team logos'), ('gear', 'Equipment (3D)'),
          ('world', '3D icons and scenes')]

# drawn by the game itself for the pad in use, or set elsewhere in the Studio, or never shown
LOCKED = re.compile(r'^(accept_button|back_button|help_button|secondary_.*|tertiary_.*|left_trigger|right_trigger|'
                    r'toggle_button|controller_.*|circle_hilight|256_128|title_screen|title_puck_ps2|default|black|unnamed)$')
BACK = {'background', 'background2', 'd_slider', 'slider_frame', 'fire_background', 'hud_under', 'locker_room', 'logo_screen',
        'demo', 'hockey_school', 'tip_1', 'octoframe', 'bowman', 'spinner_back', 'platform01',
        'player_shadow', 'ice_coaching', 'gradient02', 'gradient_01', 'turbo_gradient', 'experience_under', 'specular'}
FRAME = re.compile(r'^(main_(bot|bottom|top|t|side|horizontal|vertical).*|goalie_.*|tut_frame_.*|hud_frame_.*|sideof.*|polygon_black|'
                   r'white_polygon|white_border|black_box|chose?team_frame.*|choose_.*|plus_01|t_horizontal.*|mini_folder|create_bar|'
                   r'calendar_glass|energy_lcd)$')
CURSOR = re.compile(r'^(orb_.*|cursor.*|arrow_.*|map_arrow|create_cursor|equipment_selection|hotspot_target|checkmark|white_flash)$')
WORLD = {'3d_glass', 'metal7', 'metal_sides', 'ref_logo', 'refmap', 'registered'}
GEAR = re.compile(r'^((fe|ge)_[a-z]+\d*_\d|sghe\d+_\d|feshld_1|skatemid_h)$')

_LOCK = threading.RLock()
_IX = None


def _stem(name):
    return re.sub(r'\.(tga|bmp)$', '', name.lower())


def _group(stem, file, w):
    if file == '3DLogos.cmn':
        return 'gear' if GEAR.match(stem) else 'world'
    if stem in WORLD:
        return 'world'
    if stem in BACK:
        return 'back'
    if FRAME.match(stem):
        return 'frames'
    if CURSOR.match(stem):
        return 'cursor'
    if re.match(r'^(stadium_.*|.*_preview)$', stem):
        return 'arena'
    if re.match(r'^(jersey|team|model|head)_', stem):
        return 'unlock'
    if re.match(r'^b_', stem):
        return 'badges'
    if re.search(r'_(cal|rec_logo)$', stem):
        return 'records'
    return None


def index():
    """{id: image}: name, size, group, the keys it is known by, its pixels' record, the other names of the
    same pixels, the screens that place it and the size they draw it at. Read once."""
    global _IX
    with _LOCK:
        if _IX is not None:
            return _IX
        by_key, names = collections.OrderedDict(), collections.defaultdict(list)
        for f in BUNDLES:
            p = os.path.join(GAME, 'Fe', f)
            if not os.path.exists(p):
                p = os.path.join(GAME, 'FE', f)
            with open(p, 'rb') as fh:
                buf = fh.read()
            for _, name, b, c in gc_textures.file_chunks('Fe/' + f, buf):
                keys, stem = gc_textures.xbox_keys(b, c), _stem(name)
                if not keys or not stem or stem.startswith('#') or stem in ('default', 'unnamed'):
                    continue
                r = by_key.get(keys[0])
                if r:
                    if stem not in r['names']:
                        r['names'].append(stem)
                        names[stem].append(r)
                    continue
                r = by_key[keys[0]] = dict(name=stem, names=[stem], w=c['w'], h=c['h'], keys=keys, data=b, c=c,
                                           file=f, group=_group(stem, f, c['w']), locked=bool(LOCKED.match(stem)))
                names[stem].append(r)
        _fill_groups(by_key)
        out = {}
        for r in by_key.values():
            same = [q for q in by_key.values() if q['name'] == r['name']] if len(names[r['name']]) > 1 else [r]
            i = r['name'].replace(' ', '_')
            if len(same) > 1:
                i += '_%dx%d' % (r['w'], r['h'])
            n = i
            k = 2
            while n in out:
                n = '%s_%d' % (i, k)
                k += 1
            r['id'] = n
            out[n] = r
        _IX = dict(images=out, names=names, screens=_screens(names))
        return _IX


def _fill_groups(by_key):
    """the rest: the trophies by their unlock pictures' size and names, the logos by their size"""
    import logos
    faces = {f for _, f in logos.SLOT_ART.values()}
    tiles = {r['name'] for r in by_key.values() if r['file'] == 'images.cmn' and r['w'] == 64 and r['h'] == 64}
    cals = {re.sub(r'_cal$', '', n) for r in by_key.values() for n in r['names'] if n.endswith('_cal')}
    trophies = re.compile(r'(memorial|trophy|cup|award|bowl|banner|glove|rocket|crozier|jennings|pearson|selke|president|'
                          r'prince|smythe|player|gamestar|artross|vezina|mvp|richard)')
    for r in by_key.values():
        if r['group']:
            continue
        n = r['name']
        if r['w'] == 64 and r['h'] == 64 and (n in cals or n in ('cal', 'ec', 'wc', 'nhl', 'hitz', 'cls')) and n in tiles:
            r['group'] = 'tiles'
        elif r['w'] == 128 and r['h'] == 128 and (n in faces or n in cals or n in ('east', 'west', 'nhl', 'hitz', 'la')
                                                   or n.startswith('log_')):
            r['group'] = 'logos'
        elif trophies.search(n) and n not in ('toppsplayer',):
            r['group'] = 'trophy'
        else:
            r['group'] = 'icons'


# ------------------------------------------------------------------ the screens
SKIP_SCREEN = re.compile(r'^(|H_.*|AAA_.*|Z_.*|MOVIES|bootcheck|BlackBox|xboxhd)$', re.I)
_NAMES = {'bg': 'Menu backdrop', 'title': 'Title screen', 'mainmenu': 'Main menu', 'chooseteams': 'Choose teams',
          'chooseplayers': 'Choose players', 'chooseseason': 'Choose season', 'choosetourney': 'Choose tourney',
          'chooseuserteams': 'Choose user teams', 'choosefranchise': 'Choose franchise', 'chooseminigame': 'Choose mini game',
          'choose_HOME_stadium': 'Choose home arena', 'stadiumselect': 'Choose arena', 'createteam': 'Create team',
          'freeagency': 'Free agency', 'hockeyschool': 'Hockey school', 'jerseynumbers': 'Jersey numbers',
          'loadfranchise': 'Load franchise', 'loadseason': 'Load season', 'lockerroom': 'Locker room',
          'midwaycupcentral': 'Midway Cup central', 'newfranchise': 'New franchise', 'newseason': 'New season',
          'choosesides_1CTRL': 'Choose sides, 1 pad', 'choosesides_2CTRL': 'Choose sides, 2 pads',
          'choosesides_4CTRL': 'Choose sides, 4 pads', 'createplayer_01': 'Create player 1', 'createplayer_02': 'Create player 2',
          'fantasydraft_players': 'Fantasy draft, players', 'fantasydraft_team': 'Fantasy draft, team',
          'options_advanced_catagory': 'Options advanced category', 'teamreport_playoffs': 'Team report, playoffs',
          'teamreport_playoffs_only': 'Team report, playoffs only', 'teamreport_tourney': 'Team report, tourney',
          'pausegame': 'Pause', 'pauseminigames': 'Pause, mini games', 'playoffcentral': 'Playoff central',
          'rostermanagement': 'Roster management', 'savesettings': 'Save settings', 'seasoncentral': 'Season central',
          'seasonsetup': 'Season setup', 'stanleycupcentral': 'Stanley Cup central', 'teamoptions': 'Team options',
          'teamreport': 'Team report', 'tourneycentral': 'Tourney central', 'tourneysetup': 'Tourney setup',
          'tradeplayers': 'Trade players', 'unlockedItems': 'Unlocked items', 'franchisedifficulty': 'Franchise difficulty',
          'matchup': 'Matchup', 'olbio': 'In game: player bio', 'olfight': 'In game: fight', 'olfirehud': 'In game: on fire',
          'olhbag': 'In game: hockey bag', 'olminigames': 'In game: mini games', 'olshootout': 'In game: shootout',
          'BEGIN_LOADING': 'Loading', 'globe': 'Franchise globe', 'headquarters': 'Headquarters', 'replay': 'In game: replay',
          'demo': 'Demo'}


def screen_name(p):
    s = p[:-4] if p.lower().endswith('.fng') else p
    if s in _NAMES:
        return _NAMES[s]
    pre = ''
    if s.lower().startswith('spn_'):
        s, pre = s[4:], 'Pop-up: '
    elif re.match(r'^(PAUSE_LIST|PauseMenu|OVERLAY|Overlay)_', s):
        pre = 'In game: ' if s.startswith(('PAUSE', 'Pause')) else 'Pop-up: '
        s = re.sub(r'^(PAUSE_LIST|PauseMenu|OVERLAY|Overlay)_', lambda m: 'pause ' if m.group(1).upper().startswith('PAUSE') else '', s)
    s = re.sub(r'(?<=[a-z])(?=[A-Z])', ' ', s).replace('_', ' ').strip().lower()
    return pre + s[:1].upper() + s[1:]


def _resources(data):
    """[the name of each resource, in the order objects refer to them]"""
    n = struct.unpack_from('<I', data, 4)[0]
    tab, q = data[8:8 + n], 8 + n
    if data[:4] != b'RsNm' or data[q:q + 4] != b'RsRq':
        return []
    cnt = struct.unpack_from('<I', data, q + 8)[0]
    out = []
    for k in range(cnt):
        off = struct.unpack_from('<I', data, q + 12 + 24 * k + 4)[0]
        out.append(tab[off:tab.find(b'\0', off)].decode('latin-1').replace('\\', '/').rsplit('/', 1)[-1])
    return out


# a script's tracks come in a fixed order: colour, pivot, place, turn, size, then an image's texture
# corners. Each holds a base value (time -1) and keys added to it
_TRACKS = ('col', 'pivot', 'pos', 'rot', 'size', 'uv0', 'uv1')
_IN = re.compile(r'(appear|show|slide ?in|\bin\b|enter|arrive|visible|\bon\b|open|start|up$)', re.I)
_OUT = re.compile(r'(hide|leave|out|exit|invisible|off|disappear|gone|close|dismiss|un-?hi)', re.I)


def _pose(scrp):
    """(script name, the pose it ends in)"""
    name, pose, k, width = '', {}, -1, 0
    for t, v in feng.fields(scrp):
        if t == b'Sn':
            name = v.split(b'\0')[0].decode('latin-1')
        elif t == b'FI':
            k, width = k + 1, v[1]
        elif t == b'Kd' and 0 <= k < len(_TRACKS) and width:
            kind = 'i' if k == 0 else 'f'
            n, step = width // 4, 4 + width
            rows = [struct.unpack_from('<%d%s' % (n, kind), v, o + 4) for o in range(0, len(v) - step + 1, step)]
            if rows:
                last = rows[-1] if len(rows) > 1 else (0,) * n
                pose[_TRACKS[k]] = [a + b for a, b in zip(rows[0], last)] if _TRACKS[k] != 'rot' else list(rows[0])
    return name, pose


def _objects(pkg):
    """a layout's objects, each in the pose it has while the screen shows"""
    out = []
    for c in pkg.kids:
        if c.tag != b'Obj\xcc':
            continue
        for o in c.kids:
            if o.tag != b'FOb\xea':
                continue
            info, res, poses = feng.obj_info(o.data), -1, []
            for t, v in feng.fields(o.data):
                if t == b'ObjD':
                    for t2, v2 in feng.fields(v):
                        if t2 == b'OP' and len(v2) >= 16:
                            res = struct.unpack_from('<i', v2, 12)[0]
                        elif t2 == b'Sj' and len(v2) >= 4:
                            info['just'] = v2[0]          # 1 centred, 2 right, 4 its middle at the place
                elif t == b'Scrp':
                    poses.append(_pose(v))
            if not poses:
                continue
            seen = lambda p: p.get('col', [0, 0, 0, 255])[3] > 8 and abs(p.get('pos', [0])[0]) < 420
            init = next((p for n, p in poses if n.lower() == 'init'), poses[0][1])
            pick = [p for n, p in poses if _IN.search(n) and not _OUT.search(n) and seen(p)]
            rest = [p for n, p in poses if not _OUT.search(n) and seen(p)]
            pose = init if seen(init) else (pick or rest or [init])[0]
            full = dict(init)
            full.update(pose)
            out.append(dict(info, res=res, pose=full))
    return out


def _screens(names):
    """{package: {name, images}} of the layouts, and on each image the screens that place it (used) and the
    sizes they draw it at (drawn, in the game's 640 x 480 units)"""
    out = {}
    for p, (_, d) in feng.bundle_packages(os.path.join(GAME, 'Fe', 'packages.cmn')).items():
        s = p[:-4]
        if SKIP_SCREEN.match(s):
            continue
        ch = feng.parse_chunks(d)
        if not ch or ch[0].kids is None:
            continue                            # four leftovers in an older format
        res = next((_resources(c.data) for c in ch[0].kids if c.tag == b'Res\xcc'), [])
        ids = set()
        rec = out[p] = dict(id=p, name=screen_name(p), res=res, pkg=ch[0])
        for o in _objects(ch[0]):
            if o.get('type') != 1 or not 0 <= o['res'] < len(res):
                continue
            r = _pick(names, res[o['res']])
            if not r:
                continue
            ids.add(id(r))
            r.setdefault('used', set()).add(p)
            q = o['pose']
            if q.get('size'):
                (u0, v0), (u1, v1) = q.get('uv0', [0, 0]), q.get('uv1', [1, 1])
                w, h = (abs(q['size'][0]) / max(abs(u1 - u0), .01), abs(q['size'][1]) / max(abs(v1 - v0), .01))
                if 2 <= w <= 1300 and 2 <= h <= 1000:
                    r.setdefault('drawn', collections.Counter())[(round(w), round(h))] += 1
        rec['count'] = len(ids)
    return out


def _font(rec, o):
    """the font of a layout's words (menufonts.FONTS)"""
    f = _stem(re.sub(r'\.fhr$', '', rec['res'][o['res']], flags=re.I)) if 0 <= o['res'] < len(rec['res']) else ''
    return f or 'med_ital_15'


def font_use():
    """{font: [the screens with words in it]}"""
    out = collections.defaultdict(list)
    for p, rec in index()['screens'].items():
        for f in {_font(rec, o) for o in _objects(rec['pkg']) if o.get('type') == 2 and o.get('text')}:
            out[f].append(p)
    return {f: sorted(v, key=lambda p: index()['screens'][p]['name']) for f, v in out.items()}


def _pick(names, res):
    """the image a layout's resource means: of two with one name, the tile before the 3D logo's face"""
    L = names.get(_stem(res))
    if not L:
        return None
    return sorted(L, key=lambda r: (BUNDLES.index(r['file']), r['w']))[0]


def screen(p):
    """a layout as the Studio draws it: its pictures and words, the farthest first. Places are in the
    game's units, 0, 0 the screen's centre"""
    ix = index()
    if p not in ix['screens']:
        raise ValueError('no such screen')
    rec = ix['screens'][p]
    objs = _objects(rec['pkg'])
    by = {o.get('guid'): o for o in objs}

    def place(o, depth=0):
        """(place, scale and turn its children get, its own turn in radians, how opaque it is)"""
        q = o['pose']
        pos, size, rot = list(q.get('pos', [0, 0, 0]))[:3], q.get('size', [1, 1, 1]), q.get('rot', [0, 0, 0, 1])
        turn, group = 2 * math.atan2(rot[2], rot[3]), o.get('type') == 5
        alpha = max(0, min(255, q.get('col', [255] * 4)[3])) / 255
        sx, sy = (size[0], size[1]) if group else (1, 1)
        par = by.get(o.get('parent'))
        if par and depth < 8:
            (px, py, pz), (ax, ay), pt, pa = place(par, depth + 1)
            dx, dy, c, n = pos[0] * ax, pos[1] * ay, math.cos(pt), math.sin(pt)
            return (px + dx * c - dy * n, py + dx * n + dy * c, pz + pos[2]), (sx * ax, sy * ay), turn + pt, alpha * pa
        return tuple(pos), (sx, sy), turn, alpha

    out = []
    for o in objs:
        (x, y, z), (sx, sy), turn, a = place(o)
        q = o['pose']
        col = [max(0, min(255, v)) for v in q.get('col', [255] * 4)]
        if o.get('type') == 1 and 0 <= o['res'] < len(rec['res']):
            r = _pick(ix['names'], rec['res'][o['res']])
            s = q.get('size', [0, 0, 0])
            if not s[0] or not s[1]:
                continue
            if _stem(rec['res'][o['res']]) == 'white_polygon' and max(abs(s[0]), abs(s[1])) <= 16:
                continue                        # a leftover square the game never shows (main menu)
            u0, u1 = q.get('uv0', [0, 0]), q.get('uv1', [1, 1])
            out.append(dict(img=r['id'] if r else None, locked=bool(r and r['locked']), res=_stem(rec['res'][o['res']]), x=x, y=y, z=z, w=s[0] * sx, h=s[1] * sy,
                            uv=[*u0, *u1], turn=round(turn, 4), col=col[:3], a=round(a, 3), name=o.get('name', '')))
        elif o.get('type') == 2 and o.get('text') and not re.search(r'(events?|active button)$', o['text'], re.I):
            font = _font(rec, o)
            out.append(dict(text=o['text'], just=o.get('just', 5), k=q.get('size', [1])[0] * sx, font=font, x=x, y=y, z=z, col=col[:3], a=round(a, 3),
                            parent=o.get('parent') or 0))
    out.sort(key=lambda t: -t['z'])
    return dict(id=p, name=rec['name'], items=out)


# ------------------------------------------------------------------ a mod's replacements
def _tex(mod):
    return os.path.join(hitzdata.MODS, mod, 'textures')


def _dir(mod):
    return os.path.join(_tex(mod), 'menus')


def _scan(mod):
    """({key: file} of the mod's menu pictures, {key: where} of keys its other art already replaces)"""
    mine, other = {}, {}
    if not mod or not os.path.isdir(_tex(mod)):
        return mine, other
    for root, dirs, files in os.walk(_tex(mod)):
        dirs[:] = [d for d in dirs if not d.startswith('.')]
        rel = os.path.relpath(root, _tex(mod)).replace(os.sep, '/')
        for f in files:
            m = re.match(r'^([0-9A-Fa-f]{16}).*\.(png|bmp|dds)$', f)
            if m:
                (mine if rel == 'menus' else other)[int(m.group(1), 16)] = os.path.join(root, f) if rel == 'menus' else rel
    return mine, other


def _drawn(r):
    d = r.get('drawn')
    return list(max(d, key=lambda k: (d[k], k))) if d else None


def listing(mod):
    """every image and screen for the page, with what the mod replaces"""
    ix = index()
    mine, other = _scan(mod)
    imgs = []
    for r in ix['images'].values():
        if r['locked']:
            continue
        e = dict(id=r['id'], group=r['group'], w=r['w'], h=r['h'], also=[n for n in r['names'] if n != r['name']],
                 screens=sorted(r.get('used', ())), drawn=_drawn(r))
        f = next((mine[k] for k in r['keys'] if k in mine), None)
        if f:
            try:
                e['size'] = list(Image.open(f).size)
                e['v'] = int(os.path.getmtime(f) * 1000)
            except OSError:
                f = None
        own = next((other[k] for k in r['keys'] if k in other), None)
        if own is not None:
            e['by'] = 'logos' if own == 'logos' else 'other'
        imgs.append(e)
    used = collections.Counter(i['group'] for i in imgs)
    import modpkg
    return dict(images=imgs, movie=not (mod and modpkg.info(mod)['menu_movie'] == '0'), groups=[[k, n] for k, n in GROUPS if used[k]],
                screens=sorted((dict(id=s['id'], name=s['name'], n=s['count']) for s in ix['screens'].values() if s['count']),
                               key=lambda s: (s['name'].split(':')[0] in ('Pop-up', 'In game'), s['name'])))


def _get(i):
    r = index()['images'].get(i)
    if not r:
        raise ValueError('no menu image called %s' % i)
    return r


def original(i):
    r = _get(i)
    return Image.fromarray(np.ascontiguousarray(texcodec.xb_decode(r['data'], r['c']))).convert('RGBA')


def _png(im):
    b = io.BytesIO()
    im.save(b, 'PNG')
    return b.getvalue()


def _scaled(im, k):
    """k times the size, smooth, the colours under the see-through parts kept out of the edges"""
    if k == 1:
        return im
    return im.convert('RGBa').resize((im.width * k, im.height * k), Image.BICUBIC).convert('RGBA')


def image(mod, i, what='now', scale=1, thumb=0):
    """PNG bytes: 'now' (what the game will show) or 'game' (the original), scale times its size"""
    r, im = _get(i), None
    if what == 'now' and mod:
        mine, other = _scan(mod)
        f = next((mine[k] for k in r['keys'] if k in mine), None)
        if not f:                                   # the mod's other art (a team's logo): shown as it is
            k = next((k for k in r['keys'] if k in other), None)
            if k is not None:
                d = os.path.join(_tex(mod), *([] if other[k] == '.' else other[k].split('/')))
                f = next((os.path.join(d, n) for n in os.listdir(d) if n.upper().startswith('%016X' % k) and n.lower().endswith('.png')), None)
        if f:
            im = Image.open(f).convert('RGBA')
    if im is None:
        im = _scaled(original(i), max(1, min(8, int(scale))))
    if thumb:
        im.thumbnail((thumb, thumb), Image.LANCZOS)
    return _png(im)


def set_image(mod, i, data):
    """the user's picture for an image, at its own size (MAX_SIDE at most): {size, notes}"""
    r = _get(i)
    if r['locked']:
        raise ValueError('%s is not changed here: the game draws it for the controller in use, or the Mod page has it' % i)
    _, other = _scan(mod)
    own = next((other[k] for k in r['keys'] if k in other), None)
    if own == 'logos':
        raise ValueError('%s is a team logo this mod already has: change it on the team\'s Logo tab' % i)
    if own is not None:
        raise ValueError('%s is already replaced by a picture in the mod\'s textures folder (%s)' % (i, own))
    try:
        im = ImageOps.exif_transpose(Image.open(io.BytesIO(data)))
        im.load()
    except Exception:
        raise ValueError('%s: not a picture the Studio can read (PNG, JPEG, BMP, TGA, WebP)' % i)
    im = im.convert('RGBA')
    notes = []
    if max(im.size) > MAX_SIDE:
        k = MAX_SIDE / max(im.size)
        im = im.convert('RGBa').resize((max(1, round(im.width * k)), max(1, round(im.height * k))), Image.LANCZOS).convert('RGBA')
        notes.append('reduced to %d x %d' % im.size)
    if im.getchannel('A').getextrema()[0] > 250 and (np.asarray(original(i))[..., 3] < 128).mean() > .02:
        notes.append('the original has see-through parts and this picture has none')
    if im.width < r['w'] or im.height < r['h']:
        notes.append('smaller than the original (%d x %d)' % (r['w'], r['h']))
    os.makedirs(_dir(mod), exist_ok=True)
    png = _png(im)
    for k in r['keys']:
        with open(os.path.join(_dir(mod), '%016X_%s.png' % (k, r['id'])), 'wb') as fh:
            fh.write(png)
    return dict(id=i, size=list(im.size), notes=notes)


def set_many(mod, files):
    """pictures named after the images they replace (background.png, background@2x.png ...): what happened
    to each"""
    ix = index()['images']
    low = {i.lower(): i for i in ix}
    done, failed = [], []
    for f in files:
        stem = re.sub(r'(@\d+x)?\.[A-Za-z0-9]+$', '', re.split(r'[\\/]', f['name'])[-1]).strip().lower().replace(' ', '_')
        i = low.get(stem)
        if not i:
            failed.append('%s: no menu image has that name' % f['name'])
            continue
        try:
            done.append(set_image(mod, i, base64.b64decode(f['data'].partition(',')[2])))
        except ValueError as e:
            failed.append(str(e))
    return dict(done=done, failed=failed)


def reset(mod, ids):
    """the game's own images again"""
    mine, _ = _scan(mod)
    n = 0
    for i in ids:
        hit = False
        for k in _get(i)['keys']:
            if k in mine:
                os.remove(mine[k])
                hit = True
        n += hit
    return dict(reset=n)


def archive(mod, ids, scale=1, what='game'):
    """a .zip of images, each named so set_many finds its place again"""
    b, s = io.BytesIO(), max(1, min(8, int(scale)))
    with zipfile.ZipFile(b, 'w', zipfile.ZIP_STORED) as z:
        for i in ids:
            z.writestr(i + ('@%dx' % s if s > 1 else '') + '.png', image(mod, i, what, s))
    return b.getvalue()
