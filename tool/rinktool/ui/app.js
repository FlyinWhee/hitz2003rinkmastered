// Rinkmastered tool: the page side. Talks to Python through window.pywebview.api (app.py's Api).
'use strict';
const $ = (s) => document.querySelector(s);
const $$ = (s) => [...document.querySelectorAll(s)];
let api = null;
let S = {};                 // the last state()
let page = 'play';

const call = async (name, ...args) => {
  const r = await api[name](...args);
  if (r && r.error) throw new Error(r.error);
  return r;
};

function toast(text, bad) {
  const t = $('#toast');
  t.textContent = text;
  t.className = 'toast' + (bad ? ' bad' : '');
  t.hidden = false;
  clearTimeout(toast.t);
  toast.t = setTimeout(() => { t.hidden = true; }, bad ? 6000 : 3000);
}

function ask(title, text, yes = 'OK', no = 'Cancel') {
  return new Promise((res) => {
    $('#modal-title').textContent = title;
    $('#modal-text').textContent = text;
    $('#modal-yes').textContent = yes;
    $('#modal-no').textContent = no;
    $('#modal-no').hidden = !no;
    $('#modal').hidden = false;
    $('#modal-yes').focus();
    const done = (v) => { $('#modal').hidden = true; $('#modal-yes').onclick = $('#modal-no').onclick = null; res(v); };
    $('#modal-yes').onclick = () => done(true);
    $('#modal-no').onclick = () => done(false);
  });
}

function show(p) {
  if (!S.install && p !== 'setup') p = 'setup';
  page = p;
  document.body.classList.toggle('setup', p === 'setup');
  document.body.dataset.page = p;          // the backdrop: clear behind Play, blurred behind the rest
  $$('.page').forEach((el) => el.classList.toggle('on', el.id === 'page-' + p));
  $$('.nav__item').forEach((b) => b.classList.toggle('on', b.dataset.page === p));
  ({ play: refreshPlay, mods: refreshMods, studio: refreshStudio, steam: refreshSteam, settings: refreshSettings, setup: initSetup }[p] || (() => {}))();
}

async function refresh() {
  S = await call('state');
  $('#ver').textContent = 'Rinkmastered ' + S.version;
}

// ---------------------------------------------------------------- setup
let discOk = false, dirOk = false, dirPath = '';
async function initSetup() {
  if (!$('#dir').value) $('#dir').value = S.default_dir;
  checkDir();
  if (S.builds) $('#setup-time').textContent = 'The game is built on this computer from your disc: about 15 to 20 minutes the first time, with a download of about 100 MB of build tools. They are removed when the game is ready.';
  if (!S.can_setup) note('#disc-note', 'This copy of Rinkmastered has no game program in it: build the release player first.', 'bad');
}
function note(sel, text, cls) { const n = $(sel); n.textContent = text || ''; n.className = 'note' + (cls ? ' ' + cls : ''); }
function gate() {
  $('#step-dir').classList.toggle('done', dirOk);
  $('#step-disc').classList.toggle('done', discOk);
  $('#setup-go').disabled = !(dirOk && discOk && S.can_setup);
}
async function checkDir() {
  try {
    const r = await call('check_dir', $('#dir').value);
    dirOk = r.ok; dirPath = r.path;
    note('#dir-note', r.ok ? (r.note || 'Good: ' + r.path) : r.note, r.ok ? 'ok' : 'bad');
  } catch (e) { dirOk = false; note('#dir-note', e.message, 'bad'); }
  gate();
}
async function checkDisc() {
  const p = $('#disc').value.trim();
  discOk = false; gate();
  if (!p) { note('#disc-note', ''); return; }
  note('#disc-note', 'Checking your disc…');
  try {
    const r = await call('check_disc', p);
    discOk = true;
    note('#disc-note', `Supported copy found (${r.kind}, ${r.files} files, ${r.gb} GB).`, 'ok');
  } catch (e) { note('#disc-note', e.message, 'bad'); }
  gate();
}
async function runJob(barSel, stageSel, boxSel) {
  $(boxSel).hidden = false;
  for (;;) {
    const j = await call('job');
    $(stageSel).textContent = j.stage || 'Working…';
    const bar = $(barSel);
    if (j.total) { bar.parentElement.classList.remove('busy'); bar.style.width = (100 * j.done / j.total).toFixed(1) + '%'; }
    else bar.parentElement.classList.add('busy');
    if (j.finished) { bar.parentElement.classList.remove('busy'); return j; }
    await new Promise((r) => setTimeout(r, 250));
  }
}
async function startSetup(disc) {
  $('#setup-go').disabled = true;
  try {
    await call('start_setup', dirPath, disc);
    const j = await runJob('#setup-bar', '#setup-stage', '#setup-progress');
    if (j.error) { toast(j.error, true); $('#setup-progress').hidden = true; gate(); return; }
    $('#setup-bar').style.width = '100%';
    await refresh();
    show('play');
    const copied = j.result && j.result.tool_copied;
    if (copied) {
      const win = S.platform === 'windows';
      if (await ask('Rinkmastered now lives in your game folder',
        `From now on, start it from there (${copied}), or from Steam once you add it. The ${win ? 'file' : 'AppImage'} you downloaded is no longer needed: delete it once you close this window.`,
        'Open the game folder', 'OK')) {
        try { await call('open_folder', 'install'); } catch (e) { toast(e.message, true); }
      }
    } else toast('All set. Have fun!');
  } catch (e) { toast(e.message, true); gate(); }
}

// ---------------------------------------------------------------- play
// the full lockup (the game's logo + the RINKMASTERED tab), made once from the imported game files; the tab alone until then
async function loadBrand(tries = 0) {
  if ($('#lockup').classList.contains('lockup--full')) return;
  try {
    const b = await call('brand');
    if (b.lockup) {
      const img = $('#lockup');
      img.src = b.lockup;
      img.classList.replace('lockup--tab', 'lockup--full');
      img.style.animation = 'none'; void img.offsetWidth; img.style.animation = '';   // settle in again
    } else if (b.making && tries < 20) setTimeout(() => loadBrand(tries + 1), 1500);
  } catch (e) { /* the tab stays */ }
}

async function refreshPlay() {
  loadBrand();
  try {
    const m = await call('mods');
    const act = m.mods.find((x) => x.id === m.active);
    $('#play-mod').textContent = act ? 'Mod: ' + act.title : 'Original game, no mod';
    $('#card-mods').textContent = m.mods.length ? `${m.mods.length} installed${act ? ', ' + act.title + ' active' : ''}.` : 'Rosters, uniforms, logos, title screens.';
  } catch (e) { /* not fatal */ }
  $('#card-steam').textContent = S.install && S.install.steam && S.install.steam.accounts ? 'In your Steam library.' : 'Play from Steam and Game Mode.';
  $('#play-state').textContent = S.playing ? 'The game is running.' : '';
}

// ---------------------------------------------------------------- mods
async function refreshMods() {
  const list = $('#mod-list');
  let m;
  try { m = await call('mods'); } catch (e) { list.innerHTML = ''; toast(e.message, true); return; }
  list.innerHTML = '';
  const row = (id, title, sub, desc, on) => {
    const el = document.createElement('div');
    el.className = 'mod' + (on ? ' on' : '');
    el.innerHTML = `<div><h3></h3><p class="sub"></p><p class="desc"></p></div><div class="row"></div>`;
    el.querySelector('h3').textContent = title;
    if (on) el.querySelector('h3').insertAdjacentHTML('beforeend', ' <small class="badge">Active</small>');
    el.querySelector('.sub').textContent = sub;
    el.querySelector('.desc').textContent = desc || '';
    const btns = el.querySelector('.row');
    if (!on) {
      const b = document.createElement('button');
      b.className = 'btn'; b.textContent = 'Use this';
      b.onclick = async () => { try { await call('mod_activate', id); refreshMods(); } catch (e) { toast(e.message, true); } };
      btns.append(b);
    }
    if (id) {
      const r = document.createElement('button');
      r.className = 'btn btn--ghost'; r.textContent = 'Remove';
      r.onclick = async () => {
        if (!await ask('Remove ' + title + '?', 'It is moved to NHLHitz2003/mods-removed, not deleted. Its saves stay.', 'Remove')) return;
        try { await call('mod_remove', id); refreshMods(); } catch (e) { toast(e.message, true); }
      };
      btns.append(r);
    }
    list.append(el);
  };
  row('', 'Original game', 'No mod', 'The rosters, teams and look of the original disc.', !m.active);
  m.mods.forEach((x) => row(x.id, x.title, [x.author && 'by ' + x.author, x.version && 'v' + x.version, x.mb + ' MB'].filter(Boolean).join(' · '), x.description, m.active === x.id));
  if (!m.mods.length) list.insertAdjacentHTML('beforeend', '<div class="empty">No mods yet. Add a .hitzmod, or make one in the Studio.</div>');
}

// ---------------------------------------------------------------- studio
let studioBusy = false;
async function refreshStudio() {
  if (studioBusy) return;
  try {
    const s = await call('studio_state');
    $('#studio-get-row').hidden = $('#studio-soon').hidden = true;
    $('#studio-open-row').hidden = $('#studio-tip').hidden = !s.installed;
    $('#studio-remove').hidden = !s.removable;
    $('#studio-get').textContent = s.update ? 'Update the Studio' : 'Download the Studio';
    const disk = s.disk_mb >= 1000 ? (s.disk_mb / 1000).toFixed(1) + ' GB' : s.disk_mb + ' MB';
    if (s.installed) { note('#studio-note', ''); return; }
    note('#studio-note', 'Looking for the Studio…');
    const a = (await call('studio_available')).available;       // false: its release is not public yet
    if (studioBusy) return;
    $('#studio-soon').hidden = a !== false;
    $('#studio-get-row').hidden = a === false;
    note('#studio-note', a === false ? 'It will be a free download on this page. The mods you add work without it.'
      : a === null ? 'Could not reach the download. Check your internet connection.' : `An optional download: ${s.mb} MB, ${disk} on your drive. You only need it to make or edit mods, not to play with them.`);
  } catch (e) { note('#studio-note', e.message, 'bad'); }
}
async function studioGet() {
  studioBusy = true;
  $('#studio-get-row').hidden = true;
  try {
    await call('studio_download');
    const j = await runJob('#studio-bar', '#studio-stage', '#studio-progress');
    if (j.error) toast(j.error, j.error !== 'Cancelled.'); else toast('The Studio is ready.');
  } catch (e) { toast(e.message, true); }
  studioBusy = false;
  $('#studio-progress').hidden = true;
  refreshStudio();
}
async function studioOpen(inBrowser) {
  const b = [$('#studio-go'), $('#studio-browser')];
  b.forEach((x) => (x.disabled = true));
  note('#studio-note', 'Starting the Studio…');
  try { await call('studio_open', inBrowser); } catch (e) { toast(e.message, true); }
  note('#studio-note', '');
  b.forEach((x) => (x.disabled = false));
}

// ---------------------------------------------------------------- steam
async function refreshSteam() {
  try {
    const s = await call('steam_state');
    const added = s.added && s.added.accounts && s.added.accounts.length;
    $('#steam-add').textContent = added ? 'Add again (update the shortcut)' : 'Add to Steam';
    $('#steam-remove').hidden = !added;
    if (!s.accounts) note('#steam-note', 'No Steam account found on this computer: sign in to Steam once first.', 'bad');
    else note('#steam-note', added ? `In your library since ${s.added.added}.` : (s.running ? 'Steam is running: it will be closed for a moment.' : ''), added ? 'ok' : '');
    $('#steam-add').disabled = !s.accounts;
  } catch (e) { note('#steam-note', e.message, 'bad'); }
}
async function steamAdd() {
  try {
    let r = await call('steam_add', false);
    if (r.steam_running) {
      if (!await ask('Close Steam?', 'Steam has to close while the shortcut is written. It starts again right after.', 'Close Steam and add')) return;
      toast('Closing Steam…');
      r = await call('steam_add', true);
    }
    toast('Added to Steam' + (r.accounts.length > 1 ? ` (${r.accounts.length} accounts)` : '') + '.');
    await refresh(); refreshSteam();
  } catch (e) { toast(e.message, true); }
}

// ---------------------------------------------------------------- settings
async function refreshSettings() {
  const kv = $('#inst-kv');
  const i = S.install || {};
  const rec = i.record || {};
  kv.innerHTML = '';
  [['Folder', i.path], ['Version', rec.version], ['Last set up', rec.updated], ['Your disc', rec.disc ? rec.disc.kind : '']]
    .forEach(([k, v]) => { if (v) kv.insertAdjacentHTML('beforeend', `<dt>${k}</dt><dd></dd>`), kv.lastElementChild.textContent = v; });
  try {
    const u = await call('update_settings');
    $('#upd-state').textContent = !u.keyed ? 'Updates are off in this build (no release key).'
      : `Version ${u.version}. Rinkmastered checks for updates when it starts. Last checked: ${u.last_check || 'never'}.${u.test_feed ? ' (Test update address: ' + u.feed + ')' : ''}`;
  } catch (e) { $('#upd-state').textContent = e.message; }
}

// ---------------------------------------------------------------- the Play page's notice: an update, or the game to build again
function notice(title, text, go, fn) {
  $('#notice-title').textContent = title;
  $('#notice-text').textContent = text;
  $('#notice-go').textContent = go;
  $('#notice-buttons').hidden = false;
  $('#notice-progress').hidden = true;
  $('#notice').hidden = false;
  $('#notice-later').onclick = () => { $('#notice').hidden = true; };
  $('#notice-go').onclick = async () => {
    $('#notice-buttons').hidden = true;
    try {
      const j = await fn();
      if (j && j.error) { toast(j.error, j.error !== 'Cancelled.'); $('#notice-buttons').hidden = false; $('#notice-progress').hidden = true; return; }
    } catch (e) { toast(e.message, true); $('#notice-buttons').hidden = false; $('#notice-progress').hidden = true; }
  };
}
function offerUpdate(r) {
  notice(`Rinkmastered ${r.version} is available`,
    `${r.notes ? r.notes + ' ' : ''}A ${(r.size / 1e6).toFixed(0)} MB download; Rinkmastered restarts when it is in. Saves, settings and mods are kept.`,
    'Update now', async () => {
      await call('update_apply');
      const j = await runJob('#notice-bar', '#notice-stage', '#notice-progress');
      if (!j.error && j.result && j.result.state === 'downloaded') toast('Downloaded (running from source: not swapped).');
      return j;
    });
}
function offerRebuild() {
  notice('The game needs building again',
    'This version of Rinkmastered changes the game itself. Building it takes about 15 minutes, with a download of about 100 MB of build tools (removed afterwards). Saves, settings and mods are kept; until then the game you have plays as before.',
    'Build now', async () => {
      await call('start_setup', S.install.path, '');
      const j = await runJob('#notice-bar', '#notice-stage', '#notice-progress');
      if (!j.error) { $('#notice').hidden = true; toast('The game is up to date.'); await refresh(); }
      return j;
    });
}
function offerToolCopy(t) {
  notice(t.version ? `The app in your game folder is version ${t.version}` : 'The app is missing from your game folder',
    `This Rinkmastered is version ${t.new}. Put it in the game folder${t.version ? ' in place of the old one' : ''}? It keeps the name ${t.name}, so Steam and your shortcuts start the new one.`,
    'Replace it', async () => {
      await call('replace_tool_copy');
      $('#notice').hidden = true;
      toast('The app in the game folder is up to date.');
      await refresh();
    });
}
async function notices() {
  if (!S.install) return;
  if (S.rebuild) { offerRebuild(); return; }
  if (S.tool_copy) { offerToolCopy(S.tool_copy); return; }
  try { const r = await call('update_auto'); if (r.state === 'available') offerUpdate(r); } catch (e) { /* quiet: offline or no release yet */ }
}

// ---------------------------------------------------------------- wiring
function wire() {
  $$('.nav__item').forEach((b) => (b.onclick = () => show(b.dataset.page)));
  $$('[data-goto]').forEach((b) => (b.onclick = () => show(b.dataset.goto)));
  $$('[data-open]').forEach((b) => (b.onclick = async () => { try { await call('open_folder', b.dataset.open); } catch (e) { toast(e.message, true); } }));
  $('#dir').onchange = checkDir;
  $('#dir-pick').onclick = async () => { const r = await call('pick_folder'); if (r.path) { $('#dir').value = r.path; checkDir(); } };
  $('#disc').onchange = checkDisc;
  $('#disc-file').onclick = async () => { const r = await call('pick_disc_file'); if (r.path) { $('#disc').value = r.path; checkDisc(); } };
  $('#disc-folder').onclick = async () => { const r = await call('pick_folder'); if (r.path) { $('#disc').value = r.path; checkDisc(); } };
  $('#setup-go').onclick = () => startSetup($('#disc').value.trim());
  $('#setup-cancel').onclick = () => call('cancel_job');
  $('#play-go').onclick = async () => {
    try { await call('play'); $('#play-state').textContent = 'Starting the game…'; setTimeout(async () => { await refresh(); refreshPlay(); }, 4000); }
    catch (e) { toast(e.message, true); }
  };
  $('#mod-add').onclick = async () => {
    const r = await call('pick_mod_package');
    if (!r.paths.length) return;
    try { const a = await call('mod_add', r.paths); toast('Added: ' + a.added.join(', ')); refreshMods(); } catch (e) { toast(e.message, true); }
  };
  $('#mod-folder').onclick = () => call('open_folder', 'mods').catch((e) => toast(e.message, true));
  $('#mod-refresh').onclick = refreshMods;
  $('#studio-go').onclick = () => studioOpen(false);
  $('#studio-browser').onclick = () => studioOpen(true);
  $('#studio-get').onclick = studioGet;
  $('#studio-cancel').onclick = () => call('cancel_job');
  $('#studio-remove').onclick = async () => {
    if (!await ask('Remove the Studio?', 'Frees the space it takes. Your mods stay, and you can download it again.', 'Remove')) return;
    try { await call('studio_remove'); } catch (e) { toast(e.message, true); }
    refreshStudio();
  };
  $('#steam-add').onclick = steamAdd;
  $('#steam-remove').onclick = async () => {
    try {
      let r = await call('steam_remove', false);
      if (r.steam_running) { if (!await ask('Close Steam?', 'Steam has to close while the shortcut is removed.', 'Close Steam')) return; await call('steam_remove', true); }
      toast('Removed from Steam.'); await refresh(); refreshSteam();
    } catch (e) { toast(e.message, true); }
  };
  $('#repair').onclick = async () => {
    if (!await ask('Repair the game?', (S.builds ? 'Builds the game again (about 15 minutes, with the 100 MB download)' : 'Copies the game program in again') + ' and checks the imported game files. Saves, settings and mods are kept. If the game files are damaged you will be asked for your disc.', 'Repair')) return;
    try {
      await call('start_setup', S.install.path, '');
      show('setup'); document.body.classList.add('setup');
      const j = await runJob('#setup-bar', '#setup-stage', '#setup-progress');
      $('#setup-progress').hidden = true;
      if (j.error) { toast(j.error + ' Choose your disc below to import it again.', true); dirPath = S.install.path; $('#dir').value = dirPath; dirOk = true; gate(); return; }
      toast('Repaired.'); await refresh(); show('settings');
    } catch (e) { toast(e.message, true); }
  };
  $('#upd-check').onclick = async () => {
    try {
      const r = await call('update_check');
      if (r.state === 'available') { $('#upd-state').textContent = `Version ${r.version} is available (${(r.size / 1e6).toFixed(0)} MB). ${r.notes || ''}`; $('#upd-apply').hidden = false; offerUpdate(r); }
      else if (r.state === 'current') { toast('You have the latest version.'); refreshSettings(); }
      else toast(r.reason || 'Updates are off.', true);
    } catch (e) { toast(e.message, true); }
  };
  $('#upd-apply').onclick = async () => {
    try {
      await call('update_apply');
      const j = await runJob('#upd-bar', '#upd-stage', '#upd-progress');
      if (j.error) toast(j.error, true);
      else if (j.result && j.result.state === 'downloaded') toast('Downloaded (running from source: not swapped).');
    } catch (e) { toast(e.message, true); }
  };
  $('#uninstall').onclick = async () => {
    const all = $('#un-data').checked;
    if (!await ask('Uninstall?', all ? 'This also deletes your saves, settings and mods. It cannot be undone.' : 'Your saves, settings and mods stay in the NHLHitz2003 folder.', 'Uninstall')) return;
    try { await call('uninstall', all); await refresh(); show('setup'); toast('Uninstalled.'); } catch (e) { toast(e.message, true); }
  };
}

// ---------------------------------------------------------------- gamepad: the d-pad / stick moves, A selects, B goes back
function pads() {
  let last = 0, prev = {};
  const focusables = () => $$('button:not([disabled]):not([hidden]), input, .card').filter((e) => e.offsetParent !== null);
  const move = (d) => {
    const f = focusables();
    const i = f.indexOf(document.activeElement);
    const n = f[(i + d + f.length) % f.length] || f[0];
    if (n) { n.focus(); n.scrollIntoView({ block: 'nearest' }); }
  };
  const tick = (t) => {
    const gp = (navigator.getGamepads ? [...navigator.getGamepads()] : []).find(Boolean);
    if (gp) {
      const b = (k) => gp.buttons[k] && gp.buttons[k].pressed;
      const st = { up: b(12) || gp.axes[1] < -0.6, down: b(13) || gp.axes[1] > 0.6, left: b(14) || gp.axes[0] < -0.6, right: b(15) || gp.axes[0] > 0.6, a: b(0), bb: b(1) };
      const edge = (k) => st[k] && !prev[k];
      const rep = (k) => st[k] && t - last > 180;
      if (edge('down') || edge('right') || ((st.down || st.right) && rep('down'))) { move(1); last = t; }
      if (edge('up') || edge('left') || ((st.up || st.left) && rep('up'))) { move(-1); last = t; }
      if (edge('a') && document.activeElement) document.activeElement.click();
      if (edge('bb')) { if (!$('#modal').hidden) $('#modal-no').click(); else if (S.install) show('play'); }
      prev = st;
    }
    requestAnimationFrame(tick);
  };
  requestAnimationFrame(tick);
}

window.addEventListener('pywebviewready', async () => {
  api = window.pywebview.api;
  wire();
  pads();
  try { await refresh(); } catch (e) { toast(e.message, true); }
  show(S.install ? (S.page || 'play') : 'setup');
  notices();
});
