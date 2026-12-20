import { drawFlowerDisc, drawFlowerFace } from './flower_renderer.js';
import { DETACHMENT_DARK_COLOR } from './detachment_style.js';
import { sceneRasterBudget } from './raster_budget.js';
import { createCanvasSurface } from './canvas_memory.js';

const TAU = Math.PI * 2;
export const GHOST_PALETTE = Object.freeze({ fill: '#cfcfcf', border: '#a6a6a6' });
const fract = n => n - Math.floor(n);
const hash = n => fract(Math.sin(n * 127.1 + 311.7) * 43758.5453) * 2 - 1;
const smooth = t => t * t * (3 - 2 * t);
export const GHOST_ROTATION_SPEED=.065;
export const GHOST_DETACHMENT_VALUE=.5;
export function detachmentLevel(value) {
  const level = Number.isFinite(value) ? Math.max(0, Math.min(1, value)) : 0;
  return level;
}

function noise(seed, time) {
  const t = Math.floor(time), blend = smooth(time - t);
  return hash(seed + t * 19.19) * (1 - blend) + hash(seed + (t + 1) * 19.19) * blend;
}
function centeredNoise(seed,time) {
  return (noise(seed,time)+noise(seed+17.37,time)+noise(seed+43.91,time))/3;
}
const topologies = new Map();

function vertexHierarchy(seed) {
  if (topologies.has(seed)) return topologies.get(seed);
  const vertices = Array.from({ length: 7 }, (_, id) => ({ id, angle: id * TAU / 7, parent: -1 }));
  const order = [...vertices];
  for (let id = 7; id < 48; id++) {
    let selected = 0, bestScore = -Infinity;
    for (let i = 0; i < order.length; i++) {
      const gap = (order[(i + 1) % order.length].angle - order[i].angle + TAU) % TAU;
      const score = gap * (1 + .08 * hash(seed + order[i].id * 11.7));
      if (score > bestScore) { bestScore = score; selected = i; }
    }
    const parent = order[selected];
    const gap = (order[(selected + 1) % order.length].angle - parent.angle + TAU) % TAU;
    const vertex = { id, angle: parent.angle + gap * .5, parent: parent.id };
    vertices.push(vertex);
    order.splice(selected + 1, 0, vertex);
  }
  topologies.set(seed, vertices);
  if (topologies.size > 256) topologies.delete(topologies.keys().next().value);
  return vertices;
}

export function detachmentGeometry(worldRadius = 36, time = 0, seed = 0, value = GHOST_DETACHMENT_VALUE) {
  const level = detachmentLevel(value);
  const ghostSides = Math.min(22, 10 + Math.floor(Math.log2(Math.max(1, worldRadius / 36)) * 2));
  const approach = Math.min(1, level / GHOST_DETACHMENT_VALUE);
  const collapse = Math.max(0, (level - GHOST_DETACHMENT_VALUE) / (1 - GHOST_DETACHMENT_VALUE));
  const baseSides = 48 + (ghostSides - 48) * approach + (7 - ghostSides) * collapse;
  const randomness = smooth(Math.min(1, Math.max(0, (level - .55) / .35)));
  // A 2.5-side excursion keeps both integer endpoints of the morph within
  // round(baseSides) +/- 3, including the partially separated extra vertex.
  const desiredSides = Math.max(7, Math.min(48,
    baseSides + 2.5 * randomness * noise(seed * 3.17 + 8.9, time * .42)));
  const fullSides = Math.floor(desiredSides);
  const split = smooth(desiredSides - fullSides);
  const count = Math.min(48, fullSides + (split > 0 ? 1 : 0));
  const amplitude = Math.pow(approach, 1.5) + 1.25 * collapse;
  const baseRadius = 1 + .018 * smooth(Math.min(1, approach * 8)) * (1 - approach) - .055 * collapse;
  const noiseTime = time * (1 + .6 * collapse);
  const hierarchy = vertexHierarchy(seed);
  const points = hierarchy.slice(0, count).map(({ id: i, angle: sourceAngle }) => {
    const angle = sourceAngle + time * GHOST_ROTATION_SPEED;
    const phase = i * .61803398875 + (hash(seed * .137 + i * 9.2) + 1) * .25;
    const deviation = centeredNoise(seed * .17 + i * 7.31, noiseTime * .7 + phase) * .15 +
      centeredNoise(seed * .23 + i * 3.71, noiseTime * 1.6 + phase * 1.37) * .025;
    const radius = baseRadius + amplitude * deviation;
    return { x: Math.cos(angle) * radius, y: Math.sin(angle) * radius, id: i };
  });
  if (count > fullSides) {
    const child = points[fullSides], parent = points[hierarchy[fullSides].parent];
    child.x = parent.x + (child.x - parent.x) * split;
    child.y = parent.y + (child.y - parent.y) * split;
  }
  points.sort((a, b) => hierarchy[a.id].angle - hierarchy[b.id].angle);
  return { count, points, baseCount: Math.round(baseSides), desiredSides };
}

export function ghostGeometry(worldRadius = 36, time = 0, seed = 0) {
  return detachmentGeometry(worldRadius, time, seed);
}

function parseColor(value) {
  if (value.startsWith('#')) {
    const number=Number.parseInt(value.slice(1),16);
    return value.length===4 ? [(number>>8&15)*17,(number>>4&15)*17,(number&15)*17] : [number>>16&255,number>>8&255,number&255];
  }
  const channels=String(value).match(/[\d.]+/g)?.map(Number);
  return channels?.length>=3 ? channels.slice(0,3) : [255,231,99];
}

function mixColor(from,to,amount) {
  const left=parseColor(from),right=parseColor(to),t=Math.max(0,Math.min(1,amount));
  return `rgb(${left.map((value,index)=>Math.round(value+(right[index]-value)*t)).join(',')})`;
}

export function detachmentOpacity(value) {
  const level = detachmentLevel(value);
  return level <= GHOST_DETACHMENT_VALUE ? 1 - .76 * level : .62 - (.62 - 1 / 3) * (level - .5) * 2;
}

export function detachmentAppearance(palette,value) {
  const amount = detachmentLevel(value);
  const opacity = detachmentOpacity(amount);
  if (amount === GHOST_DETACHMENT_VALUE) return { palette: GHOST_PALETTE, opacity };
  const ghostBlend=Math.min(1,amount/.5);
  const ghost={fill:mixColor(palette.fill,GHOST_PALETTE.fill,ghostBlend),
    border:mixColor(palette.border,GHOST_PALETTE.border,ghostBlend)};
  if (amount <= .5) return { palette: ghost, opacity };
  const collapse=(amount-.5)*2;
  return {palette:{fill:mixColor(ghost.fill,'#ffffff',collapse),border:mixColor(ghost.border,DETACHMENT_DARK_COLOR,collapse)},
    opacity};
}

export function drawDetachmentTexture(ctx,pos,radius,worldRadius,time,seed,actor,face,value,palette,faceOptions={}) {
  // 每个 incarnation 复用一张离屏画布；所有身体/脸先不透明画入，再仅一次透明混合。
  const transform=ctx.getTransform?.();
  const pixelRatio=Math.max(.75,Math.min(4,transform?Math.max(Math.hypot(transform.a,transform.b),Math.hypot(transform.c,transform.d)):globalThis.devicePixelRatio||1));
  const amount = detachmentLevel(value);
  const extent = 3;
  const size = Math.max(32, Math.min(1024, Math.ceil(radius * extent * pixelRatio)));
  const appearance=detachmentAppearance(palette||GHOST_PALETTE,amount);
  const geometry=detachmentGeometry(worldRadius,time,seed,amount);
  let canvas = actor.ghostCanvas;
  if (!canvas || canvas.width !== size || canvas.height !== size) {
    if (canvas) sceneRasterBudget.remove(canvas);
    if (sceneRasterBudget.makeRoom(size * size * 4)) canvas = createCanvasSurface(size,size);
    else canvas = null;
    if (canvas && !sceneRasterBudget.store(canvas,size*size*4,()=>{canvas.width=canvas.height=0;})) {
      canvas.width=canvas.height=0; canvas=null;
    }
    actor.ghostCanvas = canvas;
  }
  if (!canvas) {
    ctx.save(); ctx.translate(pos.x,pos.y); ctx.scale(radius,radius);
    ctx.globalAlpha *= appearance.opacity;
    if(face.tilt)ctx.rotate(face.tilt);
    drawFlowerDisc(ctx,1,appearance.palette,false,amount>0?geometry.points:null);
    drawFlowerFace(ctx,1,face,appearance.palette,{...faceOptions,detachment:amount||null});
    ctx.restore();
    return {geometry,appearance};
  }
  sceneRasterBudget.touch(canvas);
  const off = canvas.getContext('2d');
  if (!off || off.isContextLost?.()) {sceneRasterBudget.remove(canvas);return {geometry,appearance};}
  off.setTransform(1, 0, 0, 1, 0, 0); off.clearRect(0, 0, size, size);
  off.save(); off.translate(size / 2, size / 2); off.scale(size / extent, size / extent);
  if (face.tilt) off.rotate(face.tilt);
  drawFlowerDisc(off, 1, appearance.palette, false, amount > 0 ? geometry.points : null);
  off.clip();
  drawFlowerFace(off, 1, face, appearance.palette, { ...faceOptions, detachment: amount || null });
  off.restore();
  ctx.save(); ctx.globalAlpha *= appearance.opacity;
  ctx.drawImage(canvas, pos.x - radius * extent/2, pos.y - radius * extent/2, radius * extent, radius * extent);
  ctx.restore();
  return {geometry,appearance};
}

export function drawGhostComposite(ctx,pos,radius,worldRadius,time,seed,actor,face,value=GHOST_DETACHMENT_VALUE) {
  return drawDetachmentTexture(ctx,pos,radius,worldRadius,time,seed,actor,face,value,GHOST_PALETTE).geometry;
}
