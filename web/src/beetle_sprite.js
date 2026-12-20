import { drawSpriteImage } from "./sprite_raster_cache.js";
import { getSpritePhase, getLimbMotionAmount } from "./sprite_motion.js";
import { spriteLayers, spriteLayerTexture, summonedBodyPalette } from "./animated_sprite_layers.js";
import { whenVisualReady } from "./visual_assets.js";
const BEETLE_VIEWBOX_SIZE = 110;
const BEETLE_EFFECTIVE_BOX = 91.667;
const BEETLE_BASE_FACE_ANGLE = -Math.PI * 0.75;
const BEETLE_SPRITE_SCALE = 2.4;
const BEETLE_LIMB_FILL = "#333";
const BEETLE_LIMB_STROKE = "#333";
const BEETLE_LIMB_STROKE_WIDTH = 4.667;
const BEETLE_BASE_CACHE = new Map();
const SUMMONED_BODY_FILL = "#f4dc59";
const forelimbParts = [
  {
    pivot: { x: 53.25, y: 45.65 },
    direction: -1,
    path: "M57.357 43.215q-4.714-18.856-21.213-21.213 11.785 7.07 16.499 25.927z",
  },
  {
    pivot: { x: 45.65, y: 53.25 },
    direction: 1,
    path: "M43.215 57.357q-18.856-4.714-21.213-21.213 7.07 11.785 25.927 16.499z",
  },
];

let forelimbPaths = null;

export function drawBeetle(
  ctx,
  src,
  pos,
  radius,
  entityId,
  angle,
  motion,
  time,
  options = {},
) {
  const summoned = Boolean(options.summoned);
  const forwardOffset = Number.isFinite(options.forwardOffset)
    ? options.forwardOffset
    : 0;
  const spriteSize = Math.max(
    1,
    radius *
      2 *
      (BEETLE_VIEWBOX_SIZE / BEETLE_EFFECTIVE_BOX) *
      BEETLE_SPRITE_SCALE,
  );
  const spriteHalf = spriteSize * 0.5;
  const base = beetleBaseImage(src, summoned);
  const animation = beetleAnimation(entityId, motion || 0, time || 0);

  ctx.save();
  ctx.translate(pos.x, pos.y);
  if (Number.isFinite(angle)) ctx.rotate(angle - BEETLE_BASE_FACE_ANGLE);
  if (forwardOffset !== 0) {
    ctx.translate(
      Math.cos(BEETLE_BASE_FACE_ANGLE) * forwardOffset,
      Math.sin(BEETLE_BASE_FACE_ANGLE) * forwardOffset,
    );
  }

  drawForelimbs(ctx, spriteSize, animation);
  if (isImageReady(base)) {
    drawSpriteImage(ctx, base, -spriteHalf, -spriteHalf, spriteSize, spriteSize);
  } else {
    drawFallback(ctx, radius * BEETLE_SPRITE_SCALE, summoned);
  }

  ctx.restore();
}

function beetleAnimation(entityId, motion, time) {
  const activeMotion = getLimbMotionAmount(motion);
  const phase = getSpritePhase(entityId, "beetle", time, 4.8 + activeMotion * 16.5, entityId * 0.81);
  return {
    swing: Math.sin(phase) * activeMotion * 0.24,
  };
}

function drawForelimbs(ctx, spriteSize, animation) {
  const paths = getForelimbPaths();
  if (!paths) return;
  const scale = spriteSize / BEETLE_VIEWBOX_SIZE;

  ctx.save();
  ctx.scale(scale, scale);
  ctx.translate(-BEETLE_VIEWBOX_SIZE * 0.5, -BEETLE_VIEWBOX_SIZE * 0.5);
  clipSvgBounds(ctx);
  ctx.fillStyle = BEETLE_LIMB_FILL;
  ctx.strokeStyle = BEETLE_LIMB_STROKE;
  ctx.lineWidth = BEETLE_LIMB_STROKE_WIDTH;
  ctx.lineCap = "round";
  ctx.lineJoin = "round";

  for (const part of paths) {
    const amount = animation.swing * part.direction;
    drawPathAroundPivot(ctx, part.path, part.pivot, amount, () => {
      ctx.fill(part.path);
      ctx.stroke(part.path);
    });
  }
  ctx.restore();
}

function beetleBaseImage(src, summoned) {
  const cacheKey = `${src}|${summoned ? "summoned" : "normal"}`;
  let entry = BEETLE_BASE_CACHE.get(cacheKey);
  if (entry) return entry.image;

  const limbs = new Set(spriteLayers(src).filter(layer => layer.kind === "path").slice(0, 4));
  const image = spriteLayerTexture(src, `beetle-${summoned}`, layer => !limbs.has(layer),
    {palette: summoned ? summonedBodyPalette : undefined});
  entry = { image };
  BEETLE_BASE_CACHE.set(cacheKey, entry);

  return image;
}

export function prepareBeetleSprites() {
  getForelimbPaths();
  return Promise.all([
    beetleBaseImage("./assets/beetle.svg", false),
    beetleBaseImage("./assets/beetle.svg", true),
    beetleBaseImage("./assets/bandage_beetle.svg", false),
  ].map(whenVisualReady));
}

function clipSvgBounds(ctx) {
  if (typeof ctx.roundRect === "function") {
    ctx.beginPath();
    ctx.roundRect(9.167, 9.167, 91.667, 91.667, 4.167);
    ctx.clip();
    return;
  }

  ctx.beginPath();
  ctx.rect(9.167, 9.167, 91.667, 91.667);
  ctx.clip();
}

function drawPathAroundPivot(ctx, path, pivot, angle, draw) {
  ctx.save();
  ctx.translate(pivot.x, pivot.y);
  ctx.rotate(angle);
  ctx.translate(-pivot.x, -pivot.y);
  draw(path);
  ctx.restore();
}

function getForelimbPaths() {
  if (typeof Path2D === "undefined") return null;
  if (!forelimbPaths) {
    forelimbPaths = forelimbParts.map((part) => ({
      pivot: part.pivot,
      direction: part.direction,
      path: new Path2D(part.path),
    }));
  }
  return forelimbPaths;
}

function isImageReady(image) {
  return image && !image.failed && image.complete && image.naturalWidth > 0;
}

function drawFallback(ctx, radius, summoned = false) {
  ctx.fillStyle = summoned ? SUMMONED_BODY_FILL : "#905db0";
  ctx.beginPath();
  ctx.arc(radius * 0.42, radius * 0.42, radius * 0.95, 0, Math.PI * 2);
  ctx.arc(-radius * 0.12, -radius * 0.12, radius * 0.8, 0, Math.PI * 2);
  ctx.fill();
}
