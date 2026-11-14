import { EXPANSION_MOBS } from './expansion_content.js';
import { MOB_IDS } from './generated_ids.js';
import { drawRegisteredMob, mobRig } from './entity_presentation.js';
const actors = [];
for (const entry of EXPANSION_MOBS) {
  const card = document.createElement('article'), canvas = document.createElement('canvas');
  canvas.width=190;canvas.height=170;
  const title=document.createElement('div');title.textContent=entry.name;
  card.append(title,canvas);document.getElementById('grid').append(card);
  const entity={snapshot:{entityId:actors.length+1,entityGeneration:'1',entityType:MOB_IDS[entry.key],pos:{x:0,y:0},radius:36,rarity:1,flags:0,
    presentation:{action:2,variant:0,sequence:1,elapsed:.2,duration:.5,aimAngle:0}},renderAngle:0,motionBlend:1,snapshotVelocity:{x:80,y:0}};
  actors.push({entry,canvas,entity,rig:mobRig(entry)});
}
const errors=[];
window.nativeMobPreview={ready:false,errors,actors};
await Promise.all(actors.map(async actor=>{await actor.rig.promise;if(actor.rig.error)errors.push(`${actor.entry.key}: ${actor.rig.error}`);}));
window.nativeMobPreview={ready:true,errors,actors};
function frame(now){for(const {canvas,entity} of actors){const ctx=canvas.getContext('2d');ctx.clearRect(0,0,190,170);
 drawRegisteredMob(ctx,entity,{pos:{x:95,y:85},radius:34,time:now/1000});}requestAnimationFrame(frame);}
requestAnimationFrame(frame);
