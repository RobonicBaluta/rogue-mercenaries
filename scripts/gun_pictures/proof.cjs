// Read the player's sheet and the actual painted archives. No workshop overlays in the result.
const fs=require('node:fs'),path=require('node:path');
const {createCanvas,loadImage}=require('@napi-rs/canvas');
const root=process.cwd(),catalogue=require(path.join(root,'configs/crates.json'));
const studio=process.env.STUDIO || path.join(root,'tools/skin-studio');
for(const f of ['archive','model'])require(path.join(studio,f+'.js'));
const folder=path.join(root,'build/review'),temp=path.join(folder,'local');
fs.mkdirSync(temp,{recursive:true});
const write=(name,bytes)=>fs.writeFileSync(path.join(temp,name),bytes);
const read=name=>fs.readFileSync(path.join(temp,name));
const ctx=(w,h)=>createCanvas(w,h).getContext('2d');
const pix=(c)=>c.getImageData(0,0,c.canvas.width,c.canvas.height).data;
function fromPixels(bytes,w,h){
  const c=ctx(w,h),p=c.createImageData(w,h);
  p.data.set(bytes);c.putImageData(p,0,0);return c.canvas;
}
async function prepare(){
  for(const name of fs.readdirSync('configs/finishes').filter(n=>n.endsWith('.png'))){
    const src=await loadImage('configs/finishes/'+name);
    const c=ctx(src.width,src.height); c.drawImage(src,0,0);
    const bytes=pix(c);
    for(let i=0;i<bytes.length;i+=4) [bytes[i],bytes[i+2]]=[bytes[i+2],bytes[i]];
    write(name.replace('.png','.bgra'),bytes);
  }
}
async function readBaked(name,gun){
  const arc=read(name+'.arc');
  // The viewer expects the base model name. Alias that one directory entry in the in-memory copy.
  let found=false;
  for(let i=0;i<arc.readUInt16LE(6);++i){
    const p=8+i*80;
    if(arc.readUInt32LE(p+64)!==0x58a15856) continue;
    arc.fill(0,p,p+64);
    arc.write('pawn/wp/'+gun.model+'/model/'+gun.model+'00',p);found=true;
  }
  if(!found) throw new Error(name);
  return readGunArchive(new Blob([arc]),gun.id);
}
function shot(model,view,w=1000,h=500){
  const c=ctx(w,h);
  gunModel.draw(c.canvas,model,{view});
  return c.canvas;
}
function save(name,canvas){fs.writeFileSync(path.join(folder,name+'.png'),canvas.toBuffer('image/png'))}
async function render(){
  const rolls=read('rolls.txt').toString().trim().split(/\r?\n/).map(line=>line.split(' '));
  for(const f of catalogue.finishes.filter(f=>f.illustrated)){
    const gun=catalogue.guns.find(g=>g.id===f.guns[0]);
    for(const [,n] of rolls.filter(([id])=>id===f.id)){
      const board=ctx(1310,810);
      board.fillStyle='#252421'; board.fillRect(0,0,1310,810);
      for(let i=0;i<3;i++){
        const key=f.id+'-'+n+'-'+i;
        const m=await readBaked(key,gun),peer=await readBaked(key+'-peer',gun);
        const tile=fromPixels(read(key+'.rgba'),102,102);
        const side=shot(m,{yaw:0,pitch:0},1200,600), back=shot(peer,{yaw:171,pitch:9},1200,600);
        const aim=f.id==='specimen03'?{zoom:2.9,x:.18,y:.39}:{zoom:1.75,x:.24,y:.33};
        const close=shot(m,{yaw:0,pitch:0,...aim},1200,600);
        save(key+'-tile',tile); save(key+'-side',side); save(key+'-back',back);save(key+'-close',close);
        board.fillStyle='#ede2ca';board.font='bold 14px sans-serif';board.fillText(['MINT','FIELD','BATTERED'][i],14,i*270+52);
        board.drawImage(tile,10,i*270+71);
        board.imageSmoothingQuality='high';
        for(const [j,obj] of [side,close,back].entries())board.drawImage(obj,115+j*398,33+i*270,395,198);
      }
      save(f.id+'-'+n,board.canvas);
      console.log(f.id,n);
    }
  }
}
// Run from the repo root after building the optional rm_finish_proof target.
// node scripts/gun_pictures/proof.cjs "path/to/Resident Evil 5" [path/to/rm_finish_proof]
(async()=>{
  if (!process.argv[2]) throw new Error('Specify the local game directory');
  await prepare();
  require('node:child_process').execFileSync(process.argv[3] || 'build/x64/Release/rm_finish_proof.exe',
    [process.argv[2],temp],{stdio:'inherit'});
  await render();
  const template=fs.readFileSync('scripts/gun_pictures/review.html','utf8');
  const keys=read('rolls.txt').toString().trim().split(/\r?\n/).map(line=>line.replace(' ','-'));
  const index=template.replace('/*ROLLS*/[]',JSON.stringify(keys));
  fs.writeFileSync(path.join(folder,'index.html'),index);
  // One portable private file. Only the rendered review views and fonts go into it.
  const images={};
  for(const key of keys.filter(k=>index.includes("'"+k+"'"))) {
    for(let i=0;i<3;i++) for(const part of ['side','tile','close','back']){
      const file=key+'-'+i+'-'+part+'.png';
      images[file]='data:image/png;base64,'+fs.readFileSync(path.join(folder,file)).toString('base64');
    }
  }
  const offline=index.replace('/*IMAGES*/{}',()=>JSON.stringify(images))
    .replaceAll(/\.\.\/\.\.\/configs\/fonts\/([\w-]+\.ttf)/g,(_,name)=>
      'data:font/ttf;base64,'+fs.readFileSync(path.join(root,'configs/fonts',name)).toString('base64'));
  fs.writeFileSync(path.join(folder,'Legends of the Field.html'),offline);
})().catch(e=>{console.error(e);process.exit(1)})
