// The art is a material layer. The private workshop renders the local 3D meshes
// from the player's copy of the game with the same renderer as Finish Studio.
(() => {
  'use strict';
  const models=new Map();
  const presets={
    m29:[660,190,191],ak74:[270,593,127],svd:[676,135,349],m92f:[99,517,422],
    lhawk:[100,863,646],m37:[239,655,22],sig556:[712,841,346]
  };
  const landmarks={
    m29:['sun',0,0], ak74:['hyena’s eye',20,-47], svd:['kraken’s eyes',0,-16],
    m92f:['ferry',0,0], lhawk:['flower',0,0], m37:['crocodile’s eye',-23,-46],
    sig556:['heart',0,15]
  };

  function ink(id,wear) {
    const eye=id==='specimen03';
    const canvas=make('canvas');
    canvas.width=eye?1440:1024;
    canvas.height=eye?600:512;
    const c=canvas.getContext('2d');
    if(eye) { c.scale(2,2); paintIris(c,wear); }
    else paintMotif(c,id);
    return c.getImageData(0,0,canvas.width,canvas.height);
  }
  function button(label,action) {
    const el=make('button','',label);
    el.type='button';
    el.onclick=action;
    return el;
  }
  function choices(labels,selected,change) {
    const group=make('div','grade');
    const update=()=>Array.from(group.children,(el,i)=>el.setAttribute('aria-pressed',String(i===selected)));
    labels.forEach((text,i)=>group.append(button(text,()=>{selected=i;update();change(i);})));
    update();
    return group;
  }

  globalThis.skinView = function(id,{cover=false,linkRoll=null,example=null}={}) {
    const paint=fieldPaints.find(p=>p.id===id);
    const gun=paint.guns[0], eye=gun==='hydra';
    const frame=make('div','skinView');
    const panel=make('div','sketch');
    const art=make('canvas');
    const title=make('div','skinTitle','Loading 3D model…');
    const caption=make('div','skinInfo','Drag to rotate');
    const source=make('span','meshSource');
    const status=make('div','meshFoot');
    status.append(caption,source);
    art.setAttribute('aria-label','3D view of '+paint.name+'. Drag or use arrow keys to rotate. Home resets the view.');
    panel.append(title,art,status);
    frame.append(panel);
    const grades=['mint','field','battered'];
    const number=Number(example?.get('pattern'));
    let seed=eye?1:Number.isInteger(number)&&number>=1&&number<=1000?number:presets[gun][0];
    let wear=grades.includes(example?.get('wear'))?example.get('wear'):'mint';
    let mesh,layer,finish=2,raf,settle;
    let finding=false, hitTest=null, message='';
    const camera=gunModel.orbit(art,()=>{message='';schedule(true);});
    caption.setAttribute('role','status');
    if(cover) Object.assign(camera.view,{yaw:-29,pitch:16});
    function render(moving=false) {
      if(!mesh) return;
      const width=moving?576:Math.min(1536,Math.max(800,Math.round(panel.clientWidth*1.6)));
      if(art.width!==width) {art.width=width;art.height=Math.round(width*.48);}
      const reg=gunModel.draw(art,mesh,{paint:finish?paint:null,number:seed,wear,
        view:camera.view,layer:finish===2?layer:null,mode:eye?'eye':'pattern',
        onPick:finding ? pick=>{hitTest=pick;} : null});
      const placement=eye?'Fixed eye':('#'+seed+(reg?'  ·  Centre '+Math.round((reg.x+1)*50)+'% along gun':''));
      title.textContent=finish===0?'Original model':paint.name+'  /  '+(finish===1?'Base coat':placement);
      caption.textContent=message || (finding ? 'Tap the gun to position the '+landmarks[gun][0]
        : camera.view.zoom>1.3?'Drag to pan':'Drag to rotate');
    }
    function schedule(moving=false) {
      if(linkRoll) linkRoll(eye?null:seed,wear);
      clearTimeout(settle);
      cancelAnimationFrame(raf);
      raf=requestAnimationFrame(()=>render(moving));
      if(moving) settle=setTimeout(()=>schedule(),160);
    }
    const reset=()=>camera.angle(-17,14);
    art.ondblclick=reset;
    if(!cover) {
      const row=make('div','skinBar row');
      row.append(button('Side',()=>camera.angle(0,0)),button('Reverse',()=>camera.angle(180,0)),
        button('Top',()=>camera.angle(0,90)),button('Three-quarter',reset),
        button('Inspect 2×',()=>{
          camera.angle(0,0,2);
          const reg=gunModel.placement(mesh,paint,seed,eye?'eye':'pattern');
          camera.view.x=-reg.x*.76;camera.view.y=reg.y*1.55;
        }));
      const modes=make('div','skinBar row');
      const designs=choices(['Stock','Base coat','Full design'],2,i=>{finish=i;message='';schedule();});
      modes.append(designs,
        choices(['Mint','Field','Battered'],grades.indexOf(wear),i=>{
          wear=grades[i];
          if(eye) layer=ink(id,wear);
          schedule();
        }));
      const bar=make('div','skinBar rolls row');
      if(!eye) {
        const input=make('input');
        input.type='number'; input.min=1; input.max=1000; input.step=1; input.value=seed;
        input.setAttribute('aria-label',paint.name+' pattern number from 1 to 1000');
        const picks=make('div','grade examples');
        const find=button('Find by position',()=> {
          if(!finding && finish!==2) designs.lastElementChild.click();
          setFinding(!finding);
          schedule();
        });
        find.setAttribute('aria-pressed','false');
        find.title='Tap a spot on the gun to find the closest pattern for the '+landmarks[gun][0]+'.';
        function setFinding(active) {
          finding=active;
          hitTest=null;
          message='';
          art.style.cursor=active?'crosshair':'grab';
          find.textContent=active?'Cancel search':'Find by position';
          find.setAttribute('aria-pressed',String(active));
        }
        function setNumber(value) {
          setFinding(false);
          input.value=seed=Math.min(1000,Math.max(1,Math.round(Number(value)||1)));
          Array.from(picks.children,(b,i)=>b.setAttribute('aria-pressed',String(seed===presets[gun][i])));
          schedule();
        }
        const rotate=art.onpointerdown;
        art.onpointerdown=e=>{
          if(!finding) return rotate(e);
          if(!e.isPrimary || e.button!==0 || !hitTest) return;
          const box=art.getBoundingClientRect();
          const point=hitTest((e.clientX-box.left)/box.width,(e.clientY-box.top)/box.height);
          if(!point) {
            caption.textContent='Tap a solid part of the gun';
            return;
          }
          if(finish!==2) designs.lastElementChild.click();
          setNumber(gunModel.nearestPattern(mesh,paint,point,landmarks[gun].slice(1)));
          message='Closest roll for the '+landmarks[gun][0]+' · #'+seed;
        };
        input.onchange=()=>setNumber(input.value);
        input.onkeydown=e=>{if(e.key==='Enter') input.blur();};
        presets[gun].forEach(n=>picks.append(button('#'+n,()=>setNumber(n))));
        Array.from(picks.children,(b,i)=>b.setAttribute('aria-pressed',String(seed===presets[gun][i])));
        bar.append(make('span','rollLabel','Pattern'),input,
          button('Shuffle',()=>setNumber(1+(seed+Math.floor(Math.random()*999))%1000)),
          picks,find);
        if(!linkRoll) bar.append(button('Note this roll',()=>{
            const field=frame.parentElement.querySelector('textarea');
            const note='Pattern #'+seed+' · '+wear+'.';
            if(!field.value.includes(note)) {
              if(field.value.length+note.length+1>field.maxLength) return field.focus();
              field.value+=(field.value.trim()?'\n':'')+note;
              field.dispatchEvent(new Event('input'));
            }
            field.focus({preventScroll:true});
            caption.textContent='Added to your notes';
          }));
      } else {
        bar.append(make('span','rollLabel','Fixed placement  /  Only wear changes. The iris stays on the receiver.'));
      }
      frame.append(row,modes,bar);
      for(const controls of [row,modes,bar]) controls.inert=true;
    }
    async function init() {
      try {
        if(!models.has(gun)) models.set(gun,gunModel.load(gun));
        mesh=await models.get(gun);
        const tris=mesh.meshes.reduce((sum,m)=>sum+m.index.length/3,0);
        source.textContent=mesh.source+'  /  '+tris.toLocaleString('en')+' triangles';
        layer=ink(id,wear);
        for(const row of frame.querySelectorAll('.skinBar')) row.inert=false;
        schedule();
      } catch(error) {
        models.delete(gun);
        title.textContent='3D preview unavailable';
        caption.textContent=error.message;
        source.replaceChildren(button('Retry',init));
      }
    }
    if(cover || !('IntersectionObserver' in window)) init();
    else {
      const observer=new IntersectionObserver(([entry])=>{
        if(entry.isIntersecting) {observer.disconnect();init();}
      },{rootMargin:'350px'});
      observer.observe(frame);
    }
    return frame;
  };
})();
