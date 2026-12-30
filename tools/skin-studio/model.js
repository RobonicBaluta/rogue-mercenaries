// Orthographic 3D inspection shared by the Desk, standalone creator and offline proof sheets.
// Triangle depth, surface normals and original UVs are evaluated again for each camera angle.
// Decoration is sampled in bind space. Camera movement never moves the print across the mesh.
(() => {
  'use strict';
  const clamp = t => Math.max(0,Math.min(1,t));
  const frac = t => t-Math.floor(t);
  const rad = Math.PI / 180;
  const gunSizes = new WeakMap();
  function limits(model) {
    if (!gunSizes.has(model)) {
      let x=0, y=0;
      for(const m of model.meshes) for(let i=0;i<m.position.length;i+=3) {
        x=Math.max(x,Math.abs(m.position[i]));
        y=Math.max(y,Math.abs(m.position[i+1]));
      }
      gunSizes.set(model,{x,y,side:Math.min(334/x,132/y)});
    }
    return gunSizes.get(model);
  }

  // A roll moves the actual patch of art sampled by the model. The same transform is
  // used across all separate parts and UV islands, even at the seam of a magazine.
  function placement(model,paint,number,mode) {
    const {side}=limits(model);
    if(mode==='eye') return {x:-.14,y:.153,s:417,angle:0,u:277,v:124};
    if(mode==='fixed') return {x:0,y:0,s:side,angle:0,u:360,v:150};
    let n=finishSeed(paint.id,number);
    function random() {
      n=(Math.imul(n,1664525)+1013904223)>>>0;
      return n / 4294967296;
    }
    const focus = {
      m29:[-.33,.21,335], ak74:[-.08,.09,500], svd:[-.24,0,635],
      m92f:[.03,.29,320], lhawk:[-.08,.28,310], m37:[-.15,.05,580], sig556:[-.04,.08,515]
    }[model.id] || [0,0,400];
    if(mode==='custom') return {x:(random()-.5)*.8,y:(random()-.5)*.15,
      s:side*(.91+.26*random()),angle:(random()-.5)*.4,u:360,v:150};
    return {x:focus[0]+(random()-.5)*1.02, y:focus[1]+(random()-.5)*.13,
      s:focus[2]*(.82+.36*random()), angle:(random()-.5)*.44,u:512,v:256};
  }

  // Find an existing roll whose printed feature lands closest to a surface point.
  // Offsets are measured in the motif's 1024 x 512 design space, relative to its centre.
  function nearestPattern(model,paint,point,offset) {
    let best=1, distance=Infinity;
    for(let n=1;n<=1000;n++) {
      const reg=placement(model,paint,n,'pattern');
      const dx=point.x-reg.x, dy=point.y-reg.y;
      const c=Math.cos(reg.angle), s=Math.sin(reg.angle);
      let u=(c*dx-s*dy)*reg.s-offset[0];
      u-=1024*Math.round(u/1024);
      const v=(-c*dy-s*dx+point.z*.46)*reg.s-offset[1];
      const d=(u*u+v*v)/(reg.s*reg.s);
      if(d<distance) {distance=d; best=n;}
    }
    return best;
  }
  function draw(canvas, model, options={}) {
    const {paint, number=417, wear='mint', layer=null, mode='pattern', view={}}=options;
    const {width:w,height:h}=canvas;
    const ctx = canvas.getContext('2d');
    const result=ctx.createImageData(w,h), out=result.data;
    const depth = new Float32Array(w*h).fill(-Infinity);
    const yaw=(view.yaw || 0)*rad, pitch=(view.pitch || 0)*rad;
    const a=Math.cos(yaw), b=Math.sin(yaw), c=Math.cos(pitch), d=Math.sin(pitch);
    const {x,y}=limits(model);
    // At steep angles a long barrel can swing beyond the original side-view bounds.
    // Only shrink the camera when necessary, so a gun seen muzzle-on never balloons.
    let halfW=x,halfH=y;
    if(b || d) for(const {position:p} of model.meshes) {
      for(let j=0;j<p.length;j+=3) {
        halfW=Math.max(halfW,Math.abs(a*p[j]+b*p[j+2]));
        halfH=Math.max(halfH,Math.abs(c*p[j+1]-d*(-b*p[j]+a*p[j+2])));
      }
    }
    const fit = Math.min(w*.464/halfW,h*.44/halfH)*(view.zoom||1);
    const ox=w*(.5+(view.x||0)), oy=h*(.5+(view.y||0));
    const reg=layer ? placement(model,paint,number,mode) : null;
    const au=reg && Math.cos(reg.angle)*reg.s, av=reg && Math.sin(reg.angle)*reg.s;
    const fixed=mode==='fixed'||mode==='eye';
    const shine=paint ? paint.shine : 1;
    const locked=mode==='eye' || (mode==='fixed' && layer);
    const materials=new Map();
    for(const mesh of model.meshes) {
      const {position:p,normal:n,uv,index,texture}=mesh;
      if(!texture) throw new Error('Missing colour map for '+mesh.name);
      if(!materials.has(texture)) materials.set(texture, paint ?
        paintTexture(texture,paint,locked?1:number,wear) : texture);
      const mat=materials.get(texture), tex=mat.data, tw=mat.width, th=mat.height;
      const coords=new Float32Array(p.length);
      for(let j=0;j<p.length;j+=3) {
        const z=-b*p[j]+a*p[j+2];
        coords[j]=ox+fit*(a*p[j]+b*p[j+2]);
        coords[j+1]=oy-fit*(c*p[j+1]-d*z);
        coords[j+2]=d*p[j+1]+c*z;
      }
      for(let t=0;t<index.length;t+=3) {
        const i0=index[t],i1=index[t+1],i2=index[t+2];
        const A=i0*3,B=i1*3,C=i2*3;
        const ax=coords[A],ay=coords[A+1],bx=coords[B],by=coords[B+1],cx=coords[C],cy=coords[C+1];
        const det=(by-cy)*(ax-cx)+(cx-bx)*(ay-cy);
        if(Math.abs(det)<.00001) continue;
        const left=Math.max(0,Math.floor(Math.min(ax,bx,cx))),right=Math.min(w-1,Math.ceil(Math.max(ax,bx,cx)));
        const top=Math.max(0,Math.floor(Math.min(ay,by,cy))),bottom=Math.min(h-1,Math.ceil(Math.max(ay,by,cy)));
        const dx0=(by-cy)/det,dx1=(cy-ay)/det,dy0=(cx-bx)/det,dy1=(ax-cx)/det;
        for(let py=top;py<=bottom;py++) {
          let u=dx0*(left+.5-cx)+dy0*(py+.5-cy);
          let v=dx1*(left+.5-cx)+dy1*(py+.5-cy);
          for(let px=left;px<=right;px++,u+=dx0,v+=dx1) {
            const r=1-u-v;
            if(u < -1e-6 || v < -1e-6 || r < -1e-6) continue;
            const pixel=py*w+px,z=coords[A+2]*u+coords[B+2]*v+coords[C+2]*r;
            if(z<=depth[pixel]) continue;
            depth[pixel]=z;
            const tx=frac(uv[2*i0]*u+uv[2*i1]*v+uv[2*i2]*r)*tw;
            const ty=frac(1-(uv[2*i0+1]*u+uv[2*i1+1]*v+uv[2*i2+1]*r))*th;
            const q=(ty|0)*tw+(tx|0), k=q*4;
            let red=tex[k],green=tex[k+1],blue=tex[k+2];
            const nx=n[A]*u+n[B]*v+n[C]*r,ny=n[A+1]*u+n[B+1]*v+n[C+1]*r,nz=n[A+2]*u+n[B+2]*v+n[C+2]*r;
            const fz=-b*nx+a*nz;
            const facing=d*ny+c*fz, inv=(facing<0?-1:1)/Math.sqrt(nx*nx+ny*ny+nz*nz||1);
            const sx=(a*nx+b*nz)*inv,sy=(c*ny-d*fz)*inv,sz=clamp(facing*inv);
            let glossy=1;
            if(layer) {
              const mx=p[A]*u+p[B]*v+p[C]*r-reg.x;
              const my=p[A+1]*u+p[B+1]*v+p[C+1]*r-reg.y;
              const mz=p[A+2]*u+p[B+2]*v+p[C+2]*r;
              let lx=reg.u+mx*au-my*av;
              let ly=reg.v-my*au-mx*av+(fixed?0:mz*reg.s*.46);
              // Keep the eye on the broad side of the breech. Past the eyelids the
              // tendons stretch onto the longer barrels and down the curved stock.
              if(mode==='eye') {
                if(lx<195) {
                  ly-=Math.max(0,ly-135)*.35*Math.min(1,(195-lx)/118);
                  lx=195+(lx-195)*.62;
                } else if(lx>358) lx=358+(lx-358)*.84;
              }
              const X=lx*layer.width/(mode==='pattern'?1024:720);
              const Y=ly*layer.height/(mode==='pattern'?512:300);
              if((!fixed || (X>=0 && X<layer.width)) && Y>=0 && Y<layer.height) {
                const j=4*((Y|0)*layer.width+Math.floor(frac(X/layer.width)*layer.width));
                const exposed=mat.exposure ? mat.exposure[q]/255 : 0;
                const eye=mode==='eye' && (lx-277)**2+(ly-124)**2<45*45;
                const cover=layer.data[j+3]/255*clamp(Math.abs(nz)*2.8)*
                  (eye ? 1 : 1-exposed*(fixed ? .36 : .87));
                const relief=eye ? 1 : .65+.5*(mat.detail?.[q]??.5);
                red+=(layer.data[j]*relief-red)*cover;
                green+=(layer.data[j+1]*relief-green)*cover;
                blue+=(layer.data[j+2]*relief-blue)*cover;
                if(eye) glossy=1.5;
              }
            }
            const light=.62+.52*Math.max(0,-sx*.31+sy*.74+sz*.6)+.13*Math.max(0,sx*.68-sy*.64+sz*.35);
            const rim=(1-sz)**3;
            const shineLine=clamp(1-Math.abs(sy-.42)*3.9);
            const spec=shine*glossy*(shineLine**3*(14+21*sz)+rim*21+Math.max(0,sy)**6*39);
            const dst=pixel*4;
            out[dst]=red*light+spec+rim*10;
            out[dst+1]=green*light+spec*1.04+rim*14;
            out[dst+2]=blue*light+spec*1.15+rim*28;
            out[dst+3]=255;
          }
        }
      }
    }
    ctx.putImageData(result,0,0);
    // Keep the depth buffer only while the user is choosing a position.
    // Undo the view transform at the visible triangle, including on the reverse side.
    if(options.onPick) options.onPick((fx,fy)=>{
      const px=Math.floor(fx*w), py=Math.floor(fy*h);
      if(px<0 || px>=w || py<0 || py>=h) return null;
      const z=depth[py*w+px];
      if(!Number.isFinite(z)) return null;
      const x=(px+.5-ox)/fit, y=(oy-py-.5)/fit;
      const fz=c*z-d*y;
      return {x:a*x-b*fz,y:c*y+d*z,z:b*x+a*fz};
    });
    return reg;
  }

  async function load(id) {
    if (!/^[a-z0-9]+$/.test(id)) throw new Error('Invalid model ID');
    const root='/skin-studio/models/';
    const res=await fetch(root+id+'.json');
    if(!res.ok) throw new Error('Missing local model. Rebuild the private mesh cache on the Desk PC.');
    const model=await res.json();
    if(model.id!==id) throw new Error('Unexpected mesh');
    const loaded=new Map();
    for(const m of model.meshes) {
      if(!new RegExp('^'+id+'-[0-9]+[.]png$').test(m.diffuse)) throw new Error('Invalid map ID');
      if(!loaded.has(m.diffuse)) {
        const img=new Image();
        img.src=root+m.diffuse;
        await img.decode();
        const canvas=document.createElement('canvas');
        canvas.width=img.naturalWidth;canvas.height=img.naturalHeight;
        const ctx=canvas.getContext('2d');
        ctx.drawImage(img,0,0);
        loaded.set(m.diffuse,ctx.getImageData(0,0,canvas.width,canvas.height));
      }
      m.texture=loaded.get(m.diffuse);
    }
    return model;
  }
  function orbit(canvas,onchange) {
    let drag;
    const view={yaw:-17,pitch:14,zoom:1,x:0,y:0};
    function angle(yaw,pitch,zoom=1) {
      Object.assign(view,{yaw,pitch,zoom,x:0,y:0});
      onchange();
    }
    canvas.style.touchAction='none';
    canvas.style.cursor='grab';
    canvas.tabIndex=0;
    canvas.onpointerdown=e=>{
      if(!e.isPrimary || e.button!==0) return;
      drag={x:e.clientX,y:e.clientY,view:{...view},move:e.shiftKey||view.zoom>1.3};
      canvas.setPointerCapture(e.pointerId);
      canvas.style.cursor='grabbing';
    };
    canvas.onpointermove=e=>{
      if(!drag||!e.isPrimary) return;
      const bounds=canvas.getBoundingClientRect();
      const dx=(e.clientX-drag.x)/bounds.width,dy=(e.clientY-drag.y)/bounds.height;
      if(drag.move) {
        view.x=drag.view.x+dx;
        view.y=drag.view.y+dy;
      } else {
        view.yaw=drag.view.yaw+dx*270;
        view.pitch=Math.max(-90,Math.min(90,drag.view.pitch+dy*145));
      }
      onchange();
    };
    canvas.onlostpointercapture=()=>{drag=null;canvas.style.cursor='grab';};
    canvas.onkeydown=e=>{
      if(!['ArrowLeft','ArrowRight','ArrowUp','ArrowDown','Home'].includes(e.key)) return;
      e.preventDefault();
      if(e.key==='Home') return angle(-17,14);
      view.yaw+=e.key==='ArrowLeft'?-10:e.key==='ArrowRight'?10:0;
      view.pitch+=e.key==='ArrowUp'?-8:e.key==='ArrowDown'?8:0;
      onchange();
    };
    return {view,angle};
  }
  globalThis.gunModel={draw,load,orbit,placement,nearestPattern};
})();
