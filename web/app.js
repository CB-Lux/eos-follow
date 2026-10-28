'use strict';

// Eos Follow web UI. Talks to the bridge: /events (Server-Sent Events) for live state,
// /api/* for data and edits. See docs/api.md.

const $ = (id) => document.getElementById(id);
const esc = (s) => String(s ?? '').replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
const SPOTS = 10;
const ACTIONS = [['in', 'IN'], ['out', 'OUT'], ['change', 'CHANGE'], ['note', 'NOTE']];

const prefs = {
  get(k, d) { try { const v = localStorage.getItem('eosfollow.' + k); return v === null ? d : JSON.parse(v); } catch { return d; } },
  set(k, v) { try { localStorage.setItem('eosfollow.' + k, JSON.stringify(v)); } catch { /* private mode */ } },
};

const S = {
  live: null,
  levels: {},
  cues: [],
  list: 1,
  notes: { spots: [], cues: {} },
  config: null,
  loaded: { cues: 0, notes: 0, config: 0 },
  view: 'show',
  follow: true,
  lastActiveKey: null,
  spot: prefs.get('spot', 0),          // 0-based, -1 = overview
  edit: { key: null, spot: 0, draft: null, dirty: false, meta: null },
  setupDirty: false,
};

// ---- Helpers ---------------------------------------------------------------

async function api(method, path, body) {
  const res = await fetch(path, {
    method,
    headers: body !== undefined ? { 'Content-Type': 'application/json' } : {},
    body: body !== undefined ? (typeof body === 'string' ? body : JSON.stringify(body)) : undefined,
  });
  const data = await res.json().catch(() => ({}));
  if (!res.ok) throw new Error(data.error || res.statusText);
  return data;
}

let toastTimer;
function toast(msg, isError = false) {
  const t = $('toast');
  t.textContent = msg;
  t.classList.toggle('error', isError);
  t.classList.remove('hidden');
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => t.classList.add('hidden'), 3000);
}

function cueByKey(key) { return S.cues.find((c) => c.key === key); }
function spotInfo(i) { return S.notes.spots[i] || { name: `Follow ${i + 1}`, op: '', color: '#94a3b8' }; }
function stepsFor(key, spot) {
  const e = key && S.notes.cues[key];
  return (e && e.steps && e.steps[String(spot + 1)]) || [];
}
function spotsWithNotes(key) {
  const e = S.notes.cues[key];
  if (!e || !e.steps) return [];
  return Object.keys(e.steps).map((k) => Number(k) - 1).filter((i) => e.steps[i + 1] && e.steps[i + 1].length);
}
function cueTitle(key, fallbackNumber) {
  const c = cueByKey(key);
  const n = S.notes.cues[key];
  const number = c ? c.number : (n && n.number) || fallbackNumber || '?';
  const label = c ? c.label : (n && n.label) || '';
  return { number, label };
}
function actionLabel(a) { return (ACTIONS.find((x) => x[0] === a) || ['note', 'NOTE'])[1]; }
function stepMain(s) { return s.target || s.text || actionLabel(s.action); }
function stepMeta(s) {
  return [s.size && `size ${s.size}`, s.color && `color ${s.color}`, s.intensity && `@ ${s.intensity}`, s.target && s.text]
    .filter(Boolean).join(' · ');
}
function addrToText(a) { return a > 0 ? `${Math.floor((a - 1) / 512) + 1}/${((a - 1) % 512) + 1}` : ''; }
function textToAddr(t) {
  t = String(t || '').trim();
  if (!t) return 0;
  const m = t.match(/^(\d+)\s*\/\s*(\d+)$/);
  if (m) return (Number(m[1]) - 1) * 512 + Number(m[2]);
  return Number(t) > 0 ? Math.floor(Number(t)) : 0;
}
function parseChannelList(text) {
  const out = new Set();
  String(text).toLowerCase().replace(/thru/g, '-').replace(/\s*-\s*/g, '-').split(/[,;\s]+/).forEach((tok) => {
    const b = tok.split('-');
    if (b.length === 2 && +b[0] > 0 && +b[1] > 0) {
      const lo = Math.min(+b[0], +b[1]), hi = Math.max(+b[0], +b[1]);
      if (hi - lo <= 200) for (let i = lo; i <= hi; i++) out.add(i);
    } else if (b.length === 1 && +b[0] > 0) out.add(+b[0]);
  });
  return [...out].sort((a, b) => a - b);
}

// ---- Data ------------------------------------------------------------------

async function loadCues() {
  const j = await api('GET', '/api/cues');
  S.cues = j.cues || [];
  S.list = j.list;
  renderCueList();
  renderFollow();
  renderEdit();
}

async function loadNotes() {
  S.notes = await api('GET', '/api/notes');
  if (!S.edit.dirty) S.edit.draft = null;
  renderSpotSelect();
  renderCueList();
  renderFollow();
  renderEdit();
}

async function loadConfig() {
  S.config = await api('GET', '/api/config');
  renderChannels();
  if (S.view === 'setup' && !S.setupDirty) renderSetup();
}

function syncVersions(v) {
  if (!v) return;
  const tasks = [['cues', loadCues], ['notes', loadNotes], ['config', loadConfig]];
  for (const [name, load] of tasks) {
    if (v[name] !== S.loaded[name]) {
      S.loaded[name] = v[name];
      load().catch((e) => toast(`Loading ${name} failed: ${e.message}`, true));
    }
  }
}

function connectEvents() {
  const es = new EventSource('/events');
  es.addEventListener('live', (e) => onLive(JSON.parse(e.data)));
  es.addEventListener('levels', (e) => { S.levels = JSON.parse(e.data); renderLevels(); });
  es.addEventListener('cues', (e) => syncVersions({ ...S.loaded, cues: JSON.parse(e.data).version }));
  es.addEventListener('notes', (e) => syncVersions({ ...S.loaded, notes: JSON.parse(e.data).version }));
  es.addEventListener('config', (e) => syncVersions({ ...S.loaded, config: JSON.parse(e.data).version }));
  es.onerror = () => renderStatus(true);
}

function onLive(live) {
  S.live = live;
  syncVersions(live.versions);
  renderStatus(false);
  renderLiveCue();
  renderFollow();
}

// ---- Status bar ------------------------------------------------------------

function renderStatus(bridgeLost) {
  const dot = $('eosDot');
  const l = S.live;
  let cls = 'offline', text = 'Bridge offline';
  if (!bridgeLost && l) {
    cls = l.eos === 'connected' ? 'connected' : l.eos === 'connecting' ? 'connecting' : 'offline';
    text = l.eos === 'connected' ? 'Eos online' : l.eos === 'connecting' ? 'Connecting to Eos…' : 'Set the console IP in Setup';
  }
  dot.className = 'dot ' + cls;
  $('eosText').textContent = text;
  $('showName').textContent = (l && l.show) || 'Eos Follow';
}

// ---- Show view -------------------------------------------------------------

function renderCueList() {
  $('listTitle').textContent = `Cue List ${S.list}`;
  $('cueCount').textContent = S.cues.length ? `${S.cues.length} cues` : '';
  const empty = $('cueEmpty');
  if (!S.cues.length) {
    $('cueList').innerHTML = '';
    empty.textContent = S.live && S.live.loading ? 'Loading cues…' : S.live && S.live.eos === 'connected' ? 'No cues in this list.' : 'Waiting for Eos…';
    empty.classList.remove('hidden');
    return;
  }
  empty.classList.add('hidden');
  $('cueList').innerHTML = S.cues.map((c) => {
    const fs = spotsWithNotes(c.key).length;
    const sub = [c.scene, c.notes].filter(Boolean).join(' · ');
    return `<li class="cue" data-key="${esc(c.key)}">
      <div class="num">${esc(c.number)}${c.part ? `<small> P${c.part}</small>` : ''}</div>
      <div class="body"><div class="label">${esc(c.label) || '&nbsp;'}</div>${sub ? `<div class="sub">${esc(sub)}</div>` : ''}</div>
      <div class="times"><span>↑${esc(c.up)} ↓${esc(c.down)}</span><span class="badges">
        ${c.delay ? `<span class="badge d">D ${esc(c.delay)}</span>` : ''}
        ${c.follow ? `<span class="badge f">F ${esc(c.follow)}</span>` : ''}
        ${c.hang ? `<span class="badge h">H ${esc(c.hang)}</span>` : ''}
        ${c.mark ? '<span class="badge m">M</span>' : ''}
        ${fs ? `<span class="badge fs" title="Follow spots with notes">FS ${fs}</span>` : ''}
      </span></div></li>`;
  }).join('');
  S.lastActiveKey = null;
  renderLiveCue();
}

function renderLiveCue() {
  const l = S.live;
  if (!l) return;
  $('activeText').textContent = l.activeText ? '▶ ' + l.activeText : '';
  $('pendingText').textContent = l.pendingText ? 'Next ' + l.pendingText : '';
  const activeKey = l.active && l.active.key;
  const pendingKey = l.pending && l.pending.key;
  for (const li of $('cueList').children) {
    const key = li.dataset.key;
    li.classList.toggle('active', key === activeKey);
    li.classList.toggle('pending', key === pendingKey);
    let bar = li.querySelector('.bar');
    if (key === activeKey) {
      if (!bar) { bar = document.createElement('div'); bar.className = 'bar'; li.appendChild(bar); }
      bar.style.width = `${Math.round((l.active.progress || 0) * 100)}%`;
    } else if (bar) bar.remove();
  }
  if (activeKey !== S.lastActiveKey) {
    S.lastActiveKey = activeKey;
    scrollToActive();
  }
  $('followBtn').classList.toggle('hidden', S.follow || !activeKey || S.view !== 'show');
}

function scrollToActive() {
  if (!S.follow || S.view !== 'show') return;
  const el = $('cueList').querySelector('.cue.active');
  if (el) el.scrollIntoView({ block: 'center', behavior: 'smooth' });
}

function pauseFollow() {
  if (S.view === 'show' && S.follow) {
    S.follow = false;
    renderLiveCue();
  }
}

function renderChannels() {
  const chans = (S.config && S.config.channels) || [];
  $('chanPane').classList.toggle('hidden', !chans.length);
  $('chanGrid').innerHTML = chans.map((c) => `
    <div class="tile" data-ch="${c.channel}">
      <div class="fill" style="height:0%"></div>
      <div class="in"><span class="ch">${c.channel}</span><span class="lvl zero">--</span><span class="lab">${esc(c.label)}</span></div>
    </div>`).join('');
  renderLevels();
}

function renderLevels() {
  let live = 0;
  for (const tile of $('chanGrid').children) {
    const v = S.levels[tile.dataset.ch];
    const lvl = tile.querySelector('.lvl');
    if (v === null || v === undefined) {
      lvl.textContent = '--';
      lvl.classList.add('zero');
      tile.querySelector('.fill').style.height = '0%';
    } else {
      live++;
      lvl.textContent = v >= 100 ? 'FL' : String(v);
      lvl.classList.toggle('zero', v === 0);
      tile.querySelector('.fill').style.height = `${v}%`;
    }
  }
  $('sacnState').textContent = $('chanGrid').children.length && !live ? 'no sACN' : '';
}

// ---- Follow view -----------------------------------------------------------

function renderSpotSelect() {
  const sel = $('spotSelect');
  const opts = [`<option value="-1">Overview – all spots</option>`];
  for (let i = 0; i < SPOTS; i++) {
    const s = spotInfo(i);
    opts.push(`<option value="${i}">${esc(s.name)}${s.op ? ' – ' + esc(s.op) : ''}</option>`);
  }
  sel.innerHTML = opts.join('');
  sel.value = String(S.spot);
}

function stepsHtml(steps, current, compact) {
  return `<ol class="steps">${steps.map((s, i) => `
    <li class="step ${current === undefined ? '' : i < current ? 'done' : i === current ? 'current' : ''}">
      <span class="act ${esc(s.action)}">${actionLabel(s.action)}</span>
      <div class="what"><div class="main">${esc(stepMain(s))}</div>${!compact && stepMeta(s) ? `<div class="meta">${esc(stepMeta(s))}</div>` : ''}</div>
    </li>`).join('')}</ol>`;
}

function renderFollow() {
  if (S.view !== 'follow') return;
  const l = S.live || {};
  const activeKey = l.active && l.active.key;
  const pendingKey = l.pending && l.pending.key;
  const panel = $('followPanel');

  if (S.spot < 0) {
    panel.innerHTML = `<div class="overview">${Array.from({ length: SPOTS }, (_, i) => {
      const s = spotInfo(i);
      const st = (l.spots && l.spots[i]) || { step: 0, on: false };
      const steps = stepsFor(activeKey, i);
      const cur = steps[st.step];
      const next = stepsFor(pendingKey, i)[0];
      return `<div class="ov">
        <div class="top"><span class="spot-chip" style="background:${esc(s.color)}"></span>${esc(s.name)}
          <span class="onoff ${st.on ? 'on' : 'off'}" style="margin-left:auto">${st.on ? 'ON' : 'OFF'}</span></div>
        ${s.op ? `<div class="muted">${esc(s.op)}</div>` : ''}
        <div>${cur ? `<span class="act ${esc(cur.action)}" style="padding:2px 6px;border-radius:4px;font:700 12px var(--mono)">${actionLabel(cur.action)}</span> ${esc(stepMain(cur))} <span class="muted">(${st.step + 1}/${steps.length})</span>` : '<span class="muted">No action in this cue</span>'}</div>
        ${next ? `<div class="muted">Standby: ${actionLabel(next.action)} ${esc(stepMain(next))}</div>` : ''}
      </div>`;
    }).join('')}</div>`;
    return;
  }

  const spot = S.spot;
  const s = spotInfo(spot);
  const st = (l.spots && l.spots[spot]) || { step: 0, on: false };
  const steps = stepsFor(activeKey, spot);
  const now = activeKey ? cueTitle(activeKey, l.active.number) : null;
  const nextSteps = stepsFor(pendingKey, spot);
  const next = pendingKey ? cueTitle(pendingKey, l.pending.number) : null;

  panel.innerHTML = `
    <div class="spot-head">
      <span class="spot-chip" style="background:${esc(s.color)}"></span>
      <span class="spot-name">${esc(s.name)}</span>${s.op ? `<span class="muted">${esc(s.op)}</span>` : ''}
      <span class="onoff ${st.on ? 'on' : 'off'}">${st.on ? 'ON' : 'OFF'}</span>
    </div>
    <div class="cue-card">
      <h2>Now</h2>
      ${now ? `<div class="cue-title"><span class="mono">Cue ${esc(now.number)}</span><span>${esc(now.label)}</span></div>
        <div class="progress"><div style="width:${Math.round((l.active.progress || 0) * 100)}%"></div></div>`
      : '<div class="cue-title muted">No active cue</div>'}
      ${steps.length ? stepsHtml(steps, st.step) : `<p class="muted">No action for ${esc(s.name)} in this cue – spot stays ${st.on ? 'ON' : 'OFF'}.</p>`}
    </div>
    ${steps.length > 1 ? `<div class="follow-actions">
      <button class="btn small" id="prevStep" ${st.step === 0 ? 'disabled' : ''}>◀ Back</button>
      <button class="btn primary next" id="nextStep" ${st.step >= steps.length - 1 ? 'disabled' : ''}>Next step ▶</button>
    </div>` : ''}
    <div class="cue-card standby">
      <h2>Standby</h2>
      ${next ? `<div class="cue-title"><span class="mono">Cue ${esc(next.number)}</span><span>${esc(next.label)}</span></div>
        ${nextSteps.length ? stepsHtml(nextSteps, undefined, true) : `<p class="muted">No action in the next cue.</p>`}`
      : '<div class="cue-title muted">No next cue</div>'}
    </div>`;
  const nb = $('nextStep'), pb = $('prevStep');
  if (nb) nb.onclick = () => stepCmd('next');
  if (pb) pb.onclick = () => stepCmd('prev');
}

function stepCmd(dir) {
  if (S.spot < 0) return;
  api('POST', `/api/spot/${dir}?spot=${S.spot + 1}`).catch((e) => toast(e.message, true));
}

// Screen wake lock; the browser drops it when the page is hidden, so it is re-acquired on return.
let wakeLock = null;
let wantWake = false;
async function acquireWake() {
  if (!('wakeLock' in navigator)) {
    toast('This browser cannot keep the screen on – change the auto-lock setting instead.', true);
    wantWake = false;
    return;
  }
  try {
    wakeLock = await navigator.wakeLock.request('screen');
    wakeLock.addEventListener('release', () => { wakeLock = null; updateWakeBtn(); });
  } catch (e) {
    toast(e.message, true);
  }
}
async function toggleWake() {
  wantWake = !wantWake;
  if (wantWake) await acquireWake();
  else if (wakeLock) await wakeLock.release();
  updateWakeBtn();
}
function updateWakeBtn() { $('wakeBtn').textContent = wantWake && wakeLock ? 'Screen stays on ✓' : 'Keep screen on'; }

// ---- Edit view -------------------------------------------------------------

function editEntries() {
  const known = new Set(S.cues.map((c) => c.key));
  const orphans = Object.keys(S.notes.cues || {}).filter((k) => !known.has(k));
  return { orphans };
}

function renderEdit() {
  if (S.view !== 'edit') return;
  const activeKey = S.live && S.live.active && S.live.active.key;
  if (!S.edit.key) S.edit.key = activeKey || (S.cues[0] && S.cues[0].key) || null;
  const { orphans } = editEntries();

  const cueButton = (key, number, label) => {
    const dots = spotsWithNotes(key).map((i) => `<span class="spot-chip" style="width:10px;height:10px;background:${esc(spotInfo(i).color)}"></span>`).join('');
    return `<button class="cue ${key === S.edit.key ? 'selected' : ''} ${key === activeKey ? 'active' : ''}" data-key="${esc(key)}">
      <span class="num">${esc(number)}</span><span class="body"><span class="label">${esc(label) || '&nbsp;'}</span></span>
      <span class="badges">${dots}</span></button>`;
  };
  $('editCues').innerHTML = `
    <div class="pane-head" style="top:0"><div class="row"><span class="pane-title">Cue List ${S.list}</span>
      <button class="btn small" id="editGoActive" ${activeKey ? '' : 'disabled'}>Active cue</button></div></div>
    ${S.cues.map((c) => cueButton(c.key, c.number, c.label)).join('') || '<div class="empty">No cues loaded yet.</div>'}
    ${orphans.length ? `<div class="pane-head" style="top:0"><span class="muted">Notes for cues not in this list</span></div>
      ${orphans.map((k) => cueButton(k, S.notes.cues[k].number || '?', S.notes.cues[k].label)).join('')}` : ''}`;
  $('editCues').querySelectorAll('button.cue').forEach((b) => { b.onclick = () => selectEdit(b.dataset.key, S.edit.spot); });
  const ga = $('editGoActive');
  if (ga) ga.onclick = () => selectEdit(activeKey, S.edit.spot);
  renderEditMain();
}

function renderEditMain() {
  const main = $('editMain');
  const key = S.edit.key;
  if (!key) {
    main.innerHTML = '<div class="empty">Select a cue on the left.</div>';
    return;
  }
  if (!S.edit.draft) S.edit.draft = JSON.parse(JSON.stringify(stepsFor(key, S.edit.spot)));
  const t = cueTitle(key);
  const tabs = Array.from({ length: SPOTS }, (_, i) => {
    const n = i === S.edit.spot ? S.edit.draft.length : stepsFor(key, i).length;
    return `<button role="tab" aria-selected="${i === S.edit.spot}" data-spot="${i}">
      <span class="spot-chip" style="background:${esc(spotInfo(i).color)}"></span>${esc(spotInfo(i).name)}
      ${n ? `<span class="count">${n}</span>` : ''}</button>`;
  }).join('');
  const rows = S.edit.draft.map((s, i) => `
    <div class="step-edit" data-i="${i}">
      <div class="field"><label for="a${i}">Action</label><select id="a${i}" data-f="action">
        ${ACTIONS.map(([v, l]) => `<option value="${v}" ${s.action === v ? 'selected' : ''}>${l}</option>`).join('')}</select></div>
      <div class="field"><label for="t${i}">Target / actor</label><input type="text" id="t${i}" data-f="target" value="${esc(s.target)}" maxlength="200"></div>
      <div class="field"><label for="s${i}">Size</label><input type="text" id="s${i}" data-f="size" value="${esc(s.size)}" maxlength="200"></div>
      <div class="field"><label for="c${i}">Color / frame</label><input type="text" id="c${i}" data-f="color" value="${esc(s.color)}" maxlength="200"></div>
      <div class="field"><label for="n${i}">Intensity</label><input type="text" id="n${i}" data-f="intensity" value="${esc(s.intensity)}" maxlength="200"></div>
      <div class="field text"><label for="x${i}">Note</label><input type="text" id="x${i}" data-f="text" value="${esc(s.text)}" maxlength="200"></div>
      <div class="tools">
        <button class="icon-btn" data-op="up" aria-label="Move step up" ${i === 0 ? 'disabled' : ''}>↑</button>
        <button class="icon-btn" data-op="down" aria-label="Move step down" ${i === S.edit.draft.length - 1 ? 'disabled' : ''}>↓</button>
        <button class="icon-btn" data-op="del" aria-label="Delete step">✕</button>
      </div>
    </div>`).join('');

  main.innerHTML = `
    <div class="cue-title"><span class="mono">Cue ${esc(t.number)}</span><span>${esc(t.label)}</span></div>
    <div class="spot-tabs" role="tablist" aria-label="Follow spot">${tabs}</div>
    ${rows || `<p class="muted">No steps for ${esc(spotInfo(S.edit.spot).name)} in this cue yet.</p>`}
    <div class="edit-bar">
      ${ACTIONS.map(([v, l]) => `<button class="btn small" data-add="${v}">+ ${l}</button>`).join('')}
    </div>
    <div class="edit-bar">
      <button class="btn primary" id="saveSteps" ${S.edit.dirty ? '' : 'disabled'}>Save</button>
      <button class="btn" id="revertSteps" ${S.edit.dirty ? '' : 'disabled'}>Revert</button>
      ${S.edit.dirty ? '<span class="unsaved">Unsaved changes – saved automatically when you switch cue or spot</span>' : ''}
    </div>`;

  main.querySelectorAll('.spot-tabs button').forEach((b) => { b.onclick = () => selectEdit(S.edit.key, Number(b.dataset.spot)); });
  main.querySelectorAll('[data-add]').forEach((b) => {
    b.onclick = () => {
      S.edit.draft.push({ action: b.dataset.add });
      markDirty(true);
      const last = main.querySelectorAll('.step-edit');
      const input = last.length && last[last.length - 1].querySelector('[data-f="target"]');
      if (input) input.focus();
    };
  });
  main.querySelectorAll('.step-edit').forEach((row) => {
    const i = Number(row.dataset.i);
    row.querySelectorAll('[data-f]').forEach((inp) => {
      inp.addEventListener(inp.tagName === 'SELECT' ? 'change' : 'input', () => {
        S.edit.draft[i][inp.dataset.f] = inp.value;
        markDirty(false);
      });
    });
    row.querySelectorAll('[data-op]').forEach((b) => {
      b.onclick = () => {
        const d = S.edit.draft;
        if (b.dataset.op === 'del') d.splice(i, 1);
        if (b.dataset.op === 'up') [d[i - 1], d[i]] = [d[i], d[i - 1]];
        if (b.dataset.op === 'down') [d[i + 1], d[i]] = [d[i], d[i + 1]];
        markDirty(true);
      };
    });
  });
  $('saveSteps').onclick = () => saveDraft().catch((e) => toast(e.message, true));
  $('revertSteps').onclick = () => { S.edit.draft = null; S.edit.dirty = false; renderEditMain(); };
}

function markDirty(rerender) {
  const was = S.edit.dirty;
  S.edit.dirty = true;
  if (rerender || !was) renderEditMain();
  if (!rerender && !was) {
    // keep focus where the user was typing
    const active = document.activeElement;
    if (active && active.id) setTimeout(() => { const el = $(active.id); if (el) { el.focus(); const v = el.value; if (el.setSelectionRange && el.type === 'text') el.setSelectionRange(v.length, v.length); } }, 0);
  }
}

async function saveDraft() {
  if (!S.edit.dirty || !S.edit.key) return;
  const key = S.edit.key;
  const c = cueByKey(key);
  const n = S.notes.cues[key];
  const body = {
    list: c ? S.list : (n && n.list) || S.list,
    number: c ? c.number : (n && n.number) || '',
    label: c ? c.label : (n && n.label) || '',
    steps: S.edit.draft.map((s) => Object.fromEntries(Object.entries(s).filter(([, v]) => v !== '' && v !== undefined))),
  };
  await api('PUT', `/api/notes/cue?key=${encodeURIComponent(key)}&spot=${S.edit.spot + 1}`, body);
  // Update locally so the UI is right before the notes event arrives.
  S.notes.cues[key] = S.notes.cues[key] || { list: body.list, number: body.number, label: body.label, steps: {} };
  S.notes.cues[key].steps = S.notes.cues[key].steps || {};
  S.notes.cues[key].steps[String(S.edit.spot + 1)] = body.steps;
  S.edit.dirty = false;
  toast('Saved');
  renderEdit();
}

async function selectEdit(key, spot) {
  if (S.edit.dirty) {
    try { await saveDraft(); } catch (e) { toast(`Not saved: ${e.message}`, true); return; }
  }
  S.edit.key = key;
  S.edit.spot = spot;
  S.edit.draft = null;
  S.edit.dirty = false;
  renderEdit();
}

// ---- Setup view ------------------------------------------------------------

function renderSetup() {
  const c = S.config;
  if (!c) { $('setup').innerHTML = '<div class="empty">Loading…</div>'; return; }
  S.setupDirty = false;
  const chanRows = (c.channels || []).map((ch, i) => `
    <div class="chan-row" data-i="${i}">
      <div class="field"><label for="cc${i}">Channel</label><input type="number" id="cc${i}" data-f="channel" value="${ch.channel}" min="1"></div>
      <div class="field"><label for="cl${i}">Label</label><input type="text" id="cl${i}" data-f="label" value="${esc(ch.label)}" maxlength="40"></div>
      <div class="field"><label for="ca${i}">Address</label><input type="text" id="ca${i}" data-f="address" value="${addrToText(ch.address)}" placeholder="2/1"></div>
      <label class="check"><input type="checkbox" data-f="wide" ${ch.wide ? 'checked' : ''}> 16-bit</label>
      <button class="icon-btn" data-del="${i}" aria-label="Remove channel ${ch.channel}">✕</button>
    </div>`).join('');
  const spotRows = Array.from({ length: SPOTS }, (_, i) => {
    const s = spotInfo(i);
    return `<div class="spot-row" data-i="${i}">
      <span class="mono muted" style="align-self:center">${i + 1}</span>
      <div class="field"><label for="sn${i}">Name</label><input type="text" id="sn${i}" data-f="name" value="${esc(s.name)}" maxlength="40"></div>
      <div class="field op"><label for="so${i}">Operator</label><input type="text" id="so${i}" data-f="op" value="${esc(s.op)}" maxlength="40"></div>
      <div class="field"><label for="sc${i}">Color</label><input type="color" id="sc${i}" data-f="color" value="${esc(s.color)}"></div>
    </div>`;
  }).join('');

  $('setup').innerHTML = `
    <div class="section">
      <h2>Console</h2>
      <p>On Eos: Setup › System › Show Control › OSC – enable OSC TCP, format 1.1 (port 3037). The bridge only <b>asks</b> Eos questions (get / subscribe / ping); it never sends commands.</p>
      <div class="grid2">
        <div class="field"><label for="eosIp">Eos IP address</label><input type="text" id="eosIp" value="${esc(c.eosIp)}" placeholder="10.101.100.101" inputmode="decimal"></div>
        <div class="field"><label for="cueListNum">Cue list (0 = follow active list)</label><input type="number" id="cueListNum" value="${c.cueList}" min="0"></div>
      </div>
    </div>
    <div class="section">
      <h2>Bridge network</h2>
      <p>Takes effect after the bridge restarts (unplug / replug power). Without DHCP or if DHCP fails, the static address is used.</p>
      <label class="check"><input type="checkbox" id="dhcp" ${c.dhcp ? 'checked' : ''}> Use DHCP</label>
      <div class="grid2">
        <div class="field"><label for="ip">Static IP</label><input type="text" id="ip" value="${esc(c.ip)}" inputmode="decimal"></div>
        <div class="field"><label for="mask">Subnet mask</label><input type="text" id="mask" value="${esc(c.mask)}" inputmode="decimal"></div>
        <div class="field"><label for="gw">Gateway</label><input type="text" id="gw" value="${esc(c.gateway)}" inputmode="decimal"></div>
      </div>
    </div>
    <div class="section">
      <h2>Channels</h2>
      <p>Levels are read passively from sACN. The address is the channel's intensity (universe/address, e.g. 2/1). "Fetch from Eos" fills addresses from the patch.</p>
      <div class="edit-bar">
        <div class="field" style="flex:1 1 200px"><label for="addChans">Add channels</label><input type="text" id="addChans" placeholder="1-10, 21, 50 thru 55"></div>
        <button class="btn" id="addChansBtn" style="align-self:end">Add</button>
        <button class="btn" id="fetchPatch" style="align-self:end">Fetch addresses from Eos</button>
      </div>
      <div id="chanRows" style="display:flex;flex-direction:column;gap:8px">${chanRows || '<p>No channels yet.</p>'}</div>
    </div>
    <div class="edit-bar"><button class="btn primary" id="saveConfig">Save settings</button></div>
    <div class="section">
      <h2>Follow spots</h2>
      <div style="display:flex;flex-direction:column;gap:8px">${spotRows}</div>
      <div class="edit-bar"><button class="btn primary" id="saveSpots">Save follow spots</button></div>
    </div>
    <div class="section">
      <h2>Backup</h2>
      <p>Notes are stored on the bridge's SD card, one file per Eos show. Download a copy before each show.</p>
      <div class="edit-bar">
        <a class="btn" href="/api/backup" download>Download notes</a>
        <label class="btn" for="restoreFile">Restore from file…</label>
        <input type="file" id="restoreFile" accept="application/json,.json" class="hidden">
      </div>
    </div>
    <div class="section">
      <h2>Status</h2>
      <dl class="kv" id="statusList"><dt>Loading</dt><dd>…</dd></dl>
    </div>`;

  $('setup').querySelectorAll('input').forEach((i) => i.addEventListener('input', () => { S.setupDirty = true; }));
  $('addChansBtn').onclick = () => {
    const cfg = readSetup();
    const have = new Set(cfg.channels.map((x) => x.channel));
    parseChannelList($('addChans').value).forEach((n) => { if (!have.has(n)) cfg.channels.push({ channel: n, label: '', address: 0, wide: false }); });
    cfg.channels.sort((a, b) => a.channel - b.channel);
    S.config = cfg;
    renderSetup();
    S.setupDirty = true;
  };
  $('chanRows').querySelectorAll('[data-del]').forEach((b) => {
    b.onclick = () => { const cfg = readSetup(); cfg.channels.splice(Number(b.dataset.del), 1); S.config = cfg; renderSetup(); S.setupDirty = true; };
  });
  $('saveConfig').onclick = async () => {
    try {
      const r = await api('PUT', '/api/config', readSetup());
      S.setupDirty = false;
      toast(r.rebootRequired ? 'Saved – restart the bridge for the network change' : 'Settings saved');
    } catch (e) { toast(e.message, true); }
  };
  $('fetchPatch').onclick = async () => {
    try {
      if (S.setupDirty) await api('PUT', '/api/config', readSetup());
      const r = await api('POST', '/api/patch/fetch');
      S.setupDirty = false;
      toast(`Asked Eos for ${r.requested} channels`);
    } catch (e) { toast(e.message, true); }
  };
  $('saveSpots').onclick = async () => {
    const spots = [...$('setup').querySelectorAll('.spot-row')].map((row) => ({
      name: row.querySelector('[data-f="name"]').value,
      op: row.querySelector('[data-f="op"]').value,
      color: row.querySelector('[data-f="color"]').value,
    }));
    try { await api('PUT', '/api/spots', spots); toast('Follow spots saved'); } catch (e) { toast(e.message, true); }
  };
  $('restoreFile').onchange = async (e) => {
    const file = e.target.files[0];
    if (!file) return;
    if (!confirm('Replace ALL notes of the current show with this file?')) return;
    try { await api('PUT', '/api/backup', await file.text()); toast('Notes restored'); } catch (err) { toast(err.message, true); }
  };
  refreshStatus();
}

function readSetup() {
  const cfg = { ...S.config };
  cfg.eosIp = $('eosIp').value.trim();
  cfg.cueList = Math.max(0, parseInt($('cueListNum').value, 10) || 0);
  cfg.dhcp = $('dhcp').checked;
  cfg.ip = $('ip').value.trim();
  cfg.mask = $('mask').value.trim();
  cfg.gateway = $('gw').value.trim();
  cfg.channels = [...$('chanRows').querySelectorAll('.chan-row')].map((row) => ({
    channel: parseInt(row.querySelector('[data-f="channel"]').value, 10) || 0,
    label: row.querySelector('[data-f="label"]').value,
    address: textToAddr(row.querySelector('[data-f="address"]').value),
    wide: row.querySelector('[data-f="wide"]').checked,
  })).filter((c) => c.channel > 0);
  return cfg;
}

async function refreshStatus() {
  if (S.view !== 'setup' || !$('statusList')) return;
  try {
    const s = await api('GET', '/api/status');
    const up = s.uptime;
    const uptime = `${Math.floor(up / 3600)}h ${Math.floor((up % 3600) / 60)}m`;
    $('statusList').innerHTML = `
      <dt>Firmware</dt><dd>${esc(s.firmware)}</dd>
      <dt>Uptime</dt><dd>${uptime}</dd>
      <dt>Eos</dt><dd>${esc(s.eos)}</dd>
      <dt>Show</dt><dd>${esc(s.show) || '–'}</dd>
      <dt>Queries sent</dt><dd>${s.queriesSent} (read-only)</dd>
      <dt>Refused</dt><dd>${s.queriesRefused}</dd>
      <dt>sACN</dt><dd>${(s.universes || []).map((u) => `U${u.universe} ${u.live ? '✓' : '✗'}`).join('  ') || '–'}</dd>`;
  } catch { /* bridge offline: status bar shows it */ }
}

// ---- Navigation ------------------------------------------------------------

function setView(view, push = true) {
  if (S.view === 'edit' && view !== 'edit' && S.edit.dirty) saveDraft().catch((e) => toast(`Not saved: ${e.message}`, true));
  S.view = view;
  document.querySelectorAll('.tabs button').forEach((b) => b.setAttribute('aria-selected', String(b.dataset.view === view)));
  document.querySelectorAll('.view').forEach((v) => v.classList.toggle('active', v.id === 'view-' + view));
  if (push) history.replaceState(null, '', view === 'follow' ? `#follow/${S.spot < 0 ? 'all' : S.spot + 1}` : '#' + view);
  if (view === 'show') { S.lastActiveKey = null; renderLiveCue(); }
  if (view === 'follow') renderFollow();
  if (view === 'edit') renderEdit();
  if (view === 'setup') renderSetup();
}

function readHash() {
  const [view, arg] = location.hash.replace('#', '').split('/');
  if (view === 'follow' && arg) {
    S.spot = arg === 'all' ? -1 : Math.min(SPOTS, Math.max(1, Number(arg) || 1)) - 1;
    prefs.set('spot', S.spot);
  }
  return ['show', 'follow', 'edit', 'setup'].includes(view) ? view : 'show';
}

document.querySelectorAll('.tabs button').forEach((b) => { b.onclick = () => setView(b.dataset.view); });
$('spotSelect').onchange = (e) => {
  S.spot = Number(e.target.value);
  prefs.set('spot', S.spot);
  setView('follow');
};
$('wakeBtn').onclick = toggleWake;
$('followBtn').onclick = () => { S.follow = true; S.lastActiveKey = null; renderLiveCue(); };
['wheel', 'touchmove'].forEach((ev) => window.addEventListener(ev, pauseFollow, { passive: true }));
document.addEventListener('keydown', (e) => {
  if (S.view !== 'follow' || S.spot < 0 || ['INPUT', 'SELECT', 'TEXTAREA'].includes(document.activeElement.tagName)) return;
  if (e.key === ' ' || e.key === 'ArrowRight' || e.key === 'Enter') { e.preventDefault(); stepCmd('next'); }
  if (e.key === 'ArrowLeft') { e.preventDefault(); stepCmd('prev'); }
});
document.addEventListener('visibilitychange', () => {
  if (document.visibilityState === 'visible' && wantWake && !wakeLock) acquireWake().then(updateWakeBtn);
});
window.addEventListener('beforeunload', (e) => { if (S.edit.dirty) { e.preventDefault(); e.returnValue = ''; } });
setInterval(refreshStatus, 5000);

renderSpotSelect();
setView(readHash(), false);
connectEvents();
