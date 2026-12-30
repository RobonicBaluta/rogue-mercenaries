// Port of DropPaint (core/runs/crates.cpp) and PaintPicture (core/common/gun_finish.cpp).
// The gun's diffuse texture supplies the surface detail. The 3D lighting pass
// handles shine separately so orbiting never needs to repaint the colour map.
(() => {
  'use strict';

  const clamp = x => Math.max(0, Math.min(1, x));
  const mix = (a, b, t) => a + (b - a) * t;
  const smooth = t => t * t * (3 - 2 * t);

  function dropSeed(id, number) {
    // Finish IDs are ASCII. FNV-1a runs in 32 bits, the drop mixer in 64.
    let hash = 2166136261;
    for (let i = 0; i < id.length; ++i) hash = Math.imul(hash ^ id.charCodeAt(i), 16777619);
    let x = (BigInt(hash >>> 0) << 32n) ^ BigInt(number >>> 0);
    x = BigInt.asUintN(64, x + 0x9e3779b97f4a7c15n);
    x = BigInt.asUintN(64, (x ^ (x >> 30n)) * 0xbf58476d1ce4e5b9n);
    x = BigInt.asUintN(64, (x ^ (x >> 27n)) * 0x94d049bb133111ebn);
    x ^= x >> 31n;
    return Number(BigInt.asUintN(32, x ^ (x >> 32n)));
  }

  function hash(x, y, seed) {
    let h = seed ^ Math.imul(x, 0x8da6b343) ^ Math.imul(y, 0xd8163841);
    h = Math.imul(h ^ (h >>> 13), 0x85ebca6b);
    h = Math.imul(h ^ (h >>> 16), 0xc2b2ae35);
    return ((h ^ (h >>> 15)) & 0xffffff) / 16777216;
  }

  function noise(x, y, seed) {
    const ix = Math.floor(x), iy = Math.floor(y);
    const tx = smooth(x - ix), ty = smooth(y - iy);
    const top = mix(hash(ix, iy, seed), hash(ix + 1, iy, seed), tx);
    const bottom = mix(hash(ix, iy + 1, seed), hash(ix + 1, iy + 1, seed), tx);
    return mix(top, bottom, ty);
  }

  function fbm(x, y, octaves, seed) {
    let sum = 0, norm = 0, amplitude = 1;
    for (let i = 0; i < octaves; ++i) {
      sum += amplitude * noise(x, y, seed + i * 1013);
      norm += amplitude;
      amplitude *= 0.55;
      x *= 2;
      y *= 2;
    }
    return sum / norm;
  }

  const stretch = n => clamp(0.5 + (n - 0.5) * 1.25);
  function patternSampler(pattern, scale, seed) {
    if (pattern === 'stripes') {
      const angle = 0.7854 + ((seed & 0xffff) / 65535 - 0.5) * 0.8727;
      const cos = Math.cos(angle), sin = Math.sin(angle), phase = (seed >>> 16) / 65536;
      return (u, v) => {
        const n = 1.41421356 * (u * cos + v * sin) * scale * 10 / 6.2831853 + phase;
        return n - Math.floor(n);
      };
    }
    if (pattern === 'veins') {
      return (u, v) => {
        const x = u * scale, y = v * scale;
        const dx = (fbm(x + 17.3, y + 3.1, 3, seed + 71) - 0.5) * 3;
        const dy = (fbm(x + 5.9, y + 11.7, 3, seed + 131) - 0.5) * 3;
        return clamp(fbm(x + dx, y + dy, 6, seed));
      };
    }
    // Camo and worn share their noise. Solid uses the gun's detail directly.
    return (u, v) => stretch(fbm(u * scale, v * scale, 3, seed));
  }

  const toLinear = c => c <= 0.04045 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4;
  const linear = Float32Array.from({ length: 256 }, (_, i) => toLinear(i / 255));
  // Precompute sRGB rounding boundaries. A 1/4096 interval is narrower than
  // even the darkest sRGB step, so at most one boundary can fall in an interval.
  const boundary = Float64Array.from({ length: 256 }, (_, i) => toLinear((i + 0.5) / 255));
  const encoded = new Uint8Array(4096);
  for (let i = 0, byte = 0; i < encoded.length; ++i) {
    if (i / 4096 >= boundary[byte]) ++byte;
    encoded[i] = byte;
  }
  function srgb(value) {
    if (value <= 0) return 0;
    if (value >= 1) return 255;
    const byte = encoded[Math.floor(value * 4096)];
    return value >= boundary[byte] ? byte + 1 : byte;
  }

  function levelDetails(pixels) {
    const bins = new Uint32Array(1024);
    const detail = new Float32Array(pixels.length / 4);
    let count = 0;
    for (let p = 0; p < detail.length; ++p) {
      const i = p * 4;
      const lum = 0.2126 * linear[pixels[i]] + 0.7152 * linear[pixels[i + 1]] + 0.0722 * linear[pixels[i + 2]];
      detail[p] = clamp(lum) ** (1 / 2.2);
      if (pixels[i + 3] > 12) {
        ++bins[Math.round(detail[p] * 1023)];
        ++count;
      }
    }
    if (!count) {
      for (const value of detail) ++bins[Math.round(value * 1023)];
      count = detail.length;
    }
    function percentile(fraction) {
      const target = Math.floor(fraction * count);
      let seen = 0;
      for (let i = 0; i < bins.length; ++i) {
        seen += bins[i];
        if (seen > target) return i / 1023;
      }
      return 1;
    }
    const lo = percentile(0.05), hi = Math.max(percentile(0.95), lo + 0.05);
    for (let p = 0; p < detail.length; ++p) detail[p] = clamp((detail[p] - lo) / (hi - lo));
    return detail;
  }

  // One painted colour map per source, shared by every part with the same UV atlas.
  const cache = new WeakMap();
  globalThis.finishSeed = dropSeed;

  function sampleField(art, sample) {
    const { width, height, original } = art;
    const values = new Float32Array(width * height);
    for (let y = 0; y < height; ++y) {
      const v = (y + 0.5) / height;
      for (let x = 0; x < width; ++x) {
        const p = y * width + x;
        if (original[p * 4 + 3]) values[p] = sample((x + 0.5) / width, v);
      }
    }
    return values;
  }

  function rampStop([at, hex]) {
    const rgb = parseInt(hex.slice(1), 16);
    return { at, color: [linear[rgb >> 16], linear[(rgb >> 8) & 255], linear[rgb & 255]] };
  }

  globalThis.paintTexture = function paintTexture(texture, finish, patternNumber, wear) {
    let art = cache.get(texture);
    if (!art) {
      const {width,height,data} = texture;
      art = {width,height,original:data,detail:levelDetails(data),data:data.slice(),exposure:new Uint8Array(width*height)};
      cache.set(texture,art);
    }
    const { pattern, scale = 5 } = finish;
    const seed = dropSeed(finish.id, patternNumber);
    const key = pattern + '/' + scale + '/' + seed;
    const renderKey = key + '/' + wear + '/' + JSON.stringify(finish.ramp);
    if (art.renderKey === renderKey) return art;
    if (pattern !== 'solid' && art.patternKey !== key) {
      art.field = sampleField(art, patternSampler(pattern, scale, seed));
      art.patternKey = key;
    }
    const amount = wear === 'battered' ? 1 : wear === 'field' ? 0.5 : 0;
    if (amount && art.wearSeed !== seed) {
      art.wear = sampleField(art, (u, v) => stretch(fbm(u * 11, v * 11, 4, seed ^ 0x5bd1e995)));
      art.wearSeed = seed;
    }

    const threshold = 0.62 - 0.16 * amount;
    const ramp = finish.ramp.map(rampStop);
    const stepped = pattern === 'camo' || pattern === 'stripes';
    const { original, detail, data:out } = art;
    for (let p = 0; p < detail.length; ++p) {
      const i = p * 4;
      if (!original[i + 3]) continue;
      const d = detail[p];
      const t = pattern === 'solid' ? d : art.field[p];
      const through = amount ? clamp((art.wear[p] - threshold) / 0.04) : 0;
      art.exposure[p] = Math.round(through*255);
      let a = ramp[0], b = a, fraction = 0;
      if (pattern === 'worn') {
        // The worn pattern lays only its first paint color over the original.
        fraction = clamp((t - 0.5) / 0.12);
      } else if (stepped) {
        for (let j = 1; j < ramp.length && ramp[j].at <= t; ++j) a = ramp[j];
        b = a;
      } else if (t > a.at && t >= ramp[ramp.length - 1].at) {
        a = b = ramp[ramp.length - 1];
      } else if (t > a.at) {
        let j = 1;
        while (ramp[j].at < t) ++j;
        a = ramp[j - 1];
        b = ramp[j];
        if (b.at - a.at > 1e-6) fraction = (t - a.at) / (b.at - a.at);
      }
      for (let c = 0; c < 3; ++c) {
        const own = linear[original[i + c]];
        let painted;
        if (pattern === 'worn') {
          painted = srgb(mix(own, a.color[c], fraction) * (0.45 + 0.8 * d));
        } else {
          // RampAt rounds to an sRGB byte before the pattern's detail pass.
          painted = srgb(mix(a.color[c], b.color[c], fraction));
          if (pattern !== 'solid') painted = srgb(linear[painted] * (0.35 + 0.85 * d));
        }
        out[i + c] = through ? srgb(mix(linear[painted], own, through)) : painted;
      }
    }
    art.renderKey = renderKey;
    return art;
  };
})();
