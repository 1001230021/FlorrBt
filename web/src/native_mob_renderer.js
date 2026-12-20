import { createReferenceTexture, getReferenceTexture } from './reference_textures.js';
import { layerBounds } from './petal_svg.js';
import { drawSpriteImage } from './sprite_raster_cache.js';
import { nativeRigDefinition } from './native_mob_rigs.js';
import { prepareNativeFace, nativeFaceState, drawNativeFace } from './native_mob_face.js';
import { drawGhostComposite } from './native_ghost_renderer.js';

const rigs = new Map();
const finite = (n, fallback = 0) => Number.isFinite(n) ? n : fallback;
const clamp = (n, a = 0, b = 1) => Math.max(a, Math.min(b, finite(n)));

// 由原 SVG 的二次曲线取子曲线；不读取错误的独立 LeechBody 文件。
export function leechCurveSlice(t0, t1) {
  const start = [31.43, 31.43], control = [40.858, 69.142], end = [78.57, 78.57];
  const at = t => start.map((v, i) => (1 - t) ** 2 * v + 2 * (1 - t) * t * control[i] + t ** 2 * end[i]);
  const a = at(t0), b = at(t1), derivative = start.map((v, i) => 2 * ((1 - t0) * (control[i] - v) + t0 * (end[i] - control[i])));
  const q = a.map((v, i) => v + derivative[i] * (t1 - t0) / 2);
  return { d: `M${a.join(' ')}Q${q.join(' ')} ${b.join(' ')}`, start: a, control: q, end: b,
    anchor: at((t0 + t1) / 2) };
}
function jointSegments(d) {
  // MechaCrab 八条腿均为 M/相对 m 后的两条折线，保留各自源坐标和原描边。
  const values = (d.match(/[-+]?(?:\d*\.\d+|\d+\.?\d*)/g) || []).map(Number);
  if (values.length !== 6) throw new Error(`机械蟹关节路径不符合已核验拓扑: ${d}`);
  const [x, y, a, b, c, e] = values;
  const relativeFirst = d[0] === 'm';
  const knee = relativeFirst ? [x + a, y + b] : [a, b];
  const foot = [knee[0] + c, knee[1] + e];
  return { hip: [x, y], knee, upper: `M${x} ${y}L${knee.join(' ')}`, lower: `M${knee.join(' ')}L${foot.join(' ')}` };
}
function nativeLayer(reference, entry, name, indices, replacements) {
  const keep = new Set(indices);
  const filter = layer => !layer.isLabel && keep.has(layer.cleanPathIndex);
  const raw = layerBounds(reference.layers.filter(filter));
  if (!raw) throw new Error(`Missing geometry for ${entry.key}/${name}`);
  // Padding keeps strokes and caps inside the rotated part surface.
  const box = {x: raw[0] - 12, y: raw[1] - 12, w: raw[2] + 24, h: raw[3] + 24};
  const rasterScale = Math.min(4, 1024 / Math.max(box.w, box.h));
  const image = createReferenceTexture(entry.asset, {
    filter, viewBox: [box.x, box.y, box.w, box.h], ignoreCardClip: true,
    width: Math.ceil(box.w * rasterScale), height: Math.ceil(box.h * rasterScale),
    pathOverride: replacements && (layer => replacements[layer.cleanPathIndex]),
    cacheKey: `rig/${entry.key}/${name}`,
  });
  if (!image) throw new Error(`Cannot draw ${entry.key}/${name}`);
  return {name, paths: indices, box, image};
}

export function nativeMobRig(entry, bodyPart = 0) {
  const key = `${entry.key}/${bodyPart > 0 ? 'body' : 'head'}`;
  if (rigs.has(key)) return rigs.get(key);
  const definition = nativeRigDefinition(entry, bodyPart);
  const result = {definition, ready: false, parts: [], limbs: [], layers: [], body: null, error: null};
  result.promise = Promise.resolve(result);
  rigs.set(key, result);
  if (!definition) return result;
  if (definition.procedural) { result.ready = true; return result; }
  if (typeof Path2D === 'undefined') return result;
  try {
    const reference = getReferenceTexture(entry.asset);
    if (!reference) throw new Error(`Missing geometry for ${entry.key}`);
    const paths = new Map(reference.layers.filter(p => p.cleanPathIndex != null)
      .map(p => [p.cleanPathIndex, p]));
    const layer = (name, indices, replacements) => {
      const part = nativeLayer(reference, entry, name, indices, replacements);
      result.layers.push(part); return part;
    };
    result.face = prepareNativeFace(reference, paths, definition.face);
    let replacements;
    if (definition.leech) {
      const tip = leechCurveSlice(0, .0001);
      replacements = {2: tip.d, 3: tip.d};
      result.leechStrokes = [2,3].map(i => ({color: paths.get(i).stroke, width: paths.get(i).lineWidth / 8.3335}));
      result.definition = {...definition, anchor: tip.start, bodyRadius: 8.3335};
    }
    if (definition.underBody?.length) result.underBodyLayer = layer('under-body', definition.underBody);
    const segment = bodyPart > 0 ? 'body' : 'head';
    if (definition.body.length) {
      result.bodyLayer = layer(`${segment}-core`, definition.body, replacements);
      result.body = result.bodyLayer.image;
    }
    for (const part of definition.parts) {
      const item = {...part};
      if (definition.leech) item.vector = part.paths.map(i => sourceVector(paths.get(i)));
      else if (part.joint) {
        const i = part.paths[0], split = jointSegments(paths.get(i).d);
        item.pivot = split.hip; item.knee = split.knee;
        item.layer = layer(`${part.name}-upper`, part.paths, {[i]:split.upper});
        item.lower = layer(`${part.name}-lower`, part.paths, {[i]:split.lower});
      } else item.layer = layer(`${segment}-${part.name}`, part.paths);
      result.parts.push(item);
    }
    result.limbs = result.parts;
    result.ready = true;
  } catch (error) { result.error = String(error); }
  return result;
}

// 姿态与 incarnation 一起保存，同帧多通道复用；变速时相位不跳变。
export function nativeMobPose(definition, entity, actor, p, time, inert = false) {
  const motion = inert ? 0 : clamp(entity.motionBlend);
  const speed = inert ? 0 : Math.hypot(finite(entity.snapshotVelocity?.x), finite(entity.snapshotVelocity?.y));
  const rate = definition.spin === 'starfish' ? .12 + Math.min(10, speed / Math.max(1, entity.snapshot.radius) * .8) :
    definition.spin === 'square' ? .65 : 4.8 + motion * 16.5;
  if (actor.poseTime === undefined) { actor.poseTime = time; actor.phase = (entity.snapshot.entityId % 101) * .61; actor.spin = 0; actor.poseRate = rate; }
  const dt = inert ? 0 : clamp(time - actor.poseTime, 0, .1);
  actor.phase += dt * (4.8 + motion * 16.5);
  actor.spin += dt * (rate + actor.poseRate) / 2;
  actor.poseRate = rate; actor.poseTime = time;
  const phase = inert ? 0 : actor.phase;
  const action = p.action;
  const progress = clamp(p.progress);
  return { phase, motion, speed, action, progress,
    rotation: definition.spin && !inert ? actor.spin : 0,
    recoil: definition.recoil && action === 2 ? Math.sin(progress * Math.PI) * .04 : 0,
    angle: finite(entity.renderAngle, finite(entity.snapshot.angle)),
    aim: finite(p.aimAngle, finite(entity.snapshot.angle)),
    partAngle(part) {
      if (inert) return 0;
      const wave = Math.sin(phase + part.phase), side = part.side;
      const attack = action === 1 ? progress : action === 2 ? 1 - progress : action === 3 ? (1 - progress) * .3 : 0;
      switch (part.motion) {
        case 'leg': return wave * motion * .22;
        case 'wing': return Math.sin(phase * 3.8) * (.14 + motion * .34) * side;
        case 'antenna': return Math.sin(phase * .45 + part.phase) * (.025 + motion * .045) * side;
        case 'mandible': return side * (.045 * wave * motion + attack * .38 - (action === 8 ? .13 : 0));
        case 'head': return wave * motion * .045;
        case 'tail': return side * (Math.sin(phase * .6) * .06 * motion + attack * .22);
        case 'gear': return time*(definition.gearSpeed || 2.2)%(Math.PI*2);
        case 'foliage': return Math.sin(phase * .23 + part.phase) * .018;
        case 'shell-foot': return Math.sin(phase * .35) * motion * .075 + attack * .12;
        case 'scrap': return attack * Math.sin(progress * Math.PI * 3) * .12;
        case 'turret': case 'laser': return Math.atan2(Math.sin(this.aim - this.angle), Math.cos(this.aim - this.angle));
        default: return 0;
      }
    } };
}
function drawLayer(ctx, layer) {
  const { image, box } = layer;
  if (image?.complete && image.naturalWidth > 0 && !image.failed)
    drawSpriteImage(ctx, image, box.x, box.y, box.w, box.h);
}
function sourceVector(layer) {
  return {path: new Path2D(layer.d), fill: layer.fill, stroke: layer.stroke,
    width: layer.lineWidth, cap: layer.lineCap, join: layer.lineJoin};
}
function drawVector(ctx,shapes) {
  for(const shape of shapes){
    if(shape.fill!=='none'){ctx.fillStyle=shape.fill;ctx.fill(shape.path);}
    if(shape.stroke!=='none'){ctx.strokeStyle=shape.stroke;ctx.lineWidth=shape.width;ctx.lineCap=shape.cap;ctx.lineJoin=shape.join;ctx.stroke(shape.path);}
  }
}
function drawPart(ctx, part, pose) {
  if (part.motion === 'laser' && pose.action !== 2) return;
  const angle = pose.partAngle(part), [x, y] = part.pivot;
  ctx.save(); ctx.translate(x, y); ctx.rotate(angle); ctx.translate(-x, -y);
  if (part.motion === 'laser' && Number.isFinite(pose.laserScale)) {
    ctx.translate(x,y);ctx.rotate(pose.laserFacing);ctx.scale(pose.laserScale,1);
    ctx.rotate(-pose.laserFacing);ctx.translate(-x,-y);
  }
  if(part.vector)drawVector(ctx,part.vector);else drawLayer(ctx, part.layer);
  if (part.lower) {
    const kneeAngle = Math.sin(pose.phase + part.phase + .9) * pose.motion * .28;
    ctx.translate(...part.knee); ctx.rotate(kneeAngle); ctx.translate(-part.knee[0], -part.knee[1]);
    drawLayer(ctx, part.lower);
  }
  ctx.restore();
}
function drawTeleportCircle(ctx, radius, p) {
  if (p.action !== 6) return;
  ctx.save(); ctx.strokeStyle = '#ed202f'; ctx.lineWidth = Math.max(1.5, radius * .045);
  ctx.globalAlpha *= .9;
  const r = radius * 1.42;
  ctx.beginPath(); ctx.arc(0, 0, r, 0, Math.PI * 2); ctx.stroke();
  ctx.beginPath();
  for (let i = 0; i <= 5; i++) {
    const a = -Math.PI / 2 + (i * 2 % 5) * Math.PI * 2 / 5;
    if (!i) ctx.moveTo(Math.cos(a) * r, Math.sin(a) * r); else ctx.lineTo(Math.cos(a) * r, Math.sin(a) * r);
  }
  ctx.stroke(); ctx.restore();
}

export function drawNativeMob(ctx, entry, entity, actor, p, { pos, radius, time, inert = false, bodyPart = 0, hideBody = false, facingAngle = null, detachmentValue = null }) {
  const loaded = nativeMobRig(entry, bodyPart), definition = loaded.definition;
  if (!definition || !loaded.ready) return true;
  const pose = nativeMobPose(definition, entity, actor, p, time, inert);
  if(Number.isFinite(facingAngle))pose.angle=facingAngle;
  const beam = loaded.parts.find(part=>part.motion==='laser');
  if (beam && Number.isFinite(entity.snapshot.runtimeValue)) {
    const box=beam.layer.box,[x,y]=beam.pivot,dx=Math.cos(definition.facing),dy=Math.sin(definition.facing);
    const sourceLength=Math.max(...[box.x,box.x+box.w].flatMap(a=>[box.y,box.y+box.h].map(b=>(a-x)*dx+(b-y)*dy)));
    pose.laserScale=entity.snapshot.runtimeValue*definition.bodyRadius/Math.max(1,entity.snapshot.radius)/Math.max(1,sourceLength);
    pose.laserFacing=definition.facing;
  }
  const face = definition.face && nativeFaceState(actor, p, pose.angle, time, inert);
  if (definition.procedural === 'ghost') {
    drawGhostComposite(ctx, pos, radius, entity.snapshot.radius, inert ? 0 : time,
      entity.snapshot.entityId, actor, face, Number.isFinite(detachmentValue)
        ? detachmentValue : entity.snapshot.pallid?.detachment);
    return true;
  }
  ctx.save(); ctx.translate(pos.x, pos.y);
  if (definition.teleport) drawTeleportCircle(ctx, radius, p);
  ctx.rotate(definition.face ? 0 : pose.angle - definition.facing + pose.rotation);
  if (definition.recoil && pose.recoil) ctx.translate(Math.cos(definition.facing) * -radius * pose.recoil, Math.sin(definition.facing) * -radius * pose.recoil);
  const scale = radius / definition.bodyRadius;
  ctx.scale(scale, scale); ctx.translate(-definition.anchor[0], -definition.anchor[1]);
  if (loaded.underBodyLayer && !hideBody) drawLayer(ctx, loaded.underBodyLayer);
  for (const part of loaded.parts) if (part.z !== 'over') drawPart(ctx, part, pose);
  if (loaded.bodyLayer && !hideBody) drawLayer(ctx, loaded.bodyLayer);
  for (const part of loaded.parts) if (part.z === 'over') drawPart(ctx, part, pose);
  if (loaded.face) {
    // Digger 脸盘不跟随移动朝向，仅齿轮自身旋转。
    drawNativeFace(ctx, loaded.face, face);
  }
  ctx.restore(); return true;
}
