import { drawFlowerDisc, drawFlowerFace } from './flower_renderer.js';

const TAU = Math.PI * 2;
export const GHOST_PALETTE = Object.freeze({ fill: '#cfcfcf', border: '#a6a6a6' });
const fract = n => n - Math.floor(n);
const hash = n => fract(Math.sin(n * 127.1 + 311.7) * 43758.5453) * 2 - 1;
const smooth = t => t * t * (3 - 2 * t);
export const GHOST_ROTATION_SPEED=.065;
function noise(seed, time) {
  const t = Math.floor(time), blend = smooth(time - t);
  return hash(seed + t * 19.19) * (1 - blend) + hash(seed + (t + 1) * 19.19) * blend;
}
function centeredNoise(seed,time) {
  return (noise(seed,time)+noise(seed+17.37,time)+noise(seed+43.91,time))/3;
}
// 边数以世界半径缓慢增长且封顶；每个锚点只在自己的局部邻域游动。
export function ghostGeometry(worldRadius = 36, time = 0, seed = 0) {
  const count = Math.max(10, Math.min(22, 10 + Math.floor(Math.log2(Math.max(1, worldRadius / 36)) * 2)));
  const points = Array.from({ length: count }, (_, i) => {
    const angle = i * TAU / count + time * GHOST_ROTATION_SPEED;
    // 不同顶点错开噪声周期；平均多个独立样本，让摆动更常停在局部范围中间。
    const phase=i*.61803398875+(hash(seed*.137+i*9.2)+1)*.25;
    const radial = 1 + centeredNoise(seed * .17 + i * 7.31, time * .7+phase) * .15
      + centeredNoise(seed * .23 + i * 3.71, time * 1.6+phase*1.37) * .025;
    // 仅改变半径，避免切向抖动改变各顶点的公转角速度。
    return { x: Math.cos(angle) * radial,y: Math.sin(angle) * radial };
  });
  return { count, points };
}

export function drawGhostComposite(ctx, pos, radius, worldRadius, time, seed, actor, face) {
  // 每个 incarnation 复用一张离屏画布；所有身体/脸先不透明画入，再仅一次透明混合。
  const transform=ctx.getTransform?.();
  const pixelRatio=Math.max(.75,Math.min(4,transform?Math.max(Math.hypot(transform.a,transform.b),Math.hypot(transform.c,transform.d)):globalThis.devicePixelRatio||1));
  const extent = 2.7;
  const size = Math.max(32, Math.min(1024, Math.ceil(radius * extent * pixelRatio)));
  const canvas = actor.ghostCanvas ||= document.createElement('canvas');
  if (canvas.width !== size || canvas.height !== size) canvas.width = canvas.height = size;
  const off = canvas.getContext('2d'); off.setTransform(1, 0, 0, 1, 0, 0); off.clearRect(0, 0, size, size);
  off.save(); off.translate(size / 2, size / 2); off.scale(size / extent, size / extent);
  const geometry = ghostGeometry(worldRadius, time, seed);
  drawFlowerDisc(off, 1, GHOST_PALETTE, false, geometry.points);
  drawFlowerFace(off, 1, face, GHOST_PALETTE);
  off.restore();
  ctx.save(); ctx.globalAlpha *= .62;
  ctx.drawImage(canvas, pos.x - radius * extent/2, pos.y - radius * extent/2, radius * extent, radius * extent);
  ctx.restore();
  return geometry;
}
