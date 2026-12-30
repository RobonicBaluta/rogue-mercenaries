(() => {
  'use strict';
  const $ = id => document.getElementById(id);
  const {weapons, paints, reserved} = JSON.parse($('catalogue').textContent);
  const grades = ['mint','field','battered'];
  const patterns = {
    solid:'One gradient from the darkest recesses to the brightest edges. Pattern numbers change wear and any variable artwork placement.',
    stripes:'Each colour occupies a band until the next stop. Lower the scale for wider stripes.',
    camo:'Hard-edged patches. Place a small accent near the middle of the range to see it more often.',
    veins:'The middle colours follow winding lines. Try a bright stop at 50% between two dark stops at 46% and 54%.',
    worn:'One colour leaves some of the original surface exposed. The drop’s wear adds further scuffs.'
  };
  const colour = /^#[0-9a-f]{6}$/i;
  const word = /^[a-z0-9]{1,10}$/;
  const getGun = () => weapons.find(w => w.id === $('gun').value);
  let stops, grade = 'mint', manuallyNamed = false, drawing;
  const shortId = name => name.toLowerCase().normalize('NFD').replace(/[^a-z0-9]/g,'').slice(0,10);
  const name = () => $('name').value.trim();
  const number = () => fixed() ? 1 : Math.min(1000,Math.max(1,Math.round(Number($('seed').value) || 1)));
  const hex = input => input.value.toLowerCase();
  const cleanText = s => s.replace(/[\x00-\x1f\x7f]/g, ' ').trim();

  // The PNG and game model live only in this page. Recipe coordinates are
  // relative to the 720 × 300 orthographic side view, independent of orbit.
  const W = $('art').width, H = $('art').height;
  const units = {size:'%', x:' px', y:' px', angle:'°', opacity:'%'};
  const artKeys = Object.keys(units);
  const slider = key => $('art-' + key);
  const placement = () => ({mode:$('art-mode').value,...Object.fromEntries(artKeys.map(key => [key,slider(key).valueAsNumber]))});
  const hasPlacement = () => !$('artControls').hidden;
  const fixed = () => hasPlacement() && $('art-mode').value === 'fixed';
  let source = null, artVersion = 0, decoding = false, layer;
  const hosted = location.protocol === 'https:' || location.protocol === 'http:';
  const models = new Map();
  let model = null, loadVersion = 0, guideKey = '';
  const camera = gunModel.orbit($('art'),queueRender);
  $('side').onclick = () => camera.angle(0,0);
  $('reverse').onclick = () => camera.angle(180,0);
  $('topView').onclick = () => camera.angle(0,90);
  $('resetView').onclick = () => camera.angle(-17,14);
  $('zoom').oninput = () => {
    camera.view.zoom = $('zoom').valueAsNumber / 100;
    queueRender();
  };

  function artCanvas() {
    const canvas = document.createElement('canvas');
    canvas.width = W;
    canvas.height = H;
    return canvas;
  }
  // A neutral material sample is the only preview until the actual archive
  // is available. The gradient lets solid finishes show the full tonal ramp.
  const swatch = artCanvas().getContext('2d').createImageData(W,H);
  for (let y=0; y<H; ++y) {
    for (let x=0; x<W; ++x) {
      const i = 4*(y*W+x);
      const value = 25 + 175*x/W + 30*Math.sin(Math.PI*y/H);
      swatch.data[i] = swatch.data[i+1] = swatch.data[i+2] = value;
      swatch.data[i+3] = 255;
    }
  }
  function drawSwatch(paint) {
    const ctx = $('art').getContext('2d');
    const result = ctx.createImageData(W,H);
    result.data.set(paintTexture(swatch,paint,number(),grade).data);
    ctx.putImageData(result,0,0);
  }
  function setModel(next) {
    model = next;
    guideKey = '';
    $('orbitTools').hidden = !model;
    $('archiveLink').hidden = !!model || !getGun().crate;
    $('outline').disabled = $('loadArt').disabled = !model;
    $('art').tabIndex = model ? 0 : -1;
    $('art').setAttribute('aria-disabled',String(!model));
    $('art').setAttribute('aria-label',model ? '3D preview of ' + getGun().name + '. Use arrow keys to rotate.' : 'Paint swatch');
    $('basis').textContent = model ? '3D model  /  ' + getGun().name + '  /  ' + model.source :
      getGun().crate ? 'Paint swatch  /  Open the weapon file to preview it in 3D.' : 'Paint swatch  /  No 3D model for this target.';
    $('outlineNote').textContent = model ? 'Template · ' + getGun().name + ' side view' :
      getGun().crate ? 'Open ' + getGun().archive + ' in step 01 to make the template.' : 'Choose a Field Crate gun to work with a 3D model.';
    camera.angle(-17,14);
  }
  async function loadModel(file) {
    const w = getGun(), version = ++loadVersion;
    const status = $('archiveStatus');
    status.classList.remove('problem');
    status.textContent = '';
    $('archiveBox').hidden = !w.crate;
    if (!file) setModel(models.get(w.crate) || null);
    if (!w.crate) return;
    $('openArchive').textContent = 'Open ' + w.archive;
    $('archivePath').textContent = 'Resident Evil 5\\nativePC_MT\\Image\\Archive\\' + w.archive;
    if (!file && (model || !hosted)) {
      if (model) status.textContent = '3D model ready.';
      return;
    }
    status.textContent = 'Opening ' + w.archive + '…';
    try {
      // Only the hosted Desk can request its own local model cache. A file:
      // copy reads a File passed by the picker and never requests a server.
      const next = file ? await readGunArchive(file,w.crate) : await gunModel.load(w.crate);
      if (version !== loadVersion) return;
      models.set(w.crate,next);
      setModel(next);
      status.textContent = file ? '3D model loaded on this device.' : '3D model loaded from Rogue Desk.';
    } catch (error) {
      if (version !== loadVersion) return;
      status.classList.add('problem');
      status.textContent = file ? error.message + (model ? ' The previous model is still open.' : '') :
        'The Desk model is unavailable. Open ' + w.archive + ' from your game folder.';
    }
  }
  $('openArchive').onclick = () => $('archiveFile').click();
  $('archiveFile').onchange = () => {
    const file = $('archiveFile').files[0];
    $('archiveFile').value = '';
    if (file) loadModel(file);
  };

  // Trace the transparent boundary and the dark side of strong panel edges.
  // Leave the interior clear so the guide can sit above a drawing layer too.
  $('outline').onclick = () => {
    if (!model) return;
    const canvas = artCanvas(), ctx = canvas.getContext('2d');
    gunModel.draw(canvas,model);
    const pixels = ctx.getImageData(0,0,W,H).data;
    const lines = ctx.createImageData(W,H), out = lines.data;
    const offsets = [-4,4,-4*W,4*W];
    for (let i=0; i<pixels.length; i+=4) {
      if (!pixels[i+3]) continue;
      let strength = 0;
      for (const offset of offsets) {
        const j = i + offset;
        const alpha = pixels[j+3] || 0;
        strength = Math.max(strength,255-alpha,alpha ? (pixels[j]-pixels[i]-24)*1.6 : 0);
      }
      out[i] = 35; out[i+1] = 59; out[i+2] = 71;
      out[i+3] = Math.min(255,strength)*pixels[i+3]/255;
    }
    ctx.putImageData(lines,0,0);
    const file = getGun().id + '-outline.png';
    canvas.toBlob(blob => blob ? download(blob,file) : report('Unable to make the outline.',true));
  };

  function artworkImage() {
    if (!source || !model) return null;
    const pos = placement();
    const key = [artVersion,pos.size,pos.x,pos.y,pos.angle,pos.opacity].join('/');
    if (layer?.key !== key) {
      const canvas = layer?.canvas || artCanvas();
      const ctx = canvas.getContext('2d',{willReadFrequently:true});
      const scale = Math.min(W/source.width,H/source.height) * pos.size/100;
      ctx.clearRect(0,0,W,H);
      ctx.save();
      ctx.translate(W/2 + pos.x,H/2 + pos.y);
      ctx.rotate(pos.angle * Math.PI/180);
      ctx.imageSmoothingQuality = 'high';
      ctx.globalAlpha = pos.opacity/100;
      ctx.drawImage(source,-source.width*scale/2,-source.height*scale/2,source.width*scale,source.height*scale);
      ctx.restore();
      const image = ctx.getImageData(0,0,W,H);
      layer = {key,canvas,image};
    }
    return layer.image;
  }
  function artStatus(text,problem = false) {
    $('artSource').textContent = text;
    $('artSource').classList.toggle('problem',problem);
  }
  function resetArtwork(saved) {
    ++artVersion;
    decoding = false;
    source?.close();
    source = layer = null;
    $('artControls').hidden = !saved;
    $('restore').hidden = !saved;
    $('artWarning').hidden = true;
    $('art-mode').value = saved?.mode || 'fixed';
    for (const key of artKeys) slider(key).value = saved ? saved[key] : slider(key).defaultValue;
    artStatus(saved ? 'Placement restored. Select the original PNG to see your artwork again.' : '');
  }
  $('removeArt').onclick = () => { resetArtwork(); change(); };
  $('fitArt').onclick = () => {
    for (const key of ['size','x','y','angle']) slider(key).value = slider(key).defaultValue;
    change();
  };
  for (const key of artKeys) slider(key).oninput = change;
  $('art-mode').onchange = change;
  $('loadArt').onclick = () => $('artFile').click();
  $('artFile').onchange = async () => {
    const file = $('artFile').files[0];
    if (!file) return;
    $('artFile').value = '';
    const version = ++artVersion;
    decoding = true;
    artStatus('Opening the PNG on this device…');
    try {
      // Check the PNG signature and dimensions before asking for a decoded bitmap.
      const head = new DataView(await file.slice(0,24).arrayBuffer());
      if (head.getUint32(0) !== 0x89504e47 || head.getUint32(4) !== 0x0d0a1a0a ||
          head.getUint32(12) !== 0x49484452) throw new Error();
      if (head.getUint32(16)*head.getUint32(20) > 24_000_000) {
        if (version === artVersion) artStatus('Please resize the PNG below 24 megapixels. The template is 720 × 300.',true);
        return;
      }
      const bitmap = await createImageBitmap(file);
      if (version !== artVersion) { bitmap.close(); return; }
      source?.close();
      source = bitmap;
      layer = null;
      $('artControls').hidden = false;
      $('restore').hidden = true;
      artStatus('Loaded locally · ' + source.width + ' × ' + source.height + ' px');
      change();
    } catch {
      if (version === artVersion) artStatus('Unable to open that image. Choose a valid PNG exported by your image editor.',true);
    } finally {
      if (version === artVersion) decoding = false;
    }
  };

  {
    const canvas = $('artMini');
    let drag;
    canvas.onpointerdown = e => {
      if (!source || !model || e.button !== 0 || !e.isPrimary) return;
      const rect = canvas.getBoundingClientRect();
      drag = {id:e.pointerId,x:e.clientX,y:e.clientY,start:placement(),scale:Math.max(W/rect.width,H/rect.height)};
      canvas.setPointerCapture(e.pointerId);
    };
    canvas.onpointermove = e => {
      if (!source || !model || drag?.id !== e.pointerId) return;
      slider('x').value = Math.round(drag.start.x + (e.clientX-drag.x)*drag.scale);
      slider('y').value = Math.round(drag.start.y + (e.clientY-drag.y)*drag.scale);
      change();
    };
    canvas.onlostpointercapture = () => { drag = null; };
  }

  for (const group of ['Field Crate', 'Other weapons · concept only', 'Named weapons · concept only']) {
    const list = document.createElement('optgroup');
    list.label = group;
    for (const gun of weapons.filter(w => w.group === group)) list.append(new Option(gun.name, gun.id));
    $('gun').append(list);
  }
  function updateGun() {
    const w = getGun();
    $('targetName').textContent = w.name;
    $('eligibility').textContent = w.crate ? 'This gun supports Field Crate paint recipes.' :
      'This weapon needs further game support. Your proposal keeps its exact name and is labelled concept only.';
    loadModel();
    $('hint').textContent = 'Art idea · ' + w.tip + ' Describe precise placement in your notes.';
  }
  function showStops() {
    const worn = $('pattern').value === 'worn';
    const list = $('stopList');
    list.replaceChildren();
    stops.forEach(([at, value], i) => {
      if (worn && i) return;
      const row = document.createElement('div');
      row.className = 'stop';
      const swatch = document.createElement('input');
      swatch.type = 'color';
      swatch.value = value;
      const code = document.createElement('input');
      code.type = 'text';
      code.pattern = '#[a-fA-F0-9]{6}';
      code.maxLength = 7;
      code.required = true;
      code.value = value;
      const position = document.createElement('input');
      position.type = 'number';
      position.min = i ? stops[i-1][0] + 1 : 0;
      position.max = i + 1 < stops.length ? stops[i+1][0] - 1 : 100;
      position.step = 1;
      position.value = at;
      position.disabled = !i;
      position.required = true;
      position.hidden = worn;
      const remove = document.createElement('button');
      remove.textContent = '×';
      remove.disabled = !i || stops.length <= 2;
      remove.hidden = worn;
      for (const [el, action] of [[swatch,'Select colour'],[code,'Hex code'],[position,'Start percent'],[remove,'Remove colour']]) {
        el.setAttribute('aria-label',action + ' ' + (i + 1));
      }
      swatch.oninput = () => { code.value = stops[i][1] = hex(swatch); change(); };
      code.oninput = () => {
        if (colour.test(code.value)) swatch.value = stops[i][1] = hex(code);
        change();
      };
      position.oninput = () => {
        if (position.validity.valid) {
          stops[i][0] = Number(position.value);
          if (i > 0) list.children[i-1].querySelector('[type=number]').max = stops[i][0]-1;
          if (i+1 < stops.length) list.children[i+1].querySelector('[type=number]').min = stops[i][0]+1;
        }
        change();
      };
      remove.onclick = () => { stops.splice(i,1); showStops(); change(); };
      row.append(swatch,code,position,remove);
      list.append(row);
    });
    $('position').hidden = $('add').hidden = $('stopHelp').hidden = worn;
    $('add').disabled = stops.length >= 8;
    $('explain').textContent = patterns[$('pattern').value];
    $('scaleRow').hidden = $('pattern').value === 'solid';
  }
  $('add').onclick = () => {
    const gaps = stops.map(([at],i) => (stops[i+1]?.[0] ?? 100) - at);
    const i = gaps.indexOf(Math.max(...gaps));
    stops.splice(i+1, 0, [stops[i][0] + Math.ceil(gaps[i]/2), $('menu').value]);
    showStops();
    change();
  };
  function setPaint(p) {
    $('pattern').value = p.pattern;
    $('scale').value = p.scale;
    $('shine').value = p.shine;
    $('menu').value = p.menu;
    stops = p.ramp.map(([at, value]) => [Math.round(at * 100), value]);
    if (stops.length === 1) stops.push([68,'#eeeecc']);
    showStops();
  }
  function design() {
    const w = getGun();
    const pattern = $('pattern').value;
    const paint = {
      id:$('code').value, name:name(), pattern, scale:Number($('scale').value),
      ramp:(pattern === 'worn' ? stops.slice(0,1) : stops).map(([at,c]) => [at/100,c]),
      shine:Number($('shine').value), menu:hex($('menu'))
    };
    if (w.crate) Object.assign(paint,{rarity:'legendary',guns:[w.crate]});
    return paint;
  }
  function change() {
    $('status').textContent = '';
    $('message').hidden = true;
    $('message').value = '';
    $('size').value = Number($('scale').value).toFixed(2);
    $('gloss').value = Number($('shine').value).toFixed(2) + '×';
    $('seed').disabled = $('shuffle').disabled = $('seedControls').hidden = fixed();
    $('lockedSeed').hidden = !fixed();
    $('artModeHint').textContent = fixed()
      ? 'Keeps your art exactly where you place it. Pattern #1 is locked. Try all three wear levels.'
      : 'Each pattern number shifts, turns and scales the design. Use Shuffle in the 3D preview. The guide below always shows your starting placement.';
    for (const key of artKeys) $('art-' + key + '-value').value = slider(key).value + units[key];
    const unavailable = !word.test($('code').value) || reserved.includes($('code').value);
    $('code').setAttribute('aria-invalid', String(unavailable));
    $('idNote').textContent = unavailable ? 'Choose an unused ID of 1–10 lowercase letters or digits.' : 'The ID is valid for this kit. The team checks it against new submissions.';
    for (const btn of $('wear').children) {
      btn.classList.toggle('active', grade === btn.dataset.grade);
      btn.setAttribute('aria-pressed',String(grade === btn.dataset.grade));
    }
    queueRender();
  }
  function queueRender() {
    cancelAnimationFrame(drawing);
    drawing = requestAnimationFrame(render);
  }
  function render() {
    const paint = design(), gun = getGun();
    $('serial').textContent = (fixed() ? 'Fixed' : '#' + number()) + ' / ' + grade;
    $('piece').textContent = name() || 'Untitled finish';
    $('piece').style.color = '';
    $('piece').style.borderLeft = '5px solid ' + paint.menu;
    $('piece').style.paddingLeft = '12px';
    const step = ['camo','stripes'].includes(paint.pattern);
    const bands = paint.ramp.map(([at,c],i,r) => c + ' ' + at*100 + '%' + (step ? ' ' + (r[i+1]?.[0] ?? 1)*100 + '%' : ''));
    $('bands').style.background = bands.length === 1 ? paint.ramp[0][1] : 'linear-gradient(90deg,' + bands.join(',') + ')';
    $('tier').textContent = !model ? 'Paint swatch' : hasPlacement() ? (source ? 'Illustrated concept' : 'Artwork PNG needed') :
      'Field Crate  /  Proposal';
    $('zoom').value = Math.round(camera.view.zoom * 100);
    $('zoomValue').value = $('zoom').value + '%';
    const image = artworkImage();
    $('sideGuide').hidden = !image;
    $('artMini').classList.toggle('movable',!!image);
    if (!image) $('artWarning').hidden = true;
    if (model) {
      // The guide always shows the unshifted print, independent of orbit or a
      // rolled placement. Cache it while the user is turning the main model.
      if (image) {
        const key = layer.key + grade + JSON.stringify(paint);
        if (key !== guideKey) {
          gunModel.draw($('artMini'),model,{paint,number:1,wear:grade,layer:image,mode:'fixed'});
          const mask = $('artMini').getContext('2d').getImageData(0,0,W,H).data;
          let visible = false;
          for (let i=3; i<mask.length; i+=4) {
            if (mask[i] && image.data[i]) { visible = true; break; }
          }
          $('artWarning').hidden = visible;
          guideKey = key;
        }
      }
      gunModel.draw($('art'),model,{paint,number:number(),wear:grade,view:camera.view,
        layer:image,mode:fixed() ? 'fixed' : 'custom'});
    } else drawSwatch(paint);
    const icon = $('icon').getContext('2d');
    icon.clearRect(0,0,102,102);
    icon.drawImage($('art'),0,30,102,42);
  }
  function report(text, problem = false) {
    $('status').textContent = text;
    $('status').classList.toggle('problem',problem);
  }
  function proposal(requireArtwork = false) {
    if (decoding) return report('Wait for the artwork to finish loading.',true);
    if (requireArtwork && hasPlacement() && !model) return report('Load the Field Crate model or choose Remove artwork before sharing.',true);
    if (requireArtwork && hasPlacement() && !source) return report('Load the original PNG or choose Remove artwork before sharing the preview.',true);
    if (!name()) return report('Give the finish a name in step 01.', true);
    if (!word.test($('code').value) || reserved.includes($('code').value)) return report('Choose an unused 1–10 character ID in step 01.', true);
    if ($('stopList').querySelector(':invalid')) return report('Check the hex codes and increasing percentages in step 02.', true);
    if (!fixed() && (!$('seed').value || !$('seed').validity.valid)) return report('Use a pattern number from 1 to 1,000.',true);
    const w = getGun();
    return {
      format:hasPlacement() ? 'rogue-finish/2' : 'rogue-finish/1',target:w.id,weapon:w.name,scope:w.crate ? 'field' : 'concept',
      credit:$('credit').value.trim() || 'Anonymous', notes:$('idea').value.trim(), permission:$('permit').checked,
      preview:{number:number(),wear:grade},design:design(),
      ...(hasPlacement() ? {artwork:placement()} : {})
    };
  }
  function download(blob, file) {
    const url = URL.createObjectURL(blob);
    const link = document.createElement('a');
    link.href = url; link.download = file;
    document.body.append(link); link.click(); link.remove();
    setTimeout(() => URL.revokeObjectURL(url), 30000);
    report('Download requested · ' + file);
  }
  function filename(data) { return data.target + '-' + data.design.id; }
  $('json').onclick = () => {
    const data = proposal();
    if (data) download(new Blob([JSON.stringify(data,null,2) + '\n'],{type:'application/json'}), filename(data) + '.json');
  };
  $('png').onclick = () => {
    const data = proposal(true);
    if (!data) return;
    render();
    const sheet = document.createElement('canvas');
    sheet.width = 1080; sheet.height = 670;
    const ctx = sheet.getContext('2d');
    const bg = ctx.createLinearGradient(0,0,1080,670);
    bg.addColorStop(0,'#2a393e'); bg.addColorStop(1,'#101618');
    ctx.fillStyle = bg; ctx.fillRect(0,0,1080,670);
    ctx.fillStyle = '#ffbf58'; ctx.font = 'bold 19px monospace';
    ctx.fillText('ROGUE MERCENARIES    /    ' + (data.artwork ? 'ILLUSTRATED CONCEPT' : data.scope === 'field' ? 'FIELD CRATE PROPOSAL' : 'CONCEPT ONLY'),44,44);
    ctx.fillStyle = '#faf0df'; ctx.font = 'bold 46px sans-serif'; ctx.fillText(data.design.name,42,103,655);
    ctx.font = 'bold 23px sans-serif'; ctx.textAlign = 'right'; ctx.fillText(data.weapon,1036,101,300);
    ctx.textAlign = 'left'; ctx.drawImage($('art'),36,104,1008,420);
    ctx.font = '19px monospace'; ctx.fillStyle = '#d1dfdf';
    const caption = model ? '3D preview · ' + data.weapon : 'Colour proposal · Paint swatch';
    ctx.fillText(caption + (data.artwork ? (fixed() ? ' · Fixed placement' : ' · Vary by pattern') : ''),44,542,970);
    const ramp = data.design.ramp;
    ramp.forEach(([,c],i) => {ctx.fillStyle=c;ctx.fillRect(44+i*992/ramp.length,563,Math.ceil(992/ramp.length),18);});
    ctx.fillStyle='#ffbf58'; ctx.fillText(data.design.id + '   /   ' + data.design.pattern + '   /   #' + number() + '   /   ' + grade,44,621,550);
    ctx.textAlign = 'right'; ctx.fillStyle='#fff4d9'; ctx.fillText(data.credit,1036,621,385);
    sheet.toBlob(blob => blob ? download(blob,filename(data) + '.png') : report('Unable to make the PNG.',true));
  };
  $('copy').onclick = async () => {
    const data = proposal(true);
    if (!data) return;
    if (!data.credit || !$('permit').checked) return report('Review the credit and permission before copying a submission. You can still save a private draft.',true);
    if (!data.notes) return report('Describe the idea in a sentence before posting.',true);
    const fence = String.fromCharCode(96).repeat(3);
    const header = [
      '[Gun finish] ' + data.weapon + ' / ' + data.design.name,
      'Artist · ' + cleanText(data.credit),
      data.scope === 'concept' ? 'Concept only · This weapon needs new support.' : 'Field Crate proposal · Legendary',
      ...(data.artwork ? [(fixed() ? 'Fixed placement' : 'Vary by pattern') + ' · Original transparent PNG supplied separately.'] : []),
      cleanText(data.notes),
      'I made this design and allow the Rogue Mercenaries team to adapt and include it in the mod with the credit above.'
    ].join('\n').replaceAll('@','@\u200b').replaceAll(fence, '‛‛‛');
    const json = JSON.stringify(data).replaceAll(String.fromCharCode(96),'\\u0060').replaceAll('@','\\u0040');
    const body = [header, fence + 'json',json,fence].join('\n');
    if (body.length > 2000) return report('Shorten the design notes so the recipe fits in one Discord post.',true);
    $('message').value = body;
    $('message').hidden = false;
    const reminder = data.artwork ? ' Attach the preview, recipe and original transparent PNG.' : '';
    try {
      await navigator.clipboard.writeText(body);
      report('Copied. Create one post in Discord #suggestions.' + reminder);
    } catch {
      $('message').select();
      report('Use Copy on the selected text, then post it in Discord #suggestions.' + reminder);
    }
  };

  function validRecipe(d) {
    if (!d || !['rogue-finish/1','rogue-finish/2'].includes(d.format) || !d.design || !d.preview) return false;
    const w = weapons.find(w => w.id === d.target);
    const p = d.design, within = (v,lo,hi) => Number.isFinite(v) && v >= lo && v <= hi;
    const str = (v,len) => typeof v === 'string' && v.length <= len;
    if (!w || !str(p.id,10) || !word.test(p.id) || !str(p.name,36) || !p.name.trim() ||
        !str(d.credit,42) || !str(d.notes,360) || typeof d.permission !== 'boolean') return false;
    if (w.crate ? d.scope !== 'field' || !Array.isArray(p.guns) || p.guns.length !== 1 || p.guns[0] !== w.crate : d.scope !== 'concept' || p.guns) return false;
    if (!Object.hasOwn(patterns,p.pattern) || !colour.test(p.menu) || !within(p.scale,0.5,22) || !within(p.shine,0,2)) return false;
    if (!Number.isInteger(d.preview.number) || !within(d.preview.number,1,1000) || !grades.includes(d.preview.wear)) return false;
    if (Object.hasOwn(d,'artwork') && (!d.artwork || !artKeys.every(key =>
        Number.isInteger(d.artwork[key]) && within(d.artwork[key],Number(slider(key).min),Number(slider(key).max))))) return false;
    if (d.format === 'rogue-finish/2' && !['fixed','custom'].includes(d.artwork?.mode)) return false;
    if (d.format === 'rogue-finish/1' && d.artwork?.mode !== undefined) return false;
    if (!Array.isArray(p.ramp) || p.ramp.length < 1 || p.ramp.length > 8 || (p.pattern === 'worn') !== (p.ramp.length === 1)) return false;
    return p.ramp.every((s,i) => Array.isArray(s) && s.length === 2 && within(s[0],0,1) && colour.test(s[1]) &&
      (i ? Math.round(s[0]*100) > Math.round(p.ramp[i-1][0]*100) : s[0] === 0));
  }
  $('load').onclick = () => $('file').click();
  $('file').onchange = async () => {
    const file = $('file').files[0];
    if (!file) return;
    $('file').value = '';
    try {
      if (file.size > 32768) throw new Error();
      const data = JSON.parse(await file.text());
      if (!validRecipe(data)) throw new Error();
      resetArtwork(data.artwork);
      $('gun').value = data.target; updateGun();
      $('name').value = data.design.name; $('code').value = data.design.id;
      manuallyNamed = !(data.design.id === 'kit' + getGun().crate && data.design.name === data.weapon + ' study');
      $('seed').value = data.preview.number; grade = data.preview.wear;
      $('credit').value = data.credit; $('idea').value = data.notes; $('permit').checked = false;
      setPaint(data.design); change();
      $('loadError').textContent = '';
      report(data.artwork ? 'Loaded. Use the original game file and your artwork PNG to restore the 3D preview.' : 'Loaded. Review the permission before sharing again.');
    } catch {
      $('loadError').textContent = 'Choose a JSON file exported by Finish Studio. Your existing design is still here.';
    }
  };
  $('guide').onclick = () => {
    $('help').hidden = !$('help').hidden;
    $('guide').setAttribute('aria-expanded',String(!$('help').hidden));
  };
  $('starter').onclick = () => {
    const gun = getGun();
    setPaint(paints.find(p => p.guns[0] === gun.crate) || paints[0]);
    change();
  };
  $('pattern').onchange = () => { showStops(); change(); };
  $('gun').onchange = () => { updateGun(); change(); };
  $('name').oninput = () => { if (!manuallyNamed) $('code').value = shortId(name()); change(); };
  $('code').oninput = () => { manuallyNamed = true; change(); };
  for (const id of ['menu','shine','scale','seed','credit','idea','permit']) $(id).oninput = change;
  for (const button of $('wear').children) button.onclick = () => {grade = button.dataset.grade; change();};
  $('shuffle').onclick = () => { $('seed').value = 1 + (number() + Math.floor(Math.random()*999)) % 1000; change(); };
  $('gun').value = 'hydra';
  $('name').value = ''; $('code').value = 'newenamel';
  updateGun(); setPaint(paints[0]); change();
})();
