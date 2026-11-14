import assert from 'node:assert/strict';
import {ghostGeometry,GHOST_ROTATION_SPEED} from '../web/src/native_ghost_renderer.js';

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
console.log('PASS equal slow angular speed, bounded staggered continuous deformation, center-biased occupancy and deterministic replay',JSON.stringify({centerFraction:center/total,meanRadius:mean/total,maxDeviation:maximum}));
