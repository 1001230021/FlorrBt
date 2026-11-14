import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { createHash } from 'node:crypto';
import { CACTUS_SVG } from '../web/src/cactus_svg_data.js';
import { cactusGeometry, cactusNativeGeometry, CACTUS_REFERENCE_WORLD_RADIUS, CACTUS_SPINE_SIZE_MULTIPLIER, transformCactusPoint, drawProceduralCactus } from '../web/src/cactus_renderer.js';

const bytes = readFileSync(new URL('../web/assets/expansion/mobs/cactus.svg', import.meta.url));
assert.equal(createHash('sha256').update(bytes).digest('hex'), CACTUS_SVG.sha256);
const rawPaths = [...bytes.toString('utf8').matchAll(/<path\b[^>]*>/g)].map(m =>
  Object.fromEntries([...m[0].matchAll(/([\w-]+)="([^"]*)"/g)].map(a => [a[1], a[2]])));
assert.equal(rawPaths.length, 12);
assert.equal(CACTUS_SVG.spines.length, 10);
CACTUS_SVG.spines.forEach((spine, i) => {
  assert.equal(spine.d, rawPaths[i].d, 'black triangle must remain a verbatim original SVG path');
  assert.equal(spine.fill, '#292929'); assert.equal(spine.stroke, null);
  assert.equal(rawPaths[i].stroke, undefined, 'the native spines have no stroke');
});
assert.equal(CACTUS_SVG.body.d, rawPaths[10].d);
assert.equal(CACTUS_SVG.outline.d, rawPaths[11].d);
assert.deepEqual(CACTUS_SVG.interiorSpines, [], 'the source has no interior spine or speckle paths');
const near = (a, b, label) => assert.ok(Math.abs(a - b) < 1e-8, `${label}: ${a} != ${b}`);
const distance = (a, b) => Math.hypot(a.x - b.x, a.y - b.y);
const { center, sourceToWorld, spines } = cactusNativeGeometry;
const reference = cactusGeometry(CACTUS_REFERENCE_WORLD_RADIUS);
assert.equal(reference.spikes.length, 10); assert.equal(reference.nativeBody, true);
reference.spikes.forEach((spike, i) => {
  for (const point of spines[i].points) {
    const transformed = transformCactusPoint(point, spike.matrix);
    const anchor={x:center.x+cactusNativeGeometry.bodyRadius*Math.cos(spines[i].angle),y:center.y+cactusNativeGeometry.bodyRadius*Math.sin(spines[i].angle)};
    near(transformed.x, CACTUS_REFERENCE_WORLD_RADIUS*Math.cos(spines[i].angle)+(point.x-anchor.x)*sourceToWorld*CACTUS_SPINE_SIZE_MULTIPLIER, 'source X');
    near(transformed.y, CACTUS_REFERENCE_WORLD_RADIUS*Math.sin(spines[i].angle)+(point.y-anchor.y)*sourceToWorld*CACTUS_SPINE_SIZE_MULTIPLIER, 'source Y');
  }
});
let previousCount = 0;
for (const radius of [36,54,81,121.5,182.25,273.375,410.0625,615.09375,922.640625,1383.9609375]) {
  const geometry = cactusGeometry(radius);
  assert.ok(geometry.spikes.length > previousCount); previousCount = geometry.spikes.length;
  assert.deepEqual(geometry.interiorSpikes, []);
  for (const spike of geometry.spikes) {
    const native = spines[spike.sourceIndex];
    assert.equal(spike.d, native.d); assert.equal(spike.stroke, null);
    const points = native.points.map(p => transformCactusPoint(p, spike.matrix));
    const base = { x:(points[1].x+points[2].x)/2, y:(points[1].y+points[2].y)/2 };
    near(distance(points[0],base), native.length * sourceToWorld * CACTUS_SPINE_SIZE_MULTIPLIER, 'fixed world spine length');
    near(distance(points[1],points[2]), native.width * sourceToWorld * CACTUS_SPINE_SIZE_MULTIPLIER, 'fixed world spine width');
    near(spike.matrix[0]**2 + spike.matrix[1]**2, (sourceToWorld*CACTUS_SPINE_SIZE_MULTIPLIER)**2, 'no rarity scaling');
    near(spike.matrix[0]*spike.matrix[2] + spike.matrix[1]*spike.matrix[3], 0, 'no shear');
    const outward = (points[0].x-base.x)*Math.cos(spike.angle)+(points[0].y-base.y)*Math.sin(spike.angle);
    assert.ok(outward > 0, 'native point faces radially outward');
  }
}

// Capture the actual drawing boundary: source paths are instanced unchanged,
// painted black underneath the two native body paths at reference size.
class TestPath2D {
  constructor(d='') { this.d=d; this.parts=[]; }
  addPath(path,matrix) { this.parts.push({path,matrix}); }
  moveTo(){} quadraticCurveTo(){} closePath(){}
}
globalThis.Path2D=TestPath2D;
globalThis.DOMMatrix=class {constructor(matrix){this.matrix=matrix;}};
const fills=[],strokes=[],scales=[];
const ctx={save(){},restore(){},translate(){},rotate(){},scale(x,y){scales.push([x,y]);},
  fill(path){fills.push({path,fill:this.fillStyle});},stroke(path){strokes.push({path,stroke:this.strokeStyle});}};
drawProceduralCactus(ctx,{x:0,y:0},36,36,0);
assert.equal(fills[0].fill,'#292929');assert.equal(fills[0].path.parts.length,10);
fills[0].path.parts.forEach((p,i)=>assert.equal(p.path.d,rawPaths[i].d));
assert.equal(fills[1].path.d,rawPaths[10].d);assert.equal(fills[2].path.d,rawPaths[11].d);
assert.equal(strokes.length,0,'native filled outline must not add a stroke to the spines');
fills.length=scales.length=0;
drawProceduralCactus(ctx,{x:0,y:0},72,360,0);
assert.deepEqual(scales[0],[.2,.2], 'camera scale is separate from fixed world-size geometry');
assert.equal(fills[0].path.parts.length,100);
assert.equal(strokes.length,1);assert.equal(strokes[0].stroke,'#288842','only the green body is outlined');
console.log('PASS native Cactus paths/hash, exact reference placement, fixed spine dimensions/orientation, no interior additions and native paint order');
