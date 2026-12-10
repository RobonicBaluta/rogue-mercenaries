'use strict';
// Install on your PCs (the Package view): a package from dist/ on the desk's PC goes to another of your PCs whose Rogue
// PC Agent (tools/pcagent/pcagent.py) answers on the tailnet; pcs.py is the server's side (the user, 2026-12-10: "make
// so I can be connected from the http://desktop-ejb6m8p:8765/ to this pc in order to install packages").
// Loaded after the page's own script: el, button, api, busy, toast, fill, size, clock and $ are the page's.
const PCS = { data: null, at: 0, loading: false, error: '', pick: {}, own: {}, ask: null };

document.head.append(el('style', {}, `
.pcs .pcshead { display: flex; gap: 10px; align-items: center; }
.pcs .pcshead h3 { margin: 0; }
.pcs .pcsinfo { color: var(--dim); font-size: 13px; }
.pcs .hint.warn { color: #f0b2a4; }
.pcs .row .inline { margin: 0; }
`));

function pcsSection() {
  const box = el('section', { class: 'pkghist pcs', id: 'pcsbox', 'aria-label': 'Install on your PCs' });
  pcsPaint(box);
  if (!PCS.loading && Date.now() - PCS.at > 30000) pcsLoad();  // each visit, unless it just looked
  return box;
}

async function pcsLoad() {
  PCS.loading = true;
  pcsPaint();
  try {
    PCS.data = await api('/api/pcs');
    PCS.at = Date.now();
    PCS.error = '';
  } catch (e) {
    PCS.error = e.message;
  } finally {
    PCS.loading = false;
    pcsPaint();
  }
}

const pcsKind = (z) => `${z.version}${z.kind ? ' ' + z.kind : ''}`;

function pcsPaint(box) {
  box = box || $('#pcsbox');
  if (!box) return;
  const d = PCS.data;
  const head = el('div', { class: 'pcshead' }, el('h3', { text: 'Install on your PCs' }),
    button(PCS.loading ? 'Looking…' : 'Look again', () => pcsLoad(), 'ghost', PCS.loading));
  if (!d) {
    return fill(box, head, el('p', { class: 'hint', text: PCS.error ? `Could not look: ${PCS.error}` : 'Looking for your PCs on the tailnet…' }));
  }
  const rows = (d.pcs || []).map((pc) => pcsRow(pc, d.zips || []));
  fill(box, head,
    rows.length ? rows : el('p', { class: 'hint', text: `No PC answers on port ${d.port}. On the PC to install on, run "python tools/pcagent/pcagent.py setup" once (the guide Rogue PC Agent).` }),
    d.quiet && d.quiet.length ? el('p', { class: 'hint', text: `No agent on ${d.quiet.join(', ')}.` }) : null,
    el('p', { class: 'hint', text: 'The PC\'s agent checks the zip against its SHA256SUMS.txt, needs RE5 closed, copies each file it replaces to build\\backups\\pc-before-<version>-<time> there, keeps its adapter.json unless you tick the box, and leaves the mods folder alone.' }));
}

function pcsRow(pc, zips) {
  if (!pc.ok) {
    return el('article', { class: 'pkrow' }, el('div', { class: 'pkgit' }, el('b', { class: 'mono', text: pc.name }), el('span', { class: 'hint warn', text: pc.error })));
  }
  const inst = pc.installed || {}, a = inst.adapter || {};
  const where = pc.name === 'this PC' ? `this PC (${pc.host})` : pc.name;
  const flags = a.readable === false ? 'adapter.json does not read as JSON'
    : `adapter.json: ${[a.everything_unlocked ? 'unlocked' : 'not unlocked', a.test_build ? 'test build' : '', a.developer_mode ? 'developer' : ''].filter(Boolean).join(', ')}`;
  const pick = zips.some((z) => z.name === PCS.pick[pc.name]) ? PCS.pick[pc.name] : (zips[0] || {}).name;
  const z = zips.find((x) => x.name === pick);
  const own = !!PCS.own[pc.name];
  const sel = el('select', { class: 'mini', 'aria-label': `Package for ${where}`, onchange: (e) => { PCS.pick[pc.name] = e.target.value; PCS.ask = null; pcsPaint(); } },
    zips.map((x) => el('option', { value: x.name, selected: x.name === pick || null, text: `${pcsKind(x)} · ${size(x.size)}` })));
  const ownBox = el('label', { class: 'inline' },
    el('input', { type: 'checkbox', checked: own || null, onchange: (e) => { PCS.own[pc.name] = e.target.checked; pcsPaint(); } }),
    'Use the package\'s adapter.json (the PC\'s own goes to the backup)');
  const unlockedZip = z && /unlocked/.test(z.kind);
  const warn = !z || own || a.readable === false || unlockedZip === !!a.everything_unlocked ? ''
    : unlockedZip ? 'Its adapter.json has no "everything_unlocked": the unlocked package plays like the normal one there unless you tick the box.'
      : 'Its adapter.json unlocks everything: the normal package still plays unlocked there unless you tick the box.';
  const why = !pc.game ? 'It found no Resident Evil 5 there.' : inst.running ? 'Resident Evil 5 is running there: close it first.' : pc.busy ? 'It is installing something now.' : '';
  const act = PCS.ask && PCS.ask.pc === pc.name && PCS.ask.file === pick
    ? [el('span', { text: `Put ${z ? pcsKind(z) : pick} on ${where}?` }),
      button('Install it', (e) => pcsInstall(pc, pick, own, e.currentTarget), 'primary'),
      button('Cancel', () => { PCS.ask = null; pcsPaint(); }, 'ghost')]
    : [button(`Install on ${pc.name === 'this PC' ? 'this PC' : pc.name}…`, () => { PCS.ask = { pc: pc.name, file: pick }; pcsPaint(); }, 'primary', !z || !!why)];
  return el('article', { class: 'pkrow' },
    el('div', { class: 'pkgit' }, el('b', { class: 'mono', text: where }),
      inst.running ? el('span', { class: 'flag wait', text: 'RE5 is running' }) : null,
      el('span', { class: 'pcsinfo', text: [inst.version ? `has ${inst.version}` : 'no Rogue Mercenaries', inst.dll ? `DLL ${inst.dll.slice(0, 8)}` : '', flags].filter(Boolean).join(' · ') }),
      (inst.plugins_differ || []).length ? el('span', { class: 'flag', title: inst.plugins_differ.join(', '), text: 'plugins copy differs' }) : null),
    zips.length ? el('div', { class: 'row' }, sel, ownBox) : el('p', { class: 'hint', text: 'dist/ on the desk\'s PC has no package zip to install.' }),
    warn ? el('p', { class: 'hint warn', text: warn }) : null,
    why ? el('p', { class: 'hint', text: why }) : null,
    el('div', { class: 'row' }, act),
    pcsLast(pc));
}

function pcsLast(pc) {
  const h = (pc.history || [])[0];
  if (!h) return null;
  const what = h.action === 'install'
    ? `Last: ${h.package} ${clock(h.at)}${h.by ? ` by ${h.by}` : ''}${h.already ? ' (it was there already)' : ` · ${h.written} file(s), ${h.new} new · adapter.json ${h.adapter}`}${h.restored ? ` · put back ${clock(h.restored)}` : ''}`
    : `Last: put back ${h.backup} ${clock(h.at)}${h.by ? ` by ${h.by}` : ''}`;
  const canUndo = h.action === 'install' && h.backup && !h.restored;
  const undo = PCS.ask && PCS.ask.pc === pc.name && PCS.ask.backup === h.backup
    ? [el('span', { text: `Put back on ${pc.name} what ${h.package} replaced?` }),
      button('Put it back', (e) => pcsRestore(pc, h.backup, e.currentTarget), 'danger'),
      button('Cancel', () => { PCS.ask = null; pcsPaint(); }, 'ghost')]
    : canUndo ? [button('Put back what was there…', () => { PCS.ask = { pc: pc.name, backup: h.backup }; pcsPaint(); }, 'ghost', !!(pc.installed || {}).running)] : [];
  return el('div', {}, el('p', { class: 'hint', text: what + (h.backup ? ` · backup ${h.backup}` : '') }), undo.length ? el('div', { class: 'row' }, undo) : null);
}

function pcsInstall(pc, file, own, btn) {
  return busy(btn, 'Installing…', async () => {
    const j = await api('/api/pcs/install', { pc: pc.name, file, package_adapter: own });
    PCS.ask = null;
    toast(j.already ? `${pc.name} has ${file} already: nothing to change.`
      : `${file} is on ${pc.name}: ${j.written} file(s) written, DLL ${String(j.dll || '').slice(0, 8)}, adapter.json ${j.adapter}.`, 'good');
    await pcsLoad();
  });
}

function pcsRestore(pc, backup, btn) {
  return busy(btn, 'Putting back…', async () => {
    const j = await api('/api/pcs/restore', { pc: pc.name, backup });
    PCS.ask = null;
    toast(`Put back on ${pc.name}: ${j.put_back} file(s), ${j.removed} new one(s) taken out${j.left && j.left.length ? `, ${j.left.length} changed since and kept` : ''}. DLL ${String(j.dll || '').slice(0, 8)}.`, 'good');
    await pcsLoad();
  });
}

// The Package view may be on screen before this file ran: put the section in its place then.
(() => {
  const hist = $('#pkghist');
  if (hist && !$('#pcsbox')) hist.before(pcsSection());
})();
