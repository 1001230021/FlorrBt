import { drawSpriteImage } from "./sprite_raster_cache.js";
import { parseSvgPathEndpoints, whenVisualReady } from "./visual_assets.js";
import { spriteLayers, spriteLayerTexture } from "./animated_sprite_layers.js";

const JELLYFISH_ASSET = "./assets/jellyfish.svg";
const JELLYFISH_VIEWBOX = 110;
const JELLYFISH_SPRITE_SCALE = 4.8;
const JELLY_CACHE = { started: false, body: null, tentacles: [] };

// 水母身体保持固定世界朝向，避免换目标时伞盖和触手突然转动。
export function drawJellyfish(ctx, pos, radius, entityId, time) {
  const cache = jellyfishAsset();
  const spriteSize = Math.max(1, radius * JELLYFISH_SPRITE_SCALE);
  const half = spriteSize * 0.5;

  ctx.save();
  ctx.translate(pos.x, pos.y);
  drawTentacles(ctx, cache.tentacles, spriteSize, entityId || 0, time || 0);
  if (isImageReady(cache.body)) {
    drawSpriteImage(ctx, cache.body, -half, -half, spriteSize, spriteSize);
  } else {
    drawJellyfishFallback(ctx, radius);
  }
  ctx.restore();
}

export function prepareJellyfishSprites() {
  return whenVisualReady(jellyfishAsset().body);
}

function jellyfishAsset() {
  if (JELLY_CACHE.started) return JELLY_CACHE;
  JELLY_CACHE.started = true;
  const isTentacle = layer => Boolean(layer.data?.["jelly-limb"]);
  JELLY_CACHE.tentacles = spriteLayers(JELLYFISH_ASSET).filter(isTentacle).map((layer, index) => {
    const {start: pivot, end} = parseSvgPathEndpoints(layer.d);
    const length = Math.hypot(end.x - pivot.x, end.y - pivot.y) || 1;
    const forward = {x: (end.x - pivot.x) / length, y: (end.y - pivot.y) / length};
    return {index, pivot, length, forward, normal: {x: -forward.y, y: forward.x},
      secondaryPhase: unitSeed(entitySeed(index + 101)) * Math.PI * 2,
      stroke: layer.stroke, strokeWidth: layer.lineWidth, opacity: layer.strokeOpacity ?? 1};
  });
  JELLY_CACHE.body = spriteLayerTexture(JELLYFISH_ASSET, "jellyfish-body", layer => !isTentacle(layer));
  return JELLY_CACHE;
}

function drawTentacles(ctx, tentacles, spriteSize, entityId, time) {
  if (!tentacles.length) return;
  const scale = spriteSize / JELLYFISH_VIEWBOX;
  ctx.save();
  ctx.scale(scale, scale);
  ctx.translate(-JELLYFISH_VIEWBOX * 0.5, -JELLYFISH_VIEWBOX * 0.5);

  for (const tentacle of tentacles) {
    // 触手根部固定，分别弯曲中段和末梢，避免整条刚性旋转。
    const motionSeed = entitySeed(tentacle.index, entityId);
    const speedUnit = unitSeed(motionSeed);
    const phaseUnit = unitSeed(entitySeed(tentacle.index + 29, entityId));
    const amount = 0.55 + unitSeed(entitySeed(tentacle.index + 61, entityId)) * 0.45;
    const direction = (motionSeed & 1) === 0 ? -1 : 1;
    const speed = direction * (0.66 + speedUnit * 0.58);
    const phase = time * speed + phaseUnit * Math.PI * 2;

    const primaryWave = Math.sin(phase);
    const secondaryWave = Math.sin(phase * 0.63 + tentacle.secondaryPhase);
    const middleWave = Math.sin(phase - 0.72);
    const stretch = Math.sin(phase * 0.79 + 0.95) * tentacle.length * 0.018;
    const middleSway = tentacle.length * (0.105 + amount * 0.05) * middleWave;
    const outerSway = tentacle.length * (0.18 + amount * 0.075) * primaryWave;
    const tipSway = tentacle.length * (0.25 + amount * 0.105) *
      (primaryWave * 0.78 + secondaryWave * 0.22);

    const firstControl = pointAlongTentacle(tentacle, tentacle.length * 0.3, middleSway * 0.35);
    const secondControl = pointAlongTentacle(tentacle, tentacle.length * 0.7 + stretch, outerSway);
    const tip = pointAlongTentacle(tentacle, tentacle.length + stretch * 1.4, tipSway);

    ctx.save();
    ctx.globalAlpha *= tentacle.opacity;
    ctx.strokeStyle = tentacle.stroke;
    ctx.lineWidth = tentacle.strokeWidth;
    ctx.lineCap = "round";
    ctx.lineJoin = "round";
    ctx.beginPath();
    ctx.moveTo(tentacle.pivot.x, tentacle.pivot.y);
    ctx.bezierCurveTo(
      firstControl.x,
      firstControl.y,
      secondControl.x,
      secondControl.y,
      tip.x,
      tip.y,
    );
    ctx.stroke();
    ctx.restore();
  }
  ctx.restore();
}

function pointAlongTentacle(tentacle, forwardDistance, sidewaysDistance) {
  return {
    x: tentacle.pivot.x + tentacle.forward.x * forwardDistance + tentacle.normal.x * sidewaysDistance,
    y: tentacle.pivot.y + tentacle.forward.y * forwardDistance + tentacle.normal.y * sidewaysDistance,
  };
}

function entitySeed(index, entityId = 0) {
  let value = ((entityId >>> 0) ^ Math.imul(index + 1, 2654435761)) >>> 0;
  value ^= value >>> 16;
  value = Math.imul(value, 2246822507);
  value ^= value >>> 13;
  return value >>> 0;
}

function unitSeed(value) {
  return (((value * 1664525 + 1013904223) >>> 0) / 4294967296);
}

function drawJellyfishFallback(ctx, radius) {
  ctx.fillStyle = "#b66bd8";
  ctx.strokeStyle = "#6d418e";
  ctx.lineWidth = Math.max(1.4, radius * 0.1);
  ctx.beginPath();
  ctx.arc(0, -radius * 0.1, radius * 0.78, Math.PI, 0);
  ctx.lineTo(radius * 0.78, radius * 0.2);
  ctx.quadraticCurveTo(0, radius * 0.48, -radius * 0.78, radius * 0.2);
  ctx.closePath();
  ctx.fill();
  ctx.stroke();
}

function isImageReady(image) {
  return image && !image.failed && image.complete && image.naturalWidth > 0;
}
