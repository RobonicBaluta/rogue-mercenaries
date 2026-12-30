'use strict';
const byId = id => document.getElementById(id);
const itemId = location.pathname.split('/').pop();
const card = '/#roadmap/item/' + itemId;
const endpoint = '/api/workshops/' + itemId;
byId('back').href = card;
let state, dirty = false, saving = null, timer, sending = false;
const players = new Set();
let squad;

function make(tag, className, text) {
  const node = document.createElement(tag);
  if (className) node.className = className;
  if (text) node.textContent = text;
  return node;
}

async function request(path, data) {
  const body = data && JSON.stringify(data);
  const res = await fetch(path, data ? {
    method: 'POST', headers: {'Content-Type': 'application/json', 'X-Bugdesk': '1'},
    body, keepalive: new Blob([body]).size < 60000
  } : {});
  const result = await res.json();
  if (!res.ok) throw new Error(result.error || 'The Desk did not accept the request.');
  return result;
}

function player(clip, name, feature = false) {
  const base = '/api/moves/file/' + clip;
  const box = make('div', 'player');
  const video = make('video');
  video.muted = video.playsInline = video.loop = true;
  video.preload = 'metadata';
  video.poster = base + '.jpg';
  video.setAttribute('aria-label', name + ' original preview');
  players.add(video);
  const control = make('div', 'control');
  const play = make('button', '', '▶ Play');
  const seek = make('input');
  seek.type = 'range';
  seek.min = 0;
  seek.max = 1000;
  seek.value = 0;
  seek.setAttribute('aria-label', 'Scrub ' + name);
  const slow = make('button', '', '½ speed');
  slow.setAttribute('aria-label', 'Half speed for ' + name);
  slow.setAttribute('aria-pressed', 'false');
  control.append(play, seek, slow);
  box.append(video, control);
  if (feature) box.append(make('div', 'stamp', name));
  function missing() {
    box.replaceChildren(make('p', 'detail', 'Preview unavailable. Restore ' + clip + ' in Desk Moves.'));
  }
  video.onerror = missing;
  video.onplay = () => {
    for (const other of players) if (other !== video) other.pause();
    play.textContent = 'Ⅱ Pause';
    play.setAttribute('aria-label', 'Pause ' + name);
  };
  video.onpause = () => {
    play.textContent = '▶ Play';
    play.setAttribute('aria-label', 'Play ' + name);
  };
  play.setAttribute('aria-label', 'Play ' + name);
  video.ontimeupdate = () => {
    if (video.duration) seek.value = Math.round(video.currentTime / video.duration * 1000);
  };
  seek.oninput = () => {
    video.pause();
    if (video.duration) video.currentTime = video.duration * seek.value / 1000;
  };
  video.onclick = play.onclick = () => {
    if (video.paused) video.play().catch(() => { if (video.error) missing(); });
    else video.pause();
  };
  slow.onclick = () => {
    video.playbackRate = video.playbackRate === 1 ? .5 : 1;
    slow.setAttribute('aria-pressed', String(video.playbackRate === .5));
    slow.textContent = video.playbackRate === .5 ? '½ speed ✓' : '½ speed';
  };
  video.src = base + '.mp4';
  if ('IntersectionObserver' in window) {
    const observer = new IntersectionObserver(([entry]) => { if (!entry.isIntersecting) video.pause(); });
    observer.observe(video);
  }
  return box;
}

function picture(row) {
  const img = make('img', 'photo');
  img.alt = row.alt || row.title;
  img.loading = 'lazy';
  img.src = endpoint + '/images/' + row.image;
  return img;
}

function casePreview() {
  const panel = make('div', 'casePreview');
  for (const [label, suffix] of [['Shop and spin', ''], ['Last reel lands', '-open']]) {
    const sample = make('figure');
    const icon = make('img');
    icon.loading = 'lazy';
    icon.alt = suffix ? 'Open Field Crate with illuminated insert' : 'Closed Field Crate';
    icon.src = '/skin-studio/field-case' + suffix + '.png';
    sample.append(icon, make('figcaption', '', label));
    panel.append(sample);
  }
  return panel;
}

// Place the two rows of the existing contact sheet end to end on wide screens.
function filmstrip(clip) {
  const strip = make('div', 'strip');
  for (let n = 0; n < 2; n++) {
    const img = make('img');
    img.loading = 'lazy';
    img.alt = 'Original ' + clip.split('-')[0] + ' motion, frames ' + (n ? '4 to 6' : '1 to 3');
    img.onload = () => strip.classList.toggle('wide', img.naturalWidth / img.naturalHeight > 2);
    img.onerror = () => { strip.hidden = true; };
    img.src = '/api/moves/file/' + clip + '.sheet.jpg';
    strip.append(img);
  }
  return strip;
}

function timing(beats) {
  const bar = make('span', 'beat');
  bar.setAttribute('role', 'img');
  bar.setAttribute('aria-label', 'Wind-up, contact pose and recovery in percent, ' + beats.join(', '));
  for (const beat of beats) {
    const piece = make('span');
    piece.style.flex = Number(beat);
    bar.append(piece);
  }
  return bar;
}

function question(q, index) {
  const section = make('section', 'panel');
  section.id = 'question-' + q.id;
  const head = make('div', 'qhead');
  const heading = make('h2', '', q.title);
  heading.id = 'heading-' + q.id;
  const text = make('div');
  text.append(heading);
  if (q.hint) text.append(make('p', 'hint', q.hint));
  head.append(make('span', 'number', String(index + 1).padStart(2, '0')), text);
  section.append(head);
  if (q.skin && state.spec.studio) {
    const example = location.hash === '#' + section.id ? new URLSearchParams(location.search) : null;
    section.append(skinView(q.skin, {example}));
  }
  if (q.showCase && state.spec.studio) section.append(casePreview());
  if (q.sheet) section.append(filmstrip(q.sheet));
  if (q.image) section.append(picture(q));
  if (q.options.some(o => o.beat)) {
    const legend = make('div', 'legend');
    for (const part of ['Wind-up', 'Contact pose', 'Recovery']) legend.append(make('span', '', part));
    section.append(legend);
  }
  const options = make('div', 'options');
  options.setAttribute('role', 'radiogroup');
  options.setAttribute('aria-labelledby', heading.id);
  options.dataset.count = q.options.length;
  options.style.setProperty('--count', Math.min(4, q.options.length));
  const answer = state.answers[q.id] ||= {choice: '', note: ''};
  for (const option of q.options) {
    const tile = make('div', 'option');
    if (option.clip) tile.append(player(option.clip, option.title));
    const label = make('label');
    if (option.image) label.append(picture(option));
    if (option.beat) label.append(timing(option.beat));
    const radio = make('input');
    radio.type = 'radio';
    radio.name = q.id;
    radio.value = option.id;
    radio.checked = option.id === answer.choice;
    radio.onchange = () => {
      answer.choice = option.id;
      changed();
    };
    const title = make('span', 'choice');
    title.append(radio, option.title);
    label.append(title, make('span', 'detail', option.detail));
    if (q.pick === option.id) label.append(make('span', 'tag', '★ Suggested'));
    tile.append(label);
    options.append(tile);
  }
  const reason = make('p', 'reason');
  reason.append(make('strong', '', 'Why this pick? '), q.why);
  const note = make('textarea');
  note.placeholder = 'Add a note or suggest your own option…';
  note.setAttribute('aria-label', 'Note for ' + q.title);
  note.rows = 1;
  note.maxLength = 1500;
  note.value = answer.note;
  note.oninput = () => { answer.note = note.value; changed(true); };
  section.append(options, reason, note);
  const link = make('a');
  link.href = '#' + section.id;
  link.append(make('span', '', q.title), make('b'));
  const li = make('li');
  li.append(link);
  byId('reviewList').append(li);
  return section;
}

function refresh() {
  const questions = state.spec.questions;
  const open = questions.filter(q => !state.answers[q.id].choice);
  const count = questions.length - open.length;
  byId('counter').textContent = count + ' / ' + questions.length;
  byId('meter').style.width = (100 * count / questions.length) + '%';
  questions.forEach((q, idx) => {
    const pick = q.options.find(o => o.id === state.answers[q.id].choice);
    byId('question-' + q.id).classList.toggle('picked', !!pick);
    byId('reviewList').children[idx].querySelector('b').textContent = (pick ? pick.title : 'Choose') + ' ↗';
  });
  const first = byId('begin');
  first.href = open.length ? '#question-' + open[0].id : '#review';
  first.textContent = !count ? 'Start choosing ↓' : open.length ? 'Keep choosing ↓' : 'Review picks ↓';
  byId('picks').hidden = !open.length;
  byId('picks').textContent = count ? 'Fill remaining picks' : 'Use suggested picks';
  byId('record').disabled = byId('build').disabled = sending || !!open.length || !byId('provider').value;
  byId('provider').disabled = sending;
  byId('instructions').textContent = !byId('provider').value ? 'Select an available provider to send your picks.' :
    open.length ? 'Choose an option for each question to send. ' + open.length + ' left.' : '';
  squad?.refresh();
}

function changed(typing = false) {
  dirty = true;
  byId('status').textContent = 'Saving…';
  byId('copyStatus').textContent = '';
  byId('export').hidden = true;
  if (!typing) refresh();
  clearTimeout(timer);
  timer = setTimeout(save, typing ? 450 : 0);
}

async function flush() {
  while (dirty) {
    dirty = false;
    try {
      const result = await request(endpoint, {revision: state.revision, answers: state.answers, ideas: state.ideas});
      state.revision = result.revision;
    } catch (error) {
      dirty = true;
      byId('status').textContent = 'Unsaved';
      byId('status').className = 'error';
      byId('error').textContent = error.message;
      byId('alert').hidden = false;
      return false;
    }
  }
  byId('status').textContent = 'Saved';
  byId('status').className = '';
  byId('alert').hidden = true;
  return true;
}

function save() {
  clearTimeout(timer);
  if (saving) return saving;
  if (!dirty) return Promise.resolve(true);
  saving = flush().finally(() => { saving = null; });
  return saving;
}

async function copy() {
  const lines = [state.spec.title];
  for (const q of state.spec.questions) {
    const {choice, note} = state.answers[q.id];
    const option = q.options.find(o => o.id === choice);
    lines.push(q.title, option ? option.title + ' — ' + option.detail : '(open)');
    if (note) lines.push('My note — ' + note);
  }
  if (state.ideas) lines.push('Other ideas', state.ideas);
  const summary = lines.join('\n');
  try {
    await navigator.clipboard.writeText(summary);
    byId('copyStatus').textContent = 'Copied';
  } catch {
    const field = byId('export');
    field.value = summary;
    field.hidden = false;
    field.select();
    byId('copyStatus').textContent = 'Select Copy to take your answers with you.';
  }
}

async function send(what) {
  if (sending) return;
  sending = true;
  refresh();
  const provider = byId('provider').value;
  const message = byId('sendResult');
  message.textContent = 'Saving and opening ' + state.providers[provider] + '…';
  byId('content').inert = true;
  try {
    if (!await save()) throw new Error('Your picks have not been sent. Save them first.');
    const result = await request('/api/roadmap/item/' + itemId + '/send', {what, provider, revision: state.revision});
    if (!result.chat) throw new Error('Open the card to check the handoff.');
    location.assign('/#chats/' + result.chat);
  } catch (error) {
    message.textContent = error.message;
    byId('content').inert = false;
    sending = false;
    refresh();
  }
}

function render(data) {
  state = data;
  const spec = state.spec;
  const gallery = spec.studio && new URLSearchParams(location.search).has('models');
  if (gallery) {
    document.title = 'Inspect the collection · Rogue Desk';
    const root = byId('content');
    root.replaceChildren();
    const back = byId('reviewLink');
    back.href = location.pathname;
    back.textContent = 'Answer the workshop';
    byId('counter').textContent = '3D';
    const intro = make('section','catalogueIntro');
    intro.append(make('div','eyebrow','Field Crate / Model inspection'),make('h1','','The collection'),
      make('p','','Drag to rotate. Choose Find by position and tap the gun to find the closest pattern for the main detail. Click its title to take that pattern and wear back to the workshop.'));
    const grid=make('div','modelGrid');
    for (const q of spec.questions.filter(q=>q.skin)) {
      const card=make('article');
      const label=make('a','',q.title+' ↗');
      label.href=location.pathname+'#question-'+q.id;
      const heading=make('h2');
      heading.append(label);
      const linkRoll = (number, wear) => {
        const search = new URLSearchParams({wear});
        if (number) search.set('pattern',number);
        label.href = location.pathname+'?'+search+'#question-'+q.id;
      };
      label.title = 'Open this pattern and wear in the workshop';
      card.append(heading,skinView(q.skin,{linkRoll}));
      grid.append(card);
    }
    root.append(intro,grid);
    byId('load').hidden=true;
    root.hidden=false;
    return;
  }
  document.title = spec.title + ' · Rogue Desk';
  byId('kicker').textContent = 'Workshop  /  ' + spec.questions.length + ' decisions';
  const words = spec.title.split(' ');
  byId('title').append(words.slice(0, -1).join(' ') + ' ', make('span', 'gold', words.at(-1)));
  byId('intro').textContent = spec.intro || '';
  if (spec.studio) {
    byId('creator').hidden = false;
    byId('sheetLink').href = location.pathname + '?models=1';
    byId('ideas').placeholder = 'Another finish, a reference, a different first pair…';
  }
  if (spec.hero) {
    const hero = spec.hero;
    if (hero.skin && spec.studio) byId('feature').append(skinView(hero.skin, {cover:true}));
    else if (hero.clip) byId('feature').append(player(hero.clip, hero.title, true));
    else if (hero.image) byId('feature').append(picture(hero));
    if (hero.caption) byId('feature').append(make('figcaption', '', hero.caption));
  }
  spec.questions.forEach((q, index) => byId('questions').append(question(q, index)));
  if (spec.squad) squad = mountSquadWorkshop(state, changed);
  byId('ideas').value = state.ideas;
  byId('ideas').oninput = e => { state.ideas = e.target.value; changed(true); };
  byId('picks').onclick = () => {
    for (const q of spec.questions) {
      if (state.answers[q.id].choice) continue;
      state.answers[q.id].choice = q.pick;
      byId('question-' + q.id).querySelector('input[type=radio][value="' + q.pick + '"]').checked = true;
    }
    changed();
    byId('review').scrollIntoView();
  };
  for (const [key, name] of Object.entries(state.providers)) byId('provider').add(new Option(name, key));
  if (!state.providers[state.provider]) byId('provider').add(new Option('Choose provider', ''));
  byId('provider').value = state.providers[state.provider] ? state.provider : '';
  byId('provider').onchange = refresh;
  byId('record').onclick = () => send('decide');
  byId('build').onclick = () => send('answered');
  byId('copy').onclick = copy;
  byId('retry').onclick = save;
  byId('status').textContent = state.revision ? 'Saved' : 'Autosave';
  if (['done', 'dropped'].includes(state.stage)) byId('sendPanel').hidden = true;
  refresh();
  byId('load').hidden = true;
  byId('content').hidden = false;
  if (location.hash) {
    const target = squad && location.hash.startsWith('#question-') ? 'squad-controls' : location.hash.slice(1);
    byId(target)?.scrollIntoView();
  }
}

document.addEventListener('visibilitychange', () => {
  if (document.hidden) {
    for (const video of players) video.pause();
    if (dirty) save();
  }
});
window.addEventListener('beforeunload', e => {
  if (dirty || saving) {
    if (dirty) save();
    e.preventDefault();
    e.returnValue = true;
  }
});
window.addEventListener('pageshow', e => { if (e.persisted && !dirty) location.reload(); });
request(endpoint).then(async data => {
  if (data.spec.squad) {
    const style = make('link');
    style.rel = 'stylesheet';
    style.href = '/squad-workshop.css';
    document.head.append(style);
    await new Promise((resolve, reject) => {
      const script = make('script');
      script.src = '/squad-workshop.js';
      script.onload = resolve;
      script.onerror = () => reject(new Error('Could not load the group previews. Refresh the workshop.'));
      document.head.append(script);
    });
  }
  if (data.spec.studio) {
    await new Promise((resolve,reject) => {
      const script = document.createElement('script');
      script.src = '/skin-studio/preview.js';
      script.onload = resolve;
      script.onerror = () => reject(new Error('The finish preview could not load. Refresh the page to try again.'));
      document.head.append(script);
    });
  }
  render(data);
}).catch(error => {
  byId('load').textContent = 'Could not open this workshop. ' + error.message;
});
