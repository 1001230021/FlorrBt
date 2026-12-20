import { drawSpriteImage } from "./sprite_raster_cache.js";
import { getLimbMotionAmount, getSpritePhase } from "./sprite_motion.js";
import { spriteLayers, spriteLayerTexture } from "./animated_sprite_layers.js";
import { whenVisualReady } from "./visual_assets.js";

const ASSET = "./assets/firefly_larva.svg";
const BASE_FACE_ANGLE = -Math.PI * 0.75;
const SEGMENT_RENDER_RADIUS = 22;
const BODY_CROP_SIDE = 66;
const LEGS_CROP_SIDE = 112;
const MOUTH_CROP_SIDE = 72;
const LEG_COUNT = 6;
const MANDIBLE_COUNT = 2;
const MANDIBLE_GRAB_CLOSE_ANGLE = 0.1;
const MANDIBLE_PARTS = Object.freeze([
  // 根位置相对头部裁剪中心，两半各绕连接头壳的点转动。
  { pivot: { x: 1.7282888, y: -10.32056085 }, direction: -1 },
  { pivot: { x: -10.2343498, y: 2.18147485 }, direction: 1 },
]);
export const FireflyLarvaVisualRole = Object.freeze({
  Head: 0,
  Thorax: 1,
  Tail: 7,
});
const cache = {
  bodies: new Map(),
  legs: [],
  mouth: [],
};

export function drawFireflyLarva(
  ctx,
  pos,
  radius,
  entityId,
  angle,
  motion,
  time,
  visualVariant,
  grabbing = false,
) {
  if (!(radius > 0) || !Number.isFinite(radius)) return;
  const safeVariant = Math.max(
    FireflyLarvaVisualRole.Head,
    Math.min(FireflyLarvaVisualRole.Tail, Number(visualVariant) || 0),
  );
  const sourceSegment = sourceSegmentForVariant(safeVariant);
  const body = bodyImage(sourceSegment);
  const rotation = (Number.isFinite(angle) ? angle : 0) - BASE_FACE_ANGLE;
  const worldScale = radius / SEGMENT_RENDER_RADIUS;

  ctx.save();
  ctx.translate(pos.x, pos.y);
  ctx.rotate(rotation);

  if (safeVariant === FireflyLarvaVisualRole.Tail) drawTailGlow(ctx, radius, entityId, time);
  if (safeVariant === FireflyLarvaVisualRole.Thorax)
    drawLegs(ctx, radius, entityId, motion, time, worldScale);
  if (safeVariant === FireflyLarvaVisualRole.Head)
    drawMandibles(ctx, radius, entityId, motion, time, grabbing, worldScale);

  if (isReady(body)) {
    const size = BODY_CROP_SIDE * worldScale;
    drawSpriteImage(ctx, body, -size * 0.5, -size * 0.5, size, size);
  } else {
    drawFallbackSegment(ctx, radius, safeVariant === FireflyLarvaVisualRole.Tail);
  }
  ctx.restore();
}

function sourceSegmentForVariant(variant) {
  if (variant === FireflyLarvaVisualRole.Head) return 1;
  if (variant === FireflyLarvaVisualRole.Thorax) return 2;
  if (variant === FireflyLarvaVisualRole.Tail) return 5;
  // 部件保留真实节序号，复用中段贴图时不改变快照深度顺序。
  return 3 + ((Math.max(2, Math.trunc(variant)) - 2) & 1);
}

export function prepareFireflyLarvaSprites() {
  const jobs = [];
  for (let segment = 1; segment <= 5; segment += 1)
    jobs.push(whenVisualReady(bodyImage(segment)));
  for (let limb = 0; limb < LEG_COUNT; limb += 1)
    jobs.push(whenVisualReady(legImage(limb)));
  for (let part = 0; part < MANDIBLE_COUNT; part += 1)
    jobs.push(whenVisualReady(mouthImage(part)));
  return Promise.all(jobs);
}

function inPart(layer, id) {
  return layer.id === id || layer.groups?.some(group => group.id === id);
}

function croppedPart(key, segment, side, filter) {
  const id = `segment-${segment}`;
  const segmentLayer = spriteLayers(ASSET).find(layer => inPart(layer, id));
  const group = segmentLayer?.groups.find(group => group.id === id);
  if (!group?.data?.center) return null;
  const [x, y] = group.data.center.split(/[\s,]+/).map(Number);
  const [a, b, c, d, tx, ty] = group.transform;
  const viewBox = [a*x + c*y + tx - side/2, b*x + d*y + ty - side/2, side, side];
  return spriteLayerTexture(ASSET, key, filter, {viewBox});
}

function bodyImage(segment) {
  if (!cache.bodies.has(segment)) {
    cache.bodies.set(segment, croppedPart(`larva-segment-${segment}`, segment, BODY_CROP_SIDE, layer =>
      inPart(layer, `segment-${segment}`) || inPart(layer, `use${9 + segment}`) ||
      (segment === 5 && inPart(layer, "tail-glow"))));
  }
  return cache.bodies.get(segment);
}

function legImage(index) {
  if (!cache.legs[index]) {
    const leg = spriteLayers(ASSET).filter(layer => inPart(layer, "legs"))[index];
    cache.legs[index] = croppedPart(`larva-leg-${index}`, 2, LEGS_CROP_SIDE, layer => layer === leg);
  }
  return cache.legs[index];
}

function mouthImage(index) {
  return cache.mouth[index] ||= croppedPart(`larva-mandible-${index}`, 1, MOUTH_CROP_SIDE, layer =>
    inPart(layer, "mandibles") && inPart(layer, `use${index + 1}`));
}

function drawLegs(ctx, radius, entityId, motion, time, worldScale) {
  const amount = getLimbMotionAmount(motion);
  const phase = getSpritePhase(
    entityId || 0,
    "firefly-larva-legs",
    time || 0,
    4.4 + amount * 7.2,
    (entityId || 0) * 0.31,
  );
  const size = LEGS_CROP_SIDE * worldScale;
  for (let index = 0; index < LEG_COUNT; index += 1) {
    const image = legImage(index);
    if (!isReady(image)) continue;
    const side = index < LEG_COUNT / 2 ? -1 : 1;
    const pair = index % 3;
    const swing =
      Math.sin(phase + pair * Math.PI * 0.72 + side * 0.35) *
      amount *
      0.19 *
      side;
    ctx.save();
    ctx.rotate(swing);
    drawSpriteImage(ctx, image, -size * 0.5, -size * 0.5, size, size);
    ctx.restore();
  }
}

function drawMandibles(ctx, radius, entityId, motion, time, grabbing, worldScale) {
  const amount = getLimbMotionAmount(motion);
  const phase = getSpritePhase(
    entityId || 0,
    "firefly-larva-mouth",
    time || 0,
    5.2 + amount * 19.5,
    (entityId || 0) * 0.73,
  );
  // 沿用兵蚁镜像根旋转，抓取时停在略闭合姿态，不拉伸贴图。
  const rotation = grabbing
    ? MANDIBLE_GRAB_CLOSE_ANGLE
    : Math.sin(phase) * amount * 0.22 * 0.35;
  const size = MOUTH_CROP_SIDE * worldScale;
  for (let index = 0; index < MANDIBLE_COUNT; index += 1) {
    const image = mouthImage(index);
    if (!isReady(image)) continue;
    const part = MANDIBLE_PARTS[index];
    const pivotX = part.pivot.x * worldScale;
    const pivotY = part.pivot.y * worldScale;
    ctx.save();
    ctx.translate(pivotX, pivotY);
    ctx.rotate(rotation * part.direction);
    ctx.translate(-pivotX, -pivotY);
    drawSpriteImage(ctx, image, -size * 0.5, -size * 0.5, size, size);
    ctx.restore();
  }
}

function drawTailGlow(ctx, radius, entityId, time) {
  const pulse = 1 + Math.sin((time || 0) * 4.4 + (entityId || 0) * 0.83) * 0.06;
  const glow = Math.max(1, radius * 1.45 * pulse);
  const gradient = ctx.createRadialGradient(0, 0, radius * 0.12, 0, 0, glow);
  gradient.addColorStop(0, "rgba(249, 236, 119, 0.58)");
  gradient.addColorStop(0.45, "rgba(202, 191, 96, 0.25)");
  gradient.addColorStop(1, "rgba(202, 191, 96, 0)");
  ctx.fillStyle = gradient;
  ctx.beginPath();
  ctx.arc(0, 0, glow, 0, Math.PI * 2);
  ctx.fill();
}

function drawFallbackSegment(ctx, radius, tail) {
  ctx.fillStyle = tail ? "#555" : "#454545";
  ctx.strokeStyle = "#292929";
  ctx.lineWidth = Math.max(1.2, radius * 0.13);
  ctx.beginPath();
  ctx.arc(0, 0, radius, 0, Math.PI * 2);
  ctx.fill();
  ctx.stroke();
}

function isReady(image) {
  return image && !image.failed && image.complete && image.naturalWidth > 0;
}
