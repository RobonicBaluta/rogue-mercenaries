#!/usr/bin/env node
// Local proof only. Neither the models nor the contact sheet belong in the site package.
'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { parseArgs } = require('node:util');
const { values } = parseArgs({ options: {
  game: { type: 'string' }, help: { type: 'boolean', short: 'h' },
} });
if (values.help) {
  console.log('Usage: node scripts/gun_pictures/proof_studio.cjs [--game <RE5 installation>]');
  console.log('Default input: build/skin-models. Output: build/skin-models/proofs.');
  process.exit(0);
}

const { createCanvas, loadImage, Path2D, GlobalFonts } = require('@napi-rs/canvas');
const root = path.resolve(__dirname, '../..');
const studio = path.join(root, 'tools/skin-studio');
const cache = path.join(root, 'build/skin-models');
const output = path.join(cache, 'proofs');
const json = file => JSON.parse(fs.readFileSync(file, 'utf8'));
const catalogue = json(path.join(root, 'configs/crates.json'));
const paints = json(path.join(studio, 'paints.json'));
const views = [
  { yaw: 18, pitch: 19, number: 1, wear: 'mint' },
  { yaw: 163, pitch: 20, number: 417, wear: 'field' },
  { yaw: -37, pitch: -31, number: 1000, wear: 'battered' },
];

// Use the very same scripts and typography as the viewer.
globalThis.Path2D = Path2D;
for (const file of ['archive', 'paint', 'model', 'iris', 'motifs']) {
  require(path.join(studio, file + '.js'));
}
for (const [file, name] of [['Anton-Regular', 'Anton'], ['BarlowCondensed-SemiBold', 'Barlow']]) {
  GlobalFonts.registerFromPath(path.join(root, 'configs/fonts', file + '.ttf'), name);
}

async function load(gun) {
  const archive = 'uWp' + gun.model.slice(2) + '.arc';
  let model;
  if (values.game) {
    const file = path.join(values.game, 'nativePC_MT/Image/Archive', archive);
    model = await readGunArchive(new Blob([fs.readFileSync(file)]), gun.id);
  } else {
    model = json(path.join(cache, gun.id + '.json'));
    const textures = new Map();
    for (const mesh of model.meshes) {
      assert.match(mesh.diffuse, new RegExp('^' + gun.id + '-[0-9]+[.]png$'));
      if (!textures.has(mesh.diffuse)) {
        const image = await loadImage(path.join(cache, mesh.diffuse));
        const ctx = createCanvas(image.width, image.height).getContext('2d');
        ctx.drawImage(image, 0, 0);
        textures.set(mesh.diffuse, ctx.getImageData(0, 0, image.width, image.height));
      }
      mesh.texture = textures.get(mesh.diffuse);
    }
  }
  assert.equal(model.id, gun.id);
  assert.equal(model.source, archive);
  assert.equal(model.model, 'pawn/wp/' + gun.model + '/model/' + gun.model + '00.mod');
  return model;
}

function geometry(model) {
  const min = [Infinity, Infinity, Infinity], max = min.map(() => -Infinity);
  const maps = new Set();
  let vertices = 0, triangles = 0;
  for (const { name, position, normal, uv, index, texture } of model.meshes) {
    const count = position.length / 3;
    assert(count > 0 && Number.isInteger(count) && count * 2 === uv.length && count * 3 === normal.length, name);
    assert(position.every(Number.isFinite) && uv.every(Number.isFinite), name);
    assert(index.length > 0 && index.length % 3 === 0 &&
      index.every(i => Number.isInteger(i) && i >= 0 && i < count), name);
    for (let i = 0; i < position.length; i += 3) {
      assert(Math.abs(Math.hypot(normal[i], normal[i+1], normal[i+2]) - 1) < 0.001, name + ' normal');
      for (let j = 0; j < 3; j++) {
        min[j] = Math.min(min[j], position[i+j]);
        max[j] = Math.max(max[j], position[i+j]);
      }
    }
    assert(texture?.data.length > 0 && texture.data.length === 4 * texture.width * texture.height, name);
    maps.add(texture);
    vertices += count;
    triangles += index.length / 3;
  }
  assert(min.every((v, i) => Math.abs(v + max[i]) < 0.00001) && Math.abs(max[0] - 1) < 0.00001,
    model.id + ' must be centred and two units long');
  return { meshes: model.meshes.length, vertices, triangles, min, max,
    diffuse: [...maps].map(({width, height}) => [width, height]) };
}

function placements(model, paint, mode) {
  const min = {}, max = {}, rolls = new Set();
  for (let number = 1; number <= catalogue.patterns; ++number) {
    const placement = gunModel.placement(model, paint, number, mode);
    assert.deepEqual(placement, gunModel.placement(model, paint, number, mode));
    if (mode === 'eye') {
      // Interior of the Hydra's steel receiver, between the grip and barrels.
      assert(placement.x > -0.30 && placement.x < -0.08 && placement.y > 0.07 && placement.y < 0.23,
        'Hydra eye is off the receiver');
    } else if ([1,417,catalogue.patterns].includes(number)) {
      // Construct a printable point away from the centre, then invert that selection.
      const {x,y,s,angle} = placement;
      const [u,v,z] = [-23,-46,.065];
      const c = Math.cos(angle), b = Math.sin(angle), t = v/s - z*.46;
      const point = {x:x+c*u/s-b*t, y:y-b*u/s-c*t, z};
      assert.equal(gunModel.nearestPattern(model,paint,point,[u,v]),number);
    }
    assert(placement.s > 0);
    for (const [key, value] of Object.entries(placement)) {
      assert(Number.isFinite(value), paint.id + ' placement ' + key);
      min[key] = Math.min(min[key] ?? Infinity, value);
      max[key] = Math.max(max[key] ?? -Infinity, value);
    }
    rolls.add(JSON.stringify(placement));
  }
  assert.equal(rolls.size, mode === 'eye' ? 1 : catalogue.patterns, paint.id + ' distinct placements');
  return { first: 1, last: catalogue.patterns, distinct: rolls.size, deterministic: true, min, max };
}

function artwork(paint, wear, mode) {
  const eye = mode === 'eye';
  const canvas = eye ? createCanvas(1440, 600) : createCanvas(1024, 512);
  const ctx = canvas.getContext('2d');
  if (eye) {
    ctx.scale(2, 2);
    paintIris(ctx, wear);
  } else {
    paintMotif(ctx, paint.id);
  }
  return ctx.getImageData(0, 0, canvas.width, canvas.height);
}

// Compare the same camera and silhouette. A new angle would hide missing
// artwork or worn paint by changing the lighting and visible surfaces alone.
function pixelChecks(model, paint, mode, layers) {
  const canvas = createCanvas(480, 240);
  function draw(options) {
    gunModel.draw(canvas, model, options);
    return canvas.getContext('2d').getImageData(0, 0, canvas.width, canvas.height).data;
  }
  function difference(a, b) {
    let pixels = 0;
    for (let i = 0; i < a.length; i += 4) {
      assert.equal(a[i+3], b[i+3], 'finish changed the silhouette');
      if (a[i+3] && (a[i] !== b[i] || a[i+1] !== b[i+1] || a[i+2] !== b[i+2])) ++pixels;
    }
    return pixels;
  }
  const shot = (number, wear) => draw({ paint, mode, number, wear, layer: layers[wear] });
  const stock = draw({});
  const base = draw({ paint, mode, number: mode === 'eye' ? 1 : 417, wear: 'mint' });
  const mint = shot(417, 'mint'), field = shot(417, 'field'), battered = shot(417, 'battered');
  const pixels = {
    stockToPaint: difference(stock, base), motif: difference(base, mint),
    mintToField: difference(mint, field), fieldToBattered: difference(field, battered),
  };
  for (const [check, count] of Object.entries(pixels)) assert(count > 0, paint.id + ' missing ' + check);
  pixels.roll1To1000 = difference(shot(1, 'mint'), shot(1000, 'mint'));
  assert.equal(pixels.roll1To1000 === 0, mode === 'eye', paint.id + ' roll behaviour');
  assert.equal(difference(mint, shot(417, 'mint')), 0, paint.id + ' failed repeat render');
  return pixels;
}

const width = 560, height = 282;
function panel(sheet, canvas, model, paint, mode, layer, shot, row, column, gunName) {
  const {yaw, pitch, number, wear} = shot;
  const {width: w, height: h} = canvas;
  const ctx = canvas.getContext('2d');
  let surface;
  const placement = gunModel.draw(canvas, model, {paint, mode, layer, number, wear, view: {yaw, pitch},
    onPick: pick => { surface=pick; }});
  assert.deepEqual(placement, gunModel.placement(model, paint, number, mode));
  // A diagonal view can extend past the side profile. Check alpha on all four edges.
  const pixels = ctx.getImageData(0, 0, w, h).data;
  let margin = Infinity, covered = 0;
  for (let i = 0; i < w*h; ++i) {
    if (!pixels[i*4+3]) continue;
    const x = i % w, y = Math.floor(i/w);
    margin = Math.min(margin, x, y, w-1-x, h-1-y);
    ++covered;
  }
  assert(covered > 0 && margin > 0, paint.id + ' empty or clipped render at ' + yaw + '°, ' + pitch + '°');
  assert.equal(surface(0,0),null);
  const hit = Math.floor(pixels.findIndex((v,i)=>i%4===3 && v>0)/4);
  const point = surface((hit%w+.5)/w,(Math.floor(hit/w)+.5)/h);
  assert(point && Object.values(point).every(v=>Number.isFinite(v) && Math.abs(v)<=1.0001));

  const x = column * width, y = row * height;
  const glow = sheet.createRadialGradient(x+width/2, y+height/2, 10, x+width/2, y+height/2, width*0.57);
  glow.addColorStop(0, '#39353d');
  glow.addColorStop(1, '#16161b');
  sheet.fillStyle = glow;
  sheet.fillRect(x, y, width, height);
  sheet.drawImage(canvas, x, y+36, width, height-36);
  sheet.font = '20px Barlow';
  sheet.fillStyle = '#ffcb73';
  sheet.textAlign = 'left';
  sheet.fillText(gunName + '   /   ' + paint.name, x+18, y+28);
  sheet.fillStyle = '#ddd9df';
  sheet.textAlign = 'right';
  const roll = mode === 'eye' ? 'FIXED' : '#' + number;
  sheet.fillText(roll + '    ' + wear.toUpperCase() + '    ' + yaw + '° / ' + pitch + '°', x+width-18, y+28);
  return { ...shot, placement, covered, margin };
}

async function main() {
  const report = { input: values.game ? 'readGunArchive' : 'export_studio.py', models: [] };
  const sheet = createCanvas(width * views.length, height * paints.length);
  const preview = createCanvas(2 * width, 2 * (height-36));
  assert.deepEqual(new Set(paints.map(p => p.guns[0])), new Set(catalogue.guns.map(g => g.id)));
  assert.equal(paints.length, catalogue.guns.length);
  for (const [row, paint] of paints.entries()) {
    const gun = catalogue.guns.find(g => g.id === paint.guns[0]);
    const model = await load(gun);
    const mode = paint.id === 'specimen03' ? 'eye' : 'pattern';
    assert.equal(mode === 'eye', gun.id === 'hydra');
    const info = geometry(model);
    const placement = placements(model, paint, mode);
    const mint = artwork(paint, 'mint', mode);
    const layers = { mint, field: mint, battered: mint };
    if (mode === 'eye') {
      layers.field = artwork(paint, 'field', mode);
      layers.battered = artwork(paint, 'battered', mode);
    }
    const changedPixels = pixelChecks(model, paint, mode, layers);
    const shots = views.map((shot, col) => panel(sheet.getContext('2d'), preview,
      model, paint, mode, layers[shot.wear], shot, row, col, gun.name));
    report.models.push({ id: gun.id, source: model.source, model: model.model, finish: paint.id,
      mode, geometry: info, placement, changedPixels, shots });
    console.log(gun.name, paint.name, info.triangles, 'triangles,',
      placement.distinct === 1 ? 'fixed eye' : placement.distinct + ' placements');
  }
  fs.mkdirSync(output, {recursive: true});
  fs.writeFileSync(path.join(output, 'contact.jpg'), sheet.toBuffer('image/jpeg', 95));
  fs.writeFileSync(path.join(output, 'report.json'), JSON.stringify(report, null, 2) + '\n');
  console.log('Wrote contact.jpg and report.json in', output);
}

main().catch(error => {
  console.error(error);
  process.exitCode = 1;
});
