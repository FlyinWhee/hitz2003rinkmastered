// Hitz Mod Studio: the uniform editor.
// The flat uniform sheet in the middle (drag the hem, the sleeve stripes, the sock
// bands and the crest right on it), the template's settings on the right. The sheet is the game's own
// texture layout (512x512 uniform + 256x256 name-and-number back), painted over the game's own cloth.

import { fontFace, fontBrowse } from './fontpick.js';
import { gutter } from './shell.js';
const SW = 776, SH = 512;                       // the preview: sheet (512) + 8 px + back (256)
// colour rows: [key, label, optional (empty = automatic), what automatic means]
const JERSEY_ROLES = [
  ['body', 'Jersey', false], ['c2', 'Main stripe', false], ['c3', 'Accent stripe', false], ['c4', 'Second accent', true, 'jersey'],
];
const COLLAR_ROLES = [['collar', 'Collar', true, 'main stripe'], ['collar_in', 'Inner band', true, 'none'], ['tab_col', 'Tab', true, 'jersey']];
const COLLAR_PLACE = [['', '', [['collar_in_w', 'Inner band width', 0, 12, 1]]]];
const ZONE_ROLES = [['zone_col', 'Inside', true, 'none'], ['zone_line', 'Line', true, 'none']];
const PANT_ROLES = [['pants', 'Pants', false]];
const PANT_PIC_ROLES = [['pant_img_col', 'Picture colour', true, 'its own colours']];
const GLOVE_ROLES = [['gloves', 'Hand', true, 'pants'], ['glove_cuff', 'Cuff', true, 'hand'], ['glove_fingers', 'Fingers', true, 'hand']];
const SOCK_ROLES = [['socks', 'Sock', true, 'jersey']];
// the fifth: the colour may be 'none' (that outline left out)
const NUMROLES = [['num_fill', 'Fill', true, '', false], ['num_in', 'Inner outline', true, '', true], ['num_out', 'Outer outline', true, '', true]];
const PLATE_ROLES = [['name_plate_fill', 'Box', true, 'stands out', true], ['name_plate_line', 'Outline', true, 'letters', true]];
const NAMEROLES = [['name_fill', 'Letters', true, 'number fill', false], ['name_out', 'Outline', true, 'inner outline', true]];
// the numbers on the arms (jerseys.arm_digits): their own colours (empty: the back number's), sizes in px of the arm window
const ANUMROLES = [['anum_fill', 'Fill', true, 'number fill', false], ['anum_in', 'Inner outline', true, 'number inner', true], ['anum_out', 'Outer outline', true, 'number outer', true]];
const ANUM_LOOK = [['', 'drawn at the jersey\'s own resolution: the arm patch is 32 px tall; outlines in px', [
  ['anum_size', 'Height (% of the patch)', 50, 100, 1], ['anum_width', 'Width (%)', 50, 150, 1],
  ['anum_in_w', 'Inner outline width', 0, 3, 0.5], ['anum_out_w', 'Outer outline width', 0, 3, 0.5]]]];
// the Numbers tab's Placement panel: every place in one spot (px; the back's 256, the arm patch's 38 x 32)
const PLACE_BACKNUM = [['Number', 'on the back', [['num_y', 'Up / down', -60, 60, 1], ['num_x', 'Left / right', -40, 40, 1], ['num_gap', 'Digit gap', 0, 24, 1]]]];
const PLACE_NAME = [['Name', 'on the back', [['name_y', 'Up / down', -100, 40, 1], ['name_x', 'Left / right', -40, 40, 1], ['name_gap', 'Letter spacing', 0, 8, 1]]]];
const PLACE_ARMS = [['Sleeve numbers', 'on both sleeves', [['anum_y', 'Up / down', -3, 3, 1], ['anum_x', 'Along the arm', -4, 4, 1], ['anum_gap', 'Digit gap', 0, 6, 1]]]];
// a font file's settings (jerseys.draw_glyphs); the game's own glyphs keep theirs
// where the game stamps them on the back (jerseys.back_layout), moved per team: px on the 256 back, y up
const SAMPLE = 'hitz.uniforms.sample';
const NUM_PLACE = [['', 'with a font picked: its outlines, size and weight', [['num_in_w', 'Inner outline width', 0, 8, 1, 'ttf'], ['num_out_w', 'Outer outline width', 0, 8, 1, 'ttf'],
  ['num_size', 'Height (% of its box)', 60, 100, 1, 'ttf'], ['num_width', 'Width (%)', 50, 150, 1, 'ttf'],
  ['num_wt', 'Weight (bolder, px)', 0, 3, 0.5, 'ttf'], ['num_slant', 'Slant (italic, °)', 0, 20, 1, 'ttf']]]];
const NAME_PLACE = [['', '', [['name_out_w', 'Outline width', 0, 6, 1, 'ttf'], ['name_h', 'Letter height (px; the game\'s 28)', 24, 38, 1, 'ttf'],
  ['name_size', 'Height (% of its box)', 60, 100, 1, 'ttf'], ['name_width', 'Width (%)', 50, 150, 1, 'ttf'],
  ['name_wt', 'Weight (bolder, px)', 0, 3, 0.5, 'ttf'], ['name_slant', 'Slant (italic, °)', 0, 20, 1, 'ttf']]]];
const PLATE_PLACE = [['', 'the same box for every player; it moves with the name', [['name_plate_w', 'Width (px)', 60, 240, 2], ['name_plate_pad', 'Above and below (px)', 0, 14, 1], ['name_plate_line_w', 'Outline width', 1, 6, 1]]]];
// a goalie design's settings (jerseys.GOALIE_KEYS): the team's, or an alternate's own (alt_goalie)
const GOALIE_KEYS = ['goalie', 'goalie_cols', 'goalie_style', 'goalie_pattern', 'goalie_wear', 'goalie_look', 'goalie_mask',
  'goalie_mask_logo', 'goalie_mask_img', 'goalie_mask_outline', 'goalie_mask_size', 'goalie_mask_dx', 'goalie_mask_dy'];
const KIT_ROWS = [['k:gloves', 'Gloves: hand', 'hand'], ['k:glove_cuff', 'Gloves: cuff', 'hand'], ['k:glove_fingers', 'Gloves: fingers', 'hand'], ['k:helmet', 'Helmet', 'shell']];   // over one of the game's jerseys (jerseys.KIT_KEYS)
const HELMET_ROLES = [['helmet', 'Shell', true, 'jersey']];
const ROLES =JERSEY_ROLES.concat(COLLAR_ROLES, ZONE_ROLES, PANT_ROLES, PANT_PIC_ROLES, GLOVE_ROLES, SOCK_ROLES, NUMROLES, NAMEROLES, PLATE_ROLES, ANUMROLES, HELMET_ROLES);
// a sock stripe's colour: one of the template's colours (follows it) or its own
// the team colours (the Jersey tab's Colours): anything else may follow one of them
const TEAM_ROLES = [['body', 'Jersey'], ['c2', 'Main stripe'], ['c3', 'Accent stripe'], ['c4', 'Second accent']];
// the goalie's: the home uniform's colours, and the away uniform's jersey (usually the white)
const GOALIE_ROLES = [['body', 'Home jersey'], ['c2', 'Main stripe'], ['c3', 'Accent stripe'], ['c4', 'Second accent'], ['away', 'Away jersey']];
const STRIPE_ROLES = [['body', 'Jersey'], ['c2', 'Main stripe'], ['c3', 'Accent stripe'], ['c4', 'Second accent'], ['pants', 'Pants'], ['socks', 'Sock'], ['none', 'No colour (a gap)']];
const HEM_PLACE = [['', '', [['hem_scale', 'Size', 0.4, 2.5, 0.05]]],
  ['Point', 'the stripes rise to a point at the middle (the Avalanche)', [['hem_peak', 'Front: rise (0: straight)', 0, 60, 1], ['hem_peak_back', 'Back: rise', 0, 60, 1]]]];
const SLEEVE_PLACE = [['', 'or drag the CUFF line on the sheet', [['sleeve_x', 'From cuff', 0, 110, 1], ['sleeve_scale', 'Size', 0.4, 2.5, 0.05],
    ['sleeve_top', 'Block top', 40, 128, 1, 'block']]],
  ['Slant', 'row: back 208, outside 250, front 283, underarm 308', [['sleeve_tilt', 'Tilt (0: none)', -60, 60, 1], ['sleeve_hi', 'Highest at', 188, 346, 1]]]];
// the helmet logo's sliders: [state key, label, min, max, the usual, tip]
const MASK_PLACE = [['goalie_mask_size', 'Logo size', 40, 220, 100, 'percent of the usual size'], ['goalie_mask_dx', 'Across', -24, 24, 0, 'forehead: to the right; sides: toward the back of the mask'],
  ['goalie_mask_dy', 'Up / down', -24, 24, 0, 'down the mask']];
const CREST_PLACE = [['Crest', 'drag it, or scroll over it to resize', [['crest_x', 'Across', 180, 332, 1], ['crest_y', 'Up / down', 300, 470, 1], ['crest_w', 'Size', 40, 190, 1]]],
  ['Shoulder patches', 'one each shoulder, top toward the neck', [['shoulder_x', 'Across', 112, 184, 1], ['shoulder_y', 'Up / down', 236, 292, 1], ['shoulder_w', 'Size', 14, 60, 1]]]];
// the same patches on the sleeves instead (shoulder_at 'sleeve': a logo between the sleeve stripes)
const SLEEVE_LOGO_PLACE = ['Shoulder patches', 'on the sleeves: one each arm, top toward the shoulder', [['sleeve_logo_x', 'Along the arm (from cuff)', 4, 124, 1],
  ['sleeve_logo_y', 'Around the arm (outside 250)', 200, 300, 1], ['shoulder_w', 'Size', 14, 60, 1]]];
// the shoulder zone (jerseys.ZONE_DEFAULTS): its shape, then where its edges run
const ZONE_PLACE = [['Front', 'or drag the FRONT line (a V: the neck dot)', [['zone_front', 'Down to (a V: its tip)', 228, 360, 1], ['zone_curve', 'Curve (down at the sides)', 0, 80, 1]]],
  ['Arm', 'or drag the ARM lines and the END line on the sleeves', [['zone_arm', 'Down the arm (0: a cap; 128: the cuff)', 0, 128, 1], ['zone_arm_front', 'Front edge (row)', 190, 346, 1],
    ['zone_arm_back', 'Back edge (188: round the back)', 188, 300, 1], ['zone_round', 'Rounding', 0, 60, 1]]],
  ['Back', 'or drag the BACK line on the back', [['zone_back', 'Depth at the middle', 0, 120, 1], ['zone_back_side', 'At the sides (0: meets the arm)', 0, 120, 1]]],
  ['Edge', '', [['zone_line_w', 'Line width', 0, 12, 1]]]];
// shapes to start from (the colours, the line and the stripes stay)
const ZONE_SHAPES = [
  ['yoke', 'Yoke', 'flat across the chest, a small cap', { zone_chest: 'flat', zone_front: 300, zone_curve: 0, zone_arm: 0, zone_round: 0, zone_end: 'round', zone_back: 31, zone_back_side: 0 }],
  ['cap', 'Rounded cap', 'the yoke with a round cap on the arm (the Oilers)', { zone_chest: 'flat', zone_front: 300, zone_curve: 0, zone_arm: 0, zone_round: 46, zone_end: 'round', zone_back: 31, zone_back_side: 0 }],
  ['v', 'V to the neck', 'down the arm, a V across the chest and the back (the Blue Jackets)', { zone_chest: 'v', zone_front: 293, zone_arm: 128, zone_arm_front: 289, zone_arm_back: 207, zone_round: 0, zone_end: 'round', zone_back: 40, zone_back_side: 0, zone_edges: 'both' }],
  ['cuff', 'Down to the cuff', 'the yoke and the outside of the arm to the cuff (the Jets away)', { zone_chest: 'flat', zone_front: 300, zone_curve: 0, zone_arm: 128, zone_arm_front: 282, zone_arm_back: 188, zone_round: 0, zone_end: 'round', zone_back: 31, zone_back_side: 0 }],
  ['elbow', 'To the elbow', 'a band down the arm flaring into the cuff stripes (the Flyers)', { zone_chest: 'flat', zone_front: 287, zone_curve: 0, zone_arm: 87, zone_arm_front: 295, zone_arm_back: 216, zone_round: 25, zone_end: 'flare', zone_back: 31, zone_back_side: 0 }],
];
const CLOTH_PLACE = [['', "the weave and vent holes (1 = the game's strength)", [['weave', 'Weave', 0, 3, 0.1]]]];
// kept in localStorage: the inspector's width (dragged or toggled), its last wide width, which sections
// are open, the stage's view
const OPEN = 'ue-open', VIEW = 'ue-view';
const RARE = ['cloth', 'numprev', 'galts'];                     // sections folded until opened
// sections that are a feature: an On/Off switch in the header; off, the section stays shut; on, it opens
// (and may still be folded). Their template key; pant_img is a picture's name ('' = none).
const FEATURES = { side: 'side_on', zone: 'zone_on', pant_pic: 'pant_img', arms: 'anum_on', plate: 'name_plate' };
const store = { get: (k, d) => { try { const v = localStorage.getItem(k); return v === null ? d : JSON.parse(v); } catch { return d; } },
  set: (k, v) => { try { if (v === null) localStorage.removeItem(k); else localStorage.setItem(k, JSON.stringify(v)); } catch { /* private mode */ } } };
const SIDE_PLACE = [['Placement', 'from the side seams', [['side_w', 'Front width', 0, 90, 1], ['side_back', 'Back width', 0, 90, 1],
  ['side_top', 'Top (armpit)', 290, 420, 1], ['side_arm', 'Under the arm', 0, 128, 1]]]];
const SOCK_PLACE = [['Stripes', 'or drag the SOCKS line on the sheet', [['sock_y', 'From top', 0, 120, 1]]]];
const PANT_PLACE = [['Side stripes', 'or drag the PANTS line on the sheet', [['pant_x', 'Around the leg', 20, 108, 1], ['waist_y', 'At the waist', 380, 480, 1]]]];
const PANT_PIC_PLACE = [['Picture', 'or drag it on the sheet; back at the left, front at the right', [['pant_img_x', 'Around the leg', 0, 128, 1], ['pant_img_y', 'Down the leg', 0, 192, 1],
  ['pant_img_w', 'Size', 8, 190, 1], ['pant_img_aspect', 'Width', 0.3, 3, 0.05], ['pant_img_rot', 'Turn', -180, 180, 1]]]];
const PANT_ASPECT = 2.2;     // the shell's texels are ~2.2x wider around the leg than down it (jerseys.PANT_ASPECT)
// one tab per piece; gloves and helmet share one (Gear) so the row stays short
const TABS = [['jersey', 'Jersey'], ['pants', 'Pants'], ['socks', 'Socks'], ['gear', 'Gear'], ['numbers', 'Numbers'], ['goalie', 'Goalies']];
const TAB_FOCUS = { pants: 'ppants', socks: 'psocks', gear: 'pgloveL' };
const REGIONS = [
  [128, 288, 256, 224, 'Jersey front'], [128, 0, 256, 228, 'Jersey back (upside down)'], [100, 228, 312, 72, 'Shoulders'],
  [0, 188, 128, 158, 'Sleeve'], [384, 188, 128, 158, 'Sleeve'], [0, 0, 128, 188, 'Pants'], [384, 0, 128, 128, 'Socks'],
  [384, 128, 128, 32, 'Collar'], [0, 424, 128, 88, 'Gloves'], [384, 346, 128, 166, 'Pants sides'], [520, 0, 256, 256, 'Back: name & number'], [520, 264, 128, 128, 'Helmet'],
];

const h = (s) => String(s).replace(/[&<>"]/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' })[c]);
const clamp = (v, a, b) => Math.max(a, Math.min(b, v));

// mount(root, ctx): the editor for one team, in root (a team page's tab). ctx: { api, mod, uni (the
// shared meta and per-team cache, core.state.uni), changed() (the team page's unsaved marks) }.
// Switching teams keeps the editor: load(abbr). destroy() before root is reused.
export async function mount(root, ctx, abbr) {
  const E = new Editor(root, ctx);
  await E.start(abbr);
  return E;
}

class Editor {
  constructor(root, ctx) {
    this.root = root; this.api = ctx.api; this.mod = ctx.mod; this.ctx = ctx; this.uni = ctx.uni;
    this.names = true; this.sample = store.get(SAMPLE, { name: 'MCDAVID', number: 97 });
    this.side = 'home'; this.view = store.get(VIEW, '3d'); this.regions = false; this.split = 256;
    this.active = 'body'; this.inflight = false; this.pending = false; this.sel = null;
  }

  // the team's uniforms live in the shared cache, so edits survive moving between teams and tabs
  get st() { return this.c.st; }
  set st(v) { this.c.st = v; }
  get saved() { return this.c.saved; }
  set saved(v) { this.c.saved = v; }

  async start(abbr) {
    this.meta = this.uni.meta = this.uni.meta || await this.api('/api/uniforms?mod=' + encodeURIComponent(this.mod));
    this.shell();
    await this.load(abbr);
  }

  destroy() {
    window.removeEventListener('keydown', this._keys);
    if (this.viewer) { this.viewer.dispose(); this.viewer = null; }
    this.gone = true;
  }

  // ------------------------------------------------------------------ layout
  shell() {
    this.root.innerHTML = `<div class="ue">
      <section class="ue-stage">
        <div class="ue-bar">
          <div class="ue-title"><span></span></div>
          <div class="ue-seg" data-g="mode" title="the game's own uniform (home and away swapped), or one drawn from a stripe template"><button data-v="keep">Game's</button><button data-v="template">Template</button></div>
          <div class="ue-seg" data-g="side"><button data-v="home" title="home: the dark uniform">Home</button><button data-v="away" title="away: the white uniform">Away</button><button data-v="alt" title="the alternate (third) jersey: offered from the start, no unlock; the unlockable throwbacks stay as they are">Alternate</button></div>
          <div class="ue-seg" data-g="altmode" title="the alternate jersey: none, one of the game's own, or one drawn from a stripe template"><button data-v="off">None</button><button data-v="game">Game's</button><button data-v="template">Template</button></div>
        </div>
        <div class="ue-canvas-wrap"></div>
        <div class="ue-viewbar">
          <div class="ue-seg" data-g="view"><button data-v="both" title="the player model and the sheet side by side">3D + sheet</button><button data-v="edit">Sheet</button><button data-v="3d">3D</button><button data-v="compare" title="the game's own sheet against the template">Compare</button><button data-v="fan" title="the crowd's jersey: the picture the fans in the stands wear">Fans</button></div>
          <label class="ue-toggle" title="outline the sheet's regions"><input type="checkbox" class="ue-reg"> Regions</label>
        </div></section>
      <aside class="ue-insp"><div class="ue-gutter" title="drag to widen the panel · double-click: back to normal"></div><button class="ue-iconbtn ue-widebtn"></button><div class="ue-insp-body"></div>
        <div class="ue-foot"><div class="ue-status"></div>
          <div class="row"><button class="ue-btn ghost ue-copy" title="everything (stripes, placement, pictures, other colours) except the other side's four team colours: whatever follows a team colour takes the other side's"></button><button class="ue-btn ghost ue-copyall" title="the whole jersey, colours included (the team's Revert undoes it)"></button><span style="flex:1"></span><button class="ue-btn ghost ue-reset" title="back to the starting draft">Reset to draft</button></div>
        </div></aside></div>`;
    const R = this.root;
    R.querySelectorAll('.ue-seg').forEach(g => g.onclick = e => { const b = e.target.closest('button'); if (!b || b.disabled) return; this.seg(g.dataset.g, b.dataset.v); });
    R.querySelector('.ue-reg').onchange = e => { this.regions = e.target.checked; this.overlay(); };
    R.querySelector('.ue-reset').onclick = () => this.reset();
    R.querySelector('.ue-copy').onclick = () => this.copySide();
    R.querySelector('.ue-copyall').onclick = () => this.copySide(true);
    window.addEventListener('keydown', this._keys = e => this.keys(e));
    gutter(R.querySelector('.ue'));
  }

  // the team shown: its uniforms from the cache (as last edited), else from the mod
  async load(ab) {
    this.team = ab; this.look = null;
    let c = this.uni.cache[ab];
    if (!c) {
      const st = await this.api('/api/uniform?mod=' + encodeURIComponent(this.mod) + '&abbr=' + ab);
      const extras = {};
      for (const k of ['palette', 'crest_aspect', 'art', 'nhl', 'fonts', 'own_font', 'ttfs', 'game_alt', 'game_jerseys']) { extras[k] = st[k]; delete st[k]; }
      c = this.uni.cache[ab] = { st, saved: JSON.stringify(st), extras };
      if (extras.ttfs) this.uni.ttfs = extras.ttfs;
    }
    if (this.gone || this.team !== ab) return;          // left, or another team picked meanwhile
    this.c = c;
    const x = c.extras;
    this.palette = x.palette || []; this.aspect = x.crest_aspect || 1; this.art = x.art || []; this.nhl = x.nhl || [];
    this.fonts = x.fonts || []; this.ownFont = x.own_font || ''; this.ttfs = this.uni.ttfs || x.ttfs || [];
    this.render();
  }

  // after the team page saved or reverted these uniforms
  refresh() { if (this.c) { this.info().mode = this.st.mode; this.render(); } }

  t() { return this.gameAlt() && this.num() || this.st[this.side]; }     // (the numbers over one of the game's jerseys: only those keys)
  // the Alternate side shows one of the game's jerseys (used, or only looked at)
  gameAlt() { return this.side === 'alt' && !this.tmplOn(); }
  num() { return (this.st.alt_num || {})[this.altCode()]; }
  // the side shown is drawn from a template (home and away: the team's mode; the alternate: its own)
  tmplOn() { return this.side === 'alt' ? !this.look && this.st.alt_mode === 'template' : this.st.mode === 'template'; }
  altName() { const j = this.jersey(this.look || (this.st.alt_mode === 'game' && this.altCode()));
    return (j ? j.name : { off: 'none', game: "the game's own", template: 'template' }[this.st.alt_mode] || 'none') + (this.look ? ' (only looking)' : ''); }
  // the jerseys the game holds for this team (its alternate, its 2003 pair, the throwbacks); the one that is
  // the alternate in Game's mode; this.look: one only looked at on the stage, nothing changed
  jerseys() { return this.c.extras.game_jerseys || []; }
  jersey(code) { return this.jerseys().find(j => j.code === code); }
  altCode() { return this.st.alt_pick || (this.c.extras.game_alt ? '3' : ''); }
  useJersey(code) { this.st.alt_pick = code === '3' ? '' : code; this.st.alt_mode = 'game'; this.look = null; this.render(); }
  dirty() { return this.saved && JSON.stringify(this.st) !== this.saved; }
  info() { return this.meta.teams.find(x => x.abbr === this.team); }

  seg(g, v) {
    if (g !== 'view') this.look = null;
    if (g === 'mode') { this.st.mode = v; this.render(); }
    if (g === 'side') { this.side = v; this.render(); }
    if (g === 'altmode') { if (v === 'game' && !this.altCode()) { const first = this.jerseys().find(j => /^\d\d$/.test(j.code)) || this.jerseys()[0]; if (!first) return; this.st.alt_pick = first.code; }
      this.st.alt_mode = v; this.render(); }
    if (g === 'view') { this.view = v; store.set(VIEW, v); this.root.querySelectorAll('.ue-seg[data-g=view] button').forEach(b => b.classList.toggle('on', b.dataset.v === v)); this.stage(); }
  }

  // ------------------------------------------------------------------ everything for the team
  render() {
    const R = this.root, tmpl = this.tmplOn(), alt = this.side === 'alt';
    R.querySelector('.ue-title span').textContent = alt ? 'Alternate · ' + this.altName()
      : (tmpl ? 'Template' : "The game's uniform") + ' · ' + (this.side === 'home' ? 'home (dark)' : 'away (white)');
    if (!tmpl && this.view === 'compare') this.view = 'both';
    if (alt && this.view === 'fan') this.view = 'both';            // the crowd wears home and away only
    R.querySelector('.ue-seg[data-g=mode]').style.display = alt ? 'none' : '';
    R.querySelector('.ue-seg[data-g=altmode]').style.display = alt ? '' : 'none';
    R.querySelectorAll('.ue-seg').forEach(g => {
      const cur = { mode: this.st.mode, altmode: this.st.alt_mode, side: this.side, view: this.view }[g.dataset.g];
      g.querySelectorAll('button').forEach(b => { b.classList.toggle('on', b.dataset.v === cur);
        if (g.dataset.g === 'view' && b.dataset.v === 'compare') b.style.display = tmpl ? '' : 'none';
        if (g.dataset.g === 'view' && b.dataset.v === 'fan') b.style.display = alt ? 'none' : '';
        if (g.dataset.g === 'altmode' && b.dataset.v === 'game') { b.disabled = !this.jerseys().length;
          b.title = b.disabled ? 'the game has no jerseys for this team: draw one from a template' : "one of the game's own jerseys for this team: its 2003 alternate or a throwback"; } });
    });
    R.querySelector('.ue-reg').parentElement.style.display = tmpl ? '' : 'none';
    const to = this.side === 'home' ? 'away' : 'home';
    R.querySelector('.ue-copy').textContent = alt ? 'Copy all from home' : `Copy to ${to}, keep its team colours`;
    R.querySelector('.ue-copyall').textContent = alt ? 'Copy all from away' : `Copy all to ${to}`;
    for (const c of ['.ue-copy', '.ue-copyall']) R.querySelector(c).style.display = tmpl ? '' : 'none';
    this.inspector();
    this.stage();
    this.footer();
  }

  footer(msg, ok) {
    const s = this.root.querySelector('.ue-status');
    if (!s) return;
    s.className = 'ue-status' + (ok ? ' ok' : '');
    s.innerHTML = msg || (this.dirty() ? '<span class="ue-dirty"></span>Uniforms changed · save the team to build them' : 'Uniforms as saved in the mod');
    if (this.ctx.changed) this.ctx.changed();
  }

  changed(previewToo = true) {
    this.footer();
    if (previewToo) this.preview();
    this.overlay();
  }

  // ------------------------------------------------------------------ stage
  stage() {
    const W = this.root.querySelector('.ue-canvas-wrap');
    const tmpl = this.tmplOn(), gameSide = this.side === 'alt' ? this.look || this.altCode() : this.side === 'home' ? 'a' : 'h';    // the game's dark one is worn at home
    if (this.side === 'alt' && !this.look && this.st.alt_mode === 'off') {        // nothing to show: no alternate
      if (this.viewer) { this.viewer.dispose(); this.viewer = null; }
      this.img = null; this.svg = null; this.canvas = null;
      W.innerHTML = `<div class="ue-under"><div class="ue-hint">No alternate jersey: the team has home and away, and the throwbacks a player unlocks.${this.jerseys().length ? " Click one of the game's jerseys in the panel to look at it." : ''}</div></div>`;
      return;
    }
    const origUrl = (side, part = '') => `/api/uniform/original.png?abbr=${this.team}&side=${side}${part ? '&part=' + part : ''}`;
    const v = this.view, with3d = v === 'both' || v === '3d', withSheet = v !== '3d' && v !== 'fan';
    // the 3D view is kept when it shows the same model (another team, side or mode): no new WebGL scene,
    // and the camera stays where it was put
    const kind = this.goalieView ? 'goalie' : 'skater';
    let kept = null;
    if (this.viewer && with3d && this.viewerKind === kind) { kept = W.querySelector('.ue-3d'); if (kept) kept.remove(); }
    if (this.viewer && !kept) { this.viewer.dispose(); this.viewer = null; }
    this.img = null; this.svg = null; this.canvas = null;
    const model = `<div class="ue-3d"><div class="ue-3d-views">${['front', 'back', 'left', 'three'].map(k => `<button data-cam="${k}">${{ front: 'Front', back: 'Back', left: 'Side', three: '¾' }[k]}</button>`).join('')}</div>
      <div class="ue-3d-hint">Drag to turn · scroll to zoom · right-drag to move</div></div>`;
    let sheet = '';
    if (withSheet && tmpl) sheet = `<div class="ue-canvas"><img class="sheet" alt="">${v === 'compare' ? `<img class="orig" src="${origUrl(gameSide)}">` : ''}
      <svg viewBox="0 0 ${SW} ${SH}"></svg></div>`;
    if (withSheet && this.gameAlt()) sheet = `<div class="ue-keepsheet one"><img alt=""></div>`;
    else if (withSheet && !tmpl) sheet = `<div class="ue-keepsheet"><img src="${origUrl(gameSide)}" alt=""><img src="${origUrl(gameSide, 'BAK')}" alt=""></div>`;
    if (v === 'fan') sheet = `<div class="ue-fan"><img alt=""><p class="ue-note"></p></div>`;
    W.innerHTML = `<div class="ue-stagebox v-${v}">${with3d ? model : ''}${sheet}</div>
      <div class="ue-under"><div class="ue-hint">${!tmpl && this.side === 'alt' ? (this.look ? 'Only looking: use it as the alternate with the button in the panel' : "One of the game's own jerseys: offered from the start, no unlock")
        : !tmpl ? "The game's own uniform, as worn " + (this.side === 'home' ? 'at home' : 'away') + ' after the swap'
        : v === 'fan' ? 'The picture the fans in the stands wear (256 x 128, as the game draws it): the jersey, then the fan’s jeans, hands and face'
        : v === 'compare' ? "Drag the divider: left the game's own, right the template"
        : this.goalieView && v !== 'sheet' ? 'The goalie as a match shows him, in his kit and the template’s jersey'
        : v === '3d' ? 'The template on the game\u2019s skater · switch to 3D + sheet to drag the stripes and crest'
        : 'Drag the gold handles · scroll over the crest to resize · arrow keys nudge the last one moved'}</div>
      <div class="ue-coord"></div></div>`;
    if (withSheet && tmpl) {
      this.canvas = W.querySelector('.ue-canvas');
      this.svg = W.querySelector('svg');
      this.img = W.querySelector('img.sheet');
      if (this.lastUrl) this.img.src = this.lastUrl;
      this.svg.onmousemove = e => this.hover(e);
      this.svg.onmouseleave = () => { W.querySelector('.ue-coord').textContent = ''; };
    }
    // the model dressed as this team: its gear, the game's own textures or (a template's) the preview's
    const dress = vw => vw.ready.then(() => {
      if (this.viewer !== vw) return;
      if (this.goalieView) vw.setGear(this.gearUrls());
      if (this.gameAlt()) return;                         // gamePreview dresses it
      if (!tmpl) { const hl = new Image(); hl.onload = () => vw.setHelmet(hl); hl.src = origUrl(gameSide, 'HE'); if (vw.setArms) vw.setArms(false); }   // a template's comes with its preview
      if (tmpl) { if (this.prevImg && this.prevImg.complete) vw.setTexture(this.prevImg); }
      else {
        const a = new Image(), b = new Image();
        a.onload = () => vw.setTextures(a, null); b.onload = () => vw.setTextures(null, b);
        a.src = origUrl(gameSide); b.src = origUrl(gameSide, 'BAK');
      }
    });
    if (with3d && kept) {
      W.querySelector('.ue-3d').replaceWith(kept);
      this.viewer.resize(); dress(this.viewer);
    } else if (with3d) {
      const box = W.querySelector('.ue-3d');
      import('/static/model3d.js').then(m => {
        if (!box.isConnected) return;
        const vw = this.viewer = new m.Viewer(box, kind);
        this.viewerKind = kind;
        dress(vw);
        box.querySelectorAll('[data-cam]').forEach(b => b.onclick = () => vw.view(b.dataset.cam));
        if (tmpl && TAB_FOCUS[this.tab] && !this.goalieView) vw.focus(TAB_FOCUS[this.tab]);
        else if (this.tab === 'numbers' && !this.goalieView) vw.view('back');
      }).catch(e => { box.innerHTML = '<p class="ue-note" style="padding:16px">The 3D view could not start: ' + h(e.message) + '</p>'; });
    }
    if (tmpl) { this.preview(); this.overlay(); this.compareClip(); }
    if (this.gameAlt()) this.gamePreview();
    this.fan();
  }

  // the Fans view: the crowd's picture for this side (a template's is painted from it; else the game's, swapped)
  async fan() {
    const box = this.root.querySelector('.ue-fan');
    if (!box) return;
    const n = this._fanN = (this._fanN || 0) + 1;
    const r = await fetch('/api/uniform/fan', { method: 'POST', headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ mod: this.mod, abbr: this.team, side: this.side, t: this.tmplOn() ? this.t() : null }) });
    if (n !== this._fanN || !box.isConnected) return;
    const img = box.querySelector('img'), note = box.querySelector('p');
    if (!r.ok) { img.style.display = 'none'; note.textContent = 'The game has no fan picture for this team (only its 30 teams of 2003 have one).'; return; }
    if (this._fanUrl) URL.revokeObjectURL(this._fanUrl);
    img.style.display = ''; note.textContent = ''; img.src = this._fanUrl = URL.createObjectURL(await r.blob());
  }

  pt(e) {
    const r = this.svg.getBoundingClientRect();
    return [(e.clientX - r.left) * SW / r.width, (e.clientY - r.top) * SH / r.height];
  }

  hover(e) {
    const [x, y] = this.pt(e);
    const reg = REGIONS.find(([a, b, w, hh]) => x >= a && x < a + w && y >= b && y < b + hh);
    const c = this.root.querySelector('.ue-coord');
    if (c) c.textContent = `${Math.round(x)}, ${Math.round(y)}${reg ? ' · ' + reg[4] : ''}`;
  }

  // the style has a block (a band running up the sleeve), which stops at sleeve_top
  hasBlock() { return this.stripes('sleeve').some(([w]) => w === 'rest'); }

  // a picture's height / width: one of the team's own, or ('' or gone) its logo
  aspectOf(name) { const p = name && this.art.concat(this.nhl).find(x => x.name === name); return p ? p.h / p.w : this.aspect; }

  // the two shoulder patches' boxes on the sheet [x, y, w, h], left first: the logo fitted in a
  // shoulder_w square, then turned a quarter (its height runs across the sheet); on the sleeves or the shoulders
  shoulderBoxes() {
    const t = this.t(), a = this.aspectOf(t.shoulder_img), s = t.shoulder_w;
    const fw = a >= 1 ? s / a : s, fh = a >= 1 ? s : s * a;
    const [px, py] = this.onSleeves() ? [t.sleeve_logo_x, t.sleeve_logo_y] : [t.shoulder_x, t.shoulder_y];
    return [px, 512 - px].map(x => [x - fh / 2, py - fw / 2, fh, fw]);
  }

  onSleeves() { return this.t().shoulder_at === 'sleeve'; }
  crestPlace() { return this.onSleeves() ? [CREST_PLACE[0], SLEEVE_LOGO_PLACE] : CREST_PLACE; }

  // the middle of the sleeve stripes (px from the cuff) at the logo's row, a tilt included (jerseys.sleeve_centre)
  sleeveCentre() {
    const t = this.t(), y = +t.sleeve_logo_y;
    const sum = this.stripes('sleeve').filter(([w]) => w !== 'rest').reduce((n, [w]) => n + +w, 0);
    let x = +t.sleeve_x + sum * +t.sleeve_scale / 2;
    if (t.sleeve_tilt && t.sleeve_x > 0) {
      const u = (y + 0.5 - t.sleeve_hi) / 158;
      x += t.sleeve_tilt * (t.sleeve_slant === 'straight' ? 1 - 4 * Math.abs(u + 0.5 - Math.floor(u + 0.5) - 0.5) : Math.cos(2 * Math.PI * u));
    }
    return Math.round(clamp(x, 4, 124));
  }

  crestBox() {
    const t = this.t(), a = this.aspectOf(t.crest_img);
    let w = t.crest_w, hh = w * a;
    if (a > 1.45) { hh = w * 1.45; w = hh / a; }
    return [t.crest_x - w / 2, t.crest_y - hh / 2, w, hh];
  }

  overlay() {
    if (!this.svg || !this.svg.isConnected || !this.tmplOn()) return;
    const t = this.t(), sx = t.sleeve_x;
    const tag = (x, y, s) => `<rect class="tagbg" x="${x}" y="${y - 8}" width="${s.length * 6.2 + 8}" height="15" rx="3"/><text class="tag" x="${x + 4}" y="${y + 3}">${s}</text>`;
    let s = '';
    if (this.regions) s += `<g class="ue-region">${REGIONS.map(([x, y, w, hh, n]) => `<rect x="${x}" y="${y}" width="${w}" height="${hh}"/><text x="${x + 5}" y="${y + 15}">${n}</text>`).join('')}</g>`;
    if (this.view === 'compare') {
      s += `<g class="ue-split" data-h="split"><line x1="${this.split}" y1="0" x2="${this.split}" y2="512"/><line class="hit" x1="${this.split}" y1="0" x2="${this.split}" y2="512" stroke="transparent" stroke-width="18"/><circle cx="${this.split}" cy="256" r="9"/></g>`;
    } else {
      const [cx, cy, cw, ch] = this.crestBox();
      const pf = +t.hem_peak || 0, pb = +t.hem_peak_back || 0, by = 512 - t.hem_y;   // the pointed hem: a chevron
      s += `<g class="ue-h" data-h="hem"><line class="hit" x1="128" y1="${t.hem_y}" x2="384" y2="${t.hem_y}"/><polyline class="line" points="128,${t.hem_y} 256,${t.hem_y - pf} 384,${t.hem_y}"/>${tag(132, t.hem_y - 12, 'HEM')}</g>`;
      s += `<polyline points="128,${by} 256,${by + pb} 384,${by}" fill="none" stroke="#e8b53c60" stroke-dasharray="3 5" vector-effect="non-scaling-stroke"/>`;
      s += `<polyline points="520,${by} 648,${by + pb} 776,${by}" fill="none" stroke="#e8b53c60" stroke-dasharray="3 5" vector-effect="non-scaling-stroke"/>`;
      const slant = y => { const u = (y - t.sleeve_hi) / 158; return t.sleeve_slant === 'straight' ? 1 - 4 * Math.abs(u + 0.5 - Math.floor(u + 0.5) - 0.5) : Math.cos(2 * Math.PI * u); };
      const wave = (x, dir) => { const pts = []; for (let y = 188; y <= 346; y += 2) pts.push(`${x + dir * (t.sleeve_tilt || 0) * slant(y)},${y}`); return pts.join(' '); };
      for (const x of [sx, 512 - sx]) s += `<g class="ue-h" data-h="sleeve"><line class="hit" x1="${x}" y1="188" x2="${x}" y2="346"/>${t.sleeve_tilt && sx > 0 ? `<polyline class="line" points="${wave(x, x < 256 ? 1 : -1)}"/>` : `<line class="line" x1="${x}" y1="188" x2="${x}" y2="346"/>`}${tag(x < 256 ? x + 4 : x - 52, 200, 'CUFF')}</g>`;
      if (this.hasBlock()) for (const x of [t.sleeve_top, 512 - t.sleeve_top]) s += `<g class="ue-h" data-h="top"><line class="hit" x1="${x}" y1="188" x2="${x}" y2="346"/><line class="line" x1="${x}" y1="188" x2="${x}" y2="346"/>${tag(x < 256 ? x - 34 : x + 4, 334, 'TOP')}</g>`;
      if ((t.pant_stripes || []).length) s += `<g class="ue-h" data-h="pant"><line class="hit" x1="${t.pant_x}" y1="0" x2="${t.pant_x}" y2="192"/><line class="line" x1="${t.pant_x}" y1="0" x2="${t.pant_x}" y2="192"/>${tag(t.pant_x + 4, 6, 'PANTS')}</g>`;
      s += `<g class="ue-h" data-h="sock"><line class="hit" x1="384" y1="${t.sock_y}" x2="512" y2="${t.sock_y}"/><line class="line" x1="384" y1="${t.sock_y}" x2="512" y2="${t.sock_y}"/>${tag(388, t.sock_y - 12, 'SOCKS')}</g>`;
      if (t.side_on) {
        for (const x of [[128, 128 + t.side_w], [384 - t.side_w, 384]]) s += `<g class="ue-h" data-h="sidetop"><line class="hit" x1="${x[0]}" y1="${t.side_top}" x2="${x[1]}" y2="${t.side_top}"/><line class="line" x1="${x[0]}" y1="${t.side_top}" x2="${x[1]}" y2="${t.side_top}"/></g>`;
      }
      if (t.zone_on) {                                   // the shoulder zone: its front, its edges down the arm, its end, the back
        const hl = (k, x1, y1, x2, y2, label) => `<g class="ue-h" data-h="${k}"><line class="hit" x1="${x1}" y1="${y1}" x2="${x2}" y2="${y2}"/><line class="line" x1="${x1}" y1="${y1}" x2="${x2}" y2="${y2}"/>${label || ''}</g>`;
        if (t.zone_chest === 'flat') s += hl('zfront', 128, t.zone_front, 384, t.zone_front, tag(300, t.zone_front - 12, 'FRONT'));
        if (t.zone_chest === 'v') s += `<g class="ue-h ue-knob" data-h="zfront"><circle class="hit" cx="256" cy="${t.zone_front}" r="9"/><circle class="dot" cx="256" cy="${t.zone_front}" r="4.5"/></g>`;
        if (t.zone_arm > 0) {
          const e = 128 - t.zone_arm;
          for (const [a, b] of [[e, 128], [384, 512 - e]]) {
            s += hl('zafront', a, t.zone_arm_front, b, t.zone_arm_front, a < 256 ? tag(a + 4, t.zone_arm_front + 12, 'ARM') : '');
            s += hl('zaback', a, t.zone_arm_back, b, t.zone_arm_back);
          }
          if (e > 0) for (const x of [e, 512 - e]) s += hl('zend', x, t.zone_arm_back, x, t.zone_arm_front, x < 256 ? tag(x + 4, t.zone_arm_back - 12, 'END') : '');
        }
        s += hl('zback', 520, 256 - t.zone_back, 776, 256 - t.zone_back, tag(524, 256 - t.zone_back - 12, 'BACK'));
      }
      if (t.shoulder_on) for (const [x, y, w, hh] of this.shoulderBoxes()) s += `<g class="ue-crest ue-shoulder"><rect class="box" data-h="shoulder" x="${x}" y="${y}" width="${w}" height="${hh}" rx="2"/></g>`;
      if (t.pant_img) { const w = t.pant_img_w, bw = w * (t.pant_img_aspect ?? 1) / PANT_ASPECT; s += `<g class="ue-crest ue-pantpic"><rect class="box" data-h="pantpic" x="${t.pant_img_x - bw / 2}" y="${t.pant_img_y - w / 2}" width="${bw}" height="${w}" rx="2"/></g>`; }
      if (t.crest_on) s += `<g class="ue-crest"><rect class="box" data-h="crest" x="${cx}" y="${cy}" width="${cw}" height="${ch}" rx="3"/><rect class="knob" data-h="size" x="${cx + cw - 5}" y="${cy + ch - 5}" width="10" height="10" rx="2"/></g>`;
    }
    this.svg.innerHTML = s;
    this.svg.querySelectorAll('[data-h]').forEach(el => el.onmousedown = e => this.drag(e, el.dataset.h, el.closest('.ue-h')));
    const crest = this.svg.querySelector('.ue-crest:not(.ue-shoulder):not(.ue-pantpic)');
    const pp = this.svg.querySelector('.ue-pantpic');
    if (pp) pp.onwheel = e => { e.preventDefault(); this.set('pant_img_w', clamp(Math.round(t.pant_img_w * (e.deltaY < 0 ? 1.06 : 0.94)), 8, 190), true); };
    if (crest) crest.onwheel = e => { e.preventDefault(); this.set('crest_w', clamp(t.crest_w * (e.deltaY < 0 ? 1.05 : 0.95), 40, 190), true); };
    this.svg.querySelectorAll('.ue-shoulder').forEach(g => g.onwheel = e => { e.preventDefault(); this.set('shoulder_w', clamp(Math.round(t.shoulder_w * (e.deltaY < 0 ? 1.06 : 0.94)), 14, 60), true); });
  }

  drag(e, kind, g) {
    e.preventDefault();
    const t = this.t(), [x0, y0] = this.pt(e);
    const start = { hem_y: t.hem_y, sleeve_x: t.sleeve_x, sleeve_top: t.sleeve_top, sock_y: t.sock_y, crest_x: t.crest_x, crest_y: t.crest_y, crest_w: t.crest_w,
      shoulder_x: t.shoulder_x, shoulder_y: t.shoulder_y, sleeve_logo_x: t.sleeve_logo_x, sleeve_logo_y: t.sleeve_logo_y, side_top: t.side_top, pant_x: t.pant_x, pant_img_x: t.pant_img_x, pant_img_y: t.pant_img_y,
      zone_front: t.zone_front, zone_arm: t.zone_arm, zone_arm_front: t.zone_arm_front, zone_arm_back: t.zone_arm_back, zone_back: t.zone_back, split: this.split };
    const rightSleeve = (kind === 'sleeve' || kind === 'top' || kind === 'shoulder' || kind === 'zend') && x0 > 256;
    this.sel = kind; if (g) g.classList.add('drag');
    const move = ev => {
      const [x, y] = this.pt(ev), dx = x - x0, dy = y - y0;
      if (kind === 'hem') this.set('hem_y', Math.round(clamp(start.hem_y + dy, 300, 512)));
      if (kind === 'sleeve') this.set('sleeve_x', Math.round(clamp(start.sleeve_x + (rightSleeve ? -dx : dx), 0, 120)));
      if (kind === 'top') this.set('sleeve_top', Math.round(clamp(start.sleeve_top + (rightSleeve ? -dx : dx), 40, 128)));
      if (kind === 'sock') this.set('sock_y', Math.round(clamp(start.sock_y + dy, 0, 127)));
      if (kind === 'crest') { this.set('crest_x', Math.round(clamp(start.crest_x + dx, 140, 372))); this.set('crest_y', Math.round(clamp(start.crest_y + dy, 290, 490))); }
      if (kind === 'size') this.set('crest_w', Math.round(clamp(start.crest_w + dx * 2, 40, 190)));
      if (kind === 'sidetop') this.set('side_top', Math.round(clamp(start.side_top + dy, 290, 420)));
      if (kind === 'zfront') this.set('zone_front', Math.round(clamp(start.zone_front + dy, 228, 360)));
      if (kind === 'zafront') this.set('zone_arm_front', Math.round(clamp(start.zone_arm_front + dy, Math.max(190, t.zone_arm_back + 1), 346)));
      if (kind === 'zaback') this.set('zone_arm_back', Math.round(clamp(start.zone_arm_back + dy, 188, Math.min(300, t.zone_arm_front - 1))));
      if (kind === 'zend') this.set('zone_arm', Math.round(clamp(start.zone_arm - (rightSleeve ? -dx : dx), 1, 128)));
      if (kind === 'zback') this.set('zone_back', Math.round(clamp(start.zone_back - dy, 0, 120)));
      if (kind === 'pantpic') { this.set('pant_img_x', Math.round(clamp(start.pant_img_x + dx, 0, 128))); this.set('pant_img_y', Math.round(clamp(start.pant_img_y + dy, 0, 192))); }
      if (kind === 'pant') this.set('pant_x', Math.round(clamp(start.pant_x + dx, 20, 108)));
      if (kind === 'shoulder' && this.onSleeves()) { this.set('sleeve_logo_x', Math.round(clamp(start.sleeve_logo_x + (rightSleeve ? -dx : dx), 4, 124))); this.set('sleeve_logo_y', Math.round(clamp(start.sleeve_logo_y + dy, 200, 300))); }
      else if (kind === 'shoulder') { this.set('shoulder_x', Math.round(clamp(start.shoulder_x + (rightSleeve ? -dx : dx), 112, 184))); this.set('shoulder_y', Math.round(clamp(start.shoulder_y + dy, 236, 292))); }
      if (kind === 'split') { this.split = clamp(start.split + dx, 0, 512); this.compareClip(); this.overlay(); }
    };
    const up = () => { window.removeEventListener('mousemove', move); window.removeEventListener('mouseup', up); this.overlay(); };
    window.addEventListener('mousemove', move); window.addEventListener('mouseup', up);
  }

  compareClip() {
    const o = this.root.querySelector('img.orig');
    if (o) o.style.clipPath = `inset(0 ${(1 - this.split / 512) * 100}% 0 0)`;
  }

  keys(e) {
    if (!this.root.querySelector('.ue')) { window.removeEventListener('keydown', this._keys); return; }   // the tab was left
    if (!this.sel || /INPUT|SELECT|TEXTAREA/.test(document.activeElement.tagName) || !this.tmplOn()) return;
    const d = e.shiftKey ? 5 : 1, t = this.t();
    const k = { ArrowUp: [0, -d], ArrowDown: [0, d], ArrowLeft: [-d, 0], ArrowRight: [d, 0] }[e.key];
    if (!k) return;
    e.preventDefault();
    if (this.sel === 'hem') this.set('hem_y', clamp(t.hem_y + k[1], 300, 512));
    if (this.sel === 'sleeve') this.set('sleeve_x', clamp(t.sleeve_x + k[0], 0, 120));
    if (this.sel === 'top') this.set('sleeve_top', clamp(t.sleeve_top + k[0], 40, 128));
    if (this.sel === 'sock') this.set('sock_y', clamp(t.sock_y + k[1], 0, 127));
    if (this.sel === 'crest') { this.set('crest_x', t.crest_x + k[0]); this.set('crest_y', t.crest_y + k[1]); }
    if (this.sel === 'size') this.set('crest_w', clamp(t.crest_w + k[0] + k[1], 40, 190));
    if (this.sel === 'shoulder' && this.onSleeves()) { this.set('sleeve_logo_x', clamp(t.sleeve_logo_x + k[0], 4, 124)); this.set('sleeve_logo_y', clamp(t.sleeve_logo_y + k[1], 200, 300)); }
    else if (this.sel === 'shoulder') { this.set('shoulder_x', clamp(t.shoulder_x + k[0], 112, 184)); this.set('shoulder_y', clamp(t.shoulder_y + k[1], 236, 292)); }
  }

  set(k, v, fromWheel) {
    this.t()[k] = typeof v === 'number' ? Math.round(v * 100) / 100 : v;
    const r = this.root.querySelector(`input[type=range][data-k="${k}"]`), n = this.root.querySelector(`input[type=number][data-k="${k}"]`);
    if (r) r.value = this.t()[k];
    if (n) n.value = this.t()[k];
    const g = k === 'hem_y' && this.root.querySelector('input[data-hemgap]');
    if (g && document.activeElement !== g) g.value = 512 - this.t()[k];
    this.changed();
    if (fromWheel) this.overlay();
  }

  // one of the game's jerseys on the stage: its sheet, back with the sample name and number, helmet and arms in one
  // picture laid out as a template's preview; the gloves, helmet and numbers the mod's, unless only looked at
  gamePreview() {
    clearTimeout(this._gpv);
    this._gpv = setTimeout(async () => {
      if (this.gone || !this.gameAlt() || !(this.look || this.altCode())) return;
      const n = this._gpn = (this._gpn || 0) + 1, num = !this.look && this.num() && this.num().on ? this.num() : null, team = this.team;
      const r = await fetch('/api/uniform/game_preview', { method: 'POST', headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ mod: this.mod, abbr: team, code: this.look || this.altCode(), kit: this.look ? {} : this.kit(), num, names: this.names ? this.sample : null }) });
      if (!r.ok || n !== this._gpn || !this.gameAlt() || team !== this.team) return;
      const im = new Image(), old = this._gpu, u = this._gpu = URL.createObjectURL(await r.blob());
      im.onload = async () => {
        const flat = this.root.querySelector('.ue-keepsheet.one img');
        if (flat) flat.src = u;
        for (let i = 0; i < 40 && !this.viewer && this.view !== 'edit' && n === this._gpn; i++) await new Promise(f => setTimeout(f, 100));   // the 3D view still starting
        const vw = this.viewer;
        if (vw) { await vw.ready; if (n === this._gpn && this.gameAlt()) { vw.setTexture(im); if (vw.setArms) vw.setArms(!!(this.names && num && num.anum_on)); } }
        if (old) URL.revokeObjectURL(old);
      };
      im.src = u;
    }, 60);
  }

  async preview() {
    if (this.gameAlt()) { this.gamePreview(); return; }
    if (!this.tmplOn()) return;
    if (this.inflight) { this.pending = true; return; }
    this.inflight = true; if (this.canvas) this.canvas.classList.add('busy');
    try {
      // a preview already made for exactly this (team, side, uniform, sample) is shown at once: going back to
      // a team costs nothing. The page keeps the last 32.
      const body = JSON.stringify({ mod: this.mod, abbr: this.team, side: this.side, t: this.t(), names: this.names ? this.sample : null });
      const seen = this.uni.previews = this.uni.previews || new Map();
      let u = seen.get(body);
      if (!u) {
        const r = await fetch('/api/uniform/preview', { method: 'POST', headers: { 'Content-Type': 'application/json' }, body });
        if (r.ok) {
          u = URL.createObjectURL(await r.blob());
          seen.set(body, u);
          if (seen.size > 32) { const [k, old] = seen.entries().next().value; seen.delete(k); if (old !== this.lastUrl) URL.revokeObjectURL(old); }
        }
      } else { seen.delete(body); seen.set(body, u); }      // the most recent last
      if (u) {
        this.lastUrl = u;
        if (this.img && this.img.isConnected) this.img.src = u;
        if (!this.prevImg) { this.prevImg = new Image(); this.prevImg.onload = () => { if (this.viewer) this.viewer.setTexture(this.prevImg); }; }
        if (this.viewer && this.viewer.setArms) this.viewer.setArms(!!(this.names && this.t().anum_on));
        this.prevImg.src = u;
      }
    } finally {
      this.inflight = false; if (this.canvas) this.canvas.classList.remove('busy');
      if (this.pending) { this.pending = false; this.preview(); }
    }
    this.compareClip();
    this.fan();
    this.numbers();
  }

  // the digits and name letters: the team's own, or any team's in the game, redrawn into this team's
  // glyph boxes (the game reads their sizes from the team's own table)
  // the numbers' and the name's font: a font file (bundled, or the mod's own) drawn into the team's own
  // glyph boxes, or the team's own 2003 glyphs recoloured. Each picker shows every font in its own face.
  fontPicker() {
    const t = this.t();
    return `<div class="ue-zfields"><label>Numbers</label>${this.fpick('num', t.num_font || '')}
        <label>Name</label>${this.fpick('name', t.name_font || '')}
        <label>Sleeves</label>${this.fpick('arm', t.anum_font || '')}</div>
      <p class="ue-note">A font is drawn into the team's glyph boxes (the game sets their size on the back), in the colours below. Your own fonts: .ttf or .otf.</p>
      <label class="ue-btn ghost ue-fontadd" style="display:inline-block">Add a font file…<input type="file" accept=".ttf,.otf" hidden></label>`;
  }

  fontFace(f) { return fontFace(f, this.mod); }          // the CSS that shows a font in its own face

  // the choices besides font files: the team's 2003 glyphs, or the numbers' font
  fownChoices(which) {
    const jr = this.gameAlt();
    if (jr) return which === 'num' ? [['', "This jersey's own digits", 'game']]
      : which === 'arm' ? [['', 'Same as the numbers', 'same'], ['game', "This jersey's own digits", 'game']]
      : [['', 'Same as the numbers', 'same'], ['game', "This jersey's own letters", 'game']];
    return which === 'num' ? [['', "The team's 2003 glyphs", 'game']]
      : which === 'arm' ? [['', 'Same as the numbers', 'same'], ['game', "The team's 2003 digits", 'game']]
      : [['', 'Same as the numbers', 'same'], ['game', "The team's 2003 letters", 'game']];
  }

  fsample(which) {                                     // what a font shows: the sample name / the digits
    return which === 'name' ? h((this.sample && this.sample.name) || 'MCDONALD') : '0123456789';
  }

  // the current font, a button: it opens the font browser (fontBrowse)
  fpick(which, cur) {
    const smp = this.fsample(which), own = this.fownChoices(which);
    const sel = this.ttfs.find(f => f.id === cur), o = own.find(([v]) => v === cur);
    const shown = sel ? `<span class="smp" style="${this.fontFace(sel)}">${smp}</span><small>${h(sel.label)}</small>` : `<span>${h(o ? o[1] : cur)}</span>`;
    return `<div class="ue-fpick" data-f="${which}"><button type="button" class="ue-fcur" aria-haspopup="dialog" title="choose a font (search, browse)">${shown}<i>▾</i></button></div>`;
  }

  // the font browser (fontpick.js)
  fontBrowse(which) {
    const t = this.t();
    fontBrowse({ title: { num: 'Numbers', name: 'Name', arm: 'Sleeve numbers' }[which] + ' font',
      cur: which === 'num' ? (t.num_font || '') : which === 'arm' ? (t.anum_font || '') : (t.name_font || ''),
      sample: this.fsample(which), own: this.fownChoices(which).map(([v, l, k]) => [v, l, k === 'same' ? '= numbers' : '2003']),
      ttfs: this.ttfs, mod: this.mod, add: f => this.fontUpload(f, which),
      pick: v => {
        if (which === 'num') { t.num_font = v; t.font = ''; } else if (which === 'arm') t.anum_font = v; else t.name_font = v;
        this.changed(); this.inspector();
      } });
  }

  fontUpload(file, which) {                            // a font file of the user's into the mod, then chosen
    if (!file) return;
    const t = this.t(), rd = new FileReader();
    rd.onload = async () => {
      try {
        const r = await this.api('/api/uniform/font', { mod: this.mod, name: file.name, data: rd.result });
        this.ttfs = this.uni.ttfs = r.fonts;
        if (which === 'name') t.name_font = r.id; else if (which === 'arm') t.anum_font = r.id; else { t.num_font = r.id; t.font = ''; }
        this.inspector(); this.changed();
        this.footer(`Added the font ${h(file.name)}.`, true);
      } catch (e) { this.footer('Could not add the font: ' + h(e.message)); }
    };
    rd.readAsDataURL(file);
  }

  fontBind() {
    this.root.querySelectorAll('.ue-fpick').forEach(p => {
      p.querySelector('.ue-fcur').onclick = e => { e.stopPropagation(); this.fontBrowse(p.dataset.f); };
    });
    const f = this.root.querySelector('.ue-fontadd input');
    if (f) f.onchange = () => this.fontUpload(f.files[0], 'num');
    this.showTtf();
  }

  setNames(on) {                                       // the name and number on the model's back (both toggles)
    this.names = on;
    this.preview();
  }

  // every place on one panel: the sample shown, where to look, then the number's, the name's, the arms'
  placement() {
    const t = this.t();
    return `<div class="ue-place-top">
        <div class="ue-sample"><input id="ue-sname" class="ue-in" maxlength="16" value="${h(this.sample.name)}" spellcheck="false" title="the name shown" aria-label="Sample name">
          <input id="ue-snum" class="ue-in" type="number" min="0" max="99" value="${this.sample.number}" title="the number shown" aria-label="Sample number"></div>
        <div class="ue-seg ue-look"><button data-look="back" title="the 3D view to the back">Back</button><button data-look="arm" title="the 3D view to a sleeve (again: the other one)">Sleeves ⇄</button></div>
        ${this.side === 'alt' ? '' : `<button class="ue-btn ghost ue-numcopy" title="this side's numbers, name and sleeve numbers (fonts, sizes, weights, outlines, places) to the other side; colours too where they are automatic or follow a team colour (they then take the other side's own); picked colours are left as the other side has them. Nothing else changes.">Copy to ${this.side === 'home' ? 'away' : 'home'}</button>`}</div>
      <p class="ue-note">On the model in the 3D view. px: the back is 256 across; an arm patch 38 x 32.</p>
      ${this.sliders(PLACE_BACKNUM)}${this.sliders(PLACE_NAME)}
      ${t.anum_on ? this.sliders(PLACE_ARMS) : `<div class="ue-group"><h4>Sleeve numbers <small>off: switch them on ${this.gameAlt() ? 'above' : 'at the left'}</small></h4></div>`}`;
  }

  lookAt(where) {                                      // turn the 3D view to the back or an arm, names on
    if (!this.names) this.setNames(true);
    const go = () => {
      const vw = this.viewer;
      if (!vw) return;
      if (where === 'back') vw.view('back');
      else { this._arm = this._arm ? 0 : 1; if (vw.focusArm) vw.focusArm(this._arm); }
    };
    if (this.view === 'edit') { this.seg('view', '3d'); setTimeout(go, 1200); } else go();
  }

  sampleBind() {                                       // the name and number the previews show
    const n = this.root.querySelector('#ue-sname'), d = this.root.querySelector('#ue-snum');
    if (!n || !d) return;
    const upd = () => {
      this.sample = { name: n.value.toUpperCase().slice(0, 16), number: Math.max(0, Math.min(99, parseInt(d.value, 10) || 0)) };
      store.set(SAMPLE, this.sample); this.numbers(); if (this.names) this.preview();
    };
    n.oninput = upd; d.oninput = upd;
  }

  showTtf() {                                          // a font file's own settings, shown only with one
    const t = this.t(), nameTtf = t.name_font === '' ? !!t.num_font : t.name_font !== 'game';
    this.root.querySelectorAll('[data-only=ttf]').forEach(x => { x.hidden = !(x.querySelector('[data-k^="name"]') ? nameTtf : !!t.num_font); });
  }

  numbers() {
    const im = this.root.querySelector('.ue-numbers img');
    if (!im || (im.closest('details') && !im.closest('details').open)) return;
    clearTimeout(this._nt);
    this._nt = setTimeout(async () => {
      const r = await fetch('/api/uniform/numbers', { method: 'POST', headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ mod: this.mod, abbr: this.team, side: this.side, t: this.t(), name: this.sample.name, number: this.sample.number }) });
      if (r.ok) { const u = URL.createObjectURL(await r.blob()); if (im.dataset.u) URL.revokeObjectURL(im.dataset.u); im.src = u; im.dataset.u = u; }
      const body = this.t().body;                      // on the jersey's own colour, as on the back
      if (/^#[0-9a-f]{6}$/i.test(body || '')) im.parentNode.style.background = body;
    }, 200);
  }

  // ------------------------------------------------------------------ inspector
  // The team's colours (from its logo) stay on top; below them a tab per piece of the uniform.
  inspector() {
    const B = this.root.querySelector('.ue-insp-body');
    if (this.side === 'alt' && !this.tmplOn()) {
      const mode = this.st.alt_mode, game = mode === 'game' && !this.look, any = this.jerseys().length;
      B.innerHTML = `<details class="ue-sec" open><summary>Alternate jersey</summary><div class="ue-sec-in">
        <p class="ue-note">${{ game: `The team's third choice is one of the game's own jerseys: <b>${h((this.jersey(this.altCode()) || { name: 'its 2003 alternate' }).name)}</b>.`,
          template: "The team's third choice is drawn from your template. Using one of the game's jerseys instead keeps your design here." }[mode]
          || 'No alternate: the team has its home and away jerseys.'} An alternate is offered on Choose Jerseys from the start, with no unlock; the throwbacks a player unlocks stay as they are.</p>
        ${any ? '' : '<p class="ue-note">The game has no jerseys for this team: one drawn from a template is added to the game as a new jersey.</p>'}
        <button class="ue-btn" style="width:100%" id="ue-alttmpl">${mode === 'template' ? 'Back to your design' : 'Draw from a template'}</button>
        ${mode === 'off' ? '' : '<button class="ue-btn ghost" style="width:100%;margin-top:8px" id="ue-altoff">No alternate</button>'}</div></details>
        ${any ? `<details class="ue-sec" open><summary>The game's jerseys</summary><div class="ue-sec-in">${this.gallery()}</div></details>` : ''}`;
      if (game) B.innerHTML += `<div class="ue-sec ue-plain"><h3>Gloves and helmet</h3><div class="ue-sec-in" data-kitbox>${this.kitPanel()}</div></div>
        <div class="ue-sec ue-plain"><h3>Numbers and names</h3><div class="ue-sec-in" data-numbox>${this.numPanel()}</div></div>
        <div class="ue-sec ue-plain"><h3>Goalies</h3><div class="ue-sec-in">
        <div class="ue-gtop"><span>Show in 3D</span><div class="ue-seg"><button data-show="" class="${this.goalieView ? '' : 'on'}">Skater</button><button data-show="1" class="${this.goalieView ? 'on' : ''}">Goalie</button></div></div>
        ${this.goalieBody((k, n, inner) => k === 'g_kit' ? inner : `<h4 class="ue-gh">${n}</h4>${inner}`, (a, b) => a + b)}</div></div>`;
      B.querySelector('#ue-alttmpl').onclick = () => this.seg('altmode', 'template');
      const off = B.querySelector('#ue-altoff');
      if (off) off.onclick = () => this.seg('altmode', 'off');
      B.querySelectorAll('[data-show]').forEach(b => b.onclick = () => { this.goalieView = !!b.dataset.show; this.inspector(); this.stage(); });
      this.galleryBind();
      if (game) { if (!this.altActive()) this.active = 'k:gloves'; this.inspectorColorsRebind(); this.goalieBind(); this.numBind(); this.kitColours(); }
      return;
    }
    if (!this.tmplOn()) {
      B.innerHTML = `<details class="ue-sec" open><summary>Uniform</summary><div class="ue-sec-in">
        <p class="ue-note">This team wears the game's own uniforms, with home and away swapped: today's NHL wears the dark uniform at home.</p>
        <p class="ue-note">If its uniforms have changed since 2003, draw new ones from a stripe template.</p>
        <button class="ue-btn" style="width:100%" id="ue-totmpl">Draw from a template</button></div></details>
        <div class="ue-sec ue-plain"><h3>Goalies</h3><div class="ue-sec-in">${this.goalieBody((k, n, inner) => k === 'g_kit' ? inner : `<h4 class="ue-gh">${n}</h4>${inner}`, (a, b) => a + b)}</div></div>`;
      B.querySelector('#ue-totmpl').onclick = () => this.seg('mode', 'template');
      this.inspectorColorsRebind();
      this.goalieBind();
      return;
    }
    const t = this.t(), tab = this.tab || (this.tab = 'jersey');
    const open = this._open || (this._open = store.get(OPEN, {}));
    const isOpen = key => (!FEATURES[key] || !!t[FEATURES[key]]) && (open[key] ?? !RARE.includes(key));
    const sw = key => { const on = !!t[FEATURES[key]];
      return `<label class="ue-switch${on ? ' on' : ''}" title="${on ? 'on: switch it off' : 'off: switch it on'}"><input type="checkbox" data-feat="${key}"${on ? ' checked' : ''}><span>${on ? 'On' : 'Off'}</span></label>`; };
    // every tab: two columns when the panel is wide, each stacked on its own; one column: ORDER (the columns
    // melt away). Section keys are unique across the tabs (their open state is kept by key).
    const ORDER = { jersey: ['galts', 'colours', 'pics', 'hem', 'sleeve', 'zone', 'collar', 'style', 'side', 'cloth'],
      socks: ['sock_col', 'sock_stripes', 'sock_place'], pants: ['pant_col', 'pant_stripes', 'pant_pic'],
      gear: ['gloves', 'helmet'], numbers: ['place', 'font', 'number', 'name', 'plate', 'arms', 'numprev'],
      goalie: ['g_kit', 'g_set', 'g_pads', 'g_blocker', 'g_glove', 'g_mask', 'g_stick'] }[tab] || [];
    const cols = (left, right) => `<div class="ue-cols"><div class="ue-col">${left}</div><div class="ue-col">${right}</div></div>`;
    const sec = (key, title, inner) => key ? `<details class="ue-sec${FEATURES[key] && !t[FEATURES[key]] ? ' off' : ''}" data-s="${key}" style="order:${ORDER.indexOf(key)}"${isOpen(key) ? ' open' : ''}><summary>${title}${FEATURES[key] ? sw(key) : ''}</summary><div class="ue-sec-in">${inner}</div></details>`
      : `<div class="ue-sec ue-plain"><h3>${title}</h3><div class="ue-sec-in">${inner}</div></div>`;
    const colours = roles => `<div class="ue-colors">${roles.map(r => this.colorRow(r)).join('')}</div>`;
    let body = '';
    // two columns, each stacked on its own (no gaps); one column: ORDER (the columns melt away)
    if (tab === 'jersey') body = cols(
      (this.side === 'alt' && this.jerseys().length ? sec('galts', "The game's jerseys", this.gallery()) : '')
      + sec('colours', 'Colours', `<p class="ue-note">The team colours: stripes, panels and lines can follow them (pick one in their colour lists, or click a chip at the top).</p>${colours(JERSEY_ROLES)}`)
      + sec('hem', 'Hem stripes', this.stripeList('hem') + this.sliders(HEM_PLACE))
      + sec('zone', 'Shoulder zone', this.zonePanel())
      + sec('collar', 'Collar', `<p class="ue-note">The band round the neck, a narrow band along its inside edge, the tab at its front (part of the collar: narrow at the neck edge, wider at the outer edge; the collar's colours stop at it), and the NHL shield on it.</p>${colours(COLLAR_ROLES.slice(0, 2))}${this.sliders(COLLAR_PLACE)}
        <label class="ue-toggle ue-bigtoggle" style="margin-top:10px"><input type="checkbox" data-tabon${t.tab_on ? ' checked' : ''}> Tab at the front of the collar</label>
        <div${t.tab_on ? '' : ' hidden'}>${colours(COLLAR_ROLES.slice(2))}</div>
        <label class="ue-toggle ue-bigtoggle" style="margin-top:10px"><input type="checkbox" data-nhlon${t.collar_nhl ? ' checked' : ''}> NHL shield (silver), on the front of the collar</label>`)
      + sec('side', 'Side panels', this.sidePanel('side')),
      sec('pics', 'Crest &amp; patches', `<div class="ue-pics">${this.pictures()}</div>${this.sliders(this.crestPlace())}`)
      + sec('sleeve', 'Sleeve stripes', this.stripeList('sleeve') + this.sliders(SLEEVE_PLACE))
      + sec('style', 'Stripe preset', `<p class="ue-note">Fills the hem and sleeve lists; change a stripe to make them your own.</p>${this.stylePicker()}`)
      + sec('cloth', 'Cloth', this.sliders(CLOTH_PLACE)));
    if (tab === 'socks') body = cols(sec('sock_col', 'Colour', colours(SOCK_ROLES)) + sec('sock_place', 'Placement', this.sliders(SOCK_PLACE)),
      sec('sock_stripes', 'Stripes', this.stripeList('sock')));
    if (tab === 'pants') body = cols(sec('pant_col', 'Colour', colours(PANT_ROLES)) + sec('pant_stripes', 'Side stripes', this.stripeList('pant') + this.sliders(PANT_PLACE)),
      sec('pant_pic', 'Picture', this.pantPicture()));
    if (tab === 'gear') body = cols(sec('gloves', 'Gloves', `<p class="ue-note">The cuff, the fingers, and the rest of the glove (the hand).</p>${colours(GLOVE_ROLES)}`),
      sec('helmet', 'Helmet', `<p class="ue-note">The shell, painted over the game's plain helmet (straps and padding stay). Automatic: the jersey's colour.</p>${colours(HELMET_ROLES)}`));
    if (tab === 'numbers') body = cols(sec('font', 'Fonts', this.fontPicker())
      + sec('number', 'Number', `<p class="ue-note">Automatic colours follow the jersey; ∅ leaves an outline out.</p>${colours(NUMROLES)}${this.sliders(NUM_PLACE)}`)
      + sec('name', 'Name', `<p class="ue-note">The letters of the name above the number. The game draws A-Z only: an apostrophe or a hyphen leaves a gap.</p>${colours(NAMEROLES)}${this.sliders(NAME_PLACE)}`)
      + sec('plate', 'Box around the name', `${colours(PLATE_ROLES)}${this.sliders(PLATE_PLACE)}`)
      + sec('arms', 'Sleeve numbers', `<p class="ue-note">The number on both sleeves (the upper arms), from the model's own arm patches (the game left them blank).</p>${colours(ANUMROLES)}${this.sliders(ANUM_LOOK)}`)
      + sec('numprev', 'Flat preview', `<div class="ue-numbers"><img alt=""></div><p class="ue-note">The back as the game builds it in a match, then the digits and letters.</p>`),
      sec('place', 'Placement', this.placement())).replace('<div class="ue-cols">', '<div class="ue-cols ue-stickyr">');
    if (tab === 'goalie') body = this.goalieBody(sec, cols);
    B.innerHTML = `<div class="ue-insp-top">
        <div class="ue-palette"><small>Team colours</small>${tab === 'goalie'   // the goalie's colours: the home uniform's, and the away jersey
          ? GOALIE_ROLES.map(([r, n]) => [r, n, this.modernHex(r)]).filter(([r, , c], i, a) => a.findIndex(x => x[2] === c) === i).map(([r, n, c]) => `<button class="ue-chip" data-role="${r}" style="background:${c}" title="${n} (${c}): the selected colour follows it"></button>`).join('')
          : TEAM_ROLES.filter(([r]) => t[r]).map(([r, n]) => `<button class="ue-chip" data-role="${r}" style="background:${t[r]}" title="${n} (${t[r]}): the selected colour follows it; change it in Jersey &gt; Colours"></button>`).join('')}
          ${this.palette.length ? `<span class="ue-palsep"></span><small>Logo</small>${this.palette.map(c => `<button class="ue-chip sm" data-c="${c}" style="background:${c}" title="${c}: copy it to the selected colour"></button>`).join('')}` : ''}</div>
        <div class="ue-tabs" role="tablist">${TABS.map(([k, n]) => `<button role="tab" data-tab="${k}" class="${k === tab ? 'on' : ''}" aria-selected="${k === tab}">${n}</button>`).join('')}</div></div>
      <div class="ue-tabbody">${body}</div>`;
    B.querySelectorAll('[data-tab]').forEach(b => b.onclick = () => this.setTab(b.dataset.tab));
    B.querySelectorAll('details').forEach(d => {
      d.ontoggle = () => { if (!d.classList.contains('off')) { open[d.dataset.s] = d.open; store.set(OPEN, open); } };
      d.querySelector('summary').onclick = e => { if (d.classList.contains('off') && !e.target.closest('.ue-switch')) e.preventDefault(); };   // off: stays shut
    });
    B.querySelectorAll('[data-feat]').forEach(x => x.onchange = () => {
      const key = x.dataset.feat, k = FEATURES[key];
      if (k === 'pant_img') { if (!x.checked) this._pantImg = t.pant_img; t.pant_img = x.checked ? (this._pantImg || 'logo') : ''; }
      else t[k] = x.checked;
      if (x.checked) { open[key] = true; store.set(OPEN, open); }    // switched on: shown
      this.inspector(); this.overlay(); this.changed();
    });
    this.stylePickerBind();
    B.querySelectorAll('.ue-chip').forEach(c => c.onclick = () => {
      const r = c.dataset.role, k = String(this.active);
      // a team colour itself takes a copy; anything else follows it (stripes keep the role too)
      if (r && TEAM_ROLES.some(([q]) => q === k)) this.setColor(k, this.t()[r]);
      else this.setColor(k, r || c.dataset.c);
    });
    this.inspectorColorsRebind();
    for (const k of ['hem', 'sleeve', 'sock', 'pant']) this.stripeBind(k);
    this.sideBind();
    this.zoneBind();
    this.bindSliders(B);
    const tb = B.querySelector('[data-tabon]');
    if (tb) tb.onchange = () => { t.tab_on = tb.checked; tb.closest('label').nextElementSibling.hidden = !tb.checked; this.changed(); };
    const tn = B.querySelector('[data-nhlon]');
    if (tn) tn.onchange = () => { t.collar_nhl = tn.checked; this.changed(); };
    const sl = B.querySelector('[data-slant]');
    if (sl) sl.onchange = () => { t.sleeve_slant = sl.value; this.changed(); };
    const sa = B.querySelector('[data-shat]');
    if (sa) sa.onchange = () => { t.shoulder_at = sa.value; if (sa.value === 'sleeve') t.sleeve_logo_x = this.sleeveCentre(); this.inspector(); this.overlay(); this.changed(); };
    const sc = B.querySelector('[data-slcentre]');
    if (sc) sc.onclick = () => { this.set('sleeve_logo_x', this.sleeveCentre()); this.overlay(); };
    const cr = B.querySelector('[data-crest]');
    if (cr) cr.onchange = e => { t.crest_on = e.target.checked; this.changed(); };
    B.querySelectorAll('[data-shoulder]').forEach(x => x.onchange = e => { t.shoulder_on = e.target.checked;
      B.querySelectorAll('[data-shoulder]').forEach(y => { y.checked = t.shoulder_on; }); this.changed(); });
    this.picturesBind();
    this.pantPictureBind();
    if (tab === 'numbers') {
      this.numbers(); this.fontBind(); this.sampleBind();
      B.querySelectorAll('[data-look]').forEach(b => b.onclick = () => this.lookAt(b.dataset.look));
      const nc = B.querySelector('.ue-numcopy');
      if (nc) nc.onclick = () => this.copyNumbers();
      const fp = B.querySelector('details[data-s=numprev]');
      if (fp) fp.addEventListener('toggle', () => { if (fp.open) this.numbers(); });
    }
    const top = B.querySelector('.ue-insp-top');
    if (top) B.style.setProperty('--ue-toph', (top.offsetHeight - 6) + 'px');   // a sticky column sits under it
    B.style.setProperty('--ue-bodyh', B.clientHeight + 'px');                    // ... no taller than the panel
    if (this._broEl !== B) {
      if (this._bro) this._bro.disconnect();
      this._broEl = B; this._bro = new ResizeObserver(() => B.style.setProperty('--ue-bodyh', B.clientHeight + 'px')); this._bro.observe(B);
    }
    this.goalieBind();
    this.galleryBind();
  }

  // the gloves' and helmet's colours over the game's jersey in use (kept per jersey; '' as the game has them)
  kit() { return (this.st.alt_kit || {})[this.altCode()] || {}; }
  kitPanel() {
    const c = (this.c.jcol || {})[this.altCode()] || {};
    return `<p class="ue-note">The jersey stays as it is. A colour here repaints the gloves, or makes the helmet a plain one without its 2003 marks; "as it is" leaves the game's.</p>
      ${c.chips ? `<div class="ue-palette"><small>This jersey</small>${c.chips.map(x => `<button class="ue-chip sm" data-kc="${x}" style="background:${x}" title="${x}: copy it to the selected colour (gloves, helmet or goalie gear)"></button>`).join('')}</div>` : ''}
      <div class="ue-colors">${KIT_ROWS.map(([k]) => this.kitRow(k)).join('')}</div>`;
  }

  kitRow(k) {
    const [, label, own] = KIT_ROWS.find(r => r[0] === k), v = this.kit()[k.slice(2)] || '', c = (this.c.jcol || {})[this.altCode()] || {};
    const hand = this.kit().gloves, gl = /cuff|fingers/.test(k) && (hand || this.kit().glove_cuff || this.kit().glove_fingers), shown = v || (gl && hand) || c[own] || '#808080';
    return `<div class="ue-color${v ? '' : ' auto'}${this.active === k ? ' active' : ''}" data-k="${k}"><span class="sw" style="background:${shown}"><input type="color" value="${shown}" title="pick a colour"></span>
      <label>${label}${v ? '' : ` <small style="color:var(--ue-faint)">${gl ? 'as the hand' : 'as it is'}</small>`}</label><input class="hex" value="${v}" placeholder="${gl ? 'as the hand' : 'as it is'}" spellcheck="false">
      <button class="ue-iconbtn${v ? '' : ' on'}" data-auto title="${v ? 'back to the game\u2019s own' : 'set a colour'}">A</button></div>`;
  }

  kitDraw() {
    const x = this.root.querySelector('[data-kitbox]');
    if (!x) return;
    x.innerHTML = this.kitPanel(); this.inspectorColorsRebind(); this.kitChips();
  }

  kitChips() { this.root.querySelectorAll('[data-kc]').forEach(b => b.onclick = () => { if (this.altActive()) this.setColor(this.active, b.dataset.kc); }); }
  altActive() { const k = String(this.active); return /^[gk]:/.test(k) || !!(this.num() && this.num().on && NUMROLES.concat(NAMEROLES, PLATE_ROLES, ANUMROLES).some(r => r[0] === k)); }

  // the numbers, name and sleeve numbers over the game's jersey in use: the Numbers tab's own pieces, off to start
  numPanel() {
    const t = this.num(), on = !!(t && t.on), g = (n, inner) => `<h4 class="ue-gh">${n}</h4>${inner}`, cols = R => `<div class="ue-colors">${R.map(r => this.colorRow(r)).join('')}</div>`;
    return `<label class="ue-toggle ue-bigtoggle"><input type="checkbox" data-numon${on ? ' checked' : ''}> Change the numbers and names</label>
      <p class="ue-note">${on ? "They start as this jersey's own. Pick fonts, colours and places; add numbers on the sleeves. The colours of this jersey at Gloves and helmet go to the selected row here too." : "Off: this jersey's own numbers and letters, as the game has them, and none on the sleeves."}</p>
      ${on ? g('Fonts', this.fontPicker()) + g('Number', cols(NUMROLES) + this.sliders(NUM_PLACE)) + g('Name', cols(NAMEROLES) + this.sliders(NAME_PLACE))
        + g('Box around the name', `<label class="ue-toggle ue-bigtoggle"><input type="checkbox" data-plate${t.name_plate ? ' checked' : ''}> Draw a box</label>${t.name_plate ? cols(PLATE_ROLES) + this.sliders(PLATE_PLACE) : ''}`)
        + g('Sleeve numbers', `<label class="ue-toggle ue-bigtoggle"><input type="checkbox" data-anumon${t.anum_on ? ' checked' : ''}> On both sleeves</label>${t.anum_on ? cols(ANUMROLES) + this.sliders(ANUM_LOOK) : ''}`)
        + g('Placement', this.placement()) : ''}`;
  }

  numBind() {
    const B = this.root.querySelector('[data-numbox]');
    if (!B) return;
    B.querySelector('[data-numon]').onchange = async e => {
      const on = e.target.checked, all = this.st.alt_num = this.st.alt_num || {}, code = this.altCode();
      if (on && !all[code]) { await this.kitColours(); all[code] = JSON.parse(JSON.stringify(this.c.jcol[code].num)); }
      if (all[code]) all[code].on = on;
      this.changed(); this.inspector();
      if (on && this.viewer && !this.goalieView) this.viewer.view('back');
    };
    if (!(this.num() && this.num().on)) return;
    B.querySelector('[data-plate]').onchange = e => { this.num().name_plate = e.target.checked; this.changed(); this.inspector(); if (e.target.checked) this.lookAt('back'); };
    B.querySelector('[data-anumon]').onchange = e => { this.num().anum_on = e.target.checked; this.changed(); this.inspector(); if (e.target.checked) this.lookAt('arm'); };
    this.bindSliders(B); this.fontBind(); this.sampleBind();
    B.querySelectorAll('[data-look]').forEach(b => b.onclick = () => this.lookAt(b.dataset.look));
  }

  async kitColours() {                                    // the jersey's own colours, read once
    this.kitChips();
    const code = this.altCode(), c = this.c, all = c.jcol || (c.jcol = {});
    if (all[code] && all[code].num) return;
    all[code] = await this.api(`/api/uniform/jersey_colours?abbr=${this.team}&side=${code}`);
    if (!this.gone && this.c === c && this.altCode() === code) this.kitDraw();
  }

  // the game's own jerseys for this team, front and back: click one to look at it on the skater, then use it
  gallery() {
    const used = this.st.alt_mode === 'game' ? this.altCode() : '', on = this.look || used, L = this.look && this.jersey(this.look);
    return `<p class="ue-note">Every jersey the disc has for this team. Click one to look at it.</p>
      <div class="ue-jerseys">${this.jerseys().map(j => `<button class="ue-jersey${j.code === on ? ' on' : ''}" data-jersey="${j.code}">
        <img loading="lazy" alt="" src="/api/uniform/jersey_thumb.png?abbr=${this.team}&side=${j.code}"><b>${h(j.name)}</b><small>${j.code === used ? 'the alternate now' : h(j.note)}</small></button>`).join('')}</div>
      ${L && this.look !== used ? `<button class="ue-btn" style="width:100%;margin-top:10px" data-usejersey>Use ${h(L.name)} as the alternate</button>` : ''}`;
  }

  galleryBind() {
    const B = this.root.querySelector('.ue-insp-body');
    B.querySelectorAll('[data-jersey]').forEach(b => b.onclick = () => {
      const top = B.scrollTop, c = b.dataset.jersey;
      this.look = this.st.alt_mode === 'game' && c === this.altCode() ? null : c;
      this.goalieView = false; this.render(); B.scrollTop = top; });
    const u = B.querySelector('[data-usejersey]');
    if (u) u.onclick = () => this.useJersey(this.look);
  }

  // Both goalies' kit (the Goalies tab): Modern (a style, then per item a base colour and primary /
  // secondary stripes, the helmet's cage too; jerseys.MODERN_*) or Built-in (the team's 2003 set or one of
  // the game's plain ones). Built from the tab's own pieces: sections, two columns, the colour rows (keys
  // 'g:<item>:<layer>', a team colour of the home uniform, 'away' or a '#hex'; empty = the default).
  // sec / cols: the inspector's (keep mode passes plain ones).
  goalieBody(sec, cols) {
    const cur = this.gs().goalie || 'original', modern = cur === 'modern', wear = Math.round((this.gs().goalie_wear ?? 1) * 100);
    const looks = this.goaliePat()[3] || [], look = this.goalieLook(), grouped = modern && look >= 0;
    if (modern && /^g:(pads|blocker|glove|@):/.test(this.active) && (this.active.startsWith('g:@:') !== grouped)) this.active = grouped ? 'g:@:0' : 'g:pads:base';
    if (this.side === 'alt' && !this.gearAlt()) return sec('g_kit', 'Kit', this.gearFor());
    const kit = sec('g_kit', 'Kit', `${this.gearFor()}<div class="ue-gtop"><div class="ue-seg"><button data-gm="modern" class="${modern ? 'on' : ''}">Modern</button><button data-gm="builtin" class="${modern ? '' : 'on'}">Built-in</button></div>
      ${modern ? `<label class="ue-gstyle">Style <select data-gstyle>${this.meta.goalie_styles.map(([k, n]) => `<option value="${k}"${k === this.goalieStyle() ? ' selected' : ''}>${h(n)}</option>`).join('')}</select></label>
        <label class="ue-gstyle">Sub-style <select data-gpattern>${this.goalieDef()[2].map(([k, n]) => `<option value="${k}"${k === this.goaliePattern() ? ' selected' : ''}>${h(n)}</option>`).join('')}</select></label>
        ${looks.length ? `<label class="ue-gstyle">Colours <select data-glook>${looks.map(([n], i) => `<option value="${i}"${i === look ? ' selected' : ''}>${h(n)}</option>`).join('')}<option value="custom"${look < 0 ? ' selected' : ''}>Every region</option></select></label>` : ''}` : ''}</div>
      ${modern ? `<div class="ue-slider"><label for="g_wear">Scuffs</label><input id="g_wear" type="range" data-gwear min="0" max="100" step="5" value="${wear}">
        <input type="number" data-gwear min="0" max="100" step="5" value="${wear}"><button class="ue-iconbtn rs" data-gwear-reset title="as painted (100)">↺</button></div>` : ''}
      <p class="ue-note">${modern ? "Both goalies. A style is a pad's build, a sub-style its colour regions; Colours: a few colours for the whole set (a real set's arrangement), or every region on its own. Each colour: a team colour (click a chip at the top) or any you pick; automatic is the default shown. Scuffs: how worn the gear looks."
        : "Both goalies: the team's own 2003 set, or one of the game's plain ones."}</p>
      ${modern ? '' : `<div class="ue-gkits">${this.meta.goalie_kits.map(([k, n]) => `<button class="ue-gkit${k === cur ? ' on' : ''}" data-kit="${k}"><b>${h(n)}</b><small>${k === 'original' ? "The team's 2003 art" : "The game's plain set"}</small></button>`).join('')}</div>`}`);
    if (!modern) return kit;
    const item = it => { const [, n] = this.meta.goalie_items.find(x => x[0] === it);
      const mk = this.goalieMask(), at = this.gs().goalie_mask_logo || '', o = (v, l, cur) => `<option value="${v}"${v === cur ? ' selected' : ''}>${l}</option>`;
      const pics = cur => o('', 'Team logo (by shell colour)', cur) + (this.nhl.length ? `<optgroup label="NHL versions">${this.nhl.map(p => o(h(p.name), h(p.label), cur)).join('')}</optgroup>` : '')
        + (this.art.length ? `<optgroup label="Team pictures">${this.art.map(p => o(h(p.name), h(p.name.replace(/\.(png|svg)$/i, '')), cur)).join('')}</optgroup>` : '');
      const top = it !== 'mask' ? '' : `<div class="ue-gtop"><label class="ue-gstyle">Design <select data-gmask>${this.meta.goalie_masks.map(([k, nm]) => o(k, h(nm), mk[0])).join('')}</select></label>
        <label class="ue-gstyle">Logo <select data-gmlogo>${o('', 'None', at)}${o('top', 'Forehead', at)}${o('sides', 'Both sides', at)}</select></label></div>
        ${at ? `<div class="ue-gtop"><label class="ue-gstyle">Picture <select data-gmimg>${pics(this.gs().goalie_mask_img || '')}</select></label>
        <label class="ue-gstyle"><input type="checkbox" data-gmout${this.gs().goalie_mask_outline ? ' checked' : ''}> Outline</label></div>
        ${MASK_PLACE.map(([key, label, lo, hi, def, tip]) => { const v = Math.round((this.gs()[key] ?? (key === 'goalie_mask_size' ? 1 : 0)) * (key === 'goalie_mask_size' ? 100 : 1));
          return `<div class="ue-slider" title="${tip}"><label>${label}</label><input type="range" data-gmp="${key}" min="${lo}" max="${hi}" step="1" value="${v}">
            <input type="number" data-gmp="${key}" min="${lo}" max="${hi}" step="1" value="${v}"><button class="ue-iconbtn rs" data-gmp-reset="${key}" title="the usual (${def})">↺</button></div>`; }).join('')}` : ''}`;
      const rows = this.gLayers()[it].map(x => x[0]).filter(ly => it !== 'mask' || !['primary', 'secondary', 'extra'].includes(ly) || mk[2].includes(ly))   // the helmet: its design's stripes only
        .concat(it === 'mask' && at && this.gs().goalie_mask_outline ? ['outline'] : []);
      return sec('g_' + it, h(n), `${top}<div class="ue-colors">${rows.map(ly => this.colorRow(['g:' + it + ':' + ly])).join('')}</div>`); };
    if (grouped) return cols(kit + sec('g_set', 'Pads, blocker and catcher', `<div class="ue-colors">${looks[look][1].map((g, i) => this.colorRow(['g:@:' + i])).join('')}</div>`), item('mask') + item('stick'));
    return cols(kit + item('pads') + item('glove'), item('blocker') + item('mask') + item('stick'));
  }

  // the style [key, name, sub-styles] and its sub-style in use; {item: [[layer, label, default, has]]}
  goalieDef() { const S = this.meta.goalie_styles; return S.find(s => s[0] === this.gs().goalie_style) || S[0]; }
  goalieStyle() { return this.goalieDef()[0]; }
  goaliePat() { const [, , P, usual] = this.goalieDef(); return P.find(p => p[0] === this.gs().goalie_pattern) || P.find(p => p[0] === usual) || P[0]; }
  goaliePattern() { return this.goaliePat()[0]; }
  gLayers() { return this.goaliePat()[2]; }
  // the helmet's own design [key, name, its layers], chosen apart from the pads' style
  goalieMask() { const M = this.meta.goalie_masks; return M.find(m => m[0] === this.gs().goalie_mask) || M[0]; }
  // the look in use (a few colours for the whole set: groups [label, default, [[item, layer]]]); -1: every region on its own
  goalieLook() { const L = this.goaliePat()[3] || [], v = this.gs().goalie_look; return v === 'custom' || !L.length ? -1 : L[+v] ? +v : 0; }
  gGroup(k) { return (this.goaliePat()[3][this.goalieLook()] || [, []])[1][+k.split(':')[2]]; }
  gDefault(it, ly) { return this.gLayers()[it].find(x => x[0] === ly)[2]; }
  // a look's colours on its regions: each group's own default (a region that has it as its default: automatic)
  gLook(i) { for (const [, d, regs] of (this.goaliePat()[3][i] || [, []])[1]) for (const [it, ly] of regs) this.gSet(`g:${it}:${ly}`, d === this.gDefault(it, ly) ? '' : d); }

  // a goalie row's saved colour ('' = its default), and setting it
  gGet(k) {
    if (k.startsWith('g:@:')) { const [, d, [[it, ly]]] = this.gGroup(k), v = this.gGet(`g:${it}:${ly}`) || this.gDefault(it, ly); return v === d ? '' : v; }   // a group: its first region's
    const [, it, ly] = k.split(':'), c = (this.gs().goalie_cols || {})[it]; return (typeof c === 'string' ? (ly === 'base' ? c : '') : (c || {})[ly]) || ''; }
  gSet(k, v) {
    if (k.startsWith('g:@:')) { const [, d, regs] = this.gGroup(k); for (const [it, ly] of regs) this.gSet(`g:${it}:${ly}`, (v || d) === this.gDefault(it, ly) ? '' : v || d); return; }
    const [, it, ly] = k.split(':'), all = this.gs().goalie_cols || (this.gs().goalie_cols = {});
    if (typeof all[it] !== 'object' || !all[it]) all[it] = typeof all[it] === 'string' ? { base: all[it] } : {};
    if (v) all[it][ly] = v; else delete all[it][ly];
  }

  // a goalie row: the colour row of the other tabs (a team colour it follows, its own, or automatic)
  goalieRow(k) {
    const [, it, ly] = k.split(':'), v = this.gGet(k), [, label, d, has0] = it === '@' ? [, h(this.gGroup(k)[0]), this.gGroup(k)[1], true] : ly === 'outline' ? [, 'Logo outline', 'away', true] : this.gLayers()[it].find(x => x[0] === ly), has = has0 || (it === 'mask' && this.goalieMask()[2].includes(ly)), auto = !v, u = v || d;
    const fol = GOALIE_ROLES.find(([r]) => r === u), shown = this.modernHex(u || this.gGet(`g:${it}:base`) || this.gDefault(it, 'base'));   // no default: unpainted, the base shows
    const dname = (GOALIE_ROLES.find(([r]) => r === d) || [, d || 'not painted'])[1];
    return `<div class="ue-color${auto ? ' auto' : ''}${fol ? ' follows' : ''}${has ? '' : ' ue-goff'}${this.active === k ? ' active' : ''}" data-k="${k}"${has ? '' : ' title="this style has no such stripes"'}>
      <span class="sw" style="background:${shown}"><input type="color" value="${shown}" title="pick a colour"></span>
      <label>${label}${has ? '' : ' <small style="color:var(--ue-faint)">none in this style</small>'}${auto && has ? ` <small style="color:var(--ue-faint)">auto</small>` : ''}${fol ? ` <small class="ue-follow">= ${fol[1]}</small>` : ''}</label>
      <input class="hex" value="${h(shown)}" placeholder="auto" spellcheck="false" title="${fol ? 'follows the team colour ' + fol[1] + '; type or pick to give it its own' : ''}">
      <button class="ue-iconbtn${auto ? ' on' : ''}" data-auto title="${auto ? 'set a colour' : 'automatic (' + h(dname) + ')'}">A</button></div>`;
  }

  // a goalie colour as a hex: a team colour of the home uniform, 'away' (the away uniform's jersey) or a hex
  modernHex(v) {
    const pick = (t, c, d = 0) => { const x = t[c] || t.body; return d < 3 && x && !x.startsWith('#') ? pick(t, x, d + 1) : x; };
    if (v && v.startsWith('#')) return v;
    const main = this.gearAlt() && this.st.alt_mode === 'template' ? this.st.alt : this.st.home;   // an alternate's own gear: its colours
    return (v === 'away' ? pick(this.st.away, 'body') : pick(main, v)) || '#808080';
  }

  // the goalie design being edited: the alternate's own (on the Alternate side, when it has its own
  // gear) or the team's (both goalies, every other jersey)
  gearAlt() { return this.side === 'alt' && this.st.alt_mode !== 'off' && this.st.alt_gear === 'own'; }
  gs() { return this.gearAlt() ? (this.st.alt_goalie || (this.st.alt_goalie = this.goalieCopy())) : this.st; }
  goalieCopy() { const o = {}; for (const k of GOALIE_KEYS) if (this.st[k] !== undefined) o[k] = JSON.parse(JSON.stringify(this.st[k])); return o; }

  // the choice on the Alternate side (team's gear or its own), or on home / away the switch to the alternate's
  gearFor() {
    if (this.side === 'alt') {
      const own = this.st.alt_gear === 'own';
      return `<div class="ue-gtop"><span>Goalie gear with this alternate</span><div class="ue-seg"><button data-altgear="team" class="${own ? '' : 'on'}" title="the goalies keep the team's gear">Team's gear</button><button data-altgear="own" class="${own ? 'on' : ''}" title="a gear set of its own, worn only with this alternate">Its own gear</button></div>
        ${own ? '<button class="ue-btn ghost" data-gcopy title="start again from the team\'s gear">Copy the team\'s gear</button>' : ''}</div>
        <p class="ue-note">${own ? 'Both goalies wear this set with the alternate; home, away and the throwbacks keep the team\'s gear.' : "The goalies wear the team's gear with the alternate (edit it on Home or Away). Its own gear: a set worn only with this alternate."}</p>`;
    }
    if (this.st.alt_mode !== 'off' && this.st.alt_gear === 'own')
      return `<div class="ue-gtop"><span>Gear for</span><div class="ue-seg"><button class="on">Regular jerseys</button><button data-gearfor="alt" title="the alternate's own gear">Alternate</button></div></div>`;
    return '';
  }

  // the goalie's pieces in the team's kit, for the 3D view
  gearUrls() {
    const k = this.gs().goalie || 'original', u = {};
    for (const it of ['pads', 'blocker', 'glove', 'mask', 'stick', 'stickblade']) u[it] = this.kitUrl(k).replace('/goalie.png?', `/goalie_item.png?item=${it}&`);
    return u;
  }

  refreshGear() { if (this.viewer && this.viewer.kind === 'goalie') this.viewer.setGear(this.gearUrls()); }

  kitUrl(k) {
    let u = `/api/uniform/goalie.png?kit=${k}&abbr=${this.team}`;
    if (k === 'modern') {
      const hex = {};
      for (const [it, lays] of Object.entries(this.gLayers())) { hex[it] = {}; for (const [ly, , d] of lays) { const c = this.gGet(`g:${it}:${ly}`) || d; hex[it][ly] = c ? this.modernHex(c) : ''; } }
      if (hex.mask) hex.mask.outline = this.modernHex(this.gGet('g:mask:outline') || 'away');
      u += `&style=${this.goalieStyle()}/${this.goaliePattern()}&wear=${this.gs().goalie_wear ?? 1}&mod=${encodeURIComponent(this.mod)}&mask=${this.goalieMask()[0]}&logo=${this.gs().goalie_mask_logo || ''}&limg=${encodeURIComponent(this.gs().goalie_mask_img || '')}&lout=${this.gs().goalie_mask_outline ? 1 : 0}&lsz=${this.gs().goalie_mask_size ?? 1}&ldx=${this.gs().goalie_mask_dx || 0}&ldy=${this.gs().goalie_mask_dy || 0}&cols=${encodeURIComponent(JSON.stringify(hex))}`;
    }
    return u;
  }

  goalieBind() {
    const B = this.root.querySelector('.ue-insp-body');
    const redraw = () => { this.inspector(); this.refreshGear(); this.footer(); };
    B.querySelectorAll('[data-gm]').forEach(b => b.onclick = () => {
      const cur = this.gs().goalie || 'original';
      if (b.dataset.gm === 'modern' && cur !== 'modern') { this.gBuiltin = cur; this.gs().goalie = 'modern'; redraw(); }
      if (b.dataset.gm === 'builtin' && cur === 'modern') { this.gs().goalie = this.gBuiltin || 'original'; redraw(); }
    });
    B.querySelectorAll('[data-altgear]').forEach(b => b.onclick = () => {
      this.st.alt_gear = b.dataset.altgear;
      if (b.dataset.altgear === 'own' && !this.st.alt_goalie) this.st.alt_goalie = this.goalieCopy();
      this.changed(false); redraw(); });
    const gc = B.querySelector('[data-gcopy]');
    if (gc) gc.onclick = () => { this.st.alt_goalie = this.goalieCopy(); this.changed(false); redraw(); };
    const gf = B.querySelector('[data-gearfor]');
    if (gf) gf.onclick = () => { this.tab = 'goalie'; this.seg('side', 'alt'); };
    B.querySelectorAll('.ue-gkit').forEach(b => b.onclick = () => { this.gs().goalie = b.dataset.kit; redraw(); });
    const sty = B.querySelector('[data-gstyle]');
    if (sty) sty.onchange = () => { this.gs().goalie_style = sty.value; this.gs().goalie_pattern = ''; this.gs().goalie_look = ''; redraw(); };
    const pat = B.querySelector('[data-gpattern]');
    if (pat) pat.onchange = () => { this.gs().goalie_pattern = pat.value; this.gs().goalie_look = ''; redraw(); };
    for (const [sel, key, val] of [['[data-gmask]', 'goalie_mask', e => e.value], ['[data-gmlogo]', 'goalie_mask_logo', e => e.value],
      ['[data-gmimg]', 'goalie_mask_img', e => e.value], ['[data-gmout]', 'goalie_mask_outline', e => e.checked]]) {    // the helmet's design and its logo
      const e = B.querySelector(sel);
      if (e) e.onchange = () => { this.gs()[key] = val(e); redraw(); };
    }
    for (const [key, , lo, hi, def] of MASK_PLACE) {        // the helmet logo's size and place: dragging: the view; let go: the rest
      const es = [...B.querySelectorAll(`[data-gmp="${key}"]`)], k = key === 'goalie_mask_size' ? 100 : 1, put = (v, done) => {
        v = Math.min(hi, Math.max(lo, +v || 0)); this.gs()[key] = v / k; es.forEach(x => { x.value = v; });
        clearTimeout(this._gp); this._gp = setTimeout(() => this.refreshGear(), done ? 0 : 120); this.footer(); };
      es.forEach(x => { x.oninput = () => put(x.value); x.onchange = () => put(x.value, true); });
      const rz = B.querySelector(`[data-gmp-reset="${key}"]`);
      if (rz) rz.onclick = () => put(def, true);
    }
    const lk = B.querySelector('[data-glook]');             // a look: its colours onto the regions; every region: as they are
    if (lk) lk.onchange = () => { this.gs().goalie_look = lk.value; if (lk.value !== 'custom') this.gLook(+lk.value); redraw(); };
    const wr = [...B.querySelectorAll('[data-gwear]')], setWear = (v, done) => {       // dragging: the view; let go: the rest
      v = Math.min(100, Math.max(0, +v || 0)); this.gs().goalie_wear = v / 100; wr.forEach(x => { x.value = v; });
      clearTimeout(this._gw); this._gw = setTimeout(() => this.refreshGear(), done ? 0 : 120); this.footer(); };
    wr.forEach(x => { x.oninput = () => setWear(x.value); x.onchange = () => setWear(x.value, true); });
    const wz = B.querySelector('[data-gwear-reset]');
    if (wz) wz.onclick = () => setWear(100, true);
  }

  setTab(k) {
    this.tab = k;
    if (k === 'socks' && !String(this.active).startsWith('sock')) this.active = 'socks';
    if (k === 'gear' && !String(this.active).startsWith('glove') && this.active !== 'helmet') this.active = 'gloves';
    if (k === 'pants' && !String(this.active).startsWith('pant')) this.active = 'pants';
    if (k === 'jersey' && !JERSEY_ROLES.concat(COLLAR_ROLES, ZONE_ROLES).some(r => r[0] === this.active)) this.active = 'body';
    if (k === 'goalie' && !String(this.active).startsWith('g:')) this.active = 'g:pads:base';
    if (k === 'numbers' && !NUMROLES.concat(NAMEROLES, PLATE_ROLES, ANUMROLES).some(r => r[0] === this.active)) this.active = 'num_fill';
    this.inspector();
    if ((k === 'goalie') !== !!this.goalieView) { this.goalieView = k === 'goalie'; this.stage(); return; }   // his tab: the goalie
    if (this.viewer) { if (k === 'numbers') this.viewer.view('back'); else this.viewer.focus(TAB_FOCUS[k] || null); }   // each tab's own camera
  }

  // the crest's picture and the shoulder patches' (the team's logo or one of its own pictures), and
  // the team's pictures themselves (kept in the mod, shared by both uniforms)
  pictures() {
    const t = this.t();
    const opt = (p, cur, label) => `<option value="${h(p.name)}"${p.name === cur ? ' selected' : ''}>${h(label)}</option>`;
    const opts = cur => `<option value="">Team logo (by jersey colour)</option>`
      + (this.nhl.length ? `<optgroup label="NHL versions">${this.nhl.map(p => opt(p, cur, p.label)).join('')}</optgroup>` : '')
      + (this.art.length ? `<optgroup label="Team pictures">${this.art.map(p => opt(p, cur, p.name.replace(/\.(png|svg)$/i, ''))).join('')}</optgroup>` : '');
    const thumb = n => n ? `/api/uniform/art.png?mod=${encodeURIComponent(this.mod)}&abbr=${this.team}&name=${encodeURIComponent(n)}` : `/api/logos/img?mod=${encodeURIComponent(this.mod)}&slot=${this.info().slot}&look=face`;
    return `<div class="ue-pic"><img alt="" src="${thumb(t.crest_img)}"><label>Crest</label><select data-pic="crest_img">${opts(t.crest_img)}</select></div>
      <div class="ue-pic"><img alt="" src="${thumb(t.shoulder_img)}"${t.shoulder_on ? '' : ' style="opacity:.35"'}><label>Shoulders <input type="checkbox" data-shoulder${t.shoulder_on ? ' checked' : ''} title="show shoulder patches"></label><select data-pic="shoulder_img">${opts(t.shoulder_img)}</select></div>
      <p class="ue-note">The NHL's versions of the logo are in the lists. Anything else: add it to the team's own pictures, for both uniforms (.png with transparency, or .svg; a plain background is dropped):</p>
      <div class="ue-art">${this.art.map(p => `<span class="ue-artitem" title="${h(p.name)}"><img alt="" src="${thumb(p.name)}"><button class="ue-iconbtn" data-artdel="${h(p.name)}" title="remove this picture">×</button></span>`).join('')}
        <label class="ue-btn ue-artadd">+ Add picture<input type="file" accept=".png,.svg,image/png,image/svg+xml" hidden></label></div>`;
  }

  pantPicture() {
    const t = this.t(), cur = t.pant_img || '';
    const opt = (v, label) => `<option value="${h(v)}"${v === cur ? ' selected' : ''}>${h(label)}</option>`;
    const thumb = n => n === 'logo' ? `/api/logos/img?mod=${encodeURIComponent(this.mod)}&slot=${this.info().slot}&look=face`
      : `/api/uniform/art.png?mod=${encodeURIComponent(this.mod)}&abbr=${this.team}&name=${encodeURIComponent(n)}`;
    return `<p class="ue-note">A graphic down the side of the leg (a bolt, a logo). Add your own in Jersey &gt; Crest &amp; patches (.png or .svg). Both legs share it: the other leg shows it mirrored.</p>
      <div class="ue-pic">${cur ? `<img alt="" src="${thumb(cur)}">` : '<span></span>'}<label>Picture${cur ? ` <label class="ue-toggle" title="flip it left to right (both legs)"><input type="checkbox" data-pantflip${t.pant_img_flip ? ' checked' : ''}> mirror</label>` : ''}</label><select data-pantpic>${opt('', 'None')}${opt('logo', 'Team logo')}
        ${this.nhl.length ? `<optgroup label="NHL versions">${this.nhl.map(p => opt(p.name, p.label)).join('')}</optgroup>` : ''}
        ${this.art.length ? `<optgroup label="Team pictures">${this.art.map(p => opt(p.name, p.name.replace(/\.(png|svg)$/i, ''))).join('')}</optgroup>` : ''}</select></div>
      ${cur ? `<div class="ue-colors">${PANT_PIC_ROLES.map(r => this.colorRow(r)).join('')}</div>${this.sliders(PANT_PIC_PLACE)}` : ''}`;
  }

  pantPictureBind() {
    const B = this.root.querySelector('.ue-insp-body'), sel = B.querySelector('[data-pantpic]');
    if (!sel) return;
    const fl = B.querySelector('[data-pantflip]');
    if (fl) fl.onchange = () => { this.t().pant_img_flip = fl.checked; this.changed(); };
    sel.onchange = () => {
      this.t().pant_img = sel.value;
      if (!sel.value) { this.inspector(); this.overlay(); this.changed(); return; }      // none: the section shuts
      const box = sel.closest('.ue-sec-in');
      box.innerHTML = this.pantPicture(); this.pantPictureBind(); this.inspectorColorsRebind(); this.bindSliders(box);
      this.changed();
    };
  }

  picturesBind() {
    const B = this.root.querySelector('.ue-insp-body'), t = this.t();
    if (!B.querySelector('.ue-pic')) return;
    const redraw = () => { const s = B.querySelector('.ue-pics'); if (s) { s.innerHTML = this.pictures(); this.picturesBind(); } };
    B.querySelectorAll('[data-pic]').forEach(sel => sel.onchange = () => { t[sel.dataset.pic] = sel.value; redraw(); this.changed(); });
    B.querySelectorAll('[data-artdel]').forEach(b => b.onclick = async () => {
      const n = b.dataset.artdel;
      if (!confirm(`Remove the picture ${n} from ${this.team}? Uniforms using it go back to the team logo.`)) return;
      const r = await this.api('/api/uniform/art/remove', { mod: this.mod, abbr: this.team, name: n });
      this.art = r.art;
      for (const sd of ['home', 'away', 'alt']) for (const k of ['crest_img', 'shoulder_img']) if (this.st[sd][k] === n) this.st[sd][k] = '';
      redraw(); this.changed();
    });
    const f = B.querySelector('.ue-artadd input');
    if (f) f.onchange = () => {
      const file = f.files[0]; if (!file) return;
      const rd = new FileReader();
      rd.onload = async () => {
        try {
          const r = await this.api('/api/uniform/art', { mod: this.mod, abbr: this.team, name: file.name, data: rd.result });
          this.art = r.art; redraw();
          this.footer(`Added ${h(r.name)}: pick it as the crest or the shoulder patches.`, true);
        } catch (e) { this.footer('Could not add the picture: ' + h(e.message)); }
      };
      rd.readAsDataURL(file);
    };
  }

  sliders(groups) {
    const t = this.t();
    const toggle = name => name === 'Crest' ? `<span style="flex:1"></span><label class="ue-toggle"><input type="checkbox" data-crest${t.crest_on ? ' checked' : ''}> show</label>`
      : name === 'Shoulder patches' ? `<span style="flex:1"></span><select data-shat title="where the patches go: the shoulders, or the sleeves (between the sleeve stripes)"><option value="shoulder"${t.shoulder_at !== 'sleeve' ? ' selected' : ''}>On the shoulders</option><option value="sleeve"${t.shoulder_at === 'sleeve' ? ' selected' : ''}>On the sleeves</option></select>${t.shoulder_at === 'sleeve' ? '<button class="ue-btn ghost" data-slcentre title="put it in the middle of the sleeve stripes">Centre on the stripes</button>' : ''}<label class="ue-toggle"><input type="checkbox" data-shoulder${t.shoulder_on ? ' checked' : ''}> show</label>`
      : name === 'Slant' ? `<span style="flex:1"></span><select data-slant title="how a tilted band runs around the arm"><option value="wave"${t.sleeve_slant !== 'straight' ? ' selected' : ''}>Slant: curved</option><option value="straight"${t.sleeve_slant === 'straight' ? ' selected' : ''}>Slant: straight</option></select>` : '';
    return groups.map(([name, note, items]) => `<div class="ue-group">${name ? `<h4>${name} <small>${note}</small>${toggle(name)}</h4>` : note ? `<p class="ue-note">${note}</p>` : ''}
      ${items.map(([k, label, a, b, step, only]) => `<div class="ue-slider"${only ? ` data-only="${only}"${this.hasBlock() ? '' : ' hidden'}` : ''}><label for="r_${k}">${label}</label>
        <input id="r_${k}" type="range" data-k="${k}" min="${a}" max="${b}" step="${step}" value="${t[k]}">
        <input type="number" data-k="${k}" min="${a}" max="${b}" step="${step}" value="${t[k]}">
        <button class="ue-iconbtn rs" data-reset="${k}" title="back to the saved value">↺</button></div>`).join('')}</div>`).join('');
  }

  // ------------------------------------------------------------------ stripe lists
  // [[width px (or 'rest': to the end), colour role or '#hex'], ...]: the socks' from the band's top edge
  // (sock_y) toward the ankle, the hem's from hem_y up the jersey, the sleeve's from the cuff side up the
  // arm. None set (null) = the style preset's (the socks: the jersey's hem stripes), as jerseys.py does.
  stripes(kind) {
    const t = this.t(), st = this.meta.styles[t.style] || { hem: [], sleeve: [] };
    if (kind === 'hem') return t.hem_stripes || st.hem;
    if (kind === 'sleeve') return t.sleeve_stripes || st.sleeve;
    if (kind === 'pant') return t.pant_stripes || [];
    if (kind === 'zone') return t.zone_stripes || [];
    if (t.sock_stripes) return t.sock_stripes;
    let s = this.stripes('hem').filter(([w]) => w !== 'rest');
    if (!s.length) s = this.stripes('sleeve');
    return s.filter(([w]) => w !== 'rest').map(([w, r]) => [Math.round(w * t.sock_scale), r]);
  }

  ownStripes(kind = 'sock') {                          // the template's own list, made on the first edit
    const t = this.t(), k = kind + '_stripes';
    if (!t[k]) t[k] = this.stripes(kind).map(x => x.slice());
    return t[k];
  }

  stripeColour(c, d = 0) {                              // a colour, a role, or a role that follows a team colour
    const t = this.t();
    if (!c || c === 'none') return '';
    if (c.startsWith('#')) return c;
    const v = t[c] || t.body;
    return d < 3 && v && !v.startsWith('#') ? this.stripeColour(v, d + 1) : v;
  }

  stripeList(kind) {
    const t = this.t(), list = this.stripes(kind), own = kind === 'pant' || kind === 'zone', follow = !own && !t[kind + '_stripes'], rest = !own && kind !== 'sock';
    const rows = list.map(([w, c, fr], i) => {
      const k = kind + ':' + i, own = c.startsWith('#');
      const front = kind === 'hem' ? `<button class="ue-iconbtn ue-front${fr === 'front' ? ' on' : ''}" data-front title="${fr === 'front' ? 'front only: the back is plain under this stripe (click: on the back too)' : 'on the front and the back (click: front only, e.g. a band at the height of the crest)'}">F</button>` : '';
      return `<div class="ue-stripe${this.active === k ? ' active' : ''}" data-i="${i}">
        <span class="sw${c === 'none' ? ' none' : ''}" style="${c === 'none' ? '' : `background:${this.stripeColour(c)}`}" title="${c === 'none' ? 'no colour: what is under the stripe shows' : ''}"><input type="color" value="${c === 'none' ? '#FFFFFF' : this.stripeColour(c)}" title="pick a colour"></span>
        <select title="the stripe's colour">${STRIPE_ROLES.map(([r, n]) => `<option value="${r}"${r === c ? ' selected' : ''}>${n}</option>`).join('')}<option value="own"${own ? ' selected' : ''}>${own ? c : 'Own colour'}</option></select>
        <input ${rest ? 'type="text"' : `type="number" min="1" max="${kind === 'zone' ? 120 : 40}" step="1"`} class="w" value="${w}" title="width (sheet px)${rest ? '; rest = all the way' : ''}">
        <span class="ue-stripe-btns">${front}<button class="ue-iconbtn" data-mv="-1" title="move up"${i ? '' : ' disabled'}>↑</button><button class="ue-iconbtn" data-mv="1" title="move down"${i < list.length - 1 ? '' : ' disabled'}>↓</button><button class="ue-iconbtn" data-del title="remove">×</button></span></div>`;
    }).join('');
    const total = list.reduce((a, [w]) => a + (w === 'rest' ? 0 : +w), 0);
    const note = {
      sock: follow ? "Following the jersey's hem stripes. Change one to give the socks their own." : 'From the top of the band down toward the skate.',
      hem: follow ? `The ${h(t.style)} preset's. Change one to make them your own.` : 'The first stripe is the lowest, the next ones stacked above it; a first width of rest fills everything below the start.',
      sleeve: follow ? `The ${h(t.style)} preset's. Change one to make them your own.` : 'From the cuff line up the arm; rest runs on to the block top.',
      pant: 'Across the side of the leg, centred on it, the first toward the back; carried on at the waist.',
      zone: 'Beside the line, the first touching it, along the edges the line follows.',
    }[kind];
    const gap = kind === 'hem' ? `<label class="ue-hemgap">Start <input type="number" min="0" max="212" step="1" data-hemgap value="${512 - t.hem_y}"> px above the bottom edge${512 - t.hem_y > 0 && list.length && list[0][0] !== 'rest' ? ' <small>(jersey colour below)</small>' : ''}</label>` : '';
    return `<div class="ue-stripebox" data-kind="${kind}"><p class="ue-note">${note}</p>${gap}
      <div class="ue-stripes">${rows || `<p class="ue-note">No stripes${kind === 'sock' ? ': a plain sock' : kind === 'pant' ? ': plain pants' : ''}.</p>`}</div>
      <div class="ue-stripe-foot"><button class="ue-btn" data-add${list.length >= 10 ? ' disabled title="10 stripes at most"' : ''}>+ Add stripe</button>
        ${follow || own ? '' : `<button class="ue-btn ghost" data-follow title="${kind === 'sock' ? "use the jersey's hem stripes again" : "the preset's stripes again"}">${kind === 'sock' ? 'Match the jersey' : 'Back to the preset'}</button>`}
        <small>${total} px${kind === 'sock' && t.sock_y + total > 128 ? ' · runs past the ankle' : ''}</small></div></div>`;
  }

  stripeBind(kind) {
    const B = this.root.querySelector('.ue-insp-body'), t = this.t();
    const box = B.querySelector(`.ue-stripebox[data-kind="${kind}"]`);
    if (!box) return;
    const redraw = () => { this.refreshStripes(); this.changed(); };
    box.querySelectorAll('.ue-stripe').forEach(row => {
      const i = +row.dataset.i;
      row.onclick = () => { this.active = kind + ':' + i; B.querySelectorAll('.ue-stripe, .ue-color').forEach(x => x.classList.toggle('active', x === row)); };
      row.querySelector('input[type=color]').oninput = e => { this.ownStripes(kind)[i][1] = e.target.value.toUpperCase(); redraw(); };
      row.querySelector('select').onchange = e => { const s = this.ownStripes(kind); s[i][1] = e.target.value === 'own' ? this.stripeColour(s[i][1]).toUpperCase() : e.target.value; redraw(); };
      const w = row.querySelector('input.w');
      w.oninput = () => { const s = w.value.trim().toLowerCase(), v = parseInt(s, 10);
        if (s === 'rest' && kind !== 'sock') { this.ownStripes(kind)[i][0] = 'rest'; this.changed(); }
        else if (v > 0) { this.ownStripes(kind)[i][0] = Math.min(v, kind === 'sock' || kind === 'pant' ? 40 : kind === 'zone' ? 120 : 200); this.changed(); } };
      w.onchange = () => redraw();
      row.querySelectorAll('[data-mv]').forEach(b => b.onclick = ev => { ev.stopPropagation(); const s = this.ownStripes(kind), j = i + +b.dataset.mv; [s[i], s[j]] = [s[j], s[i]]; this.active = kind + ':' + j; redraw(); });
      row.querySelector('[data-del]').onclick = ev => { ev.stopPropagation(); this.ownStripes(kind).splice(i, 1); this.active = 'body'; redraw(); };
      const fb = row.querySelector('[data-front]');       // a hem stripe on the front only, or both
      if (fb) fb.onclick = ev => { ev.stopPropagation(); const s = this.ownStripes(kind)[i];
        if (s[2] === 'front') s.length = 2; else s[2] = 'front'; redraw(); };
    });
    const add = box.querySelector('[data-add]');
    if (add) add.onclick = () => { const s = this.ownStripes(kind); s.push([6, s.length >= 2 ? s[s.length - 2][1] : 'c2']); this.active = kind + ':' + (s.length - 1); redraw(); };
    const fol = box.querySelector('[data-follow]');
    if (fol) fol.onclick = () => { t[kind + '_stripes'] = null; this.active = 'body'; redraw(); };
    const gap = box.querySelector('[data-hemgap]');      // the hem line, counted from the bottom edge
    if (gap) {
      gap.oninput = () => { const v = parseInt(gap.value, 10); if (v >= 0 && v <= 212) this.set('hem_y', 512 - v); };
      gap.onchange = () => redraw();
    }
  }

  // every stripe list and the style picker shown, drawn again (a list follows another, or a colour)
  refreshStripes() {
    const B = this.root.querySelector('.ue-insp-body');
    B.querySelectorAll('.ue-stripebox').forEach(box => { const k = box.dataset.kind; box.outerHTML = this.stripeList(k); this.stripeBind(k); });
    const P = B.querySelector('.ue-stylepick');
    if (P) { P.outerHTML = this.stylePicker(); this.stylePickerBind(); }
    B.querySelectorAll('[data-only=block]').forEach(x => { x.hidden = !this.hasBlock(); });
  }

  // the stripe presets: one compact button (the current look), opening a searchable grid
  stylePicker() {
    const t = this.t(), custom = !!(t.hem_stripes || t.sleeve_stripes), n = Object.keys(this.meta.styles).length;
    return `<div class="ue-stylepick"><button class="ue-stylecur" type="button" title="choose a stripe preset">${this.styleIcon(t.style, true)}
        <span><b>${custom ? 'Custom stripes' : h(t.style)}</b><small>${custom ? 'started from ' + h(t.style) : 'preset · ' + n + ' to choose from'}</small></span><i>▾</i></button>
      <div class="ue-stylepop" hidden><input class="ue-stylesearch" placeholder="Search presets" spellcheck="false">
        <div class="ue-styles">${Object.keys(this.meta.styles).map(s => `<button class="ue-style${s === t.style && !custom ? ' on' : ''}" data-s="${s}">${this.styleIcon(s)}<span>${s}</span></button>`).join('')}</div></div></div>`;
  }

  stylePickerBind() {
    const P = this.root.querySelector('.ue-insp-body .ue-stylepick');
    if (!P) return;
    const pop = P.querySelector('.ue-stylepop'), q = P.querySelector('.ue-stylesearch');
    P.querySelector('.ue-stylecur').onclick = () => { pop.hidden = !pop.hidden; if (!pop.hidden) q.focus(); };
    q.oninput = () => { const v = q.value.toLowerCase(); P.querySelectorAll('.ue-style').forEach(b => { b.hidden = !b.dataset.s.includes(v); }); };
    q.onkeydown = e => { if (e.key === 'Escape') pop.hidden = true; };
    P.querySelectorAll('.ue-style').forEach(b => b.onclick = () => {
      const t = this.t();
      if ((t.hem_stripes || t.sleeve_stripes) && !confirm(`Replace your own hem and sleeve stripes with the ${b.dataset.s} preset?`)) return;
      t.style = b.dataset.s; t.hem_stripes = null; t.sleeve_stripes = null;
      this.refreshStripes(); this.overlay(); this.changed();
    });
  }

  // ------------------------------------------------------------------ side panels
  sidePanel(which) {
    const t = this.t();
    const role = (k, label, none) => {
      const v = t[k] || '', own = v.startsWith('#'), shown = v ? this.stripeColour(v) : (k === 'side_col' ? this.stripeColour('c2') : '');
      return `<div class="ue-stripe ue-siderole" data-sk="${k}">
        <span class="sw" style="background:${shown || 'transparent'}"><input type="color" value="${shown || '#808080'}" title="pick a colour"></span>
        <label>${label}</label>
        <select>${none ? `<option value=""${!v ? ' selected' : ''}>${none}</option>` : ''}${STRIPE_ROLES.map(([r, n]) => `<option value="${r}"${r === v ? ' selected' : ''}>${n}</option>`).join('')}<option value="own"${own ? ' selected' : ''}>${own ? v : 'Own colour'}</option></select></div>`;
    };
    if (which === 'side') return `      <p class="ue-note">Down each side of the body from under the arm to the hem, wrapping onto the back (and, if set, along the underarm).</p>
      <div>${role('side_col', 'Panel', 'Main stripe')}${this.sliders(SIDE_PLACE)}</div>`;
    return `      <p class="ue-note">Down each side of the body from under the arm to the hem, wrapping onto the back (and, if set, along the underarm).</p>
      <div>${role('side_col', 'Panel', 'Main stripe')}${this.sliders(SIDE_PLACE)}</div>`;
  }

  // ------------------------------------------------------------------ the shoulder zone
  // the tops of the shoulders and the outside of the arms: its own colour inside, a line and stripes
  // along its edges (jerseys.ZONE_DEFAULTS)
  zonePanel() {
    const t = this.t();
    const sel = (k, label, opts) => `<label for="zs_${k}">${label}</label><select id="zs_${k}" data-zsel="${k}">${opts.map(([v, n]) => `<option value="${v}"${t[k] === v ? ' selected' : ''}>${n}</option>`).join('')}</select>`;
    const cur = ZONE_SHAPES.find(([, , , v]) => Object.entries(v).every(([k, x]) => t[k] === x));
    return `<p class="ue-note">The tops of the shoulders and the outside of the arms: a colour inside it (or none), a line and stripes along its edges.</p>
      <div class="ue-zshapes">${ZONE_SHAPES.map(([k, n, tip]) => `<button class="ue-btn ghost${cur && cur[0] === k ? ' on' : ''}" data-zshape="${k}" title="${tip}">${n}</button>`).join('')}</div>
      ${`<div class="ue-colors">${ZONE_ROLES.map(r => this.colorRow(r)).join('')}</div>`}
      <div class="ue-zfields">${sel('zone_chest', 'Across the chest', [['flat', 'flat (a yoke)'], ['v', 'a V to the neck'], ['none', 'none (the arms only)']])}
      ${sel('zone_end', 'Its end on the arm', [['round', 'rounded (Rounding)'], ['flare', 'flaring into the sleeve stripes']])}
      ${sel('zone_edges', 'The line and stripes', [['both', 'all round, the back too'], ['front', 'along the front edge only']])}</div>
      <h4 class="ue-sub">Stripes beside the line</h4>${this.stripeList('zone')}
      <div class="ue-zfields">${sel('zone_stripe_side', 'Stripes', [['out', 'outside the zone'], ['in', 'inside the zone']])}</div>
      <label class="ue-toggle"><input type="checkbox" data-zchest${t.zone_chest_stripes ? ' checked' : ''}> The stripes across the chest too</label>
      ${this.sliders(ZONE_PLACE)}`;
  }

  zoneBind() {
    const B = this.root.querySelector('.ue-insp-body'), t = this.t(), sec = B.querySelector('[data-s="zone"] .ue-sec-in');
    if (!sec) return;
    const redraw = () => { sec.innerHTML = this.zonePanel(); this.zoneBind(); this.bindSliders(sec); this.inspectorColorsRebind(); this.overlay(); this.changed(); };
    sec.querySelectorAll('[data-zsel]').forEach(x => x.onchange = () => { t[x.dataset.zsel] = x.value; redraw(); });
    sec.querySelectorAll('[data-zshape]').forEach(b => b.onclick = () => { Object.assign(t, ZONE_SHAPES.find(([k]) => k === b.dataset.zshape)[3]); redraw(); });
    const c = sec.querySelector('[data-zchest]');
    if (c) c.onchange = () => { t.zone_chest_stripes = c.checked; redraw(); };
    sec.querySelectorAll('.ue-slider [data-k="zone_curve"]').forEach(x => { x.closest('.ue-slider').hidden = t.zone_chest !== 'flat'; });
    this.stripeBind('zone');
  }

  sideBind() {
    this.sideBindOne('side');
  }

  sideBindOne(which) {
    const B = this.root.querySelector('.ue-insp-body'), t = this.t(), sec = B.querySelector(`[data-s="${which}"] .ue-sec-in`);
    if (!sec) return;
    const redraw = () => { sec.innerHTML = this.sidePanel(which); this.sideBindOne(which); this.bindSliders(sec); this.overlay(); this.changed(); };
    const on = (sel, f) => { const x = sec.querySelector(sel); if (x) x.onchange = e => { f(e.target); redraw(); }; };
    sec.querySelectorAll('.ue-siderole').forEach(row => {
      const k = row.dataset.sk;
      row.querySelector('select').onchange = e => { t[k] = e.target.value === 'own' ? row.querySelector('input[type=color]').value.toUpperCase() : e.target.value; redraw(); };
      row.querySelector('input[type=color]').onchange = e => { t[k] = e.target.value.toUpperCase(); redraw(); };
    });
  }

  bindSliders(root) {
    root.querySelectorAll('input[type=range][data-k], input[type=number][data-k]').forEach(i => i.oninput = () => { const v = parseFloat(i.value); if (!isNaN(v)) this.set(i.dataset.k, v); });
    root.querySelectorAll('[data-reset]').forEach(b => b.onclick = () => { const k = b.dataset.reset; this.set(k, this.savedT(k)); this.overlay(); });
  }

  // a slider's value as last saved (the numbers over a game's jersey never saved yet: as they started)
  savedT(k) {
    const o = JSON.parse(this.saved);
    return (this.gameAlt() ? (o.alt_num || {})[this.altCode()] || ((this.c.jcol || {})[this.altCode()] || {}).num || this.num() : o[this.side])[k];
  }

  colorRow([k, label, optional, autoIs, noneOk]) {
    if (String(k).startsWith('g:')) return this.goalieRow(k);
    const t = this.t(), v0 = t[k] || '', none = v0 === 'none', v = none ? '' : v0, auto = optional && !v0;
    const fol = TEAM_ROLES.find(([r]) => r === v), shown = fol ? this.stripeColour(v) : v;
    return `<div class="ue-color${auto ? ' auto' : ''}${none ? ' none' : ''}${noneOk ? ' noneok' : ''}${fol ? ' follows' : ''}${this.active === k ? ' active' : ''}" data-k="${k}">
      <span class="sw" style="background:${shown || 'transparent'}"><input type="color" value="${shown || '#808080'}" title="pick a colour"></span>
      <label>${label}${auto ? ` <small style="color:var(--ue-faint)">auto${autoIs ? ' · ' + autoIs : ''}</small>` : ''}${none ? ' <small style="color:var(--ue-faint)">none</small>' : ''}${fol ? ` <small class="ue-follow">= ${fol[1]}</small>` : ''}</label>
      <input class="hex" value="${h(shown)}" placeholder="${none ? 'none' : 'auto'}" spellcheck="false" title="${fol ? 'follows the team colour ' + fol[1] + '; type or pick to give it its own' : ''}">
      ${noneOk ? `<button class="ue-iconbtn${none ? ' on' : ''}" data-none title="${none ? 'give it a colour again' : 'none: leave it out'}">∅</button>` : ''}
      ${optional ? `<button class="ue-iconbtn${auto ? ' on' : ''}" data-auto title="${auto ? 'set a colour' : 'automatic' + (autoIs ? ' (the ' + autoIs + "'s colour)" : '')}">A</button>` : '<span></span>'}</div>`;
  }

  setColor(k, v) {
    if (String(k).startsWith('g:')) {                     // a goalie piece's layer
      this.gSet(k, v);
      const row = this.root.querySelector(`.ue-color[data-k="${k}"]`);
      if (row) row.outerHTML = this.goalieRow(k);
      this.inspectorColorsRebind(); this.refreshGear(); this.footer();
      return;
    }
    if (String(k).startsWith('k:')) {                     // the gloves or helmet over one of the game's jerseys
      const all = this.st.alt_kit = this.st.alt_kit || {}, code = this.altCode(), kit = all[code] = { ...all[code] };
      if (v) kit[k.slice(2)] = v; else delete kit[k.slice(2)];
      if (!Object.keys(kit).length) delete all[code];
      for (const [r] of KIT_ROWS) {                        // the row in hand keeps its colour picker open
        const row = this.root.querySelector(`.ue-color[data-k="${r}"]`);
        if (row && !(r === k && row.querySelector('input[type=color]') === document.activeElement)) row.outerHTML = this.kitRow(r);
        else if (row) { row.querySelector('.sw').style.background = v; row.querySelector('.hex').value = v; row.classList.toggle('auto', !v); }
      }
      this.inspectorColorsRebind(); this.footer();
      this.gamePreview();
      return;
    }
    const m = /^(sock|hem|sleeve|pant|zone):(\d+)$/.exec(String(k));
    if (m) {                                            // a stripe of one of the lists
      const s = this.ownStripes(m[1]), i = +m[2];
      if (s[i]) s[i][1] = v;
      this.refreshStripes();
      this.changed();
      return;
    }
    this.t()[k] = v;
    if (TEAM_ROLES.some(([r]) => r === k)) {              // a team colour: the rows and chips that follow it
      this.root.querySelectorAll('.ue-color').forEach(row => { row.outerHTML = this.colorRow(ROLES.find(r => r[0] === row.dataset.k)); });
      this.root.querySelectorAll('.ue-chip[data-role]').forEach(c => { c.style.background = this.t()[c.dataset.role] || ''; });
    } else {
      const row = this.root.querySelector(`.ue-color[data-k="${k}"]`);
      if (row) row.outerHTML = this.colorRow(ROLES.find(r => r[0] === k));
    }
    this.inspectorColorsRebind();
    this.refreshStripes();                               // stripes that follow a colour show its new value
    const sec = this.root.querySelector('[data-s="side"] .ue-sec-in');
    if (sec) { sec.innerHTML = this.sidePanel('side'); this.sideBindOne('side'); this.bindSliders(sec); }
    this.changed();
  }

  inspectorColorsRebind() {
    // (re-)attach the handlers of the colour rows
    const B = this.root.querySelector('.ue-insp-body'), t = this.t();
    B.querySelectorAll('.ue-color').forEach(row => {
      const k = row.dataset.k, get = () => k.startsWith('g:') ? this.gGet(k) : k.startsWith('k:') ? this.kit()[k.slice(2)] : t[k];
      row.onclick = () => { this.active = k; B.querySelectorAll('.ue-color, .ue-stripe').forEach(x => x.classList.toggle('active', x === row)); };
      row.querySelector('input[type=color]').oninput = e => this.setColor(k, e.target.value.toUpperCase());
      row.querySelector('.hex').onchange = e => { const v = e.target.value.trim(); if (/^#?[0-9a-f]{6}$/i.test(v)) this.setColor(k, ('#' + v.replace('#', '')).toUpperCase()); else e.target.value = get() || ''; };
      const a = row.querySelector('[data-auto]');
      if (a) a.onclick = ev => { ev.stopPropagation(); if (get()) this.setColor(k, ''); else this.setColor(k, row.querySelector('input[type=color]').value.toUpperCase()); };
      const nb = row.querySelector('[data-none]');
      if (nb) nb.onclick = ev => { ev.stopPropagation(); this.setColor(k, t[k] === 'none' ? '' : 'none'); };
    });
  }

  styleIcon(s, current) {
    // a little jersey in this template's colours: the style's hem stripes (from the bottom up) and
    // sleeve bands (from the cuff up the arm), as the sheet stacks them; current: the template's own lists
    const t = this.t(), st = current ? { hem: this.stripes('hem'), sleeve: this.stripes('sleeve') } : this.meta.styles[s];
    const col = r => this.stripeColour(r) || t.body;
    const k = 1 / 3.4;                                   // sheet px -> icon px
    let g = `<rect width="60" height="44" fill="#0e1013"/>
      <rect x="4" y="6" width="11" height="28" rx="2" fill="${t.body}"/><rect x="45" y="6" width="11" height="28" rx="2" fill="${t.body}"/>
      <rect x="16" y="4" width="28" height="38" rx="2" fill="${t.body}"/>`;
    let y = 40 - (512 - t.hem_y) * k;
    if (st.hem.length && st.hem[0][0] === 'rest') { g += `<rect x="16" y="${y}" width="28" height="${42 - y}" fill="${col(st.hem[0][1])}"/>`; }
    for (const [w, r] of st.hem) { if (w === 'rest') continue; const hh = w * k * t.hem_scale; y -= hh; g += `<rect x="16" y="${y}" width="28" height="${hh}" fill="${col(r)}"/>`; }
    let a = 34 - t.sleeve_x * 28 / 128;                  // the sleeve: cuff at the bottom (y 34), shoulder at the top (y 6)
    const stop = 34 - (t.sleeve_top ?? 128) * 28 / 128;  // where a block stops
    for (const [w, r] of st.sleeve) {
      const hh = w === 'rest' ? Math.max(a - stop, 0) : w * k * t.sleeve_scale;
      const top = Math.max(a - hh, 6);
      g += `<rect x="4" y="${top}" width="11" height="${a - top}" fill="${col(r)}"/><rect x="45" y="${top}" width="11" height="${a - top}" fill="${col(r)}"/>`;
      a = top; if (a <= 6) break;
    }
    return `<svg viewBox="0 0 60 44">${g}</svg>`;
  }

  // ------------------------------------------------------------------ actions
  copySide(all) {
    if (this.side === 'alt') {      // the alternate starts from a whole uniform: home's, or (all) away's
      const from = all ? 'away' : 'home';
      this.st.alt = JSON.parse(JSON.stringify(this.st[from]));
      this.changed();
      this.inspector();
      this.footer(`The alternate is now a copy of the ${from} jersey (Revert undoes it).`, true);
      setTimeout(() => this.footer(), 2500);
      return;
    }
    const other = this.side === 'home' ? 'away' : 'home', t = this.t();
    if (all) {                      // the whole jersey: the other side becomes this one
      this.st[other] = JSON.parse(JSON.stringify(t));
      this.footer(`Everything copied to ${other} (Revert undoes it).`, true);
      setTimeout(() => this.footer(), 2500);
      return;
    }
    // everything but the four team colours: what follows a team colour takes the other side's own
    const keep = TEAM_ROLES.map(([r]) => r), o = this.st[other];
    for (const k of Object.keys(t)) if (!keep.includes(k)) o[k] = t[k] && typeof t[k] === 'object' ? JSON.parse(JSON.stringify(t[k])) : t[k];
    this.footer(`Everything but the team colours copied to ${other} (Revert undoes it).`, true);
    setTimeout(() => this.footer(), 2500);
  }

  // the numbers, name and sleeve numbers to the other side, nothing else: a fixed (hex) colour stays the
  // other side's; automatic ones and team roles go across (they resolve to that side's own colours)
  copyNumbers() {
    const other = this.side === 'home' ? 'away' : 'home', t = this.t(), o = this.st[other];
    const fixed = v => typeof v === 'string' && v.startsWith('#');
    let n = 0;
    for (const k of Object.keys(t)) {
      if (!/^(num_|name_|anum_)/.test(k) || (fixed(t[k]) || fixed(o[k])) && /_(fill|in|out|line)$/.test(k)) continue;
      if (o[k] !== t[k]) { o[k] = t[k]; n++; }
    }
    this.footer(`Numbers &amp; names copied to ${other}: ${n} setting${n === 1 ? '' : 's'} changed (Revert undoes it).`, true);
    setTimeout(() => this.footer(), 2500);
  }

  async reset() {
    if (!confirm(`Back to the starting draft for ${this.team}? This replaces both its uniforms.`)) return;
    const r = await this.api('/api/uniform/save', { mod: this.mod, abbr: this.team, reset: true });
    this.st = r.state; this.saved = JSON.stringify(this.st);
    this.refresh();
  }
}
