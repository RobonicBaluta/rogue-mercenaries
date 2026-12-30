// Bake only the workshop artist's transparent layers. No game files needed.
// node scripts/gun_pictures/export_prints.cjs [path to tools/skin-studio]
'use strict';
const fs = require('node:fs');
const path = require('node:path');
const {createCanvas, Path2D, GlobalFonts} = require('@napi-rs/canvas');
const root = path.resolve(__dirname, '../..');
const studio = path.resolve(process.argv[2] || path.join(root, 'tools/skin-studio'));
const out = path.join(root, 'configs/finishes');
fs.mkdirSync(out, {recursive:true});
globalThis.Path2D = Path2D;
require(path.join(studio, 'iris.js'));
require(path.join(studio, 'motifs.js'));
for (const [file, name] of [['Anton-Regular','Anton'], ['BarlowCondensed-SemiBold','Barlow']])
  GlobalFonts.registerFromPath(path.join(root, 'configs/fonts', file+'.ttf'), name);

for (const paint of require(path.join(studio, 'paints.json'))) {
  const eye = paint.id === 'specimen03';
  for (const wear of eye ? ['mint','field','battered'] : ['']) {
    const canvas = createCanvas(eye?720:1024, eye?300:512);
    const ctx = canvas.getContext('2d');
    if (eye) paintIris(ctx,wear);
    else paintMotif(ctx,paint.id);
    const file = paint.id + (wear ? '-'+wear : '') + '.png';
    fs.writeFileSync(path.join(out,file), canvas.toBuffer('image/png'));
  }
}
