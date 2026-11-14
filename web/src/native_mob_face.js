import { stepFlowerFace } from './flower_renderer.js';

// Digger 的眼窝、瞳孔和边框从自身 SVG 提取，Ghost 直接使用 Flower 模板。
const specs = {
  digger: { eyes: [3, 7], pupils: [5, 9], frames: [6, 10], clips: ['b', 'c'], pupilCenters: [[49.167, 49.167], [65.5, 49.167]], mouth: 11 },
};
function sourcePath(node) {
  if (!node) return null;
  const matrix = node.transform?.baseVal?.consolidate()?.matrix;
  return { path: new Path2D(node.getAttribute('d') || ''), fill: node.getAttribute('fill') || '#000',
    stroke: node.getAttribute('stroke'), width: Number(node.getAttribute('stroke-width')) || 1,
    join: node.getAttribute('stroke-linejoin') || 'round', cap: node.getAttribute('stroke-linecap') || 'round',
    matrix: matrix && [matrix.a, matrix.b, matrix.c, matrix.d, matrix.e, matrix.f] };
}
export function prepareNativeFace(root, key) {
  const spec = specs[key];
  if (!spec) return null;
  const paths = [...root.querySelectorAll('path')];
  return { key, spec, eyes: spec.eyes.map(i => sourcePath(paths[i])), pupils: spec.pupils.map(i => sourcePath(paths[i])),
    frames: spec.frames.map(i => sourcePath(paths[i])), clips: spec.clips.map(id =>
      sourcePath([...root.querySelectorAll('clipPath')].find(n => n.id === id)?.querySelector('path'))),
    mouth: sourcePath(paths[spec.mouth]) };
}
function paint(ctx, source) {
  if (!source) return;
  ctx.save();
  if (source.matrix) ctx.transform(...source.matrix);
  if (source.fill !== 'none') { ctx.fillStyle = source.fill; ctx.fill(source.path); }
  if (source.stroke && source.stroke !== 'none') {
    ctx.strokeStyle = source.stroke; ctx.lineWidth = source.width; ctx.lineJoin = source.join; ctx.lineCap = source.cap;
    ctx.stroke(source.path);
  }
  ctx.restore();
}

export function nativeFaceState(actor, p, angle, time, inert = false) {
  // 同一帧的命中闪光、画像与本体重绘不能重复推进表情。
  if (actor.faceTime === time && actor.face) return actor.face;
  const dt = inert ? 0 : Math.max(0, Math.min(.1, time - (actor.faceTime ?? time)));
  const target = { attacking: p.action === 1 || p.action === 2,
    defending: p.action === 8, dead: p.action === 9,
    lookX: inert ? 0 : Math.cos(p.aimAngle ?? angle), lookY: inert ? -.65 : Math.sin(p.aimAngle ?? angle) };
  actor.face = stepFlowerFace(actor.face, target, dt);
  actor.faceTime = time;
  return actor.face;
}

export function drawNativeFace(ctx, source, face) {
  if (!source || !face) return;
  for (let i = 0; i < 2; i++) {
    ctx.save();
    // 攻击眉压裁在各自原生眼窝内，不用黄色花朵覆盖脸盘。
    const clip = source.clips[i];
    if (clip) ctx.clip(clip.path);
    if (face.brow > 0) {
      const centerX = i ? 63.167 : 46.833;
      ctx.beginPath(); ctx.moveTo(centerX - 5, 43 + face.brow * (i ? 12 : 1));
      ctx.lineTo(centerX + 5, 43 + face.brow * (i ? 1 : 12));
      ctx.lineTo(centerX + 5, 58); ctx.lineTo(centerX - 5, 58); ctx.closePath(); ctx.clip();
    }
    paint(ctx, source.eyes[i]);
    ctx.save();
    // 源图瞳孔偏向不同方向；先抵消内置偏移再使用共享表情追踪量。
    const original = source.spec.pupilCenters[i];
    ctx.translate((i ? 63.167 : 46.833) - original[0] + face.eyeX * .65,
      49.167 - original[1] + face.eyeY * .65);
    paint(ctx, source.pupils[i]); ctx.restore();
    // 眼框也受攻击斜边裁剪，避免完整椭圆轮廓穿出被压低的眼睛。
    paint(ctx, source.frames[i]);
    ctx.restore();
  }
  // 沿用原生嘴角、线宽、颜色，只改变二次曲线控制点以表达攻、防、普通。
  const controlY = face.dead ? 67 : 66.667 + (face.mouth - 10) * .68;
  ctx.save(); ctx.strokeStyle = source.mouth.stroke; ctx.lineWidth = source.mouth.width;
  ctx.lineJoin = source.mouth.join; ctx.lineCap = source.mouth.cap;
  ctx.beginPath(); ctx.moveTo(48, 66.667); ctx.quadraticCurveTo(55, controlY, 62, 66.667); ctx.stroke();
  ctx.restore();
}
