'use strict';
// Your PCs and Deck (the Package view; pcs.py is the server's side): each of your devices on the tailnet, what its game
// has, and a package from dist/ installed on any of them that is connected: the desk's own PC, the other PCs through
// their Rogue PC Agent, the Deck over Tailscale SSH. Installs, put backs and the Deck's reads are jobs this page follows;
// when Tailscale wants your OK before the desk reaches the Deck, the link shows here (the user, 2026-12-10: "can we see
// each PC and deck status and install package directly on each (if connected)? and ask for the tailscale if needed").
// Loaded after the page's own script: el, button, api, busy, toast, fill, size, clock, ago and $ are the page's.
const PCS = { data: null, at: 0, loading: false, error: '', pick: {}, own: {}, ask: null, jobs: [], poll: null, started: new Set() };
const PCS_KIND = { local: 'this PC · the desk', agent: 'PC', ssh: 'Steam Deck' };
const TS_LINK = /^https:\/\/login\.tailscale\.com\/a\/[A-Za-z0-9_-]+$/;

document.head.append(el('style', {}, `
.pcs .pcshead { display: flex; gap: 10px; align-items: center; }
.pcs .pcshead h3 { margin: 0; }
.pcs .pcsinfo { color: var(--dim); font-size: 13px; }
.pcs .hint.warn { color: #f0b2a4; }
.pcs .row .inline { margin: 0; }
.pcs .flag.on { color: var(--olive); border-color: #3f4a23; }
.pcs .flag.off { color: var(--faint); border-style: dashed; }
.pcs .pcsjob { color: var(--blue); font-size: 13px; margin: 6px 0 0; }
.pcs .pcsjob::before { content: ""; display: inline-block; width: 7px; height: 7px; margin-right: 7px; border-radius: 50%; background: var(--blue); animation: pulse 1.3s ease-in-out infinite; }
.pcs .pcsok { border-color: var(--gold); margin: 8px 0 4px; max-width: 72ch; }
.pcs .pcsok p { margin: 4px 0 8px; font-size: 13px; }
.pcs .pkrow.offline b { color: var(--faint); }
`));

function pcsSection() {
  const box = el('section', { class: 'pkghist pcs', id: 'pcsbox', 'aria-label': 'Your PCs and Deck' });
  pcsPaint(box);
  if (!PCS.loading && Date.now() - PCS.at > 30000) pcsLoad();  // each visit, unless it just looked
  else if (PCS.jobs.some((j) => j.state === 'running')) pcsFollow();
  return box;
}

async function pcsLoad(fresh) {
  PCS.loading = true;
  pcsPaint();
  try {
    PCS.data = await api('/api/pcs' + (fresh ? '?fresh=1' : ''));
    PCS.at = Date.now();
    PCS.error = '';
    pcsJobs(PCS.data.jobs || []);
  } catch (e) {
    PCS.error = e.message;
  } finally {
    PCS.loading = false;
    pcsPaint();
  }
}

// The jobs as the server has them: a toast when one of yours ends or Tailscale asks for your OK; polled while one runs.
function pcsJobs(jobs) {
  for (const j of jobs) {
    const was = PCS.jobs.find((o) => o.id === j.id);
    if (j.approve && !(was && was.approve)) toast(`Tailscale asks for your OK before the desk reaches ${j.pc}: see Your PCs and Deck.`);
    if (j.action !== 'status' && j.state !== 'running' && ((was && was.state === 'running') || (!was && PCS.started.has(j.id)))) pcsToast(j);
  }
  PCS.jobs = jobs;
  pcsFollow();
}

function pcsFollow() {
  clearTimeout(PCS.poll);
  PCS.poll = PCS.jobs.some((j) => j.state === 'running') ? setTimeout(pcsPoll, 1500) : null;
}

async function pcsPoll() {
  PCS.poll = null;
  if (!$('#pcsbox')) return;  // the view is closed: it follows again when it opens
  try {
    const { jobs } = await api('/api/pcs/jobs');
    const ended = PCS.jobs.some((o) => o.state === 'running' && (jobs.find((n) => n.id === o.id) || {}).state !== 'running');
    pcsJobs(jobs);
    if (ended) await pcsLoad();
    else pcsPaint();
  } catch {
    PCS.poll = setTimeout(pcsPoll, 4000);
  }
}

function pcsToast(j) {
  if (j.state === 'failed') return toast(`${j.pc}: ${j.label} did not work. ${j.error}`, 'err');
  const r = (j.result || {}).result || {};
  if (j.action === 'install') {
    toast(r.already ? `${j.pc} has ${r.package} already: nothing to change.`
      : `${r.package} is on ${j.pc}: ${r.written} file(s) written, DLL ${String(r.dll || '').slice(0, 8)}, adapter.json ${r.adapter}.`, 'good');
  } else {
    toast(`Put back on ${j.pc}: ${r.put_back} file(s), ${r.removed} new one(s) taken out${(r.left || []).length ? `, ${r.left.length} changed since and kept` : ''}. DLL ${String(r.dll || '').slice(0, 8)}.`, 'good');
  }
}

const pcsKind = (z) => `${z.version}${z.kind ? ' ' + z.kind : ''}`;

function pcsPaint(box) {
  box = box || $('#pcsbox');
  if (!box) return;
  const d = PCS.data;
  const head = el('div', { class: 'pcshead' }, el('h3', { text: 'Your PCs and Deck' }),
    button(PCS.loading ? 'Looking…' : 'Look again', () => pcsLoad(true), 'ghost', PCS.loading));
  if (!d) {
    return fill(box, head, el('p', { class: 'hint', text: PCS.error ? `Could not look: ${PCS.error}` : 'Looking for your PCs and Deck on the tailnet…' }));
  }
  const ts = d.tailscale || {};
  fill(box, head,
    PCS.error ? el('p', { class: 'hint warn', text: `Could not look again: ${PCS.error}` }) : null,
    ts.ok ? null : el('div', { class: 'box pcsok' }, el('div', { class: 'label', text: 'Tailscale is not connected here' }),
      el('p', { text: `Tailscale on the desk's PC says "${ts.state || 'not running'}". Open Tailscale there and sign in: until then the desk sees only its own PC.` })),
    (d.pcs || []).map((pc) => pcsRow(pc, d.zips || [])),
    el('p', { class: 'hint', text: 'Each install checks the zip against its SHA256SUMS.txt, needs RE5 closed there, copies each file it replaces to a backup on that device (build\\backups\\pc-before-… on a PC, ~/rm-backups/before-… on the Deck), keeps its adapter.json unless you tick the box, and leaves the mods folder alone.' }));
}

function pcsRow(pc, zips) {
  const inst = pc.installed || {}, a = inst.adapter || {};
  const running = PCS.jobs.filter((j) => j.pc === pc.name && j.state === 'running');
  const job = running.find((j) => j.action !== 'status') || running[0];
  const approve = (running.find((j) => j.approve) || {}).approve;
  const flags = a.readable === false ? 'adapter.json does not read as JSON'
    : pc.ok && inst.adapter ? `adapter.json: ${[a.everything_unlocked ? 'unlocked' : 'not unlocked', a.test_build ? 'test build' : '', a.developer_mode ? 'developer' : ''].filter(Boolean).join(', ')}` : '';
  const read = pc.kind === 'ssh' && pc.read_at ? `read ${ago(new Date(pc.read_at * 1000).toISOString())}` : '';
  const head = el('div', { class: 'pkgit' }, el('b', { class: 'mono', text: pc.name }), el('span', { class: 'flag', text: PCS_KIND[pc.kind] || pc.kind }),
    el('span', { class: 'flag ' + (pc.online ? 'on' : 'off'), text: pc.online ? 'connected' : 'offline' }),
    inst.running ? el('span', { class: 'flag wait', text: 'RE5 is running' }) : null,
    pc.ok ? el('span', { class: 'pcsinfo', text: [inst.version ? `has ${inst.version}` : (pc.game ? 'no Rogue Mercenaries' : ''), inst.dll ? `DLL ${inst.dll.slice(0, 8)}` : '', flags, read].filter(Boolean).join(' · ') }) : null,
    (inst.plugins_differ || []).length ? el('span', { class: 'flag', title: inst.plugins_differ.join(', '), text: 'plugins copy differs' }) : null);
  if (!pc.online) {
    return el('article', { class: 'pkrow offline' }, head,
      el('p', { class: 'hint', text: `Tailscale ${pc.last_seen ? `last saw it ${ago(pc.last_seen)}` : 'does not see it'}. Turn it on, with Tailscale running, to install there.` }));
  }
  const parts = [
    approve ? pcsApprove(pc, approve) : null,
    job ? el('p', { class: 'pcsjob', text: `${job.label[0].toUpperCase() + job.label.slice(1)}: ${job.step}` }) : null,
  ];
  if (!pc.ok) {
    if (pc.no_agent) {
      parts.push(el('p', { class: 'hint', text: 'No Rogue PC Agent answers there. On that PC, from the repo, run "python tools/pcagent/pcagent.py setup" once (the Rogue PC Agent guide).' }));
    } else if (pc.pending) {
      if (!job) parts.push(el('p', { class: 'hint', text: 'Not read yet.' }));
    } else {
      parts.push(el('p', { class: 'hint warn', text: pc.error || 'It could not be read.' }));
      if (!job) parts.push(el('div', { class: 'row' }, button('Try again', () => pcsLoad(true), 'ghost', PCS.loading)));
    }
    return el('article', { class: 'pkrow' }, head, parts);
  }
  const fits = zips.find((x) => /unlocked/.test(x.kind) === !!a.everything_unlocked);  // the same kind as its adapter.json
  const pick = zips.some((z) => z.name === PCS.pick[pc.name]) ? PCS.pick[pc.name] : (fits || zips[0] || {}).name;
  const z = zips.find((x) => x.name === pick);
  const own = !!PCS.own[pc.name];
  const sel = el('select', { class: 'mini', 'aria-label': `Package for ${pc.name}`, onchange: (e) => { PCS.pick[pc.name] = e.target.value; PCS.ask = null; pcsPaint(); } },
    zips.map((x) => el('option', { value: x.name, selected: x.name === pick || null, text: `${pcsKind(x)} · ${size(x.size)}` })));
  const ownBox = el('label', { class: 'inline' },
    el('input', { type: 'checkbox', checked: own || null, onchange: (e) => { PCS.own[pc.name] = e.target.checked; pcsPaint(); } }),
    'Use the package\'s adapter.json (its own goes to the backup)');
  const unlockedZip = z && /unlocked/.test(z.kind);
  const warn = !z || own || a.readable === false || unlockedZip === !!a.everything_unlocked ? ''
    : unlockedZip ? 'Its adapter.json has no "everything_unlocked": the unlocked package plays like the normal one there unless you tick the box.'
      : 'Its adapter.json unlocks everything: the normal package still plays unlocked there unless you tick the box.';
  const busyHere = running.some((j) => j.action !== 'status') || pc.busy;
  const why = !pc.game ? 'It found no Resident Evil 5 there.' : inst.running ? 'Resident Evil 5 is running there: close it first.' : '';
  const act = PCS.ask && PCS.ask.pc === pc.name && PCS.ask.file === pick
    ? [el('span', { text: `Put ${z ? pcsKind(z) : pick} on ${pc.name}?` }),
      button('Install it', (e) => pcsStart('/api/pcs/install', { pc: pc.name, file: pick, package_adapter: own }, e.currentTarget), 'primary'),
      button('Cancel', () => { PCS.ask = null; pcsPaint(); }, 'ghost')]
    : [button(`Install on ${pc.name}…`, () => { PCS.ask = { pc: pc.name, file: pick }; pcsPaint(); }, 'primary', !z || !!why || busyHere)];
  return el('article', { class: 'pkrow' }, head, parts,
    zips.length ? el('div', { class: 'row' }, sel, ownBox) : el('p', { class: 'hint', text: 'dist/ on the desk\'s PC has no package zip to install.' }),
    warn ? el('p', { class: 'hint warn', text: warn }) : null,
    why ? el('p', { class: 'hint', text: why }) : null,
    el('div', { class: 'row' }, act),
    pcsLast(pc, busyHere));
}

function pcsApprove(pc, url) {
  return el('div', { class: 'box pcsok' }, el('div', { class: 'label', text: 'Tailscale asks for your OK' }),
    el('p', { text: `Tailscale SSH wants you to confirm it is you before the desk reaches ${pc.name}. Open the link, sign in if it asks, and approve: the desk goes on by itself (it waits up to 15 minutes).` }),
    TS_LINK.test(url) ? el('a', { class: 'btn primary', href: url, target: '_blank', rel: 'noopener noreferrer', text: 'Approve in Tailscale ↗' }) : el('span', { class: 'mono', text: url }));
}

function pcsLast(pc, busyHere) {
  const h = (pc.history || [])[0];
  if (!h) return null;
  const what = h.action === 'install'
    ? `Last: ${h.package} ${clock(h.at)}${h.by ? ` by ${h.by}` : ''}${h.already ? ' (it was there already)' : ` · ${h.written} file(s), ${h.new} new · adapter.json ${h.adapter}`}${h.restored ? ` · put back ${clock(h.restored)}` : ''}`
    : `Last: put back ${h.backup} ${clock(h.at)}${h.by ? ` by ${h.by}` : ''}`;
  const canUndo = h.action === 'install' && h.backup && !h.restored;
  const undo = PCS.ask && PCS.ask.pc === pc.name && PCS.ask.backup === h.backup
    ? [el('span', { text: `Put back on ${pc.name} what ${h.package} replaced?` }),
      button('Put it back', (e) => pcsStart('/api/pcs/restore', { pc: pc.name, backup: h.backup }, e.currentTarget), 'danger'),
      button('Cancel', () => { PCS.ask = null; pcsPaint(); }, 'ghost')]
    : canUndo ? [button('Put back what was there…', () => { PCS.ask = { pc: pc.name, backup: h.backup }; pcsPaint(); }, 'ghost', !!(pc.installed || {}).running || busyHere)] : [];
  return el('div', {}, el('p', { class: 'hint', text: what + (h.backup ? ` · backup ${h.backup}` : '') }), undo.length ? el('div', { class: 'row' }, undo) : null);
}

// An install or a put back: the server starts it as a job and the row follows it.
function pcsStart(path, body, btn) {
  return busy(btn, 'Starting…', async () => {
    const { job } = await api(path, body);
    PCS.ask = null;
    PCS.started.add(job.id);
    pcsJobs([job, ...PCS.jobs.filter((x) => x.id !== job.id)]);
    pcsPaint();
  });
}

// The Package view may be on screen before this file ran: put the section in its place then.
(() => {
  const hist = $('#pkghist');
  if (hist && !$('#pcsbox')) hist.before(pcsSection());
})();
