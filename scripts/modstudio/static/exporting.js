// The mod export's panel: bottom right on every page, from the click until it is closed. The export itself is a job
// in the Studio's server (saving.py), so leaving the page, or loading it again, loses nothing.
import { api, h } from './core.js';

const mb = n => n >= 1e9 ? (n / 1e9).toFixed(2) + ' GB' : Math.max(1, Math.round(n / 1e6)) + ' MB';
let box = null, timer = 0;

function panel(title, body, cls = '') {
  if (!box) { box = document.createElement('div'); box.setAttribute('role', 'status'); document.body.append(box); }
  box.className = 'exp ' + cls;
  box.innerHTML = `<b>${h(title)}</b>${body}`;
  const x = box.querySelector('.exp-close');
  if (x) x.onclick = () => { box.remove(); box = null; };
}
const CLOSE = '<button class="exp-close">Close</button>';
const fail = t => panel('The export failed', `<p>${h(t)}</p><div class="exp-btns">${CLOSE}</div>`, 'bad');

function show(j) {
  if (j.state === 'running') {
    const pc = j.total ? Math.min(100, Math.floor(100 * j.done / j.total)) : 0;
    if (!box || !box.querySelector('progress')) {
      panel(`Exporting ${j.name || j.mod + '.hitzmod'}`, '<div class="exp-row"><progress max="100"></progress><span class="exp-pc"></span></div><p class="exp-line"></p><div class="exp-btns"><button class="exp-x">Cancel</button></div>');
      box.querySelector('.exp-x').onclick = ev => { ev.target.disabled = true; api('/api/mod/export_cancel', {}).catch(x => fail(x.message)); };
    }
    box.querySelector('progress').value = pc;
    box.querySelector('.exp-pc').textContent = pc + '%';
    box.querySelector('.exp-line').textContent = j.total ? `${mb(j.done)} of ${mb(j.total)} · ${j.file}` : 'Getting the mod ready…';
    return true;
  }
  if (j.state === 'done') {
    panel('Export finished', `<p><b>${h(j.name)}</b> (${mb(j.size)}) is in<br>${h(j.folder)}</p><div class="exp-btns"><button class="primary exp-show">Show in folder</button>${CLOSE}</div>`, 'ok');
    box.querySelector('.exp-show').onclick = () => api('/api/mod/export_show', {}).catch(x => fail(x.message));
  } else if (j.state === 'cancelled') panel('Export cancelled', `<p>Nothing was saved.</p><div class="exp-btns">${CLOSE}</div>`);
  else if (j.state === 'error') fail(j.error);
  return false;
}

async function poll() {
  try { if (show(await api('/api/mod/export'))) timer = setTimeout(poll, 300); }
  catch (x) { fail('The Studio stopped answering: ' + x.message); }
}

export async function startExport(mod) {
  clearTimeout(timer);
  panel('Exporting…', `<p>Getting ${h(mod)} ready…</p>`);
  try { if (show(await api('/api/mod/export', { mod }))) timer = setTimeout(poll, 150); } catch (x) { fail(x.message); }
}

// the page opened (again) while an export runs: its panel comes back
export async function resumeExport() {
  try { const j = await api('/api/mod/export'); if (j.state === 'running' && show(j)) timer = setTimeout(poll, 300); } catch { /* none */ }
}
