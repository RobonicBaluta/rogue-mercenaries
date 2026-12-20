'use strict';
// The Roadmap's Voices view (voices_desk.py is the server's side; roadmap merchant-x-announcer-voice, the user's idea on the
// workshop, 2026-12-20: "prepare for me a way to have different options and generate voicelines using AI ... so I can have
// them say what we need", and "more merchants and announcers in shop"). Every pack's lines to hear and change, a line made
// in several voices at once to keep the best, a new pack for the SHOP. Each making is a job this page follows. The user's own
// sound files are lines too (20 Dec: "a way to add myself voices like audio, like we do with albums"): dropped on a moment, on
// a line in place of its made voice, or on a pack, which sorts them by their names. A voice, a moment or a line is turned off
// and on again ("can I also take out or deactivate existing ones?", 20 Dec): what is off stays here to hear, the game skips it.
// Loaded after the page's own script: el, api, busy, toast, ago, R and $ are the page's.
const VO = { data: null, at: 0, loading: false, err: '', jobs: [], started: new Set(), poll: null, open: '', voice: {},
  fresh: { kind: 'merchant', name: '', who: '', price: 150, color: '#888888', own: false, voice: 'bm_george', speed: 1, pitch: 0, fx: 'room' },
  up: { items: [], running: false, done: 0, failed: [] }, num: {}, standIn: { of: '', by: '' },
  text: 'Arena five. Subjects released.', pick: new Set(['am_onyx', 'bf_isabella', 'bm_george', 'am_fenrir']), speed: 1, pitch: 0, fx: 'none',
  // The voice maker (the user, 20 Dec: "I want to get an AI voice maker ... so I can make announcers not directly from
  // Wesker"): a voice described in words, or Kokoro's voices mixed by hand, made in variations to pick from.
  design: { describe: 'a deep, cold British man over a facility PA', text: 'Arena twelve. No survivors.',
    mix: [{ voice: 'bm_lewis', w: 55 }, { voice: 'bm_george', w: 30 }, { voice: 'bm_daniel', w: 15 }], speed: 0.94, pitch: -3, fx: 'pa' } };

document.head.append(el('style', {}, `
.vo .vohow { max-width: 92ch; }
.vo .vojob { color: var(--blue); font-size: 13px; margin: 0 0 10px; }
.vo .vojob::before { content: ""; display: inline-block; width: 7px; height: 7px; margin-right: 7px; border-radius: 50%; background: var(--blue); animation: pulse 1.3s ease-in-out infinite; }
.vo .vomakers { grid-template-columns: repeat(auto-fit, minmax(min(340px, 100%), 1fr)); align-items: start; padding-bottom: 12px; }
.vo .vomake { --wc: var(--gold); gap: 10px; }
.vo .vomake textarea { min-height: 62px; resize: vertical; }
.vo .vomake textarea, .vo .vomake input:not([type]) { box-sizing: border-box; width: 100%; }
.vo textarea, .vo select, .vo input:not([type]), .vo input[type="number"] { box-sizing: border-box; background: var(--bg); color: var(--text); border: 1px solid var(--line); border-radius: 4px; padding: 5px 8px; font: 13px "Segoe UI", system-ui, sans-serif; }
.vo input[type="range"] { width: 100%; min-width: 0; accent-color: var(--gold); }
.vo > h3 { margin: 14px 18px 0; }
.vo > .hint, .vo > .vojob { margin-left: 18px; margin-right: 18px; }
.vo .vochips { display: flex; flex-wrap: wrap; gap: 4px; }
.vo .vochips button { font-size: 12px; padding: 3px 8px; background: var(--raised); color: var(--text); border: 1px solid var(--line); border-radius: 4px; }
.vo .vochips button[aria-pressed="true"] { background: var(--gold, #c9a227); color: #111; border-color: var(--gold, #c9a227); }
.vo .vorow { display: flex; flex-wrap: wrap; gap: 10px; align-items: center; font-size: 13px; }
.vo .vorow label { display: flex; gap: 6px; align-items: center; }
.vo audio { height: 30px; max-width: 100%; }
.vo .voopt { display: grid; grid-template-columns: minmax(110px, max-content) minmax(180px, 1fr) auto; gap: 6px 10px; align-items: center; font-size: 13px; }
.vo .voopt .voacts { display: flex; flex-wrap: wrap; gap: 4px; }
.vo .voopt select, .vo .vopack select { max-width: 200px; }
.vo .vopack { border-left: 4px solid var(--pc, #888); }
.vo .vopacks { grid-auto-flow: dense; }
.vo .vopack.open { grid-column: 1 / -1; }
.vo .vopack h4 { margin: 4px 0; }
.vo .vofacts { color: var(--dim); font-size: 12px; margin: 0 0 6px; }
.vo .vomoment { border-top: 1px solid rgba(255,255,255,.08); padding: 6px 0; }
.vo .vomoment > b { font-size: 12px; color: var(--dim); text-transform: uppercase; letter-spacing: .04em; }
.vo .vodrop { border: 1px dashed #5b4a35; border-radius: 7px; padding: 12px 14px; background: #19150f; display: flex; gap: 12px; align-items: center; flex-wrap: wrap; margin: 6px 0; }
.vo .vodrop > div { flex: 1; min-width: 200px; }
.vo .vodrop b { display: block; font: 600 13px Bahnschrift, sans-serif; letter-spacing: .1em; color: var(--gold); text-transform: uppercase; }
.vo .vodrop span { font-size: 12px; color: var(--dim); }
.vo .voaway { display: flex; gap: 12px; align-items: flex-start; margin: 10px 18px 0; padding: 9px 12px; border: 1px solid var(--red); border-radius: 6px; font-size: 13px; overflow-wrap: anywhere; }
.vo .voaway > div { flex: 1; display: grid; gap: 3px; }
.vo .over { outline: 2px dashed var(--gold); outline-offset: 2px; background: #2a2114; }
.vo .vomoment { border-radius: 4px; }
.vo .vohead { display: flex; flex-wrap: wrap; gap: 6px 10px; align-items: center; }
.vo .vohead b { font-size: 12px; color: var(--dim); text-transform: uppercase; letter-spacing: .04em; margin-right: auto; }
.vo .btn.small { padding: 3px 9px; font-size: 12px; }
.vo .vorec { grid-column: 1 / -1; display: flex; flex-wrap: wrap; gap: 4px 8px; align-items: center; font-size: 12px; color: var(--dim); padding: 0 0 4px 8px; border-left: 2px solid var(--gold); }
.vo .vorec select { padding: 2px 6px; font-size: 12px; }
.vo .vorec .file { overflow-wrap: anywhere; }
.vo .voown { display: flex; gap: 8px; align-items: center; font-size: 13px; }
.vo .votake { display: grid; grid-template-columns: minmax(0, 1fr) minmax(0, 300px) auto; gap: 4px 8px; align-items: center; font-size: 13px; margin: 3px 0; }
.vo .votake input { width: 100%; }
.vo .votake .stale { color: #f0b2a4; font-size: 11px; }
.vo .voacts { display: flex; flex-wrap: wrap; gap: 4px; }
.vo .vooff { font-size: 11px; padding: 2px 7px; border-radius: 9px; background: rgba(192,74,48,.2); color: #f0b2a4; white-space: nowrap; text-transform: none; letter-spacing: 0; }
.vo .vopack.off { --pc: #5a5148 !important; }
.vo .vopack.off > h4, .vo .vopack.off > p, .vo .votake.off > input, .vo .votake.off > span, .vo .vomoment.off .votake > input, .vo .vomoment.off .votake > span { color: var(--dim); }
.vo .votake.off > input, .vo .votake.off > span:first-child, .vo .vomoment.off .votake > input { text-decoration: line-through; }
.vo .vostand { display: flex; flex-wrap: wrap; gap: 6px 10px; align-items: center; font-size: 13px; padding: 8px 10px; border: 1px solid var(--line); border-radius: 6px; }
.vo .vosets { display: grid; gap: 12px; padding: 12px 18px 0; }
.vo .vosets:empty { display: none; }
.vo .vomix { display: grid; grid-template-columns: minmax(0, 1.4fr) minmax(0, 1fr) 3em; gap: 6px 10px; align-items: center; font-size: 13px; }
.vo .vomix select { width: 100%; min-width: 0; }
.vo .vomix output { color: var(--dim); text-align: right; }
.vo .voread { display: flex; flex-wrap: wrap; gap: 4px; margin: 0 0 6px; }
.vo .voread span { font-size: 11px; padding: 2px 7px; border-radius: 9px; background: rgba(201,162,39,.16); color: var(--gold, #c9a227); }
@media (max-width: 700px) { .vo .voopt, .vo .votake { grid-template-columns: minmax(0, 1fr); } .vo .btn.small { min-height: 36px; padding: 5px 12px; } .vo > h3 { margin: 12px 12px 0; } .vo > .hint, .vo > .vojob { margin-left: 12px; margin-right: 12px; } .vo .vosets { padding: 10px 12px 0; } .vo .vochips button { min-height: 34px; padding: 4px 10px; } }
`));

// Left behind by a field being typed in: painted once it is left (after the click that left it).
document.addEventListener('focusout', () => { if (VO.behind) setTimeout(() => { if (VO.behind && !S.busy) voPaint(); }, 400); });

function renderVoices() {
  if (!VO.loading && (!VO.data || Date.now() - VO.at > 20000)) voLoad();
  voPaint();
}

async function voLoad() {
  VO.loading = true;
  try {
    VO.data = await api('/api/voices');
    VO.at = Date.now();
    VO.err = '';
    voJobs(VO.data.jobs || []);
  } catch (e) {
    VO.err = e.message;
  } finally {
    VO.loading = false;
    voPaint();
  }
}

function voJobs(jobs) {
  let ended = false;
  for (const j of jobs) {
    const was = VO.jobs.find((o) => o.id === j.id);
    if (j.state !== 'running' && ((was && was.state === 'running') || (!was && VO.started.has(j.id)))) {
      VO.started.delete(j.id);
      ended = true;
      if (j.state === 'failed') toast(`Voices: ${j.label} did not work. ${j.error}`, 'err');
      else if (!document.querySelector('.toast.err')) toast(`Voices: ${j.label}: done`, 'good');  // a refusal on the page stays
    }
  }
  VO.jobs = jobs;
  if (ended) VO.at = 0;  // read the packs and options again
  if (jobs.some((j) => j.state === 'running')) {
    if (!VO.poll) VO.poll = setTimeout(async () => {
      VO.poll = null;
      try { voJobs((await api('/api/voices/jobs')).jobs || []); } catch { /* the next poll */ }
      if (VO.at === 0) await voLoad(); else voPaint();
    }, 1500);
  }
}

// One thing at a time: a click just after a line was edited waits for the edit instead of being lost (busy() drops it).
async function voIdle() {
  for (let i = 0; i < 100 && S.busy; i++) await new Promise((ok) => setTimeout(ok, 100));
}

async function voStart(btn, label, path, body) {
  await voIdle();
  const j = await busy(btn, label, () => api(path, body));
  if (!j) return voLoad();  // refused: the page may be behind what is there
  if (j.job) {
    VO.started.add(j.job.id);
    voJobs([j.job, ...VO.jobs.filter((o) => o.id !== j.job.id)]);
  }
  VO.at = 0;
  await voLoad();
}

// A voice, moment or line turned off or on: the config alone changes, nothing is made.
async function voSwitch(btn, path, body, said) {
  await voIdle();
  if (!await busy(btn, '…', () => api(path, body))) return voLoad();
  toast(said, 'good');
  VO.at = 0;
  await voLoad();
}

const voFile = (f) => '/api/voices/file?f=' + encodeURIComponent(f) + '&t=' + VO.at;
const voVoiceName = (id) => ((VO.data && VO.data.voices.find((v) => v.id === id)) || { label: id }).label;
const voMixName = (v) => (v.mix && Object.keys(v.mix).length >= 2
  ? Object.entries(v.mix).map(([k, w]) => `${w}% ${k.slice(3, 4).toUpperCase()}${k.slice(4)}`).join(' + ') : voVoiceName(v.voice));
const voFacts = (v) => [voMixName(v), `speed ${v.speed}`, `pitch ${v.pitch > 0 ? '+' : ''}${v.pitch}`, ((VO.data || {}).fx || {})[v.fx] || v.fx].join(' · ');
// The maker's mixer as a voice: {voice, mix, speed, pitch, fx} (a mix of one is that voice).
function voDesignVoice() {
  const g = VO.design;
  const rows = g.mix.filter((r) => r.voice && r.w > 0);
  const mix = Object.fromEntries(rows.map((r) => [r.voice, r.w]));
  const voice = rows.length ? rows.slice().sort((a, b) => b.w - a.w)[0].voice : 'am_onyx';
  return { voice, mix: rows.length >= 2 ? mix : {}, speed: g.speed, pitch: g.pitch, fx: g.fx };
}
// A made voice into the mixer, to make variations of it.
function voToMixer(spec) {
  const mix = spec.mix && Object.keys(spec.mix).length ? Object.entries(spec.mix).map(([voice, w]) => ({ voice, w })) : [{ voice: spec.voice, w: 100 }];
  while (mix.length < 3) mix.push({ voice: '', w: 20 });
  Object.assign(VO.design, { mix, speed: spec.speed, pitch: spec.pitch, fx: spec.fx });
}

function voPaint() {
  if (S.sec !== 'roadmap' || R.view !== 'voices' || R.open) return;
  const body = $('#roadbody');
  if (!VO.data) {
    body.replaceChildren(el('div', { class: VO.err ? 'empty' : 'empty spin', text: VO.err || 'Reading the voices…' }));
    return;
  }
  // A field being typed in keeps its place: the page is painted again only between edits.
  if (document.activeElement && body.contains(document.activeElement) && ['INPUT', 'TEXTAREA', 'SELECT'].includes(document.activeElement.tagName)) {
    VO.behind = true;
    return;
  }
  VO.behind = false;
  const d = VO.data;
  const running = VO.jobs.find((j) => j.state === 'running');
  const q = R.q.toLowerCase();
  const packs = d.packs.filter((p) => !q || [p.name, p.who, p.id].some((x) => String(x || '').toLowerCase().includes(q)));
  body.replaceChildren(el('div', { class: 'vo' },
    el('div', { class: 'wtools' },
      el('span', { class: 'hint vohow', text: 'The Merchant\'s and the announcer\'s voices, made on this PC by Kokoro (an open-source voice model with voices of its own: no actor\'s voice is copied). Make a new voice (describe it, or mix Kokoro\'s voices into one that is nobody\'s), hear the packs, keep the voice you like for a pack, change what they say. Or add your own sound files: open a pack and drop them in, or make a pack of your own recordings. Turn off a whole voice, a moment or one line, and on again when you like: what is off stays here, the game skips it. Put them in my game to hear a change on this PC now; changes also go in the next package (configs/voices.json, build/voices; your files stay in core/voices).' }),
      d.game ? el('button', { type: 'button', class: 'btn' + (d.game === 'differs' ? ' primary' : ''), disabled: d.game === 'same' || Boolean(running),
        title: d.game === 'same' ? 'This PC\'s game has these voices already' : 'voices.json and the sound files into this PC\'s Resident Evil 5 (closed), to hear a change before the next package',
        onclick: async (e) => {
          const r = await busy(e.target, 'Copying…', () => api('/api/voices/to-game', {}));
          if (r) toast(`In your game: voices.json${r.copied ? ` and ${r.copied} sound file${r.copied > 1 ? 's' : ''}` : ''}. Heard from its next start.`, 'good');
          await voLoad();
        } }, d.game === 'same' ? 'In my game' : 'Put them in my game') : null,
      el('button', { type: 'button', class: 'btn', onclick: (e) => busy(e.target, 'Reading…', voLoad) }, 'Read again')),
    !d.ready ? el('p', { class: 'hint warn', text: 'Kokoro is not set up on this PC (E:\\Tools\\kokoro-venv): the lines can be heard, not made.' }) : null,
    running ? el('p', { class: 'vojob', text: `${running.label}: ${running.step}` }) : null,
    voUploading(),
    el('div', { class: 'wgrid vomakers' }, voDesignCard(d), voMakeCard(d), voNewPackCard(d)),
    d.options.length ? el('h3', { text: 'Options made' }) : null,
    el('div', { class: 'vosets' }, d.options.map((s) => voOptionSet(d, s))),
    el('h3', { text: `Packs (${d.packs.length})` }),
    el('div', { class: 'wgrid vopacks' }, packs.map((p) => voPackCard(d, p)))));
}

// ---- the user's own sound files: one at a time, then the pack's lines made once.
const voAccept = () => [...((VO.data || {}).types || []), 'audio/*'].join(',');
function voUploading() {
  const u = VO.up;
  const left = u.items.length;
  // What was not added stays on the page till it is closed: a toast would go as the next one comes.
  return [u.failed.length ? el('div', { class: 'voaway', role: 'alert' },
    el('div', {}, el('b', { text: `Not added (${u.failed.length})` }), u.failed.map((why) => el('div', { text: why }))),
    el('button', { type: 'button', class: 'btn small', onclick: () => { u.failed = []; voPaint(); } }, 'OK')) : null, left ? el('p', { class: 'vojob', text: `Adding ${u.items[0].name} (${u.done + 1} of ${u.done + left})` }) : null];
}
function voAdd(files, to) {
  const d = VO.data;
  const away = VO.up.failed;
  for (const f of files) {
    const name = f.file.name;
    if (name.startsWith('.')) continue;
    if (!d.types.some((t) => name.toLowerCase().endsWith(t))) away.push(`${name}: not a sound file (${d.types.join(' ')})`);
    else if (f.file.size > d.most) away.push(`${name}: over ${Math.round(d.most / 1048576)} MB`);
    else VO.up.items.push({ ...to, name, path: f.path || name, file: f.file });
  }
  if (VO.up.items.length) voPump();
  else voPaint();
}
async function voPump() {
  const u = VO.up;
  if (u.running) return;
  u.running = true;
  const packs = new Set();
  const placed = [];
  try {
    while (u.items.length) {
      const it = u.items[0];
      voPaint();
      try {
        const q = new URLSearchParams({ pack: it.pack, name: it.name, path: it.path, moment: it.moment || '', key: it.key || '', ...(it.key ? { was: it.was } : {}) });
        const r = await fetch(`/api/voices/upload?${q}`, { method: 'POST', headers: { 'X-Bugdesk': '1', 'Content-Type': 'application/octet-stream' }, body: it.file });
        const j = await r.json().catch(() => ({ error: r.statusText }));
        if (!r.ok) throw new Error(j.error || r.statusText);
        packs.add(j.pack);
        placed.push(`${j.name} → ${j.where}`);
      } catch (e) { u.failed.push(e.message); }
      u.items.shift();
      u.done += 1;
    }
  } finally {
    u.running = false;
    u.done = 0;
  }
  if (placed.length) toast(`Added: ${placed.slice(0, 5).join('; ')}${placed.length > 5 ? ` and ${placed.length - 5} more` : ''}`, 'good');
  await voLoad();
  for (const p of packs) await voMakeSoon(p);
}
// The pack made once the running job has ended (a pack of only new files takes a second or two).
async function voMakeSoon(pack) {
  for (let i = 0; i < 400; i++) {
    const jobs = (await api('/api/voices/jobs').catch(() => ({ jobs: [] }))).jobs || [];
    if (!S.busy && !jobs.some((j) => j.state === 'running')) break;
    voJobs(jobs);
    await new Promise((ok) => setTimeout(ok, 1500));
  }
  await voStart(null, '', '/api/voices/make', { pack });
}
// A place files can be dropped on: {pack, moment, key}.
function voDropOn(node, to) {
  if (!VO.data.types) return node;  // the desk from before the sound files: see voPackCard
  node.addEventListener('dragover', (e) => { if (hasFiles(e)) { e.preventDefault(); e.stopPropagation(); node.classList.add('over'); } });
  node.addEventListener('dragleave', (e) => { if (!node.contains(e.relatedTarget)) node.classList.remove('over'); });
  node.addEventListener('drop', (e) => {
    if (!hasFiles(e)) return;
    e.preventDefault();
    e.stopPropagation();
    node.classList.remove('over');
    const entries = [...(e.dataTransfer.items || [])].filter((i) => i.kind === 'file').map((i) => (i.webkitGetAsEntry ? i.webkitGetAsEntry() : null));
    const plain = [...e.dataTransfer.files];
    (async () => {
      const files = [];
      if (entries.length && entries.every(Boolean)) for (const entry of entries) files.push(...await walkEntry(entry));
      else files.push(...plain.map((f) => ({ file: f, path: f.name })));
      if (to.key && files.length > 1) return toast('One file for one line: drop the others on the moment', 'err');
      voAdd(files, to);
    })().catch((err) => toast(`Could not read what was dropped: ${err.message}`, 'err'));
  });
  return node;
}
function voChoose(to, many) {
  const input = el('input', { type: 'file', accept: voAccept() });
  input.multiple = many;
  input.addEventListener('change', () => voAdd([...input.files].map((f) => ({ file: f, path: f.name })), typeof to === 'function' ? to() : to));
  input.click();
}

function voVoiceFields(v, onChange) {
  const mixed = v.mix && Object.keys(v.mix).length >= 2;
  // A mixed voice shows its mix; picking one voice instead drops it.
  const sel = el('select', { 'aria-label': 'Voice', onchange: (e) => { if (e.target.value === '') return; onChange('mix', {}); onChange('voice', e.target.value); } },
    mixed ? el('option', { value: '', selected: true, text: `Mix: ${voMixName(v)}` }) : null,
    VO.data.voices.map((o) => el('option', { value: o.id, selected: !mixed && o.id === v.voice, text: o.label })));
  const fx = el('select', { 'aria-label': 'Sound', onchange: (e) => onChange('fx', e.target.value) },
    Object.entries(VO.data.fx).map(([k, label]) => el('option', { value: k, selected: k === v.fx, text: label })));
  const speed = el('input', { type: 'number', min: '0.6', max: '1.6', step: '0.02', value: String(v.speed), style: 'width: 5em', onchange: (e) => onChange('speed', +e.target.value) });
  const pitch = el('input', { type: 'number', min: '-6', max: '6', step: '0.5', value: String(v.pitch), style: 'width: 5em', onchange: (e) => onChange('pitch', +e.target.value) });
  return el('div', { class: 'vorow' }, sel, el('label', {}, 'Speed', speed), el('label', {}, 'Pitch', pitch), el('label', {}, 'Sound', fx));
}

function voMakeCard(d) {
  const text = el('textarea', { 'aria-label': 'The line', maxlength: '160', value: VO.text, oninput: (e) => { VO.text = e.target.value; } });
  text.value = VO.text;
  const chips = el('div', { class: 'vochips' }, d.voices.map((v) => el('button', {
    type: 'button', 'aria-pressed': String(VO.pick.has(v.id)), title: v.id,
    onclick: (e) => {
      if (VO.pick.has(v.id)) VO.pick.delete(v.id);
      else if (VO.pick.size < 8) VO.pick.add(v.id);
      else return toast('At most 8 voices at once', 'err');
      e.target.setAttribute('aria-pressed', String(VO.pick.has(v.id)));
    } }, v.label)));
  const how = el('div', { class: 'vorow' },
    el('label', {}, 'Speed', el('input', { type: 'number', min: '0.6', max: '1.6', step: '0.02', value: String(VO.speed), style: 'width: 5em', onchange: (e) => { VO.speed = +e.target.value; } })),
    el('label', {}, 'Pitch', el('input', { type: 'number', min: '-6', max: '6', step: '0.5', value: String(VO.pitch), style: 'width: 5em', onchange: (e) => { VO.pitch = +e.target.value; } })),
    el('label', {}, 'Sound', el('select', { onchange: (e) => { VO.fx = e.target.value; } },
      Object.entries(d.fx).map(([k, label]) => el('option', { value: k, selected: k === VO.fx, text: label })))));
  return el('div', { class: 'wcard vomake' },
    el('h4', { text: '＋ Make a line in several voices' }),
    el('p', { class: 'hint', text: 'Write what they should say, pick up to 8 voices, then hear them side by side below and keep one: as a pack\'s voice, or as a new take of a moment. About 5 s a voice.' }),
    text, chips, how,
    el('div', {}, el('button', { type: 'button', class: 'btn primary', disabled: !d.ready,
      onclick: (e) => voStart(e.target, 'Starting…', '/api/voices/options', { text: VO.text, voices: [...VO.pick], speed: VO.speed, pitch: VO.pitch, fx: VO.fx }) }, 'Make the options')));
}

function voDesignCard(d) {
  const g = VO.design;  // kept while the page repaints
  const describe = el('textarea', { 'aria-label': 'Describe the voice', maxlength: '200', placeholder: 'a deep, cold British man over a facility PA',
    oninput: (e) => { g.describe = e.target.value; } });
  describe.value = g.describe;
  const line = el('input', { 'aria-label': 'The line', maxlength: '160', value: g.text, oninput: (e) => { g.text = e.target.value; } });
  const mixer = el('div', { class: 'vomix' }, g.mix.map((r, i) => {
    const out = el('output', { text: r.voice ? `${r.w}%` : '' });
    return [
      el('select', { 'aria-label': `Voice ${i + 1}`, onchange: (e) => { r.voice = e.target.value; out.textContent = r.voice ? `${r.w}%` : ''; } },
        el('option', { value: '', selected: !r.voice, text: i ? '(none)' : '(pick a voice)' }),
        d.voices.map((o) => el('option', { value: o.id, selected: o.id === r.voice, text: o.label }))),
      el('input', { type: 'range', min: '5', max: '100', step: '5', value: String(r.w), 'aria-label': `Voice ${i + 1}'s share`,
        oninput: (e) => { r.w = +e.target.value; out.textContent = r.voice ? `${r.w}%` : ''; } }),
      out,
    ];
  }));
  const how = el('div', { class: 'vorow' },
    el('label', {}, 'Speed', el('input', { type: 'number', min: '0.6', max: '1.6', step: '0.02', value: String(g.speed), style: 'width: 5em', onchange: (e) => { g.speed = +e.target.value; } })),
    el('label', {}, 'Pitch', el('input', { type: 'number', min: '-6', max: '6', step: '0.5', value: String(g.pitch), style: 'width: 5em', onchange: (e) => { g.pitch = +e.target.value; } })),
    el('label', {}, 'Sound', el('select', { onchange: (e) => { g.fx = e.target.value; } },
      Object.entries(d.fx).map(([k, label]) => el('option', { value: k, selected: k === g.fx, text: label })))));
  const make = (btn, body) => voStart(btn, 'Starting…', '/api/voices/design', { text: g.text, ...body });
  return el('div', { class: 'wcard vomake' },
    el('h4', { text: '＋ Make a new voice' }),
    el('p', { class: 'hint', text: 'Describe the voice in a few words (deep, cold, calm, warm, rough, old, young, bright, excited; British or American; a man or a woman; slow or fast; a hall, a PA, a radio, a machine) and get 6 voices near it, or mix up to three of Kokoro\'s voices yourself. A mix is a new voice, nobody\'s. Keep the one you like for a pack, or put it back in the mixer to make more like it. About 5 s a voice.' }),
    describe,
    el('div', {}, el('button', { type: 'button', class: 'btn primary', disabled: !d.ready,
      onclick: (e) => make(e.target, { describe: g.describe, count: 6 }) }, 'Make 6 from my words')),
    el('b', { class: 'hint', text: 'Or mix it yourself' }), mixer, how,
    el('label', { class: 'vorow' }, 'What they say', line),
    el('div', { class: 'vorow' },
      el('button', { type: 'button', class: 'btn', disabled: !d.ready, onclick: (e) => make(e.target, { base: voDesignVoice(), count: 6 }) }, 'Make 6 near this mix'),
      el('button', { type: 'button', class: 'btn', disabled: !d.ready, onclick: (e) => make(e.target, { base: voDesignVoice(), count: 1 }) }, 'Hear just this mix')));
}

function voOptionSet(d, s) {
  const madeHere = d.packs.filter((p) => !(p.voice || {}).model || p.voice.model === 'kokoro');  // not RE4's recordings
  const packOpts = (kind) => madeHere.filter((p) => !kind || p.kind === kind).map((p) => el('option', { value: p.id, text: p.name }));
  // Made for each row: one list of nodes would move from row to row and stay only in the last.
  const momentOpts = () => madeHere.flatMap((p) => p.moments.filter((m) => m.list).map((m) => el('option', { value: `${p.id}|${m.moment}`, text: `${p.name}: ${m.name}` })));
  return el('div', { class: 'wcard' },
    el('div', { class: 'top' }, el('span', { class: 'wstate', text: `“${s.text}”` }), el('span', { text: ago(new Date(s.at * 1000).toISOString()) })),
    s.specs
      ? [s.describe ? el('p', { class: 'vofacts', text: `Made from: “${s.describe}”` }) : el('p', { class: 'vofacts', text: 'Made near a mix' }),
        (s.read || []).length ? el('div', { class: 'voread' }, s.read.map((r) => el('span', { text: r }))) : null]
      : el('p', { class: 'vofacts', text: `speed ${s.speed} · pitch ${s.pitch} · ${d.fx[s.fx] || s.fx}` }),
    s.files.length ? null : el('p', { class: 'hint', text: 'Being made…' }),
    el('div', { class: 'voopt' }, s.files.map((f) => {
      const pack = el('select', { 'aria-label': 'Pack' }, packOpts());
      const where = el('select', { 'aria-label': 'Moment' }, momentOpts());
      const made = f.spec ? [
        el('button', { type: 'button', class: 'btn', title: 'This voice in the mixer above, to make more like it',
          onclick: () => { voToMixer(f.spec); voPaint(); toast('In the mixer: change it or make 6 near it', 'good'); } }, 'Put in the mixer'),
        el('button', { type: 'button', class: 'btn', title: 'A new Merchant or announcer with this voice (the card on the right)',
          onclick: () => { Object.assign(VO.fresh, { voice: f.spec.voice, mix: f.spec.mix || {}, speed: f.spec.speed, pitch: f.spec.pitch, fx: f.spec.fx }); voPaint(); toast('The new pack card has this voice: name it and add it', 'good'); } }, 'New pack with it'),
      ] : [];
      return [
        el('b', { text: f.label || voVoiceName(f.voice), title: f.voice }),
        el('audio', { controls: true, preload: 'none', src: voFile(f.file) }),
        el('div', { class: 'voacts' }, made,
          pack, el('button', { type: 'button', class: 'btn', title: 'This voice, speed, pitch and sound for the whole pack (its lines made again)',
            onclick: (e) => voStart(e.target, 'Keeping…', '/api/voices/keep', { set: s.set, voice: f.voice, as: 'voice', pack: pack.value }) }, 'Use as its voice'),
          where, el('button', { type: 'button', class: 'btn', title: 'This line as a new take of that moment (said in the pack\'s own voice)',
            onclick: (e) => {
              const [p, m] = where.value.split('|');
              return voStart(e.target, 'Adding…', '/api/voices/keep', { set: s.set, voice: f.voice, as: 'take', pack: p, moment: m });
            } }, 'Add as a take')),
      ];
    })));
}

function voPackCard(d, p) {
  const open = VO.open === p.id;
  const v = VO.voice[p.id] || (VO.voice[p.id] = { ...p.voice });  // kept while the page repaints
  const kind = p.kind === 'merchant' ? 'Merchant' : 'Announcer';
  const recorded = p.own ?? Boolean((p.voice || {}).model && p.voice.model !== 'kokoro');  // recordings alone: RE4's Merchant, a pack of the user's own files
  const can = Boolean(d.types);  // this page is read from disk, its server runs on from before a landing until the desk restarts
  const made = p.moments.flatMap((m) => m.takes).filter((t) => t.file).length;
  const all = p.moments.flatMap((m) => m.takes).length;
  // A recording's row: the file, its sound, and the way back. A line without one: a button for a file in its place.
  const recRow = (m, t) => el('div', { class: 'vorec' },
    el('span', { class: 'file', text: `Your file: ${t.rec.name}`, title: t.rec.here ? 'Kept in core/voices' : 'Its file is not on this PC' }),
    el('label', {}, 'Sound ', el('select', { 'aria-label': `${t.rec.name}: its sound`, disabled: !d.ready,
      onchange: (e) => { e.target.blur(); return voStart(null, '', '/api/voices/recording', { pack: p.id, moment: m.moment, key: t.key, was: t.text, fx: e.target.value }); } },
      Object.entries(d.fx).map(([k, label]) => el('option', { value: k, selected: k === t.rec.fx, text: k === 'none' ? 'As recorded' : label })))),
    el('button', { type: 'button', class: 'btn small', disabled: !d.ready, title: 'The file moves to core/voices/.removed',
      onclick: (e) => voStart(e.target, 'Removing…', '/api/voices/recording', { pack: p.id, moment: m.moment, key: t.key, was: t.text, remove: true }) },
    t.rec.own ? 'Remove' : 'Back to the made voice'));
  // Off and on again, and a made line taken out. A pattern's row ("Each arena") has neither: its moment's switch is above it.
  const lineActs = (m, t) => {
    if (!t) return null;
    const said = (t.text || '').length > 60 ? `${t.text.slice(0, 57)}…` : t.text;
    const list = [];
    if (d.switches && t.key !== 'each' && !m.off) list.push(el('button', { type: 'button', class: 'btn small', 'aria-pressed': String(Boolean(t.off)),
      title: t.off ? 'The game says it again, from the next package' : 'The game skips it, from the next package; it stays here',
      onclick: (e) => voSwitch(e.target, '/api/voices/switch-line', { pack: p.id, moment: m.moment, key: t.key, was: t.text, off: !t.off }, t.off ? `On again: “${said}”` : `Off: “${said}”`) },
    t.off ? 'Turn on' : 'Turn off'));
    if (m.list && !recorded && !(t.rec && t.rec.own)) {
      const last = m.takes.length === 1;
      list.push(el('button', { type: 'button', class: 'btn small', disabled: !d.ready || last, title: last ? 'The moment\'s last take: turn the moment off instead' : 'Take the line out for good (Turn off keeps it here)',
        onclick: (e) => confirm(`Take out “${t.text}”? Turn off keeps it here instead.`) && voStart(e.target, 'Removing…', '/api/voices/line', { pack: p.id, moment: m.moment, key: t.key, was: t.text, text: '' }) }, 'Remove'));
    }
    return list;
  };
  const takeRow = (m, t, edit) => {
    const row = el('div', { class: 'votake' + (t && t.off ? ' off' : '') }, takeParts(m, t, edit));
    return t ? voDropOn(row, { pack: p.id, moment: m.moment, key: t.key, was: t.text }) : row;
  };
  const takeParts = (m, t, edit) => [
    edit ? el('input', { value: edit.text, maxlength: '160', 'aria-label': `${m.name}: ${edit.label}`, title: edit.label,
      onchange: (e) => {
        e.target.blur();
        const was = edit.text;
        edit.text = e.target.value.trim().split(/\s+/).join(' ');  // what its row's buttons act on, till the page is read again
        if (t) t.text = edit.text;
        return voStart(null, '', '/api/voices/line', { pack: p.id, moment: m.moment, key: edit.key, was, text: e.target.value });
      } })
      : el('span', { text: (t || edit).text }),
    t && t.file ? el('div', {}, el('audio', { controls: true, preload: 'none', src: voFile(t.file) }), t.stale ? el('div', { class: 'stale', text: 'Not made since it changed' }) : null)
      : el('span', { class: 'hint', text: t ? 'Not made yet' : '' }),
    el('div', { class: 'voacts' }, t && can ? el('button', { type: 'button', class: 'btn small', disabled: !d.ready, title: t.rec ? 'Another sound file in its place' : 'A sound file of yours in place of the made voice (or drop one on the line)',
      onclick: () => voChoose({ pack: p.id, moment: m.moment, key: t.key, was: t.text }, false) }, t.rec ? 'Replace' : 'Use my audio') : null, lineActs(m, t)),
    t && t.rec ? recRow(m, t) : null];
  const addTo = (m) => {
    if (!can) return null;
    if (m.list) return el('button', { type: 'button', class: 'btn small', disabled: !d.ready, title: 'Your own sound files as new takes (or drop them here)', onclick: () => voChoose({ pack: p.id, moment: m.moment }, true) }, '＋ Add audio');
    const slot = `${p.id}/${m.moment}`;
    return [el('select', { 'aria-label': `${m.name}: heard for`, onchange: (e) => { VO.num[slot] = e.target.value; } },
      [{ key: '', label: 'By the number in its name' }, ...m.numbers].map((o) => el('option', { value: o.key, selected: o.key === (VO.num[slot] || ''), text: o.label }))),
    el('button', { type: 'button', class: 'btn small', disabled: !d.ready, title: 'Your own sound files (or drop them here)',
      onclick: () => voChoose(() => ({ pack: p.id, moment: m.moment, key: VO.num[slot] || '' }), !VO.num[slot]) }, '＋ Add audio')];
  };
  const momentSwitch = (m) => (!d.switches || !(m.takes.length || m.off) ? null : el('button', { type: 'button', class: 'btn small', 'aria-pressed': String(Boolean(m.off)),
    title: m.off ? 'The game says these again, from the next package' : 'The game says nothing here, from the next package; the lines stay',
    onclick: (e) => voSwitch(e.target, '/api/voices/switch-line', { pack: p.id, moment: m.moment, key: '', off: !m.off }, `${p.name}, ${m.name.toLowerCase()}: ${m.off ? 'on again' : 'off'}`) },
  m.off ? 'Turn on' : 'Turn off'));
  const moment = (m) => voDropOn(el('div', { class: 'vomoment' + (m.off ? ' off' : '') },
    el('div', { class: 'vohead' }, el('b', {}, m.name, m.off ? [' ', el('span', { class: 'vooff', text: 'Off: silent in the game' })] : null), momentSwitch(m), addTo(m)),
    recorded && !m.takes.length ? el('p', { class: 'hint', text: 'Nothing yet: silent in the game.' }) : null,
    m.list
      ? [m.takes.map((t, i) => takeRow(m, t, m.edits[i])),
        recorded ? null : el('div', { class: 'votake' }, el('input', { placeholder: '＋ Another take in its made voice (Enter)', maxlength: '160', 'aria-label': `${m.name}: another take`,
          onchange: (e) => { e.target.blur(); return e.target.value.trim() && voStart(null, '', '/api/voices/line', { pack: p.id, moment: m.moment, key: 'new', text: e.target.value }); } }), el('span'))]
      : [m.edits.map((e) => takeRow(m, null, e)), m.takes.map((t) => takeRow(m, t, null))]), { pack: p.id, moment: m.moment });
  const silent = p.moments.filter((m) => m.off || !m.takes.length || (m.moment !== 'arena' && m.takes.every((t) => t.off))).map((m) => m.name.toLowerCase());
  const offLines = p.moments.filter((m) => !m.off).flatMap((m) => m.takes).filter((t) => t.off).length;
  const quiet = `${silent.length ? ` · silent: ${silent.join(', ')}` : ''}${offLines ? ` · ${offLines} line${offLines > 1 ? 's' : ''} off` : ''}`;
  // The whole voice, off or on. The one everyone begins with asks who takes its place first.
  const others = d.packs.filter((o) => o.kind === p.kind && o.id !== p.id && !o.off);
  const turn = (btn, body, said) => voSwitch(btn, '/api/voices/switch-pack', { pack: p.id, ...body }, said);
  const packSwitch = !d.switches ? null : p.off
    ? el('button', { type: 'button', class: 'btn primary', title: 'Back in the game\'s SHOP from the next package; whoever bought it has it again', onclick: (e) => turn(e.target, { off: false }, `${p.name} is on again: in the game from the next package`) }, 'Turn on')
    : el('button', { type: 'button', class: 'btn', disabled: p.last, 'aria-expanded': p.starter && !p.last ? String(VO.standIn.of === p.id) : null,
      title: p.last ? `The last ${kind} on: one stays` : 'Out of the game from the next package, kept here; whoever bought it hears the one everyone begins with until it is on again',
      onclick: (e) => {
        if (!p.starter) return turn(e.target, { off: true }, `${p.name} is off: out of the game from the next package`);
        VO.standIn = VO.standIn.of === p.id ? { of: '', by: '' } : { of: p.id, by: others[0].id };
        voPaint();
      } }, 'Turn off');
  const standIn = !d.switches || VO.standIn.of !== p.id || !p.starter || p.off || !others.length ? null : el('div', { class: 'vostand' },
    el('label', {}, 'Everyone begins with this one. In its place, free while it is off: ',
      el('select', { 'aria-label': 'In its place', onchange: (e) => { VO.standIn.by = e.target.value; e.target.blur(); } }, others.map((o) => el('option', { value: o.id, selected: o.id === VO.standIn.by, text: o.name })))),
    el('button', { type: 'button', class: 'btn primary', onclick: async (e) => {
      const by = others.find((o) => o.id === VO.standIn.by) || others[0];
      await turn(e.target, { off: true, instead: by.id }, `${p.name} is off: everyone begins with ${by.name} from the next package`);
      VO.standIn = { of: '', by: '' };
      voPaint();
    } }, 'Turn it off'),
    el('button', { type: 'button', class: 'btn', onclick: () => { VO.standIn = { of: '', by: '' }; voPaint(); } }, 'Keep it on'));
  const dropAll = () => !can ? el('p', { class: 'hint', text: 'Adding your own sound files starts with the desk\'s next restart.' }) : voDropOn(el('div', { class: 'vodrop' },
    el('div', {}, el('b', { text: 'Drop sound files here' }),
      el('span', { text: `${d.types.join(' ')}, from the PC or phone you're on. Each goes where its name or folder says (${kind === 'Merchant' ? 'greet, buy, sell, refine, broke, leave' : 'arena 5, combo 25, boss, clear, won, over, rank S'}); or drop it on the moment itself, or on a line to take its place.` })),
    el('button', { type: 'button', class: 'btn', disabled: !d.ready, onclick: () => voChoose({ pack: p.id }, true) }, 'Choose files')), { pack: p.id });
  const card = el('article', { class: 'wcard vopack' + (open ? ' open' : '') + (p.off ? ' off' : ''), style: `--pc: ${p.color || '#888'}` },
    el('div', { class: 'top' }, el('span', { class: 'wstate', text: kind }), p.off ? el('span', { class: 'vooff', text: 'Off: not in the game' })
      : el('span', { text: p.starter ? `Everyone has it${p.stands_for ? `, in ${p.stands_for}'s place` : ''}` : `${p.price} Credits in the SHOP` })),
    el('h4', { text: p.name }),
    el('p', { text: p.who }),
    el('p', { class: 'vofacts', text: recorded ? `Recordings${p.voice.from ? `: ${p.voice.from}` : ' of your own'} · ${made} of ${all} lines${quiet}` : `${voFacts(v)} · ${made} of ${all} lines made${quiet}` }),
    el('div', { class: 'wfoot' },
      el('button', { type: 'button', class: 'btn', 'aria-expanded': String(open), onclick: () => { VO.open = open ? '' : p.id; voPaint(); } }, open ? 'Close' : (recorded ? 'Its lines and files' : 'Its lines and voice')),
      el('button', { type: 'button', class: 'btn', disabled: !d.ready, title: 'Make the lines whose text or voice changed (the rest are kept)',
        onclick: (e) => voStart(e.target, 'Starting…', '/api/voices/make', { pack: p.id }) }, 'Make again'),
      packSwitch,
      p.removable ? el('button', { type: 'button', class: 'btn', title: 'It is in no version yet: its files go to core/voices/.removed', onclick: async (e) => {
        if (!confirm(`Remove ${p.name}? Its sound files move to core/voices/.removed on the desk's PC.`)) return;
        await voStart(e.target, 'Removing…', '/api/voices/remove-pack', { pack: p.id });
      } }, 'Remove') : null),
    standIn,
    open ? dropAll() : null,
    open && recorded ? p.moments.map(moment) : null,
    open && !recorded ? [
      el('div', { class: 'vomoment' }, el('b', { text: 'Its voice' }),
        voVoiceFields(v, (k, val) => { v[k] = val; }),
        el('button', { type: 'button', class: 'btn', disabled: !d.ready, onclick: async (e) => {
          await voStart(e.target, 'Saving…', '/api/voices/voice', { pack: p.id, ...v });
          delete VO.voice[p.id];  // from the config again
          voPaint();
        } }, 'Use this voice (makes every line again)')),
      el('p', { class: 'hint', text: 'Change a line and press Enter (or leave the box): the pack is made again with it. Turn off leaves a line or a whole moment out of the game and keeps it here; Remove takes it out.' }),
      p.moments.map(moment)] : null);
  return open ? card : voDropOn(card, { pack: p.id });
}

function voNewPackCard(d) {
  const f = VO.fresh;  // kept while the page repaints
  return el('div', { class: 'wcard vomake' },
    el('h4', { text: '＋ A new Merchant or announcer' }),
    el('p', { class: 'hint', text: 'It goes in the game\'s SHOP (VOICES tab) for its price. With a made voice its lines start as the starter\'s of its kind: change them on its card. With your own sound files it starts empty: drop them on its card.' }),
    el('div', { class: 'vorow' },
      el('select', { 'aria-label': 'Kind', onchange: (e) => { f.kind = e.target.value; } },
        el('option', { value: 'merchant', text: 'A Merchant', selected: f.kind === 'merchant' }), el('option', { value: 'announcer', text: 'An announcer', selected: f.kind === 'announcer' })),
      el('input', { placeholder: 'Its name', maxlength: '32', 'aria-label': 'Its name', value: f.name, oninput: (e) => { f.name = e.target.value; } }),
      el('label', {}, 'Credits', el('input', { type: 'number', min: '1', max: '100000', value: String(f.price), style: 'width: 6em', oninput: (e) => { f.price = +e.target.value; } })),
      el('label', {}, 'Colour', el('input', { type: 'color', value: f.color, oninput: (e) => { f.color = e.target.value; } }))),
    el('input', { placeholder: 'Who it is, in a line (the SHOP shows it)', maxlength: '160', 'aria-label': 'Who it is', value: f.who, oninput: (e) => { f.who = e.target.value; } }),
    !d.types ? null : el('label', { class: 'voown' }, el('input', { type: 'checkbox', checked: f.own || null, onchange: (e) => { f.own = e.target.checked; e.target.blur(); voPaint(); } }), 'All its lines are my own sound files'),
    f.own ? null : voVoiceFields(f, (k, val) => { f[k] = val; }),
    el('div', {}, el('button', { type: 'button', class: 'btn primary', disabled: !d.ready, onclick: async (e) => {
      await voStart(e.target, 'Making…', '/api/voices/new', f);
      if (f.own) await voLoad();
      const made = VO.data && VO.data.packs.find((p) => p.name === f.name.trim());
      if (made) { VO.fresh = { ...f, name: '', who: '' }; if (f.own) VO.open = made.id; }
      voPaint();
      if (made && f.own) document.querySelector('.vopack.open')?.scrollIntoView({ block: 'start', behavior: 'smooth' });
    } }, f.own ? 'Add it, then drop its files' : 'Add it and make its lines')));
}
