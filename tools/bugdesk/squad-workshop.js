'use strict';

// Each seat count has a normal workshop question and its own saved draft. The
// preview can change without casting a vote. Keep all player data illustrative.
function mountSquadWorkshop(data, changed) {
  const {spec, answers} = data;
  const qs = spec.questions;
  const assets = '/workshops/squad/';
  const faces = ['wesker_re4', 'sheva_andf', 'chris_re6', 'jill_classic'];
  const names = ['Wesker', 'Sheva', 'Chris', 'Jill'];
  const maps = ['oil_refinery', 'stilt_village', 'palisade_village'];
  const tag = (kind, cls, ...children) => {
    const node = make(kind, cls);
    node.append(...children);
    return node;
  };
  const div = (cls, ...children) => tag('div', cls, ...children);
  const span = (cls, text) => make('span', cls, text);
  const button = (text, fn, cls = '') => {
    const node = make('button', cls, text);
    node.type = 'button';
    node.onclick = fn;
    return node;
  };
  const art = path => {
    const img = make('img');
    img.src = assets + path;
    img.alt = '';
    return img;
  };
  const face = i => art('portraits/' + faces[i] + '.png');
  const icon = key => art('icons/' + key + '.png');
  const scene = (q, option) => {
    const {layout, banner, lines, prompt, icon: symbol, local = 2, empty = [], leaders = [], icons = []} = option.preview;
    const people = names.slice(0, q.size);
    const card = (name, i, status) => empty.includes(i + 1)
      ? div('sPerson empty',span('sName', 'P' + (i+1) + '  /  OPEN'),span('sStatus',status || 'Waiting'))
      : div('sPerson' + (i + 1 === local ? ' local' : ''),
      face(i), div('sIdentity', span('sName', 'P' + (i+1) + '  ' + name),
        span('sStatus', status || (i + 1 === local ? 'YOU' : i ? 'READY' : 'HOST'))));
    const status = (name, i) => card(name, i, lines[i]);
    const roster = () => div('sRoster', ...people.map((name, i) => card(name, i)));
    const label = (line, i) => {
      const [a, b] = line.split('|');
      return div('sLine' + (i === 0 ? ' marked' : ''), span('', a), span('sValue', b || ''));
    };
    const list = () => div('sLines', ...lines.map(label));
    const stamp = div('sObjective', icon(symbol), div('', span('sMode', q.label), make('b', '', banner)));
    const body = div('sBody');
    const bar = div('sTop', span('sSlash', 'ROGUE  /  CO-OP'),span('', q.size + ' PLAYERS'));
    const board = div('sScene ' + (layout === 'row' ? 'lineup' : layout), bar, body,
      div('sBottom',span('',prompt),span('sMode',local ? 'P' + local + '  /  YOU' : 'SPECTATOR')));
    board.style.setProperty('--seats', q.size);
    board.style.setProperty('--map','url("' + assets + 'map_pictures/' + maps[q.map || 0] + '.jpg")');
    const team = () => people.map(status);
    if (layout === 'box' || layout === 'bag') {
      const box = layout === 'box';
      const count = box ? (option.id === 'a' ? 24 : 12) : 9;
      const start = count === 12 ? 13 : 1;
      const cells = div('sCells ' + (count === 24 ? 'full' : ''));
      const loot = ['handgun','ammo','herb','shotgun','ammo','key','heal','grenade','bolt','ammo','herb','heal'];
      for (let n=start;n<start+count;n++) {
        const selected = n === (box ? 17 : 5);
        const cell = div('sSlot' + (selected ? ' claimed' : ''),span('sSlotNo',String(n)));
        if (n <= (box ? 18 : 8)) cell.append(icon(selected ? 'ammo' : n===18 ? 'herb' : loot[(n-1)%loot.length]));
        if (selected) cell.append(span('sClaim',box ? 'P3' : '×6'));
        cells.append(cell);
      }
      const pane = div('sStore',cells);
      if (count === 12 || !box) pane.append(list());
      body.append(stamp,pane);
    } else if (layout === 'row' || layout === 'grid') {
      const cards = team();
      if (q.open && q.size === 3) {
        cards.push(div('sPerson empty', span('sName','+'), span('sStatus','P4  /  OPEN')));
        board.style.setProperty('--seats',4);
      }
      body.append(stamp, div('sCards', ...cards));
    } else if (layout === 'stack' || layout === 'ribbon' || layout === 'focus') {
      const mates = people.map((name,i) => {
        const unit = card(name,i,lines[i]);
        const hp = div('sHP');
        hp.style.setProperty('--hp', lines[i] === 'Down' ? '0%' : ['75%','83%','12%','51%'][i]);
        unit.append(hp);
        return unit;
      });
      body.append(stamp, div('sTeam', ...mates.filter((_,i)=>i!==local-1)), div('sSelf', icon('handgun'),span('','12 / 45')));
    } else if (layout === 'tiles' || layout === 'vote') {
      const tiles = lines.map((line,i) => {
        const [title, detail] = line.split('|');
        const tile = div('sTile'+(leaders.includes(i+1)?' winner':''),layout === 'vote' ? art('map_pictures/' + maps[i % 3] + '.jpg') : icon(icons[i] || symbol),
          span('sName',title),span('sStatus',detail || ''));
        return tile;
      });
      body.append(stamp, div('sTiles', ...tiles), roster());
    } else if (layout === 'table' || layout === 'rail') {
      body.append(stamp,div('sTable',...team()));
    } else if (layout === 'chart') {
      const bars = lines.map((line,i) => {
        const [name,value,width] = line.split('|');
        const fill = div('sFill');
        fill.style.width = Number(width) + '%';
        return div('sBar',span('',name),div('sTrack',fill),span('sValue',value));
      });
      body.append(stamp,div('sBars',...bars),roster());
    } else if (layout === 'radial' || layout === 'toast') {
      body.append(stamp, list(), roster());
    } else {
      body.append(div('sWindow', stamp, list()), roster());
    }
    board.setAttribute('role','img');
    board.setAttribute('aria-label',[q.size+' players', 'Viewing as P'+local, banner,...lines.map(x=>x.split('|').slice(0,2).join(' ')),prompt].join('. '));
    return board;
  };

  document.body.classList.add('squad');
  byId('kicker').textContent = 'Online co-op  /  ' + qs.length / 2 + ' views';
  byId('ideas').placeholder = 'A screen we missed, another balance rule or something you want to test…';
  const firstLobby = qs.find(q => q.id === 'lobby-4');
  const feature = byId('feature');
  feature.append(scene(firstLobby,firstLobby.options[0]), make('figcaption','','Layout studies using the mod’s menu art and MrPatriot’s portraits. Sample seats and names.'));
  const evidence = make('details','sEvidence');
  evidence.append(make('summary','','Playtest notes  ·  0.4.0h'));
  for (const item of spec.squad.evidence) {
    evidence.append(tag('p','',make('strong','',item.label + '  '),item.text));
  }
  const questions = byId('questions');
  questions.before(evidence);
  const select = make('select','sIndex');
  select.setAttribute('aria-label','Jump to a screen');
  const entries = [];
  let group;
  for (let k=0;k<qs.length;k+=2) {
    const q=qs[k];
    if (!group || group.label !== q.section) {
      group = make('optgroup');
      group.label = q.section;
      select.append(group);
    }
    const option = new Option(q.label,String(k));
    entries.push(option);
    group.append(option);
  }
  const title = make('span','eyebrow');
  const screenNumber = span('sPage','');
  const chapters = make('select','sChapters');
  chapters.setAttribute('aria-label','Jump to a chapter');
  for (const section of select.children) chapters.add(new Option(section.label,section.firstElementChild.value));
  const display = make('figure','sDisplay');
  const caption = make('figcaption');
  caption.setAttribute('aria-live','polite');
  const next = button('Next view →',()=>go(current+2), 'primary');
  const previous = button('← Previous',()=>go(current-2));
  const open = button('Next unanswered',()=>{
    for(let i=1;i<=qs.length;i++) {
      const index=(current+i)%qs.length;
      if(!answers[qs[index].id].choice) return go(index);
    }
  });
  const both = button('',()=>{
    const dst = current ^ 1;
    const choice = answers[qs[current].id].choice;
    if (!choice || answers[qs[dst].id].choice) return;
    const radio = panels[dst].querySelector('input[value="' + choice + '"]');
    if (radio) { radio.click(); go(dst); }
  });
  const sectionPicks = button('Use chapter suggestions',()=>{
    const section = qs[current].section;
    qs.forEach((q,i)=>{
      if(q.section!==section || answers[q.id].choice) return;
      answers[q.id].choice=q.pick;
      panels[i].querySelector('input[value="' + q.pick + '"]').checked=true;
    });
    changed();
  });
  sectionPicks.title='Fill unanswered choices for both sizes in this chapter';
  const tabs=[3,4].map(n => button(n+' players',()=>go((current & ~1)+n-3)));
  const top = div('sPickHead', div('sSection',title,screenNumber),div('sControls',chapters,select,div('sTabs',...tabs)));
  top.id = 'squad-controls';
  const panels = Array.from(questions.children);
  questions.prepend(top);
  const otherDetail = make('p','sHint');
  const otherChoice = div('sApply',otherDetail,both);
  questions.append(otherChoice,div('sActions',previous,open,next),div('sChapter',sectionPicks));
  questions.append(make('p','sHint','A gold edge marks you. Preview either option before choosing. Each group size saves separately. Chapter suggestions fill only unanswered choices.'));
  const card = div('sPicture');
  const dialog = make('dialog','sZoom');
  dialog.setAttribute('aria-label','Larger layout preview');
  const large = make('figure','sDisplay');
  const zoomOptions = div('sZoomOptions');
  const zoom = button('Enlarge',()=>{updateDialog();dialog.showModal();});
  dialog.append(large,div('sControls',zoomOptions,button('Close',()=>dialog.close())));
  document.body.append(dialog);
  card.append(display,div('sCaption',caption,zoom));
  let current = -1;
  let preview;
  function offerBoth(){
    const q=qs[current],other=qs[current^1];
    const otherOption=other.options.find(o=>o.id===answers[q.id].choice);
    otherChoice.hidden=!otherOption || !!answers[other.id].choice || preview!==otherOption.id;
    if(otherChoice.hidden)return;
    otherDetail.textContent=other.size+' players  ·  '+otherOption.title+' — '+otherOption.detail;
    both.textContent='Use this for '+other.size+' players too';
  }
  function updateDialog(){
    const q=qs[current];
    large.replaceChildren(scene(q,q.options.find(o=>o.id===preview)));
    zoomOptions.replaceChildren(...q.options.map(option=>{
      const btn=button(option.title,()=>show(option));
      btn.setAttribute('aria-pressed',String(option.id===preview));
      return btn;
    }));
  }
  function show(option) {
    const q=qs[current];
    preview=option.id;
    display.replaceChildren(scene(q,option));
    caption.textContent='Preview  /  '+q.size+' players  ·  '+option.title+
      (answers[q.id].choice===preview?'  ✓ Your pick':'');
    panels[current].querySelectorAll('.sTry').forEach((btn,i)=>{
      btn.setAttribute('aria-pressed',String(q.options[i].id===preview));
    });
    offerBoth();
    if(dialog.open)updateDialog();
  }
  panels.forEach((panel,index)=>{
    const q=qs[index];
    panel.hidden=true;
    panel.querySelector('.number').remove();
    panel.querySelector('h2').textContent=q.label;
    panel.querySelectorAll('.option').forEach((tile,i)=>{
      const option=q.options[i];
      const btn=button('Preview',()=>show(option),'sTry');
      btn.setAttribute('aria-label','Preview '+option.title);
      tile.prepend(btn);
      tile.querySelector('input').addEventListener('change',()=>{if(current===index)show(option);});
    });
  });
  function go(index) {
    location.hash=index>=qs.length?'review':'question-'+qs[Math.max(0,index)].id;
  }
  select.onchange=()=>go(Number(select.value)+(current&1));
  chapters.onchange=()=>go(Number(chapters.value)+(current&1));
  function refresh() {
    if(current<0)return;
    const q=qs[current];
    let remaining=0;
    for (let k=0;k<qs.length;k+=2) {
      const n=Number(!!answers[qs[k].id].choice)+Number(!!answers[qs[k+1].id].choice);
      entries[k/2].textContent=String(k/2+1).padStart(2,'0')+'   '+qs[k].label+(n===2?'   ✓':n===1?'   ½':'');
      if(qs[k].section===q.section)remaining+=2-n;
    }
    tabs.forEach((tab,k)=>{
      const p=qs[(current&~1)+k];
      tab.textContent=p.size+' players'+(answers[p.id].choice?' ✓':'');
      tab.setAttribute('aria-pressed',String(p===q));
    });
    const answer=answers[q.id].choice;
    previous.disabled=current<2;
    next.textContent=current>=qs.length-2?'Review picks ↓':'Next view →';
    open.hidden=qs.every(p=>answers[p.id].choice);
    sectionPicks.hidden=!remaining;
    sectionPicks.textContent='Use suggestions for both sizes · '+remaining+' open in '+q.section;
    if(answer)show(q.options.find(o=>o.id===answer));
    else offerBoth();
  }
  function displayQuestion(index, scroll) {
    if (current>=0)panels[current].hidden=true;
    current=index;
    const q=qs[index], panel=panels[index];
    panel.hidden=false;
    const chapter=[...chapters.options].findIndex(opt=>opt.text===q.section);
    chapters.selectedIndex=chapter;
    title.textContent='Chapter '+(chapter+1)+' of '+chapters.length;
    screenNumber.textContent='View '+(Math.floor(index/2)+1)+' of '+qs.length/2;
    select.value=String(index&~1);
    panel.querySelector('.qhead').after(card);
    show(q.options.find(o=>o.id===(answers[q.id].choice||q.pick)));
    refresh();
    if(scroll)top.scrollIntoView({block:'start'});
  }
  function route(initial=false) {
    const target=location.hash.slice(1);
    const index=qs.findIndex(q=>'question-'+q.id===target);
    if(index>=0 || initial)displayQuestion(index>=0?index:0,!initial);
    if(target==='review')byId('review').scrollIntoView();
  }
  window.addEventListener('hashchange',()=>route());
  // An anchor to the current view must also take the reviewer back to the size controls.
  document.addEventListener('click',event=>{
    const a=event.target.closest('a');
    if(a?.hash===location.hash && a.hash.startsWith('#question-')){event.preventDefault();route();}
  });
  route(true);
  return {refresh};
}
