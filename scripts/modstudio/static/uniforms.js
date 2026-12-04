// Hitz Mod Studio: the uniform editor.
// Teams on the left, the flat uniform sheet in the middle (drag the hem, the sleeve bands, the sock
// bands and the crest right on it), the template's settings on the right. The sheet is the game's own
// texture layout (512x512 uniform + 256x256 name-and-number back), painted over the game's own cloth.

const SW = 776, SH = 512;                       // the preview: sheet (512) + 8 px + back (256)
// colour rows: [key, label, optional (empty = automatic), what automatic means]
const JERSEY_ROLES = [
  ['body', 'Jersey', false], ['c2', 'Main stripe', false], ['c3', 'Accent stripe', false], ['c4', 'Second accent', true, 'jersey'],
  ['collar', 'Collar', true, 'main stripe'], ['yoke', 'Shoulders', true, 'jersey'], ['pants', 'Pants', false],
];
const GLOVE_ROLES = [['gloves', 'Hand', true, 'pants'], ['glove_cuff', 'Cuff', true, 'hand'], ['glove_fingers', 'Fingers', true, 'hand']];
const SOCK_ROLES = [['socks', 'Sock', true, 'jersey']];
const NUMROLES = [['num_fill', 'Number fill', true], ['num_in', 'Inner outline', true], ['num_out', 'Outer outline', true]];
const NAMEROLES = [['name_fill', 'Name', true, 'number fill'], ['name_out', 'Name outline', true, 'inner outline']];
const HELMET_ROLES = [['helmet', 'Shell', true, "the game's helmet"]];
const ROLES = JERSEY_ROLES.concat(GLOVE_ROLES, SOCK_ROLES, NUMROLES, NAMEROLES, HELMET_ROLES);
// a sock stripe's colour: one of the template's colours (follows it) or its own
const STRIPE_ROLES = [['body', 'Jersey'], ['c2', 'Main stripe'], ['c3', 'Accent stripe'], ['c4', 'Second accent'], ['pants', 'Pants'], ['socks', 'Sock']];
const PLACE = [
  ['Hem stripes', 'drag the line across the jersey front', [['hem_y', 'Position', 380, 512, 1], ['hem_scale', 'Size', 0.4, 2.5, 0.05]]],
  ['Sleeve bands', 'measured from the cuff', [['sleeve_x', 'From cuff', 0, 110, 1], ['sleeve_scale', 'Size', 0.4, 2.5, 0.05],
    ['sleeve_top', 'Block top', 40, 128, 1, 'block']]],
  ['Crest', 'drag it, or scroll over it to resize', [['crest_x', 'Across', 180, 332, 1], ['crest_y', 'Up / down', 300, 470, 1], ['crest_w', 'Size', 40, 190, 1]]],
  ['Shoulder patches', 'one each shoulder, top toward the neck', [['shoulder_x', 'Across', 112, 184, 1], ['shoulder_y', 'Up / down', 236, 292, 1], ['shoulder_w', 'Size', 14, 60, 1]]],
];
const PICTURE_KEYS = ['crest_img', 'shoulder_on', 'shoulder_img', 'shoulder_x', 'shoulder_y', 'shoulder_w'];
const SOCK_PLACE = [['Stripes', 'or drag the SOCKS line on the sheet', [['sock_y', 'From top', 0, 120, 1]]]];
const TABS = [['jersey', 'Jersey'], ['socks', 'Socks'], ['gloves', 'Gloves'], ['helmet', 'Helmet'], ['numbers', 'Numbers'], ['goalie', 'Goalies']];
const REGIONS = [
  [128, 288, 256, 224, 'Jersey front'], [128, 0, 256, 228, 'Jersey back (upside down)'], [100, 228, 312, 72, 'Shoulders'],
  [0, 188, 128, 158, 'Sleeve'], [384, 188, 128, 158, 'Sleeve'], [0, 0, 128, 188, 'Pants'], [384, 0, 128, 128, 'Socks'],
  [384, 128, 128, 32, 'Collar'], [0, 424, 128, 88, 'Gloves'], [384, 346, 128, 166, 'Pants sides'], [520, 0, 256, 256, 'Back: name & number'], [520, 264, 128, 128, 'Helmet'],
];

const h = (s) => String(s).replace(/[&<>"]/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' })[c]);
const clamp = (v, a, b) => Math.max(a, Math.min(b, v));

export async function mount(root, ctx) {
  const E = new Editor(root, ctx);
  await E.start();
  return E;
}

class Editor {
  constructor(root, ctx) {
    this.root = root; this.api = ctx.api; this.mod = ctx.state.mod; this.ctx = ctx;
    this.side = 'home'; this.view = '3d'; this.regions = false; this.split = 256; this.filter = 'all'; this.q = '';
    this.active = 'body'; this.inflight = false; this.pending = false; this.sel = null;
  }

  async start() {
    this.meta = await this.api('/api/uniforms?mod=' + encodeURIComponent(this.mod));
    const keep = this.ctx.state.uniTeam;
    this.team = this.meta.teams.find(t => t.abbr === keep) ? keep : (this.meta.teams.find(t => t.mode === 'template') || this.meta.teams[0]).abbr;
    this.shell();
    await this.load(this.team);
  }

  // ------------------------------------------------------------------ layout
  shell() {
    this.root.innerHTML = `<div class="ue">
      <aside class="ue-rail">
        <div class="ue-rail-head"><h2>Teams</h2>
          <input class="ue-search" placeholder="Search teams" value="${h(this.q)}">
          <div class="ue-filter">${['all', 'template', 'keep'].map(f => `<button data-f="${f}" class="${this.filter === f ? 'on' : ''}">${{ all: 'All', template: 'Templates', keep: "Game's" }[f]}</button>`).join('')}</div>
          <select class="ue-rail-select"></select></div>
        <div class="ue-teams"></div></aside>
      <section class="ue-stage">
        <div class="ue-bar">
          <div class="ue-title"><img alt=""><h1></h1></div>
          <div class="ue-seg" data-g="mode" title="the game's own uniform (home and away swapped), or one drawn from a stripe template"><button data-v="keep">Game's</button><button data-v="template">Template</button></div>
          <div class="ue-seg" data-g="side"><button data-v="home" title="home: the dark uniform">Home</button><button data-v="away" title="away: the white uniform">Away</button></div>
          <div class="ue-seg" data-g="view"><button data-v="both" title="the player model and the sheet side by side">3D + sheet</button><button data-v="edit">Sheet</button><button data-v="3d">3D</button><button data-v="compare" title="the game's own sheet against the template">Compare</button></div>
          <label class="ue-toggle" title="outline the sheet's regions"><input type="checkbox" class="ue-reg"> Regions</label>
        </div>
        <div class="ue-canvas-wrap"></div></section>
      <aside class="ue-insp"><div class="ue-insp-body"></div>
        <div class="ue-foot"><div class="ue-status"></div>
          <div class="row"><button class="ue-btn primary ue-save">Save &amp; build</button><button class="ue-btn ue-revert" title="undo changes since the last save">Revert</button></div>
          <div class="row"><button class="ue-btn ghost ue-copy"></button><span style="flex:1"></span><button class="ue-btn ghost ue-reset" title="back to the starting draft">Reset to draft</button></div>
        </div></aside></div>`;
    const R = this.root;
    R.querySelector('.ue-search').oninput = e => { this.q = e.target.value.toLowerCase(); this.railList(); };
    R.querySelectorAll('.ue-filter button').forEach(b => b.onclick = () => { this.filter = b.dataset.f; R.querySelectorAll('.ue-filter button').forEach(x => x.classList.toggle('on', x === b)); this.railList(); });
    R.querySelector('.ue-rail-select').onchange = e => this.pick(e.target.value);
    R.querySelectorAll('.ue-seg').forEach(g => g.onclick = e => { const b = e.target.closest('button'); if (!b || b.disabled) return; this.seg(g.dataset.g, b.dataset.v); });
    R.querySelector('.ue-reg').onchange = e => { this.regions = e.target.checked; this.overlay(); };
    R.querySelector('.ue-save').onclick = () => this.save();
    R.querySelector('.ue-revert').onclick = () => { this.st = JSON.parse(this.saved); this.render(); };
    R.querySelector('.ue-reset').onclick = () => this.reset();
    R.querySelector('.ue-copy').onclick = () => this.copySide();
    window.addEventListener('keydown', this._keys = e => this.keys(e));
    this.railList();
  }

  railList() {
    const L = this.meta.teams.filter(t => (this.filter === 'all' || t.mode === this.filter) &&
      (!this.q || (t.abbr + ' ' + t.city + ' ' + t.name).toLowerCase().includes(this.q)));
    const logo = t => `/api/logos/img?mod=${encodeURIComponent(this.mod)}&slot=${t.slot}&look=face`;
    this.root.querySelector('.ue-teams').innerHTML = L.map(t => `<button class="ue-team${t.abbr === this.team ? ' on' : ''}" data-a="${t.abbr}">
        <img src="${logo(t)}" alt="" loading="lazy" onerror="this.style.visibility='hidden'">
        <span><b title="${h(t.city)} ${h(t.name)}">${h(t.name)}</b><small>${h(t.city)} · ${t.abbr}</small></span>
        <span class="ue-pill${t.mode === 'template' ? ' t' : ''}">${t.mode === 'template' ? 'Template' : "Game's"}</span></button>`).join('') ||
      '<p class="ue-note" style="padding:12px">No team matches.</p>';
    this.root.querySelectorAll('.ue-team').forEach(b => b.onclick = () => this.pick(b.dataset.a));
    this.root.querySelector('.ue-rail-select').innerHTML = this.meta.teams.map(t => `<option value="${t.abbr}"${t.abbr === this.team ? ' selected' : ''}>${h(t.city)} ${h(t.name)} — ${t.mode === 'template' ? 'template' : "game's"}</option>`).join('');
  }

  async pick(ab) {
    if (ab === this.team) return;
    if (this.dirty() && !confirm('Discard the unsaved changes to ' + this.team + '?')) { this.railList(); return; }
    await this.load(ab);
  }

  async load(ab) {
    this.team = ab; this.ctx.state.uniTeam = ab;
    this.st = await this.api('/api/uniform?mod=' + encodeURIComponent(this.mod) + '&abbr=' + ab);
    this.palette = this.st.palette || []; this.aspect = this.st.crest_aspect || 1; this.art = this.st.art || [];
    delete this.st.palette; delete this.st.crest_aspect; delete this.st.art;
    this.saved = JSON.stringify(this.st);
    this.railList();
    this.render();
  }

  t() { return this.st[this.side]; }
  dirty() { return this.saved && JSON.stringify(this.st) !== this.saved; }
  info() { return this.meta.teams.find(x => x.abbr === this.team); }

  seg(g, v) {
    if (g === 'mode') { this.st.mode = v; this.render(); }
    if (g === 'side') { this.side = v; this.render(); }
    if (g === 'view') { this.view = v; this.stage(); }
  }

  // ------------------------------------------------------------------ everything for the team
  render() {
    const R = this.root, tm = this.info(), tmpl = this.st.mode === 'template';
    R.querySelector('.ue-title img').src = `/api/logos/img?mod=${encodeURIComponent(this.mod)}&slot=${tm.slot}&look=face`;
    R.querySelector('.ue-title h1').textContent = `${tm.city} ${tm.name}`;
    R.querySelector('.ue-title').title = (tmpl ? 'Template · ' : "The game's uniform · ") + (this.side === 'home' ? 'home (dark)' : 'away (white)');
    if (!tmpl && this.view === 'compare') this.view = 'both';
    R.querySelectorAll('.ue-seg').forEach(g => {
      const cur = { mode: this.st.mode, side: this.side, view: this.view }[g.dataset.g];
      g.querySelectorAll('button').forEach(b => { b.classList.toggle('on', b.dataset.v === cur);
        if (g.dataset.g === 'view' && b.dataset.v === 'compare') b.style.display = tmpl ? '' : 'none'; });
    });
    R.querySelector('.ue-reg').parentElement.style.display = tmpl ? '' : 'none';
    R.querySelector('.ue-copy').textContent = this.side === 'home' ? 'Copy placement to away' : 'Copy placement to home';
    R.querySelector('.ue-copy').style.display = tmpl ? '' : 'none';
    this.inspector();
    this.stage();
    this.footer();
  }

  footer(msg, ok) {
    const s = this.root.querySelector('.ue-status');
    s.className = 'ue-status' + (ok ? ' ok' : '');
    s.innerHTML = msg || (this.dirty() ? '<span class="ue-dirty"></span>Unsaved changes' : 'Saved · in the mod');
    this.root.querySelector('.ue-revert').disabled = !this.dirty();
  }

  changed(previewToo = true) {
    this.footer();
    if (previewToo) this.preview();
    this.overlay();
  }

  // ------------------------------------------------------------------ stage
  stage() {
    const W = this.root.querySelector('.ue-canvas-wrap');
    const tmpl = this.st.mode === 'template', gameSide = this.side === 'home' ? 'a' : 'h';    // the game's dark one is worn at home
    const origUrl = (side, part = '') => `/api/uniform/original.png?abbr=${this.team}&side=${side}${part ? '&part=' + part : ''}`;
    if (this.viewer) { this.viewer.dispose(); this.viewer = null; }
    this.img = null; this.svg = null; this.canvas = null;
    const v = this.view, with3d = v === 'both' || v === '3d', withSheet = v !== '3d';
    const model = `<div class="ue-3d"><div class="ue-3d-views">${['front', 'back', 'left', 'three'].map(k => `<button data-cam="${k}">${{ front: 'Front', back: 'Back', left: 'Side', three: '¾' }[k]}</button>`).join('')}</div>
      <div class="ue-3d-hint">Drag to turn · scroll to zoom · right-drag to move</div></div>`;
    let sheet = '';
    if (withSheet && tmpl) sheet = `<div class="ue-canvas"><img class="sheet" alt="">${v === 'compare' ? `<img class="orig" src="${origUrl(gameSide)}">` : ''}
      <svg viewBox="0 0 ${SW} ${SH}"></svg></div>`;
    if (withSheet && !tmpl) sheet = `<div class="ue-keepsheet"><img src="${origUrl(gameSide)}" alt=""><img src="${origUrl(gameSide, 'BAK')}" alt=""></div>`;
    W.innerHTML = `<div class="ue-stagebox v-${v}">${with3d ? model : ''}${sheet}</div>
      <div class="ue-under"><div class="ue-hint">${!tmpl ? "The game's own uniform, as worn " + (this.side === 'home' ? 'at home' : 'away') + ' after the swap'
        : v === 'compare' ? "Drag the divider: left the game's own, right the template"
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
    if (with3d) {
      const box = W.querySelector('.ue-3d');
      import('/static/model3d.js').then(m => {
        if (!box.isConnected) return;
        const vw = this.viewer = new m.Viewer(box);
        vw.ready.then(() => {
          if (!tmpl) { const hl = new Image(); hl.onload = () => vw.setHelmet(hl); hl.src = origUrl(gameSide, 'HE'); }   // a template's comes with its preview
          if (tmpl) { if (this.prevImg && this.prevImg.complete) vw.setTexture(this.prevImg); }
          else {
            const a = new Image(), b = new Image();
            a.onload = () => vw.setTextures(a, null); b.onload = () => vw.setTextures(null, b);
            a.src = origUrl(gameSide); b.src = origUrl(gameSide, 'BAK');
          }
        });
        box.querySelectorAll('[data-cam]').forEach(b => b.onclick = () => vw.view(b.dataset.cam));
        if (tmpl && { socks: 1, gloves: 1, helmet: 1 }[this.tab]) vw.focus({ socks: 'psocks', gloves: 'pgloveL', helmet: 'helmet' }[this.tab]);
      }).catch(e => { box.innerHTML = '<p class="ue-note" style="padding:16px">The 3D view could not start: ' + h(e.message) + '</p>'; });
    }
    if (tmpl) { this.preview(); this.overlay(); this.compareClip(); }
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
  hasBlock() { const st = this.meta.styles[this.t().style]; return !!(st && st.sleeve.some(([w]) => w === 'rest')); }

  // a picture's height / width: one of the team's own, or ('' or gone) its logo
  aspectOf(name) { const p = name && this.art.find(x => x.name === name); return p ? p.h / p.w : this.aspect; }

  // the two shoulder patches' boxes on the sheet [x, y, w, h], left first: the logo fitted in a
  // shoulder_w square, then turned a quarter (its height runs across the sheet)
  shoulderBoxes() {
    const t = this.t(), a = this.aspectOf(t.shoulder_img), s = t.shoulder_w;
    const fw = a >= 1 ? s / a : s, fh = a >= 1 ? s : s * a;
    return [t.shoulder_x, 512 - t.shoulder_x].map(x => [x - fh / 2, t.shoulder_y - fw / 2, fh, fw]);
  }

  crestBox() {
    const t = this.t(), a = this.aspectOf(t.crest_img);
    let w = t.crest_w, hh = w * a;
    if (a > 1.45) { hh = w * 1.45; w = hh / a; }
    return [t.crest_x - w / 2, t.crest_y - hh / 2, w, hh];
  }

  overlay() {
    if (!this.svg || !this.svg.isConnected || this.st.mode !== 'template') return;
    const t = this.t(), sx = t.sleeve_x;
    const tag = (x, y, s) => `<rect class="tagbg" x="${x}" y="${y - 8}" width="${s.length * 6.2 + 8}" height="15" rx="3"/><text class="tag" x="${x + 4}" y="${y + 3}">${s}</text>`;
    let s = '';
    if (this.regions) s += `<g class="ue-region">${REGIONS.map(([x, y, w, hh, n]) => `<rect x="${x}" y="${y}" width="${w}" height="${hh}"/><text x="${x + 5}" y="${y + 15}">${n}</text>`).join('')}</g>`;
    if (this.view === 'compare') {
      s += `<g class="ue-split" data-h="split"><line x1="${this.split}" y1="0" x2="${this.split}" y2="512"/><line class="hit" x1="${this.split}" y1="0" x2="${this.split}" y2="512" stroke="transparent" stroke-width="18"/><circle cx="${this.split}" cy="256" r="9"/></g>`;
    } else {
      const [cx, cy, cw, ch] = this.crestBox();
      s += `<g class="ue-h" data-h="hem"><line class="hit" x1="128" y1="${t.hem_y}" x2="384" y2="${t.hem_y}"/><line class="line" x1="128" y1="${t.hem_y}" x2="384" y2="${t.hem_y}"/>${tag(132, t.hem_y - 12, 'HEM')}</g>`;
      s += `<line x1="128" y1="${512 - t.hem_y}" x2="384" y2="${512 - t.hem_y}" stroke="#e8b53c60" stroke-dasharray="3 5" vector-effect="non-scaling-stroke"/>`;
      s += `<line x1="520" y1="${512 - t.hem_y}" x2="776" y2="${512 - t.hem_y}" stroke="#e8b53c60" stroke-dasharray="3 5" vector-effect="non-scaling-stroke"/>`;
      for (const x of [sx, 512 - sx]) s += `<g class="ue-h" data-h="sleeve"><line class="hit" x1="${x}" y1="188" x2="${x}" y2="346"/><line class="line" x1="${x}" y1="188" x2="${x}" y2="346"/>${tag(x < 256 ? x + 4 : x - 52, 200, 'CUFF')}</g>`;
      if (this.hasBlock()) for (const x of [t.sleeve_top, 512 - t.sleeve_top]) s += `<g class="ue-h" data-h="top"><line class="hit" x1="${x}" y1="188" x2="${x}" y2="346"/><line class="line" x1="${x}" y1="188" x2="${x}" y2="346"/>${tag(x < 256 ? x - 34 : x + 4, 334, 'TOP')}</g>`;
      s += `<g class="ue-h" data-h="sock"><line class="hit" x1="384" y1="${t.sock_y}" x2="512" y2="${t.sock_y}"/><line class="line" x1="384" y1="${t.sock_y}" x2="512" y2="${t.sock_y}"/>${tag(388, t.sock_y - 12, 'SOCKS')}</g>`;
      if (t.shoulder_on) for (const [x, y, w, hh] of this.shoulderBoxes()) s += `<g class="ue-crest ue-shoulder"><rect class="box" data-h="shoulder" x="${x}" y="${y}" width="${w}" height="${hh}" rx="2"/></g>`;
      if (t.crest_on) s += `<g class="ue-crest"><rect class="box" data-h="crest" x="${cx}" y="${cy}" width="${cw}" height="${ch}" rx="3"/><rect class="knob" data-h="size" x="${cx + cw - 5}" y="${cy + ch - 5}" width="10" height="10" rx="2"/></g>`;
    }
    this.svg.innerHTML = s;
    this.svg.querySelectorAll('[data-h]').forEach(el => el.onmousedown = e => this.drag(e, el.dataset.h, el.closest('.ue-h')));
    const crest = this.svg.querySelector('.ue-crest:not(.ue-shoulder)');
    if (crest) crest.onwheel = e => { e.preventDefault(); this.set('crest_w', clamp(t.crest_w * (e.deltaY < 0 ? 1.05 : 0.95), 40, 190), true); };
    this.svg.querySelectorAll('.ue-shoulder').forEach(g => g.onwheel = e => { e.preventDefault(); this.set('shoulder_w', clamp(Math.round(t.shoulder_w * (e.deltaY < 0 ? 1.06 : 0.94)), 14, 60), true); });
  }

  drag(e, kind, g) {
    e.preventDefault();
    const t = this.t(), [x0, y0] = this.pt(e);
    const start = { hem_y: t.hem_y, sleeve_x: t.sleeve_x, sleeve_top: t.sleeve_top, sock_y: t.sock_y, crest_x: t.crest_x, crest_y: t.crest_y, crest_w: t.crest_w,
      shoulder_x: t.shoulder_x, shoulder_y: t.shoulder_y, split: this.split };
    const rightSleeve = (kind === 'sleeve' || kind === 'top' || kind === 'shoulder') && x0 > 256;
    this.sel = kind; if (g) g.classList.add('drag');
    const move = ev => {
      const [x, y] = this.pt(ev), dx = x - x0, dy = y - y0;
      if (kind === 'hem') this.set('hem_y', Math.round(clamp(start.hem_y + dy, 300, 512)));
      if (kind === 'sleeve') this.set('sleeve_x', Math.round(clamp(start.sleeve_x + (rightSleeve ? -dx : dx), 0, 120)));
      if (kind === 'top') this.set('sleeve_top', Math.round(clamp(start.sleeve_top + (rightSleeve ? -dx : dx), 40, 128)));
      if (kind === 'sock') this.set('sock_y', Math.round(clamp(start.sock_y + dy, 0, 127)));
      if (kind === 'crest') { this.set('crest_x', Math.round(clamp(start.crest_x + dx, 140, 372))); this.set('crest_y', Math.round(clamp(start.crest_y + dy, 290, 490))); }
      if (kind === 'size') this.set('crest_w', Math.round(clamp(start.crest_w + dx * 2, 40, 190)));
      if (kind === 'shoulder') { this.set('shoulder_x', Math.round(clamp(start.shoulder_x + (rightSleeve ? -dx : dx), 112, 184))); this.set('shoulder_y', Math.round(clamp(start.shoulder_y + dy, 236, 292))); }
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
    if (!this.sel || /INPUT|SELECT|TEXTAREA/.test(document.activeElement.tagName) || this.st.mode !== 'template') return;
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
    if (this.sel === 'shoulder') { this.set('shoulder_x', clamp(t.shoulder_x + k[0], 112, 184)); this.set('shoulder_y', clamp(t.shoulder_y + k[1], 236, 292)); }
  }

  set(k, v, fromWheel) {
    this.t()[k] = typeof v === 'number' ? Math.round(v * 100) / 100 : v;
    const r = this.root.querySelector(`input[type=range][data-k="${k}"]`), n = this.root.querySelector(`input[type=number][data-k="${k}"]`);
    if (r) r.value = this.t()[k];
    if (n) n.value = this.t()[k];
    this.changed();
    if (fromWheel) this.overlay();
  }

  async preview() {
    if (this.st.mode !== 'template') return;
    if (this.inflight) { this.pending = true; return; }
    this.inflight = true; if (this.canvas) this.canvas.classList.add('busy');
    try {
      const r = await fetch('/api/uniform/preview', { method: 'POST', headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ mod: this.mod, abbr: this.team, side: this.side, t: this.t() }) });
      if (r.ok) {
        const u = URL.createObjectURL(await r.blob());
        if (this.lastUrl) URL.revokeObjectURL(this.lastUrl);
        this.lastUrl = u;
        if (this.img && this.img.isConnected) this.img.src = u;
        if (!this.prevImg) { this.prevImg = new Image(); this.prevImg.onload = () => { if (this.viewer) this.viewer.setTexture(this.prevImg); }; }
        this.prevImg.src = u;
      }
    } finally {
      this.inflight = false; if (this.canvas) this.canvas.classList.remove('busy');
      if (this.pending) { this.pending = false; this.preview(); }
    }
    this.compareClip();
    this.numbers();
  }

  numbers() {
    const im = this.root.querySelector('.ue-numbers img');
    if (!im) return;
    clearTimeout(this._nt);
    this._nt = setTimeout(async () => {
      const r = await fetch('/api/uniform/numbers', { method: 'POST', headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ mod: this.mod, abbr: this.team, side: this.side, t: this.t() }) });
      if (r.ok) { const u = URL.createObjectURL(await r.blob()); if (im.dataset.u) URL.revokeObjectURL(im.dataset.u); im.src = u; im.dataset.u = u; }
    }, 200);
  }

  // ------------------------------------------------------------------ inspector
  // The team's colours (from its logo) stay on top; below them a tab per piece of the uniform.
  inspector() {
    const B = this.root.querySelector('.ue-insp-body');
    if (this.st.mode !== 'template') {
      B.innerHTML = `<details class="ue-sec" open><summary>Uniform</summary><div class="ue-sec-in">
        <p class="ue-note">This team wears the game's own uniforms, with home and away swapped: today's NHL wears the dark uniform at home.</p>
        <p class="ue-note">If its uniforms have changed since 2003, draw new ones from a stripe template.</p>
        <button class="ue-btn" style="width:100%" id="ue-totmpl">Draw from a template</button></div></details>
        <div class="ue-sec ue-plain"><h3>Goalies</h3><div class="ue-sec-in">${this.goalieKits()}</div></div>`;
      B.querySelector('#ue-totmpl').onclick = () => this.seg('mode', 'template');
      this.goalieBind();
      return;
    }
    const t = this.t(), tab = this.tab || (this.tab = 'jersey');
    const open = this._open || (this._open = { style: true, colours: true, pics: true, place: true });
    const sec = (key, title, inner) => key ? `<details class="ue-sec" data-s="${key}"${open[key] ? ' open' : ''}><summary>${title}</summary><div class="ue-sec-in">${inner}</div></details>`
      : `<div class="ue-sec ue-plain"><h3>${title}</h3><div class="ue-sec-in">${inner}</div></div>`;
    const colours = roles => `<div class="ue-colors">${roles.map(r => this.colorRow(r)).join('')}</div>`;
    let body = '';
    if (tab === 'jersey') body = sec('style', 'Stripe style', `<div class="ue-styles">${Object.keys(this.meta.styles).map(s => `<button class="ue-style${s === t.style ? ' on' : ''}" data-s="${s}">${this.styleIcon(s)}<span>${s}</span></button>`).join('')}</div>`)
      + sec('colours', 'Colours', colours(JERSEY_ROLES)) + sec('pics', 'Crest &amp; patches', this.pictures()) + sec('place', 'Placement', this.sliders(PLACE));
    if (tab === 'socks') body = sec(null, 'Colour', colours(SOCK_ROLES)) + sec(null, 'Stripes', this.sockList()) + sec(null, 'Placement', this.sliders(SOCK_PLACE));
    if (tab === 'gloves') body = sec(null, 'Colours', `<p class="ue-note">The cuff, the fingers, and the rest of the glove (the hand).</p>${colours(GLOVE_ROLES)}`);
    if (tab === 'helmet') body = sec(null, 'Colour', `<p class="ue-note">The shell, painted over the game's plain helmet (straps and padding stay). Automatic keeps this slot's own helmet.</p>${colours(HELMET_ROLES)}`);
    if (tab === 'numbers') body = sec(null, 'Number', `<p class="ue-note">The team's own digit style, recoloured. Empty colours follow the jersey.</p>${colours(NUMROLES)}`)
      + sec(null, 'Name', `<p class="ue-note">The letters of the name above the number; the game sets their size.</p>${colours(NAMEROLES)}`)
      + sec(null, 'Preview', `<div class="ue-numbers"><img alt=""></div>`);
    if (tab === 'goalie') body = sec(null, 'Goalie gear', this.goalieKits());
    B.innerHTML = `<div class="ue-insp-top">
        ${this.palette.length ? `<div class="ue-palette"><small>Team colours</small>${this.palette.map(c => `<button class="ue-chip" data-c="${c}" style="background:${c}" title="${c}: apply to the selected colour"></button>`).join('')}</div>` : ''}
        <div class="ue-tabs" role="tablist">${TABS.map(([k, n]) => `<button role="tab" data-tab="${k}" class="${k === tab ? 'on' : ''}" aria-selected="${k === tab}">${n}</button>`).join('')}</div></div>
      <div class="ue-tabbody">${body}</div>`;
    B.querySelectorAll('[data-tab]').forEach(b => b.onclick = () => this.setTab(b.dataset.tab));
    B.querySelectorAll('details').forEach(d => d.ontoggle = () => { open[d.dataset.s] = d.open; });
    B.querySelectorAll('.ue-style').forEach(b => b.onclick = () => { t.style = b.dataset.s; B.querySelectorAll('.ue-style').forEach(x => x.classList.toggle('on', x === b));
      B.querySelectorAll('[data-only=block]').forEach(x => { x.hidden = !this.hasBlock(); }); this.overlay(); this.changed(); });
    B.querySelectorAll('.ue-chip').forEach(c => c.onclick = () => this.setColor(this.active, c.dataset.c));
    this.inspectorColorsRebind();
    this.sockBind();
    B.querySelectorAll('input[type=range][data-k], input[type=number][data-k]').forEach(i => i.oninput = () => { const v = parseFloat(i.value); if (!isNaN(v)) this.set(i.dataset.k, v); });
    B.querySelectorAll('[data-reset]').forEach(b => b.onclick = () => { const k = b.dataset.reset; this.set(k, JSON.parse(this.saved)[this.side][k]); this.overlay(); });
    const cr = B.querySelector('[data-crest]');
    if (cr) cr.onchange = e => { t.crest_on = e.target.checked; this.changed(); };
    B.querySelectorAll('[data-shoulder]').forEach(x => x.onchange = e => { t.shoulder_on = e.target.checked;
      B.querySelectorAll('[data-shoulder]').forEach(y => { y.checked = t.shoulder_on; }); this.changed(); });
    this.picturesBind();
    if (tab === 'numbers') this.numbers();
    this.goalieBind();
  }

  // both goalies' mask, pads, blocker, glove and stick: the team's 2003 set or one of the game's plain ones
  goalieKits() {
    const cur = this.st.goalie || 'original';
    return `<p class="ue-note">Both goalies' mask, pads, blocker, glove and stick: the team's own 2003 set, or one of the game's plain ones.</p>
      <div class="ue-kits">${this.meta.goalie_kits.map(([k, n]) => `<button class="ue-kit${k === cur ? ' on' : ''}" data-kit="${k}">
        <img alt="" loading="lazy" src="/api/uniform/goalie.png?kit=${k}&abbr=${this.team}"><span>${h(n)}</span></button>`).join('')}</div>`;
  }

  goalieBind() {
    const B = this.root.querySelector('.ue-insp-body');
    B.querySelectorAll('.ue-kit').forEach(b => b.onclick = () => {
      this.st.goalie = b.dataset.kit;
      B.querySelectorAll('.ue-kit').forEach(x => x.classList.toggle('on', x === b));
      this.footer();
    });
  }

  setTab(k) {
    this.tab = k;
    if (k === 'socks' && !String(this.active).startsWith('sock')) this.active = 'socks';
    if (k === 'gloves' && !String(this.active).startsWith('glove')) this.active = 'gloves';
    if (k === 'jersey' && !JERSEY_ROLES.some(r => r[0] === this.active)) this.active = 'body';
    if (k === 'numbers' && !NUMROLES.concat(NAMEROLES).some(r => r[0] === this.active)) this.active = 'num_fill';
    if (k === 'helmet') this.active = 'helmet';
    this.inspector();
    if (this.viewer) this.viewer.focus(k === 'socks' ? 'psocks' : k === 'gloves' ? 'pgloveL' : k === 'helmet' ? 'helmet' : null);
  }

  // the crest's picture and the shoulder patches' (the team's logo or one of its own pictures), and
  // the team's pictures themselves (kept in the mod, shared by both uniforms)
  pictures() {
    const t = this.t();
    const opts = cur => `<option value="">Team logo</option>${this.art.map(p => `<option value="${h(p.name)}"${p.name === cur ? ' selected' : ''}>${h(p.name.replace(/\.(png|svg)$/i, ''))}</option>`).join('')}`;
    const thumb = n => n ? `/api/uniform/art.png?mod=${encodeURIComponent(this.mod)}&abbr=${this.team}&name=${encodeURIComponent(n)}` : `/api/logos/img?mod=${encodeURIComponent(this.mod)}&slot=${this.info().slot}&look=face`;
    return `<div class="ue-pic"><img alt="" src="${thumb(t.crest_img)}"><label>Crest</label><select data-pic="crest_img">${opts(t.crest_img)}</select></div>
      <div class="ue-pic"><img alt="" src="${thumb(t.shoulder_img)}"${t.shoulder_on ? '' : ' style="opacity:.35"'}><label>Shoulders <input type="checkbox" data-shoulder${t.shoulder_on ? ' checked' : ''} title="show shoulder patches"></label><select data-pic="shoulder_img">${opts(t.shoulder_img)}</select></div>
      <p class="ue-note">The team's own pictures, for both uniforms (.png with transparency, or .svg; a plain background is dropped):</p>
      <div class="ue-art">${this.art.map(p => `<span class="ue-artitem" title="${h(p.name)}"><img alt="" src="${thumb(p.name)}"><button class="ue-iconbtn" data-artdel="${h(p.name)}" title="remove this picture">×</button></span>`).join('')}
        <label class="ue-btn ue-artadd">+ Add picture<input type="file" accept=".png,.svg,image/png,image/svg+xml" hidden></label></div>`;
  }

  picturesBind() {
    const B = this.root.querySelector('.ue-insp-body'), t = this.t();
    if (!B.querySelector('.ue-pic')) return;
    const redraw = () => { const s = B.querySelector('[data-s="pics"] .ue-sec-in'); if (s) { s.innerHTML = this.pictures(); this.picturesBind(); } };
    B.querySelectorAll('[data-pic]').forEach(sel => sel.onchange = () => { t[sel.dataset.pic] = sel.value; redraw(); this.changed(); });
    B.querySelectorAll('[data-artdel]').forEach(b => b.onclick = async () => {
      const n = b.dataset.artdel;
      if (!confirm(`Remove the picture ${n} from ${this.team}? Uniforms using it go back to the team logo.`)) return;
      const r = await this.api('/api/uniform/art/remove', { mod: this.mod, abbr: this.team, name: n });
      this.art = r.art;
      for (const sd of ['home', 'away']) for (const k of ['crest_img', 'shoulder_img']) if (this.st[sd][k] === n) this.st[sd][k] = '';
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
      : name === 'Shoulder patches' ? `<span style="flex:1"></span><label class="ue-toggle"><input type="checkbox" data-shoulder${t.shoulder_on ? ' checked' : ''}> show</label>` : '';
    return groups.map(([name, note, items]) => `<div class="ue-group"><h4>${name} <small>${note}</small>${toggle(name)}</h4>
      ${items.map(([k, label, a, b, step, only]) => `<div class="ue-slider"${only ? ` data-only="${only}"${this.hasBlock() ? '' : ' hidden'}` : ''}><label for="r_${k}">${label}</label>
        <input id="r_${k}" type="range" data-k="${k}" min="${a}" max="${b}" step="${step}" value="${t[k]}">
        <input type="number" data-k="${k}" min="${a}" max="${b}" step="${step}" value="${t[k]}">
        <button class="ue-iconbtn rs" data-reset="${k}" title="back to the saved value">↺</button></div>`).join('')}</div>`).join('');
  }

  // ------------------------------------------------------------------ sock stripes
  // [[width px, colour role or '#hex'], ...] from the stripes' top edge (sock_y) down toward the ankle;
  // none set (null) = the jersey's hem stripes, as jerseys.sock_stripes does
  sockStripes() {
    const t = this.t();
    if (t.sock_stripes) return t.sock_stripes;
    const st = this.meta.styles[t.style] || { hem: [], sleeve: [] };
    let s = st.hem.filter(([w]) => w !== 'rest');
    if (!s.length) s = st.sleeve;
    return s.filter(([w]) => w !== 'rest').map(([w, r]) => [Math.round(w * t.sock_scale), r]);
  }

  ownStripes() {                                       // the template's own list, made on the first edit
    const t = this.t();
    if (!t.sock_stripes) t.sock_stripes = this.sockStripes().map(x => x.slice());
    return t.sock_stripes;
  }

  stripeColour(c) { const t = this.t(); return c.startsWith('#') ? c : (c === 'body' ? t.body : t[c] || (c === 'socks' ? t.body : t.body)); }

  sockList() {
    const t = this.t(), list = this.sockStripes(), follow = !t.sock_stripes;
    const rows = list.map(([w, c], i) => {
      const k = 'sock:' + i, own = c.startsWith('#');
      return `<div class="ue-stripe${this.active === k ? ' active' : ''}" data-i="${i}">
        <span class="sw" style="background:${this.stripeColour(c)}"><input type="color" value="${this.stripeColour(c)}" title="pick a colour"></span>
        <select title="the stripe's colour">${STRIPE_ROLES.map(([r, n]) => `<option value="${r}"${r === c ? ' selected' : ''}>${n}</option>`).join('')}<option value="own"${own ? ' selected' : ''}>${own ? c : 'Own colour'}</option></select>
        <input type="number" min="1" max="40" step="1" value="${w}" title="width (sheet px)">
        <span class="ue-stripe-btns"><button class="ue-iconbtn" data-mv="-1" title="move up"${i ? '' : ' disabled'}>↑</button><button class="ue-iconbtn" data-mv="1" title="move down"${i < list.length - 1 ? '' : ' disabled'}>↓</button><button class="ue-iconbtn" data-del title="remove">×</button></span></div>`;
    }).join('');
    const total = list.reduce((a, [w]) => a + w, 0);
    return `<p class="ue-note">${follow ? "Following the jersey's hem stripes. Change one to give the socks their own." : 'From the top of the band down toward the skate.'}</p>
      <div class="ue-stripes">${rows || '<p class="ue-note">No stripes: a plain sock.</p>'}</div>
      <div class="ue-stripe-foot"><button class="ue-btn" data-add${list.length >= 8 ? ' disabled' : ''}>+ Add stripe</button>
        ${follow ? '' : `<button class="ue-btn ghost" data-follow title="use the jersey's hem stripes again">Match the jersey</button>`}
        <small>${total} px${t.sock_y + total > 128 ? ' · runs past the ankle' : ''}</small></div>`;
  }

  sockBind() {
    const B = this.root.querySelector('.ue-insp-body'), t = this.t();
    const redraw = () => { const box = B.querySelector('.ue-stripes'); if (box) { box.parentElement.innerHTML = this.sockList(); this.sockBind(); } this.changed(); };
    B.querySelectorAll('.ue-stripe').forEach(row => {
      const i = +row.dataset.i;
      row.onclick = () => { this.active = 'sock:' + i; B.querySelectorAll('.ue-stripe, .ue-color').forEach(x => x.classList.toggle('active', x === row)); };
      row.querySelector('input[type=color]').oninput = e => { this.ownStripes()[i][1] = e.target.value.toUpperCase(); redraw(); };
      row.querySelector('select').onchange = e => { const s = this.ownStripes(); s[i][1] = e.target.value === 'own' ? this.stripeColour(s[i][1]).toUpperCase() : e.target.value; redraw(); };
      row.querySelector('input[type=number]').oninput = e => { const v = parseInt(e.target.value, 10); if (v > 0) { this.ownStripes()[i][0] = Math.min(v, 40); this.changed(); } };
      row.querySelector('input[type=number]').onchange = () => redraw();
      row.querySelectorAll('[data-mv]').forEach(b => b.onclick = ev => { ev.stopPropagation(); const s = this.ownStripes(), j = i + +b.dataset.mv; [s[i], s[j]] = [s[j], s[i]]; this.active = 'sock:' + j; redraw(); });
      row.querySelector('[data-del]').onclick = ev => { ev.stopPropagation(); this.ownStripes().splice(i, 1); this.active = 'socks'; redraw(); };
    });
    const add = B.querySelector('[data-add]');
    if (add) add.onclick = () => { const s = this.ownStripes(); s.push([6, s.length >= 2 ? s[s.length - 2][1] : 'c2']); this.active = 'sock:' + (s.length - 1); redraw(); };
    const fol = B.querySelector('[data-follow]');
    if (fol) fol.onclick = () => { t.sock_stripes = null; this.active = 'socks'; redraw(); };
  }

  colorRow([k, label, optional, autoIs]) {
    const t = this.t(), v = t[k] || '', auto = optional && !v;
    return `<div class="ue-color${auto ? ' auto' : ''}${this.active === k ? ' active' : ''}" data-k="${k}">
      <span class="sw" style="background:${v || 'transparent'}"><input type="color" value="${v || '#808080'}" title="pick a colour"></span>
      <label>${label}${auto ? ` <small style="color:var(--ue-faint)">auto${autoIs ? ' · ' + autoIs : ''}</small>` : ''}</label>
      <input class="hex" value="${h(v)}" placeholder="auto" spellcheck="false">
      ${optional ? `<button class="ue-iconbtn${auto ? ' on' : ''}" data-auto title="${auto ? 'set a colour' : 'automatic' + (autoIs ? ' (the ' + autoIs + "'s colour)" : '')}">A</button>` : '<span></span>'}</div>`;
  }

  setColor(k, v) {
    if (String(k).startsWith('sock:')) {                // a sock stripe
      const s = this.ownStripes(), i = +k.slice(5);
      if (s[i]) s[i][1] = v;
      const box = this.root.querySelector('.ue-stripes');
      if (box) { box.parentElement.innerHTML = this.sockList(); this.sockBind(); }
      this.changed();
      return;
    }
    this.t()[k] = v;
    const row = this.root.querySelector(`.ue-color[data-k="${k}"]`);
    if (row) row.outerHTML = this.colorRow(ROLES.find(r => r[0] === k));
    this.inspectorColorsRebind();
    this.root.querySelectorAll('.ue-style').forEach(b => { b.innerHTML = this.styleIcon(b.dataset.s) + `<span>${b.dataset.s}</span>`; });
    const box = this.root.querySelector('.ue-stripes');        // stripes that follow a colour show its new value
    if (box) { box.parentElement.innerHTML = this.sockList(); this.sockBind(); }
    this.changed();
  }

  inspectorColorsRebind() {
    // (re-)attach the handlers of the colour rows
    const B = this.root.querySelector('.ue-insp-body'), t = this.t();
    B.querySelectorAll('.ue-color').forEach(row => {
      const k = row.dataset.k;
      row.onclick = () => { this.active = k; B.querySelectorAll('.ue-color, .ue-stripe').forEach(x => x.classList.toggle('active', x === row)); };
      row.querySelector('input[type=color]').oninput = e => this.setColor(k, e.target.value.toUpperCase());
      row.querySelector('.hex').onchange = e => { const v = e.target.value.trim(); if (/^#?[0-9a-f]{6}$/i.test(v)) this.setColor(k, ('#' + v.replace('#', '')).toUpperCase()); else e.target.value = t[k] || ''; };
      const a = row.querySelector('[data-auto]');
      if (a) a.onclick = ev => { ev.stopPropagation(); if (t[k]) this.setColor(k, ''); else this.setColor(k, row.querySelector('input[type=color]').value.toUpperCase()); };
    });
  }

  styleIcon(s) {
    // a little jersey in this template's colours: the style's hem stripes (from the bottom up) and
    // sleeve bands (from the cuff up the arm), as the sheet stacks them
    const t = this.t(), st = this.meta.styles[s], col = r => (r === 'body' ? t.body : t[r]) || t.body;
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
  copySide() {
    const other = this.side === 'home' ? 'away' : 'home', t = this.t();
    for (const k of ['style', 'hem_y', 'hem_scale', 'sleeve_x', 'sleeve_scale', 'sleeve_top', 'sock_y', 'sock_scale', 'crest_x', 'crest_y', 'crest_w', 'crest_on'].concat(PICTURE_KEYS)) this.st[other][k] = t[k];
    this.footer(`Placement and style copied to ${other}.`, true);
    setTimeout(() => this.footer(), 2500);
  }

  async save() {
    const b = this.root.querySelector('.ue-save');
    b.disabled = true; this.footer('Building the uniforms into the mod…');
    try {
      const r = await this.api('/api/uniform/save', { mod: this.mod, abbr: this.team, state: this.st });
      this.st = r.state; this.saved = JSON.stringify(this.st);
      this.info().mode = this.st.mode; this.railList();
      this.footer(`Saved · ${r.textures} textures written. Restart the game to see them.`, true);
    } catch (e) { this.footer('Could not save: ' + h(e.message)); }
    b.disabled = false;
  }

  async reset() {
    if (!confirm(`Back to the starting draft for ${this.team}? This replaces both its uniforms.`)) return;
    const r = await this.api('/api/uniform/save', { mod: this.mod, abbr: this.team, reset: true });
    this.st = r.state; this.saved = JSON.stringify(this.st);
    this.info().mode = this.st.mode; this.railList(); this.render();
  }
}
