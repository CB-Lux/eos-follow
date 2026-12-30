'use strict';

// Eos Follow web UI. Talks to the bridge: /events (Server-Sent Events) for live state,
// /api/* for data and edits. See docs/api.md.

const $ = (id) => document.getElementById(id);
const esc = (s) => String(s ?? '').replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
const MAX_SPOTS = 10;  // what the bridge stores; the UI shows spotCount()
const REPO_URL = 'https://github.com/CB-Lux/eos-follow';
const SITE_URL = 'https://cb-lux.com';
const CONTACT_EMAIL = 'c.bergerard@cb-lux.com';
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
  showSteps: prefs.get('showSteps', false),  // Show view: follow steps under each cue
  edit: { key: null, spot: 0, draft: null, dirty: false, meta: null, dragging: null, moving: null },
  followSig: '',                      // Follow view: spot|active|pending the list was built for
  followScrolled: '',                 // spot|active it last scrolled to (manual scrolling stays until the next GO)
  setupDirty: false,
  printMode: null,                    // set by the #print/... deep link
  me: { role: 'guest', name: '' },    // who is logged in on this device (from /api/whoami)
  zoomKey: null,                      // Follow: cue shown in the zoom
};

// ---- Helpers ---------------------------------------------------------------

async function api(method, path, body) {
  const headers = body !== undefined ? { 'Content-Type': 'application/json' } : {};
  const token = prefs.get('token', '');
  if (token) headers['X-Eos-Follow-Token'] = token;
  const res = await fetch(path, {
    method,
    headers,
    body: body !== undefined ? (typeof body === 'string' ? body : JSON.stringify(body)) : undefined,
  });
  const data = await res.json().catch(() => ({}));
  if (res.status === 403 && data.error === 'not allowed') throw new Error(t('Not allowed for {user}', { user: whoLabel() }));
  if (!res.ok) throw new Error(data.error || res.statusText);
  return data;
}

// ---- Users and permissions -------------------------------------------------
// Roles: guest (read only), spot (own follow spot), lm (light manager: all spots), admin (everything).

function spotCount() { return (S.live && S.live.spotCount) || MAX_SPOTS; }
function isAdmin() { return S.me.role === 'admin'; }
function isManager() { return S.me.role === 'admin' || S.me.role === 'lm'; }
function loggedIn() { return S.me.role !== 'guest'; }
function mySpot() { return S.me.role === 'spot' ? S.me.spot - 1 : -1; }
function canEditSpot(i) { return isManager() || (S.me.role === 'spot' && mySpot() === i); }
function whoLabel() { return loggedIn() ? (isAdmin() ? `${t('Admin')} (${S.me.name})` : S.me.name) : t('Guest'); }
function users() { return (S.config && S.config.users) || []; }

async function loadMe() {
  const before = `${S.me.role}|${S.me.name}|${S.me.spot}`;
  try { S.me = await api('GET', '/api/whoami'); } catch { S.me = { role: 'guest', name: '' }; }
  if (!loggedIn() && prefs.get('token', '')) prefs.set('token', '');  // token no longer valid (user removed, password changed)
  const changed = !S.meLoaded || before !== `${S.me.role}|${S.me.name}|${S.me.spot}`;
  S.meLoaded = true;
  if (changed && mySpot() >= 0) {  // a new person on this device: open their own spot
    S.spot = mySpot();
    prefs.set('spot', S.spot);
    S.followSig = '';
    if (S.edit.spot !== mySpot() && !S.edit.dirty) {
      S.edit.spot = mySpot();
      S.edit.draft = null;
    }
  }
  if (changed) renderWho();
  else renderSpotSelect();
}

function renderWho() {
  const b = $('whoBtn');
  b.textContent = loggedIn() ? (isAdmin() ? t('Admin') : S.me.name) : t('Log in');
  b.classList.toggle('in', loggedIn());
  document.querySelector('.tabs [data-view="edit"]').classList.toggle('hidden', !loggedIn());
  const want = S.wantView;
  S.wantView = null;
  if (want === 'edit' && loggedIn()) setView('edit', false);
  else if (S.view === 'edit' && !loggedIn()) setView('show');
  else if (S.view) setView(S.view, false);
}

function showLogin() {
  const list = users();
  const spots = list.filter((u) => u.role === 'spot');
  const lms = list.filter((u) => u.role === 'lm');
  const btns = (arr, sub) => arr.map((u) => `<button type="button" class="btn login-user" data-user="${esc(u.name)}">${esc(u.name)}<span class="muted">${sub(u)}</span></button>`).join('');
  showDialog(t('Who are you?'), `
    ${loggedIn() ? `<p>${t('Logged in as {user}.', { user: `<b>${esc(whoLabel())}</b>` })}</p>` : ''}
    ${list.length ? `<div class="login-users">${btns(spots, (u) => `${t('Follow')} ${u.spot}`)}${btns(lms, () => t('Light manager'))}</div>`
      : `<p class="muted">${t('No users yet. The admin adds them in Setup › Users.')}</p>`}
    <h3>${t('Admin')}</h3>
    <div class="grid2">
      <div class="field"><label for="loginName">${t('User name')}</label><input type="text" id="loginName" autocomplete="username" autocapitalize="off" value="${esc((S.config && S.config.adminName) || 'admin')}"></div>
      <div class="field"><label for="loginPass">${t('Password')}</label><input type="password" id="loginPass" autocomplete="current-password"></div>
    </div>
    ${loggedIn() ? `<div class="edit-bar"><button type="button" class="btn" id="logoutBtn">${t('Log out')}</button></div>` : ''}`,
  t('Log in as admin'), async (d) => {
    const r = await api('POST', '/api/login', { admin: d.querySelector('#loginName').value.trim(), password: d.querySelector('#loginPass').value });
    await setToken(r.token);
  });
  const d = document.querySelector('dialog[open]');
  if (!d) return;
  d.querySelectorAll('[data-user]').forEach((b) => {
    b.onclick = async () => {
      try {
        const r = await api('POST', '/api/login', { user: b.dataset.user });
        d.close();
        await setToken(r.token);
      } catch (e) { toast(e.message, true); }
    };
  });
  d.querySelector('#loginPass').addEventListener('keydown', (e) => {
    if (e.key === 'Enter') { e.preventDefault(); d.querySelector('button[value="ok"]').click(); }
  });
  const out = d.querySelector('#logoutBtn');
  if (out) out.onclick = async () => { d.close(); await setToken(''); };
}

async function setToken(token) {
  if (S.edit.dirty) { try { await saveDraft(); } catch { /* keeps the draft */ } }
  prefs.set('token', token);
  await loadMe();
  toast(loggedIn() ? t('Logged in as {user}', { user: whoLabel() }) : t('Logged out'));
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
function spotInfo(i) {
  const s = S.notes.spots[i] || { name: `Follow ${i + 1}`, op: '', color: '#94a3b8' };
  const u = users().find((x) => x.role === 'spot' && x.spot === i + 1);
  return u && !s.op ? { ...s, op: u.name } : s;
}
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
// What a follow spot can be told: who it is on, and its size, colour and intensity.
const SPOT_PROPS = [['target', 'Actor'], ['size', 'Size'], ['color', 'Color / frame'], ['intensity', 'Intensity']];
const SHORT_LABEL = { target: 'Actor', size: 'Size', color: 'Color', intensity: 'Intensity' };
const ALL_DETAILS = { when: true, size: true, color: true, intensity: true, text: true };
// CHANGE: the properties it changes, as [key, label, value] (only filled ones).
function changes(s, d = ALL_DETAILS) {
  return SPOT_PROPS.filter(([k]) => s[k] && (k === 'target' || d[k])).map(([k]) => [k, t(SHORT_LABEL[k]), s[k]]);
}
function stepMain(s) {
  if (s.action === 'change') return changes(s).map(([, l, v]) => `${l} ${v}`).join(' · ') || s.text || actionLabel(s.action);
  return s.target || s.text || actionLabel(s.action);
}
// d: which details to include (print can leave some out); all by default. Empty values are never shown.
function stepMeta(s, d = ALL_DETAILS) {
  if (s.action === 'change') return d.text && changes(s).length && s.text ? s.text : '';
  return [d.size && s.size && `${t('size')} ${s.size}`, d.color && s.color && `${t('color')} ${s.color}`,
    d.intensity && s.intensity && `@ ${s.intensity}`, d.text && s.target && s.text]
    .filter(Boolean).join(' · ');
}
// Main line of a step as HTML: a CHANGE shows only what changes, as highlighted chips.
function stepMainHtml(s, d = ALL_DETAILS) {
  const ch = s.action === 'change' ? changes(s, d) : [];
  if (!ch.length) return esc(stepMain(s));
  return ch.map(([k, l, v]) => `<span class="chg chg-${k}"><span class="k">${esc(l)}</span> ${esc(v)}</span>`).join(' ');
}
// State of a spot at a cue: the last value given for each property, walking the cue list in order up to this
// cue, then this cue's steps up to 'upTo' (inclusive; Infinity = all, -1 = none).
// Returns { target: {value, cue, here}, ... }: 'here' = set in this cue, 'cue' = number of the cue that set it.
function spotStateAt(spot, key, upTo = Infinity) {
  const state = {};
  const take = (steps, cueNum, here, limit) => steps.forEach((s, i) => {
    if (i > limit || s.action === 'note') return;
    for (const [k] of SPOT_PROPS) if (s[k]) state[k] = { value: s[k], cue: cueNum, here, step: i };
  });
  const idx = S.cues.findIndex((c) => c.key === key);
  for (let i = 0; i < idx; i++) take(stepsFor(S.cues[i].key, spot), S.cues[i].number, false, Infinity);
  take(stepsFor(key, spot), cueTitle(key).number, true, upTo);
  return state;
}
// 'go' = with the Eos GO, 'cue' = later within the cue. Not set: the first step is 'go', later ones 'cue'.
function stepWhen(steps, i) {
  const w = steps[i] && steps[i].when;
  return w === 'go' || w === 'cue' ? w : i === 0 ? 'go' : 'cue';
}
function whenTag(w, cls = 'when') { return `<span class="${cls} w-${w}">${w === 'go' ? 'GO' : esc(t('in cue'))}</span>`; }
// Same steps with 'when' written out, so moving or reordering them keeps their meaning.
function fixWhen(steps) { return steps.map((s, i) => ({ ...s, when: stepWhen(steps, i) })); }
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
  S.followSig = '';
  S.list = j.list;
  renderCueList();
  renderFollow();
  renderEdit();
  renderPrintLink();
}

async function loadNotes() {
  S.notes = await api('GET', '/api/notes');
  S.followSig = '';
  if (!S.edit.dirty) S.edit.draft = null;
  renderSpotSelect();
  renderCueList();
  renderFollow();
  renderEdit();
  renderPrintLink();
}

async function loadConfig() {
  S.config = await api('GET', '/api/config');
  loadMe();
  renderChannels();
  renderSpotSelect();  // operator names come from the users
  if (S.view === 'edit' && !S.edit.dirty) renderEditMain();
  if (S.view === 'setup' && !S.setupDirty) renderSetup();
}

function syncVersions(v) {
  if (!v) return;
  const tasks = [['cues', loadCues], ['notes', loadNotes], ['config', loadConfig]];
  for (const [name, load] of tasks) {
    if (v[name] !== S.loaded[name]) {
      S.loaded[name] = v[name];
      load().catch((e) => toast(t('Loading {what} failed: {err}', { what: name, err: e.message }), true));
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
  const countChanged = !S.live || S.live.spotCount !== live.spotCount;
  S.live = live;
  if (countChanged) {
    if (S.spot >= spotCount()) S.spot = 0;
    if (S.edit.spot >= spotCount()) S.edit.spot = 0;
    S.followSig = '';
    renderSpotSelect();
    if (S.view === 'edit') renderEdit();
  }
  syncVersions(live.versions);
  renderStatus(false);
  renderLiveCue();
  renderFollow();
}

// ---- Status bar ------------------------------------------------------------

function renderStatus(bridgeLost) {
  const dot = $('eosDot');
  const l = S.live;
  let cls = 'offline', text = t('Bridge offline');
  if (!bridgeLost && l) {
    cls = l.eos === 'connected' ? 'connected' : l.eos === 'connecting' ? 'connecting' : 'offline';
    text = l.eos === 'connected' ? t('Eos online') : l.eos === 'connecting' ? t('Connecting to Eos…') : t('Set the console IP in Setup');
  }
  dot.className = 'dot ' + cls;
  $('eosText').textContent = text;
  $('showName').textContent = (l && l.show) || 'Eos Follow';
  // Save failure warning, for everyone except the follow-spot operator screens.
  $('saveWarn').hidden = !(l && !bridgeLost && l.saved === false && S.view !== 'follow');
}

// ---- Show view -------------------------------------------------------------

// Follow steps of every spot that has some in this cue, one compact line per spot.
function cueStepsHtml(key) {
  const spots = spotsWithNotes(key);
  if (!spots.length) return '';
  return `<div class="cue-steps">${spots.map((i) => {
    const s = spotInfo(i);
    return `<div class="cs-row"><span class="spot-chip" style="background:${esc(s.color)}"></span><span class="who">${esc(s.name)}</span>
      ${stepsFor(key, i).map((st, k, all) => `<span class="cs-step">${whenTag(stepWhen(all, k))}<span class="act ${esc(st.action)}">${actionLabel(st.action)}</span>${stepMainHtml(st)}</span>`).join('')}</div>`;
  }).join('')}</div>`;
}

function renderCueList() {
  const tg = $('fsToggle');
  tg.setAttribute('aria-pressed', String(S.showSteps));
  tg.classList.toggle('on', S.showSteps);
  $('listTitle').textContent = t('Cue List {n}', { n: S.list });
  $('cueCount').textContent = S.cues.length ? t('{n} cues', { n: S.cues.length }) : '';
  const empty = $('cueEmpty');
  if (!S.cues.length) {
    $('cueList').innerHTML = '';
    empty.textContent = S.live && S.live.loading ? t('Loading cues…') : S.live && S.live.eos === 'connected' ? t('No cues in this list.') : t('Waiting for Eos…');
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
        ${fs ? `<span class="badge fs" title="${t('Follow spots with notes')}">FS ${fs}</span>` : ''}
      </span></div>${S.showSteps ? cueStepsHtml(c.key) : ''}</li>`;
  }).join('');
  S.lastActiveKey = null;
  renderLiveCue();
}

function renderLiveCue() {
  const l = S.live;
  if (!l) return;
  $('activeText').textContent = l.activeText ? '▶ ' + l.activeText : '';
  $('pendingText').textContent = l.pendingText ? t('Next') + ' ' + l.pendingText : '';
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
  $('sacnState').textContent = $('chanGrid').children.length && !live ? t('no sACN') : '';
}

// ---- Follow view -----------------------------------------------------------

function renderSpotSelect() {
  const sel = $('spotSelect');
  const opts = [`<option value="-1">${t('Overview – all spots')}</option>`];
  for (let i = 0; i < spotCount(); i++) {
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
      ${whenTag(stepWhen(steps, i))}
      <div class="what"><div class="main">${stepMainHtml(s)}</div>${!compact && stepMeta(s) ? `<div class="meta">${esc(stepMeta(s))}</div>` : ''}</div>
    </li>`).join('')}</ol>`;
}

function renderFollow() {
  if (S.view !== 'follow') return;
  const l = S.live || {};
  const activeKey = l.active && l.active.key;
  const pendingKey = l.pending && l.pending.key;
  const panel = $('followPanel');

  if (S.spot < 0) {
    S.followSig = '';
    panel.innerHTML = `<div class="overview">${Array.from({ length: spotCount() }, (_, i) => {
      const s = spotInfo(i);
      const st = (l.spots && l.spots[i]) || { step: 0, on: false };
      const steps = stepsFor(activeKey, i);
      const waiting = st.step < 0;  // first step is 'in cue' and not done yet
      const cur = steps[waiting ? 0 : st.step];
      const next = stepsFor(pendingKey, i)[0];
      return `<div class="ov">
        <div class="top"><span class="spot-chip" style="background:${esc(s.color)}"></span>${esc(s.name)}
          <span class="onoff ${st.on ? 'on' : 'off'}" style="margin-left:auto">${st.on ? 'ON' : 'OFF'}</span></div>
        ${s.op ? `<div class="muted">${esc(s.op)}</div>` : ''}
        <div>${cur ? `${waiting ? `<span class="muted">${t('Next step')}:</span> ` : ''}${whenTag(stepWhen(steps, waiting ? 0 : st.step))} <span class="act ${esc(cur.action)}" style="padding:2px 6px;border-radius:4px;font:700 12px var(--mono)">${actionLabel(cur.action)}</span> ${stepMainHtml(cur)} <span class="muted">(${st.step + 1}/${steps.length})</span>` : `<span class="muted">${t('No action in this cue')}</span>`}</div>
        ${next ? `<div class="muted">${t('Standby')}: ${actionLabel(next.action)} ${stepMainHtml(next)}</div>` : ''}
      </div>`;
    }).join('')}</div>`;
    return;
  }

  if (S.followSig !== `${S.spot}|${activeKey}|${pendingKey}`) buildFollowList(activeKey, pendingKey);
  updateFollowLive();
}

// All cues where this spot has steps, plus the active and the standby cue, in cue-list order.
function followItems(spot, activeKey, pendingKey) {
  const items = S.cues
    .filter((c) => c.key === activeKey || c.key === pendingKey || stepsFor(c.key, spot).length)
    .map((c) => ({ key: c.key, number: c.number, label: c.label }));
  const l = S.live || {};
  if (activeKey && !items.some((it) => it.key === activeKey)) items.unshift({ key: activeKey, ...cueTitle(activeKey, l.active.number) });
  const known = new Set(S.cues.map((c) => c.key));
  const orphans = Object.keys(S.notes.cues || {})
    .filter((k) => !known.has(k) && k !== activeKey && stepsFor(k, spot).length)
    .map((k) => ({ key: k, ...cueTitle(k), orphan: true }));
  return { items, orphans };
}

function buildFollowList(activeKey, pendingKey) {
  const spot = S.spot;
  const s = spotInfo(spot);
  const scrollFor = `${spot}|${activeKey}`;
  S.followSig = `${spot}|${activeKey}|${pendingKey}`;
  const { items, orphans } = followItems(spot, activeKey, pendingKey);
  const card = (it) => {
    const steps = stepsFor(it.key, spot);
    return `<div class="fcue" data-key="${esc(it.key)}">
      <div class="fcue-head"><span class="mono num">${t('Cue')} ${esc(it.number)}</span><span class="label">${esc(it.label)}</span><span class="tag"></span></div>
      <div class="progress"><div></div></div>
      ${steps.length ? stepsHtml(steps) : `<p class="muted none">${t('No action for {spot} in this cue.', { spot: esc(s.name) })}</p>`}
    </div>`;
  };
  const panel = $('followPanel');
  panel.innerHTML = `
    <div class="spot-head" id="followHead">
      <span class="spot-chip" style="background:${esc(s.color)}"></span>
      <span class="spot-name">${esc(s.name)}</span>${s.op ? `<span class="muted">${esc(s.op)}</span>` : ''}
      <span class="onoff" id="followOnOff"></span>
    </div>
    <div class="follow-body">
      <aside class="spot-state" id="spotState" aria-live="polite"></aside>
      <div class="flist">
        ${items.map(card).join('') || `<div class="empty">${t('No steps for {spot} yet – write them in Edit.', { spot: esc(s.name) })}</div>`}
        ${orphans.length ? `<h3 class="muted flist-sub">${t('Not in this cue list')}</h3>${orphans.map(card).join('')}` : ''}
      </div>
    </div>
    <div class="follow-bar">
      <button class="btn small hidden" id="followJump">${t('Active cue')}</button>
      <div class="follow-actions">
        <button class="btn small" id="prevStep">◀ ${t('Back')}</button>
        <button class="btn primary next" id="nextStep">${t('Next step')} ▶</button>
      </div>
    </div>`;
  $('followHead').style.top = `${document.querySelector('.topbar').offsetHeight}px`;
  $('nextStep').onclick = () => stepCmd('next');
  $('prevStep').onclick = () => stepCmd('prev');
  $('followJump').onclick = () => scrollFollowActive(true);
  panel.querySelectorAll('.fcue').forEach((c) => { c.onclick = () => openZoom(c.dataset.key); });
  const headH = $('followHead').offsetHeight + document.querySelector('.topbar').offsetHeight;
  $('spotState').style.setProperty('--sticky-top', `${headH + 12}px`);
  updateFollowLive();
  if (S.followScrolled !== scrollFor) {
    S.followScrolled = scrollFor;
    scrollFollowActive(false);
  }
}

function updateFollowLive() {
  const l = S.live || {};
  const activeKey = l.active && l.active.key;
  const pendingKey = l.pending && l.pending.key;
  const st = (l.spots && l.spots[S.spot]) || { step: 0, on: false };
  const oo = $('followOnOff');
  if (!oo) return;
  oo.className = `onoff ${st.on ? 'on' : 'off'}`;
  oo.textContent = st.on ? 'ON' : 'OFF';
  for (const card of $('followPanel').querySelectorAll('.fcue')) {
    const active = card.dataset.key === activeKey;
    const pending = !active && card.dataset.key === pendingKey;
    card.classList.toggle('active', active);
    card.classList.toggle('pending', pending);
    card.querySelector('.tag').textContent = active ? t('Now') : pending ? t('Standby') : '';
    card.querySelector('.progress div').style.width = active ? `${Math.round((l.active.progress || 0) * 100)}%` : '0%';
    card.querySelectorAll('.step').forEach((li, i) => {
      li.classList.toggle('done', active && i < st.step);
      li.classList.toggle('current', active && i === st.step);
      li.classList.toggle('upnext', active && st.step < 0 && i === 0);
    });
    const none = card.querySelector('.none');
    if (none) none.textContent = active
      ? t('No action for {spot} in this cue – spot stays {state}.', { spot: spotInfo(S.spot).name, state: st.on ? 'ON' : 'OFF' })
      : t('No action for {spot} in this cue.', { spot: spotInfo(S.spot).name });
  }
  renderSpotState(activeKey, st);
  if (S.zoomKey) renderZoom();
  const steps = stepsFor(activeKey, S.spot);
  const waits = stepWhen(steps, 0) === 'cue';  // the first step needs Next too
  $('prevStep').disabled = st.step <= (waits ? -1 : 0);
  $('nextStep').disabled = st.step >= steps.length - 1;
  document.querySelector('.follow-bar .follow-actions').classList.toggle('hidden', (steps.length < 2 && !waits) || !canEditSpot(S.spot));
  updateFollowJump();
}

// Panel left of the cue list: where the spot is now (target + intensity big, size + colour small).
function renderSpotState(activeKey, st) {
  const box = $('spotState');
  if (!box) return;
  box.classList.toggle('off', !st.on);
  if (!st.on) { box.innerHTML = '<div class="ss-off">OFF</div>'; return; }
  const state = spotStateAt(S.spot, activeKey, activeKey ? st.step : Infinity);
  const val = (k) => {
    const v = state[k];
    if (!v) return '<span class="ss-none">–</span>';
    const now = v.here && v.step === st.step;
    return `<span class="${now ? 'ss-now' : ''}">${esc(v.value)}</span>`;
  };
  box.innerHTML = `
    <div class="ss-big"><span class="ss-k">${t('Actor')}</span><div class="ss-v ss-target">${val('target')}</div></div>
    <div class="ss-big"><span class="ss-k">${t('Intensity')}</span><div class="ss-v ss-int">${val('intensity')}</div></div>
    <div class="ss-small"><span class="ss-k">${t('Size')}</span><div class="ss-v">${val('size')}</div></div>
    <div class="ss-small"><span class="ss-k">${t('Color / frame')}</span><div class="ss-v">${val('color')}</div></div>`;
}

// ---- Cue zoom (Follow: tap a cue) --------------------------------------------

function openZoom(key) {
  S.zoomKey = key;
  let z = $('cueZoom');
  if (!z) {
    z = document.createElement('div');
    z.id = 'cueZoom';
    z.className = 'zoom';
    z.setAttribute('role', 'dialog');
    z.setAttribute('aria-modal', 'true');
    z.onclick = (e) => { if (e.target === z || e.target.closest('[data-close]')) closeZoom(); };
    document.body.appendChild(z);
  }
  z.style.top = `${document.querySelector('.topbar').offsetHeight}px`;
  z.hidden = false;
  z.scrollTop = 0;
  renderZoom();
}

function closeZoom() {
  S.zoomKey = null;
  const z = $('cueZoom');
  if (z) z.hidden = true;
}

function renderZoom() {
  const z = $('cueZoom');
  const key = S.zoomKey;
  if (!z || !key) return;
  const l = S.live || {};
  const isActive = l.active && l.active.key === key;
  const isPending = !isActive && l.pending && l.pending.key === key;
  const st = (l.spots && l.spots[S.spot]) || { step: 0, on: false };
  const ct = cueTitle(key);
  const c = cueByKey(key) || {};
  const steps = stepsFor(key, S.spot);
  const state = spotStateAt(S.spot, key, isActive ? st.step : Infinity);
  const eos = [['Up', c.up], ['Down', c.down], ['Delay', c.delay], ['Follow time', c.follow], ['Hang', c.hang],
    ['Mark', c.mark], ['Block', c.block], ['Scene', c.scene], ['Eos notes', c.notes]].filter(([, v]) => v);
  const stateRow = ([k, label]) => {
    const v = state[k];
    return `<div class="zs ${v ? (v.here ? 'here' : 'inherited') : 'none'}"><span class="zs-k">${t(label)}</span>
      <span class="zs-v">${v ? esc(v.value) : '–'}</span>${v && !v.here ? `<span class="zs-from">${t('from cue {cue}', { cue: esc(v.cue) })}</span>` : ''}</div>`;
  };
  const stepRow = (s, i) => {
    const cls = isActive ? (i < st.step ? 'done' : i === st.step ? 'current' : st.step < 0 && i === 0 ? 'upnext' : '') : '';
    const lines = SPOT_PROPS.filter(([k]) => s[k]).map(([k, label]) => `<div class="zl"><span class="zs-k">${t(label)}</span> <b class="${s.action === 'change' ? 'chg-v' : ''}">${esc(s[k])}</b></div>`);
    if (s.text) lines.push(`<div class="zl"><span class="zs-k">${t('Note')}</span> ${esc(s.text)}</div>`);
    return `<li class="zstep ${cls}"><div class="zstep-head">${whenTag(stepWhen(steps, i))}<span class="act ${esc(s.action)}">${actionLabel(s.action)}</span></div>
      ${lines.join('') || `<div class="zl muted">${actionLabel(s.action)}</div>`}</li>`;
  };
  const others = spotsWithNotes(key).filter((i) => i !== S.spot);
  z.innerHTML = `<div class="zoom-card ${isActive ? 'active' : isPending ? 'pending' : ''}">
    <div class="zoom-head">
      <span class="mono num">${t('Cue')} ${esc(ct.number)}</span><span class="label">${esc(ct.label)}</span>
      <span class="tag">${isActive ? t('Now') : isPending ? t('Standby') : ''}</span>
      <button class="icon-btn zoom-close" data-close aria-label="${t('Close')}">✕</button>
    </div>
    ${isActive ? `<div class="progress"><div style="width:${Math.round((l.active.progress || 0) * 100)}%"></div></div>` : ''}
    ${eos.length ? `<dl class="kv zoom-eos">${eos.map(([k, v]) => `<dt>${t(k)}</dt><dd>${esc(v)}</dd>`).join('')}</dl>` : ''}
    <h3 class="zoom-sub"><span class="spot-chip" style="background:${esc(spotInfo(S.spot).color)}"></span>${esc(spotInfo(S.spot).name)}
      ${isActive ? `<span class="onoff ${st.on ? 'on' : 'off'}">${st.on ? 'ON' : 'OFF'}</span>` : ''}</h3>
    <div class="zoom-state">${SPOT_PROPS.map(stateRow).join('')}</div>
    ${steps.length ? `<ol class="zsteps">${steps.map(stepRow).join('')}</ol>` : `<p class="muted">${t('No action for {spot} in this cue.', { spot: esc(spotInfo(S.spot).name) })}</p>`}
    ${others.length ? `<h3 class="zoom-sub muted">${t('Other spots')}</h3><div class="cue-steps">${others.map((i) => {
      const sp = spotInfo(i);
      return `<div class="cs-row"><span class="spot-chip" style="background:${esc(sp.color)}"></span><span class="who">${esc(sp.name)}</span>
        ${stepsFor(key, i).map((x, k, all) => `<span class="cs-step">${whenTag(stepWhen(all, k))}<span class="act ${esc(x.action)}">${actionLabel(x.action)}</span>${stepMainHtml(x)}</span>`).join('')}</div>`;
    }).join('')}</div>` : ''}
    <button class="btn zoom-back" data-close>${t('Close')}</button>
  </div>`;
}

// Puts the active cue a little below the sticky spot header.
function scrollFollowActive(smooth) {
  const card = $('followPanel').querySelector('.fcue.active');
  if (!card) return;
  const head = $('followHead').getBoundingClientRect().bottom;
  const top = window.scrollY + card.getBoundingClientRect().top - head - 12;
  window.scrollTo({ top: Math.max(0, top), behavior: smooth ? 'smooth' : 'auto' });
}

function updateFollowJump() {
  const jump = $('followJump');
  if (!jump || S.view !== 'follow') return;
  const card = $('followPanel').querySelector('.fcue.active');
  let off = false;
  if (card) {
    const r = card.getBoundingClientRect();
    const bar = document.querySelector('.follow-bar').getBoundingClientRect().top;
    off = r.bottom < $('followHead').getBoundingClientRect().bottom || r.top > bar;
  }
  jump.classList.toggle('hidden', !off);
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
    toast(t('This browser cannot keep the screen on – change the auto-lock setting instead.'), true);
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
function updateWakeBtn() { $('wakeBtn').textContent = wantWake && wakeLock ? t('Screen stays on ✓') : t('Keep screen on'); }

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
    <div class="pane-head" style="top:0"><div class="row"><span class="pane-title">${t('Cue List {n}', { n: S.list })}</span>
      <button class="btn small" id="editGoActive" ${activeKey ? '' : 'disabled'}>${t('Active cue')}</button></div></div>
    ${S.cues.map((c) => cueButton(c.key, c.number, c.label)).join('') || `<div class="empty">${t('No cues loaded yet.')}</div>`}
    ${orphans.length ? `<div class="pane-head" style="top:0"><span class="muted">${t('Notes for cues not in this list')}</span></div>
      ${orphans.map((k) => cueButton(k, S.notes.cues[k].number || '?', S.notes.cues[k].label)).join('')}` : ''}`;
  $('editCues').querySelectorAll('button.cue').forEach((b) => {
    b.onclick = () => selectEdit(b.dataset.key, S.edit.spot);
    // Drop target for steps dragged from the right side.
    b.addEventListener('dragover', (e) => {
      if (S.edit.dragging === null || b.dataset.key === S.edit.key) return;
      e.preventDefault();
      e.dataTransfer.dropEffect = 'move';
      b.classList.add('drop-ok');
    });
    b.addEventListener('dragleave', () => b.classList.remove('drop-ok'));
    b.addEventListener('drop', (e) => {
      e.preventDefault();
      b.classList.remove('drop-ok');
      const what = S.edit.dragging;
      S.edit.dragging = null;
      if (what !== null) moveSteps(what, b.dataset.key).catch((err) => toast(err.message, true));
    });
  });
  const ga = $('editGoActive');
  if (ga) ga.onclick = () => selectEdit(activeKey, S.edit.spot);
  renderEditMain();
}

function renderEditMain() {
  const main = $('editMain');
  const key = S.edit.key;
  if (!key) {
    main.innerHTML = `<div class="empty">${t('Select a cue on the left.')}</div>`;
    return;
  }
  if (!S.edit.draft) S.edit.draft = JSON.parse(JSON.stringify(stepsFor(key, S.edit.spot)));
  const ct = cueTitle(key);
  const tabs = Array.from({ length: spotCount() }, (_, i) => {
    const n = i === S.edit.spot ? S.edit.draft.length : stepsFor(key, i).length;
    const drag = i === S.edit.spot && n && canEditSpot(i) ? ` draggable="true" title="${t('Drag onto a cue on the left to move all these steps')}"` : '';
    return `<button role="tab" aria-selected="${i === S.edit.spot}" data-spot="${i}"${drag}>
      <span class="spot-chip" style="background:${esc(spotInfo(i).color)}"></span>${esc(spotInfo(i).name)}
      ${n ? `<span class="count">${n}</span>` : ''}${canEditSpot(i) ? '' : '<span class="lock" aria-hidden="true">🔒</span>'}</button>`;
  }).join('');
  if (!canEditSpot(S.edit.spot)) {
    // Someone else's spot: read only.
    main.innerHTML = `
      <div class="cue-title"><span class="mono">${t('Cue')} ${esc(ct.number)}</span><span>${esc(ct.label)}</span></div>
      <div class="spot-tabs" role="tablist" aria-label="${t('Follow spot')}">${tabs}</div>
      <p class="muted readonly-note">🔒 ${t('Read only – only {user} or a light manager can change {spot}.', { user: esc(spotInfo(S.edit.spot).op || spotInfo(S.edit.spot).name), spot: esc(spotInfo(S.edit.spot).name) })}</p>
      ${S.edit.draft.length ? stepsHtml(S.edit.draft) : `<p class="muted">${t('No steps for {spot} in this cue yet.', { spot: esc(spotInfo(S.edit.spot).name) })}</p>`}`;
    main.querySelectorAll('.spot-tabs button').forEach((b) => { b.onclick = () => selectEdit(S.edit.key, Number(b.dataset.spot)); });
    return;
  }
  const field = (i, k, label, value, removable) => `<div class="field${removable ? ' chg-field' : ''}"><label for="f${k}${i}">${label}</label>
    <div class="chg-input"><input type="text" id="f${k}${i}" data-f="${k}" value="${esc(value)}" maxlength="200">${removable
      ? `<button class="icon-btn" data-unchange="${k}" aria-label="${t('Remove')} ${label}" title="${t('Remove')}">✕</button>` : ''}</div></div>`;
  const propFields = (s, i) => {
    if (s.action !== 'change') return SPOT_PROPS.map(([k, l]) => field(i, k, t(k === 'target' ? 'Target / actor' : l), s[k], false)).join('');
    // CHANGE: only the chosen properties, then a dropdown for the next one.
    const shown = SPOT_PROPS.filter(([k]) => s[k] || (s._show || []).includes(k));
    const left = SPOT_PROPS.filter((p) => !shown.includes(p));
    return shown.map(([k, l]) => field(i, k, t(l), s[k], true)).join('') + (left.length ? `
      <div class="field"><label for="w${i}">${t('What changes…')}</label><select id="w${i}" data-addprop>
        <option value="">+ ${t('What changes…')}</option>${left.map(([k, l]) => `<option value="${k}">${t(l)}</option>`).join('')}</select></div>` : '');
  };
  const rows = S.edit.draft.map((s, i) => `
    <div class="step-edit${s.action === 'change' ? ' is-change' : ''}" data-i="${i}">
      <div class="field"><label for="a${i}">${t('Action')}</label><select id="a${i}" data-f="action">
        ${ACTIONS.map(([v, l]) => `<option value="${v}" ${s.action === v ? 'selected' : ''}>${l}</option>`).join('')}</select></div>
      ${propFields(s, i)}
      <div class="field text"><label for="x${i}">${t('Note')}</label><input type="text" id="x${i}" data-f="text" value="${esc(s.text)}" maxlength="200"></div>
      <div class="tools">
        <label class="check when-check"><input type="checkbox" data-when ${stepWhen(S.edit.draft, i) === 'go' ? 'checked' : ''}> ${t('With GO')}</label>
        <span class="icon-btn drag-handle" draggable="true" title="${t('Drag onto a cue on the left to move this step')}" aria-hidden="true">⠿</span>
        <button class="icon-btn" data-op="move" aria-label="${t('Move step to another cue')}" title="${t('Move to another cue')}">⇢</button>
        <button class="icon-btn" data-op="up" aria-label="${t('Move step up')}" ${i === 0 ? 'disabled' : ''}>↑</button>
        <button class="icon-btn" data-op="down" aria-label="${t('Move step down')}" ${i === S.edit.draft.length - 1 ? 'disabled' : ''}>↓</button>
        <button class="icon-btn" data-op="del" aria-label="${t('Delete step')}">✕</button>
      </div>
    </div>`).join('');

  main.innerHTML = `
    <div class="cue-title"><span class="mono">${t('Cue')} ${esc(ct.number)}</span><span>${esc(ct.label)}</span></div>
    <div class="spot-tabs" role="tablist" aria-label="${t('Follow spot')}">${tabs}</div>
    ${rows || `<p class="muted">${t('No steps for {spot} in this cue yet.', { spot: esc(spotInfo(S.edit.spot).name) })}</p>`}
    <div class="edit-bar">
      ${ACTIONS.map(([v, l]) => `<button class="btn small" data-add="${v}">+ ${l}</button>`).join('')}
    </div>
    ${S.edit.moving !== null ? movePickerHtml() : ''}
    <div class="edit-bar">
      <button class="btn primary" id="saveSteps" ${S.edit.dirty ? '' : 'disabled'}>${t('Save')}</button>
      <button class="btn" id="revertSteps" ${S.edit.dirty ? '' : 'disabled'}>${t('Revert')}</button>
      <button class="btn" id="moveAll" ${S.edit.draft.length ? '' : 'disabled'}>${t('Move all to…')}</button>
      ${S.edit.dirty ? `<span class="unsaved">${t('Unsaved changes – saved automatically when you switch cue or spot')}</span>` : ''}
    </div>`;

  main.querySelectorAll('.spot-tabs button').forEach((b) => { b.onclick = () => selectEdit(S.edit.key, Number(b.dataset.spot)); });
  main.querySelectorAll('[data-add]').forEach((b) => {
    b.onclick = () => {
      S.edit.draft = fixWhen(S.edit.draft);
      S.edit.draft.push({ action: b.dataset.add, when: S.edit.draft.length ? 'cue' : 'go' });
      markDirty(true);
      const last = main.querySelectorAll('.step-edit');
      const input = last.length && last[last.length - 1].querySelector('[data-f="target"], [data-addprop]');
      if (input) input.focus();
    };
  });
  main.querySelectorAll('.step-edit').forEach((row) => {
    const i = Number(row.dataset.i);
    row.querySelectorAll('[data-f]').forEach((inp) => {
      inp.addEventListener(inp.tagName === 'SELECT' ? 'change' : 'input', () => {
        S.edit.draft[i][inp.dataset.f] = inp.value;
        markDirty(inp.dataset.f === 'action');  // switching to / from CHANGE changes the fields
      });
    });
    const add = row.querySelector('[data-addprop]');
    if (add) add.onchange = () => {
      const k = add.value;
      if (!k) return;
      const s = S.edit.draft[i];
      s._show = [...(s._show || []), k];
      markDirty(true);
      const el = $(`f${k}${i}`);
      if (el) el.focus();
    };
    row.querySelectorAll('[data-unchange]').forEach((b) => {
      b.onclick = () => {
        const s = S.edit.draft[i];
        const k = b.dataset.unchange;
        s[k] = '';
        s._show = (s._show || []).filter((x) => x !== k);
        markDirty(true);
      };
    });
    row.querySelector('[data-when]').onchange = (e) => {
      S.edit.draft = fixWhen(S.edit.draft);
      S.edit.draft[i].when = e.target.checked ? 'go' : 'cue';
      markDirty(false);
    };
    row.querySelectorAll('[data-op]').forEach((b) => {
      b.onclick = () => {
        if (b.dataset.op !== 'move') S.edit.draft = fixWhen(S.edit.draft);
        const d = S.edit.draft;
        if (b.dataset.op === 'move') { S.edit.moving = i; renderEditMain(); return; }
        if (b.dataset.op === 'del') d.splice(i, 1);
        if (b.dataset.op === 'up') [d[i - 1], d[i]] = [d[i], d[i - 1]];
        if (b.dataset.op === 'down') [d[i + 1], d[i]] = [d[i], d[i + 1]];
        markDirty(true);
      };
    });
  });
  main.querySelectorAll('.drag-handle').forEach((h) => {
    const i = Number(h.closest('.step-edit').dataset.i);
    h.addEventListener('dragstart', (e) => startDrag(e, i, h.closest('.step-edit')));
    h.addEventListener('dragend', endDrag);
  });
  const tab = main.querySelector('.spot-tabs button[draggable]');
  if (tab) {
    tab.addEventListener('dragstart', (e) => startDrag(e, 'all', tab));
    tab.addEventListener('dragend', endDrag);
  }
  $('moveAll').onclick = () => { S.edit.moving = 'all'; renderEditMain(); };
  if (S.edit.moving !== null) {
    $('moveGo').onclick = () => moveSteps(S.edit.moving, $('moveTo').value).catch((e) => toast(e.message, true));
    $('moveCancel').onclick = () => { S.edit.moving = null; renderEditMain(); };
  }
  $('saveSteps').onclick = () => saveDraft().catch((e) => toast(e.message, true));
  $('revertSteps').onclick = () => { S.edit.draft = null; S.edit.dirty = false; renderEditMain(); };
}

function startDrag(e, what, el) {
  S.edit.dragging = what;
  e.dataTransfer.effectAllowed = 'move';
  e.dataTransfer.setData('text/plain', String(what));  // Firefox only drags with data set
  if (el.classList.contains('step-edit')) e.dataTransfer.setDragImage(el, 20, 20);
  el.classList.add('dragging');
}
function endDrag() {
  S.edit.dragging = null;
  document.querySelectorAll('.dragging, .drop-ok').forEach((el) => el.classList.remove('dragging', 'drop-ok'));
}

// "Move to…" picker: the same move as drag & drop, for touch screens.
function movePickerHtml() {
  const what = S.edit.moving;
  const step = what === 'all' ? null : S.edit.draft[what];
  const known = new Set(S.cues.map((c) => c.key));
  const opts = S.cues.filter((c) => c.key !== S.edit.key).map((c) => [c.key, c.number, c.label])
    .concat(Object.keys(S.notes.cues || {}).filter((k) => !known.has(k) && k !== S.edit.key)
      .map((k) => [k, cueTitle(k).number, `${cueTitle(k).label} (${t('not in list')})`]));
  return `<div class="move-bar">
    <span>${step ? t('Move {step} to', { step: `<b>${esc(actionLabel(step.action))} ${esc(stepMain(step))}</b>` })
      : t('Move all {n} steps of {spot} to', { n: S.edit.draft.length, spot: esc(spotInfo(S.edit.spot).name) })}</span>
    <select id="moveTo" aria-label="${t('Target cue')}">${opts.map(([k, n, l]) => `<option value="${esc(k)}">${esc(n)}${l ? ' – ' + esc(l) : ''}</option>`).join('')}</select>
    <button class="btn small primary" id="moveGo" ${opts.length ? '' : 'disabled'}>${t('Move')}</button>
    <button class="btn small" id="moveCancel">${t('Cancel')}</button>
  </div>`;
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

// Replaces one spot's steps in one cue on the bridge.
async function putSteps(key, spot, steps) {
  const c = cueByKey(key);
  const n = S.notes.cues[key];
  const body = {
    list: c ? S.list : (n && n.list) || S.list,
    number: c ? c.number : (n && n.number) || '',
    label: c ? c.label : (n && n.label) || '',
    steps: steps.map((s) => Object.fromEntries(Object.entries(s).filter(([k, v]) => !k.startsWith('_') && v !== '' && v !== undefined))),
  };
  await api('PUT', `/api/notes/cue?key=${encodeURIComponent(key)}&spot=${spot + 1}`, body);
  // Update locally so the UI is right before the notes event arrives.
  S.notes.cues[key] = S.notes.cues[key] || { list: body.list, number: body.number, label: body.label, steps: {} };
  S.notes.cues[key].steps = S.notes.cues[key].steps || {};
  S.notes.cues[key].steps[String(spot + 1)] = body.steps;
}

async function saveDraft() {
  if (!S.edit.dirty || !S.edit.key) return;
  await putSteps(S.edit.key, S.edit.spot, S.edit.draft);
  S.edit.dirty = false;
  toast(t('Saved'));
  renderEdit();
}

// Moves one step (index) or all steps ('all') of the current spot to the end of another cue's steps.
// The target is written first: if the second write fails, the step is doubled, never lost.
async function moveSteps(what, toKey) {
  const fromKey = S.edit.key, spot = S.edit.spot;
  if (!toKey || toKey === fromKey) return;
  if (S.edit.dirty) await saveDraft();
  const rest = fixWhen(stepsFor(fromKey, spot));
  const moved = what === 'all' ? rest.splice(0) : rest.splice(what, 1);
  if (!moved.length) return;
  const to = cueTitle(toKey).number;
  await putSteps(toKey, spot, stepsFor(toKey, spot).concat(moved));
  S.edit.moving = null;
  S.edit.draft = null;
  try {
    await putSteps(fromKey, spot, rest);
    toast(moved.length === 1 ? t('Moved 1 step to cue {cue}', { cue: to }) : t('Moved {n} steps to cue {cue}', { n: moved.length, cue: to }));
  } catch (e) {
    toast(t('Copied to cue {cue}, but not removed here: {err}', { cue: to, err: e.message }), true);
  }
  renderEdit();
}

async function selectEdit(key, spot) {
  if (S.edit.dirty) {
    try { await saveDraft(); } catch (e) { toast(t('Not saved: {err}', { err: e.message }), true); return; }
  }
  S.edit.key = key;
  S.edit.spot = spot;
  S.edit.draft = null;
  S.edit.dirty = false;
  S.edit.moving = null;
  renderEdit();
}

// ---- Setup view ------------------------------------------------------------

function renderSetup() {
  const c = S.config;
  if (!c) { $('setup').innerHTML = `<div class="empty">${t('Loading…')}</div>`; return; }
  S.setupDirty = false;
  const chanRows = (c.channels || []).map((ch, i) => `
    <div class="chan-row" data-i="${i}">
      <div class="field"><label for="cc${i}">${t('Channel')}</label><input type="number" id="cc${i}" data-f="channel" value="${ch.channel}" min="1"></div>
      <div class="field"><label for="cl${i}">${t('Label')}</label><input type="text" id="cl${i}" data-f="label" value="${esc(ch.label)}" maxlength="40"></div>
      <div class="field"><label for="ca${i}">${t('Address')}</label><input type="text" id="ca${i}" data-f="address" value="${addrToText(ch.address)}" placeholder="2/1"></div>
      <label class="check"><input type="checkbox" data-f="wide" ${ch.wide ? 'checked' : ''}> ${t('16-bit')}</label>
      <button class="icon-btn" data-del="${i}" aria-label="${t('Remove channel {n}', { n: ch.channel })}">✕</button>
    </div>`).join('');
  const spotRows = Array.from({ length: spotCount() }, (_, i) => {
    const s = S.notes.spots[i] || spotInfo(i);
    const dis = canEditSpot(i) ? '' : ' disabled';
    const u = users().find((x) => x.role === 'spot' && x.spot === i + 1);
    return `<div class="spot-row" data-i="${i}">
      <span class="mono muted" style="align-self:center">${i + 1}</span>
      <div class="field"><label for="sn${i}">${t('Name')}</label><input type="text" id="sn${i}" data-f="name" value="${esc(s.name)}" maxlength="40"${dis}></div>
      <div class="field op"><label for="so${i}">${t('Operator')}</label><input type="text" id="so${i}" data-f="op" value="${esc(s.op)}" placeholder="${esc(u ? u.name : '')}" maxlength="40"${dis}></div>
      <div class="field"><label for="sc${i}">${t('Color')}</label><input type="color" id="sc${i}" data-f="color" value="${esc(s.color)}"${dis}></div>
    </div>`;
  }).join('');
  if (!S.usersDraft) S.usersDraft = users().map((u) => ({ name: u.name, role: u.role }));
  const userRows = S.usersDraft.map((u, i) => `
    <div class="user-row" data-i="${i}">
      <span class="mono muted user-spot">${u.role === 'spot' ? t('Follow') + ' ' + (S.usersDraft.slice(0, i + 1).filter((x) => x.role === 'spot').length) : t('LM')}</span>
      <div class="field"><label for="un${i}">${t('Name')}</label><input type="text" id="un${i}" data-u="name" value="${esc(u.name)}" maxlength="40"></div>
      <div class="field"><label for="ur${i}">${t('Role')}</label><select id="ur${i}" data-u="role">
        <option value="spot" ${u.role === 'spot' ? 'selected' : ''}>${t('Follow spot')}</option>
        <option value="lm" ${u.role === 'lm' ? 'selected' : ''}>${t('Light manager')}</option></select></div>
      <div class="tools">
        <button class="icon-btn" data-uop="up" aria-label="${t('Move up')}" ${i === 0 ? 'disabled' : ''}>↑</button>
        <button class="icon-btn" data-uop="down" aria-label="${t('Move down')}" ${i === S.usersDraft.length - 1 ? 'disabled' : ''}>↓</button>
        <button class="icon-btn" data-uop="del" aria-label="${t('Remove')}">✕</button>
      </div>
    </div>`).join('');
  const adminOnly = (html) => (isAdmin() ? html : '');
  const userOnly = (html) => (loggedIn() ? html : '');

  $('setup').innerHTML = `
    <div class="section">
      <h2>${t('Language')}</h2>
      <div class="edit-bar">
        <div class="field" style="flex:1 1 220px"><label for="langSelect">${t('Language of this device')}</label>
          <select id="langSelect">${LANGS.map(([v, n]) => `<option value="${v}" ${v === LANG ? 'selected' : ''}>${n}</option>`).join('')}</select></div>
      </div>
    </div>
    ${loggedIn() ? '' : `<div class="section"><h2>${t('Guest')}</h2><p>${t('You can watch Show and Follow. Log in (top right) to edit.')}</p>
      <div class="edit-bar"><button class="btn primary" id="setupLogin">${t('Log in')}</button></div></div>`}
    ${userOnly(`<div class="section">
      <h2>${t('Console')}</h2>
      <p>${t('On Eos: Setup › System › Show Control › OSC – enable OSC TCP, format 1.1 (port 3037). The bridge only <b>asks</b> Eos questions (get / subscribe / ping); it never sends commands.')}</p>
      <div class="edit-bar">
        <div class="field" style="flex:1 1 220px"><label for="consoleSelect">${t('Saved consoles')}</label>
          <select id="consoleSelect">
            <option value="">${t('New console…')}</option>
            ${(c.consoles || []).map((k, i) => `<option value="${i}" ${k.ip === c.eosIp && k.name === (c.eosName || k.ip) ? 'selected' : ''}>${esc(k.name || k.ip)} – ${esc(k.ip)}</option>`).join('')}
          </select></div>
        <button class="btn" id="consoleRemove">${t('Remove from list')}</button>
      </div>
      <div class="grid2">
        <div class="field"><label for="eosName">${t('Console name')}</label><input type="text" id="eosName" value="${esc(c.eosName || '')}" placeholder="${t('e.g. Main, Backup, Nomad')}" maxlength="40"></div>
        <div class="field"><label for="eosIp">${t('Eos IP address')}</label><input type="text" id="eosIp" value="${esc(c.eosIp)}" placeholder="10.101.100.101" inputmode="decimal"></div>
        <div class="field"><label for="cueListNum">${t('Cue list (0 = follow active list)')}</label><input type="number" id="cueListNum" value="${c.cueList}" min="0"></div>
      </div>
    </div>`)}
    ${adminOnly(`<div class="section">
      <h2>${t('Bridge network')}</h2>
      <p>${t('Takes effect after the bridge restarts (unplug / replug power). Without DHCP or if DHCP fails, the static address is used.')}</p>
      <label class="check"><input type="checkbox" id="dhcp" ${c.dhcp ? 'checked' : ''}> ${t('Use DHCP')}</label>
      <div class="grid2">
        <div class="field"><label for="ip">${t('Static IP')}</label><input type="text" id="ip" value="${esc(c.ip)}" inputmode="decimal"></div>
        <div class="field"><label for="mask">${t('Subnet mask')}</label><input type="text" id="mask" value="${esc(c.mask)}" inputmode="decimal"></div>
        <div class="field"><label for="gw">${t('Gateway')}</label><input type="text" id="gw" value="${esc(c.gateway)}" inputmode="decimal"></div>
      </div>
    </div>`)}
    ${userOnly(`<div class="section">
      <h2>${t('Channels')}</h2>
      <p>${t('Levels are read passively from sACN. The address is the channel\'s intensity (universe/address, e.g. 2/1). "Fetch addresses from Eos" fills addresses from the patch.')}</p>
      <div class="edit-bar">
        <div class="field" style="flex:1 1 200px"><label for="addChans">${t('Add channels')}</label><input type="text" id="addChans" placeholder="${t('1-10, 21, 50 thru 55')}"></div>
        <button class="btn" id="addChansBtn" style="align-self:end">${t('Add')}</button>
        <button class="btn" id="fetchPatch" style="align-self:end">${t('Fetch addresses from Eos')}</button>
      </div>
      <div id="chanRows" style="display:flex;flex-direction:column;gap:8px">${chanRows || `<p>${t('No channels yet.')}</p>`}</div>
    </div>
    <div class="edit-bar"><button class="btn primary" id="saveConfig">${t('Save settings')}</button></div>
    <div class="section">
      <h2>${t('Follow spots')}</h2>
      <div style="display:flex;flex-direction:column;gap:8px">${spotRows}</div>
      <div class="edit-bar"><button class="btn primary" id="saveSpots">${t('Save follow spots')}</button></div>
    </div>`)}
    ${adminOnly(`<div class="section">
      <h2>${t('Users')}</h2>
      <p>${t('Each follow-spot user gets one spot (in this order) and can only change that spot. Light managers can change all spots. Without users, all 10 spots are shown.')}</p>
      <div class="user-rows">${userRows || `<p class="muted">${t('No users yet.')}</p>`}</div>
      <div class="edit-bar">
        <button class="btn small" id="addSpotUser">+ ${t('Follow-spot user')}</button>
        <button class="btn small" id="addLm">+ ${t('Light manager')}</button>
        <button class="btn primary" id="saveUsers">${t('Save users')}</button>
      </div>
    </div>
    <div class="section">
      <h2>${t('Admin account')}</h2>
      ${c.defaultPassword ? `<p class="warn-text">⚠ ${t('The admin password is still the default (admin / password). Please change it.')}</p>` : ''}
      <div class="grid2">
        <div class="field"><label for="admName">${t('User name')}</label><input type="text" id="admName" value="${esc(c.adminName || 'admin')}" autocomplete="username" maxlength="40"></div>
        <div class="field"><label for="admPass">${t('New password')}</label><input type="password" id="admPass" autocomplete="new-password"></div>
        <div class="field"><label for="admPass2">${t('Repeat new password')}</label><input type="password" id="admPass2" autocomplete="new-password"></div>
      </div>
      <p class="muted">${t('Forgotten? Connect the bridge by USB and type RESET ADMIN in the serial monitor: back to admin / password.')}</p>
      <div class="edit-bar"><button class="btn primary" id="saveAdmin">${t('Save admin account')}</button></div>
    </div>
    <div class="section" id="fwSection">
      <h2>${t('Firmware update')}</h2>
      <p>${t('Installed: {v}', { v: `<span class="mono" id="fwVersion">…</span>` })} ·
        <a class="info-link" href="${REPO_URL}/releases/latest" target="_blank" rel="noopener">${t('Download the latest version (eos-follow-teensy41.hex)')} ↗</a></p>
      <p class="muted" id="fwInfo">${t('Pick the .hex file and press Update. Notes, settings and users stay. The bridge restarts by itself (about 30 s).')}</p>
      <div class="edit-bar">
        <label class="btn" for="fwFile">${t('Choose .hex file…')}</label>
        <input type="file" id="fwFile" accept=".hex" class="hidden">
        <span class="mono muted" id="fwName"></span>
        <button class="btn primary" id="fwStart" disabled>${t('Update')}</button>
      </div>
      <div class="progress fw-progress hidden" id="fwProgress"><div></div></div>
      <p id="fwMsg" role="status"></p>
      <p class="muted">${t('Also possible without a browser: copy the file to the SD card as eos-follow.hex and restart the bridge.')}</p>
    </div>`)}
    <div class="section">
      <h2>${t('Files &amp; print')}</h2>
      <p>${t('Every change in Edit is saved automatically. When Eos loads a show, the bridge loads that show\'s notes.')}</p>
      <p>${t('Notes are stored on the bridge\'s SD card, one file per Eos show. Save a copy before each show. On a phone or tablet, pick the USB stick in the save / open dialog (Files app).')}</p>
      <h3>${t('Notes')}</h3>
      <div class="edit-bar">
        <a class="btn" href="/api/backup" download>${t('Download notes')}</a>
        <button class="btn" id="csvBtn" type="button">${t('Download CSV')}</button>
        ${isManager() ? `<label class="btn" for="notesFile">${t('Load notes file…')}</label>
        <input type="file" id="notesFile" accept="application/json,.json" class="hidden">` : ''}
      </div>
      <h3>${t('Settings')}</h3>
      <p>${t('Console, channels and follow spots – to set up a spare bridge from the same file.')}</p>
      <div class="edit-bar">
        <button class="btn" id="settingsBtn" type="button">${t('Download settings')}</button>
        ${isAdmin() ? `<label class="btn" for="settingsFile">${t('Load settings file…')}</label>
        <input type="file" id="settingsFile" accept="application/json,.json" class="hidden">` : ''}
      </div>
      <h3>${t('Print / PDF')}</h3>
      <p>${t('Cue sheets with the steps. Choose "Save as PDF" in the print dialog to keep a file.')}</p>
      <div class="edit-bar">
        <select id="printWhat" aria-label="${t('What to print')}" style="flex:1 1 220px">${printOptionsHtml()}</select>
        <button class="btn" id="printBtn" type="button">${t('Print / PDF')}</button>
      </div>
      <div class="print-details" role="group" aria-label="${t('Details to print')}">
        <span class="muted">${t('Details to print')}:</span>
        ${PRINT_DETAILS.map(([k, label]) => `<label class="check"><input type="checkbox" data-detail="${k}" ${printDetails()[k] ? 'checked' : ''}> ${t(label)}</label>`).join('')}
      </div>
    </div>
    <div class="section">
      <h2>${t('Status')}</h2>
      <dl class="kv" id="statusList"><dt>${t('Loading')}</dt><dd>…</dd></dl>
    </div>
    <div class="section info">
      <h2>${t('Info')}</h2>
      <p class="info-name">Eos Follow <span class="mono" id="infoVersion"></span></p>
      <p>${t('Built by CB-Lux and Claude.')}</p>
      <p>${t('Read-only towards Eos: the bridge only asks questions, it never sends commands.')}</p>
      <p>${t('Contact: {email}', { email: `<a class="info-link" href="mailto:${CONTACT_EMAIL}">${CONTACT_EMAIL}</a>` })}</p>
      <div class="edit-bar">
        <a class="btn" href="${SITE_URL}" target="_blank" rel="noopener">cb-lux.com ↗</a>
        <a class="btn" href="${REPO_URL}" target="_blank" rel="noopener">${t('Source code on GitHub')} ↗</a>
      </div>
    </div>`;

  $('setup').querySelectorAll('input:not([type="file"])').forEach((i) => i.addEventListener('input', () => { S.setupDirty = true; }));
  if ($('setupLogin')) $('setupLogin').onclick = showLogin;
  if (isAdmin()) bindUsersSetup();
  if (loggedIn()) {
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
    $('consoleSelect').onchange = () => {
      const k = (S.config.consoles || [])[Number($('consoleSelect').value)];
      $('eosName').value = k ? k.name : '';
      $('eosIp').value = k ? k.ip : '';
      S.setupDirty = true;
    };
    $('consoleRemove').onclick = () => {
      const i = $('consoleSelect').value;
      if (i === '') return;
      const cfg = readSetup();
      cfg.consoles.splice(Number(i), 1);
      S.config = cfg;
      renderSetup();
      S.setupDirty = true;
    };
    $('saveConfig').onclick = async () => {
      try {
        const r = await api('PUT', '/api/config', readSetup());
        S.setupDirty = false;
        toast(r.rebootRequired ? t('Saved – restart the bridge for the network change') : t('Settings saved'));
      } catch (e) { toast(e.message, true); }
    };
    $('fetchPatch').onclick = async () => {
      try {
        if (S.setupDirty) await api('PUT', '/api/config', readSetup());
        const r = await api('POST', '/api/patch/fetch');
        S.setupDirty = false;
        toast(t('Asked Eos for {n} channels', { n: r.requested }));
      } catch (e) { toast(e.message, true); }
    };
    $('saveSpots').onclick = async () => {
      // All 10 spots go to the bridge; only the rows this user may change can differ.
      const spots = Array.from({ length: MAX_SPOTS }, (_, i) => ({ ...(S.notes.spots[i] || { name: `Follow ${i + 1}`, op: '', color: '#94a3b8' }) }));
      $('setup').querySelectorAll('.spot-row').forEach((row) => {
        const i = Number(row.dataset.i);
        if (!canEditSpot(i)) return;
        spots[i] = { name: row.querySelector('[data-f="name"]').value, op: row.querySelector('[data-f="op"]').value,
          color: row.querySelector('[data-f="color"]').value };
      });
      try { await api('PUT', '/api/spots', spots); toast(t('Follow spots saved')); } catch (e) { toast(e.message, true); }
    };
  }
  $('csvBtn').onclick = () => exportCsv().catch((e) => toast(e.message, true));
  $('settingsBtn').onclick = () => exportSettings().catch((e) => toast(e.message, true));
  if ($('notesFile')) $('notesFile').onchange = (e) => { const f = e.target.files[0]; e.target.value = ''; if (f) importNotes(f); };
  if ($('settingsFile')) $('settingsFile').onchange = (e) => { const f = e.target.files[0]; e.target.value = ''; if (f) importSettings(f); };
  $('langSelect').onchange = (e) => setLang(e.target.value);
  $('printWhat').value = prefs.get('printWhat', 'all');
  $('printBtn').onclick = () => { prefs.set('printWhat', $('printWhat').value); printSheet(parsePrintMode($('printWhat').value)); };
  $('setup').querySelectorAll('[data-detail]').forEach((c) => {
    c.onchange = () => prefs.set('printDetails', { ...prefs.get('printDetails', {}), [c.dataset.detail]: c.checked });
  });
  refreshStatus();
}

// Setup › Users and Admin account (admin only).
function readUsers() {
  return [...$('setup').querySelectorAll('.user-row')].map((row) => ({
    name: row.querySelector('[data-u="name"]').value.trim(),
    role: row.querySelector('[data-u="role"]').value,
  }));
}

function bindUsersSetup() {
  const redraw = (list) => { S.usersDraft = list; renderSetup(); };
  $('setup').querySelectorAll('.user-row').forEach((row) => {
    const i = Number(row.dataset.i);
    row.querySelector('[data-u="role"]').onchange = () => redraw(readUsers());
    row.querySelectorAll('[data-uop]').forEach((b) => {
      b.onclick = () => {
        const list = readUsers();
        if (b.dataset.uop === 'del') list.splice(i, 1);
        if (b.dataset.uop === 'up') [list[i - 1], list[i]] = [list[i], list[i - 1]];
        if (b.dataset.uop === 'down') [list[i + 1], list[i]] = [list[i], list[i + 1]];
        redraw(list);
      };
    });
  });
  const add = (role) => () => {
    const list = readUsers();
    const n = list.filter((u) => u.role === role).length;
    if (role === 'spot' ? n >= MAX_SPOTS : n >= 4) { toast(role === 'spot' ? t('At most 10 follow-spot users') : t('At most 4 light managers'), true); return; }
    list.push({ name: '', role });
    redraw(list);
    const rows = $('setup').querySelectorAll('.user-row [data-u="name"]');
    if (rows.length) rows[rows.length - 1].focus();
  };
  $('addSpotUser').onclick = add('spot');
  $('addLm').onclick = add('lm');
  $('saveUsers').onclick = async () => {
    const list = readUsers().filter((u) => u.name);
    try {
      S.config = await api('PUT', '/api/users', list);
      S.usersDraft = null;
      toast(t('Users saved'));
      renderSetup();
    } catch (e) { toast(e.message, true); }
  };
  bindFirmwareSetup();
  $('saveAdmin').onclick = async () => {
    const name = $('admName').value.trim();
    const pass = $('admPass').value;
    if (pass !== $('admPass2').value) { toast(t('The two passwords are not the same'), true); return; }
    try {
      const r = await api('PUT', '/api/admin', { name, password: pass });
      prefs.set('token', r.token);  // a new password gives this device a new token
      $('admPass').value = $('admPass2').value = '';
      toast(t('Admin account saved'));
      await loadConfig();
    } catch (e) { toast(e.message, true); }
  };
}

// ---- Firmware update (admin) ------------------------------------------------
// The .hex goes to the bridge in pieces of whole lines; the bridge checks it and only then installs it.

const FW_CHUNK = 60000;  // characters per request (bridge accepts up to 256 KB)
let fwText = null;

function bindFirmwareSetup() {
  api('GET', '/api/firmware').then((f) => {
    if (!$('fwVersion')) return;
    $('fwVersion').textContent = f.version;
    if (!f.supported) {
      $('fwInfo').textContent = t('This bridge runs on a PC: replace the program file to update it.');
      $('fwSection').querySelectorAll('label[for="fwFile"], #fwStart').forEach((el) => el.classList.add('hidden'));
    }
  }).catch(() => {});
  $('fwFile').onchange = async (e) => {
    const f = e.target.files[0];
    e.target.value = '';
    fwText = null;
    $('fwStart').disabled = true;
    $('fwMsg').textContent = '';
    if (!f) return;
    $('fwName').textContent = f.name;
    const text = await f.text();
    const lines = text.split(/\r?\n/).filter((l) => l.trim());
    if (f.size > 4 * 1024 * 1024 || !lines.length || lines.some((l) => l[0] !== ':') || lines[lines.length - 1].trim().toUpperCase() !== ':00000001FF') {
      $('fwMsg').textContent = t('{file} is not a complete .hex firmware file.', { file: f.name });
      return;
    }
    fwText = lines.join('\n') + '\n';
    $('fwStart').disabled = false;
  };
  $('fwStart').onclick = () => {
    if (!fwText) return;
    showDialog(t('Update firmware'), `<p>${t('The bridge installs the new firmware and restarts. Follow screens stop for about 30 s.')}</p>
      <p><b>${t('Do not unplug the bridge until it is back.')}</b></p>`, t('Update'), async () => { setTimeout(uploadFirmware, 0); });
  };
}

async function uploadFirmware() {
  // Elements are looked up each time: Setup may be redrawn while this runs.
  const msg = (s) => { const el = $('fwMsg'); if (el) el.textContent = s; else toast(s); };
  const bar = { classList: { add: (c) => { const b = $('fwProgress'); if (b) b.classList.add(c); }, remove: (c) => { const b = $('fwProgress'); if (b) b.classList.remove(c); } } };
  const set = (f) => { const b = $('fwProgress'); if (b) b.firstElementChild.style.width = `${Math.round(f * 100)}%`; };
  const chunks = [];
  let cur = '';
  for (const line of fwText.split('\n')) {
    if (!line) continue;
    if (cur.length + line.length + 1 > FW_CHUNK) { chunks.push(cur); cur = ''; }
    cur += line + '\n';
  }
  if (cur) chunks.push(cur);
  if ($('fwStart')) $('fwStart').disabled = true;
  bar.classList.remove('hidden');
  set(0);
  const before = $('fwVersion') ? $('fwVersion').textContent : '';
  try {
    msg(t('Preparing…'));
    await api('POST', '/api/firmware/begin', { size: fwText.length });
    for (let i = 0; i < chunks.length; i++) {
      msg(t('Sending {n} %', { n: Math.round((i / chunks.length) * 100) }));
      await api('POST', `/api/firmware/chunk?n=${i}`, chunks[i]);
      set((i + 1) / chunks.length);
    }
    msg(t('Checking…'));
    await api('POST', '/api/firmware/finish');
  } catch (e) {
    api('POST', '/api/firmware/abort').catch(() => {});
    msg(t('Update refused: {err}. The old firmware keeps running.', { err: e.message }));
    if ($('fwStart')) $('fwStart').disabled = false;
    return;
  }
  msg(t('Installing – do not unplug. The bridge restarts…'));
  bar.classList.add('fw-busy');
  // Wait until the bridge answers again (it is gone for a few seconds while restarting).
  const started = Date.now();
  let wentAway = false;
  for (;;) {
    await new Promise((r) => setTimeout(r, 2000));
    try {
      const s = await api('GET', '/api/status');
      if (wentAway || s.uptime < 60) {
        msg(t('Updated: {from} → {to}. Reloading…', { from: before, to: s.firmware }));
        setTimeout(() => location.reload(), 1500);
        return;
      }
    } catch { wentAway = true; }
    if (Date.now() - started > 90000) {
      msg(t('The bridge has not come back. Check its power, or flash it by USB (Teensy Loader).'));
      bar.classList.remove('fw-busy');
      return;
    }
  }
}

function readSetup() {
  const cfg = { ...S.config };
  cfg.eosIp = $('eosIp').value.trim();
  cfg.eosName = $('eosName').value.trim();
  cfg.consoles = (cfg.consoles || []).map((k) => ({ ...k }));
  const sel = $('consoleSelect').value;
  if (cfg.eosIp) {
    // The console in use is always kept in the list: update the selected entry, else add a new one.
    const entry = { name: cfg.eosName || cfg.eosIp, ip: cfg.eosIp };
    const i = sel !== '' ? Number(sel) : cfg.consoles.findIndex((k) => k.name === entry.name);
    if (i >= 0 && i < cfg.consoles.length) cfg.consoles[i] = entry;
    else if (cfg.consoles.length < 8) cfg.consoles.push(entry);
  }
  cfg.cueList = Math.max(0, parseInt($('cueListNum').value, 10) || 0);
  if ($('dhcp')) {  // network: admin only
    cfg.dhcp = $('dhcp').checked;
    cfg.ip = $('ip').value.trim();
    cfg.mask = $('mask').value.trim();
    cfg.gateway = $('gw').value.trim();
  }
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
    if ($('infoVersion')) $('infoVersion').textContent = s.firmware;
    $('statusList').innerHTML = `
      <dt>${t('Firmware')}</dt><dd>${esc(s.firmware)}</dd>
      <dt>${t('Uptime')}</dt><dd>${uptime}</dd>
      <dt>Eos</dt><dd>${esc(t(s.eos))}</dd>
      <dt>${t('Show')}</dt><dd>${esc(s.show) || '–'}</dd>
      <dt>${t('SD card')}</dt><dd>${s.storage === 'ok' ? t('OK') + ' ✓' : s.storage === 'missing' ? t('not found') + ' ✗' : t('write error') + ' ✗'}</dd>
      <dt>${t('Notes file')}</dt><dd>${esc(s.notesFile || '–')}</dd>
      <dt>${t('Queries sent')}</dt><dd>${s.queriesSent} (${t('read-only')})</dd>
      <dt>${t('Refused')}</dt><dd>${s.queriesRefused}</dd>
      <dt>sACN</dt><dd>${(s.universes || []).map((u) => `U${u.universe} ${u.live ? '✓' : '✗'}`).join('  ') || '–'}</dd>`;
  } catch { /* bridge offline: status bar shows it */ }
}

// ---- Files & print ---------------------------------------------------------
// All in the browser, no bridge API of its own: downloads and the file picker use the device's save /
// open dialogs (a USB stick can be picked there), printing uses the browser's print / "Save as PDF".

function downloadFile(name, mime, text) {
  const url = URL.createObjectURL(new Blob([text], { type: mime }));
  const a = document.createElement('a');
  a.href = url;
  a.download = name;
  document.body.appendChild(a);
  a.click();
  a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 10000);
}
function today() {
  const d = new Date();
  return `${d.getFullYear()}-${String(d.getMonth() + 1).padStart(2, '0')}-${String(d.getDate()).padStart(2, '0')}`;
}
function fileStamp(kind) {
  const show = String((S.live && S.live.show) || '').replace(/[^\w.-]+/g, '_').replace(/^_+|_+$/g, '') || 'show';
  return `eos-follow-${kind}-${show}-${today()}`;
}
function bookSpot(book, i) {
  const s = (book.spots || [])[i];
  return { name: (s && s.name) || `Follow ${i + 1}`, op: (s && s.op) || '', color: (s && s.color) || '#94a3b8' };
}
function bookSteps(book, key, spot) {
  const e = book.cues && book.cues[key];
  return (e && e.steps && e.steps[String(spot + 1)]) || [];
}
function cueNumValue(n) { const v = parseFloat(n); return Number.isFinite(v) ? v : Infinity; }
// Cue keys of a notes book: first in cue-list order, then the ones not in the current cue list.
function orderedNoteKeys(book = S.notes) {
  const cues = book.cues || {};
  const known = new Set(S.cues.map((c) => c.key));
  const rest = Object.keys(cues).filter((k) => !known.has(k)).sort((a, b) =>
    (Number(cues[a].list) || 0) - (Number(cues[b].list) || 0) || cueNumValue(cues[a].number) - cueNumValue(cues[b].number));
  return S.cues.map((c) => c.key).filter((k) => cues[k]).concat(rest);
}
function noteCueInfo(book, key) {
  const c = cueByKey(key);
  const e = (book.cues && book.cues[key]) || {};
  return { list: c ? S.list : e.list, number: c ? c.number : e.number || '?', label: c ? c.label : e.label || '', inList: !!c };
}

// CSV: one row per step, opens in Excel / Numbers (BOM for accents, CRLF lines).
function csvCell(v) { v = String(v ?? ''); return /[",;\r\n]/.test(v) ? `"${v.replace(/"/g, '""')}"` : v; }
async function exportCsv() {
  const book = await api('GET', '/api/notes');
  const rows = [['list', 'cue', 'label', 'spot', 'spot name', 'step', 'when', 'action', 'target', 'size', 'color', 'intensity', 'text']];
  for (const key of orderedNoteKeys(book)) {
    const c = noteCueInfo(book, key);
    for (let sp = 0; sp < spotCount(); sp++) {
      bookSteps(book, key, sp).forEach((s, i, all) => rows.push([c.list, c.number, c.label, sp + 1, bookSpot(book, sp).name, i + 1,
        stepWhen(all, i), actionLabel(s.action), s.target, s.size, s.color, s.intensity, s.text]));
    }
  }
  downloadFile(`${fileStamp('notes')}.csv`, 'text/csv;charset=utf-8', '﻿' + rows.map((r) => r.map(csvCell).join(',')).join('\r\n') + '\r\n');
}

// Settings file: console + channels + follow spots. Network settings only applied when asked.
const NET_KEYS = ['dhcp', 'ip', 'mask', 'gateway'];
async function exportSettings() {
  const [config, book] = await Promise.all([api('GET', '/api/config'), api('GET', '/api/notes')]);
  const spots = Array.from({ length: MAX_SPOTS }, (_, i) => bookSpot(book, i));
  downloadFile(`${fileStamp('settings')}.json`, 'application/json',
    JSON.stringify({ format: 'eos-follow-settings', version: 1, config, spots }, null, 2));
}

async function readJsonFile(file) {
  try { return JSON.parse(await file.text()); } catch { return null; }
}

// Modal with Cancel / OK. onOk(dialog) may throw: the error is shown in the dialog, which stays open.
function showDialog(title, html, okLabel, onOk) {
  const d = $('fileDialog');
  d.innerHTML = `<form method="dialog" class="dlg">
    <h2 id="dlgTitle">${esc(title)}</h2>${html}
    <p class="dlg-error hidden" role="alert"></p>
    <div class="edit-bar dlg-buttons"><button class="btn" value="cancel">${t('Cancel')}</button><button class="btn primary" value="ok">${esc(okLabel)}</button></div>
  </form>`;
  const form = d.querySelector('form');
  form.onsubmit = async (e) => {
    const btn = e.submitter;
    if (!btn || btn.value !== 'ok') return;
    e.preventDefault();
    btn.disabled = true;
    try {
      await onOk(d);
      d.close();
    } catch (err) {
      const p = d.querySelector('.dlg-error');
      p.textContent = err.message;
      p.classList.remove('hidden');
      btn.disabled = false;
    }
  };
  d.showModal();
}

async function importSettings(file) {
  const j = await readJsonFile(file);
  if (!j || j.format !== 'eos-follow-settings' || !j.config) { toast(t('{file} is not an Eos Follow settings file', { file: file.name }), true); return; }
  const c = j.config;
  const spots = Array.isArray(j.spots) ? j.spots.slice(0, MAX_SPOTS) : null;
  showDialog(t('Load settings'), `
    <p><b>${esc(file.name)}</b></p>
    <dl class="kv">
      <dt>${t('Eos IP')}</dt><dd>${esc(c.eosName ? c.eosName + ' – ' : '')}${esc(c.eosIp) || '–'}</dd>
      <dt>${t('Cue list')}</dt><dd>${Number(c.cueList) ? esc(c.cueList) : t('follow active list')}</dd>
      <dt>${t('Channels')}</dt><dd>${(c.channels || []).length}</dd>
      <dt>${t('Follow spots')}</dt><dd>${spots ? spots.map((s) => esc(s.name)).join(', ') : '–'}</dd>
    </dl>
    <p>${t('This replaces the console, channel and follow-spot settings of this bridge. Notes are not changed.')}</p>
    <label class="check"><input type="checkbox" id="dlgNet"> ${t('Also apply the network settings ({net})', { net: c.dhcp ? 'DHCP' : t('static') + ' ' + esc(c.ip) })}</label>`,
  t('Load settings'), async (d) => {
    const cur = await api('GET', '/api/config');
    const cfg = { ...cur, ...c };
    if (!d.querySelector('#dlgNet').checked) NET_KEYS.forEach((k) => { cfg[k] = cur[k]; });
    const r = await api('PUT', '/api/config', cfg);
    if (spots) await api('PUT', '/api/spots', spots);
    S.setupDirty = false;
    await loadNotes();
    await loadConfig();
    toast(r.rebootRequired ? t('Settings loaded – restart the bridge for the network change') : t('Settings loaded'));
  });
}

// Where a cue of an imported file goes: same key if this bridge knows it, else the current cue with the same
// list/number (show re-recorded, new UIDs), else the file's key.
function importTarget(key, entry, book) {
  if (cueByKey(key) || (book.cues && book.cues[key])) return key;
  const c = S.cues.find((x) => String(x.number) === String(entry.number) && (entry.list == null || Number(entry.list) === Number(S.list)));
  return c ? c.key : key;
}

async function importNotes(file) {
  const j = await readJsonFile(file);
  if (!j || j.format !== 'eos-follow-notes' || !j.cues || typeof j.cues !== 'object') { toast(t('{file} is not an Eos Follow notes file', { file: file.name }), true); return; }
  const keys = Object.keys(j.cues);
  const counts = Array.from({ length: MAX_SPOTS }, (_, i) => keys.reduce((n, k) => n + bookSteps(j, k, i).length, 0));
  const total = counts.reduce((a, b) => a + b, 0);
  const inList = keys.filter((k) => cueByKey(importTarget(k, j.cues[k], S.notes))).length;
  const spotRows = counts.map((n, i) => `
    <label class="check"><input type="checkbox" data-spot="${i}" ${n ? 'checked' : ''}>
      <span class="spot-chip" style="background:${esc(bookSpot(j, i).color)}"></span>${i + 1} · ${esc(bookSpot(j, i).name)}
      <span class="muted">${n === 1 ? t('1 step') : t('{n} steps', { n })}</span></label>`).join('');
  showDialog(t('Load notes'), `
    <p><b>${esc(file.name)}</b>: ${t('{cues} cues, {steps} steps. {inList} of these cues are in the current cue list.', { cues: keys.length, steps: total, inList })}</p>
    <label class="check"><input type="radio" name="dlgMode" value="merge" checked> ${t('Merge – take only the spots ticked below, keep the others')}</label>
    <div class="dlg-spots" id="dlgSpots">${spotRows}</div>
    <label class="check"><input type="radio" name="dlgMode" value="replace"> ${t('Replace all notes of the current show (and the spot names)')}</label>
    <p>${t('Merge: each ticked spot is replaced by its steps from the file. Cues are matched by Eos UID, then by cue number.')}</p>`,
  t('Load notes'), async (d) => {
    if (d.querySelector('input[name="dlgMode"]:checked').value === 'replace') {
      await api('PUT', '/api/backup', j);
      toast(t('All notes replaced'));
      return;
    }
    const chosen = [...d.querySelectorAll('[data-spot]:checked')].map((x) => Number(x.dataset.spot));
    if (!chosen.length) throw new Error(t('Tick at least one spot'));
    const cur = await api('GET', '/api/notes');
    const cues = {};
    for (const [k, e] of Object.entries(cur.cues || {})) {
      const steps = { ...(e.steps || {}) };
      chosen.forEach((sp) => delete steps[sp + 1]);
      cues[k] = { ...e, steps };
    }
    for (const k of keys) {
      const src = j.cues[k];
      const t = importTarget(k, src, cur);
      if (!cues[t]) cues[t] = { list: src.list, number: src.number, label: src.label, steps: {} };
      chosen.forEach((sp) => { const s = bookSteps(j, k, sp); if (s.length) cues[t].steps[sp + 1] = s; });
    }
    for (const k of Object.keys(cues)) if (!Object.values(cues[k].steps).some((s) => s && s.length)) delete cues[k];
    await api('PUT', '/api/backup', { ...cur, cues });
    toast(t('Merged {spots}', { spots: chosen.map((sp) => bookSpot(cur, sp).name).join(', ') }));
  });
  // Spot ticks only apply to merge.
  const modes = $('fileDialog').querySelectorAll('input[name="dlgMode"]');
  const syncSpots = () => {
    const merge = $('fileDialog').querySelector('input[name="dlgMode"]:checked').value === 'merge';
    $('dlgSpots').querySelectorAll('input').forEach((x) => { x.disabled = !merge; });
  };
  modes.forEach((r) => { r.onchange = syncSpots; });
}

// Print: mode = spot index 0..9, 'each' (one page per spot with steps) or 'all' (every spot on one sheet).
function parsePrintMode(v) { return v === 'all' || v === 'each' ? v : Number(v); }
function printOptionsHtml() {
  return `<option value="all">${t('All spots on one sheet')}</option><option value="each">${t('Every spot – one page each')}</option>`
    + Array.from({ length: spotCount() }, (_, i) => `<option value="${i}">${esc(spotInfo(i).name)}${spotInfo(i).op ? ' – ' + esc(spotInfo(i).op) : ''}</option>`).join('');
}
// Details chosen in Setup › Print (per device); the #print deep link prints everything.
const PRINT_DETAILS = [['when', 'GO / in cue'], ['size', 'Size'], ['color', 'Color / frame'], ['intensity', 'Intensity'], ['text', 'Note']];
function printDetails() {
  if (S.printMode !== null) return ALL_DETAILS;
  return { ...ALL_DETAILS, ...prefs.get('printDetails', {}) };
}
function printStepsHtml(steps) {
  const d = printDetails();
  return `<ol class="ps-steps">${steps.map((s, i) => `<li>${d.when ? whenTag(stepWhen(steps, i), 'ps-when') + ' ' : ''}<span class="ps-act ${esc(s.action)}">${actionLabel(s.action)}</span>
    <span class="ps-main">${stepMainHtml(s, d)}</span>${stepMeta(s, d) ? ` <span class="ps-meta">${esc(stepMeta(s, d))}</span>` : ''}</li>`).join('')}</ol>`;
}
function printHeadHtml(title, sub) {
  const show = (S.live && S.live.show) || '';
  return `<header class="ps-head"><div class="ps-title">${title}</div>
    <div class="ps-sub">${sub ? sub + ' · ' : ''}${show ? t('Show') + ' ' + esc(show) + ' · ' : ''}${t('Cue list')} ${esc(S.list)} · ${t('printed')} ${esc(new Date().toLocaleString(LANG))}</div></header>`;
}
function cueCellHtml(c) {
  return `<td class="ps-cue">${esc(c.number)}</td><td class="ps-label">${esc(c.label)}${c.inList ? '' : ` <span class="ps-meta">(${t('not in cue list')})</span>`}</td>`;
}
function spotSheetHtml(sp) {
  const s = spotInfo(sp);
  const keys = orderedNoteKeys().filter((k) => stepsFor(k, sp).length);
  const rows = keys.map((k) => `<tr>${cueCellHtml(noteCueInfo(S.notes, k))}<td>${printStepsHtml(stepsFor(k, sp))}</td></tr>`).join('');
  return `<section class="sheet">${printHeadHtml(`<span class="ps-swatch" style="background:${esc(s.color)}"></span>${esc(s.name)}`, s.op ? t('Operator') + ' ' + esc(s.op) : '')}
    ${rows ? `<table class="ps-table"><thead><tr><th>${t('Cue')}</th><th>${t('Label')}</th><th>${t('Steps')}</th></tr></thead><tbody>${rows}</tbody></table>` : `<p>${t('No steps for this spot.')}</p>`}</section>`;
}
function allSheetHtml() {
  const keys = orderedNoteKeys().filter((k) => spotsWithNotes(k).length);
  const body = keys.map((k) => {
    const sps = spotsWithNotes(k).sort((a, b) => a - b);
    return `<tbody>${sps.map((sp, i) => `<tr class="${i ? '' : 'ps-first'}">${i ? '' : cueCellHtml(noteCueInfo(S.notes, k)).replace(/<td/g, `<td rowspan="${sps.length}"`)}
      <td class="ps-spot"><span class="ps-swatch" style="background:${esc(spotInfo(sp).color)}"></span>${esc(spotInfo(sp).name)}</td>
      <td>${printStepsHtml(stepsFor(k, sp))}</td></tr>`).join('')}</tbody>`;
  }).join('');
  return `<section class="sheet">${printHeadHtml(t('Follow spots – all cues'), '')}
    ${body ? `<table class="ps-table ps-all"><thead><tr><th>${t('Cue')}</th><th>${t('Label')}</th><th>${t('Spot')}</th><th>${t('Steps')}</th></tr></thead>${body}</table>` : `<p>${t('No steps yet.')}</p>`}</section>`;
}
function printHtml(mode) {
  if (mode === 'all') return allSheetHtml();
  if (mode === 'each') {
    const used = Array.from({ length: spotCount() }, (_, i) => i).filter((i) => orderedNoteKeys().some((k) => stepsFor(k, i).length));
    return used.length ? used.map(spotSheetHtml).join('') : allSheetHtml();
  }
  return spotSheetHtml(Math.min(spotCount() - 1, Math.max(0, mode || 0)));
}
function printSheet(mode) {
  $('print').innerHTML = printHtml(mode);
  window.print();
}
// Deep link #print/<1-10|all|each>: keeps the sheet rendered (for testing with headless Chromium --print-to-pdf).
function renderPrintLink() {
  if (S.printMode !== null) $('print').innerHTML = printHtml(S.printMode);
}

// ---- Language --------------------------------------------------------------

// Per device: re-renders everything in the new language, keeping unsaved Setup and Edit input.
function setLang(lang) {
  const keepSetup = S.view === 'setup' && S.setupDirty && $('eosIp');
  if (keepSetup) S.config = readSetup();
  saveLang(lang);
  applyStaticI18n();
  if (S.live) renderStatus(false);
  renderSpotSelect();
  renderCueList();
  S.followSig = '';
  renderFollow();
  renderEdit();
  updateWakeBtn();
  if (S.view === 'setup') { renderSetup(); S.setupDirty = !!keepSetup; }
}

// ---- Navigation ------------------------------------------------------------

function setView(view, push = true) {
  if (view === 'edit' && !loggedIn()) view = 'show';
  if (S.view === 'edit' && view !== 'edit' && S.edit.dirty) saveDraft().catch((e) => toast(t('Not saved: {err}', { err: e.message }), true));
  if (view !== 'follow') closeZoom();
  S.view = view;
  document.querySelectorAll('.tabs button').forEach((b) => b.setAttribute('aria-selected', String(b.dataset.view === view)));
  document.querySelectorAll('.view').forEach((v) => v.classList.toggle('active', v.id === 'view-' + view));
  $('saveWarn').hidden = !(S.live && S.live.saved === false && view !== 'follow');
  if (push) history.replaceState(null, '', view === 'follow' ? `#follow/${S.spot < 0 ? 'all' : S.spot + 1}` : '#' + view);
  if (view === 'show') { S.lastActiveKey = null; renderLiveCue(); }
  if (view === 'follow') { S.followSig = S.followScrolled = ''; renderFollow(); }
  if (view === 'edit') renderEdit();
  if (view === 'setup') renderSetup();
}

function readHash() {
  const [view, arg] = location.hash.replace('#', '').split('/');
  if (view === 'print') {
    S.printMode = arg === 'all' || arg === 'each' ? arg : Math.min(spotCount(), Math.max(1, Number(arg) || 1)) - 1;
    return 'setup';
  }
  if (view === 'follow' && arg) {
    S.spot = arg === 'all' ? -1 : Math.min(spotCount(), Math.max(1, Number(arg) || 1)) - 1;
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
$('fsToggle').onclick = () => { S.showSteps = !S.showSteps; prefs.set('showSteps', S.showSteps); renderCueList(); };
$('followBtn').onclick = () => { S.follow = true; S.lastActiveKey = null; renderLiveCue(); };
['wheel', 'touchmove'].forEach((ev) => window.addEventListener(ev, pauseFollow, { passive: true }));
window.addEventListener('scroll', updateFollowJump, { passive: true });
document.addEventListener('keydown', (e) => {
  if (e.key === 'Escape' && S.zoomKey) { closeZoom(); return; }
  if (S.view !== 'follow' || S.spot < 0 || !canEditSpot(S.spot) || document.querySelector('dialog[open]')
    || ['INPUT', 'SELECT', 'TEXTAREA'].includes(document.activeElement.tagName)) return;
  if (e.key === ' ' || e.key === 'ArrowRight' || e.key === 'Enter') { e.preventDefault(); stepCmd('next'); }
  if (e.key === 'ArrowLeft') { e.preventDefault(); stepCmd('prev'); }
});
document.addEventListener('visibilitychange', () => {
  if (document.visibilityState === 'visible' && wantWake && !wakeLock) acquireWake().then(updateWakeBtn);
});
window.addEventListener('beforeunload', (e) => { if (S.edit.dirty) { e.preventDefault(); e.returnValue = ''; } });
setInterval(refreshStatus, 5000);

applyStaticI18n();
updateWakeBtn();
renderSpotSelect();
S.wantView = readHash();  // #edit needs the login, which /api/whoami tells a moment later
setView(S.wantView, false);
connectEvents();
loadMe();
$('whoBtn').onclick = showLogin;
