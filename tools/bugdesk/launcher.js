'use strict';
// Rogue Launcher (the Package view; launcher_desk.py is the server's side; roadmap a-mod-launcher, the user's answer on the
// "A mod launcher" workshop, 2026-12-17: "publish: a button on the desk"). What the launcher's server lists, a package from
// dist/ sent to the testers (a -TesterBuild package; #beta-builds gets the post) or to everyone (a plain one), and the
// testers' launchers: who has which version with which switches. A send is a job this page follows.
// Loaded after the page's own script: el, button, api, busy, toast, fill, clock, ago and $ are the page's.
const RL = { data: null, at: 0, loading: false, error: '', pick: '', ask: null, jobs: [], poll: null, started: new Set() };

document.head.append(el('style', {}, `
.rl .rlhead { display: flex; gap: 10px; align-items: center; }
.rl .rlhead h3 { margin: 0; }
.rl .rllists { display: grid; grid-template-columns: max-content 1fr; gap: 4px 14px; margin: 8px 0; font-size: 13px; }
.rl .rllists b { color: var(--dim); font-weight: 600; }
.rl .rljob { color: var(--blue); font-size: 13px; margin: 6px 0 0; }
.rl .rljob::before { content: ""; display: inline-block; width: 7px; height: 7px; margin-right: 7px; border-radius: 50%; background: var(--blue); animation: pulse 1.3s ease-in-out infinite; }
.rl table { border-collapse: collapse; font-size: 13px; margin-top: 6px; }
.rl th { text-align: left; color: var(--dim); font-weight: 600; padding: 3px 12px 3px 0; }
.rl td { padding: 3px 12px 3px 0; }
.rl th, .rl td { white-space: nowrap; }
.rl .rllists, .rl .hint { max-width: 90ch; }
.rl .hint.warn { color: #f0b2a4; }
`));

function launcherSection() {
  const box = el('section', { class: 'pkghist rl', id: 'rlbox', 'aria-label': 'Rogue Launcher' });
  rlPaint(box);
  if (!RL.loading && Date.now() - RL.at > 30000) rlLoad();
  else if (RL.jobs.some((j) => j.state === 'running')) rlFollow();
  return box;
}

async function rlLoad(fresh) {
  RL.loading = true;
  rlPaint();
  try {
    RL.data = await api('/api/launcher' + (fresh ? '?fresh=1' : ''));
    RL.at = Date.now();
    RL.error = '';
    rlJobs(RL.data.jobs || []);
  } catch (e) {
    RL.error = e.message;
  } finally {
    RL.loading = false;
    rlPaint();
  }
}

function rlJobs(jobs) {
  for (const j of jobs) {
    const was = RL.jobs.find((o) => o.id === j.id);
    if (j.state !== 'running' && ((was && was.state === 'running') || (!was && RL.started.has(j.id)))) {
      if (j.state === 'failed') toast(`Rogue Launcher: ${j.label} did not go. ${j.error}`, 'err');
      else toast(`Rogue Launcher: ${j.label} is out. ${((j.result || {}).lines || []).slice(-1)[0] || ''}`, 'good');
    }
  }
  RL.jobs = jobs;
  rlFollow();
}

function rlFollow() {
  clearTimeout(RL.poll);
  RL.poll = RL.jobs.some((j) => j.state === 'running') ? setTimeout(rlPoll, 1500) : null;
}

async function rlPoll() {
  RL.poll = null;
  if (!$('#rlbox')) return;
  try {
    const { jobs } = await api('/api/launcher/jobs');
    const ended = RL.jobs.some((o) => o.state === 'running' && (jobs.find((n) => n.id === o.id) || {}).state !== 'running');
    rlJobs(jobs);
    if (ended) await rlLoad(true);
    else rlPaint();
  } catch {
    RL.poll = setTimeout(rlPoll, 4000);
  }
}

function rlStart(version, channel, btn) {
  return busy(btn, 'Starting…', async () => {
    const { job } = await api('/api/launcher/send', { version, channel });
    RL.ask = null;
    RL.started.add(job.id);
    rlJobs([job, ...RL.jobs.filter((x) => x.id !== job.id)]);
    rlPaint();
  });
}

const rlWho = (c) => c === 'tester' ? 'the testers' : 'everyone';

function rlPaint(box) {
  box = box || $('#rlbox');
  if (!box) return;
  const d = RL.data;
  const head = el('div', { class: 'rlhead' }, el('h3', { text: 'Rogue Launcher' }),
    button(RL.loading ? 'Looking…' : 'Look again', () => rlLoad(true), 'ghost', RL.loading));
  if (!d) return fill(box, head, el('p', { class: 'hint', text: RL.error ? `Could not look: ${RL.error}` : 'Reading the launcher\'s server…' }));
  const s = d.server;
  const running = RL.jobs.find((j) => j.state === 'running');
  const last = RL.jobs.find((j) => j.state !== 'running');
  const pkgs = d.packages || [];
  const pick = pkgs.find((p) => `${p.version}|${p.channel}` === RL.pick) || pkgs[0];
  const sel = el('select', { class: 'mini', 'aria-label': 'Package to send', onchange: (e) => { RL.pick = e.target.value; RL.ask = null; rlPaint(); } },
    pkgs.map((p) => el('option', { value: `${p.version}|${p.channel}`, selected: p === pick || null,
      text: `${p.version} ${p.channel === 'tester' ? 'tester build' : 'public'} · made ${clock(new Date(p.at * 1000).toISOString())}` })));
  const listed = s && pick && s[pick.channel].includes(pick.version);
  const act = !pick ? [] : RL.ask && RL.ask.version === pick.version && RL.ask.channel === pick.channel
    ? [el('span', { text: `Send ${pick.version} to ${rlWho(pick.channel)}?` }),
      button('Send it', (e) => rlStart(pick.version, pick.channel, e.currentTarget), 'primary'),
      button('Cancel', () => { RL.ask = null; rlPaint(); }, 'ghost')]
    : [button(`Send to ${rlWho(pick.channel)}…`, () => { RL.ask = { version: pick.version, channel: pick.channel }; rlPaint(); }, 'primary', !!running || !s)];
  const testers = s ? s.testers || [] : [];
  fill(box, head,
    RL.error ? el('p', { class: 'hint warn', text: `Could not look again: ${RL.error}` }) : null,
    d.error ? el('p', { class: 'hint warn', text: `The server could not be read: ${d.error}` }) : null,
    s ? el('div', { class: 'rllists' },
      el('b', { text: 'Everyone' }), el('span', { text: s.public.join(', ') || 'none yet' }),
      el('b', { text: 'Testers' }), el('span', { text: s.tester.join(', ') || 'none yet' }),
      el('b', { text: 'Launcher' }), el('span', { text: s.launcher ? `RogueLauncher.exe ${s.launcher}` : 'not up yet (publish.py launcher)' }),
      el('b', { text: 'Weapon packs' }), el('span', { text: (s.packs || []).length ? s.packs.map((p) => p.title).join(', ') : 'none (publish.py mods)' })) : null,
    running ? el('p', { class: 'rljob', text: `Sending ${running.label}: ${running.step}` }) : null,
    pkgs.length ? el('div', { class: 'row' }, sel, act) : el('p', { class: 'hint', text: 'dist/ has no package zip to send.' }),
    pick ? el('p', { class: 'hint', text: (listed ? `${pick.version} is on the ${pick.channel === 'tester' ? 'testers\'' : 'public'} list already: sending it again puts its files right. ` : '')
      + (pick.channel === 'tester'
        ? 'The testers\' launchers offer it within 10 minutes, and #beta-builds gets its changelog. A -TesterBuild package goes to the testers only.'
        : 'Every player\'s launcher offers it within 10 minutes; the testers\' build of the same name leaves their list. Nexus Mods stays by hand.') }) : null,
    last && !running ? el('p', { class: 'hint' + (last.state === 'failed' ? ' warn' : ''), text: `Last: ${last.label} ${last.state === 'failed' ? `did not go: ${last.error}` : `went out ${ago(new Date(last.ended * 1000).toISOString())}`}` }) : null,
    el('h3', { text: `Launchers seen${s ? ` · ${s.signed_in} signed in` : ''}`, style: 'margin-top:14px' }),
    s && s.testers_error ? el('p', { class: 'hint warn', text: `The check-ins could not be read: ${s.testers_error}` }) : null,
    testers.length ? el('table', {},
      el('tr', {}, ['Who', 'Has', 'List', 'Switches', 'Launcher', 'Seen'].map((t) => el('th', { text: t }))),
      testers.map((t) => el('tr', {},
        el('td', { text: t.name + (t.tester ? ' · tester' : '') }), el('td', { class: 'mono', text: t.version || 'nothing yet' }),
        el('td', { text: t.channel || '' }),
        el('td', { text: [t.unlocked ? 'unlocked' : 'own progress', t.plugin ? 'plugin' : '', t.fanmaps ? 'fan maps' : ''].filter(Boolean).join(', ') }),
        el('td', { text: `${t.launcher || ''}${t.system === 'wine' ? ' (Deck)' : ''}` }),
        el('td', { text: t.at ? ago(new Date(t.at).toISOString()) : '' }))))
      : s && !s.testers_error ? el('p', { class: 'hint', text: 'No launcher has signed in yet.' }) : null,
    el('p', { class: 'hint', text: `The server: ${d.url}. Players download RogueLauncher.exe there and from the mod's Nexus page.` }));
}

// The Package view may be on screen before this file ran: put the section in its place then.
(() => {
  const hist = $('#pkghist');
  if (hist && !$('#rlbox')) hist.before(launcherSection());
})();
