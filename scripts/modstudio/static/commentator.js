// Hitz Mod Studio: Commentator -- a player's announcer calls, the game's own take next to the mod's new one.
// The 13 contexts the game calls a player in (commentator.py ORDER); the original take is the player's own
// when the announcer recorded him, else a reference player's (Jagr). New takes come from the user's own
// Fish Audio voice model (text to speech only) and are saved in the mod (speech/players/<id>/).
import { state, api, h, enc, POS } from './core.js';

const st = { cctx: localStorage.getItem('cm.cctx') || 'p180', cf: 'all', mode: localStorage.getItem('cm.mode') || 'players', tinfo: null, tf: 'changed', tid: null, info: null, q: '', f: 'roster', team: localStorage.getItem('cm.team') || '', pid: null, cur: null, busy: false, models: null };
let audio = null;

function play(url, btn) {
  if (audio) { audio.pause(); document.querySelectorAll('.cm-play.on').forEach(b => b.classList.remove('on')); }
  audio = new Audio(url + (url.includes('?') ? '&' : '?') + 't=' + Date.now());
  btn?.classList.add('on');
  audio.onended = audio.onerror = () => btn?.classList.remove('on');
  const a = audio;
  return a.play().then(() => new Promise(r => { a.addEventListener('ended', r, { once: true }); a.addEventListener('error', r, { once: true });
    a.addEventListener('pause', r, { once: true }); })).catch(() => {});
}

// Fish Audio is optional: without a key the page shows only the uploads (the user's own recordings)
const fishOn = () => !!st.info?.fish?.connected;
const upBtn = (has, up) => `<button class="cm-up${fishOn() ? ' ghost' : ''}" title="upload your own recording of this call (WAV, MP3, M4A, OGG...): trimmed and levelled like the game's takes">⇪ ${has && up ? 'Replace' : 'Upload'}</button>`;
const upNote = (has, up) => `<div class="cm-line muted" style="font-size:12px">${has ? (up ? 'Your recording: ' + h(up) : 'A take made earlier') : 'No recording yet'}</div>`;
// one take from a file the user picks: (kind '' a player / 'team', id, call, the player's name) -> the server's answer
function uploadTake(kind, id, ctx, who = '') {
  return new Promise((resolve, reject) => {
    const inp = document.createElement('input');
    inp.type = 'file'; inp.accept = 'audio/*,.wav,.mp3,.m4a,.ogg,.flac,.aac';
    inp.onchange = async () => {
      const f = inp.files[0]; if (!f) return resolve(null);
      try {
        const r = await fetch(`/api/commentator/upload?mod=${enc(state.mod)}&kind=${kind}&id=${id}&ctx=${ctx}&name=${enc(f.name)}&who=${enc(who)}`,
          { method: 'POST', body: f });
        const j = await r.json();
        if (!r.ok) throw new Error(j.error || 'the upload failed');
        resolve(j);
      } catch (e) { reject(e); }
    };
    inp.click();
  });
}

const teamList = () => {     // NHL teams first (as the Teams page), then the rest, each by city and name
  const nhl = new Set(Object.values(state.data.nhl || {})), by = (a, b) => (a.city + ' ' + a.name).localeCompare(b.city + ' ' + b.name);
  const ts = state.data.teams.filter(t => t.abbr && t.roster.length);
  return [...ts.filter(t => nhl.has(t.index)).sort(by), ...ts.filter(t => !nhl.has(t.index)).sort(by)];
};

const teamOf = () => {
  const m = {};
  state.data.teams.forEach(t => { if (t.abbr) t.roster.forEach(id => { if (!m[id]) m[id] = t.abbr; }); });
  return m;
};

export async function commentatorPage(el) {
  const hp = location.hash.match(/^#commentator\/(\d+)/);       // #commentator/<player id> opens him
  if (hp) st.pid = +hp[1];
  st.info = await api('/api/commentator/info' + (state.mod ? '?mod=' + enc(state.mod) : ''));
  const orig = new Set(st.info.original_ids), teams = teamOf();
  const draw = () => {
    const f = st.info.fish, T = st.mode === 'teams', C = st.mode === 'call';
    const modeBar = `<div class="cm-mode">${[['players', 'Players'], ['teams', 'Teams'], ['call', 'One call']].map(([m, n]) =>
      `<button data-m="${m}" class="${st.mode === m ? 'on' : ''}" ${m === 'call' ? 'title="one call (say p180) for every player of a team, to fix it across the roster"' : ''}>${n}</button>`).join('')}</div>`;
    el.innerHTML = `<div class="cm">
      <aside class="cm-rail card">${modeBar}${C ? `
        <select id="ccx" title="the call">${st.info.contexts.map(c => `<option value="${c.ctx}" ${c.ctx === st.cctx ? 'selected' : ''}>${c.ctx} · ${h(c.sounds_like.replace(/^player: /, ''))}</option>`).join('')}</select>
        <select id="cmt" title="one team's players"><option value="">All teams</option>${teamList().map(t =>
          `<option value="${t.index}" ${String(t.index) === st.team ? 'selected' : ''}>${h(t.city)} ${h(t.name)}</option>`).join('')}</select>
        <select id="ccf">${[['all', 'Every player'], ['new', 'Players the announcer never called'], ['takes', 'Players with this take'], ['custom', 'Line differs from the default']]
          .map(([v, n]) => `<option value="${v}" ${st.cf === v ? 'selected' : ''}>${n}</option>`).join('')}</select>
        <div class="muted" id="ccn" style="font-size:12px;padding:2px 6px"></div>` : T ? `
        <select id="ctf">${[['changed', 'Renamed or new teams'], ['takes', 'Teams with new calls'], ['nhl', 'NHL teams'], ['all', 'Every team']]
          .map(([v, n]) => `<option value="${v}" ${st.tf === v ? 'selected' : ''}>${n}</option>`).join('')}</select>
        <div class="cm-list" id="ctl"></div>` : `
        <select id="cmt" title="one team's players"><option value="">All teams</option>${teamList().map(t =>
          `<option value="${t.index}" ${String(t.index) === st.team ? 'selected' : ''}>${h(t.city)} ${h(t.name)}</option>`).join('')}</select>
        <input id="cmq" placeholder="Find a player" value="${h(st.q)}">
        <select id="cmf">${[['roster', 'On a team'], ['orig', 'The announcer calls him'], ['new', 'No calls yet (new voice needed)'], ['takes', 'Has new takes'], ['all', 'Every player']]
          .map(([v, n]) => `<option value="${v}" ${st.f === v ? 'selected' : ''}>${n}</option>`).join('')}</select>
        <div class="cm-list" id="cml"></div>`}
      </aside>
      <section class="cm-main">
        ${!f.connected && !st.fishOpen ? `<div class="card cm-fish"><b>Your recordings</b> <span class="muted">— upload a recording on each call (WAV, MP3, M4A, OGG...); it is trimmed and levelled like the game's takes.</span>
          <a href="#" id="cmfishopen" style="margin-left:6px">Use a Fish Audio voice model instead…</a></div>` : `<div class="card cm-fish"><b>Fish Audio</b> <span class="muted">— your own voice model makes the new takes (text to speech; your key stays on this computer, never in a mod)</span>
          <div class="bar" style="margin:8px 0 0">
            <input id="cmkey" type="password" size="30" placeholder="${f.connected ? 'API key saved (' + h(f.key_hint) + ')' : 'Paste your Fish Audio API key'}">
            <button id="cmkeysave">${f.connected ? 'Replace key' : 'Save key'}</button>
            <select id="cmmodel" ${f.connected ? '' : 'disabled'}><option value="">${f.model_id ? h(f.model_title || f.model_id) : 'Choose your voice model'}</option></select>
            <button id="cmmodels" ${f.connected ? '' : 'disabled'}>Load my models</button>
            <label title="Fish's speaking speed (1 = its normal pace, which reads slower than the announcer)">Pace
              <input id="cmpace" type="number" min="0.5" max="2" step="0.05" style="width:4.5em" value="${f.pace}"></label>
            <label title="if a take comes back more than 10% longer or shorter than the original, make it once more at a corrected speed and keep the closer one">
              <input id="cmmatch" type="checkbox" ${f.match ? 'checked' : ''}> Match the original's length</label>
            <span class="status" id="cmfst">${f.model_id ? 'Model: ' + h(f.model_title || f.model_id) + ' · ' + h(f.tts_model) : ''}</span></div></div>`}
        ${C || !f.connected ? '' : T ? `<div class="card cm-batch"><b>Team calls</b> <span class="muted">— every missing call, from each team's saved city, name and lines. The game has calls for every slot, so only renamed and new teams need them.</span>
          <div class="bar" style="margin:8px 0 0">
            <select id="cmbs"><option value="changed">Every renamed or new team</option><option value="list">The teams listed on the left</option></select>
            <button class="primary" id="cmbgo" ${f.connected && f.model_id && state.mod ? '' : 'disabled'}>Make the teams' calls</button>
            <button id="cmbstop" hidden>Stop</button>
            <span class="status" id="cmbst"></span></div>
          <div class="cm-prog" hidden><div></div></div></div>` : `<div class="card cm-batch"><b>Whole roster</b> <span class="muted">— every missing take, from each player's saved name and lines (walk a few players first: what you set there carries over)</span>
          <div class="bar" style="margin:8px 0 0">
            <select id="cmbs"><option value="team" ${st.team ? 'selected' : ''}>The team picked on the left</option><option value="roster" ${st.team ? '' : 'selected'}>Every team's players</option><option value="list">The players listed on the left</option></select>
            <label title="players the announcer recorded already have his calls in the game"><input id="cmbskip" type="checkbox" checked> Skip players the announcer calls</label>
            <button class="primary" id="cmbgo" ${f.connected && f.model_id && state.mod ? '' : 'disabled'}>Make the roster's takes</button>
            <button id="cmbstop" hidden>Stop</button>
            <span class="status" id="cmbst"></span></div>
          <div class="cm-prog" hidden><div></div></div></div>`}
        <div id="cmp"></div>
      </section></div>`;
    const $ = s => el.querySelector(s);
    el.querySelectorAll('.cm-mode button').forEach(b => b.onclick = async () => {
      if (st.mode === b.dataset.m) return;
      st.mode = b.dataset.m; localStorage.setItem('cm.mode', st.mode); if (audio) audio.pause();
      if (st.mode === 'teams' && !st.tinfo && state.mod) st.tinfo = await api('/api/commentator/teams?mod=' + enc(state.mod));
      draw();
    });
    if (!T && !C) {
      $('#cmq').oninput = e => { st.q = e.target.value; list(); };
      $('#cmf').onchange = e => { st.f = e.target.value; list(); };
      $('#cmt').onchange = e => { st.team = e.target.value; localStorage.setItem('cm.team', st.team); if ($('#cmbs')) $('#cmbs').value = st.team ? 'team' : 'roster'; list(); };
    }
    if ($('#cmfishopen')) $('#cmfishopen').onclick = e => { e.preventDefault(); st.fishOpen = true; draw(); };
    if ($('#cmkeysave')) $('#cmkeysave').onclick = async () => {
      const k = $('#cmkey').value.trim(); if (!k) return;
      st.info.fish = await api('/api/commentator/fish', { key: k }); draw();
    };
    if ($('#cmmodels')) $('#cmmodels').onclick = async () => {
      $('#cmfst').textContent = 'Asking Fish Audio for your models…';
      try {
        st.models = (await api('/api/commentator/models')).models;
        $('#cmmodel').innerHTML = '<option value="">Choose your voice model</option>' + st.models.map(m =>
          `<option value="${h(m.id)}" ${m.state !== 'trained' ? 'disabled' : ''} ${m.id === st.info.fish.model_id ? 'selected' : ''}>${h(m.title || m.id)}${m.state !== 'trained' ? ' (' + h(m.state) + ')' : ''}</option>`).join('');
        $('#cmfst').textContent = st.models.length ? `${st.models.length} model(s)` : 'No voice models on this account yet (make one on fish.audio first)';
      } catch (e) { $('#cmfst').textContent = e.message; }
    };
    if ($('#cmpace')) $('#cmpace').onchange = async e => { st.info.fish = await api('/api/commentator/fish', { pace: +e.target.value || 1 }); e.target.value = st.info.fish.pace; };
    if ($('#cmmatch')) $('#cmmatch').onchange = async e => { st.info.fish = await api('/api/commentator/fish', { match: e.target.checked }); };
    if ($('#cmmodel')) $('#cmmodel').onchange = async e => {
      const m = (st.models || []).find(m => m.id === e.target.value); if (!m) return;
      st.info.fish = await api('/api/commentator/fish', { model_id: m.id, model_title: m.title });
      $('#cmfst').textContent = 'Model: ' + (m.title || m.id) + ' · ' + st.info.fish.tts_model; draw();
    };
    if (T) { teamsView($); return; }
    if (C) { callView($); return; }
    if ($('#cmbgo')) $('#cmbgo').onclick = async () => {
      const sc = $('#cmbs').value, tm = state.data.teams.find(t => String(t.index) === st.team);
      if (sc === 'team' && !tm) { $('#cmbst').textContent = 'Pick a team on the left first.'; return; }
      const ps = (sc === 'list' ? st.shown : sc === 'team' ? tm.roster.map(id => state.data.players.find(p => p.id === id)).filter(Boolean)
        : state.data.players.filter(p => teams[p.id]))
        .filter(p => !($('#cmbskip').checked && orig.has(p.id)));
      const n = ps.length * st.info.contexts.length;
      if (!ps.length) { $('#cmbst').textContent = 'No players to do.'; return; }
      if (!confirm(`Make every missing take for ${ps.length} players (up to ${n} Fish Audio calls on your account, about ${Math.round(n * 22 / 1000)} KB of text)?`)) return;
      try { await api('/api/commentator/batch', { mod: state.mod, players: ps.map(p => ({ id: p.id, first: p.first, last: p.last })) }); watch(); }
      catch (e) { $('#cmbst').textContent = e.message; }
    };
    if ($('#cmbstop')) $('#cmbstop').onclick = () => api('/api/commentator/batch', { stop: true });
    list();
    watch();
    if (st.pid) pick(st.pid); else $('#cmp').innerHTML = '<div class="card muted">Pick a player on the left: his 13 calls, the announcer\'s take next to yours.</div>';
  };

  const watch = async () => {               // the roster job's progress, polled while it runs
    const b = await api('/api/commentator/batch'), $ = s => el.querySelector(s);
    if (!$('#cmbst') || !b.total && !b.running) return;
    const pct = b.total ? Math.round((b.done + b.failed) * 100 / b.total) : 100;
    $('.cm-prog').hidden = false; $('.cm-prog div').style.width = pct + '%';
    $('#cmbgo').disabled = b.running; $('#cmbstop').hidden = !b.running;
    $('#cmbst').textContent = (b.running ? `${b.done + b.failed} / ${b.total} · ${b.current}` : b.finished ? `Done: ${b.done} made` : '') +
      (b.failed ? ` · ${b.failed} failed (last: ${b.errors[b.errors.length - 1]})` : '');
    if (b.running) { clearTimeout(st.poll); st.poll = setTimeout(watch, 1500); }
    else if (b.finished && !st.seen) {
      st.seen = true;
      if (st.mode === 'teams') { st.tinfo = await api('/api/commentator/teams?mod=' + enc(state.mod)); tlist(); if (st.tid != null) pickTeam(st.tid); }
      else { st.info = await api('/api/commentator/info' + (state.mod ? '?mod=' + enc(state.mod) : '')); list(); if (st.pid) pick(st.pid); }
    }
    if (b.running) st.seen = false;
  };

  // ---------------------------------------------------------------- one call across a team's (or every) players
  const callView = $ => {
    $('#ccx').onchange = e => { st.cctx = e.target.value; localStorage.setItem('cm.cctx', st.cctx); callLoad(); };
    $('#cmt').onchange = e => { st.team = e.target.value; localStorage.setItem('cm.team', st.team); callLoad(); };
    $('#ccf').onchange = e => { st.cf = e.target.value; callLoad(); };
    callLoad();
  };

  const callLoad = async () => {
    const box = el.querySelector('#cmp'), ctx = st.cctx, c = st.info.contexts.find(c => c.ctx === ctx);
    if (!state.mod) { box.innerHTML = '<div class="card muted">Choose or create a mod first (top right).</div>'; return; }
    const tm = st.team && state.data.teams.find(t => String(t.index) === st.team);
    let ps = tm ? tm.roster.map(id => state.data.players.find(p => p.id === id)).filter(Boolean) : state.data.players.filter(p => teams[p.id]);
    if (st.cf === 'new') ps = ps.filter(p => !orig.has(p.id));
    ps.sort((a, b) => (tm ? 0 : (teams[a.id] || '').localeCompare(teams[b.id] || '')) || a.position - b.position || a.last.localeCompare(b.last));
    box.innerHTML = '<div class="card muted">Loading…</div>';
    const r = await api('/api/commentator/context', { mod: state.mod, ctx, players: ps.map(p => ({ id: p.id, first: p.first, last: p.last })) });
    if (st.mode !== 'call' || st.cctx !== ctx) return;
    const byId = Object.fromEntries(ps.map(p => [p.id, p]));
    const def = x => c.line.replace('{L}', x.spoken).replace('{F}', byId[x.id].first);
    let rows = r.players;
    if (st.cf === 'takes') rows = rows.filter(x => x.has);
    if (st.cf === 'custom') rows = rows.filter(x => x.line && x.line !== def(x));
    const canGen = st.info.fish.connected && !!st.info.fish.model_id, fish = fishOn();
    const secs = v => v == null ? '' : ` <span class="muted">${v.toFixed(2)} s</span>`;
    el.querySelector('#ccn').textContent = `${rows.length} player(s) · ${rows.filter(x => x.has).length} with a take`;
    box.innerHTML = `<div class="card cm-head">
        <div class="cm-who"><b>${ctx}</b> <span class="muted">${h(c.sounds_like.replace(/^player: /, ''))}</span></div>
        <div class="muted" style="margin-top:4px">Default line: <code>${h(c.line.replace('{L}', 'Name').replace('{F}', 'First'))}</code></div>
        <div class="bar" style="margin:8px 0 0">
          ${fish ? `<button id="ccdef" title="put the default line in every row below (saved when the take is made)">Use the default line in all</button>` : '<span class="muted">Upload your own recording of this call for each player.</span>'}
          <span class="spacer"></span>
          ${fish ? `<button class="primary" id="ccredo" ${canGen ? '' : 'disabled'} title="remake this call for every player listed, from the line in his row">Redo all listed</button>` : ''}
          <button id="ccab">Play all A/B</button></div>
        ${canGen || !fish ? '' : '<div class="muted" style="margin-top:6px">Save your Fish Audio key and choose your voice model above to make takes.</div>'}
        <div class="status" id="ccst"></div></div>
      <div class="cm-rows">${rows.map(x => { const p = byId[x.id];
        return `<div class="cm-row card" data-id="${x.id}">
          <div class="cm-ctx"><b>${h(p.first)} ${h(p.last)}</b> <span class="muted">${teams[p.id] || ''} ${POS[p.position]}</span>
            ${orig.has(p.id) ? '<span class="tag" title="the announcer recorded his name">orig</span>' : ''}
            ${x.line && x.line !== def(x) ? '<span class="tag cus" title="his saved line is not the current default (an older default, or edited by hand)">not default</span>' : ''}</div>
          <div class="cm-ab">
            <button class="cm-play" data-k="orig" title="the announcer's take${x.ref === x.id ? '' : ' (the reference player\'s)'}">▶ Original${secs(x.orig_secs)}</button>
            <button class="cm-play" data-k="new" ${x.has ? '' : 'disabled'} title="${x.speed ? 'made at speed ' + x.speed : ''}">▶ New<span class="cm-ns">${secs(x.secs)}</span></button></div>
          ${fish ? `<input class="cm-line" value="${h(x.line || def(x))}">` : upNote(x.has, x.upload)}
          <div class="cm-act">${fish ? `<button class="cm-gen" ${canGen ? '' : 'disabled'}>${x.has ? 'Redo' : 'Make'}</button>` : ''}
            ${upBtn(x.has, x.upload)}
            <button class="cm-del ghost" ${x.has ? '' : 'disabled'} title="delete the new take">✕</button></div></div>`; }).join('') || '<div class="card muted">No players.</div>'}</div>`;
    const q = s => box.querySelector(s), setSt = t => { q('#ccst').textContent = t; };
    const X = Object.fromEntries(rows.map(x => [x.id, x]));
    const origUrl = id => `/api/commentator/original.wav?id=${X[id].ref}&ctx=${ctx}`;
    const newUrl = id => `/api/commentator/take.wav?mod=${enc(state.mod)}&id=${id}&ctx=${ctx}`;
    const gen = async row => {
      const id = +row.dataset.id, x = X[id], p = byId[id], text = row.querySelector('.cm-line').value.trim(); if (!text) return;
      row.classList.add('busy'); setSt(`Making ${p.first} ${p.last}…`);
      try {
        const g = await api('/api/commentator/generate', { mod: state.mod, id, ctx, text, spoken: x.spoken, ref: x.ref, name: (p.first + ' ' + p.last).trim() });
        x.has = true; x.line = text; x.secs = g.seconds;
        row.querySelector('.cm-ns').innerHTML = secs(g.seconds);
        row.querySelector('[data-k=new]').disabled = false; row.querySelector('.cm-del').disabled = false; row.querySelector('.cm-gen').textContent = 'Redo';
        (st.info.takes[id] = st.info.takes[id] || []).includes(ctx) || st.info.takes[id].push(ctx);
        setSt(`${p.first} ${p.last}: ${g.seconds} s` + (g.want ? ` (original ${g.want} s)` : '') + ` at speed ${g.speed}`);
      } catch (e) { setSt(`${p.first} ${p.last}: ${e.message}`); throw e; }
      finally { row.classList.remove('busy'); }
    };
    box.querySelectorAll('.cm-row[data-id]').forEach(row => {
      const id = +row.dataset.id;
      row.querySelector('[data-k=orig]').onclick = e => play(origUrl(id), e.currentTarget);
      row.querySelector('[data-k=new]').onclick = e => play(newUrl(id), e.currentTarget);
      if (row.querySelector('.cm-gen')) row.querySelector('.cm-gen').onclick = () => gen(row).then(() => play(newUrl(id), row.querySelector('[data-k=new]'))).catch(() => {});
      row.querySelector('.cm-up').onclick = async () => {
        const p = byId[id]; row.classList.add('busy');
        try {
          const g = await uploadTake('', id, ctx, (p.first + ' ' + p.last).trim()); if (!g) return;
          X[id].has = true; X[id].upload = 'yours'; X[id].secs = g.seconds;
          (st.info.takes[id] = st.info.takes[id] || []).includes(ctx) || st.info.takes[id].push(ctx);
          row.querySelector('.cm-ns').innerHTML = secs(g.seconds);
          row.querySelector('[data-k=new]').disabled = false; row.querySelector('.cm-del').disabled = false;
          row.querySelector('.cm-up').textContent = '⇪ Replace';
          if (!fish) row.querySelector('.cm-line').textContent = 'Your recording';
          setSt(`${p.first} ${p.last}: your recording, ${g.seconds} s` + (g.want ? ` (original ${g.want} s)` : ''));
          play(newUrl(id), row.querySelector('[data-k=new]'));
        } catch (e) { setSt(`${p.first} ${p.last}: ${e.message}`); } finally { row.classList.remove('busy'); }
      };
      row.querySelector('.cm-del').onclick = async () => {
        await api('/api/commentator/delete', { mod: state.mod, id, ctx });
        X[id].has = false; row.querySelector('.cm-ns').innerHTML = '';
        st.info.takes[id] = (st.info.takes[id] || []).filter(c => c !== ctx); if (!st.info.takes[id].length) delete st.info.takes[id];
        row.querySelector('[data-k=new]').disabled = true; row.querySelector('.cm-del').disabled = true; if (row.querySelector('.cm-gen')) row.querySelector('.cm-gen').textContent = 'Make';
        const ub = row.querySelector('.cm-up'); if (ub) ub.textContent = '⇪ Upload'; if (!fishOn()) row.querySelector('.cm-line').textContent = 'No recording yet';
      };
    });
    if (fish) q('#ccdef').onclick = () => { box.querySelectorAll('.cm-row[data-id]').forEach(row => { row.querySelector('.cm-line').value = def(X[+row.dataset.id]); });
      setSt('Every row has the default line now: Redo a take (or Redo all listed) to make it.'); };
    if (fish) q('#ccredo').onclick = async () => {
      if (st.busy) { st.stop = true; return; }
      const all = [...box.querySelectorAll('.cm-row[data-id]')];
      if (!all.length || !confirm(`Remake ${ctx} for ${all.length} player(s) (${all.length} or more Fish Audio calls on your account)?`)) return;
      st.busy = true; st.stop = false; q('#ccredo').textContent = 'Stop';
      let n = 0;
      try { for (const row of all) { if (st.stop) break; try { await gen(row); n++; } catch (e) { if (/key|credit|auth|401|402/i.test(e.message)) break; } } }
      finally { st.busy = false; q('#ccredo').textContent = 'Redo all listed'; setSt(`${st.stop ? 'Stopped' : 'Done'}: ${n} of ${all.length} remade.`); }
    };
    q('#ccab').onclick = async () => {
      if (st.ab) { st.ab = false; if (audio) audio.pause(); return; }
      st.ab = true; q('#ccab').textContent = 'Stop A/B';
      for (const row of box.querySelectorAll('.cm-row[data-id]')) {
        if (!st.ab) break;
        const id = +row.dataset.id; row.classList.add('busy'); row.scrollIntoView({ block: 'nearest' });
        await play(origUrl(id), row.querySelector('[data-k=orig]'));
        if (st.ab && X[id].has) await play(newUrl(id), row.querySelector('[data-k=new]'));
        row.classList.remove('busy');
      }
      st.ab = false; q('#ccab').textContent = 'Play all A/B';
    };
  };

  // ---------------------------------------------------------------- teams: the city / name calls of a slot
  const teamsView = async $ => {
    if (!state.mod) { $('#cmp').innerHTML = '<div class="card muted">Choose or create a mod first (top right).</div>'; return; }
    if (!st.tinfo) st.tinfo = await api('/api/commentator/teams?mod=' + enc(state.mod));
    $('#ctf').onchange = e => { st.tf = e.target.value; tlist(); };
    if ($('#cmbgo')) $('#cmbgo').onclick = async () => {
      const ts = ($('#cmbs').value === 'list' ? st.tshown : st.tinfo.teams.filter(t => t.changed));
      const n = ts.reduce((a, t) => a + st.tinfo.contexts.length - t.takes.length, 0);
      if (!n) { $('#cmbst').textContent = 'Those teams have every call already.'; return; }
      if (!confirm(`Make ${n} missing call(s) for ${ts.length} team(s) on your Fish Audio account?`)) return;
      try { await api('/api/commentator/batch', { mod: state.mod, players: ts.map(t => ({ kind: 'team', id: t.id, first: t.city, last: t.name })) }); watch(); }
      catch (e) { $('#cmbst').textContent = e.message; }
    };
    if ($('#cmbstop')) $('#cmbstop').onclick = () => api('/api/commentator/batch', { stop: true });
    tlist(); watch();
    if (st.tid != null) pickTeam(st.tid);
    else $('#cmp').innerHTML = '<div class="card muted">Pick a team on the left: its 10 calls (city, full name, nickname), the announcer\'s take next to yours.</div>';
  };

  const tlist = () => {
    const nhl = new Set(Object.values(state.data.nhl || {}));
    let ts = st.tinfo.teams;
    if (st.tf === 'changed') ts = ts.filter(t => t.changed);
    if (st.tf === 'takes') ts = ts.filter(t => t.takes.length);
    if (st.tf === 'nhl') ts = ts.filter(t => nhl.has(t.index));
    ts = [...ts].sort((a, b) => (nhl.has(b.index) - nhl.has(a.index)) || (a.city + a.name).localeCompare(b.city + b.name));
    st.tshown = ts;
    const n = st.tinfo.contexts.length, done = ts.filter(t => t.takes.length >= n).length;
    el.querySelector('#ctl').innerHTML = (ts.length ? `<div class="muted" style="font-size:12px;padding:2px 6px">${done} of ${ts.length} teams have every call</div>` : '') +
      ts.map(t => `<button class="cm-pl ${t.id === st.tid ? 'on' : ''}" data-id="${t.id}">
        <span class="nm">${h(t.city)} ${h(t.name)}</span><span class="muted">${h(t.abbr)}</span>
        ${t.changed ? `<span class="tag bad" title="the game's calls say ${h(t.orig_city)} ${h(t.orig_name)}">renamed</span>` : ''}
        ${t.takes.length ? `<span class="tag cus">${t.takes.length}/${n}</span>` : ''}</button>`).join('') || '<div class="muted">No teams.</div>';
    el.querySelectorAll('#ctl .cm-pl').forEach(b => b.onclick = () => { st.tid = +b.dataset.id; tlist(); pickTeam(st.tid); });
  };

  const pickTeam = tid => renderTeam(el.querySelector('#cmp'), tid, tlist);

  const list = () => {
    const q = st.q.trim().toLowerCase(), tk = st.info.takes;
    let ps = state.data.players.filter(p => p.first || p.last);
    const tm = st.team && state.data.teams.find(t => String(t.index) === st.team);
    if (tm) { const r = new Set(tm.roster); ps = ps.filter(p => r.has(p.id)); }
    else if (st.f === 'roster') ps = ps.filter(p => teams[p.id]);
    if (st.f === 'orig') ps = ps.filter(p => orig.has(p.id));
    if (st.f === 'new') ps = ps.filter(p => !orig.has(p.id));
    if (st.f === 'takes') ps = ps.filter(p => tk[p.id]);
    if (q) ps = ps.filter(p => (p.first + ' ' + p.last).toLowerCase().includes(q));
    ps.sort((a, b) => tm ? (a.position - b.position || a.last.localeCompare(b.last))
      : (teams[a.id] || '~').localeCompare(teams[b.id] || '~') || a.last.localeCompare(b.last));
    st.shown = ps;
    const full = ps.filter(p => (tk[p.id] || []).length >= st.info.contexts.length).length;
    el.querySelector('#cml').innerHTML = (tm ? `<div class="muted" style="font-size:12px;padding:2px 6px">${full} of ${ps.length} players have every call</div>` : '') + ps.slice(0, 400).map(p => `<button class="cm-pl ${p.id === st.pid ? 'on' : ''}" data-id="${p.id}">
        <span class="nm">${h(p.first)} ${h(p.last)}</span><span class="muted">${teams[p.id] || ''} ${POS[p.position]}</span>
        ${orig.has(p.id) ? '<span class="tag" title="the announcer recorded his name">orig</span>' : ''}
        ${tk[p.id] ? `<span class="tag cus" title="new takes in this mod">${tk[p.id].length}/13</span>` : ''}</button>`).join('') +
      (ps.length > 400 ? `<div class="muted">… ${ps.length - 400} more: narrow the search</div>` : '') || '<div class="muted">No players.</div>';
    el.querySelectorAll('.cm-pl').forEach(b => b.onclick = () => { st.pid = +b.dataset.id; list(); pick(st.pid); });
    if (st.pid) history.replaceState(null, '', '#commentator/' + st.pid);
  };

  const pick = pid => renderPlayer(el.querySelector('#cmp'), pid, list);

  draw();
  return { destroy() { if (audio) audio.pause(); clearTimeout(st.poll); } };
}


async function renderTeam(box, tid, onChange = () => {}) {   // a team slot's 10 calls, original next to new
  const cur = await api(`/api/commentator/team?mod=${enc(state.mod)}&id=${tid}`);
  const canGen = st.info.fish.connected && !!st.info.fish.model_id, fish = fishOn();
  const secs = v => v == null ? '' : ` <span class="muted">${v.toFixed(2)} s</span>`;
  const lineFor = c => cur.lines[c.ctx] || c.line.replace('{C}', cur.spoken_city).replace('{N}', cur.spoken_name);
  box.innerHTML = `<div class="card cm-head">
      <div class="cm-who"><b>${h(cur.city)} ${h(cur.name)}</b> <span class="muted">${h(cur.abbr)} · slot ${cur.id}</span>
        ${cur.changed ? `<span class="tag bad">renamed</span> <span class="muted">the game's calls say ${h(cur.orig_city)} ${h(cur.orig_name)}</span>` : '<span class="tag">same as the game</span>'}</div>
      ${!fish ? `<div class="bar" style="margin:8px 0 0"><span class="muted">Upload your own recording of each call below.</span><span class="spacer"></span><button id="ctab">Play all A/B</button></div>` : `<div class="bar" style="margin:8px 0 0">
        <label>City <input id="ctc" size="16" value="${h(cur.spoken_city)}" title="how the voice says the city (lower case: capitals are spelled out)"></label>
        <label>Name <input id="ctn" size="18" value="${h(cur.spoken_name)}" title="how the voice says the nickname"></label>
        <button id="ctset" title="rewrite the lines below with this city and name">Use in lines</button>
        <span class="spacer"></span>
        <button class="primary" id="ctall" ${canGen ? '' : 'disabled'}>Make missing calls</button>
        <button id="ctab">Play all A/B</button></div>
      ${canGen ? '' : '<div class="muted" style="margin-top:6px">Save your Fish Audio key and choose your voice model above to make calls.</div>'}`}
      <div class="status" id="ctst"></div></div>
    <div class="cm-rows">${st.tinfo.contexts.map(c => {
      const has = cur.have.includes(c.ctx);
      return `<div class="cm-row card" data-ctx="${c.ctx}">
        <div class="cm-ctx"><b>${c.ctx}</b> <span class="muted">${h(c.sounds_like)}</span></div>
        <div class="cm-ab">
          <button class="cm-play" data-k="orig" title="the announcer's take for this slot (${cur.orig_ref[c.ctx] === cur.id ? h(cur.orig_city + ' ' + cur.orig_name) : 'a stand-in team'})">▶ Original${secs(cur.orig_secs[c.ctx])}</button>
          <button class="cm-play" data-k="new" ${has ? '' : 'disabled'}>▶ New<span class="cm-ns">${secs(cur.new_secs[c.ctx])}</span></button>
        </div>
        ${fish ? `<input class="cm-line" value="${h(lineFor(c))}">` : upNote(has, (cur.uploads || {})[c.ctx])}
        <div class="cm-act">${fish ? `<button class="cm-gen" ${canGen ? '' : 'disabled'}>${has ? 'Redo' : 'Make'}</button>` : ''}
          ${upBtn(has, (cur.uploads || {})[c.ctx])}
          <button class="cm-del ghost" ${has ? '' : 'disabled'} title="delete the new take">✕</button></div></div>`; }).join('')}</div>`;
  const q = s => box.querySelector(s), setSt = t => { q('#ctst').textContent = t; };
  const origUrl = ctx => `/api/commentator/original.wav?id=${cur.orig_ref[ctx]}&ctx=${ctx}`;
  const newUrl = ctx => `/api/commentator/take.wav?kind=team&mod=${enc(state.mod)}&id=${tid}&ctx=${ctx}`;
  const mark = () => { const t = st.tinfo.teams.find(x => x.id === tid); if (t) t.takes = [...cur.have]; onChange(); };
  const gen = async row => {
    const ctx = row.dataset.ctx, text = row.querySelector('.cm-line').value.trim(); if (!text) return;
    row.classList.add('busy'); setSt(`Making ${ctx}…`);
    try {
      const r = await api('/api/commentator/generate', { kind: 'team', mod: state.mod, id: tid, ctx, text, city: q('#ctc').value.trim(), name: q('#ctn').value.trim() });
      cur.lines[ctx] = text; if (!cur.have.includes(ctx)) cur.have.push(ctx);
      row.querySelector('.cm-ns').innerHTML = secs(r.seconds);
      row.querySelector('[data-k=new]').disabled = false; row.querySelector('.cm-del').disabled = false; row.querySelector('.cm-gen').textContent = 'Redo';
      setSt(`${ctx}: ${r.seconds} s` + (r.want ? ` (original ${r.want} s)` : '') + ` at speed ${r.speed}`); mark();
    } catch (e) { setSt(`${ctx}: ${e.message}`); throw e; }
    finally { row.classList.remove('busy'); }
  };
  box.querySelectorAll('.cm-row').forEach(row => {
    const ctx = row.dataset.ctx;
    row.querySelector('[data-k=orig]').onclick = e => play(origUrl(ctx), e.currentTarget);
    row.querySelector('[data-k=new]').onclick = e => play(newUrl(ctx), e.currentTarget);
    if (row.querySelector('.cm-gen')) row.querySelector('.cm-gen').onclick = () => gen(row).then(() => play(newUrl(ctx), row.querySelector('[data-k=new]'))).catch(() => {});
    row.querySelector('.cm-up').onclick = async () => {
      row.classList.add('busy');
      try {
        const r = await uploadTake('team', tid, ctx); if (!r) return;
        if (!cur.have.includes(ctx)) cur.have.push(ctx); mark();
        await renderTeam(box, tid, onChange);
        box.querySelector('#ctst').textContent = `${ctx}: your recording, ${r.seconds} s` + (r.want ? ` (original ${r.want} s)` : '');
        play(newUrl(ctx), box.querySelector(`.cm-row[data-ctx="${ctx}"] [data-k=new]`));
      } catch (e) { setSt(`${ctx}: ${e.message}`); } finally { row.classList.remove('busy'); }
    };
    row.querySelector('.cm-del').onclick = async () => {
      await api('/api/commentator/delete', { kind: 'team', mod: state.mod, id: tid, ctx });
      cur.have = cur.have.filter(c => c !== ctx); delete cur.lines[ctx]; row.querySelector('.cm-ns').innerHTML = '';
      row.querySelector('[data-k=new]').disabled = true; row.querySelector('.cm-del').disabled = true; if (row.querySelector('.cm-gen')) row.querySelector('.cm-gen').textContent = 'Make';
        const ub = row.querySelector('.cm-up'); if (ub) ub.textContent = '⇪ Upload'; if (!fishOn()) row.querySelector('.cm-line').textContent = 'No recording yet'; mark();
    };
  });
  if (fish) {
  q('#ctset').onclick = async () => {
    const city = q('#ctc').value.trim(), name = q('#ctn').value.trim(); if (!city || !name) return;
    const swap = (v, a, b) => a && v.toLowerCase().includes(a.toLowerCase()) ? v.replace(new RegExp(a.replace(/[.*+?^${}()|[\]\\]/g, '\\$&'), 'gi'), b) : v;
    box.querySelectorAll('.cm-row').forEach(row => {
      const c = st.tinfo.contexts.find(c => c.ctx === row.dataset.ctx), inp = row.querySelector('.cm-line');
      inp.value = cur.lines[c.ctx] ? swap(swap(inp.value, cur.spoken_name, name), cur.spoken_city, city) : c.line.replace('{C}', city).replace('{N}', name);
      if (cur.lines[c.ctx]) cur.lines[c.ctx] = inp.value;
    });
    cur.spoken_city = city; cur.spoken_name = name;
    await api('/api/commentator/spoken', { kind: 'team', mod: state.mod, id: tid, city, name, lines: cur.lines });
    setSt(`Lines now say "${city}" and "${name}". Redo a take to hear it.`);
  };
  q('#ctall').onclick = async () => {
    if (st.busy) return; st.busy = true;
    try { for (const row of box.querySelectorAll('.cm-row')) if (!cur.have.includes(row.dataset.ctx)) await gen(row); setSt('Done: every context has a take.'); }
    catch { /* the row said why */ } finally { st.busy = false; }
  };
  }
  q('#ctab').onclick = async () => {
    if (st.ab) { st.ab = false; if (audio) audio.pause(); return; }
    st.ab = true; q('#ctab').textContent = 'Stop A/B';
    for (const row of box.querySelectorAll('.cm-row')) {
      if (!st.ab) break;
      const ctx = row.dataset.ctx; row.classList.add('busy');
      await play(origUrl(ctx), row.querySelector('[data-k=orig]'));
      if (st.ab && cur.have.includes(ctx)) await play(newUrl(ctx), row.querySelector('[data-k=new]'));
      row.classList.remove('busy');
    }
    st.ab = false; q('#ctab').textContent = 'Play all A/B';
  };
}

async function renderPlayer(box, pid, onChange = () => {}) {   // a player's 13 calls, original next to new
  const p = state.data.players.find(x => x.id === pid); if (!p) return;
  const teams = teamOf();
  const cur = await api(`/api/commentator/player?id=${pid}&first=${enc(p.first)}&last=${enc(p.last)}` + (state.mod ? '&mod=' + enc(state.mod) : ''));
  st.cur = cur;
  const ref = cur.ref, refName = (state.data.players.find(x => x.id === ref) || {}).last || 'the reference';
  const canGen = !!state.mod && st.info.fish.connected && !!st.info.fish.model_id;
  const fish = fishOn();
  const why = !state.mod ? 'Choose or create a mod first (top right): new takes are saved in it.' :
    !fish ? 'Upload your own recording of each call below: the original plays next to it.' :
    !st.info.fish.connected ? 'Save your Fish Audio API key above to make takes.' : !st.info.fish.model_id ? 'Choose your voice model above.' : '';
  const lineFor = c => (cur.lines[c.ctx]) || c.line.replace('{L}', cur.spoken).replace('{F}', p.first);
  const secs = v => v == null ? '' : ` <span class="muted">${v.toFixed(2)} s</span>`;
  const capsWarn = v => /[A-Z]{2}/.test(v) ? 'Capitals are read out letter by letter: write the name in lower case.' : '';
  box.innerHTML = `<div class="card cm-head">
      <div class="cm-who"><b>${h(p.first)} ${h(p.last)}</b> <span class="muted">#${p.number} · ${POS[p.position]} · ${teams[p.id] || 'no team'} · id ${p.id}</span>
        ${cur.original ? '<span class="tag">the announcer calls him</span>' : `<span class="tag bad">never called</span> <span class="muted">reference takes: ${h(refName)}'s</span>`}</div>
      ${!fish ? `<div class="bar" style="margin:8px 0 0"><span class="spacer"></span><button id="cmab" title="every context: the original, then yours">Play all A/B</button></div>` : `
      <div class="bar" style="margin:8px 0 0"><label>Spoken name <input id="cmsp" size="22" value="${h(cur.spoken)}"
          title="how the voice should say his last name: a respelling in lower case (capitals are spelled out letter by letter)"></label>
        <button class="ghost" id="cmspw" title="the name as written: ${h(p.last)}">As written</button>
        ${cur.guide ? `<button class="ghost" id="cmspg" title="the NHL pronunciation guide's respelling: ${h(cur.guide_say)}">NHL guide</button>` : ''}
        <button id="cmspset" title="rewrite the lines below with this name (lines you edited by hand are kept)">Use in lines</button>
        <span class="spacer"></span>
        <button class="primary" id="cmall" ${canGen ? '' : 'disabled'}>Make missing takes</button>
        <button id="cmab" title="every context: the original, then the new take">Play all A/B</button></div>
      <div class="warn" id="cmspwarn" style="font-size:12px">${h(capsWarn(cur.spoken))}</div>`}
      ${why ? `<div class="muted" style="margin-top:6px">${h(why)}</div>` : ''}<div class="status" id="cmst"></div></div>
    <div class="cm-rows">${st.info.contexts.map(c => {
      const has = cur.have.includes(c.ctx);
      return `<div class="cm-row card" data-ctx="${c.ctx}">
        <div class="cm-ctx"><b>${c.ctx}</b> <span class="muted">${h(c.sounds_like.replace(/^player: /, ''))}</span>${c.note ? `<div class="warn" style="font-size:12px">${h(c.note)}</div>` : ''}</div>
        <div class="cm-ab">
          <button class="cm-play" data-k="orig" title="the announcer's take${cur.original ? '' : ' (' + h(refName) + ')'}">▶ Original${secs(cur.orig_secs[c.ctx])}</button>
          <button class="cm-play" data-k="new" ${has ? '' : 'disabled'} title="the mod's new take${cur.speeds[c.ctx] ? ' (made at speed ' + cur.speeds[c.ctx] + ')' : ''}">▶ New<span class="cm-ns">${secs(cur.new_secs[c.ctx])}</span></button>
        </div>
        ${fish ? `<input class="cm-line" value="${h(lineFor(c))}" title="what the voice says: [excited], [calm], [shouting] set the delivery">` : upNote(has, (cur.uploads || {})[c.ctx])}
        <div class="cm-act">${fish ? `<button class="cm-gen" ${canGen ? '' : 'disabled'}>${has ? 'Redo' : 'Make'}</button>` : ''}
          ${state.mod ? upBtn(has, (cur.uploads || {})[c.ctx]) : ''}
          <button class="cm-del ghost" ${has ? '' : 'disabled'} title="delete the new take">✕</button></div></div>`; }).join('')}</div>`;
  const q = s => box.querySelector(s), setSt = t => { q('#cmst').textContent = t; };
  const origUrl = ctx => `/api/commentator/original.wav?id=${ref}&ctx=${ctx}`;
  const newUrl = ctx => `/api/commentator/take.wav?mod=${enc(state.mod)}&id=${pid}&ctx=${ctx}`;
  const gen = async row => {
    const ctx = row.dataset.ctx, text = row.querySelector('.cm-line').value.trim(); if (!text) return;
    row.classList.add('busy'); setSt(`Making ${ctx}…`);
    try {
      const r = await api('/api/commentator/generate', { mod: state.mod, id: pid, ctx, text, spoken: q('#cmsp').value.trim(), ref, name: (p.first + ' ' + p.last).trim() });
      cur.lines[ctx] = text; cur.new_secs[ctx] = r.seconds; cur.speeds[ctx] = r.speed;
      row.querySelector('.cm-ns').innerHTML = secs(r.seconds);
      if (!cur.have.includes(ctx)) cur.have.push(ctx);
      (st.info.takes[pid] = st.info.takes[pid] || []).includes(ctx) || st.info.takes[pid].push(ctx);
      row.querySelector('[data-k=new]').disabled = false; row.querySelector('.cm-del').disabled = false;
      row.querySelector('.cm-gen').textContent = 'Redo';
      setSt(`${ctx}: ${r.seconds} s` + (r.want ? ` (original ${r.want} s)` : '') + ` at speed ${r.speed}`);
    } catch (e) { setSt(`${ctx}: ${e.message}`); throw e; }
    finally { row.classList.remove('busy'); }
  };
  box.querySelectorAll('.cm-row').forEach(row => {
    const ctx = row.dataset.ctx;
    row.querySelector('[data-k=orig]').onclick = e => play(origUrl(ctx), e.currentTarget);
    row.querySelector('[data-k=new]').onclick = e => play(newUrl(ctx), e.currentTarget);
    if (row.querySelector('.cm-gen')) row.querySelector('.cm-gen').onclick = () => gen(row).then(() => play(newUrl(ctx), row.querySelector('[data-k=new]'))).catch(() => {});
    if (row.querySelector('.cm-up')) row.querySelector('.cm-up').onclick = async () => {
      row.classList.add('busy');
      try {
        const r = await uploadTake('', pid, ctx, (p.first + ' ' + p.last).trim()); if (!r) return;
        (st.info.takes[pid] = st.info.takes[pid] || []).includes(ctx) || st.info.takes[pid].push(ctx);
        await renderPlayer(box, pid, onChange); onChange();
        box.querySelector('#cmst').textContent = `${ctx}: your recording, ${r.seconds} s` + (r.want ? ` (original ${r.want} s)` : '');
        play(newUrl(ctx), box.querySelector(`.cm-row[data-ctx="${ctx}"] [data-k=new]`));
      } catch (e) { setSt(`${ctx}: ${e.message}`); } finally { row.classList.remove('busy'); }
    };
    row.querySelector('.cm-del').onclick = async () => {
      await api('/api/commentator/delete', { mod: state.mod, id: pid, ctx });
      cur.have = cur.have.filter(c => c !== ctx);
      st.info.takes[pid] = (st.info.takes[pid] || []).filter(c => c !== ctx); if (!st.info.takes[pid].length) delete st.info.takes[pid];
      delete cur.new_secs[ctx]; delete cur.lines[ctx]; row.querySelector('.cm-ns').innerHTML = '';
      row.querySelector('[data-k=new]').disabled = true; row.querySelector('.cm-del').disabled = true; if (row.querySelector('.cm-gen')) row.querySelector('.cm-gen').textContent = 'Make';
        const ub = row.querySelector('.cm-up'); if (ub) ub.textContent = '⇪ Upload'; if (!fishOn()) row.querySelector('.cm-line').textContent = 'No recording yet';
      onChange();
    };
  });
  if (fish) {
  q('#cmsp').oninput = e => { q('#cmspwarn').textContent = capsWarn(e.target.value); };
  const setName = v => { q('#cmsp').value = v; q('#cmspwarn').textContent = capsWarn(v); q('#cmspset').click(); };
  q('#cmspw').onclick = () => setName(p.last);
  if (q('#cmspg')) q('#cmspg').onclick = () => setName(cur.guide_say);
  q('#cmspset').onclick = async () => {     // the new name into every line, saved ones too (the old name replaced in place)
    const sp = q('#cmsp').value.trim(); if (!sp) return;
    const old = cur.spoken, esc = old.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
    box.querySelectorAll('.cm-row').forEach(row => {
      const c = st.info.contexts.find(c => c.ctx === row.dataset.ctx), inp = row.querySelector('.cm-line');
      inp.value = old && new RegExp(esc, 'i').test(inp.value) ? inp.value.replace(new RegExp(esc, 'gi'), sp)
        : cur.lines[c.ctx] ? inp.value : c.line.replace('{L}', sp).replace('{F}', p.first);
      if (cur.lines[c.ctx]) cur.lines[c.ctx] = inp.value;
    });
    cur.spoken = sp;
    if (state.mod) await api('/api/commentator/spoken', { mod: state.mod, id: pid, spoken: sp, lines: cur.lines });
    setSt('Lines now say "' + sp + '". Redo a take to hear it.');
  };
  q('#cmall').onclick = async () => {
    if (st.busy) return; st.busy = true;
    try { for (const row of box.querySelectorAll('.cm-row')) if (!cur.have.includes(row.dataset.ctx)) await gen(row); setSt('Done: every context has a take.'); }
    catch { /* the row said why */ } finally { st.busy = false; onChange(); }
  };
  }
  q('#cmab').onclick = async () => {
    if (st.ab) { st.ab = false; if (audio) audio.pause(); return; }       // a second click stops it
    st.ab = true; q('#cmab').textContent = 'Stop A/B';
    for (const row of box.querySelectorAll('.cm-row')) {
      if (!st.ab) break;
      const ctx = row.dataset.ctx; row.classList.add('busy');
      await play(origUrl(ctx), row.querySelector('[data-k=orig]'));
      if (st.ab && cur.have.includes(ctx)) await play(newUrl(ctx), row.querySelector('[data-k=new]'));
      row.classList.remove('busy');
    }
    st.ab = false; q('#cmab').textContent = 'Play all A/B';
  };
}
// ---------------------------------------------------------------- the team page's Commentator tab
// The team's own calls and its players', the same rows as the Commentator page (which keeps the voice
// settings and the whole-league jobs). Left: the team, then its players; right: the one picked.
export function teamTab(body, ctx) {
  let sel = 'team', alive = true, poll = null;
  body.innerHTML = `<div class="tm-stage cm-tt"><div class="cm">
      <aside class="cm-rail card"><div class="cm-list" id="ttl"></div></aside>
      <section class="cm-main"><div class="card cm-batch" id="ttb"></div><div id="ttp"></div></section></div></div>`;
  const $ = s => body.querySelector(s);
  const tm = () => state.data.teams[ctx.team];
  const roster = () => tm().roster.map(id => state.data.players.find(p => p.id === id)).filter(Boolean)
    .sort((a, b) => a.position - b.position || a.last.localeCompare(b.last));
  const slot = () => st.tinfo && st.tinfo.teams.find(x => x.id === ctx.team);
  const canGen = () => !!state.mod && st.info.fish.connected && !!st.info.fish.model_id;

  const load = async () => {
    st.info = await api('/api/commentator/info' + (state.mod ? '?mod=' + enc(state.mod) : ''));
    st.tinfo = state.mod ? await api('/api/commentator/teams?mod=' + enc(state.mod)) : null;
  };

  const missing = skip => {          // what "Make this team's missing calls" would do
    const orig = new Set(st.info.original_ids), n = st.info.contexts.length, s = slot();
    const ps = roster().filter(p => !(skip && orig.has(p.id)) && (st.info.takes[p.id] || []).length < n);
    const team = s && (s.changed || s.takes.length) && s.takes.length < st.tinfo.contexts.length ? s : null;
    const calls = ps.reduce((a, p) => a + n - (st.info.takes[p.id] || []).length, 0) + (team ? st.tinfo.contexts.length - team.takes.length : 0);
    return { ps, team, calls };
  };

  const list = () => {
    const orig = new Set(st.info.original_ids), tk = st.info.takes, n = st.info.contexts.length, s = slot(), ps = roster();
    const full = ps.filter(p => (tk[p.id] || []).length >= n).length;
    $('#ttl').innerHTML = (s ? `<button class="cm-pl ${sel === 'team' ? 'on' : ''}" data-id="team">
        <span class="nm" title="the city and team name calls"><b>Team calls</b></span>
        ${s.changed ? `<span class="tag bad" title="the game's calls say ${h(s.orig_city)} ${h(s.orig_name)}">renamed</span>` : ''}
        ${s.takes.length ? `<span class="tag cus">${s.takes.length}/${st.tinfo.contexts.length}</span>` : ''}</button>` : '') +
      `<div class="muted" style="font-size:12px;padding:6px 6px 2px">Players · ${full} of ${ps.length} have every call</div>` +
      ps.map(p => `<button class="cm-pl ${p.id === sel ? 'on' : ''}" data-id="${p.id}">
        <span class="nm">${h(p.first)} ${h(p.last)}</span><span class="muted">${POS[p.position]}</span>
        ${orig.has(p.id) ? '<span class="tag" title="the announcer recorded his name">orig</span>' : ''}
        ${tk[p.id] ? `<span class="tag cus" title="new takes in this mod">${tk[p.id].length}/${n}</span>` : ''}</button>`).join('');
    body.querySelectorAll('#ttl .cm-pl').forEach(b => b.onclick = () => { sel = b.dataset.id === 'team' ? 'team' : +b.dataset.id; list(); show(); });
  };

  const bar = () => {
    const f = st.info.fish;
    if (!f.connected) {          // no Fish Audio: the uploads on each call are the way
      $('#ttb').innerHTML = `<b>This team's calls</b> <span class="muted">— ${!state.mod ? 'choose or create a mod first (top right): calls are saved in it.'
        : 'upload your own recording on each call (pick the team or a player on the left). A Fish Audio voice model can make them instead: set it up on the <a href="#commentator">Commentator</a> page.'}</span>`;
      body.querySelectorAll('#ttb a[href="#commentator"]').forEach(x => x.onclick = e => {
        e.preventDefault(); document.querySelector('header nav button[data-tab="commentator"]')?.click(); });
      return;
    }
    $('#ttb').innerHTML = `<b>This team's calls</b> <span class="muted">— ${!state.mod ? 'choose or create a mod first (top right): calls are saved in it.'
        : !f.connected || !f.model_id ? 'set up your Fish Audio key and voice model on the <a href="#commentator">Commentator</a> page first.'
        : 'voice: ' + h(f.model_title || f.model_id) + ' · pace ' + f.pace + ' (settings on the <a href="#commentator">Commentator</a> page)'}</span>
      <div class="bar" style="margin:8px 0 0">
        <label title="players the announcer recorded already have his calls in the game"><input id="ttskip" type="checkbox" checked> Skip players the announcer calls</label>
        <button class="primary" id="ttgo" ${canGen() ? '' : 'disabled'}>Make the missing calls</button>
        <button id="ttstop" hidden>Stop</button><span class="status" id="ttst"></span></div>
      <div class="cm-prog" hidden><div></div></div>`;
    $('#ttgo').onclick = async () => {
      const m = missing($('#ttskip').checked);
      if (!m.calls) { $('#ttst').textContent = 'Every call is made already.'; return; }
      if (!confirm(`Make ${m.calls} missing call(s) for ${m.ps.length} player(s)${m.team ? ' and the team' : ''} (up to ${m.calls} Fish Audio calls on your account)?`)) return;
      const items = [...(m.team ? [{ kind: 'team', id: m.team.id, first: m.team.city, last: m.team.name }] : []),
        ...m.ps.map(p => ({ id: p.id, first: p.first, last: p.last }))];
      try { await api('/api/commentator/batch', { mod: state.mod, players: items }); watch(); }
      catch (e) { $('#ttst').textContent = e.message; }
    };
    $('#ttstop').onclick = () => api('/api/commentator/batch', { stop: true });
    body.querySelectorAll('#ttb a[href="#commentator"]').forEach(x => x.onclick = e => {    // to the Commentator page, as its nav button does
      e.preventDefault(); document.querySelector('header nav button[data-tab="commentator"]')?.click(); });
    const m = state.mod && missing(true);
    if (m) $('#ttst').textContent = m.calls ? `${m.calls} call(s) missing` : 'Every call is made';
  };

  const watch = async () => {
    const b = await api('/api/commentator/batch');
    if (!alive || !$('#ttst') || !$('#ttgo') || !b.total && !b.running) return;
    $('.cm-prog').hidden = false; $('.cm-prog div').style.width = (b.total ? Math.round((b.done + b.failed) * 100 / b.total) : 100) + '%';
    $('#ttgo').disabled = b.running || !canGen(); $('#ttstop').hidden = !b.running;
    $('#ttst').textContent = (b.running ? `${b.done + b.failed} / ${b.total} · ${b.current}` : b.finished ? `Done: ${b.done} made` : '') +
      (b.failed ? ` · ${b.failed} failed (last: ${b.errors[b.errors.length - 1]})` : '');
    if (b.running) { clearTimeout(poll); poll = setTimeout(async () => { await watch(); }, 1500); st.ttRun = true; }
    else if (st.ttRun) { st.ttRun = false; await load(); if (alive) { list(); show(); } }
  };

  const show = () => {
    const box = $('#ttp');
    if (sel === 'team') {
      if (!st.tinfo) { box.innerHTML = '<div class="card muted">Choose or create a mod first (top right).</div>'; return; }
      return renderTeam(box, ctx.team, list);
    }
    return renderPlayer(box, sel, list);
  };

  const draw = async () => {
    $('#ttp').innerHTML = '<div class="card muted">Loading…</div>';
    await load(); if (!alive) return;
    if (!st.tinfo) sel = roster()[0]?.id ?? 'team';
    list(); bar(); show(); watch();
  };
  draw();
  return { refresh: draw, destroy() { alive = false; clearTimeout(poll); if (audio) audio.pause(); st.ab = false; } };
}
