// Transparent, hand-drawn material layers. One repeat is 1024 × 512 texels.
// All dimensions here are sheet coordinates relative to the centre of the main motif.
globalThis.paintMotif = function paintMotif(c, id) {
  'use strict';
  const tau = Math.PI * 2;
  const gold = '#ffcd80', cream = '#fff3d4', coal = '#120e1b';
  let seed;
  const rand = () => (seed = seed * 16807 % 2147483647) / 2147483647;
  const pick = list => list[Math.floor(rand() * list.length)];

  function at(x, y, angle, scale, draw) {
    c.save();
    c.translate(x, y);
    c.rotate(angle);
    c.scale(scale, scale);
    draw();
    c.restore();
  }

  function shade(g, stops) {
    stops.forEach(([position, color]) => g.addColorStop(position, color));
    return g;
  }
  const radial = (x, y, r, ...stops) => shade(c.createRadialGradient(x, y, 0, x, y, r), stops);
  const fade = (x, y, u, v, ...stops) => shade(c.createLinearGradient(x, y, u, v), stops);
  function paint(p, color, edge, width) {
    if (color) {
      c.fillStyle = color;
      c.fill(p);
    }
    if (edge) {
      c.strokeStyle = edge;
      c.lineWidth = width;
      c.stroke(p);
    }
  }
  const path = (d, color, edge, width = 1) => paint(new Path2D(d), color, edge, width);
  const line = (d, color, width = 1) => path(d, null, color, width);
  function oval(x, y, rx, ry, angle, color, edge, width = 1) {
    const p = new Path2D();
    p.ellipse(x,y,rx,ry,angle,0,tau);
    paint(p,color,edge,width);
  }
  const dot = (x, y, r, fill, edge, width) => oval(x,y,r,r,0,fill,edge,width);
  function clip(d, draw) {
    c.save();
    c.clip(new Path2D(d));
    draw();
    c.restore();
  }
  function star(x, y, r, width, color, n = 4) {
    const p = new Path2D();
    for (let i = 0; i < n * 2; i++) {
      const a = i * Math.PI / n, d = i % 2 ? width : r;
      p.lineTo(x + d * Math.sin(a), y - d * Math.cos(a));
    }
    p.closePath();
    paint(p, color);
  }

  function eclipse() {
    // The thin paths behind the brass dial cross the joint of the repeat in pairs.
    line('M-512 62C-378 62 -320 -100 -115 -26S233 105 373 75Q448 62 512 62', '#dca469', 1.6);
    line('M-512 67C-378 67 -320 -95 -115 -21S233 110 373 80Q448 67 512 67', '#a7624090', 1);
    line('M-512 -113Q-377 -113 -290 -46T-63 -16T198 -93Q305 -113 512 -113', '#eba36f9a', 1.5);
    for (let i = 0; i < 324; i++) {
      const x = rand()*1024-512, y = rand()*512-256, r = .4 + Math.pow(rand(),5)*1.75;
      if (r > 1.9) star(x,y,4.2*r,.8*r,gold);
      else dot(x,y,r,pick(['#ffd18e','#fff4daaa','#e69955a1']));
    }
    for (const sign of [-1,1]) {
      c.save();
      c.scale(sign,sign);
      line('M122 -77L223 -141L290 -131L310 -179L358 -159L401 -198L489 -185M223 -141L247 -174L310 -179', '#dbb288b8');
      for (const [x,y] of [[122,-77],[223,-141],[290,-131],[310,-179],[358,-159],[401,-198],[489,-185]]) {
        dot(x,y,6,'#1c112a',gold,1.3);
        star(x,y,10,2,cream);
      }
      at(325,10,-.18,1,() => {
        oval(0,0,160,50,0,null,'#d7864c',1.8);
        oval(0,0,161,42,0,null,'#ffb7688a',1);
        line('M-166 0H166', '#ffbc70',1.4);
        for (let j=-2;j<=2;j++) {
          const r = 28 - 5 * Math.abs(j);
          at(j*56,0,0,r,() => {
            dot(0,0,1.24,coal,'#af5a37',.055);
            dot(0,0,.98,radial(-.36,-.45,1.56,[0,cream],[.6,'#f1ae61'],[1,'#763627']));
            if(j) dot(Math.sign(j) * (1.76 - .67 * Math.abs(j)),0,.94,coal);
          });
        }
        star(0,0,21,5,'#bb5b38',8);
        star(0,0,14,2.4,'#542431',8);
      });
      c.restore();
    }

    dot(0,0,180,radial(0,0,180,[0,'#ffbc4c'],[.46,'#ff7b3280'],[1,'#fc550000']));
    for (const r of [87,94,105,110,129]) dot(0,0,r,null,r===105?gold:'#c06b3d',r===105?2:1.2);
    for (let i=0;i<120;i++) at(0,0,i*tau/120,1,() => {
      line(i%5?'M0 -105V-99':'M0 -106V-90', i%5?'#ea9e62':cream,i%5?1:2.2);
      if (i%10===0) {
        path('M-5 -110L0 -144L5 -110L0 -103Z','#dd813d',gold);
        path('M0 -142L0 -105L4 -110Z','#753022');
        dot(0,-129,3,cream);
      }
    });
    // The engraved hour marks are strokes, so their geometry travels with the metal.
    const hours=['XII','I','II','III','IV','V','VI','VII','VIII','IX','X','XI'];
    const glyph={I:'M0 -4V4M-1 -4H1M-1 4H1',V:'M-2 -4L0 4L2 -4',X:'M-2 -4L2 4M2 -4L-2 4'};
    hours.forEach((s,i)=>at(0,0,(i+.5)*tau/12,1,()=>{
      [...s].forEach((letter,j)=>at((j-(s.length-1)/2)*7,-119,0,1.48,()=>line(glyph[letter],gold,1.1)));
    }));
    for (let j=0;j<110;j++) at(0,0,j*tau/110, .74 + rand()*.43, () => {
      path('M-12 -52Q-1 -73 -7 -88Q8 -72 5 -96Q15 -76 3 -54Z',
        pick(['#ff561edc','#ff831ace','#f8c64edb','#cc38216d']));
    });
    dot(0,0,89,radial(0,0,89,[0,'#ffe271'],[.72,'#fffaae'],[.81,'#ffaf1b'],[1,'#ff781100']));
    dot(0,0,68,'#ffee83',cream,3.8);
    dot(-5,3,66,radial(-20,25,90,[0,'#090918'],[.69,'#171223'],[.95,'#593024'],[1,'#ffbe42']));
    line('M-56 -26Q-14 -89 44 -39M19 61Q65 44 61 2', '#f68439',1.5);
    dot(46,-43,44,radial(46,-43,44,[0,cream],[.13,'#fff883'],[.5,'#ffae298d'],[1,'#ff7a0d00']));
    star(46,-43,37,5,'#fffad5');
    star(46,-43,19,4,'#fff',8);
    star(-55,45,11,2,cream);
  }

  function freight09() {
    const black='#0d151e', red='#ef4216', yellow='#ffc13c', bone='#ffedc4';
    // Ragged torn-paper edges, flyaway droplets and a split set of stencil numerals.
    path('M-512 -106L-340 38L-390 22L-77 -19L34 -135L18 -104L173 -138L120 -98L360 -123L234 -82L512 -106V64L291 71L345 94L119 72L103 119L-165 82L-269 109L-246 82L-512 64Z', '#0a202bbb');
    for(let i=0;i<240;i++) {
      const x=rand()*1024-512, y=rand()*512-256, r=.6+rand()**5*8;
      const paint=pick([black,red,red,bone,yellow]);
      dot(x,y,r,paint);
      if(r>5) {
        oval(x-10,y+2,18,.9,-.21,paint);
        for(let k=0;k<8;k++) dot(x+rand()*43-23,y+rand()*42-20,rand()*2,paint);
      }
    }
    for(const s of [-1,1]) {
      at(266*s,s*15,-.17,1,()=>{
        for(let i=-1;i<=1;i++) at(i*40,0,0,1,()=>{
          path('M-47 -48H-19L22 0L-19 48H-47L-5 0Z',i===0?red:bone,black,4);
          line('M-36 43L-1 3M-31 -43L-10 -18',yellow,2);
        });
      });
      at(402*s,-19*s,-.2,1.7,()=>{
        path('M-31 -29L-24 -37H-9L-4 -31V27L-12 36H-29L-35 29V-24H-23V24H-16V-26H-31Z M5 -29L12 -37H29L35 -31V25L24 36H9V25H19L23 20V-26H16V-6H21V5H10L5 -2Z',
          '#0c1820ee',bone,1.7);
        line('M-34 -11L36 -19M-34 -7L36 -15',red,2);
      });
      for(let j=0;j<13;j++) at(s*(194+j*19),s*(161+j*1.6),-.48,1,
        ()=>path('M0 -17H8V17H0Z',j%3===0?bone:red,black,1.7));
    }
    path('M-231 -90L-78 -85L-110 -171L-21 -114L-4 -142L43 -107L185 -149L109 -85L310 -27L128 -13L183 91L90 67L138 146L18 104L-160 165L-105 100L-279 111L-168 52L-248 43L-92 -28Z',red,black,5);
    path('M-168 -64L-55 -77L-61 -127L21 -82L126 -112L83 -69L181 -49L128 -16L160 65L63 21L108 120L-26 72L-149 137L-116 56L-219 71Z',yellow);
    // Silhouette of the laughing hound. The jaw is open so the teeth stay legible in a crop.
    const dog='M-163 -28L-115 -47L-138 -60L-85 -65Q-120 -116 -87 -127Q-49 -121 -31 -89L13 -109L7 -92L56 -84L71 -63L120 -66L152 -46L134 -9L99 -1L73 -17L15 -13Q-7 0 23 25L75 41L105 18L121 23L112 65L80 93L23 83L-24 110L-8 83L-87 134L-78 102L-156 116L-115 79L-175 85L-121 28L-182 44L-102 -21Z';
    path(dog,bone,black,16);
    path(dog,fade(-56,-104,40,111,[0,'#ffe3a2'],[.38,'#fdb735'],[.51,'#e96519'],[1,'#a32824']),black,4);
    path('M-98 -112Q-71 -121 -48 -76L-75 -81L-63 -61Z M-149 -25L-58 -53L-98 -23L-57 -32L-131 19L-98 -11Z M-139 73L-74 19L-87 49L-49 42L-119 90L-91 59Z M-90 116L-40 68L-50 98Z',black);
    path('M-76 -109L-63 -90L-78 -94L-82 -81L-95 -111Z',red);
    path('M-56 -68L11 -96L-7 -74L33 -80L78 -56L115 -60L98 -35L63 -39L35 -22L7 -29L-31 16L-25 -37Z',bone);
    path('M-108 -20L-20 -66L50 -67L42 -51L73 -50L42 -23L14 -23L-11 0L-6 -26L-71 17L-34 -33Z',black);
    path('M-18 -62L44 -58L27 -36L9 -36Z',red);
    path('M-4 -55L35 -53L25 -42L12 -42Z','#fff993');
    path('M15 -53L26 -53L20 -40Z',black);
    line('M-19 -73L36 -69L52 -61M-143 24L-62 -15M-94 86L-22 35',cream,4);
    path('M-12 13Q-4 -31 65 -34L87 -53L123 -36L133 -9L102 0Q41 -34 21 -10Q-4 7 28 24L70 36L104 15L118 22L106 55L79 80L-17 63L11 54L-45 38L-11 25L-49 20Z',bone,black,4);
    path('M112 -65L151 -47L135 -16L113 -25L96 -47Z',black);
    path('M119 -59L144 -45L134 -39L120 -45Z','#648891');
    path('M2 -9Q6 -27 92 -22L114 -11L96 32L112 26L89 68L18 49L-13 12Z',black);
    path('M1 30Q10 1 43 23Q63 43 85 48L78 62L34 52Z','#f33c35');
    line('M12 27L39 35L54 49','#ff9c6c',4);
    path('M12 -15L32 -24L33 2Z M41 -23L62 -22L55 -3Z M68 -21L96 -16L80 19L71 5Z M97 -11L112 -9L102 8Z M88 53L96 22L104 41Z M49 47L66 48L65 32Z M24 40L42 46L34 31Z',
      '#fffbe6',black,2.5);
    path('M-31 78L8 68L45 80L21 80L-19 100L-10 85L-53 93Z M-49 -40L-99 -31L-68 -52Z',black);
    for (const [x,y,r] of [[-71,39,7],[-59,20,4],[-99,66,5],[-79,24,3],[-122,41,4],[49,-32,2],[57,-31,2],[67,-37,3]]) dot(x,y,r,black);
  }

  function meridian() {
    const dark='#071828', deep='#0f3349', light='#91e5ea', brass='#faba6e';
    for(let i=0;i<15;i++) {
      const y = i * 35 - 245;
      line(`M-512 ${y}q115 0 241 -15t240 9t260 9T512 ${y}`, '#7de8ff60',.85);
    }
    for(let x=-480;x<500;x+=48) line(`M${x} -256q${x * .12} 252 0 512`, '#74c3e456',.85);
    for(let j=0;j<20;j++) at(178,-51,j*tau/20,1,()=>line('M0 0H330','#ffd99a60',1));
    for (let i=0;i<22;i++) {
      const s = i%2 ? 1 : -1;
      const x = (202+rand()*248)*s, y=(123+rand()*95)*s;
      at(x,y,rand()*3,.37+rand()*.63,()=>{
        path('M-29 1L-14 -6Q-8 -22 5 -14L10 -5L33 4L12 19L-5 12L-13 15L-30 6Z','#0a20327d','#dcbc7a8a',1.3);
        line('M-25 6L-13 10L0 6L14 12L24 5M-13 2L5 -7L12 2','#b5dfcd80');
      });
    }
    c.save();
    c.setLineDash([6,7]);
    line('M-512 -91Q-418 -91 -337 -33T-133 -126T100 -131T329 -62T512 -91', '#ff554c',4.2);
    c.restore();
    for(const [x,y] of [[-311,-21],[-143,-117],[327,-62],[86,-135]]) at(x,y,0,1,()=>{
      dot(0,0,10,dark,'#ff7667',2);
      line('M-5 -5L5 5M-5 5L5 -5','#ff7667',2.4);
    });

    function compass() {
      dot(0,0,83,'#071c32a4',brass,2.4);
      for(const r of [78,65,57,38]) dot(0,0,r,null,brass,1.35);
      for(let j=0;j<64;j++) at(0,0,j*tau/64,1,()=>{
        line(j%4?'M0 -78V-71':'M0 -82V-64',j%4?brass:cream,j%4?1:2.5);
      });
      for(let i=0;i<8;i++) at(0,0,i*tau/8,i%2 ? .59:1,()=>{
        path('M-15 -13L0 -107L15 -13L0 0Z',cream,dark,2.6);
        path('M0 0V-103L14 -13Z','#ac5e2e');
        line('M0 -87V-21',brass,1.3);
      });
      dot(0,0,14,dark,brass,3);
      star(0,0,11,3,cream);
    }
    at(186,-42,.29,1,compass);
    at(-346,76,-.22,.55,compass);

    // Arms curl around the two compass roses. Space the suction cups by distance
    // along a second path that follows the underside of each arm.
    function arm(d, width, cups) {
      line(d,dark,width + 5);
      line(d,'#347389',width);
      line(d,'#67acb4',width*.66);
      line(d,'#154865',width*.5);
      line(d,'#c7e4c674',width*.26);
      for(let i=0;i<cups.length-1;i++) {
        const [ax,ay] = cups[i], [bx,by] = cups[i+1];
        const steps=Math.max(1,Math.round(Math.hypot(ax-bx,ay-by)/width*1.65));
        for(let j=0;j<steps;j++) {
          const t=j/steps;
          at(ax+(bx-ax)*t,ay+(by-ay)*t,Math.atan2(by-ay,bx-ax),width/24,()=>{
            oval(0,0,6,4.7,0,brass,dark,1.7);
            oval(0,1,3.8,2.6,0,deep,cream,.7);
          });
        }
      }
    }
    arm('M-20 25C-88 80 -100 -145 -226 -72S-328 -130 -430 -48Q-466 -20 -514 -21',
      19,[[-37,21],[-73,-8],[-109,-54],[-145,-77],[-185,-81],[-214,-72],[-249,-55],[-281,-51],[-319,-64],[-353,-77],[-397,-70],[-435,-44],[-472,-26],[-512,-20]]);
    arm('M32 17C86 5 74 105 170 96S233 24 318 58S359 -107 476 -30Q492 -21 514 -21',
      19,[[30,19],[63,34],[97,78],[128,93],[167,96],[202,86],[231,64],[268,47],[310,55],[341,57],[364,36],[384,-7],[416,-41],[447,-44],[485,-24],[512,-20]]);
    arm('M-47 -5C-109 -98 -102 106 -199 64C-270 34 -216 -40 -175 1Q-153 33 -196 31',
      26,[[-51,-3],[-83,-24],[-100,-11],[-119,31],[-138,55],[-164,66],[-199,63],[-225,43],[-231,14],[-215,-6],[-191,-7],[-172,6],[-176,26],[-197,30]]);
    arm('M23 18C126 -72 55 -136 109 -171Q156 -200 157 -155',
      17,[[25,16],[57,-20],[76,-52],[83,-88],[83,-131],[102,-163],[125,-175],[148,-173],[157,-155]]);
    arm('M-15 18Q-78 3 -91 96C-103 191 -214 114 -184 157Q-136 207 -92 163',
      18,[[-33,18],[-57,25],[-76,49],[-90,93],[-107,131],[-141,145],[-169,144],[-182,158],[-153,180],[-125,183],[-91,161]]);
    arm('M20 20Q44 35 73 121C93 175 161 143 149 124Q138 106 120 124',
      20,[[21,20],[46,55],[64,104],[83,138],[105,150],[137,143],[149,124],[138,116],[120,124]]);
    arm('M-47 4Q-211 -75 -345 32Q-414 82 -435 38Q-448 6 -409 4',14,
      [[-48,4],[-103,-14],[-157,-18],[-228,-11],[-288,6],[-345,31],[-380,51],[-409,57],[-435,39],[-435,14],[-408,5]]);
    arm('M45 -11Q91 32 157 27Q282 17 330 -39C379 -115 395 -49 373 -48',14,
      [[45,-10],[82,12],[114,23],[152,27],[219,20],[270,6],[308,-17],[332,-42],[353,-63],[374,-70],[382,-58],[373,-48]]);
    const head='M-50 13Q-68 -5 -64 -25Q-106 -105 -22 -115Q63 -130 71 -49Q67 -34 64 -26Q70 2 43 23Q29 36 24 71L2 89L-37 60Z';
    path(head,radial(-28,-83,134,[0,'#aae5de'],[.27,'#55a3ac'],[.7,'#19465d'],[1,'#02162e']),dark,6);
    clip(head,()=>{
      for(let i=-9;i<=9;i++) {
        line(`M${i*5-15} -110q${i*6} 43 ${i*2+9} 81t${-i*2} 94`, i%2?dark:'#c6ecdc91',1.2);
        for(let j=0;j<5;j++) dot(i*8 + rand()*8,-104 + 58*rand(),.5+rand()*2.2,'#174559b3',light,.6);
      }
    });
    for(const s of [-1,1]) {
      c.save(); c.scale(s,1);
      path('M9 -8Q33 -46 71 -31Q67 7 28 11L16 32L4 13Z','#0c354b',dark,3);
      path('M16 -12Q28 -34 61 -26Q40 12 16 -12',brass,dark,3);
      oval(37,-16,11,10,0,'#ff762e');
      oval(37,-16,9,4,-.23,dark);
      dot(40,-19,2,cream);
      line('M15 -24Q39 -43 65 -34M12 5Q42 22 60 -7M7 25Q25 37 32 13',light,2.2);
      arm('M8 27Q22 5 43 17Q91 45 63 84Q39 116 11 89Q-1 75 13 61',
        15,[[12,21],[29,14],[46,20],[64,39],[70,62],[62,84],[39,97],[15,91],[8,71],[13,61]]);
      c.restore();
    }
    path('M-19 31Q5 9 23 31L3 68Q8 44 -19 31Z',brass,dark,3);
    line('M-10 29Q3 24 13 32',cream,2);
  }

  function ferry() {
    const navy='#081936', blue='#105784', foam='#ffeed0', scarlet='#f6553e';
    const water=fade(0,-95,0,102,[0,'#377b9a'],[.65,'#103355'],[1,navy]);
    for(let i=0;i<29;i++) {
      const x=rand()*940-470,y=rand()*420-210,w=rand()*93+17;
      line(`M${x} ${y}h${w}`,i%3?foam:'#e78451',1+rand()*2.4);
    }
    // Setting disc between the breakers.
    dot(0,-22,103,fade(0,-127,0,79,[0,'#ff7950'],[.46,'#ff4a30'],[1,'#af2634']),foam,3.7);
    clip('M103 -22A103 103 0 1 1 -103 -22A103 103 0 1 1 103 -22',()=>{
      for(let i=0;i<80;i++) {
        const x=rand()*208-104,y=rand()*200-122;
        line(`M${x} ${y}h${12+rand()*60}`,'#ffca873c',.4+rand()*1.1);
      }
    });
    path('M-295 -72H-34Q-15 -72 -17 -65H-102Q-118 -60 -91 -58H-46Q-30 -54 -43 -49H-269Z M31 -85Q16 -80 35 -79H78Q105 -75 67 -72L134 -71L238 -83Z',foam);
    for(const [x,y,s] of [[-66,-90,.75],[38,-101,1],[85,-128,.65],[99,-96,.59],[-181,-144,1.35],[324,-139,1.04],[365,-156,.74]]) {
      at(x,y,-.22,s,()=>path('M-20 -6Q-9 -9 0 -1Q10 -14 22 -11Q6 -4 1 6Q-4 -1 -20 -6Z',navy,foam,.8));
    }
    function wave(x,y,size,sign) {
      at(x,y,0,size,()=>{
        c.scale(sign,1);
        const body='M-175 71Q-94 36 -72 -29C-47 -101 59 -120 93 -33Q32 -74 11 -16Q-22 54 153 94Q59 84 -34 113L-78 89L-137 107Z';
        path(body,water,foam,4);
        clip(body,()=>{
          for(let j=0;j<19;j++) {
            const h=j*4;
            line(`M${-196+h*3} 93C${-23+h*.3} ${18+h} ${-102+h} ${-145+h} ${92+h} ${-59+h}`,
              [foam,'#72b0c1',navy,navy][j%4],1.3+rand()*2);
          }
          for(let j=0;j<11;j++) line(`M${16-5*j} -25Q${-30-j*8} ${56+j*5} 141 ${92+j*4}`,j%2?blue:foam,2);
        });
        path('M-107 11Q-62 -20 -75 -41Q-53 -38 -57 -67Q-34 -58 -33 -83L-17 -78Q1 -108 24 -85Q53 -96 71 -67Q88 -68 98 -43Q119 -32 107 -11Q101 -32 86 -29Q94 -17 84 -11Q80 -39 61 -33Q65 -24 58 -19Q45 -38 33 -28L44 -18Q24 -22 15 -2Q8 -40 35 -46Q48 -57 64 -45Q28 -86 -20 -53Q-58 -19 -60 -8L-68 -14Z',foam,navy,1.75);
        line('M-56 -42Q-18 -89 17 -75T67 -63M35 -43Q51 -57 67 -36',blue,2.4);
        for(let j=0;j<59;j++) {
          const a=rand()*3.24-3.18, r=57+rand()*63;
          const sx=12+Math.cos(a)*r, sy=-21+Math.sin(a)*r*.69;
          oval(sx,sy,1+rand()*2.7,1+rand()*4,a*.54,foam,navy,.6);
        }
      });
    }
    // The breakers at the seam extend past one sheet. Repeat their foam exactly.
    const foamSeed = seed;
    wave(-368,-51,1.04,1);
    wave(356,-47,.92,-1);
    seed = foamSeed;
    wave(656,-51,1.04,1);
    wave(-668,-47,.92,-1);
    wave(-147,-16,.98,1);
    wave(139,6,.83,-1);
    path('M-90 20L-45 12L-44 -9L-17 -12L-15 -37L-9 -37L-8 -12H15L20 -3H32L38 8L83 11L99 -1L91 22L57 47L-43 48L-79 32Z',navy,foam,2.2);
    path('M-15 -37L-47 -47L-39 -39L-60 -33L-14 -30Z',navy);
    line('M-82 24L3 29L83 20M-9 -31L37 5M-17 -32L-72 18',foam,1.6);
    for(let k=0;k<6;k++) path(`M${k*11-40} -5h6v10h-6Z`,k===4?scarlet:gold);
    for(let j=0;j<5;j++) {
      const y=49+j*17;
      const d=`M-512 ${y}q64 -24 128 -1t128 1t128 -1t128 1t128 -1t128 1t128 -1t128 1`;
      line(d,navy,19);
      line(d,j%2?'#327ba0':foam,6);
      line(d,'#90c1c4',1.5);
    }
    for(let i=0;i<7;i++) {
      const w=55-i*6, x=rand()*12-w*.5;
      line(`M${x} ${48+i*11}h${w}`,scarlet,3);
    }
    wave(-316,136,.86,-1);
    wave(269,161,1.14,1);
  }

  function orchid() {
    const plum='#230e29', peach='#ffc7a6', blush='#ff98c2', violet='#8b366a';
    function leaf(x,y,turn,size) {
      at(x,y,turn,size,()=>{
        path('M0 0Q15 -52 107 -11Q68 46 0 0Z',
          fade(0,-29,0,29,[0,'#527984'],[.46,'#304e68'],[.55,'#252646'],[1,'#553859']),peach,1.9);
        line('M-3 1L96 -10M22 -3L30 -20M38 -5L52 -25M54 -7L75 -20M69 -8L89 -17M26 0L42 18M47 -4L62 13M69 -7L80 4',
          '#e2a99d',1.45);
      });
    }
    function bloom(x,y,size,angle) {
      at(x,y,angle,size,()=>{
        for (let j=0;j<7;j++) at(0,0,(j*3%7)*tau/7,j<3?1.13:.95,()=>{
          const d='M0 9Q-14 -34 -35 -42C-66 -57 -52 -114 -31 -93Q-7 -126 13 -98Q39 -110 39 -84C65 -66 43 -46 24 -41Q10 -23 0 9Z';
          path(d,radial(0,-14,99,[0,'#662148'],[.31,'#b53267'],[.54,'#ec6b92'],[.7,'#ffd3c1'],[1,'#fff6d8']),plum,5);
          clip(d,()=>{
            for(let k=-8;k<=8;k++) {
              line(`M0 0Q${k*2} -48 ${k*5} -64T${k*4} -111`,k%3?'#a8275470':'#fff4d29a',1.3);
            }
            for(let k=0;k<34;k++) {
              const u=rand()*60-30;
              oval(u,-28-rand()*45,rand()*2.2+.65,rand()*3+1,u/46,'#7c174bca');
            }
          });
          path('M-4 -5Q8 -49 -3 -88Q25 -66 -4 -5Z','#fff2c7af');
          line('M-39 -84Q-31 -81 -25 -88Q-10 -110 7 -90Q18 -93 20 -89',blush,2.4);
        });
        const mouth='M-47 -7Q-34 -43 -10 -32L0 -25Q13 -48 35 -27L47 -8Q39 25 0 57Q-40 27 -47 -7Z';
        path(mouth,radial(0,3,46,[0,'#090723'],[.67,'#380827'],[.91,'#b4274c'],[1,'#ffe4b2']),plum,4);
        path('M-19 9Q-8 -3 1 11Q12 2 21 9Q10 19 1 38Z','#ed495f');
        for(const s of [-1,1]) {
          c.save(); c.scale(s,1);
          path('M5 -26L19 -29L14 -9Z M20 -30L36 -19L27 12L19 -6Z M36 -17L43 -9L32 -3Z M4 47L0 23L14 38Z M15 33L14 17L26 25Z M28 20L25 7L36 9Z',
            '#fffbe3',plum,1.5);
          path('M10 55Q59 52 65 1Q79 67 10 55Z',peach,plum,2.7);
          line('M2 -35Q13 -63 33 -50Q51 -40 37 -31',gold,3.8);
          dot(37,-31,5,cream,plum,1.6);
          c.restore();
        }
      });
    }

    const vine='M-512 16C-448 16 -405 -70 -322 -29S-179 97 -108 54S6 -68 106 -44S241 67 295 41S448 16 512 16';
    line(vine,plum,20); line(vine,'#c18274',12); line(vine,'#673157',8); line(vine,peach,2);
    for(const s of [-1,1]) {
      c.save(); c.scale(s,s);
      for(const d of ['M47 -27Q131 -182 250 -130T450 -174','M116 -43Q209 -49 187 26C126 118 283 177 336 111Q365 66 316 66']) {
        line(d,plum,9); line(d,violet,7); line(d,peach,2);
      }
      for(const [x,y,a,z] of [[45,-59,-1,1.22],[79,-55,-.25,1.2],[159,-33,.87,1.18],[183,-20,-1.2,.68],
        [218,25,-.36,1.13],[222,-135,-1,.86],[343,-111,-.9,.98],[353,17,-.38,1.28],[348,23,.54,1.25],[409,-7,-1,.66],
          [233,112,1.28,1.1],[291,132,.48,1]]) {
        leaf(x,y,a,z);
        if (x + 107*z > 512) leaf(x-1024,y,a,z);
      }
      for (const [x,y,a] of [[122,-105,.24],[167,-133,.17],[233,33,2.7],[265,49,.46],[311,33,.6],[405,17,1.18],[470,15,.68]]) {
        at(x,y,a,1,()=>path('M-10 3L7 -25Q4 -2 17 2Q5 10 -10 3Z',peach,plum,2.5));
      }
      for(let i=0;i<34;i++) {
        const x=150+rand()*352, y=rand()*470-235;
        if(i%5) dot(x,y,.75+rand()*2,peach);
        else star(x,y,11,2,cream);
      }
      c.restore();
    }
    bloom(-311,-28,.53,-.42); bloom(290,35,.49,.25);
    bloom(350,-127,.28,-.35); bloom(-365,119,.34,.58);
    bloom(0,0,1.01,.04);
  }

  function floodmark() {
    const ink='#071f24', pale='#ffefb6', mint='#a2dfb6', jade='#287a6e', flame='#ff6518';
    function lily(x,y,scale) {
      at(x,y,0,scale,()=>{
        oval(0,22,93,13,0,'#356854',mint,2);
        for(let j=-4;j<=4;j++) at(0,17,j*.35,1-Math.abs(j)*.04,()=>{
          path('M0 0Q-39 -18 3 -77Q31 -24 0 0Z',fade(0,-78,0,0,[0,cream],[.6,mint],[1,'#428875']),ink,2.6);
          line('M0 -7L3 -60',cream,1.5);
        });
        path('M-36 11Q0 -18 36 11Q0 22 -36 11Z',gold,ink,2);
        for(let i=0;i<11;i++) dot(i*5-27,10-rand()*9,2,flame);
      });
    }

    for(let i=0;i<25;i++){
      const x=rand()*965-484, y=rand()*460-230;
      oval(x,y,15+rand()*49,2+rand()*6,0,null,'#99f6d2a3',1.5);
    }
    for (const s of [-1,1]) {
      c.save(); c.scale(s,1);
      for(let k=0;k<18;k++){
        const x=135+rand()*363,y=41+rand()*160;
        const h=65+rand()*189;
        const angle=(rand()-.6)*.91;
        const reed=()=>{
          path(`M0 0Q-17 -53 4 ${-h}Q22 ${-h*.4} 0 0Z`,k%3?jade:ink,mint,1.5);
          line(`M0 0L3 ${9-h}`,mint,1.2);
          if(k%3===0) oval(4,-h,5,23,0,flame,ink,1.5);
        };
        at(x,y,angle,1,reed);
        if (x+(h+28)*Math.sin(angle)+12>512) at(x-1024,y,angle,1,reed);
      }
      c.restore();
    }
    lily(-375,10,1.1); lily(337,73,1.22); lily(-221,147,.68); lily(207,-79,.6);

    const jaw='M-177 50Q-145 76 -96 81L8 113L131 82L209 69L237 40L232 14L210 -7L143 17L94 7L10 6L-74 -13Z';
    path(jaw,fade(0,10,0,116,[0,ink],[.7,jade],[1,mint]),ink,7);
    path('M-81 19Q-54 70 27 82L173 51L225 13L167 -9L26 -4Z','#1c111c',ink,4);
    path('M-29 44Q46 25 119 49L9 73Z','#c33d29');
    line('M-87 67L14 99L128 70L211 57',mint,3.7);
    for(let j=0;j<10;j++) {
      const x=j*22-6, y=83-j*4.4;
      at(x,y,.08,j%3===0?1.2:.81,()=>path('M-8 1Q-9 -12 1 -33L10 0Z',pale,ink,2.5));
    }
    const head='M-263 50L-280 12L-249 12L-263 -25L-224 -17L-233 -47L-184 -36L-167 -61L-125 -55L-116 -84L-70 -71Q-39 -130 8 -91L34 -66L108 -48L174 -51L202 -66Q257 -54 238 -11L220 10L169 14L131 0Q91 18 62 12L29 37Q-24 34 -58 13Q-122 71 -193 62Z';
    path(head,fade(0,-105,0,67,[0,mint],[.18,'#409787'],[.6,jade],[1,'#093a3d']),ink,7);
    clip(head,()=>{
      for(let j=0;j<12;j++) for(let i=0;i<30;i++) {
        const x=i*22-302+(j%2?11:0), y=j*16-112;
        at(x,y,-.09,.75+rand()*.3,()=>{
          path('M-11 -3L-2 -10L10 -6L13 3L2 10L-11 5Z',pick(['#153e4161','#96d3945a','#286d6ead']),ink,2);
          line('M-8 -3L-2 -7L7 -5',mint,1.9);
          line('M-5 4L4 2L8 4',jade,1.5);
        });
      }
      path('M-270 28L-128 -30L-65 -43Q-9 -123 42 -46L107 -28L181 -37L210 -23L77 -24L31 -9L-32 14L-84 23L-141 45L-111 21L-198 42L-179 24Z',ink);
      path('M-187 1L-122 -28L-103 -19L-65 -35L-119 -4L-115 -13Z M16 -80L55 -53L117 -51L89 -41L54 -46Z',mint);
      path('M-82 -37Q-49 -96 27 -56Q1 -10 -60 -15Z',flame,ink,4);
      oval(-23,-46,25,26,0,radial(-19,-36,27,[0,cream],[.55,'#ffb20e'],[1,'#ed4d12']),ink,2);
      path('M-23 -72Q-8 -49 -23 -19Q-37 -45 -23 -72Z','#081114');
      oval(-33,-56,8,3,-.54,cream);
      path('M-87 -33Q-41 -111 50 -44Q19 -59 0 -59Q-48 -74 -87 -33Z',mint,ink,4);
      line('M-65 -9Q-5 -2 24 -36L52 -33M-115 30L-72 7M-108 -36L-130 -9M69 -18L163 -22L207 -43',mint,3.3);
      oval(210,-39,19,10,.21,ink,mint,3);
      for(let j=0;j<30;j++) dot(47+rand()*166,-24+rand()*31,1+rand()*2.1,ink);
    });
    for(const [x,y,s] of [[-34,22,1],[0,30,.8],[24,27,1.28],[49,11,.83],[73,10,.63],[96,8,.77],[124,0,1.02],[150,4,.72],[180,10,1.19],[204,5,.9]]) {
      at(x,y,-.11,s,()=>{
        path('M-11 0Q-9 12 3 35L10 1Z',pale,ink,3);
        path('M-7 3L2 28L0 6Z','#cf9565');
      });
    }
    for(let i=0;i<9;i++) {
      const x=rand()*688-344,y=95+rand()*68;
      line(`M${x} ${y}q29 -12 53 0t59 0l30 -2`,i%3?mint:pale,2.3);
    }
    lily(-242,85,.76);
  }

  function pulsezero() {
    const acid='#dcff3e', teal='#148598', xray='#bfffee', dark='#081b2a';
    for(let j=-6;j<=6;j++) line(`M-512 ${j*32}H512`,'#80d69f6e',j%3===0?1.5:.65);
    for(let j=-15;j<=15;j++) line(`M${j*32} -192V192`,'#80d69f6e',j%3===0?1.5:.65);
    for(let i=0;i<64;i++){
      const x=i*16-512;
      line(`M${x} -208v${i%4?7:15}M${x} 208v${i%4?-7:-15}`,acid,1.8);
    }
    for (let sign of [-1,1]) {
      c.save(); c.scale(sign,sign);
      for(let i=0;i<12;i++) at(168+i*29,44*Math.sin(i*.65),.29*Math.cos(i*.65),1-i*.035,()=>{
        path('M-12 -5L-9 -26L-25 -53L-16 -57L-2 -44L1 -69L9 -68L12 -28L13 12L5 23L-7 20Z',
          fade(0,-63,0,24,[0,xray],[.4,'#46bcaba6'],[1,'#04758bcf']),dark,3);
        path('M-11 -14Q1 -9 13 -11V15Q0 21 -10 12Z',teal,xray,1.6);
        line('M-7 9Q-2 14 8 10M-5 -27L1 -14M7 -29L6 -16',xray,2.1);
        dot(-2,-24,5,dark,xray,1.2);
      });
      c.restore();
    }
    dot(0,0,163,radial(0,0,163,[0,'#010a11'],[.61,'#011e30e6'],[1,'#14788200']));
    for(let i=-6;i<=6;i++) at(0,i*21,0,1,()=>{
      path('M-13 9L-18 1L-28 -7L-29 -14L-10 -7H11L30 -13L26 -5L15 1L10 9Z',teal,xray,2);
      line('M-8 -3H9M-6 2H5',xray,1.6);
    });
    for(const sign of [-1,1]) {
      c.save(); c.scale(sign,1);
      for(let j=0;j<8;j++) {
        const y=-101+j*24, x=110+Math.sin(j*.72)*21-j*3;
        const bone=`M9 ${y}C${x*.62} ${y-22} ${x} ${y-16} ${x} ${y+13}Q${x*.94} ${y+42} ${j*6+19} ${y+42}`;
        line(bone,dark,21);
        line(bone,'#399ba5',17);
        line(bone,xray,12);
        line(bone,'#53bfb7',8);
        line(bone,'#0c576ca6',4);
        line(`M18 ${y-6}Q${x*.54} ${y-21} ${x*.82} ${y-8}`,cream,1.6);
      }
      path('M12 -106Q37 -102 81 -128L124 -141L145 -128L111 -113L75 -114L28 -87Z',
        '#218d96',xray,3);
      line('M26 -99L76 -122L115 -130',xray,3.2);
      c.restore();
    }
    dot(0,0,100,radial(0,0,100,[0,'#ff381def'],[.6,'#ed15299e'],[1,'#cb003300']));
    // A cutaway anatomical heart with branching coronary vessels and a bright trace.
    const red='#ff3e37', wine='#640b2a', white='#ffcfad';
    const artery='M-23 -20Q-20 -69 12 -58Q56 -52 54 -19M-16 -52L-20 -82M3 -60L2 -92M23 -59L29 -85M-41 -7L-51 -67';
    line(artery,wine,22); line(artery,red,15); line(artery,white,3);
    const heart='M-48 -40Q-11 -53 0 -25Q64 -65 71 -5Q79 53 35 91Q-25 81 -64 27Q-90 -12 -48 -40Z';
    path(heart,radial(-28,-26,109,[0,'#ff8e69'],[.34,'#f52830'],[.79,'#b00627'],[1,'#4e102b']),wine,5);
    clip(heart,()=>{
      for(let i=0;i<25;i++){
        const x=i*7-86;
        line(`M${x} -48Q${x-12} 12 ${x+48} 88`,'#62052470',1.8);
      }
      line('M-7 -29Q-22 -8 3 12T37 85M-8 -4L-37 3L-58 21M11 19L42 6L67 -2M22 30L19 49L0 57M29 42L50 31L61 13',
        wine,6.6);
      line('M-7 -29Q-22 -8 3 12T37 85M-8 -4L-37 3L-58 21M11 19L42 6L67 -2M22 30L19 49L0 57M29 42L50 31L61 13',
        white,2.1);
      line('M-59 -10Q-53 -33 -28 -32M28 -22Q52 -35 61 -6M-12 57L21 79',white,3.4);
    });
    const trace='M-512 31H-428L-418 22L-403 48L-382 -47L-366 61L-353 31H-246L-229 19L-214 37L-177 -76L-156 62L-137 16H-61L-50 5L-37 22L-14 -8L4 47L21 -70L38 41L50 16H134L148 3L159 32L173 -93L191 66L207 31H331L355 17L369 49L386 -32L401 51L417 31H512';
    line(trace,'#081822',11);
    line(trace,'#bdff236b',16);
    line(trace,acid,6.4);
    line(trace,'#ffffce',2.2);
    for (const [x,y] of [[-382,-47],[173,-93],[191,66],[21,-70]]) {
      dot(x,y,8,dark,acid,2.4);
      dot(x,y,4,'#fff');
    }
  }

  c.save();
  c.clearRect(0,0,1024,512);
  c.lineCap=c.lineJoin='round';
  seed=995011;
  const artist={eclipse,freight09,meridian,ferry,orchid,floodmark,pulsezero}[id];
  try {
    if (typeof artist!=='function') throw new Error('No motif for ' + id);
    c.translate(512,256);
    artist();
  } finally {
    c.restore();
  }
};
