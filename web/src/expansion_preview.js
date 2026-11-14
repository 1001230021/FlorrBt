// Standalone, offline visual fixture. Does not connect to or mutate a game server.
import { mobPresentations, petalPresentations, presentationImage, drawRegisteredMob, drawRegisteredPetal, drawRegisteredProjectile,
  drawProceduralCactus, drawExpansionEquipment, drawTombRemnants, PresentationScene, PresentationAction } from './entity_presentation.js';
import { MOB_IDS, PETAL_IDS, RARITY_NAMES } from './generated_ids.js';
import { getPetalIconPath, buildPetalInfo } from './petal_info.js';
import { prepareSvgImage, whenVisualReady } from './visual_assets.js';
import { centerPetalArtSvg, stripLivePetalLabel } from './petal_svg.js';
import { drawSandstorm } from './garden_mob_sprite.js';
const canvas = document.querySelector('#canvas'), ctx = canvas.getContext('2d');
const kind = document.querySelector('#kind'), rarity = document.querySelector('#rarity'), action = document.querySelector('#action');
RARITY_NAMES.forEach((name, i) => { if (i) rarity.add(new Option(name, i)); });
for (const [name, id] of Object.entries(PresentationAction)) action.add(new Option(name, id));
let paused = false, t = 0, previous = performance.now(), scene = new PresentationScene();
const actors = new Map([...mobPresentations].map(([id]) => [id, { snapshot: { entityType: id, entityId: id, entityGeneration: '1', radius: 30, hpPercent: 1, flags: 0, pos: {x:0,y:0}, angle: -.3 }, renderAngle: -.3, snapshotAt: 0, motionBlend: .8 }]));
const images = [...mobPresentations.values()].map(e => presentationImage(e));
images.push(...[...petalPresentations.values()].map(e => presentationImage(e, true)));
const hammer = prepareSvgImage(getPetalIconPath(PETAL_IDS.fragment, 10), 'qa-hammer', s => centerPetalArtSvg(stripLivePetalLabel(s)));
images.push(hammer);
const decoded = await Promise.all(images.map(whenVisualReady));
document.querySelector('#status').textContent = `${decoded.filter(Boolean).length}/${images.length} SVGs decoded`;
document.querySelector('#pause').onclick = event => { paused = !paused; event.target.textContent = paused ? 'Play' : 'Pause'; };
const tomb = { snapshot: { entityType:MOB_IDS.tomb, entityId:900, entityGeneration:'1', radius:36, hpPercent:0, flags:4, angle:0, pos:{x:1050,y:440} } };
kind.addEventListener('change', () => {
  // Enter Corrections again to replay one explicitly confirmed death.
  if (kind.value === 'Corrections') { scene.reset(); scene.observe(tomb, tomb.snapshot, t); }
});
function label(text, x, y, color = '#eaf2df') { ctx.fillStyle=color;ctx.font='15px system-ui';ctx.textAlign='center';ctx.fillText(text,x,y); }
function frame(now) {
  if (!paused) t += Math.min(.1, (now-previous)/1000); previous=now;
  const entries = [...(kind.value === 'Petals' ? petalPresentations : mobPresentations).values()];
  canvas.width=1200;canvas.height=kind.value === 'Corrections' ? 780 : Math.ceil(entries.length/6)*160;
  ctx.fillStyle='#355b3f';ctx.fillRect(0,0,canvas.width,canvas.height);
  if(kind.value === 'Corrections') {
    [24,48,96].forEach((r,i)=>{drawProceduralCactus(ctx,{x:150+i*230,y:145},r,r,7);label(`Cactus r=${r} · native SVG spines`,150+i*230,275);});
    if (hammer.complete) ctx.drawImage(hammer,790,60,160,160);label('Unique Fragment → Mjölnir',870,275);
    drawSandstorm(ctx,{x:1070,y:140},38,1,t);label('Sandstorm · Mob_25',1070,275);
    const snap={primarySlots:[{petalType:PETAL_IDS.cutter},{petalType:PETAL_IDS.pharaoh_crown}]};
    drawExpansionEquipment(ctx,snap,{x:220,y:440},45,t,'under');
    ctx.fillStyle='#ffe763';ctx.beginPath();ctx.arc(220,440,45,0,Math.PI*2);ctx.fill();
    drawExpansionEquipment(ctx,snap,{x:220,y:440},45,t,'over');label('Cutter + Pharaoh Crown',220,535);
    drawTombRemnants(ctx,p=>p,r=>r,new Map(),scene,t);
    label(scene.remnants.size ? 'Tomb · brief death fade' : 'Tomb · fade expired',1000,535);
    ctx.textAlign='left';ctx.fillStyle='#fff';ctx.font='16px system-ui';
    const info=buildPetalInfo(PETAL_IDS.blood_stinger,Number(rarity.value));
    info.rows.forEach((row,i)=>ctx.fillText(`${row.label}: ${row.value}`,430,365+i*25));
    ['Plain','Scorpion','Mantis','Wasp','Homing','Pearl','Ghost petal'].forEach((name,variant)=>{
      const x=90+variant*170;
      drawRegisteredProjectile(ctx,{entityType:98,presentation:{action:2,variant}},{x,y:665},23,0);
      label(name,x,725);
    });
  } else entries.forEach((entry,i)=>{
    const x=(i%6)*200+100,y=Math.floor(i/6)*160+70;
    if(kind.value==='Mobs') {
      const entity=actors.get(entry.id);entity.snapshot.rarity=Number(rarity.value);
      entity.snapshot.presentation={action:Number(action.value),variant:0,sequence:1,elapsed:.5,duration:1,aimAngle:0};
      drawRegisteredMob(ctx,entity,{pos:{x,y},radius:43,time:t,scene});
    } else drawRegisteredPetal(ctx,entry.id,Number(rarity.value),{pos:{x,y},radius:18,angle:0,time:t,entityId:i});
    label(`${entry.name} · ${entry.id}`,x,y+70);
  });
  requestAnimationFrame(frame);
}
requestAnimationFrame(frame);
