import assert from 'node:assert/strict';
import {detachmentAppearance,detachmentGeometry,ghostGeometry,GHOST_PALETTE,GHOST_ROTATION_SPEED} from '../web/src/native_ghost_renderer.js';
import {sampleDetachmentTransition} from '../web/src/detachment_style.js';

const wrap=a=>Math.atan2(Math.sin(a),Math.cos(a));
let center=0,total=0,mean=0,maximum=0;
for(const radius of [36,72,500,10000])for(let seed=0;seed<12;seed++){
  for(const time of [-10,0,.2,1,7.5,1000]){
    const a=ghostGeometry(radius,time,seed),b=ghostGeometry(radius,time+.3,seed);
    assert(a.count>=10&&a.count<=22);assert.equal(a.count,b.count);
    a.points.forEach((point,i)=>{
      const rotation=wrap(Math.atan2(b.points[i].y,b.points[i].x)-Math.atan2(point.y,point.x));
      assert(Math.abs(rotation-GHOST_ROTATION_SPEED*.3)<1e-11,'every vertex has exactly the same angular velocity');
      assert(Number.isFinite(point.x)&&Number.isFinite(point.y));
      assert(Math.hypot(point.x,point.y)>.82&&Math.hypot(point.x,point.y)<1.18);
    });
  }
}
for(let seed=0;seed<20;seed++)for(let frame=0;frame<160;frame++){
  const time=frame*.1,a=ghostGeometry(36,time,seed),b=ghostGeometry(36,time+.001,seed);
  a.points.forEach((point,i)=>{
    const r=Math.hypot(point.x,point.y),deviation=Math.abs(r-1);mean+=r;total++;center+=deviation<.04;maximum=Math.max(maximum,deviation);
    assert(Math.hypot(point.x-b.points[i].x,point.y-b.points[i].y)<.003,'staggered morph stays continuous');
  });
}
assert(center/total>.55,'vertices spend more time near the center of their local deformation range');
assert(Math.abs(mean/total-1)<.01);assert(maximum>.1&&maximum<.18);
const before=ghostGeometry(100,1.25,123);ghostGeometry(36,99,77);assert.deepEqual(ghostGeometry(100,1.25,123),before,'replay order never changes geometry');
for(const [radius,time,seed] of [[36,0,0],[100,1.25,123],[10000,7.5,8]])
  assert.deepEqual(detachmentGeometry(radius,time,seed,.5),ghostGeometry(radius,time,seed),
    'at the configured Ghost detachment value, a flower uses precisely the Ghost outline');
const ghostStyle=detachmentAppearance({fill:'#ffee66',border:'#ccbb55'},.5);
assert.deepEqual(ghostStyle,{palette:GHOST_PALETTE,opacity:.62});
const low=detachmentAppearance({fill:'#ffee66',border:'#ccbb55'},.1);
const severe=detachmentAppearance({fill:'#ffee66',border:'#ccbb55'},1);
assert(low.opacity>ghostStyle.opacity&&ghostStyle.opacity>severe.opacity);
assert(severe.palette.fill!==ghostStyle.palette.fill&&severe.palette.border!==ghostStyle.palette.border);
assert.equal(severe.palette.border,'rgb(136,136,136)','the darkest detachment endpoint uses the lighter gray floor');
assert.equal(severe.palette.fill,'rgb(255,255,255)');
assert.deepEqual(detachmentAppearance({fill:'#ffee66',border:'#ccbb55'},10),severe);
for (const radius of [36, 500, 10000]) {
  const levels = [0, .1, .25, .5, .75, 1];
  const counts = levels.map(level => detachmentGeometry(radius, 1, 3, level).count);
  assert(counts.every((count, index) => !index || count < counts[index - 1]),
    'increasing detachment removes sides while the material form approaches a circle');
  assert(counts.at(-1)>=7&&counts.at(-1)<=10,'maximum detachment varies within seven to ten sides');
  assert.equal(detachmentGeometry(radius,1,3,10).count,counts.at(-1),'concentration is bounded before geometry generation');
  for (let level = 0; level <= 1; level += .01)
    assert(detachmentGeometry(radius,1,3,level).count>=7);
}

function radialContour(geometry, angle) {
  const direction = {x:Math.cos(angle),y:Math.sin(angle)};
  for (let i=0;i<geometry.points.length;i++) {
    const a=geometry.points[i],b=geometry.points[(i+1)%geometry.points.length];
    const edge={x:b.x-a.x,y:b.y-a.y};
    const denominator=direction.x*edge.y-direction.y*edge.x;
    if (Math.abs(denominator)<1e-12) continue;
    const distance=(a.x*edge.y-a.y*edge.x)/denominator;
    const fraction=(a.x*direction.y-a.y*direction.x)/denominator;
    if(distance>=0&&fraction>=-1e-9&&fraction<=1+1e-9) return distance;
  }
  throw new Error('outline must stay closed around its center');
}

let splitEvents=0,maximumContourStep=0;
for(let seed=0;seed<12;seed++)for(const time of [0,1,7.7]) {
  let previous=detachmentGeometry(36,time,seed,0);
  for(let i=1;i<=2000;i++) {
    const current=detachmentGeometry(36,time,seed,i/2000);
    assert(current.count>=7&&Math.abs(current.count-current.baseCount)<=3);
    if(previous.count!==current.count) {
      splitEvents++;
      for(let ray=0;ray<32;ray++) {
        const angle=ray*Math.PI/16;
        const change=Math.abs(radialContour(current,angle)-radialContour(previous,angle));
        maximumContourStep=Math.max(maximumContourStep,change);
        assert(change<.008,'splitting and merging preserve the contour across count boundaries');
      }
    }
    previous=current;
  }
}
assert(splitEvents>100);
for(const level of [.7,.85,1]) {
  const counts=new Set();
  for(let frame=0;frame<300;frame++) {
    const a=detachmentGeometry(36,frame*.1,17,level);
    const b=detachmentGeometry(36,frame*.1+.001,17,level);
    counts.add(a.count);
    assert(a.count>=7&&Math.abs(a.count-a.baseCount)<=3);
    for(let ray=0;ray<16;ray++)
      assert(Math.abs(radialContour(a,ray*Math.PI/8)-radialContour(b,ray*Math.PI/8))<.003,
        'random side changes evolve continuously over time');
  }
  assert(counts.size>1,'high concentration changes side count over time');
}

const actor={};
assert.equal(sampleDetachmentTransition(actor,0,0),0);
assert.equal(sampleDetachmentTransition(actor,.1,1),0,'a changed snapshot starts from the displayed concentration');
const partial=sampleDetachmentTransition(actor,.17,1);
assert(partial>0&&partial<1);
assert.equal(sampleDetachmentTransition(actor,.17,1),partial,'the HUD and world agree within one frame');
assert(sampleDetachmentTransition(actor,1.5,1)>.999);
const largeStep={},smallSteps={};
sampleDetachmentTransition(largeStep,0,0);sampleDetachmentTransition(smallSteps,0,0);
sampleDetachmentTransition(largeStep,0,1);sampleDetachmentTransition(smallSteps,0,1);
const expected=sampleDetachmentTransition(largeStep,.5,1);
let stepped;
for(let frame=1;frame<=50;frame++)stepped=sampleDetachmentTransition(smallSteps,frame*.01,1);
assert(Math.abs(stepped-expected)<1e-12,'visual concentration smoothing is independent of frame rate');
let outwardLow = 0, outwardHigh = 0, lowCount = 0, highCount = 0;
for (let seed = 0; seed < 30; seed++) for (let frame = 0; frame < 60; frame++) {
  for (const [level, low] of [[.1, true], [.9, false]]) {
    const geometry = detachmentGeometry(36, frame * .2, seed, level);
    for (const point of geometry.points) {
      if (low) { lowCount++; outwardLow += Math.hypot(point.x, point.y) >= 1; }
      else { highCount++; outwardHigh += Math.hypot(point.x, point.y) >= 1; }
    }
  }
}
assert(outwardLow / lowCount > .95);
assert(outwardLow / lowCount > outwardHigh / highCount);
console.log('PASS continuous vertex split/merge, bounded random sides, shared concentration easing, lighter gray and Ghost calibration',JSON.stringify({splitEvents,maximumContourStep,centerFraction:center/total,meanRadius:mean/total,maxDeviation:maximum}));
