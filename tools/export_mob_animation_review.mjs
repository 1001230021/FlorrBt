// 仅在隔离浏览器中临时导出实际游戏绘制入口，不修改产品脚本或连接游戏服务器。
import assert from 'node:assert/strict';
import { readFile, writeFile, mkdir, stat } from 'node:fs/promises';
import { resolve, extname, sep } from 'node:path';
import { fileURLToPath } from 'node:url';
import { execFile } from 'node:child_process';
import { promisify } from 'node:util';
import { chromium } from '../build/render-qa/node_modules/playwright-core/index.mjs';

const root=fileURLToPath(new URL('../',import.meta.url)),webRoot=resolve(root,'web');
const output=resolve(root,'artifacts/mob-animation-review');
const frames=resolve(output,'frames');await mkdir(frames,{recursive:true});
const fps=12,seconds=12,width=1800,height=1300;
const errors=[],missing=[];
const browser=await chromium.launch({headless:true,executablePath:process.env.FLORRBT_BROWSER_EXECUTABLE||'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe'});
const page=await browser.newPage({viewport:{width,height},deviceScaleFactor:1});
page.on('pageerror',error=>errors.push(String(error)));
await page.addInitScript(()=>{
  localStorage.clear();
  class OfflineSocket extends EventTarget {
    static CONNECTING=0;static OPEN=1;static CLOSING=2;static CLOSED=3;
    constructor(url){super();this.url=String(url);this.readyState=3;this.bufferedAmount=0;}
    send(){} close(){this.readyState=3;}
  }
  window.WebSocket=OfflineSocket;
});
const helper=`
export function __drawReview(target,items,entities,time){
 const old=ctx,oldTime=currentRenderTimeSeconds;
 const nativeSave=target.save,nativeRestore=target.restore;let depth=0,floor=0;
 target.save=function(){depth++;nativeSave.call(this);};
 target.restore=function(){if(depth>floor){depth--;nativeRestore.call(this);}};
 const patch={entities,camera:{x:0,y:0},canvasWidth:1800,canvasHeight:1300,dpr:1,
  ownerEntityId:-1,viewZoomPercent:100,renderViewZoomPercent:100,deathViewFactor:1,
  screenShake:{x:0,y:0},viewRadius:Math.hypot(1800,1300)/2};
 try{ctx=target;currentRenderTimeSeconds=time;currentRenderFrameId=(currentRenderFrameId+1)>>>0;
  setSpriteRasterFrameTime(time*1000);
  withDebugRenderState(state,patch,()=>{
   prepareFrameRenderCaches({ground:[],underlay:[],world:[...entities.values()],petals:[],overlays:[],bosses:[],owner:null});
   for(const item of items){
    for(const actor of item.actors){target.save();floor=depth;
     target.beginPath();target.rect(item.clip.x,item.clip.y,item.clip.w,item.clip.h);target.clip();
     try{drawEntity(actor.entity,{visualOnly:true,screenPosition:actor.pos,screenRadius:actor.radius});}
     finally{floor=0;while(depth)target.restore();}
    }
   }
  });
 }finally{floor=0;while(depth)target.restore();target.save=nativeSave;target.restore=nativeRestore;ctx=old;currentRenderTimeSeconds=oldTime;}
}
export function __resetReview(){presentationScene.reset();resetSpriteMotion();}
export function __reviewMobFrame(target,snap,pos,radius){const old=ctx;try{ctx=target;drawMobFrame(snap,pos,radius);}finally{ctx=old;}}
`;
await page.route('**/*',async route=>{
 const url=new URL(route.request().url());
 if(url.hostname!=='mob-review.local')return route.abort();
 const pathname=decodeURIComponent(url.pathname==='/'?'/index.html':url.pathname);
 const path=resolve(webRoot,'.'+pathname);
 if(!path.startsWith(webRoot+sep))return route.abort();
 try{
  let body=await readFile(path);if(pathname==='/src/game.js')body=Buffer.from(body.toString('utf8')+helper);
  return route.fulfill({body,contentType:({'.js':'application/javascript','.html':'text/html; charset=utf-8','.css':'text/css','.json':'application/json','.svg':'image/svg+xml','.ttf':'font/ttf','.woff2':'font/woff2'})[extname(path)]||'application/octet-stream'});
 }catch{
  if(/\.(svg|js|ttf|woff2)$/.test(pathname))missing.push(pathname);
  return route.fulfill({status:404,body:'Offline fixture resource not found'});
 }
});
try{
 await page.goto('http://mob-review.local/',{waitUntil:'networkidle'});
 await page.addStyleTag({content:'#reviewCanvas{display:block!important;position:fixed;inset:0;width:1800px;height:1300px;z-index:2147483647}'});
 const index=await page.evaluate(async({fps,width,height})=>{
  const game=await import('/src/game.js');
  const {MOB_IDS,MOB_NAMES,PETAL_IDS,STATE_IDS}=await import('/src/generated_ids.js');
  const {EXPANSION_MOBS}=await import('/src/expansion_content.js');
  const {mobRig,presentationScene}=await import('/src/entity_presentation.js');
  const {stepFlowerFace}=await import('/src/flower_renderer.js');
  const {prepareMechaFlower}=await import('/src/mecha_flower_renderer.js');await prepareMechaFlower().promise;
  const {WASP_MISSILE_GEOMETRY}=await import('/src/wasp_missile_geometry.js');
  const {debugRenderSnapshot}=await import('/src/dev_debug_model.js');
  const {createSpriteMotionScope,withSpriteMotionScope}=await import('/src/sprite_motion.js');
  const canvas=document.createElement('canvas');canvas.id='reviewCanvas';canvas.width=width;canvas.height=height;document.body.append(canvas);
  const ctx=canvas.getContext('2d'),entries=[],entities=new Map();let serial=5000;
  const pretty=key=>key.split('_').map(s=>s[0].toUpperCase()+s.slice(1)).join(' ');
  const makeEntity=(type,part=0,rarity=1)=>{
   const id=serial++,entity={snapshot:{entityId:id,entityGeneration:'0000000000000001',entityType:type,
    pos:{x:0,y:0},radius:36,hpPercent:1,shieldPercent:0,rarity,flags:part<<4,angle:0,name:'',states:[],primarySlots:[],
    presentation:{action:0,variant:0,sequence:1,elapsed:0,duration:0,aimAngle:0}},renderPos:{x:0,y:0},renderAngle:0,
    snapshotAt:0,lastSnapshotAt:-.1,snapshotMove:0,snapshotVelocity:{x:0,y:0},motionBlend:0,
    dying:false,missingSnapshotCount:0,hurtFlashAge:100,hurtFlashReadyAt:0};
   entities.set(id,entity);return entity;
  };
  const segmented=new Set(['centipede','evil_centipede','desert_centipede','hel_centipede','leech']);
  const add=(key,id,name=pretty(key),part=0)=>{
   const rarity=key==='nazar_beetle'?8:key==='ghost'?4:1;
   const entity=makeEntity(id,part,rarity),entry={key,id,name,part,rarity,entity,segments:[],children:[]};
   if(segmented.has(key)&&!part)for(let i=1;i<=4;i++){
    const segment=makeEntity(id,i,rarity);
    if(key==='leech')segment.snapshot.segment={rootId:entity.snapshot.entityId,rootGeneration:entity.snapshot.entityGeneration,index:i};
    entry.segments.push(segment);
   }
   if(['mecha_flower','normal_flower','player_flower','titan','ghost'].includes(key)){
    const count=key==='ghost'?8:5;
    entity.snapshot.primarySlots=Array.from({length:count},()=>({petalType:PETAL_IDS.basic,rarity,copies:[{state:0}]}));
    for(let i=0;i<count;i++)entry.children.push({entity:makeEntity(100+PETAL_IDS.basic,0,rarity),kind:'orbit',i,count});
   }
   if(['hornet','mecha_wasp','hel_wasp','wasp','scorpion'].includes(key))for(let i=0;i<(WASP_MISSILE_GEOMETRY[key]?.length||1);i++)entry.children.push({entity:makeEntity(98,0,rarity),kind:'mounted',i});
   if(['mantis','shell'].includes(key))for(let i=0;i<3;i++)entry.children.push({entity:makeEntity(98,0,rarity),kind:'volley',i});
   entries.push(entry);return entry;
  };
  for(const source of EXPANSION_MOBS)add(source.key,MOB_IDS[source.key],source.name);
  add('summoned_mummy',MOB_IDS.summoned_mummy);add('summoned_sandstorm',MOB_IDS.summoned_sandstorm);
  for(const key of [...segmented])add(key,MOB_IDS[key],`${pretty(key)} / Body`,1);
  add('firefly_larva',MOB_IDS.firefly_larva,'Firefly Larva / Body',1);
  add('firefly_larva',MOB_IDS.firefly_larva,'Firefly Larva / Tail',2);
  const newCount=entries.length;
  for(const [key,id]of Object.entries(MOB_IDS))if(id>0&&id<45&&key!=='gambler')add(key,id);
  entries.forEach((entry,i)=>entry.number=i+1);
  const pages=[entries.slice(0,newCount),entries.slice(newCount)];
  const laserEntity=makeEntity(MOB_IDS.mecha_crab);laserEntity.snapshot.runtimeValue=1300;
  const chains=[...EXPANSION_MOBS].flatMap(entry=>[mobRig(entry),...(segmented.has(entry.key)?[mobRig(entry,1)]:[])]);
  function phase(t){
   if(t<1.5)return {label:'待机 / 眼神',action:0,speed:0,blend:0,age:t,duration:0};
   if(t<3.4)return {label:'慢速移动',action:0,speed:25,blend:.35,age:t-1.5,duration:0};
   if(t<5.4)return {label:'快速移动',action:0,speed:150,blend:1,age:t-3.4,duration:0};
   if(t<6)return {label:'攻击蓄力',action:1,speed:20,blend:.2,age:t-5.4,duration:.6};
   if(t<6.9)return {label:'攻击 / 发射',action:2,speed:40,blend:.4,age:t-6,duration:.9};
   if(t<7.4)return {label:'攻击收势',action:3,speed:15,blend:.2,age:t-6.9,duration:.5};
   if(t<9)return {label:'防御',action:8,speed:20,blend:.25,age:t-7.4,duration:0};
   return {label:'特色动作 / 恢复 / 钻地',action:0,speed:25,blend:.35,age:t-9,duration:0};
  }
  function render(pageIndex,t,globalTime,debug=false){
   const p=phase(t),items=[];
   ctx.reset();ctx.fillStyle='#41664c';ctx.fillRect(0,0,width,height);ctx.fillStyle='#fff';ctx.textAlign='left';ctx.font='bold 27px "Microsoft YaHei",sans-serif';
   ctx.fillText(`FBT 生物动画审查 · ${pageIndex+1}/2 · ${pageIndex===0?'新增生物与体节':'原有生物'}`,24,37);
   ctx.font='19px "Microsoft YaHei",sans-serif';ctx.fillStyle='#d9f2d2';ctx.fillText(`${p.label}   ${t.toFixed(1)} / 12s`,24,69);
   ctx.textAlign='right';ctx.font='16px "Microsoft YaHei",sans-serif';ctx.fillText('当前客户端绘制 · 统一显示比例 · 名称下方为审查编号',width-24,35);
   pages[pageIndex].forEach((entry,n)=>{
    const col=n%8,row=Math.floor(n/8),x=20+col*220,y=94+row*196;
    ctx.fillStyle=(row+col)%2?'#5d8564':'#658c6b';ctx.fillRect(x+2,y+2,216,190);
    ctx.textAlign='center';ctx.fillStyle='#fff';ctx.font='bold 15px Arial,sans-serif';ctx.fillText(entry.name,x+110,y+22,208);
    ctx.font='13px Arial,sans-serif';ctx.fillStyle='#ddedda';ctx.fillText(`#${String(entry.number).padStart(2,'0')}  ID ${entry.id}${entry.part?' · Segment':''}${entry.rarity===8?' · S':entry.rarity===4?' · E':''}`,x+110,y+183);
    let action=p.action,age=p.age,duration=p.duration;
    if(t>=9){
     if(['desert_centipede','summoned_mummy'].includes(entry.key)){action=p.age<1?4:p.age<1.4?5:0;age=p.age<1?p.age:p.age<1.4?p.age-1:0;duration=action===4?1:action===5?.4:0;}
     if(entry.key==='hel_beetle'){action=6;age=p.age%1;duration=1;}
     if(entry.key==='nazar_beetle'){action=8;age=p.age%.5;duration=.5;}
     if(entry.key==='pharaoh_beetle'){action=p.age<1.5?9:7;age=p.age%1.5;duration=1.5;}
     if(entry.key==='starfish'){action=3;age=p.age;duration=3;}
     if(['mecha_crab','mecha_wasp','mantis'].includes(entry.key)){action=2;age=p.age%1.2;duration=1.2;}
    }
    const aim=.32*Math.sin(globalTime*.9),base={x:x+110,y:y+98};
    let angle=aim;
    const winding=action===1||action===2||action===3;
    const offset=['wasp','hornet'].includes(entry.key)?Math.PI:entry.key==='mecha_wasp'?Math.PI*.75:0;
    if(winding)angle+=offset*(action===1?Math.min(1,age/Math.max(.001,duration)):1);
    const recoil=winding&&action!==1&&['wasp','mecha_wasp','hel_wasp','hornet','mantis'].includes(entry.key)?Math.min(1,age/.3)*3.25:0;
    const fireBase={...base};base.x-=Math.cos(aim)*recoil;base.y-=Math.sin(aim)*recoil;
    const s=entry.entity.snapshot;
    s.flags=(entry.part<<4)|(action===2||action===1?1:action===8?2:0);s.angle=angle;s.hpPercent=entry.key==='starfish'&&t>=9?.4+.6*p.age/3:1;
    s.states=action===4?[{type:STATE_IDS.digging,rarity:1}]:[];
    s.presentation={action,variant:0,sequence:1+Math.floor(globalTime*10),elapsed:age,duration,aimAngle:aim};
    if(entry.key==='mecha_crab')s.runtimeValue=1300;
    entry.entity.renderAngle=angle;entry.entity.motionBlend=p.blend;
    entry.entity.snapshotVelocity={x:p.speed*Math.cos(angle),y:p.speed*Math.sin(angle)};entry.entity.snapshotMove=p.speed/fps;
    entry.entity.snapshotAt=globalTime;entry.entity.flowerFace=stepFlowerFace(entry.entity.flowerFace,{attacking:action===1||action===2,defending:action===8,lookX:Math.cos(globalTime),lookY:Math.sin(globalTime)},1/fps);
    const leechScale=entry.key==='leech'?.25:1;
    const actors=[],radius=entry.key==='digger'?38*30.917/40.834:entry.segments.length?(entry.key==='leech'?18*leechScale:20):entry.key==='leech'?25*leechScale:38;
    if(entry.segments.length){
     const poses=[{x:base.x+45*leechScale,y:base.y},...entry.segments.map((_,i)=>({x:base.x+(20-i*26)*leechScale,y:base.y+Math.sin(globalTime*1.4+i*.6)*10*leechScale}))];
     entry.segments.forEach((segment,i)=>{Object.assign(segment,{renderAngle:Math.atan2(poses[i].y-poses[i+1].y,poses[i].x-poses[i+1].x),motionBlend:p.blend,snapshotVelocity:entry.entity.snapshotVelocity});
      segment.snapshot.presentation={...s.presentation};segment.snapshot.flags=((i+1)<<4)|(s.flags&3);segment.snapshot.states=s.states;actors.unshift({entity:segment,pos:poses[i+1],radius:18*leechScale});});
     base.x+=45*leechScale;
    }
    actors.push({entity:entry.entity,pos:base,radius});
    for(const child of entry.children){
     const c=child.entity,circle=radius+(action===8?17:action===2?39:28);
     if(child.kind==='orbit'){
      const a=globalTime*1.4+child.i*Math.PI*2/child.count;
      c.snapshot.presentation={action:0,variant:0,sequence:1,elapsed:0,duration:0,aimAngle:0};c.renderAngle=a;
      actors.push({entity:c,pos:{x:base.x+Math.cos(a)*circle,y:base.y+Math.sin(a)*circle},radius:6});
     }else{
      const mount=WASP_MISSILE_GEOMETRY[entry.key]?.[child.i];
      if(mount){
       const shooting=action===2,launchAngle=entry.key==='hel_wasp'?angle+(child.i-2)*1.25*Math.PI/180:aim;
       const a=shooting?launchAngle:angle+mount.facingOffset;
       const flight=shooting?Math.max(0,age)*(entry.key==='wasp'?160:70):0;
       const dx=radius*(Math.cos(angle)*mount.offset[0]-Math.sin(angle)*mount.offset[1]);
       const dy=radius*(Math.sin(angle)*mount.offset[0]+Math.cos(angle)*mount.offset[1]);
       c.snapshot.flags=shooting?0:1024;c.snapshot.runtimeValue=child.i;
       c.snapshot.presentation={action:shooting?2:0,variant:entry.key==='scorpion'?1:entry.key==='mecha_wasp'?8:entry.key==='hel_wasp'?9:3,sequence:1,elapsed:age,duration:0,aimAngle:a};c.renderAngle=a;
       const item={entity:c,pos:{x:(shooting?fireBase.x:base.x)+dx+Math.cos(a)*flight,y:(shooting?fireBase.y:base.y)+dy+Math.sin(a)*flight},radius:radius*mount.radiusScale};
       if(entry.key==='scorpion'&&!shooting)actors.push(item);else actors.unshift(item);continue;
      }
      const shooting=action===2,kind=entry.key==='mecha_wasp'?4:entry.key==='mantis'?2:entry.key==='scorpion'?1:entry.key==='shell'?5:entry.key==='hornet'?0:3;
      if(child.kind==='volley'&&!shooting)continue;
      if(child.kind==='volley'&&age<child.i*.15)continue;
      const a=child.kind==='mounted'?(shooting?aim:angle+Math.PI):aim+(child.i-1)*.16;
      const flight=shooting?Math.max(0,(age-child.i*.15)%1.2)*60:0;
      c.snapshot.flags=child.kind==='mounted'&&!shooting?1024:0;c.snapshot.presentation={action:shooting?2:0,variant:kind,sequence:1,elapsed:age,duration:0,aimAngle:a};c.renderAngle=a;
      actors.unshift({entity:c,pos:{x:(shooting?fireBase.x:base.x)+Math.cos(a)*(radius+9+flight),y:(shooting?fireBase.y:base.y)+Math.sin(a)*(radius+9+flight)},radius:entry.key==='shell'?7:5});
     }
    }
    for(const actor of actors){actor.entity.renderPos={...actor.pos};actor.entity.snapshot.pos={...actor.pos};actor.entity.snapshot.radius=actor.radius;}
    items.push({clip:{x:x+3,y:y+30,w:214,h:137},actors});
   });
   if(pageIndex===1){
    const x=680,y=94+5*196;ctx.fillStyle='#5d8564';ctx.fillRect(x+2,y+2,1096,190);
    ctx.fillStyle='#fff';ctx.textAlign='center';ctx.font='bold 15px Arial,sans-serif';ctx.fillText('Mecha Crab / Full beam',x+550,y+22);
    laserEntity.renderAngle=0;laserEntity.motionBlend=p.blend;laserEntity.snapshot.presentation={action:p.action,variant:0,sequence:1,elapsed:p.age,duration:p.duration,aimAngle:0};
    items.push({clip:{x:x+3,y:y+30,w:1094,h:137},actors:[{entity:laserEntity,pos:{x:x+65,y:y+98},radius:22}]});
   }
   if(debug){
    const saved=[...entities.values()].map(e=>[e,e.snapshot]);
    try{
     for(const [e,s]of saved)e.snapshot=debugRenderSnapshot({...s,generation:BigInt('0x'+s.entityGeneration).toString(),renderTeam:s.team,
      segment:s.segment?{...s.segment,rootGeneration:BigInt('0x'+s.segment.rootGeneration).toString()}:undefined});
     withSpriteMotionScope(createSpriteMotionScope(),()=>game.__drawReview(ctx,items,entities,globalTime));
    }finally{for(const [e,s]of saved)e.snapshot=s;}
   }else game.__drawReview(ctx,items,entities,globalTime);
   ctx.setTransform(1,0,0,1,0,0);ctx.globalAlpha=1;ctx.globalCompositeOperation='source-over';ctx.filter='none';
   pages[pageIndex].forEach((entry,n)=>{const x=20+(n%8)*220,y=94+Math.floor(n/8)*196;
    ctx.textAlign='center';ctx.fillStyle='#ddedda';ctx.font='13px Arial,sans-serif';
    ctx.fillText(`#${String(entry.number).padStart(2,'0')}  ID ${entry.id}${entry.part?' · Segment':''}${entry.rarity===8?' · S':entry.rarity===4?' · E':''}`,x+110,y+183);
   });
   ctx.textAlign='left';ctx.fillStyle='#d9f2d2';ctx.font='14px "Microsoft YaHei",sans-serif';
   ctx.fillText('待机 → 慢速移动 → 快速移动 → 蓄力 / 攻击 → 防御 → 特色动作；没有对应动作的静态实体保持静态。',24,height-9);
   return canvas.toDataURL('image/png').split(',')[1];
  }
  window.__mobReview={render,pages,entities,chains,reset:()=>{game.__resetReview();for(const entry of entries)entry.entity.flowerFace=null;}};
  await document.fonts.ready;
  for(let round=0;round<3;round++){for(let p=0;p<2;p++)render(p,6.3,round*.1);await new Promise(r=>setTimeout(r,250));}
  await Promise.all(chains.map(r=>r.promise));
  const rigErrors=chains.filter(r=>r.error).map(r=>r.error);
  if(rigErrors.length)throw new Error(rigErrors.join('\n'));
  return pages.map(page=>page.map(({number,key,id,name,part,rarity})=>({number,key,id,name,part,rarity})));
 },{fps,width,height});
 await page.waitForTimeout(1200);
 assert.deepEqual(errors,[]);assert.deepEqual([...new Set(missing)],[]);
 await page.evaluate(()=>window.__mobReview.reset());
 await writeFile(resolve(output,'index.json'),JSON.stringify({fps,secondsPerPage:seconds,width,height,pages:index,excluded:['None','Gambler (unimplemented)']},null,2));
 console.log(`Ready: ${index.flat().length} review entries, ${index.length} pages.`);
 if(process.argv.includes('--verify-geometry')){
  const result=await page.evaluate(async()=>{
   const game=await import('/src/game.js');
   const {MOB_IDS}=await import('/src/generated_ids.js');
   const {drawRegisteredMob,mobRig}=await import('/src/entity_presentation.js');
   const {nativeMobPose}=await import('/src/native_mob_renderer.js');
   const {EXPANSION_MOBS}=await import('/src/expansion_content.js');
   const {leechHeadFacing}=await import('/src/leech_body.js');
   const canvas=document.createElement('canvas');canvas.width=1800;canvas.height=1000;const ctx=canvas.getContext('2d');
   ctx.fillStyle='#658c65';ctx.fillRect(0,0,1800,1000);
   const make=(id,type,pos,radius)=>({snapshot:{entityId:id,entityGeneration:'0000000000000001',entityType:type,pos,radius,
    hpPercent:.7,shieldPercent:0,flags:0,rarity:1,name:'',states:[],primarySlots:[],angle:0,
    presentation:{action:0,variant:0,sequence:1,elapsed:0,duration:0,aimAngle:0}},renderPos:pos,renderAngle:0,motionBlend:0,snapshotVelocity:{x:0,y:0},snapshotAt:0,hurtFlashAge:100});
   const entry=EXPANSION_MOBS.find(e=>e.key==='digger'),rig=mobRig(entry);await rig.promise;
   const gear=rig.parts.find(p=>p.motion==='gear');
   const angles=[0,2,8].map(action=>nativeMobPose(rig.definition,make(9000,MOB_IDS.digger,{x:0,y:0},60),{},
    {action,progress:.5,aimAngle:0},1).partAngle(gear));
   const diggerA=make(9001,MOB_IDS.digger,{x:300,y:250},60),diggerB=make(9002,MOB_IDS.digger,{x:750,y:250},60);
   drawRegisteredMob(ctx,diggerA,{pos:diggerA.renderPos,radius:60,time:0});drawRegisteredMob(ctx,diggerB,{pos:diggerB.renderPos,radius:60,time:1});
   const pixels=(x,y,w,h)=>[...ctx.getImageData(x,y,w,h).data];
   const innerSame=JSON.stringify(pixels(275,225,50,50))===JSON.stringify(pixels(725,225,50,50));
   const outerChanged=JSON.stringify(pixels(215,165,170,170))!==JSON.stringify(pixels(665,165,170,170));
   ctx.save();ctx.strokeStyle='#ffe575';ctx.lineWidth=1;for(const x of [300,750]){ctx.beginPath();ctx.arc(x,250,60,0,Math.PI*2);ctx.stroke();}ctx.restore();
   ctx.fillStyle='#fff';ctx.font='24px sans-serif';ctx.textAlign='center';ctx.fillText('Digger 静止：持续转齿，脸盘固定',525,100);
   ctx.fillText('细线为身体碰撞圈，锯齿在圈外',525,390);
   const head=make(9100,MOB_IDS.leech,{x:1350,y:250},65);
   drawRegisteredMob(ctx,head,{pos:head.renderPos,radius:65,time:1});
   const darkCount=(x,y,w,h)=>{const p=pixels(x,y,w,h);let n=0;for(let i=0;i<p.length;i+=4)if(p[i]<80&&p[i+1]<80&&p[i+2]<80)n++;return n;};
   const mouthRight=darkCount(1423,150,90,200),mouthLeft=darkCount(1170,150,90,200);
   ctx.fillStyle='#fff';ctx.fillText('口器朝前：原 SVG 路径矢量放大',1350,100);ctx.fillText('→',1540,255);
   const leechRig=mobRig(EXPANSION_MOBS.find(e=>e.key==='leech'));await leechRig.promise;
   const mouthVector=leechRig.parts.every(part=>part.vector?.every(v=>v.path instanceof Path2D));
   const chain=[],entities=new Map();
   for(let i=0;i<10;i++){
    const e=make(9200+i,MOB_IDS.leech,{x:650-i*15.3,y:650+Math.sin(i*.3)*3},9);
    if(i){e.snapshot.segment={rootId:9200,rootGeneration:'0000000000000001',index:i};e.snapshot.flags=16;}
    entities.set(e.snapshot.entityId,e);chain.unshift({entity:e,pos:e.renderPos,radius:9});
   }
   game.__drawReview(ctx,[{clip:{x:0,y:480,w:1000,h:450},actors:chain}],entities,1);
   ctx.fillStyle='#fff';ctx.fillText('水蛭缩小至原体型的 25%（按基础世界比例展示）',525,560);
   const fakeHead=make(9300,MOB_IDS.leech,{x:1000,y:650},40),fakeBody=make(9301,MOB_IDS.leech,{x:900,y:650},40);
   fakeBody.snapshot.segment={rootId:9300,rootGeneration:'0000000000000001',index:1};
   const facing=leechHeadFacing(fakeHead,{members:[fakeHead,fakeBody]});
   const framePixels=[];
   for(const [i,entity]of [fakeHead,fakeBody].entries()){
    const f=document.createElement('canvas');f.width=300;f.height=220;const fc=f.getContext('2d');
    game.__reviewMobFrame(fc,entity.snapshot,{x:150,y:70},40);
    const data=fc.getImageData(0,0,300,220).data;let count=0;for(let j=3;j<data.length;j+=4)if(data[j])count++;
    framePixels.push(count);ctx.drawImage(f,1000+i*350,600);
   }
   ctx.fillStyle='#fff';ctx.fillText('仅头部显示血条',1150,560);ctx.fillText('体节无血条／名称',1500,560);
   return {png:canvas.toDataURL('image/png').split(',')[1],angles,innerSame,outerChanged,mouthRight,mouthLeft,mouthVector,facing,framePixels,bodyRadius:rig.definition.bodyRadius};
  });
  await writeFile(resolve(output,'geometry-review.png'),Buffer.from(result.png,'base64'));delete result.png;
  assert(result.innerSame&&result.outerChanged);assert(result.angles.every(a=>Math.abs(a-2.2)<1e-8));
  assert(result.mouthVector&&result.mouthRight>0&&result.mouthLeft===0);assert.equal(result.facing,0);
  assert(result.framePixels[0]>0&&result.framePixels[1]===0);assert.equal(result.bodyRadius,30.917);
  await writeFile(resolve(output,'geometry-verification.json'),JSON.stringify(result,null,2));
  console.log('PASS continuously spinning Digger/body collider, sharp forward Leech mouth, head-only health frame',JSON.stringify(result));
 }else if(process.argv.includes('--verify-emergence')){
  const result=await page.evaluate(async()=>{
   const game=await import('/src/game.js');
   const {MOB_IDS,STATE_IDS}=await import('/src/generated_ids.js');
   const {prepareBeetleSprites}=await import('/src/beetle_sprite.js');await prepareBeetleSprites();
   const sheet=document.getElementById('reviewCanvas'),ctx=sheet.getContext('2d');
   ctx.fillStyle='#41664c';ctx.fillRect(0,0,sheet.width,sheet.height);
   const results=[];
   for(const [column,seconds,digging]of [[0,0,true],[1,.95,true],[2,1.05,false]]){
    const canvas=document.createElement('canvas');canvas.width=canvas.height=240;
    const off=canvas.getContext('2d');
    const entity={snapshot:{entityId:7001,entityGeneration:'1',entityType:MOB_IDS.bandage_beetle,rarity:1,
     pos:{x:0,y:0},radius:60,flags:0,hpPercent:1,name:'',states:digging?[{type:STATE_IDS.digging,value:255}]:[],
     presentation:{action:digging?4:5,variant:0,sequence:1,elapsed:digging?seconds:.3,duration:digging?1:.3,aimAngle:0}},
     renderPos:{x:0,y:0},renderAngle:0,motionBlend:0,snapshotVelocity:{x:0,y:0},snapshotAt:seconds};
    game.__resetReview();
    game.__drawReview(off,[{clip:{x:0,y:0,w:240,h:240},actors:[{entity,pos:{x:120,y:120},radius:60}]}],new Map([[7001,entity]]),seconds);
    const pixels=off.getImageData(75,75,90,90).data;
    let visible=0,colored=0;
    for(let i=0;i<pixels.length;i+=4)if(pixels[i+3]>0){visible++;if(pixels[i]||pixels[i+1]||pixels[i+2])colored++;}
    results.push({seconds,digging,visible,colored});
    ctx.fillStyle='#fff';ctx.font='24px sans-serif';ctx.fillText(`${seconds}s: ${digging?'underground':'emerged'}`,30+column*300,50);
    ctx.drawImage(canvas,30+column*300,70);
   }
   return results;
  });
  assert(result.every(frame=>frame.visible>0));
  assert(result.filter(frame=>frame.digging).every(frame=>frame.colored===0),JSON.stringify(result));
  assert(result.find(frame=>!frame.digging).colored>0,JSON.stringify(result));
  await page.screenshot({path:resolve(output,'pharaoh-emergence.png')});
  await writeFile(resolve(output,'pharaoh-emergence-verification.json'),JSON.stringify(result,null,2));
  console.log('PASS real legacy Bandage Beetle remains black underground until emergence',JSON.stringify(result));
 }else if(process.argv.includes('--verify-consistency')){
  for(let p=0;p<2;p++){
   const images=await page.evaluate(p=>{
    window.__mobReview.reset();const normal=window.__mobReview.render(p,6.3,6.3);
    window.__mobReview.reset();const debug=window.__mobReview.render(p,6.3,6.3,true);return [normal,debug];
   },p);
   assert.equal(images[0],images[1],`page ${p+1}: normalized Dev and normal gameplay rendering must match pixel-for-pixel`);
  }
  console.log('PASS 89 entries: Dev visual snapshot and normal gameplay rendering are pixel-identical.');
 }else if(process.argv.includes('--proof')){
  for(let p=0;p<2;p++){
   const png=await page.evaluate(({p})=>window.__mobReview.render(p,6.3,6.3),{p});
   await writeFile(resolve(output,`page-${p+1}.png`),Buffer.from(png,'base64'));
  }
 }else{
  const count=index.length*fps*seconds;
  for(let frame=0;frame<count;frame++){
   const pageIndex=Math.floor(frame/(fps*seconds)),t=(frame%(fps*seconds))/fps;
   const png=await page.evaluate(({pageIndex,t,time})=>window.__mobReview.render(pageIndex,t,time),{pageIndex,t,time:frame/fps});
   await writeFile(resolve(frames,`frame-${String(frame).padStart(4,'0')}.png`),Buffer.from(png,'base64'));
   if(frame%(fps*2)===0)console.log(`Frame ${frame}/${count}`);
  }
  assert.deepEqual(errors,[]);
  console.log('Encoding GIF...');
  await promisify(execFile)('ffmpeg',['-hide_banner','-loglevel','error','-y','-framerate',String(fps),'-i',resolve(frames,'frame-%04d.png'),
   '-filter_complex','split[a][b];[a]palettegen=stats_mode=full:reserve_transparent=0[p];[b][p]paletteuse=dither=none:diff_mode=rectangle',
   '-loop','0',resolve(output,'all-mob-animations.gif')],{maxBuffer:1024*1024,windowsHide:true});
  await promisify(execFile)('ffmpeg',['-hide_banner','-loglevel','error','-y','-framerate',String(fps),'-i',resolve(frames,'frame-%04d.png'),
   '-c:v','libx264','-crf','18','-preset','fast','-pix_fmt','yuv420p','-movflags','+faststart',resolve(output,'all-mob-animations.mp4')],{maxBuffer:1024*1024,windowsHide:true});
  console.log(`GIF ready: ${(await stat(resolve(output,'all-mob-animations.gif'))).size} bytes`);
 }
}finally{await browser.close();}
