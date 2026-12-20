import { drawSpriteImage } from "./sprite_raster_cache.js";
import { spriteLayers, spriteLayerTexture } from "./animated_sprite_layers.js";
import { createReferenceTexture } from "./reference_textures.js";
import { parseSvgPathEndpoints } from "./visual_assets.js";
import { getSpritePhase, getLimbMotionAmount } from "./sprite_motion.js";
const SVG_VIEWBOX_SIZE = 110;
const SVG_CLIP_X = 9.167;
const SVG_CLIP_SIZE = 91.667;
const ANT_BASE_FACE_ANGLE = -Math.PI * 0.75;
const ANT_CARRY_FORELIMB_ANGLE = 0.28;
const ROCK_FILL = "#777";
const ROCK_STROKE = "#606060";
const ROCK_EDGE_WIDTH = 5.2;
const ROCK_VISUAL_SCALE = 1.18;
const SANDSTORM_VISUAL_SCALE = 1.2;
const PORTAL_VISUAL_SCALE = 2.15;
const ANT_EGG_VISUAL_SCALE = 4.4;
const FULL_ANT_VISUAL_SCALE = 5.65;
const SOLDIER_ANT_VISUAL_SCALE = SVG_VIEWBOX_SIZE / 19;
const BABY_ANT_VISUAL_SCALE = 7.37;
const OVERMIND_VISUAL_SCALE = 4.1;
const LEAF_PIECE_VISUAL_SCALE = 3.1;
const DANDELION_VISUAL_SCALE = 4;
const DANDELION_BASE_IMAGE_ANGLE_OFFSET = Math.PI * 0.5;
const PART_CACHE = new Map();
const ROCK_SHAPE_CACHE = new Map();

// 贴图尺寸为半径四倍，视觉半径约为碰撞半径两倍。
const BUBBLE_VISUAL_SCALE = 4.0;
const BUBBLE_FALLBACK_FILL = "rgba(255, 255, 255, 0.34)";
const BUBBLE_FALLBACK_STROKE = "rgba(255, 255, 255, 0.7)";

export function drawBubble(ctx, pos, radius, entityId) {
  if (!(radius > 0) || !Number.isFinite(radius)) return;
  const image = createReferenceTexture("./assets/bubble.svg");
  // 服务端出生时已将半径随机变化写入快照，客户端不再随机。
  const size = Math.max(1, radius * BUBBLE_VISUAL_SCALE);
  const half = size * 0.5;

  ctx.save();
  ctx.translate(pos.x, pos.y);
  if (isImageReady(image)) {
    drawSpriteImage(ctx, image, -half, -half, size, size);
  } else {
    ctx.strokeStyle = BUBBLE_FALLBACK_STROKE;
    ctx.fillStyle = BUBBLE_FALLBACK_FILL;
    ctx.lineWidth = Math.max(1.2, size * 0.06);
    ctx.beginPath();
    ctx.arc(0, 0, half, 0, Math.PI * 2);
    ctx.fill();
    ctx.stroke();
  }
  ctx.restore();
}

export function drawRock(ctx, pos, radius, entityId, worldRadius = radius) {
  if (!(radius > 0) || !Number.isFinite(radius)) return;
  const points = rockShapePoints(entityId, worldRadius);
  const visualRadius = radius * ROCK_VISUAL_SCALE;

  ctx.save();
  ctx.translate(pos.x, pos.y);
  ctx.lineJoin = "miter";
  ctx.lineCap = "butt";
  ctx.miterLimit = 2.6;
  ctx.lineWidth = Math.max(1.2, Math.min(ROCK_EDGE_WIDTH, visualRadius * 0.38));
  ctx.fillStyle = ROCK_FILL;
  ctx.strokeStyle = ROCK_STROKE;
  ctx.beginPath();
  points.forEach((point, index) => {
    const x = point.x * visualRadius;
    const y = point.y * visualRadius;
    if (index === 0) ctx.moveTo(x, y);
    else ctx.lineTo(x, y);
  });
  ctx.closePath();
  ctx.fill();
  ctx.stroke();
  ctx.restore();
}

function rockShapePoints(entityId, worldRadius) {
  const radiusKey = Math.max(1, Math.round((worldRadius || 1) * 10));
  const cacheKey = `${entityId || 0}:${radiusKey}`;
  const cached = ROCK_SHAPE_CACHE.get(cacheKey);
  if (cached) return cached;

  const seed =
    (((entityId || 0) + 1) * 2654435761 + radiusKey * 1597334677) >>> 0;
  const rng = seededRng(seed);
  const size01 = clamp01((Math.max(0, worldRadius || 0) - 28) / 240);
  const pointCount =
    10 + Math.floor(size01 * 12) + Math.floor(rng() * (3 + size01 * 4));
  const angleOffset = rng() * Math.PI * 2;
  const angleJitter = 0.04 + size01 * 0.13;
  const radialJitter = 0.045 + size01 * 0.18;
  const points = [];

  for (let i = 0; i < pointCount; i += 1) {
    const t = i / pointCount;
    let angle = angleOffset + t * Math.PI * 2 + (rng() - 0.5) * angleJitter;
    if (size01 > 0.25 && rng() < size01 * 0.35) {
      const snap = Math.PI / (4 + Math.floor(rng() * 3));
      angle = Math.round(angle / snap) * snap + (rng() - 0.5) * 0.025;
    }

    const wave =
      Math.sin(t * Math.PI * (4 + Math.floor(size01 * 4)) + seed * 0.000001) *
      (0.025 + size01 * 0.035);
    let radial = 0.92 + wave + (rng() - 0.5) * radialJitter;
    if (rng() < size01 * 0.28) radial -= rng() * (0.08 + size01 * 0.08);
    if (rng() < size01 * 0.18) radial += rng() * 0.045;
    radial = Math.max(0.72 + (1 - size01) * 0.12, Math.min(0.995, radial));
    points.push({ x: Math.cos(angle) * radial, y: Math.sin(angle) * radial });
  }

  ROCK_SHAPE_CACHE.set(cacheKey, points);
  if (ROCK_SHAPE_CACHE.size > 640)
    ROCK_SHAPE_CACHE.delete(ROCK_SHAPE_CACHE.keys().next().value);
  return points;
}

export function drawBabyAnt(ctx, pos, radius, entityId, angle, motion, time) {
  drawGardenAnt(ctx, pos, radius, entityId, angle, motion, time, {
    src: "./assets/baby_ant.svg",
    sizeScale: BABY_ANT_VISUAL_SCALE,
    forelimbAmplitude: 0.18,
  });
}

export function drawWorkerAnt(ctx, pos, radius, entityId, angle, motion, time) {
  drawGardenAnt(ctx, pos, radius, entityId, angle, motion, time, {
    src: "./assets/worker_ant.svg",
    sizeScale: 5.83,
    forelimbAmplitude: 0.18,
  });
}

export function drawLeafcutterSoldier(
  ctx,
  pos,
  radius,
  entityId,
  angle,
  motion,
  time,
  carryingLeafPiece,
) {
  drawGardenAnt(ctx, pos, radius, entityId, angle, motion, time, {
    src: "./assets/soldier_leafcutter_ant.svg",
    sizeScale: SOLDIER_ANT_VISUAL_SCALE,
    forelimbAmplitude: 0.22,
    carryingLeafPiece: Boolean(carryingLeafPiece),
  });
}

export function drawQueenAnt(ctx, pos, radius, entityId, angle, motion, time) {
  drawGardenAnt(ctx, pos, radius, entityId, angle, motion, time, {
    src: "./assets/queen_ant.svg",
    sizeScale: 4.3,
    forelimbAmplitude: 0.28,
  });
}

export function drawAntEggMob(ctx, pos, radius, variant = "normal") {
  const src =
    variant === "fire"
      ? "./assets/fire_ant_egg.svg"
      : variant === "termite"
        ? "./assets/termite_egg.svg"
        : "./assets/ant_egg.svg";
  drawGardenTexture(ctx, src, pos, radius, undefined, {
    sizeScale: ANT_EGG_VISUAL_SCALE,
  });
}

export function drawLeafPiece(ctx, pos, radius, entityId, angle) {
  if (!(radius > 0) || !Number.isFinite(radius)) return;
  const variant = (stableHash(entityId || 0) % 4) + 1;
  const image = createReferenceTexture(`./assets/leaf_piece_${variant}.svg`);
  const size = Math.max(1, radius * LEAF_PIECE_VISUAL_SCALE);
  const half = size * 0.5;
  const fallbackAngle =
    (stableHash((entityId || 0) + 0x9e3779b9) / 0xffffffff) * Math.PI * 2;

  ctx.save();
  ctx.translate(pos.x, pos.y);
  ctx.rotate(Number.isFinite(angle) ? angle : fallbackAngle);
  if (isImageReady(image)) {
    drawSpriteImage(ctx, image, -half, -half, size, size);
  } else {
    drawFallbackLeafPiece(ctx, radius);
  }
  ctx.restore();
}

export function drawBabyFireAnt(
  ctx,
  pos,
  radius,
  entityId,
  angle,
  motion,
  time,
) {
  drawGardenAnt(ctx, pos, radius, entityId, angle, motion, time, {
    src: "./assets/baby_fire_ant.svg",
    sizeScale: BABY_ANT_VISUAL_SCALE,
    forelimbAmplitude: 0.18,
  });
}

export function drawWorkerFireAnt(
  ctx,
  pos,
  radius,
  entityId,
  angle,
  motion,
  time,
) {
  drawGardenAnt(ctx, pos, radius, entityId, angle, motion, time, {
    src: "./assets/worker_fire_ant.svg",
    sizeScale: 5.3,
    forelimbAmplitude: 0.18,
  });
}

export function drawFireQueenAnt(
  ctx,
  pos,
  radius,
  entityId,
  angle,
  motion,
  time,
) {
  drawGardenAnt(ctx, pos, radius, entityId, angle, motion, time, {
    src: "./assets/fire_queen_ant.svg",
    sizeScale: 4.3,
    forelimbAmplitude: 0.28,
  });
}

export function drawBabyTermite(
  ctx,
  pos,
  radius,
  entityId,
  angle,
  motion,
  time,
) {
  drawGardenAnt(ctx, pos, radius, entityId, angle, motion, time, {
    src: "./assets/baby_termite.svg",
    sizeScale: BABY_ANT_VISUAL_SCALE,
    forelimbAmplitude: 0.18,
  });
}

export function drawWorkerTermite(
  ctx,
  pos,
  radius,
  entityId,
  angle,
  motion,
  time,
) {
  drawGardenAnt(ctx, pos, radius, entityId, angle, motion, time, {
    src: "./assets/worker_termite.svg",
    sizeScale: 5.3,
    forelimbAmplitude: 0.18,
  });
}

export function drawSoldierFireAntMob(
  ctx,
  pos,
  radius,
  entityId,
  angle,
  motion,
  time,
) {
  drawGardenAnt(ctx, pos, radius, entityId, angle, motion, time, {
    src: "./assets/soldier_fire_ant.svg",
    sizeScale: FULL_ANT_VISUAL_SCALE,
    forelimbAmplitude: 0.22,
  });
}

export function drawSoldierTermite(
  ctx,
  pos,
  radius,
  entityId,
  angle,
  motion,
  time,
) {
  drawGardenAnt(ctx, pos, radius, entityId, angle, motion, time, {
    src: "./assets/soldier_termite.svg",
    sizeScale: 5.45,
    forelimbAmplitude: 0.22,
  });
}

export function drawTermiteOvermind(
  ctx,
  pos,
  radius,
  entityId,
  angle,
  motion,
  time,
) {
  drawGardenAnt(ctx, pos, radius, entityId, angle, motion, time, {
    src: "./assets/termite_overmind.svg",
    sizeScale: OVERMIND_VISUAL_SCALE,
    forelimbAmplitude: 0.3,
  });
}

export function drawAntHole(ctx, pos, radius) {
  const image = createReferenceTexture("./assets/ant_hole.svg");
  const size = Math.max(1, radius * 3.05);

  ctx.save();
  ctx.translate(pos.x, pos.y);
  if (isImageReady(image)) {
    drawSpriteImage(ctx, image, -size * 0.5, -size * 0.5, size, size);
  } else {
    ctx.fillStyle = "#946d00";
    ctx.strokeStyle = "#6b4f00";
    ctx.lineWidth = Math.max(2, radius * 0.14);
    ctx.beginPath();
    ctx.arc(0, 0, radius * 0.95, 0, Math.PI * 2);
    ctx.fill();
    ctx.stroke();
  }
  ctx.restore();
}

function drawGardenTexture(ctx, src, pos, radius, angle, options = {}) {
  const image = createReferenceTexture(src);
  const sizeScale = Number.isFinite(options.sizeScale) ? options.sizeScale : 4;
  const size = Math.max(1, radius * sizeScale);
  const half = size * 0.5;

  ctx.save();
  ctx.translate(pos.x, pos.y);
  if (Number.isFinite(angle) && Number.isFinite(options.faceAngle))
    ctx.rotate(angle - options.faceAngle);
  if (isImageReady(image)) {
    drawSpriteImage(ctx, image, -half, -half, size, size);
  } else {
    drawFallbackAnt(ctx, radius);
  }
  ctx.restore();
}

function drawFallbackLeafPiece(ctx, radius) {
  const size = radius * 1.85;
  ctx.fillStyle = "#38b148";
  ctx.strokeStyle = "#2e933c";
  ctx.lineWidth = Math.max(1.8, radius * 0.22);
  ctx.beginPath();
  ctx.rect(-size * 0.5, -size * 0.5, size, size);
  ctx.fill();
  ctx.stroke();
}

export function drawDandelion(
  ctx,
  pos,
  radius,
  _entityId,
  angle,
  options = {},
) {
  const image = createReferenceTexture("./assets/dandelion_base.svg");
  const visualScale = Number.isFinite(options.scale)
    ? options.scale
    : DANDELION_VISUAL_SCALE;
  const angleOffset = Number.isFinite(options.angle)
    ? options.angle
    : DANDELION_BASE_IMAGE_ANGLE_OFFSET;
  const offsetX = Number.isFinite(options.x) ? options.x : 0;
  const offsetY = Number.isFinite(options.y) ? options.y : 0;
  const size = Math.max(1, radius * visualScale);
  const facing = Number.isFinite(angle) ? angle : 0;

  ctx.save();
  ctx.translate(pos.x, pos.y);
  ctx.rotate(facing);
  ctx.translate(radius * offsetX, radius * offsetY);
  ctx.rotate(angleOffset);
  if (isImageReady(image)) {
    drawSpriteImage(ctx, image, -size * 0.5, -size * 0.5, size, size);
  } else {
    drawFallbackDandelion(ctx, radius);
  }
  ctx.restore();
}

function sandstormImage(summoned) {
  if (!summoned) return createReferenceTexture("./assets/sandstorm.svg");
  // 只替换原图三层沙色，几何、描边透明度及动画参数共用普通沙尘暴。
  return createReferenceTexture("./assets/sandstorm.svg", {cacheKey: "summoned-sandstorm",
    palette: {"#d5c7a6": "#ead36e", "#bfb295": "#d2bc60", "#a99e84": "#bba651"}});
}

export function drawSandstorm(ctx, pos, radius, entityId, time, summoned = false) {
  if (!(radius > 0) || !Number.isFinite(radius)) return;

  const image = sandstormImage(summoned);
  const basePhase = (entityId || 0) * 0.41;
  const t = time || 0;
  const layers = [
    { scale: 2.75, alpha: 0.42, speed: 3.75, phase: 0.2 },
    { scale: 2.1, alpha: 0.62, speed: -7.5, phase: 1.3 },
    { scale: 1.48, alpha: 0.92, speed: 15.0, phase: 2.1 },
  ];

  ctx.save();
  ctx.translate(pos.x, pos.y);
  for (const layer of layers) {
    const size = Math.max(1, radius * layer.scale * SANDSTORM_VISUAL_SCALE);
    ctx.save();
    ctx.rotate(basePhase + layer.phase + t * layer.speed);
    ctx.globalAlpha *= layer.alpha;
    if (isImageReady(image)) {
      drawSpriteImage(ctx, image, -size * 0.5, -size * 0.5, size, size);
    } else {
      drawFallbackSandstorm(ctx, radius, layer.scale);
    }
    ctx.restore();
  }
  ctx.restore();
}

export function drawPortal(ctx, pos, radius, entityId, time, angle = 0) {
  if (!(radius > 0) || !Number.isFinite(radius)) return;

  const image = createReferenceTexture("./assets/portal.svg");
  const basePhase =
    (entityId || 0) * 0.37 + (Number.isFinite(angle) ? angle : 0);
  const t = time || 0;
  const layers = [
    { scale: 1.3, alpha: 0.5, speed: 1.8, phase: 0.4 },
    { scale: 1.0, alpha: 0.72, speed: -3.2, phase: 1.7 },
    { scale: 0.72, alpha: 0.95, speed: 5.8, phase: 2.5 },
  ];

  ctx.save();
  ctx.translate(pos.x, pos.y);
  for (const layer of layers) {
    const size = Math.max(1, radius * layer.scale * PORTAL_VISUAL_SCALE);
    ctx.save();
    ctx.rotate(basePhase + layer.phase + t * layer.speed);
    ctx.globalAlpha *= layer.alpha;
    if (isImageReady(image)) {
      drawSpriteImage(ctx, image, -size * 0.5, -size * 0.5, size, size);
    } else {
      drawFallbackPortal(ctx, radius, layer.scale);
    }
    ctx.restore();
  }
  ctx.restore();
}

function drawGardenAnt(
  ctx,
  pos,
  radius,
  entityId,
  angle,
  motion,
  time,
  options,
) {
  const spriteSize = Math.max(1, radius * options.sizeScale);
  const spriteHalf = spriteSize * 0.5;
  const forelimbs = movingParts(options.src, "forelimbs");
  const wings = movingParts(options.src, "wings");
  const animation = antAnimation(
    entityId,
    motion || 0,
    time || 0,
    options.forelimbAmplitude,
  );
  const forelimbAmount = options.carryingLeafPiece
    ? ANT_CARRY_FORELIMB_ANGLE
    : animation.forelimb;

  ctx.save();
  ctx.translate(pos.x, pos.y);
  if (Number.isFinite(angle)) ctx.rotate(angle - ANT_BASE_FACE_ANGLE);

  const abdomen = antBodyImage(options.src, false);
  const head = antBodyImage(options.src, true);

  if (isImageReady(abdomen) || isImageReady(head)) {
    if (isImageReady(abdomen))
      drawSpriteImage(ctx, abdomen, -spriteHalf, -spriteHalf, spriteSize, spriteSize);
    drawAnimatedParts(ctx, wings, spriteSize, animation.wing, "fill");
    drawAnimatedParts(ctx, forelimbs, spriteSize, forelimbAmount, "stroke");
    if (isImageReady(head))
      drawSpriteImage(ctx, head, -spriteHalf, -spriteHalf, spriteSize, spriteSize);
  } else {
    drawFallbackAnt(ctx, radius);
  }
  ctx.restore();
}

function antAnimation(entityId, motion, time, forelimbAmplitude = 0.28) {
  const move = clamp01(motion);
  const activeMove = getLimbMotionAmount(move);
  const forelimbPhase = getSpritePhase(entityId, "garden-legs", time, 4.5 + activeMove * 30, entityId * 0.73);
  const wingPhase = getSpritePhase(entityId, "garden-wings", time, 4.5 + move * 20, entityId * 0.47);
  return {
    forelimb: Math.sin(forelimbPhase) * activeMove * forelimbAmplitude,
    wing: Math.sin(wingPhase) * Math.max(0.22, move) * 0.16,
  };
}

function drawAnimatedParts(
  ctx,
  parts,
  spriteSize,
  amount,
  mode,
  wingLayer = null,
) {
  if (!parts || parts.length === 0) return;

  const scale = spriteSize / SVG_VIEWBOX_SIZE;
  ctx.save();
  ctx.scale(scale, scale);
  ctx.translate(-SVG_VIEWBOX_SIZE * 0.5, -SVG_VIEWBOX_SIZE * 0.5);
  clipSvgBounds(ctx);
  if (wingLayer) clipWingLayer(ctx, wingLayer);

  for (const part of parts) {
    const swing = amount * part.direction;
    ctx.save();
    ctx.translate(part.pivot.x, part.pivot.y);
    ctx.rotate(swing);
    ctx.translate(-part.pivot.x, -part.pivot.y);
    if (mode === "stroke") {
      ctx.strokeStyle = part.stroke || "#292929";
      ctx.lineWidth = part.strokeWidth || 5.833;
      ctx.lineCap = "round";
      ctx.lineJoin = "round";
      ctx.stroke(part.path);
    } else {
      ctx.fillStyle = part.fill || "#eee";
      ctx.globalAlpha *= part.opacity ?? 0.498;
      ctx.fill(part.path);
    }
    ctx.restore();
  }
  ctx.restore();
}

function clipWingLayer(ctx, layer) {
  const far = SVG_VIEWBOX_SIZE * 2;
  const seam = SVG_VIEWBOX_SIZE;
  ctx.beginPath();
  if (layer === "front") {
    ctx.moveTo(-far, -far);
    ctx.lineTo(far, seam - far);
    ctx.lineTo(seam - far, far);
  } else {
    ctx.moveTo(far, seam - far);
    ctx.lineTo(far, far);
    ctx.lineTo(seam - far, far);
  }
  ctx.closePath();
  ctx.clip();
}

const isForelimb = layer => layer.kind === "path" && ["#292929", "#3f2618"].includes(layer.stroke);
const isWing = layer => layer.kind === "path" && ["#eee", "#eeeeee", "#f0e4d4"].includes(layer.fill);
const antBodyLayers = new Map();

function antHeadLayers(src) {
  if (!antBodyLayers.has(src)) {
    const body = spriteLayers(src).filter(layer => layer.kind === "path" && !isWing(layer) && !isForelimb(layer));
    // The head is the upper-left segment in the reference pose. Keep its fill and outline together.
    const ranks = body.map(layer => {
      const {start} = parseSvgPathEndpoints(layer.d);
      return start.x + start.y;
    });
    const limit = Math.min(...ranks) + 12;
    antBodyLayers.set(src, new Set(body.filter((layer, index) => ranks[index] <= limit)));
  }
  return antBodyLayers.get(src);
}

function antBodyImage(src, drawHead) {
  const head = antHeadLayers(src);
  return spriteLayerTexture(src, drawHead ? "ant-head" : "ant-abdomen", layer =>
    !isWing(layer) && !isForelimb(layer) && head.has(layer) === drawHead);
}

function movingParts(src, kind) {
  const key = `${src}:${kind}`;
  if (PART_CACHE.has(key)) return PART_CACHE.get(key);
  if (typeof Path2D === "undefined") return [];
  const parts = spriteLayers(src).filter(kind === "forelimbs" ? isForelimb : isWing).map((layer, index) => ({
    path: new Path2D(layer.d),
    pivot: parseSvgPathEndpoints(layer.d).start,
    direction: index % 2 === 0 ? -1 : 1,
    stroke: layer.stroke, strokeWidth: layer.lineWidth,
    fill: layer.fill, opacity: layer.fillOpacity,
  }));
  PART_CACHE.set(key, parts);
  return parts;
}

export function prepareGardenSprites() {
  for (const name of ["baby_ant", "worker_ant", "soldier_leafcutter_ant", "queen_ant", "baby_fire_ant",
    "worker_fire_ant", "fire_queen_ant", "baby_termite", "worker_termite", "soldier_fire_ant",
    "soldier_termite", "termite_overmind"]) {
    const src = `./assets/${name}.svg`;
    antBodyImage(src, false);
    antBodyImage(src, true);
    movingParts(src, "forelimbs");
    movingParts(src, "wings");
  }
  for (const name of ["bubble", "leaf_piece_1", "leaf_piece_2", "leaf_piece_3", "leaf_piece_4",
    "ant_egg", "fire_ant_egg", "leafcutter_ant_egg", "termite_egg", "ant_hole", "dandelion_base",
    "sandstorm", "portal"]) createReferenceTexture(`./assets/${name}.svg`);
  for (const magic of [false, true]) {
    fireflyBodyImage(magic);
    movingParts(magic ? "./assets/firefly_cyan.svg" : "./assets/firefly.svg", "wings");
  }
  sandstormImage(true);
}

function clipSvgBounds(ctx) {
  if (typeof ctx.roundRect === "function") {
    ctx.beginPath();
    ctx.roundRect(SVG_CLIP_X, SVG_CLIP_X, SVG_CLIP_SIZE, SVG_CLIP_SIZE, 4.167);
    ctx.clip();
    return;
  }

  ctx.beginPath();
  ctx.rect(SVG_CLIP_X, SVG_CLIP_X, SVG_CLIP_SIZE, SVG_CLIP_SIZE);
  ctx.clip();
}

function seededRng(seed) {
  let value = seed >>> 0;
  return () => {
    value ^= value << 13;
    value ^= value >>> 17;
    value ^= value << 5;
    return (value >>> 0) / 4294967296;
  };
}

function stableHash(seed) {
  let value = seed >>> 0;
  value ^= value >>> 16;
  value = Math.imul(value, 2246822507) >>> 0;
  value ^= value >>> 13;
  value = Math.imul(value, 3266489909) >>> 0;
  value ^= value >>> 16;
  return value >>> 0;
}

function isImageReady(image) {
  return image && !image.failed && image.complete && image.naturalWidth > 0;
}

function clamp01(value) {
  return Math.max(0, Math.min(1, value));
}

function drawFallbackAnt(ctx, radius) {
  ctx.fillStyle = "#454545";
  ctx.beginPath();
  ctx.arc(radius * 0.42, radius * 0.42, radius * 0.95, 0, Math.PI * 2);
  ctx.arc(-radius * 0.26, -radius * 0.26, radius * 0.72, 0, Math.PI * 2);
  ctx.fill();
}

function drawFallbackDandelion(ctx, radius) {
  ctx.fillStyle = "#f3d851";
  ctx.strokeStyle = "#a48e2a";
  ctx.lineWidth = Math.max(1.4, radius * 0.12);
  ctx.beginPath();
  ctx.arc(0, 0, radius * 1.25, 0, Math.PI * 2);
  ctx.fill();
  ctx.stroke();

  ctx.fillStyle = "#7fb96b";
  ctx.beginPath();
  ctx.arc(0, radius * 0.08, radius * 0.38, 0, Math.PI * 2);
  ctx.fill();
}

function drawFallbackSandstorm(ctx, radius, scale) {
  const size = radius * scale * 0.34;
  ctx.strokeStyle = "#cabb99";
  ctx.lineWidth = Math.max(1.2, radius * 0.13);
  ctx.lineJoin = "round";
  ctx.beginPath();
  for (let i = 0; i < 6; i += 1) {
    const a = (i * Math.PI) / 3;
    const x = Math.cos(a) * size;
    const y = Math.sin(a) * size;
    if (i === 0) ctx.moveTo(x, y);
    else ctx.lineTo(x, y);
  }
  ctx.closePath();
  ctx.stroke();
}

function drawFallbackPortal(ctx, radius, scale) {
  const size = radius * scale * 0.58;
  ctx.strokeStyle = "#7a5dff";
  ctx.lineWidth = Math.max(1.4, radius * 0.12);
  ctx.beginPath();
  ctx.ellipse(0, 0, size * 0.9, size * 0.55, 0, 0, Math.PI * 2);
  ctx.stroke();
  ctx.strokeStyle = "#55e7ff";
  ctx.lineWidth *= 0.65;
  ctx.beginPath();
  ctx.arc(0, 0, size * 0.35, 0, Math.PI * 2);
  ctx.stroke();
}

const FIREFLY_BASE_FACE_ANGLE = -Math.PI * 0.75;
// 110 单位素材的身体半径约 21 单位，需将该部分映射到碰撞半径。
const FIREFLY_VIEWBOX_SIZE = 110;
const FIREFLY_BODY_RADIUS = 21;
// 翅膀复用兵蚁的相位及枢轴旋转；光晕位于身体下方的局部 (65,65)，随半径缩放。
const FIREFLY_GLOW_RADIUS_SCALE = 1.35;
const FIREFLY_GLOW_ANCHOR = (65 - FIREFLY_VIEWBOX_SIZE * 0.5) / FIREFLY_BODY_RADIUS;
const FIREFLY_GLOW_AREA_PULSE = 0.125;
const FIREFLY_GLOW_PULSE_HZ = 4.4;

function fireflyBodyImage(magic) {
  const src = magic ? "./assets/firefly_cyan.svg" : "./assets/firefly.svg";
  return spriteLayerTexture(src, "firefly-body", layer => !isWing(layer));
}

// 萤火虫光晕、身体及翅膀按半径整体缩放。
export function drawFirefly(ctx, pos, radius, entityId, angle, motion, time, magic = false) {
  const body = fireflyBodyImage(magic);
  const wings = movingParts(
    magic ? "./assets/firefly_cyan.svg" : "./assets/firefly.svg",
    "wings",
  );
  const animation = antAnimation(entityId, motion || 0, time || 0);
  const spriteSize = Math.max(
    1,
    radius * (FIREFLY_VIEWBOX_SIZE / FIREFLY_BODY_RADIUS),
  );
  const half = spriteSize * 0.5;
  const rotation =
    (Number.isFinite(angle) ? angle : 0) - FIREFLY_BASE_FACE_ANGLE;

  ctx.save();
  ctx.translate(pos.x, pos.y);
  if (Number.isFinite(angle)) ctx.rotate(rotation);

  // 光晕绘制在身体下，锚点为素材局部 (65,65)，面积脉动 ±12.5%。
  const glowRadius = Math.max(1, radius * FIREFLY_GLOW_RADIUS_SCALE);
  const pulse = Math.sqrt(
    Math.max(
      0,
      1 +
        FIREFLY_GLOW_AREA_PULSE *
          Math.sin(
            (time || 0) * FIREFLY_GLOW_PULSE_HZ + (entityId || 0) * 0.83,
          ),
    ),
  );
  const finalGlow = glowRadius * pulse;
  const glowX = radius * FIREFLY_GLOW_ANCHOR;
  const glowY = radius * FIREFLY_GLOW_ANCHOR;
  const gradient = ctx.createRadialGradient(
    glowX,
    glowY,
    radius * 0.2,
    glowX,
    glowY,
    finalGlow,
  );
  gradient.addColorStop(0, magic ? "rgba(145, 255, 255, 0.48)" : "rgba(255, 240, 160, 0.42)");
  gradient.addColorStop(0.55, magic ? "rgba(70, 228, 245, 0.21)" : "rgba(255, 226, 110, 0.18)");
  gradient.addColorStop(1, magic ? "rgba(35, 200, 235, 0)" : "rgba(255, 220, 90, 0)");
  ctx.fillStyle = gradient;
  ctx.beginPath();
  ctx.arc(glowX, glowY, finalGlow, 0, Math.PI * 2);
  ctx.fill();

  if (isImageReady(body)) {
    drawSpriteImage(ctx, body, -half, -half, spriteSize, spriteSize);
  } else {
    ctx.fillStyle = "#f9ec77";
    ctx.beginPath();
    ctx.arc(0, 0, radius, 0, Math.PI * 2);
    ctx.fill();
  }

  // 翅膀沿用兵蚁各自枢轴的旋转方式。
  drawAnimatedParts(ctx, wings, spriteSize, animation.wing, "fill");

  ctx.restore();
}
