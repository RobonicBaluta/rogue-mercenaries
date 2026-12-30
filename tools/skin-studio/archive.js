// Read the player's PC RE5 weapon in memory. Only the main, textured LOD and
// its diffuse maps are needed. No archive bytes are written or sent anywhere.
(() => {
  'use strict';
  const weapons = {m92f:'02', ak74:'1d', lhawk:'1a', m37:'04', hydra:'19', svd:'20', m29:'0b', sig556:'09'};
  const MODEL = 0x58a15856, TEXTURE = 0x241f5deb;
  const u16 = (view, offset) => view.getUint16(offset, true);
  const u32 = (view, offset) => view.getUint32(offset, true);
  const f32 = (view, offset) => view.getFloat32(offset, true);
  const requireData = (ok, message) => {
    if (!ok) throw new Error(message || 'The weapon file is damaged or uses an unsupported format.');
  };
  function pathAt(view, offset) {
    let path = '';
    for (let i = 0; i < 64; ++i) {
      const byte = view.getUint8(offset + i);
      if (!byte) break;
      path += String.fromCharCode(byte);
    }
    return path.toLowerCase().replaceAll('\\', '/');
  }

  // ARC v7 has an 8-byte header and an 80-byte directory entry per file.
  // Keep the compressed resources in the File until a material refers to them.
  async function directory(file) {
    const header = new DataView(await file.slice(0, 8).arrayBuffer());
    requireData(header.byteLength === 8 && u32(header, 0) === 0x00435241 && u16(header, 4) === 7,
      'Choose a PC Resident Evil 5 .arc file.');
    const end = 8 + u16(header, 6) * 80;
    requireData(end <= file.size);
    const table = new DataView(await file.slice(8, end).arrayBuffer());
    const entries = new Map();
    for (let p = 0; p < table.byteLength; p += 80) {
      const type = u32(table, p + 64);
      if (type !== MODEL && type !== TEXTURE) continue;
      const packed = u32(table, p + 68), size = u32(table, p + 72) & 0xffffff, start = u32(table, p + 76);
      requireData(start >= end && start + packed <= file.size);
      entries.set(pathAt(table, p), {type, start, packed, size});
    }
    return entries;
  }

  async function inflate(file, entry) {
    requireData(typeof DecompressionStream === 'function', 'This browser cannot unpack the game file. Try a current browser.');
    const {start, packed, size} = entry;
    const bytes = new Uint8Array(size);
    const reader = file.slice(start, start + packed).stream().pipeThrough(new DecompressionStream('deflate')).getReader();
    let cursor = 0;
    try {
      while (true) {
        const {done, value} = await reader.read();
        if (done) break;
        if (cursor + value.length > size) {
          await reader.cancel();
          throw new Error('Bad entry size');
        }
        bytes.set(value, cursor);
        cursor += value.length;
      }
    } catch {
      throw new Error('Unable to unpack this archive. Select the original PC game file.');
    }
    requireData(cursor === size);
    return new DataView(bytes.buffer);
  }

  // Decode the largest mip of an RE5 TEX 0x70, matching core/common/dxt.cpp.
  // Rows stay top to bottom here. Model UVs use the bottom-left convention.
  function rgb565(colors, i, bits) {
    const r = bits >>> 11, g = (bits >>> 5) & 63, b = bits & 31;
    colors[i] = (r << 3) | (r >>> 2);
    colors[i+1] = (g << 2) | (g >>> 4);
    colors[i+2] = (b << 3) | (b >>> 2);
  }

  function diffuse(tex) {
    requireData(tex.byteLength >= 44 && u32(tex, 0) === 0x00584554 && u16(tex, 4) === 0x70 &&
      tex.getUint8(8) > 0 && tex.getUint8(9) <= 1, 'Unsupported game texture.');
    const width = u16(tex, 12), height = u16(tex, 14), format = u32(tex, 20);
    const dxt5 = format === 0x35545844;
    requireData(dxt5 || format === 0x31545844, 'The weapon needs a DXT1 or DXT5 colour texture.');
    const stride = dxt5 ? 16 : 8;
    let block = u32(tex, 40);
    requireData(width && height && block >= 40 + tex.getUint8(8) * 4 &&
      block + Math.ceil(width/4) * Math.ceil(height/4) * stride <= tex.byteLength);
    const data = new Uint8ClampedArray(width * height * 4);
    const palette = new Uint8Array(12), alpha = new Uint8Array(8);
    for (let y = 0; y < height; y += 4) {
      for (let x = 0; x < width; x += 4, block += stride) {
        const at = block + (dxt5 ? 8 : 0);
        const c0 = u16(tex, at), c1 = u16(tex, at+2), indices = u32(tex, at+4);
        const four = dxt5 || c0 > c1;
        rgb565(palette, 0, c0);
        rgb565(palette, 3, c1);
        for (let c = 0; c < 3; ++c) {
          const a = palette[c], b = palette[c+3];
          palette[c+6] = four ? (2*a+b)/3 : (a+b)/2;
          palette[c+9] = four ? (a+2*b)/3 : 0;
        }
        if (dxt5) {
          const a = alpha[0] = tex.getUint8(block), b = alpha[1] = tex.getUint8(block+1);
          const n = a > b ? 7 : 5;
          for (let j = 1; j < n; ++j) alpha[j+1] = ((n-j)*a + j*b) / n;
          if (n === 5) { alpha[6] = 0; alpha[7] = 255; }
        }
        for (let j = 0; j < 16; ++j) {
          const px = x + (j & 3), py = y + (j >>> 2);
          if (px >= width || py >= height) continue;
          const i = (py * width + px) * 4, code = (indices >>> (j*2)) & 3;
          data[i] = palette[code*3];
          data[i+1] = palette[code*3+1];
          data[i+2] = palette[code*3+2];
          const bit = j * 3;
          data[i+3] = dxt5 ? alpha[(u16(tex, block+2+(bit >>> 3)) >>> (bit & 7)) & 7] :
            (!four && code === 3 ? 0 : 255);
        }
      }
    }
    return {width, height, data};
  }

  function half(bits) {
    const exponent = (bits >>> 10) & 31, fraction = bits & 1023;
    requireData(exponent !== 31);
    const value = exponent ? (1024 + fraction) * 2 ** (exponent - 25) : fraction * 2 ** -24;
    return bits & 0x8000 ? -value : value;
  }

  // Degenerate triangles join runs within one strip. They still advance parity.
  function triangles(view, offset, count, first, vertices) {
    const index = [];
    let a, b, smallest = Infinity;
    for (let i = 0; i < count; ++i) {
      const c = u16(view, offset + i*2);
      if (i >= 2 && a !== b && b !== c && a !== c) {
        if (i & 1) index.push(c,b,a);
        else index.push(a,b,c);
        smallest = Math.min(smallest,a,b,c);
      }
      a = b;
      b = c;
    }
    requireData(index.length);
    const base = smallest >= first ? first : 0;
    for (let i = 0; i < index.length; ++i) {
      index[i] -= base;
      requireData(index[i] >= 0 && index[i] < vertices);
    }
    return index;
  }

  function readMeshes(mod, stem) {
    requireData(mod.byteLength >= 128 && u32(mod, 0) === 0x00444f4d && mod.getUint8(4) === 156,
      'This weapon needs a PC MOD version 156 model.');
    const meshCount = u16(mod, 8), materialCount = u16(mod, 10), textureCount = u32(mod, 32);
    const textures = u32(mod, 52), materials = textures + textureCount*64, meshTable = u32(mod, 56);
    const vb = u32(mod, 60), ib = u32(mod, 68), vertexEnd = vb + u32(mod, 24);
    requireData(materials + materialCount*160 <= meshTable && meshTable + meshCount*52 <= vb &&
      vertexEnd <= ib && ib <= mod.byteLength && u32(mod, 12)*32 <= vertexEnd-vb &&
      (u32(mod, 16)-1)*2 <= mod.byteLength-ib);
    const low = [96,100,104].map(offset => f32(mod, offset));
    const span = [112,116,120].map((offset,i) => f32(mod, offset) - low[i]);
    requireData(low.every(Number.isFinite) && span.every(x => Number.isFinite(x) && x >= 0));
    const meshes = [];
    let vertexTotal = 0, stripTotal = 0;
    for (let n = 0; n < meshCount; ++n) {
      const p = meshTable + n * 52;
      if (mod.getUint8(p+5) !== 1) continue;
      const material = u16(mod, p+2);
      requireData(material < materialCount);
      const mat = materials + material * 160;
      const baseMap = u32(mod, mat+24);
      if (!baseMap) continue; // Shadow casters have no colour map.
      requireData(baseMap <= textureCount);
      const map = pathAt(mod, textures + (baseMap-1)*64);
      if (!map.endsWith('_bm')) continue;
      const stride = mod.getUint8(p+8), vertexType = (u32(mod, mat) >>> 27) & 7;
      requireData(stride === 32 && vertexType === 0, 'Unsupported weapon mesh. Choose the original archive.');
      const first = u16(mod, p+42);
      const count = first > u32(mod, p+16) ? u16(mod, p+14)-first+1 : u16(mod, p+12);
      const vertices = vb + u32(mod, p+20) + first*stride;
      const strip = ib + 2*(u32(mod, p+28) + u32(mod, p+36)), stripCount = u32(mod, p+32);
      vertexTotal += count;
      stripTotal += stripCount;
      requireData(count > 0 && vertices + count*stride <= vertexEnd && strip + stripCount*2 <= mod.byteLength &&
        vertexTotal <= u32(mod, 12) && stripTotal <= u32(mod, 16));
      const position = [], normal = [], uv = [];
      for (let j = 0; j < count; ++j) {
        const at = vertices + j*stride;
        // VfSkin positions are signed shorts relative to the model's bounding box.
        // RE5 -> Blender (x,-z,y) -> side view (-x,z,y), keeping the winding.
        const x = low[0] + mod.getInt16(at, true)/32767*span[0];
        const y = low[1] + mod.getInt16(at+2, true)/32767*span[1];
        const z = low[2] + mod.getInt16(at+4, true)/32767*span[2];
        position.push(-x,z,y);
        const nx = mod.getUint8(at+16)/127.5-1, ny = mod.getUint8(at+17)/127.5-1, nz = mod.getUint8(at+18)/127.5-1;
        const length = Math.hypot(nx,ny,nz);
        normal.push(-nx/length,nz/length,ny/length);
        uv.push(half(u16(mod, at+24)),1-half(u16(mod, at+26)));
      }
      const index = triangles(mod, strip, stripCount, first, count);
      meshes.push({name:stem + '.mod_' + String(n).padStart(4,'0'), position,normal,uv,index,map});
    }
    requireData(meshes.length, 'No textured weapon surfaces found.');
    const min = [Infinity,Infinity,Infinity], max = [-Infinity,-Infinity,-Infinity];
    for (const {position} of meshes) {
      for (let i = 0; i < position.length; ++i) {
        min[i%3] = Math.min(min[i%3],position[i]);
        max[i%3] = Math.max(max[i%3],position[i]);
      }
    }
    const center = min.map((v,i) => (v+max[i])/2);
    const extent = Math.max(...max.map((v,i) => v-min[i]));
    requireData(extent > 0);
    for (const {position} of meshes) {
      for (let i = 0; i < position.length; ++i) position[i] = (position[i] - center[i%3]) * 2/extent;
    }
    return meshes;
  }

  globalThis.readGunArchive = async function readGunArchive(file, gunId) {
    requireData(Object.hasOwn(weapons, gunId), 'Select a Field Crate weapon first.');
    const number = weapons[gunId], source = 'uWp' + number + '.arc', stem = 'wp' + number + '00';
    const path = 'pawn/wp/wp' + number + '/model/' + stem;
    const entries = await directory(file);
    const model = entries.get(path);
    requireData(model?.type === MODEL, 'This weapon needs ' + source + ' from your RE5 installation.');
    const meshes = readMeshes(await inflate(file,model),stem);
    const textures = new Map();
    let diffuseBytes = 0;
    for (const mesh of meshes) {
      const path = mesh.map, entry = entries.get(path);
      requireData(entry?.type === TEXTURE, 'Missing a colour map. Choose the original ' + source + '.');
      if (!textures.has(path)) {
        // Bound cumulative texture memory as well as each inflate operation.
        // A DXT1 block expands at most eightfold when decoded to RGBA.
        diffuseBytes += entry.size;
        requireData(diffuseBytes <= 8 * 1024 * 1024, 'These textures are too large for the original weapon. Choose ' + source + '.');
        textures.set(path,diffuse(await inflate(file,entry)));
      }
      mesh.texture = textures.get(path);
      delete mesh.map;
    }
    return {id:gunId,source,model:path + '.mod',meshes};
  };
})();
