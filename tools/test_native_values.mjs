import assert from 'node:assert/strict';
import {parseServerMessage,ServerType,FULL_SNAPSHOT_BASE_ID} from '../web/src/protocol.js';
import {PETAL_IDS} from '../web/src/generated_ids.js';
import {chipPalette,drawProceduralPetal,petalFaceFor} from '../web/src/procedural_petal_renderer.js';
const bytes=[];const u8=x=>bytes.push(x&255),u16=x=>{u8(x);u8(x>>>8);},u32=x=>{u16(x);u16(x>>>16);};
const f32=x=>{const a=new Uint8Array(4);new DataView(a.buffer).setFloat32(0,x,true);bytes.push(...a);};
u8(ServerType.Snapshot);u32(1);u32(FULL_SNAPSHOT_BASE_ID);u32(1);u32(0);u32(1);u32(32000);u16(1);u16(0);
u8(5);u32(1);u32(1);u32(0);u8(6);u8(1);u32(0);u32(0);u16(100);u8(255);u8(0);u16(8);u16(0);u8(1);
f32(50);f32(100);u8(0);u8(1);u8(PETAL_IDS.sponge);u8(10);u8(4);u8(1);u8(0);u8(255);f32(3e10);u16(0);u16(0);u16(0);u16(0);u16(0);u16(0);u8(0);u16(0);u16(0);u16(0);u16(0);u16(0);
u8(0);u8(0);u8(0);u8(6);u16(1);u16(0);u16(0);u16(0);f32(3e10);
for(let i=0;i<6;++i)u8(i);
const parsed=parseServerMessage(Uint8Array.from(bytes));
assert.equal(parsed.type,ServerType.Snapshot);assert.equal(parsed.entities[0].runtimeValue,Math.fround(3e10));
assert.equal(parsed.entities[0].primarySlots[0].copies[0].visual,Math.fround(3e10));assert.equal(parsed.windSpeed,5);
assert.deepEqual(chipPalette(1),['#ffffff','#4772d0']);assert.deepEqual(chipPalette(11),['#855c3c','#ffffff']);
globalThis.Path2D=class {constructor(d){this.d=d;}};
{
 const ops=[];const ctx=new Proxy({},{get:(_,k)=>(...args)=>ops.push([k,...args]),set:()=>true});
 drawProceduralPetal(ctx,PETAL_IDS.poker_chip,1,{radius:30});
 assert.equal(ops.filter(x=>x[0]==='fill').length,3);
}
for(let a=1;a<=6;++a)for(let b=1;b<=6;++b)assert.deepEqual(petalFaceFor(PETAL_IDS.domino,{variant:(a-1)*6+b-1}),[a,b]);
for(const [type,variant,pips] of [[PETAL_IDS.dice,6,6],[PETAL_IDS.domino,35,12]]){
 const ops=[];const ctx=new Proxy({}, {get:(_,k)=>(...args)=>ops.push([k,...args]),set:()=>true});
 assert(drawProceduralPetal(ctx,type,1,{pos:{x:0,y:0},radius:30,presentation:{variant}}));
 assert.equal(ops.filter(x=>x[0]==='fill').length,pips+(type===PETAL_IDS.dice?2:3));
}
console.log('PASS runtime float/slot counter packet alignment, Chip palettes, all 36 Domino faces, Dice six pips');
