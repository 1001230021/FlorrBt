import assert from 'node:assert/strict';
import {createMysteryAudio} from '../web/src/mystery_audio.js';
const records=[];
globalThis.Audio=class {
  constructor(source){assert.equal(source,undefined);this.paused=true;this.playCalls=0;records.push(this);}
  set src(value){assert.equal(this.preload,'none');this.source=value;}
  pause(){this.paused=true;}
  play(){this.playCalls++;this.paused=false;return Promise.resolve();}
};
const timers=[];
const audio=createMysteryAudio({setTimer:fn=>{timers.push(fn);return timers.length;},clearTimer:()=>{}});
assert.equal(records.length,3);audio.unlock();audio.updateProximity({enabled:false,entities:[]});
assert(records.every(record=>record.preload==='none'&&record.playCalls===0));
assert.equal(audio.handleChat({message:'your phone linging'}),true);
await Promise.resolve();assert.equal(records[1].playCalls,1);assert.equal(records[0].playCalls,0);assert.equal(records[2].playCalls,0);
audio.reset();assert(records.every(record=>record.paused));
console.log('PASS no audio download before a trigger, unchanged chat trigger and reset behavior');
