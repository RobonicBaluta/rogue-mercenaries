// Receiver artwork in 720 × 300 design coordinates. The renderer anchors the
// pupil in model space and bends the outer tendons along the grip and barrels.
globalThis.paintIris = function paintIris(c, wear) {
  'use strict';
  c.save();
  c.lineCap = c.lineJoin = 'round';
  const battered = wear === 'battered';
  const age = battered ? 1 : wear === 'field' ? .5 : 0;
  let grain = 38421;
  const rand = () => (grain = grain * 16807 % 2147483647) / 2147483647;
  const tau = 2 * Math.PI;
  const dark = '#100a1c';
  const violet = ['#10091c', '#241333', '#46204f', '#7a4279', '#b776af', '#edbecf'];
  const muscle = ['#180922', '#421336', '#792345', '#b84263', '#ef837c', '#ffd3ad'];
  const bruise = ['#0e0e22', '#191b37', '#332e53', '#554e72', '#8e88a4', '#d2c4cd'];
  const tendon = ['#1d0f2c', '#592142', '#96465c', '#c1797a', '#f3b893', '#ffe6d2'];
  const horn = ['#271025', '#743340', '#ac6859', '#cc9873', '#f7d8ac', '#ffffdc'];

  function gradient(x, y, radius, ...stops) {
    const g = c.createRadialGradient(x, y, 0, x, y, radius);
    stops.forEach(([at, col]) => g.addColorStop(at, col));
    return g;
  }
  function fill(d, color) {
    c.fillStyle = color;
    c.fill(new Path2D(d));
  }
  function ink(d, color, width = 1) {
    c.strokeStyle = color;
    c.lineWidth = width;
    c.stroke(new Path2D(d));
  }
  function oval(x, y, a, b, color, angle = 0) {
    c.beginPath();
    c.ellipse(x, y, a, b, angle, 0, tau);
    c.fillStyle = color;
    c.fill();
  }
  function stroke(points, color, width) {
    c.beginPath();
    c.moveTo(...points[0]);
    for (let i = 1; i < points.length; ++i) c.lineTo(...points[i]);
    c.strokeStyle = color;
    c.lineWidth = width;
    c.stroke();
  }

  // Interpolate a strand's centre and radius together. Offset the highlights across
  // its local normal so they follow the twist even around a sharply hooked tip.
  function strand(colors, ...knots) {
    const nodes = [];
    for (let j = 0; j < knots.length - 1; j++) {
      const a = knots[j - 1] || knots[j], b = knots[j];
      const d = knots[j + 1], e = knots[j + 2] || d;
      const n = Math.max(6, Math.ceil(Math.hypot(d[0] - b[0], d[1] - b[1]) / 3.2));
      for (let k = 0; k < n; k++) {
        const t = k / n, s = 1 - t;
        nodes.push(b.map((v, i) => v + (d[i] - v) * t * t * (3 - 2 * t)
          + .5 * t * s * (s * (d[i] - a[i]) - t * (e[i] - v))));
      }
    }
    nodes.push(knots[knots.length - 1]);
    const samples = nodes.map(([x, y, r], i) => {
      const p = nodes[i - 1] || nodes[i], q = nodes[i + 1] || nodes[i];
      const dx = q[0] - p[0], dy = q[1] - p[1];
      const k = Math.max(.02, r) / (Math.hypot(dx, dy) || 1);
      return [x, y, -dy * k, dx * k];
    });
    function ribbon(a, b, col) {
      c.beginPath();
      for (const [x, y, u, v] of samples) c.lineTo(x + a * u, y + a * v);
      for (let i = samples.length - 1; i >= 0; i--) {
        const [x, y, u, v] = samples[i];
        c.lineTo(x + b * u, y + b * v);
      }
      c.closePath();
      c.fillStyle = col;
      c.fill();
    }
    ribbon(-1.07, 1.27, '#080510a8');
    ribbon(-1, 1, colors[0]);
    ribbon(-.94, .8, colors[1]);
    ribbon(-.9, .53, colors[2]);
    ribbon(-.79, .13, colors[3]);
    ribbon(-.64, -.32, colors[4]);
    ribbon(-.55, -.46, colors[5]);
    ribbon(.21, .29, colors[3]);
    ribbon(.72, .79, colors[2]);
    const begin = Math.floor(samples.length * (.08 + rand() * .28));
    const end = begin + Math.max(2, Math.floor(samples.length * .16));
    const glint = samples.slice(begin, end).map(([x,y,u,v]) => [x - .52 * u, y - .52 * v]);
    stroke(glint, colors[5], .95);
  }

  // Fluid caught in the creases and small islands of bruised tissue.
  function bead(x, y, r, warm = false) {
    oval(x + .4, y + r * .27, r * 1.22, r * 1.13, '#09051dc4');
    oval(x, y, r, r, gradient(x - r * .28, y - r * .37, r * 1.45,
      [0, warm ? '#ffb158' : '#db9aaa'], [.31, warm ? '#c24a34' : '#84375e'],
      [.71, '#36122e'], [1, '#bb718f']));
    oval(x - r * .35, y - r * .45, r * .32, r * .17, '#ffefc7', -.5);
  }

  // The barrel seam runs through a gap in the growth. Leave the ribs and the
  // last few centimetres of the underlying material visible between the fibres.
  fill('M281 78Q349 97 407 87T537 89L634 76L627 151Q512 157 451 174L289 185Z',
    gradient(372, 136, 274, [0, '#220b2bee'], [.48, '#2013379c'], [1, '#250e2110']));
  ink('M321 123Q365 109 428 121T545 121Q574 117 652 124', '#0d0a218c', 9);
  ink('M363 119Q414 114 473 126T567 121L653 121', '#dd655a87', 1.25);
  for (let i = 0; i < 31; i++) {
    const x = 299 + rand() * 122, y = 116 + rand() * 25;
    const dx = 80 + rand() * 169, dy = (i % 2 ? -1 : 1) * (18 + rand() * 55);
    const bend = rand() * 30;
    ink(`M${x} ${y}q19 ${bend - 16} ${dx * .4} ${dy * .2}t${dx * .6} ${dy * .8}`,
        ['#1109249e','#9981e068','#c84c627f','#ea915955'][i % 4], .45 + rand() * 1.3);
  }
  strand(bruise, [297,131,1], [363,143,12], [428,118,5], [502,103,7], [551,72,.1]);
  strand(violet, [298,96,10], [369,77,18], [442,87,9], [519,81,4], [574,88,.1]);
  strand(muscle, [359,105,.3], [395,95,5], [444,97,4], [469,91,3], [522,94,.1]);
  strand(bruise, [294,154,5], [362,164,18], [433,146,11], [498,150,6], [551,163,.1]);
  strand(violet, [321,159,12], [358,172,10], [435,151,7], [511,165,5], [591,141,.1]);
  strand(age ? bruise : muscle, [410,132,.1], [460,130,4], [541,146,5], [589,136,3], [647,142,.15]);
  strand(muscle, [380,93,.2], [418,71,4], [452,72,5], [484,85,.2]);
  strand(battered ? bruise : violet, [435,82,.2], [477,97,5], [545,92,9], [604,101,6], [657,78,.2]);
  strand(muscle, [487,98,.1], [534,106,3], [568,99,4], [619,82,3], [671,92,.2]);
  strand(bruise, [495,161,.2], [541,159,6], [596,128,6], [626,121,3], [673,146,.1]);

  // Curved ivory tips grow from red roots at different depths.
  function fang(x, y, length, curl, size) {
    const dir = Math.sign(length);
    c.save();
    c.translate(x, y);
    c.scale(1, dir);
    const h = Math.abs(length);
    strand(horn, [0,-5,1], [3,0,size], [curl * .22,h * .51,size * .54], [curl,h,.06]);
    strand(age && x > 470 ? bruise : muscle,
      [-size * 2,-2,.2], [-2,1,size * .56], [size + 3,-4,size * .38], [size + 9,-7,.15]);
    bead(-size * .72, -3, size * .29);
    c.restore();
  }
  fang(365,85,40,26,10);
  fang(401,91,19,10,5);
  fang(452,87,34,21,6);
  fang(527,94,23,15,4);
  fang(546,93,15,9,3);
  fang(388,154,-31,17,7);
  fang(431,148,-21,14,4);
  fang(492,152,-34,19,6);
  fang(568,146,-19,10,4);
  strand(tendon, [327,126,.2], [356,119,5], [384,92,8], [421,68,2], [456,70,.15]);
  strand(violet, [343,119,.4], [373,133,6], [391,158,11], [426,174,3], [448,177,.2]);
  strand(age ? bruise : muscle, [312,158,4], [349,138,9], [385,131,5], [422,114,2], [470,116,.15]);
  strand(battered ? bruise : tendon, [458,175,.1], [483,163,4], [519,134,3], [557,127,2], [588,117,.1]);
  strand(violet, [525,97,.2], [566,104,4], [593,130,8], [622,168,4], [654,160,.2]);
  strand(muscle, [577,129,.2], [608,111,3], [635,102,2], [653,108,.2]);
  strand(tendon, [586,106,.1], [601,115,3], [616,132,2], [639,134,.1]);
  for (const [x,y,r] of [[351,97,5],[386,84,4],[433,139,3],[439,136,1.8],[418,161,5],
    [538,151,3],[607,120,2],[591,95,3],[453,82,2],[362,150,6],[373,151,2.4]]) bead(x,y,r,true);

  // The joint splits into several strands along the grip, with a window over
  // the original checkering and the small fastener.
  fill('M44 210Q125 121 201 95L219 142Q166 152 116 242Z',
    gradient(185, 122, 171, [0, '#201129fa'], [.52, '#34143996'], [1, '#44102c07']));
  strand(bruise, [58,221,.4], [86,187,12], [129,147,10], [170,115,14], [239,116,6]);
  strand(violet, [61,182,.3], [102,161,10], [155,145,7], [196,99,17], [244,91,8]);
  strand(tendon, [57,209,.1], [94,176,5], [135,149,3], [167,110,.1]);
  strand(battered ? bruise : muscle, [105,232,.15], [122,206,7], [164,175,8], [209,127,13], [241,107,.2]);
  strand(bruise, [74,218,.1], [114,186,5], [177,163,10], [200,143,4], [224,145,.2]);
  strand(muscle, [73,170,.1], [82,189,4], [113,211,5], [152,210,.05]);
  strand(violet, [65,199,.05], [95,219,6], [143,190,5], [168,138,9], [223,123,4]);
  strand(tendon, [99,222,.05], [133,208,3], [151,178,4], [184,147,.2]);
  strand(muscle, [107,179,.2], [121,152,4], [169,125,5], [222,107,.1]);
  strand(violet, [67,161,.1], [113,162,7], [142,176,3], [166,166,2], [189,127,.1]);
  strand(tendon, [107,138,.2], [134,148,3], [158,144,6], [182,153,.1]);
  for (const [x,y,r] of [[81,203,2],[98,185,3],[163,153,4],[151,139,2.5],[121,195,3],[178,118,5]]) bead(x,y,r);

  if (age) {
    // Older growth develops cloudy violet ridges and dry, mottled patches.
    strand(bruise, [73,216,.1], [119,190,age * 8], [162,194,age * 5], [187,162,.1]);
    strand(bruise, [349,82,.3], [421,108,age * 7], [468,73,age * 7], [514,79,.1]);
    strand(bruise, [460,145,.2], [526,154,age * 11], [566,125,age * 4], [604,130,.2]);
    for (let i = 0; i < age * 330; i++) {
      const rear = i % 4 === 0;
      const x = rear ? 71 + rand() * 98 : 371 + rand() * 285;
      const y = rear ? 243 - .59 * x + 47 * (rand() - .5) : 73 + rand() * 94;
      oval(x, y, rand() * 3, rand() * 1.7, rand() < .72 ? '#15112bae' : '#b4aaaf9f', rand() * 3);
    }
  }

  // Copper inlay and hairline fractures in the pale band at the front.
  const band = c.createLinearGradient(0, 76, 0, 169);
  for (const [t,color] of [[0,'#651d35'],[.19,'#ffdea6'],[.4,'#a47361'],[.55,'#693544'],
    [.69,'#e7c499'],[.84,'#ad7f69'],[1,'#412131']]) band.addColorStop(t,color);
  const collar = 'M641 76Q636 104 642 123Q637 151 643 169H660Q654 145 660 123Q656 102 660 76Z';
  fill(collar, band);
  ink(collar, '#251120', 2);
  ink('M646 79Q640 107 647 123Q642 143 648 166', '#ffe1a0aa', 1.4);
  const crack = 'M577 116L593 114L604 108L615 107L634 96L643 95L648 87L654 85L657 77M605 109L598 98L591 94M615 107L624 115L632 116M635 96L627 86V82M650 87L648 80M640 95L649 106L652 120L658 124L652 132L652 144L646 147L644 155L650 166M652 133L639 139L620 136L600 141L587 139L571 142M619 136L612 131L602 130M600 141L608 148L609 156M646 146L655 155L657 164';
  ink(crack, '#5d1024', 2);
  ink(crack, age ? '#d36b38' : '#ff9e38', .8);
  ink('M594 113L604 108L616 107L634 96M616 136L601 141', '#ffea96', 1.1);
  ink('M53 210L110 227Q120 222 132 215M165 128Q196 145 183 165M185 133Q194 146 199 154L219 192Q255 206 281 194',
    '#311a24', 3.8);
  ink('M53 210L110 227Q120 222 132 215M165 128Q196 145 183 165M185 133Q194 146 199 154L219 192Q255 206 281 194',
    '#d5a779', 1.1);
  ink('M98 223Q104 211 115 209Q102 213 98 223Q92 210 83 209M173 132L185 133L175 124M179 140L174 141L177 135',
    '#e2af84', .9);

  // The lens and its folds do not deteriorate with the rest of the paint.
  grain = 671206;
  fill('M165 134Q206 73 249 78L323 69Q362 77 395 113Q347 117 343 171L247 185Q187 161 165 134Z',
    gradient(268,129,119,[0,'#43121f'],[.52,'#12091a'],[.76,'#280f20e8'],[1,'#1f092200']));
  strand(violet, [152,141,.2], [185,116,8], [213,110,12], [251,80,11], [291,81,4], [345,91,.1]);
  strand(bruise, [192,148,.1], [214,155,8], [245,171,13], [308,167,10], [364,118,.2]);
  strand(muscle, [263,87,.1], [313,87,9], [338,95,9], [365,76,6], [401,82,.2]);
  strand(tendon, [286,80,.1], [316,85,3], [335,118,4], [375,148,2], [411,153,.2]);
  strand(muscle, [290,168,.1], [323,158,13], [344,124,10], [364,105,6], [424,108,.2]);
  strand(violet, [346,87,.1], [354,113,5], [377,129,5], [430,147,.2]);
  strand(muscle, [160,150,.2], [198,137,8], [222,153,9], [248,158,8], [278,169,.1]);

  const socket = 'M189 136C219 130 224 87 268 85C302 81 321 111 356 100C326 119 332 156 285 165C237 176 222 137 189 136Z';
  ink(socket, '#250810', 10);
  ink(socket, '#ce3941', 4.3);
  ink(socket, '#110716', 2.7);
  c.save();
  c.clip(new Path2D(socket));
  const white = gradient(254,117,77,[0,'#ffe9c3'],[.32,'#f3d4b0'],[.47,'#d7a07d'],
    [.63,'#9b5146'],[.76,'#591e26'],[.92,'#401423'],[1,'#280a16']);
  fill(socket, white);
  // Capillaries fork across the sclera, with the largest vessels near the edge.
  for (let k = 0; k < 23; k++) {
    const a = k * tau / 23;
    let x = 278 + 34 * Math.cos(a), y = 124 + 34 * Math.sin(a);
    const path = [[x,y]];
    for (let j = 0; j < 11; j++) {
      const t = a + (rand() - .5) * 1.43;
      x += Math.cos(t) * 4.2;
      y += Math.sin(t) * 4.2;
      path.push([x,y]);
      if (j === 2 || j === 5) {
        const u = t + (j === 2 ? .98 : -1.17);
        stroke([[x,y], [x + 5 * Math.cos(u),y + 5 * Math.sin(u)],
          [x + 9 * Math.cos(u - .63),y + 9 * Math.sin(u - .63)]], '#871a16bb', .57);
      }
    }
    stroke(path,'#af3117b0',.85);
    stroke(path.slice(4),'#671222ab',1.25);
  }

  c.save();
  c.translate(277, 124);
  oval(0,0,45,45,gradient(0,0,45,[0,'#491012'],[.78,'#5d1809'],[.89,'#8e3b16b8'],[1,'#83201900']));
  oval(0,0,39.6,39.6,gradient(0,0,39.6,[0,'#1c0503'],[.29,'#3f1107'],[.39,'#9b3405'],
    [.52,'#ff9912'],[.62,'#ffb122'],[.73,'#f46b04'],[.88,'#bc3303'],[.97,'#661718'],[1,'#351017']));
  const polar = (a, r) => [Math.cos(a) * r, Math.sin(a) * r];
  // Different lengths, fork points and bends break up a regular sunburst.
  const fibers = ['#7e140ac2','#6e1307ab','#ffb81ceb','#ffec7aea','#f35b06e0','#8c1f09da'];
  for (let i = 0; i < 253; i++) {
    const a = tau * (i + rand()) / 253;
    const start = 10 + rand() * 9;
    const bend = .078 * Math.sin(17 * a) + .084 * Math.sin(7 * a);
    const stop = 32 + 9 * rand() + 1.25 * Math.sin(26 * a);
    const mid = a + .04 * Math.sin(35 * a) + bend * .6;
    const fork = polar(mid, 22 + Math.sin(14 * a) * 2);
    const strandPath = [polar(a,start), polar(a + bend * .4,19), fork,
      polar(mid + bend * .25, 26 + rand() * 2), polar(a + bend * .55,30), polar(a + bend,stop)];
    if (i % 3 === 0) stroke(strandPath,'#460a0872',1.65 + rand() * .66);
    stroke(strandPath, fibers[i % fibers.length], .32 + rand() * .77);
    if (i % 4 === 0) {
      stroke([fork,polar(mid - .05,26),polar(mid - .06,30),polar(mid - .035,34 + 4 * rand())], '#ffdf52cc', .7);
    }
    if (i % 2 === 0) {
      const [x,y] = polar(a, 15 + rand() * 15);
      oval(x,y,.5 + rand() * 1.7,.45 + rand() * .36, i % 6 ? '#ffd9438c' : '#4d170bce',a);
    }
  }
  for (let i = 0; i < 42; i++) {
    const a = i * tau / 42;
    stroke([polar(a,17 + Math.cos(a * 12)), polar(a + .067,20 + rand() * 4),
      polar(a + .116,21 + Math.sin(9 * a) * 2.6)], '#ffe689c0', .75);
  }
  // Heat below the pupil and the rounded dark centre.
  oval(-2,17,26,22,gradient(-2,17,24,[0,'#ffdd2785'],[1,'#ff6a0000']));
  oval(1,-2,19,19,gradient(1,-2,19,[0,'#15060e'],[.74,'#150407'],[1,'#32060000']));
  oval(1,-2,14.2,14.2,gradient(0,-9,24,[0,'#1b1524'],[.46,'#050410'],[1,'#170405']));
  c.restore();

  // Eyelid shadow, a broad cool reflection, then the sharp light trapped in the film.
  ink(socket, '#24041757', 18);
  ink(socket, '#2404116e', 10);
  ink(socket, '#22051691', 4.5);
  fill('M196 128Q239 90 262 82L327 81L363 111Q292 92 273 103Q213 124 196 143Z',
    gradient(266,76,53,[0,'#170825cb'],[.6,'#240a215b'],[1,'#1c0c2700']));
  oval(259,104,34,21,gradient(259,104,33,[0,'#fff2e97f'],[.54,'#facad72c'],[1,'#e29dd900']),-.34);
  fill('M238 121Q245 104 255 99L251 111L243 125Z','#bcbbf399');
  fill('M253 105Q268 95 283 97L286 102Q267 101 257 110Z','#fff7db');
  fill('M297 103Q306 107 310 116L305 119Q303 111 295 106Z','#d4e4ffb8');
  ink('M244 112Q246 108 254 102M287 157Q301 155 309 143','#fff8d9a8',1.2);
  oval(256,112,2.1,1.35,'#fffff8',-.26);
  oval(286,106,.92,.78,'#ffedcd');
  oval(310,121,1,.85,'#dce6ff');
  c.restore();

  // Lids join the long strands and hide both ends of the socket.
  strand(muscle, [167,136,.1], [205,124,5], [235,94,5], [261,82,4], [297,88,4], [325,100,6], [360,98,.1]);
  strand(tendon, [169,138,.1], [212,119,2], [249,88,1.7], [282,86,.1]);
  strand(muscle, [184,136,.2], [211,138,4], [242,160,6], [273,169,4], [308,159,5], [334,121,5], [363,99,.25]);
  strand(tendon, [242,160,.12], [262,166,1.6], [289,165,1.8], [321,147,.1]);
  ink('M228 107Q237 96 245 94M280 86Q293 87 309 95M294 163Q305 158 311 153M323 141L328 133',
    '#ffd6bd',1.15);
  for (const [x,y,r] of [[218,110,2.8],[206,118,1.4],[227,150,2.5],[310,87,2.2],[327,108,2],[340,110,1.35],
    [346,141,3.8],[310,162,2.1],[244,166,1.6],[333,117,1.6]]) bead(x,y,r);
  c.restore();
};
