import assert from 'node:assert/strict';
import { nativeRigDefinition } from '../web/src/native_mob_rigs.js';
import { readFileSync } from 'node:fs';
import { createHash } from 'node:crypto';
import { PETAL_IDS, MOB_IDS } from '../web/src/generated_ids.js';
import { EXPANSION_MOBS, EXPANSION_PETALS, EXPANSION_MOB_PARTS } from '../web/src/expansion_content.js';
import { expansionPetalStats, expansionBaseCopies, nazarGuardSeconds } from '../web/src/expansion_petal_info.js';
import { cactusNativeGeometry, CACTUS_SPINE_SIZE_MULTIPLIER } from '../web/src/cactus_renderer.js';
import { parseServerMessage, ServerType, FULL_SNAPSHOT_BASE_ID, isPetalEntity, petalTypeFromEntity } from '../web/src/protocol.js';

// Minimal browser boundary. The actual production registry and renderer execute.
const commands=[];
globalThis.Path2D=class { constructor(d) { this.d=d; } addPath(){} rect(){} moveTo(){} quadraticCurveTo(){} closePath(){} };
globalThis.DOMMatrix=class {a=1;b=0;c=0;d=1;e=0;f=0;isIdentity=true; multiply(){return this;}};
const ctx=new Proxy({globalAlpha:1,canvas:{width:1200,height:900},getTransform:()=>new DOMMatrix()}, {get:(o,k)=>k in o?o[k]:(...args)=>commands.push([k,...args])});
globalThis.document={getElementById:()=>({getContext:()=>ctx}),createElement:()=>({width:0,height:0,
  getContext:()=>new Proxy({globalAlpha:1,getTransform:()=>new DOMMatrix(),createRadialGradient:()=>({addColorStop(){}})},{get:(o,k)=>k in o?o[k]:()=>{}})}),baseURI:'http://localhost/'};
globalThis.fetch=async()=>{throw new Error('Expansion textures must draw without network access');};
const {mobPresentations,petalPresentations,cactusGeometry,PresentationScene,snapshotPresentation,
  drawRegisteredMob,drawRegisteredPetal,drawRegisteredProjectile,drawTombRemnants,tombRemnantAppearance,drawCutterGear,expansionPetalAsset,presentationImage}=await import('../web/src/entity_presentation.js');
const {buildPetalInfo,formatPetalStat}=await import('../web/src/petal_info.js');
const {clientRuntimeConfig}=await import('../web/src/client_config.js');
const {beginEntityExit,getEntityAppearance}=await import('../web/src/entity_motion.js');

assert.equal(mobPresentations.size,37);assert.equal(petalPresentations.size,48);
for(const reserved of [64,65,66,67,68,69,80])assert.ok(!mobPresentations.has(reserved),'mod proxy hole is not a native mob');
assert.equal(MOB_IDS.ghost,88);assert.equal(PETAL_IDS.champion_crown,128);
assert.ok(isPetalEntity(228));assert.equal(petalTypeFromEntity(228),128);
for(const entry of [...EXPANSION_MOBS,...EXPANSION_MOB_PARTS,...EXPANSION_PETALS]) {
  const svg=readFileSync(new URL('../web/'+entry.asset.replace('./',''),import.meta.url),'utf8');
  assert.match(svg,/<svg\b/);assert.doesNotMatch(svg,/<script|<foreignObject|\.gif/i);
}
const source=JSON.parse(readFileSync(new URL('../web/assets/expansion/sources.json',import.meta.url)));
assert.deepEqual(source.unavailable,[]);
assert.equal(source.files.length,92);
for(const f of source.files) {
  const data=readFileSync(new URL('../web/'+f.asset.replace('./',''),import.meta.url));
  assert.equal(createHash('sha256').update(data).digest('hex'),f.sha256,f.asset);
}
assert.match(expansionPetalAsset(PETAL_IDS.fragment,10),/mjolnir\.svg$/);
assert.equal(expansionPetalAsset(PETAL_IDS.fragment,9),'');
assert.match(readFileSync(new URL('../web/assets/sandstorm.svg',import.meta.url),'utf8'),/#d5c7a6/);

// Every rarity increases body size and spike count, while spike world dimensions
// remain constant. Tests the geometry consumed by the live cactus renderer.
let previous=0;
for(const radius of [36,54,81,121,182,273,410,615,923]) {
  const shape=cactusGeometry(radius);assert.ok(shape.spikes.length>previous);previous=shape.spikes.length;
  assert.ok(shape.spikes.every(s=>Math.abs(s.length-cactusNativeGeometry.spines[s.sourceIndex].length*cactusNativeGeometry.sourceToWorld*CACTUS_SPINE_SIZE_MULTIPLIER)<1e-8 &&
    Math.abs(s.width-cactusNativeGeometry.spines[s.sourceIndex].width*cactusNativeGeometry.sourceToWorld*CACTUS_SPINE_SIZE_MULTIPLIER)<1e-8));
}
const scene=new PresentationScene();
const actor={snapshot:{entityId:42,entityGeneration:'1',entityType:MOB_IDS.tomb,flags:0,hpPercent:1,pos:{x:100,y:100},radius:30}};
scene.observe(actor,actor.snapshot,1);assert.equal(scene.remnants.size,0,'live/visibility loss cannot create a tomb');
drawTombRemnants(ctx,p=>p,r=>r,new Map(),scene,1.5);
assert.equal(scene.remnants.size,0,'visibility removal alone leaves no remnant');
scene.observe(actor,{...actor.snapshot,flags:4,hpPercent:0},2);assert.equal(scene.remnants.size,1);
const remnant=[...scene.remnants.values()][0];
const fade=clientRuntimeConfig.deathFadeDuration;
assert.equal(remnant.duration,fade);assert.equal(remnant.expiresAt,2+fade);
const nativeExit={};beginEntityExit(nativeExit,2,{mob:true,defeated:true});
const first=scene.observe(actor,{...actor.snapshot,flags:4,hpPercent:0},2+fade*.1);
assert.equal([...scene.remnants.values()][0],remnant,'repeated death snapshots preserve the original deadline');
for(const progress of [0,.25,.5,.75,1]){
  nativeExit.visualMotion.age=fade*progress;
  const expected=getEntityAppearance(nativeExit), actual=tombRemnantAppearance(remnant,2+fade*progress);
  assert.ok(Math.abs(actual.alpha-expected.alpha*.48)<1e-10,'same fade curve as existing mob death');
  assert.ok(Math.abs(actual.scale-expected.scale)<1e-10);
}
const second=scene.observe(actor,{...actor.snapshot,entityGeneration:'2'},2+fade*.2);
assert.notEqual(first,second);assert.equal(second.bornAt,2+fade*.2);
drawTombRemnants(ctx,p=>p,r=>r,new Map(),scene,2+fade*.5);
assert.equal(scene.remnants.size,1,'same ID with a new generation does not cancel the old fade');
drawTombRemnants(ctx,()=>({x:-9999,y:-9999}),r=>r,new Map(),scene,2+fade);
assert.equal(scene.remnants.size,0,'expired offscreen remnants are deleted without a scene reset');
const repeatedScene=new PresentationScene(), repeatedActor={...actor};
repeatedScene.observe(repeatedActor,{...actor.snapshot,flags:4,hpPercent:0},5);
repeatedScene.observe(repeatedActor,{...actor.snapshot,flags:4,hpPercent:0},5+fade+1);
assert.equal(repeatedScene.remnants.size,0,'repeated dead snapshots do not resurrect expired remnants');
scene.observe(actor,{...actor.snapshot,entityGeneration:'2',flags:4,hpPercent:0},6);
assert.equal(scene.remnants.size,1);scene.reset();assert.equal(scene.remnants.size,0);
drawRegisteredMob(ctx,{snapshot:{...actor.snapshot,flags:4,hpPercent:0}},{pos:{x:0,y:0},radius:25,time:1,scene});
assert.equal(scene.remnants.size,0,'visual-only renders cannot manufacture a Tomb death');
const windup={angle:1,presentation:{action:1,variant:2,sequence:65535,elapsed:.4,duration:.8,aimAngle:-2}};
assert.equal(snapshotPresentation(windup).progress,.5);
assert.deepEqual(snapshotPresentation(windup),snapshotPresentation(windup),'render calls do not advance server time');
assert.equal(snapshotPresentation({...windup,presentation:{...windup.presentation,action:0,sequence:1}}).action,0,'Idle stops even with retained sequence');
assert.equal(snapshotPresentation({flags:1<<12}).action,1);assert.equal(snapshotPresentation({flags:1}).action,2);

for(const [id,entry] of mobPresentations) {
  const entity={snapshot:{entityId:id,entityType:id,entityGeneration:'1',pos:{x:100,y:100},radius:30,hpPercent:1,flags:0},snapshotAt:0,motionBlend:.8};
  assert.ok(drawRegisteredMob(ctx,entity,{pos:{x:100,y:100},radius:30,time:1,scene}),entry.name);
}
for(const [id,entry] of petalPresentations) assert.ok(drawRegisteredPetal(ctx,id,1,{pos:{x:0,y:0},radius:5,time:1}),entry.name);
for(let kind=0;kind<=6;kind++)assert.ok(drawRegisteredProjectile(ctx,{entityType:98,presentation:{action:2,variant:kind}},{x:0,y:0},5,0));
assert.equal(drawRegisteredProjectile(ctx,{entityType:98},{x:0,y:0},5,0),false,'legacy missiles retain their renderer');
const before=commands.length;drawCutterGear(ctx,{x:0,y:0},25,1);const a=commands.slice(before).find(c=>c[0]==='rotate')[1];
const before2=commands.length;drawCutterGear(ctx,{x:0,y:0},25,2);const b=commands.slice(before2).find(c=>c[0]==='rotate')[1];assert.notEqual(a,b);
for(const rarity of [1,6,7,8,9,10,11,12]) {
  const s=expansionPetalStats(PETAL_IDS.blood_stinger,rarity);
  assert.equal(s.damage,100*3**(s.level-1));assert.equal(s.selfDamage,5*3**(s.level-1)/s.copies);
  assert.equal(expansionPetalStats(PETAL_IDS.fang,rarity).health,1);
  assert.equal(expansionPetalStats(PETAL_IDS.lotus,rarity).damage,0);
  assert.equal(expansionPetalStats(PETAL_IDS.lotus,rarity).health,0);
}
assert.equal(expansionBaseCopies(PETAL_IDS.blood_stinger,7),5);
assert.equal(expansionPetalStats(PETAL_IDS.salt,1).nonStack,true);
assert.deepEqual([7,8,9,10,11,12].map(nazarGuardSeconds),[0,.5,1,1,3,0]);
assert.equal(expansionPetalStats(PETAL_IDS.bean,12).damage,expansionPetalStats(PETAL_IDS.bean,1).damage);
assert.equal(formatPetalStat(1e10),'10G');
assert.ok(buildPetalInfo(PETAL_IDS.fang,8).rows.some(row=>row.label==='Durability'&&row.value==='1'));
assert.ok(buildPetalInfo(PETAL_IDS.bean,1).rows.some(row=>row.label==='Ally radius'&&row.value==='8 tiles'));
assert.ok(buildPetalInfo(PETAL_IDS.pearl,1).rows.some(row=>row.label==='Max travel'&&row.value==='1 tile'));
assert.ok(buildPetalInfo(PETAL_IDS.salt,1).rows.some(row=>row.label==='Stacking'&&row.value==='Does not stack'));
assert.ok(!buildPetalInfo(PETAL_IDS.lotus,1).rows.some(row=>row.label==='Damage'||row.label==='Durability'));

function snapshotPacket(action=2,format=4) {
  const bytes=[],u8=v=>bytes.push(v&255),u16=v=>{u8(v);u8(v>>>8);},u32=v=>{u16(v);u16(v>>>16);},u64=v=>{u32(v);u32(0);};
  u8(ServerType.Snapshot);u32(1);u32(FULL_SNAPSHOT_BASE_ID);u64(3);u32(42);u32(64000);u16(2);u16(1);
  u8(format);u32(42);u64(123);u8(MOB_IDS.mantis);u8(2);u32(6400);u32(12800);u16(25);u8(255);u8(0);u16(0);u16(-1500);u8(12);
  u8(0);u8(1);u8(PETAL_IDS.champion_crown);u8(10);u8(3);u8(1);u8(0);u8(255);u16(47);u16(0);u16(0);u16(0);u16(0);u16(0);u16(0);u8(0);u16(0);u16(0);u16(0);u16(0);u16(0);
  u8(1);u8(1);u8(7);if(format>=3)u8(9);
  if(format>=3){u8(1);for(const value of [1024,-1024,0,512,256,2048])u16(value);}
  if(format===4){u8(action);u8(7);u16(65535);u16(400);u16(800);u16(-2500);}
  u8(1);u32(43);u64(124);u8(MOB_IDS.ghost);u8(2);u16(3);u16(4);u16(10);u8(128);u8(0);u16(0);u16(0);u8(1);
  u32(999);for(let i=0;i<6;i++)u8(i);
  return Uint8Array.from(bytes);
}
for(const format of [0,3,4]) {
  const packet=snapshotPacket(2,format),msg=parseServerMessage(packet);
  assert.equal(msg.type,ServerType.Snapshot);assert.equal(msg.entities.length,2);assert.equal(msg.entities[1].entityId,43);
  assert.deepEqual(msg.removedEntityIds,[999]);assert.equal(msg.windSpeed,5);
  assert.equal(msg.entities[0].primarySlots[0].petalType,128);
  if(format===4)assert.deepEqual(msg.entities[0].presentation,{action:2,variant:7,sequence:65535,elapsed:.4,duration:.8,aimAngle:-2.5});
  else assert.equal(msg.entities[0].presentation,undefined);
  if(format>=3){assert.equal(msg.entities[0].states[0].value,9);assert.deepEqual(msg.entities[0].hallucinations[0],[1,-1,0,.5,.25,2]);}
  for(let cut=1;cut<=12;cut++)assert.equal(parseServerMessage(packet.slice(0,-cut)).type,255,'truncated packet is rejected');
}
assert.equal(parseServerMessage(snapshotPacket(0)).entities[0].presentation.action,0);
for (const entry of mobPresentations.values()) assert.ok(presentationImage(entry)?.complete);
for (const entry of petalPresentations.values()) assert.ok(presentationImage(entry,true)?.complete);
const gearCommands=commands.length;
drawCutterGear(ctx,{x:0,y:0},25,3);
assert.ok(commands.slice(gearCommands).some(c=>c[0]==='drawImage'||c[0]==='fill'&&c[1] instanceof Path2D),'Cutter draws its source outline or cached canvas');
for(const [id,entry] of mobPresentations) {
  if(id===MOB_IDS.cactus) continue;
  for(let action=0;action<=10;action++) {
    const start=commands.length;
    drawRegisteredMob(ctx,{snapshot:{entityId:id,entityType:id,entityGeneration:'action-test',radius:30,flags:0,hpPercent:1,angle:0,
      presentation:{action,variant:0,sequence:1,elapsed:.5,duration:1,aimAngle:0}},snapshotAt:0,motionBlend:.5},
      {pos:{x:0,y:0},radius:30,time:1,scene});
    const calls=commands.slice(start);
    assert.ok(nativeRigDefinition(entry),`${entry.name} declares native components`);
    if(action===4){
      assert.ok(calls.some(c=>c[0]==='arc')&&calls.some(c=>c[0]==='fill'),'digging uses the approved solid silhouette');
      assert.ok(!calls.some(c=>c[0]==='stroke'),'digging does not add an outline cue');
    }else {
      assert.ok(calls.some(c=>['drawImage','fill','stroke'].includes(c[0])),`${entry.name} paints action ${action}`);
      if(entry.key!=='digger' && !(entry.key==='hel_beetle' && action===6))
        assert.ok(!calls.some(c=>['arc','ellipse','moveTo','lineTo','fillRect','strokeRect'].includes(c[0])),
          `${entry.name} action ${action} must not draw extra rings/arrows/frames`);
    }
  }
}
const electricCommands=commands.length;
drawRegisteredPetal(ctx,PETAL_IDS.electric_web,1,{pos:{x:0,y:0},radius:10,time:1});
assert.ok(!commands.slice(electricCommands).some(c=>['moveTo','lineTo'].includes(c[0])),'Electric Web adds no invented decorative lightning');
console.log('PASS expansion registry/assets and native rig declarations, petals, cactus geometry, tomb lifecycle, corrected stats, identity and legacy packet alignment');
