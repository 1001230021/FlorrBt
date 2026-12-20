import assert from 'node:assert/strict';
import {readFile,writeFile,mkdir} from 'node:fs/promises';
import {resolve,extname,sep} from 'node:path';
import {fileURLToPath} from 'node:url';
import {chromium} from '../build/render-qa/node_modules/playwright-core/index.mjs';
import {prepareLeechChains,leechBodyCurve,leechHeadFacing} from '../web/src/leech_body.js';
import {MOB_IDS} from '../web/src/generated_ids.js';
import {parseServerMessage,ServerType,FULL_SNAPSHOT_BASE_ID} from '../web/src/protocol.js';

const entity=(id,generation,index=0,rootId=1,rootGeneration='0000000000000001')=>({snapshot:{entityId:id,entityGeneration:generation,entityType:MOB_IDS.leech,
  pos:{x:index*40,y:0},radius:20,flags:index?16:0,...(index?{segment:{rootId,rootGeneration,index}}:{})}});
{
 const a=entity(1,'0000000000000001'),b=entity(2,'b',1),c=entity(3,'c',2),other=entity(10,'other'),foreign=entity(11,'d',1,10,'other');
 const all=new Map([a,b,c,other,foreign].map(e=>[e.snapshot.entityId,e]));
 const groups=prepareLeechChains(all,[b,c,foreign]);assert.equal(groups.get(b),groups.get(c));assert.notEqual(groups.get(b),groups.get(foreign));
 assert.equal(groups.get(b).representative,c);assert.equal(groups.get(b).members[0],a);
 assert.equal(groups.get(b).detached,false);
 b.snapshot.pallid={plane:0,phase:0,detachment:.75};
 const detached=prepareLeechChains(all,[a,b,c]).get(b);
 assert.equal(detached.detached,true,'a nonrepresentative member activates per-entity body rendering');
 assert.equal(detached.localCurves.get(a).length,1);
 assert.equal(detached.localCurves.get(b).length,2);
 assert.equal(detached.localCurves.get(c).length,1);
 const firstHalf=detached.localCurves.get(a)[0],secondHalf=detached.localCurves.get(b)[0];
 assert.deepEqual(firstHalf.b,secondHalf.a,'adjacent local body parts share the exact split point');
 const original=leechBodyCurve([a.snapshot.pos,b.snapshot.pos,c.snapshot.pos])[0];
 const at=(curve,t)=>({x:(1-t)**3*curve.a.x+3*(1-t)**2*t*curve.c1.x+3*(1-t)*t*t*curve.c2.x+t**3*curve.b.x,
  y:(1-t)**3*curve.a.y+3*(1-t)**2*t*curve.c1.y+3*(1-t)*t*t*curve.c2.y+t**3*curve.b.y});
 for(const t of [0,.25,.5,.75,1])for(const [half,offset]of [[firstHalf,0],[secondHalf,.5]]){
  const local=at(half,t),whole=at(original,offset+t/2);
  assert(Math.hypot(local.x-whole.x,local.y-whole.y)<1e-9,'subdivision preserves the complete chain curve');
 }
 delete b.snapshot.pallid;
 c.dying=true;c.snapshot.flags|=4;
 assert.equal(prepareLeechChains(all,[b,c]).get(c).members.length,3);
 all.delete(2);const gap=prepareLeechChains(all,[a,c]);assert.notEqual(gap.get(a),gap.get(c));
 a.snapshot.entityGeneration='reused';const reused=prepareLeechChains(all,[a,c]);assert.notEqual(reused.get(a),reused.get(c));
 const p=[{x:0,y:0},{x:10,y:0},{x:10,y:70},{x:100,y:100}];
 const curves=leechBodyCurve(p);assert.equal(curves.length,3);assert.deepEqual(curves[0].b,curves[1].a);
 assert(curves.every(c=>[c.a,c.b,c.c1,c.c2].every(p=>Number.isFinite(p.x)&&Number.isFinite(p.y))));
 const head=entity(20,'head'),body=entity(21,'body',1,20,'head');
 head.renderAngle=Math.PI/2;head.snapshot.angle=.2;
 const neck={members:[head,body]};
 assert.equal(leechHeadFacing(head,neck),Math.PI/2,'口器不能被第二节的方向覆盖');
 assert.equal(leechHeadFacing(head,neck,-2.8),-2.8,'吸血朝向独立于移动方向');
 head.renderAngle=NaN;assert.equal(leechHeadFacing(head,neck),.2);
 delete head.snapshot.angle;assert.equal(leechHeadFacing(head,neck),Math.PI);
}
// format 6 的字节边界和 64 位根实体代数不能丢精度。
for(const runtime of [false,true]){
 const bytes=[];const u8=x=>bytes.push(x&255),u16=x=>{u8(x);u8(x>>>8);},u32=x=>{u16(x);u16(x>>>16);};
 const f32=x=>{const a=new Uint8Array(4);new DataView(a.buffer).setFloat32(0,x,true);bytes.push(...a);};
 u8(ServerType.Snapshot);u32(1);u32(FULL_SNAPSHOT_BASE_ID);u32(1);u32(0);u32(1);u32(32000);u16(1);u16(0);
 u8(6);u32(3);u32(1);u32(0);u8(MOB_IDS.leech);u8(2);u32(0);u32(0);u16(20);u8(255);u8(0);u16(16);u16(0);u8(1);
 u8(0);u8(0);u8(0);u8(0);u8(0);u8(0);u16(0);u16(0);u16(0);u16(0);
 u8(runtime?1:0);if(runtime)f32(12.5);u32(1);u32(0x76543210);u32(0xfedcba98);u16(9);
 for(let i=0;i<6;i++)u8(i);
 const parsed=parseServerMessage(Uint8Array.from(bytes));assert.equal(parsed.type,ServerType.Snapshot);
 assert.deepEqual(parsed.entities[0].segment,{rootId:1,rootGeneration:'fedcba9876543210',index:9});
 assert.equal(parsed.entities[0].runtimeValue,runtime?12.5:undefined);assert.equal(parsed.windSpeed,5);
 for(let i=1;i<bytes.length;i++)assert.notEqual(parseServerMessage(Uint8Array.from(bytes.slice(0,i))).type,ServerType.Snapshot);
}
const webRoot=fileURLToPath(new URL('../web',import.meta.url)),out=fileURLToPath(new URL('../artifacts/leech-wasp-review',import.meta.url));
await mkdir(out,{recursive:true});const errors=[];
const browser=await chromium.launch({headless:true,executablePath:process.env.FLORRBT_BROWSER_EXECUTABLE||'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe'});
try{
 const page=await browser.newPage({viewport:{width:1100,height:1900},deviceScaleFactor:1});page.on('pageerror',e=>errors.push(String(e)));
 await page.route('**/*',async route=>{
  const url=new URL(route.request().url());if(url.hostname!=='leech-wasp.local')return route.abort();
  if(url.pathname==='/qa/reference.js')return route.fulfill({contentType:'application/javascript',body:await readFile(new URL('./fixtures/svg_reference_helpers.js',import.meta.url))});
  if(url.pathname==='/')return route.fulfill({contentType:'text/html',body:'<!doctype html><meta charset="utf-8"><body style="margin:0;background:#658c65"><canvas id="game" hidden></canvas></body>'});
  const path=resolve(webRoot,'.'+decodeURIComponent(url.pathname));if(!path.startsWith(webRoot+sep))return route.abort();
  try{return route.fulfill({body:await readFile(path),contentType:({'.js':'application/javascript','.svg':'image/svg+xml'})[extname(path)]||'text/plain'});}catch{return route.fulfill({status:404,body:'missing'});}
 });
 await page.goto('http://leech-wasp.local/');
 const result=await page.evaluate(async()=>{
  const {EXPANSION_MOBS}=await import('/src/expansion_content.js');const {MOB_IDS}=await import('/src/generated_ids.js');
  const {drawRegisteredMob,drawRegisteredProjectile,mobRig}=await import('/src/entity_presentation.js');
  const {cleanNativeMobSvg,loadReferenceImage}=await import('/qa/reference.js');const {prepareLeechChains}=await import('/src/leech_body.js');
  const {WASP_MISSILE_GEOMETRY}=await import('/src/wasp_missile_geometry.js');
  const canvas=document.createElement('canvas');canvas.id='comparison';canvas.width=1100;canvas.height=1900;document.body.append(canvas);const ctx=canvas.getContext('2d');
  const make=(id,type,pos,radius,angle=0)=>({snapshot:{entityId:id,entityGeneration:'0000000000000001',entityType:type,pos,radius,flags:0,rarity:1,states:[],presentation:{action:0,sequence:1,variant:0}},renderPos:pos,renderAngle:angle,motionBlend:0});
  const references=[];
  for(const [key,mounts] of Object.entries(WASP_MISSILE_GEOMETRY)){
   const entry=EXPANSION_MOBS.find(e=>e.key===key);await mobRig(entry).promise;
   const original=await loadReferenceImage(entry.asset,cleanNativeMobSvg);
   references.push({entry,mounts,original});
  }
  const leech=EXPANSION_MOBS.find(e=>e.key==='leech');await mobRig(leech).promise;
  const desert=EXPANSION_MOBS.find(e=>e.key==='desert_centipede');await mobRig(desert).promise;
  const compare=[];
  for(const [row,{entry,mounts,original}] of references.entries()){
   const y=30+row*300,scale=2.4,body=mobRig(entry).definition;
   ctx.fillStyle='#fff';ctx.font='20px sans-serif';ctx.fillText(`${entry.name}: original SVG / assembled entities / fired`,20,y);
   ctx.drawImage(original,10,y+10,264,264);
   for(const [column,fired]of [[1,false],[2,true]]){
    const offset={x:10+column*350,y:y+10},angle=body.facing;
    for(const m of mounts){const shot=make(100+m.slot,98,{x:offset.x+m.anchor[0]*scale+(fired?25:0),y:offset.y+m.anchor[1]*scale},m.radius*scale,fired?0:m.sourceAngle);
     shot.snapshot.presentation.variant=entry.key==='scorpion'?1:entry.key==='hel_wasp'?9:entry.key==='wasp'?3:8;shot.snapshot.runtimeValue=m.slot;
     drawRegisteredProjectile(ctx,shot.snapshot,shot.renderPos,shot.snapshot.radius,shot.renderAngle);}
    const e=make(row+1,MOB_IDS[entry.key],{x:offset.x+body.anchor[0]*scale,y:offset.y+body.anchor[1]*scale},body.bodyRadius*scale,angle);
    drawRegisteredMob(ctx,e,{pos:e.renderPos,radius:e.snapshot.radius,time:0,inert:true});
    if(entry.key==='scorpion'&&!fired)for(const m of mounts){const snap={entityType:98,rarity:1,presentation:{variant:1}};
      drawRegisteredProjectile(ctx,snap,{x:offset.x+m.anchor[0]*scale,y:offset.y+m.anchor[1]*scale},m.radius*scale,m.sourceAngle);}
   }
   const a=ctx.getImageData(10,y+10,264,264).data,b=ctx.getImageData(360,y+10,264,264).data;
   let square=0;for(let i=0;i<a.length;i++)square+=(a[i]-b[i])**2;compare.push({key:entry.key,rmse:Math.sqrt(square/a.length)});
  }
  const all=new Map(),actors=[];
  for(let index=0;index<10;index++){
   const pos={x:950-index*90,y:1350+Math.sin(index*.65)*58};const e=make(200+index,MOB_IDS.leech,pos,24);
   if(index){e.snapshot.flags=16;e.snapshot.segment={rootId:200,rootGeneration:'0000000000000001',index};}
   else e.renderAngle=Math.atan2(pos.y-(1350+Math.sin(.65)*58),90);
   all.set(e.snapshot.entityId,e);actors.unshift(e);
  }
  const chains=prepareLeechChains(all,actors),paintOrder=[];
  const originalDraw=ctx.drawImage.bind(ctx),originalStroke=ctx.stroke.bind(ctx);
  ctx.drawImage=(...args)=>{paintOrder.push('image');originalDraw(...args);};
  ctx.stroke=(...args)=>{paintOrder.push(ctx.lineWidth<=3?'mouth':'body');originalStroke(...args);};
  for(const e of actors)drawRegisteredMob(ctx,e,{pos:e.renderPos,radius:24,time:1,leechChain:chains.get(e)});
  ctx.drawImage=originalDraw;ctx.stroke=originalStroke;
  const mouthUnderBody=paintOrder.includes('mouth')&&paintOrder.lastIndexOf('mouth')<paintOrder.indexOf('body');
  ctx.fillStyle='#fff';ctx.fillText('Leech: one continuous, stretched body following ten authoritative nodes',20,1270);
  const digging=make(500,MOB_IDS.desert_centipede,{x:150,y:1540},38);digging.snapshot.presentation={action:4,sequence:1,variant:0};
  drawRegisteredMob(ctx,digging,{pos:digging.renderPos,radius:38,time:1});
  const pixel=[...ctx.getImageData(150,1540,1,1).data];
  ctx.fillStyle='#fff';ctx.fillText('#04 digging: black',220,1545);
  const neckRotations=[];
  ctx.fillStyle='#fff';ctx.fillText('Leech: same body positions, independently turning head',20,1640);
  for(let column=0;column<2;column++){
   const members=[],all=new Map(),rotations=[];
   for(let index=0;index<3;index++){
    const e=make(600+column*10+index,MOB_IDS.leech,{x:380+column*550-index*100,y:1750},24);
    if(index){e.snapshot.flags=16;e.snapshot.segment={rootId:600+column*10,rootGeneration:'0000000000000001',index};}
    else e.snapshot.presentation={action:10,sequence:2,variant:0,aimAngle:column*Math.PI/2};
    members.unshift(e);all.set(e.snapshot.entityId,e);
   }
   const chains=prepareLeechChains(all,members),rotate=ctx.rotate.bind(ctx);
   ctx.rotate=angle=>{rotations.push(angle);rotate(angle);};
   for(const e of members)drawRegisteredMob(ctx,e,{pos:e.renderPos,radius:24,time:0,leechChain:chains.get(e)});
   ctx.rotate=rotate;neckRotations.push(rotations[0]);
   ctx.fillStyle='#fff';ctx.fillText(column?'head turns down, body stays':'head faces right',140+column*550,1840);
  }
  const bodyA=ctx.getImageData(160,1720,80,60).data,bodyB=ctx.getImageData(710,1720,80,60).data;
  const neckBodyIdentical=bodyA.every((value,i)=>value===bodyB[i]);
  const headA=ctx.getImageData(330,1700,100,100).data,headB=ctx.getImageData(880,1700,100,100).data;
  let headChanged=0;for(let i=0;i<headA.length;i++)if(headA[i]!==headB[i])headChanged++;
  const solo=document.createElement('canvas').getContext('2d'),soloRotations=[],soloRotate=solo.rotate.bind(solo);
  solo.rotate=angle=>{soloRotations.push(angle);soloRotate(angle);};
  const isolated=make(800,MOB_IDS.leech,{x:100,y:100},24);
  isolated.snapshot.presentation={action:10,sequence:2,variant:0,aimAngle:Math.PI/2};
  drawRegisteredMob(solo,isolated,{pos:isolated.renderPos,radius:24,time:0});
  const localMembers=Array.from({length:3},(_,index)=>{
   const e=make(900+index,MOB_IDS.leech,{x:100+index*80,y:100},24);
   if(index){e.snapshot.flags=16;e.snapshot.segment={rootId:900,rootGeneration:'0000000000000001',index};}
   return e;
  });
  localMembers[0].snapshot.pallid={plane:0,phase:1,detachment:.75};
  const localChains=prepareLeechChains(new Map(localMembers.map(e=>[e.snapshot.entityId,e])),localMembers);
  const localBodyPixels=localMembers.map(e=>{
   const target=document.createElement('canvas');target.width=400;target.height=200;const layer=target.getContext('2d');
   drawRegisteredMob(layer,e,{pos:e.renderPos,radius:24,time:0,leechChain:localChains.get(e)});
   const data=layer.getImageData(0,0,400,200).data;let pixels=0;
   for(let i=3;i<data.length;i+=4)if(data[i])pixels++;
   return pixels;
  });
  return {compare,diggingPixel:pixel,mouthUnderBody,neckRotations,neckBodyIdentical,headChanged,localBodyPixels,soloRotation:soloRotations[0],rigErrors:references.map(r=>mobRig(r.entry).error).filter(Boolean)};
 });
 assert.deepEqual(errors,[]);assert.deepEqual(result.rigErrors,[]);assert.deepEqual(result.diggingPixel,[0,0,0,255]);
 assert(result.compare.every(c=>c.rmse<12),JSON.stringify(result.compare));
 assert.equal(result.mouthUnderBody,true);
 assert.ok(Math.abs(result.neckRotations[1]-result.neckRotations[0]-Math.PI/2)<1e-8);
 assert.equal(result.neckBodyIdentical,true);assert.ok(result.headChanged>100);
 assert.equal(result.soloRotation,result.neckRotations[1]);
 assert(result.localBodyPixels.every(pixels=>pixels>100),'every detached chain member produces its own visible body contribution');
 await page.screenshot({path:resolve(out,'comparison.png')});await writeFile(resolve(out,'verification.json'),JSON.stringify(result,null,2));
 await page.screenshot({path:resolve(out,'head-turn.png'),clip:{x:0,y:1600,width:1100,height:300}});
 console.log('PASS leech ownership/gaps/incarnation, format 6/truncation, native SVG mount reconstruction, black digging',JSON.stringify(result));
}finally{await browser.close();}
