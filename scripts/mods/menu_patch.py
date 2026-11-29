"""Put RECOMP SETTINGS entries into NHL Hitz 2003's own menus.

Writes %LOCALAPPDATA%\\NHLHitz2003\\patches\\FE\\packages.cmn -- the disc's front-end packages with:

  Pause > Options   a RECOMP SETTINGS button under ADVANCED OPTIONS (a clone of it). Pressing it
                    flashes the button like the others and fires the event RECOMP SELECTED, which the
                    pause handler hook (sub_000C7A20_enter, recomp_manual.c) turns into the recomp's
                    settings screen. The list stays up underneath; nothing in the game changes state.

The recomp serves files from patches\\ in place of the disc's (kernel_path.c), whether or not a mod
is active. Run again after the disc files change; it always starts from the disc's packages.

    python menu_patch.py [--xbox <extracted folder>] [--out <patches folder>]
"""
import argparse
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import feng  # noqa: E402

RECOMP_EVENT = 'RECOMP SELECTED'
EXIT_EVENT = 'RECOMP EXIT'
LABEL = 'RECOMP SETTINGS'
GUID_BASE = 0x7EC00          # unused by the disc's packages (they stay below 0x20000)


def _pad4(b):
    return b + b'\0' * (-len(b) % 4)


def _u32(v):
    return struct.pack('<I', v)


def find_obj(objs, name):
    for o in objs:
        if o.tag == b'FOb\xea' and feng.obj_info(o.data).get('name') == name:
            return o
    raise KeyError(name)


def build_msgr(responses):
    """[(message hash, [(kind, value, target)])] -> MsgR body"""
    out = b''
    for m, rs in responses:
        out += b'Mi\x04\x00' + _u32(m) + b'MC\x04\x00' + _u32(len(rs))
        for k, v, t in rs:
            out += b'Ri\x04\x00' + _u32(k) + b'Ru\x04\x00' + _u32(v) + b'Rt\x04\x00' + _u32(t)
    return out


def set_msgr(obj, fn):
    """rewrite an object's message responses with fn(list) -> list"""
    fs = feng.fields(obj.data)
    out = []
    for t, v in fs:
        if t == b'MsgR':
            v = build_msgr(fn(feng.msg_responses(v)))
        out.append((t, v))
    obj.data = feng.build_fields(out)


def clone_button(src, guid, name, text, dy, event_from, event_to, pressed):
    """a copy of the list button src: new guid/name/text, moved down by dy, its ACCEPT event renamed,
    and its Button_Pressed responses replaced by `pressed`"""
    fs = feng.fields(src.data)
    out = []
    pos = None
    for t, v in fs:
        if t == b'ObjD':
            od = []
            for tt, vv in feng.fields(v):
                if tt == b'On':
                    vv = _pad4(name.encode('latin-1') + b'\0')
                elif tt == b'OP':
                    vv = _u32(guid) + _u32(feng.fehash(name)) + vv[8:]
                elif tt == b'St':
                    vv = _pad4(text.encode('utf-16le') + b'\0\0')
                elif tt == b'Sb':
                    vv = _u32(len(text) + 1)
                od.append((tt, vv))
            v = feng.build_fields(od)
        elif t == b'Scrp':
            sf = feng.fields(v)
            kds = [i for i, (tt, _) in enumerate(sf) if tt == b'Kd']
            if pos is None:                       # the Init script's position key: track 3
                pos = sf[kds[2]][1][4:12]
            new = []
            for i, (tt, vv) in enumerate(sf):
                if tt == b'Kd' and vv[4:12] == pos:
                    x, y = struct.unpack('<2f', pos)
                    vv = vv[:4] + struct.pack('<2f', x, y + dy) + vv[12:]
                elif tt == b'EV' and struct.unpack_from('<I', vv)[0] == feng.fehash(event_from):
                    vv = _u32(feng.fehash(event_to)) + vv[4:]
                new.append((tt, vv))
            v = feng.build_fields(new)
        elif t == b'MsgR':
            rs = feng.msg_responses(v)
            bp = feng.fehash('Button_Pressed')
            rs = [(m, pressed if m == bp else r) for m, r in rs]
            v = build_msgr(rs)
        out.append((t, v))
    return feng.Chunk(b'FOb\xea', feng.build_fields(out))


def clone_object(src, guid, name, text=None, dx=0.0, dy=0.0, res=None):
    """a copy of any object: new guid/name, optional new text and resource index, moved by (dx, dy)
    in every script (all of them carry its position)"""
    fs = feng.fields(src.data)
    pos = None
    for t, v in fs:                       # the Init script's position key (track 3)
        if t == b'Scrp':
            sf = feng.fields(v)
            kds = [vv for tt, vv in sf if tt == b'Kd']
            pos = kds[2][4:12]
            break
    x, y = struct.unpack('<2f', pos)
    newpos = struct.pack('<2f', x + dx, y + dy)
    out = []
    for t, v in fs:
        if t == b'ObjD':
            od = []
            for tt, vv in feng.fields(v):
                if tt == b'On':
                    vv = _pad4(name.encode('latin-1') + b'\0')
                elif tt == b'OP':
                    vv = _u32(guid) + _u32(feng.fehash(name)) + vv[8:12] + (_u32(res) if res is not None else vv[12:16]) + vv[16:]
                elif tt == b'St' and text is not None:
                    vv = _pad4(text.encode('utf-16le') + b'\0\0')
                elif tt == b'Sb' and text is not None:
                    vv = _u32(len(text) + 1)
                od.append((tt, vv))
            v = feng.build_fields(od)
        elif t == b'Scrp':
            v = feng.build_fields([(tt, vv.replace(pos, newpos) if tt == b'Kd' else vv) for tt, vv in feng.fields(v)])
        out.append((t, v))
    return feng.Chunk(b'FOb\xea', feng.build_fields(out))


def add_resource(pk, path, kind):
    """append a resource (kind 1 texture, 2 font, 3 model) to a package; returns its index"""
    top = pk[0].kids
    res = [c for c in top if c.tag == b'Res\xcc'][0]
    d = res.data
    nl = struct.unpack_from('<I', d, 4)[0]
    names = d[8:8 + nl]
    rest = d[8 + nl:]
    assert rest[:4] == b'RsRq'
    rq = rest[8:8 + struct.unpack_from('<I', rest, 4)[0]]
    count = struct.unpack_from('<I', rq, 0)[0]
    ents = [struct.unpack_from('<6I', rq, 4 + 24 * i) for i in range(count)]
    end = max(e[1] + names.index(b'\0', e[1]) - e[1] + 1 for e in ents)
    names = names[:end] + path.encode('latin-1') + b'\0'
    off = end
    names = _pad4(names)
    ents.append((feng.fehash(path), off, kind, 0, 0, 0))
    rq = _u32(len(ents)) + b''.join(struct.pack('<6I', *e) for e in ents)
    res.data = b'RsNm' + _u32(len(names)) + names + b'RsRq' + _u32(len(rq)) + rq + rest[8 + struct.unpack_from('<I', rest, 4)[0]:]
    hd = top[0]
    assert hd.tag == b'PkHd'
    hd.data = hd.data[:8] + _u32(len(ents)) + hd.data[12:]
    return len(ents) - 1


def patch_main_menu(data):
    """a [B] EXIT GAME prompt under the main menu's [A] SELECT  [?] HELP (B there opens the recomp's
    exit prompt: sub_000FB840_enter)"""
    pk = feng.parse_chunks(data)
    top = pk[0].kids
    objs = [c for c in top if c.tag == b'Obj\xcc'][0].kids
    icon_src = find_obj(objs, 'ACCEPT_BUTTON Copy(59)')
    text_src = find_obj(objs, 'SELECT HELP Copy(60)')
    res = add_resource(pk, '\\Project\\Hitz2003\\Art\\FE\\Textures\\platSpecific\\xbox\\BACK_BUTTON.tga', 1)
    # a second line under [A] SELECT: the icon under A, the text starting where SELECT starts
    icon = clone_object(icon_src, GUID_BASE + 2, 'RECOMP EXIT BUTTON', dx=-130.0, dy=26.0, res=res)
    label = clone_object(text_src, GUID_BASE + 3, 'RECOMP EXIT HELP', text='EXIT GAME', dx=-104.0, dy=26.0)
    i = objs.index(text_src)
    objs[i + 1:i + 1] = [icon, label]
    src_guids = {feng.obj_info(icon_src.data)['guid']: GUID_BASE + 2, feng.obj_info(text_src.data)['guid']: GUID_BASE + 3}
    # B: the package passes Pad_Back on to the screen's code as RECOMP EXIT (kind 2 = to the code, as
    # its LAUNCH OPTIONS -> Options Selected does); the game never sees Pad_Back on this screen itself
    for c in top:
        if c.tag == b'PkgR':
            c.data += build_msgr([(feng.fehash('Pad_Back'), [(2, feng.fehash(EXIT_EVENT), 0)])])
    for c in top:                         # wherever the HELP prompt is a message target, so are we
        if c.tag == b'Targ':
            out = []
            for t, v in feng.fields(c.data):
                if t == b'Mt':
                    vals = list(struct.unpack('<%dI' % (len(v) // 4), v))
                    vals += [src_guids[g] for g in vals[1:] if g in src_guids]
                    v = struct.pack('<%dI' % len(vals), *vals)
                out.append((t, v))
            c.data = feng.build_fields(out)
    return b''.join(c.build() for c in pk)


def patch_pause_options(data):
    pk = feng.parse_chunks(data)
    top = pk[0].kids
    objc = [c for c in top if c.tag == b'Obj\xcc'][0]
    objs = objc.kids
    adv = find_obj(objs, 'ADVANCED OPTIONS')
    game = find_obj(objs, 'GAME OPTIONS')
    adv_guid = feng.obj_info(adv.data)['guid']
    game_guid = feng.obj_info(game.data)['guid']
    guid = GUID_BASE + 1
    H = feng.fehash
    downs = [H('Pad_Down'), H('Pad_DownLeft'), H('Pad_DownRight')]
    ups = [H('Pad_Up'), H('Pad_UpLeft'), H('Pad_UpRight')]

    # the new button: flashes (its own 'accept') and fires RECOMP SELECTED; the list stays as it is
    new = clone_button(adv, guid, LABEL, LABEL, 24.0, 'ADVANCED OPTIONS SELECTED', RECOMP_EVENT,
                       [(1, H('accept'), guid)])
    # wrap-around: ADVANCED now goes down to us, we go down to GAME, and GAME goes up to us
    set_msgr(adv, lambda rs: [(m, [(k, guid if (m in downs and k == 256) else v, t) for k, v, t in r]) for m, r in rs])
    set_msgr(game, lambda rs: [(m, [(k, guid if (m in ups and k == 256) else v, t) for k, v, t in r]) for m, r in rs])
    i = objs.index(adv)
    objs.insert(i + 1, new)
    for o in objs:
        if o.tag == b'Butn':
            o.data = _u32(struct.unpack_from('<I', o.data)[0] + 1)

    # message routing: the button messages, and Pad_Down (we have a Pad_Down response now)
    for c in top:
        if c.tag == b'Targ':
            fs = feng.fields(c.data)
            out = []
            for t, v in fs:
                if t == b'Mt':
                    vals = list(struct.unpack('<%dI' % (len(v) // 4), v))
                    if adv_guid in vals[1:] and (vals[0] in (H('accept'), H('Button_Highlight'), H('Button_Pressed'),
                                                             H('Button_UnHighlight')) or vals[0] in downs):
                        vals.append(guid)
                    v = struct.pack('<%dI' % len(vals), *vals)
                out.append((t, v))
            c.data = feng.build_fields(out)
        if c.tag == b'MsgN':
            c.data += b'MN' + struct.pack('<H', len(_pad4(RECOMP_EVENT.encode() + b'\0'))) + \
                _pad4(RECOMP_EVENT.encode() + b'\0') + b'MC\x04\x00' + _u32(0)
    _ = game_guid
    return b''.join(c.build() for c in pk)


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--xbox', default=os.path.normpath(os.path.join(here, '..', '..', 'extracted')))
    ap.add_argument('--out', default=os.path.join(os.environ.get('LOCALAPPDATA', ''), 'NHLHitz2003', 'patches'))
    a = ap.parse_args()
    pkgs = feng.bundle_packages(os.path.join(a.xbox, 'FE', 'packages.cmn'))
    h, d = pkgs['PAUSE_LIST_OPTIONS.fng']
    pkgs['PAUSE_LIST_OPTIONS.fng'] = (h, patch_pause_options(d))
    h, d = pkgs['mainmenu.fng']
    pkgs['mainmenu.fng'] = (h, patch_main_menu(d))
    os.makedirs(os.path.join(a.out, 'FE'), exist_ok=True)
    dst = os.path.join(a.out, 'FE', 'packages.cmn')
    with open(dst, 'wb') as fh:
        fh.write(feng.write_bundle(pkgs))
    print('wrote', dst)


if __name__ == '__main__':
    main()
