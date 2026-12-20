'use strict';
// The Roadmap's Voices view (voices_desk.py is the server's side; roadmap merchant-x-announcer-voice, the user's idea on the
// workshop, 2026-12-20: "prepare for me a way to have different options and generate voicelines using AI ... so I can have
// them say what we need", and "more merchants and announcers in shop"). Every pack's lines to hear and change, a line made
// in several voices at once to keep the best, a new pack for the SHOP. Each making is a job this page follows.
// Loaded after the page's own script: el, api, busy, toast, ago, R and $ are the page's.
const VO = { data: null, at: 0, loading: false, err: '', jobs: [], started: new Set(), poll: null, open: '', voice: {},
  fresh: { kind: 'merchant', name: '', who: '', price: 150, color: '#888888', voice: 'bm_george', speed: 1, pitch: 0, fx: 'room' },
  text: 'Arena five. Subjects released.', pick: new Set(['am_onyx', 'bf_isabella', 'bm_george', 'am_fenrir']), speed: 1, pitch: 0, fx: 'none' };

document.head.append(el('style', {}, `
.vo .vohow { max-width: 92ch; }
.vo .vojob { color: var(--blue); font-size: 13px; margin: 0 0 10px; }
.vo .vojob::before { content: ""; display: inline-block; width: 7px; height: 7px; margin-right: 7px; border-radius: 50%; background: var(--blue); animation: pulse 1.3s ease-in-out infinite; }
.vo .vomake { display: grid; gap: 8px; }
.vo .vomake textarea { width: 100%; min-height: 44px; font: inherit; }
.vo .vochips { display: flex; flex-wrap: wrap; gap: 4px; }
.vo .vochips button { font-size: 12px; padding: 3px 8px; }
.vo .vochips button[aria-pressed="true"] { background: var(--gold, #c9a227); color: #111; }
.vo .vorow { display: flex; flex-wrap: wrap; gap: 10px; align-items: center; font-size: 13px; }
.vo .vorow label { display: flex; gap: 6px; align-items: center; }
.vo audio { height: 30px; max-width: 100%; }
.vo .voopt { display: grid; grid-template-columns: minmax(110px, max-content) minmax(180px, 1fr) auto; gap: 6px 10px; align-items: center; font-size: 13px; }
.vo .voopt .voacts { display: flex; flex-wrap: wrap; gap: 4px; }
.vo .voopt select, .vo .vopack select { max-width: 200px; }
.vo .vopack { border-left: 4px solid var(--pc, #888); }
.vo .vopack h4 { margin: 4px 0; }
.vo .vofacts { color: var(--dim); font-size: 12px; margin: 0 0 6px; }
.vo .vomoment { border-top: 1px solid rgba(255,255,255,.08); padding: 6px 0; }
.vo .vomoment > b { font-size: 12px; color: var(--dim); text-transform: uppercase; letter-spacing: .04em; }
.vo .votake { display: grid; grid-template-columns: minmax(0, 1fr) minmax(140px, 220px); gap: 4px 8px; align-items: center; font-size: 13px; margin: 3px 0; }
.vo .votake input { width: 100%; font: inherit; font-size: 13px; }
.vo .votake .stale { color: #f0b2a4; font-size: 11px; }
.vo .vosets { display: grid; gap: 12px; }
@media (max-width: 700px) { .vo .voopt, .vo .votake { grid-template-columns: 1fr; } }
`));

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
      else toast(`Voices: ${j.label}: done`, 'good');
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

async function voStart(btn, label, path, body) {
  const j = await busy(btn, label, () => api(path, body));
  if (!j) return;
  if (j.job) {
    VO.started.add(j.job.id);
    voJobs([j.job, ...VO.jobs.filter((o) => o.id !== j.job.id)]);
  }
  VO.at = 0;
  await voLoad();
}

const voFile = (f) => '/api/voices/file?f=' + encodeURIComponent(f) + '&t=' + VO.at;
const voVoiceName = (id) => ((VO.data && VO.data.voices.find((v) => v.id === id)) || { label: id }).label;
const voFacts = (v) => [voVoiceName(v.voice), `speed ${v.speed}`, `pitch ${v.pitch > 0 ? '+' : ''}${v.pitch}`, ((VO.data || {}).fx || {})[v.fx] || v.fx].join(' · ');

function voPaint() {
  if (S.sec !== 'roadmap' || R.view !== 'voices' || R.open) return;
  const body = $('#roadbody');
  if (!VO.data) {
    body.replaceChildren(el('div', { class: VO.err ? 'empty' : 'empty spin', text: VO.err || 'Reading the voices…' }));
    return;
  }
  // A field being typed in keeps its place: the page is painted again only between edits.
  if (document.activeElement && body.contains(document.activeElement) && ['INPUT', 'TEXTAREA', 'SELECT'].includes(document.activeElement.tagName)) return;
  const d = VO.data;
  const running = VO.jobs.find((j) => j.state === 'running');
  const q = R.q.toLowerCase();
  const packs = d.packs.filter((p) => !q || [p.name, p.who, p.id].some((x) => String(x || '').toLowerCase().includes(q)));
  body.replaceChildren(el('div', { class: 'vo' },
    el('div', { class: 'wtools' },
      el('span', { class: 'hint vohow', text: 'The Merchant\'s and the announcer\'s voices, made on this PC by Kokoro (an open-source voice model with voices of its own: no actor\'s voice is copied). Hear the packs, make a line in several voices and keep the one you like, change what they say. Changes go in the next package (configs/voices.json and build/voices).' }),
      el('button', { type: 'button', class: 'btn', onclick: (e) => busy(e.target, 'Reading…', voLoad) }, 'Read again')),
    !d.ready ? el('p', { class: 'hint warn', text: 'Kokoro is not set up on this PC (E:\\Tools\\kokoro-venv): the lines can be heard, not made.' }) : null,
    running ? el('p', { class: 'vojob', text: `${running.label}: ${running.step}` }) : null,
    el('div', { class: 'wgrid' }, voMakeCard(d), voNewPackCard(d)),
    d.options.length ? el('h3', { text: 'Options made' }) : null,
    el('div', { class: 'vosets' }, d.options.map((s) => voOptionSet(d, s))),
    el('h3', { text: `Packs (${d.packs.length})` }),
    el('div', { class: 'wgrid' }, packs.map((p) => voPackCard(d, p)))));
}

function voVoiceFields(v, onChange) {
  const sel = el('select', { 'aria-label': 'Voice', onchange: (e) => onChange('voice', e.target.value) },
    VO.data.voices.map((o) => el('option', { value: o.id, selected: o.id === v.voice, text: o.label })));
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

function voOptionSet(d, s) {
  const packOpts = (kind) => d.packs.filter((p) => !kind || p.kind === kind).map((p) => el('option', { value: p.id, text: p.name }));
  const momentOpts = d.packs.flatMap((p) => p.moments.filter((m) => m.list).map((m) => el('option', { value: `${p.id}|${m.moment}`, text: `${p.name}: ${m.name}` })));
  return el('div', { class: 'wcard' },
    el('div', { class: 'top' }, el('span', { class: 'wstate', text: `“${s.text}”` }), el('span', { text: ago(new Date(s.at * 1000).toISOString()) })),
    el('p', { class: 'vofacts', text: `speed ${s.speed} · pitch ${s.pitch} · ${d.fx[s.fx] || s.fx}` }),
    s.files.length ? null : el('p', { class: 'hint', text: 'Being made…' }),
    el('div', { class: 'voopt' }, s.files.map((f) => {
      const pack = el('select', { 'aria-label': 'Pack' }, packOpts());
      const where = el('select', { 'aria-label': 'Moment' }, momentOpts);
      return [
        el('b', { text: voVoiceName(f.voice) }),
        el('audio', { controls: true, preload: 'none', src: voFile(f.file) }),
        el('div', { class: 'voacts' },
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
  const made = p.moments.flatMap((m) => m.takes).filter((t) => t.file).length;
  const all = p.moments.flatMap((m) => m.takes).length;
  const takeRow = (m, t, edit) => el('div', { class: 'votake' },
    edit ? el('input', { value: edit.text, maxlength: '160', 'aria-label': `${m.name}: ${edit.label}`, title: edit.label,
      onchange: (e) => { e.target.blur(); return voStart(null, '', '/api/voices/line', { pack: p.id, moment: m.moment, key: edit.key, text: e.target.value }); } })
      : el('span', { text: t.text }),
    t && t.file ? el('div', {}, el('audio', { controls: true, preload: 'none', src: voFile(t.file) }), t.stale ? el('div', { class: 'stale', text: 'Not made since its line changed' }) : null)
      : el('span', { class: 'hint', text: t ? 'Not made yet' : '' }));
  const moment = (m) => el('div', { class: 'vomoment' },
    el('b', { text: m.name }),
    m.list
      ? [m.takes.map((t, i) => takeRow(m, t, m.edits[i])),
        el('div', { class: 'votake' }, el('input', { placeholder: '＋ Another take (Enter)', maxlength: '160', 'aria-label': `${m.name}: another take`,
          onchange: (e) => { e.target.blur(); return e.target.value.trim() && voStart(null, '', '/api/voices/line', { pack: p.id, moment: m.moment, key: 'new', text: e.target.value }); } }), el('span'))]
      : [m.edits.map((e) => takeRow(m, null, e)), m.takes.map((t) => takeRow(m, t, null))]);
  return el('article', { class: 'wcard vopack', style: `--pc: ${p.color || '#888'}` },
    el('div', { class: 'top' }, el('span', { class: 'wstate', text: kind }), el('span', { text: p.starter ? 'Everyone has it' : `${p.price} Credits in the SHOP` })),
    el('h4', { text: p.name }),
    el('p', { text: p.who }),
    el('p', { class: 'vofacts', text: `${voFacts(v)} · ${made} of ${all} lines made` }),
    el('div', { class: 'wfoot' },
      el('button', { type: 'button', class: 'btn', 'aria-expanded': String(open), onclick: () => { VO.open = open ? '' : p.id; voPaint(); } }, open ? 'Close' : 'Its lines and voice'),
      el('button', { type: 'button', class: 'btn', disabled: !d.ready, title: 'Make the lines whose text or voice changed (the rest are kept)',
        onclick: (e) => voStart(e.target, 'Starting…', '/api/voices/make', { pack: p.id }) }, 'Make again')),
    open ? [
      el('div', { class: 'vomoment' }, el('b', { text: 'Its voice' }),
        voVoiceFields(v, (k, val) => { v[k] = val; }),
        el('button', { type: 'button', class: 'btn', disabled: !d.ready, onclick: async (e) => {
          await voStart(e.target, 'Saving…', '/api/voices/voice', { pack: p.id, ...v });
          delete VO.voice[p.id];  // from the config again
          voPaint();
        } }, 'Use this voice (makes every line again)')),
      el('p', { class: 'hint', text: 'Change a line and press Enter (or leave the box): the pack is made again with it. An empty take is taken out.' }),
      p.moments.map(moment)] : null);
}

function voNewPackCard(d) {
  const f = VO.fresh;  // kept while the page repaints
  return el('div', { class: 'wcard vomake' },
    el('h4', { text: '＋ A new Merchant or announcer' }),
    el('p', { class: 'hint', text: 'It goes in the game\'s SHOP (VOICES tab) for its price. Its lines start as the starter\'s of its kind: change them on its card.' }),
    el('div', { class: 'vorow' },
      el('select', { 'aria-label': 'Kind', onchange: (e) => { f.kind = e.target.value; } },
        el('option', { value: 'merchant', text: 'A Merchant', selected: f.kind === 'merchant' }), el('option', { value: 'announcer', text: 'An announcer', selected: f.kind === 'announcer' })),
      el('input', { placeholder: 'Its name', maxlength: '32', 'aria-label': 'Its name', value: f.name, oninput: (e) => { f.name = e.target.value; } }),
      el('label', {}, 'Credits', el('input', { type: 'number', min: '1', max: '100000', value: String(f.price), style: 'width: 6em', oninput: (e) => { f.price = +e.target.value; } })),
      el('label', {}, 'Colour', el('input', { type: 'color', value: f.color, oninput: (e) => { f.color = e.target.value; } }))),
    el('input', { placeholder: 'Who it is, in a line (the SHOP shows it)', maxlength: '160', 'aria-label': 'Who it is', value: f.who, oninput: (e) => { f.who = e.target.value; } }),
    voVoiceFields(f, (k, val) => { f[k] = val; }),
    el('div', {}, el('button', { type: 'button', class: 'btn primary', disabled: !d.ready, onclick: async (e) => {
      await voStart(e.target, 'Making…', '/api/voices/new', f);
      if (VO.data && VO.data.packs.some((p) => p.name === f.name.trim())) VO.fresh = { ...f, name: '', who: '' };
      voPaint();
    } }, 'Add it and make its lines')));
}
