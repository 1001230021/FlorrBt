import { DETACHMENT_DARK_COLOR } from "./detachment_style.js";
import { drawRasterImage } from './map_raster_geometry.js';

// 世界花朵和头像共用 25 单位几何；身体/脸使用画布路径，装备使用缓存 SVG。
export const flowerGeometry = Object.freeze({
  radius: 25, outline: 2.4, eyeX: 7, eyeY: -5, eyeRX: 3, eyeRY: 6,
  pupilRadius: 3, mouthX: 6, mouthY: 10, mouthWidth: 1.5,
  attackMouth: 7,
  attackBrow: 0.35,
});

// Titan 参考图为 900px 齿轮内含 720px 脸盘，20 齿各占 18 度；碰撞半径对齐齿尖。
export const titanGeometry = Object.freeze({
  toothCount: 20,
  coreRadiusRatio: 0.8,
  toothRootRadiusRatio: 416 / 450,
  toothTipHalfSectorRatio: 0.125,
});

export const magicEyeOutline = Object.freeze({
  color: "#42e3f5",
  width: 3.2,
});

export function stepFlowerFace(previous, target, dt) {
  const dead = !!target.dead;
  const mouth = dead ? 3 : target.attacking ? flowerGeometry.attackMouth : target.defending ? 4 : 16;
  const brow = target.attacking && !dead ? flowerGeometry.attackBrow : 0;
  const x = Number.isFinite(target.lookX) ? Math.max(-1, Math.min(1, target.lookX)) : 0;
  const y = Number.isFinite(target.lookY) ? Math.max(-1, Math.min(1, target.lookY)) : -0.65;
  const face = previous || { mouth, brow, eyeX: x * 2.6, eyeY: y * 3.2, tilt: 0, dead };
  const follow = 1 - Math.exp(-18 * Math.max(0, Math.min(0.1, dt)));
  face.mouth += (mouth - face.mouth) * follow;
  face.brow += (brow - face.brow) * follow;
  face.eyeX += (x * 2.6 - face.eyeX) * follow;
  face.eyeY += (y * 3.2 - face.eyeY) * follow;
  // 尸体倾斜取惯性表现值，头像也可使用同样的轻微最终倾斜。
  const deadTilt = Number.isFinite(target.deadTilt) ? target.deadTilt : 0.25;
  face.tilt += ((dead ? deadTilt : 0) - face.tilt) * (1 - Math.exp(-9 * Math.max(0, Math.min(0.1, dt))));
  face.dead = dead;
  return face;
}

export function mixFlowerColor(a, b, fraction) {
  const k = Math.max(0, Math.min(1, fraction));
  const aa = Number.parseInt(a.slice(1), 16), bb = Number.parseInt(b.slice(1), 16);
  const channel = shift => Math.round(((aa >> shift) & 255) * (1 - k) + ((bb >> shift) & 255) * k);
  return `rgb(${channel(16)}, ${channel(8)}, ${channel(0)})`;
}

export function getFlowerPalette({ poisoned = false, undead = false, corrupted = false,
  antiHeal = false, psionic = false, portrait = false, hit = 0, dummy = false,
  titan = false, mechanical = false, hitColor = "#ff0000" } = {}) {
  let fill = mechanical ? "#999999" : titan ? "#666666" : dummy ? "#99918f" : portrait ? "#edD35f" : "#ffe763";
  let border = mechanical ? "#7c7c7c" : titan ? "#535353" : dummy ? "#7b7472" : portrait ? "#c8b24f" : "#cfbc50";
  // Relic 暗花状态优先于普通灵能浅色，并在存在其他辅助修正时保留。
  if (psionic) { fill = "#3e4748"; border = "#202829"; }
  else if (poisoned) { fill = "#ce76db"; border = "#a55faF"; }
  else if (undead) { fill = "#c5d476"; border = "#9eaa5e"; }
  else if (corrupted) { fill = "#c65165"; border = "#9e4051"; }
  if (antiHeal && !poisoned && !psionic) {
    const pale = mechanical ? "#c7c7c7" : titan ? "#969696" : dummy ? "#c7c2c1" : "#fff1a1";
    fill = pale;
    border = mechanical ? "#9f9f9f" : titan ? "#747474" : dummy ? "#9f9b9a" : "#ccc181";
  }
  return { fill: mixFlowerColor(fill, hitColor, hit), border: mixFlowerColor(border, hitColor, hit) };
}

export function drawFlowerDisc(ctx, radius, palette, heavyRim = false, outlinePoints = null) {
  const line = radius * (heavyRim ? 0.18 : flowerGeometry.outline / 25);
  ctx.fillStyle = palette.fill;
  ctx.strokeStyle = heavyRim ? "#222222" : palette.border;
  ctx.lineWidth = line;
  ctx.beginPath();
  const innerRadius = Math.max(0, radius - line / 2);
  if (outlinePoints?.length >= 3) {
    ctx.lineJoin = 'round';
    outlinePoints.forEach((point, index) => index
      ? ctx.lineTo(point.x * innerRadius, point.y * innerRadius)
      : ctx.moveTo(point.x * innerRadius, point.y * innerRadius));
    ctx.closePath();
  } else ctx.arc(0, 0, innerRadius, 0, Math.PI * 2);
  ctx.fill(); ctx.stroke();
}

export function getTitanCoreRadius(radius) {
  return Math.max(0, Number.isFinite(radius) ? radius : 0) * titanGeometry.coreRadiusRatio;
}

export function drawTitanBody(ctx, radius, palette, heavyRim = false) {
  if (!(radius > 0) || !Number.isFinite(radius)) return;

  const toothCount = titanGeometry.toothCount;
  const sector = Math.PI * 2 / toothCount;
  const rootRadius = radius * titanGeometry.toothRootRadiusRatio;
  const tipHalfAngle = sector * titanGeometry.toothTipHalfSectorRatio;

  // 齿根和全部齿共用一条填充路径，避免缩放/移动时相邻梯形露出抗锯齿缝隙。
  ctx.fillStyle = palette.border;
  ctx.beginPath();
  ctx.arc(0, 0, rootRadius, 0, Math.PI * 2);
  for (let index = 0; index < toothCount; index += 1) {
    const center = -Math.PI * 0.5 + index * sector;
    const rootLeft = center - sector * 0.5;
    const rootRight = center + sector * 0.5;
    const tipLeft = center - tipHalfAngle;
    const tipRight = center + tipHalfAngle;
    ctx.moveTo(Math.cos(rootLeft) * rootRadius, Math.sin(rootLeft) * rootRadius);
    ctx.lineTo(Math.cos(tipLeft) * radius, Math.sin(tipLeft) * radius);
    ctx.lineTo(Math.cos(tipRight) * radius, Math.sin(tipRight) * radius);
    ctx.lineTo(Math.cos(rootRight) * rootRadius, Math.sin(rootRight) * rootRadius);
    ctx.closePath();
  }
  ctx.fill();

  const coreRadius = getTitanCoreRadius(radius);
  if (heavyRim) drawFlowerDisc(ctx, coreRadius, palette, true);
  else {
    ctx.fillStyle = palette.fill;
    ctx.beginPath();
    ctx.arc(0, 0, coreRadius, 0, Math.PI * 2);
    ctx.fill();
  }
}

export function drawFlowerFace(ctx, radius, face, palette, { dummy = false, magicEye = false, detachment = null } = {}) {
  if (!(radius > 0)) return;
  const g = flowerGeometry;
  ctx.save();
  ctx.scale(radius / 25, radius / 25);
  ctx.lineCap = "round";
  ctx.lineJoin = "round";
  const separation=Number.isFinite(detachment)?Math.abs(detachment-.5)*2:0;
  const ink=Number.isFinite(detachment)&&detachment>.5?mixFlowerColor("#222222","#ffffff",separation):"#222222";
  const highlight=Number.isFinite(detachment)&&detachment>.5?mixFlowerColor("#ffffff",DETACHMENT_DARK_COLOR,separation):"#ffffff";
  ctx.fillStyle = ink;
  ctx.strokeStyle = ink;
  if (face.dead) {
    const traceDeadEyes = () => {
      ctx.beginPath();
      for (const x of [-g.eyeX, g.eyeX]) {
        ctx.moveTo(x - 4, g.eyeY - 4); ctx.lineTo(x + 4, g.eyeY + 4);
        ctx.moveTo(x + 4, g.eyeY - 4); ctx.lineTo(x - 4, g.eyeY + 4);
      }
    };
    if (magicEye) {
      ctx.strokeStyle = magicEyeOutline.color;
      ctx.lineWidth = 3 + magicEyeOutline.width;
      traceDeadEyes();
      ctx.stroke();
    }
    ctx.strokeStyle = ink;
    ctx.lineWidth = 3;
    traceDeadEyes();
    ctx.stroke();
  } else {
    ctx.save();
    ctx.beginPath();
    for (const x of [-g.eyeX, g.eyeX]) {
      ctx.moveTo(x + g.eyeRX, g.eyeY);
      ctx.ellipse(x, g.eyeY, g.eyeRX, g.eyeRY, 0, 0, Math.PI * 2);
    }
    if (magicEye) {
      ctx.strokeStyle = magicEyeOutline.color;
      ctx.lineWidth = magicEyeOutline.width;
      ctx.stroke();
    }
    ctx.fillStyle = ink;
    ctx.strokeStyle = ink;
    ctx.lineWidth = 1;
    ctx.fill(); ctx.stroke(); ctx.clip();
    ctx.fillStyle = highlight;
    ctx.beginPath();
    for (const x of [-g.eyeX, g.eyeX]) {
      if (dummy) ctx.rect(x - 2, g.eyeY - 1.5, 4, 4);
      else {
        ctx.moveTo(x + face.eyeX + g.pupilRadius, g.eyeY + face.eyeY);
        ctx.arc(x + face.eyeX, g.eyeY + face.eyeY, g.pupilRadius, 0, Math.PI * 2);
      }
    }
    ctx.fill(); ctx.restore();
  }
  // 眼部遮罩从眼睛边界推导，只裁上沿，避免改尺寸后错位。
  if (face.brow > 0.001 && !face.dead && !dummy) {
    ctx.fillStyle = palette.fill;
    const brow = Math.max(0, Math.min(flowerGeometry.attackBrow, face.brow));
    const eyeTop = g.eyeY - g.eyeRY - 0.5;
    const outerX = g.eyeX + g.eyeRX + 2;
    const top = eyeTop - 3 + brow * 8;
    ctx.beginPath();
    ctx.moveTo(-outerX, eyeTop - 6); ctx.lineTo(outerX, eyeTop - 6);
    ctx.lineTo(outerX, top); ctx.lineTo(0, top + 6); ctx.lineTo(-outerX, top);
    ctx.closePath(); ctx.fill();

    // 攻击遮罩后仅补绘新斜边，并裁到眼窝内，让魔眼轮廓跟随表情。
    if (magicEye) {
      ctx.save();
      ctx.beginPath();
      const expansion = magicEyeOutline.width * 0.5;
      for (const x of [-g.eyeX, g.eyeX]) {
        ctx.moveTo(x + g.eyeRX + expansion, g.eyeY);
        ctx.ellipse(x, g.eyeY, g.eyeRX + expansion, g.eyeRY + expansion, 0, 0, Math.PI * 2);
      }
      ctx.clip();
      ctx.strokeStyle = magicEyeOutline.color;
      ctx.lineWidth = magicEyeOutline.width;
      ctx.beginPath();
      ctx.moveTo(-outerX, top);
      ctx.lineTo(0, top + 6);
      ctx.lineTo(outerX, top);
      ctx.stroke();
      ctx.restore();
    }
  }
  ctx.strokeStyle = ink;
  ctx.lineWidth = g.mouthWidth;
  ctx.beginPath();
  ctx.moveTo(-g.mouthX, g.mouthY);
  ctx.quadraticCurveTo(0, dummy ? g.mouthY : face.mouth, g.mouthX, g.mouthY);
  ctx.stroke();
  ctx.restore();
}

// 装备与身体共用 25 单位坐标，按实际内容边界适配。
export const flowerAttachmentLayout = Object.freeze({
  // 计入 SVG 的 4% 留白，再由身体轮廓裁剪扩大的贴图。
  bandage: Object.freeze({ size: 2.3, y: 0, angle: 0, clipToBody: true }),
  // 触角根部位于额头内约 -0.74R，保持曲线和宽高比。
  antennae: Object.freeze({ size: 1.3, y: -1.25, angle: 0 }),
  thirdEye: Object.freeze({ size: 0.32, y: -14 / 25, angle: 0 }),
  douli: Object.freeze({ size: 2.65, y: -0.95, angle: 0 }),
});

function drawAttachmentImage(ctx, image, x, y, width, height) {
  drawRasterImage(ctx,image, x, y, width, height);
}

function drawFlowerAttachment(ctx, radius, image, layout, drawImage) {
  if (!(radius > 0) || !Number.isFinite(radius) || !image?.complete ||
      !(image.naturalWidth > 0) || image.failed) return false;
  const size = radius * layout.size;
  if (layout.clipToBody) {
    ctx.save(); ctx.beginPath();
    ctx.arc(0, 0, radius, 0, Math.PI * 2); ctx.clip();
  }
  drawImage(ctx, image, -size / 2, radius * layout.y - size / 2, size, size);
  if (layout.clipToBody) ctx.restore();
  return true;
}

// 世界绘制复用高分辨率缓存回调，头像直接使用相同贴图和几何。
export function drawFlowerBandage(ctx, radius, image, drawImage = drawAttachmentImage) {
  return drawFlowerAttachment(ctx, radius, image, flowerAttachmentLayout.bandage, drawImage);
}

export function drawFlowerAntennae(ctx, radius, image, drawImage = drawAttachmentImage) {
  return drawFlowerAttachment(ctx, radius, image, flowerAttachmentLayout.antennae, drawImage);
}

export function detachmentBarEndpoint(value) {
  if (!Number.isFinite(value)) return 0;
  if (value < 0) return -Math.log1p(-value * 4) / 4;
  if (value > 1) return 1 + Math.log1p((value - 1) * 4) / 4;
  return value;
}

export function getFlowerFrameLayout(radius, uiScale = 1, isOwner = false,
                                     { hasMana = true, hasDetachment = true } = {}) {
  const s = Math.max(0.5, Math.min(1.5, uiScale || 1));
  const r = Math.max(0, radius);
  const nameSize = Math.max(8 * s, Math.min(12 * s, r * 0.6));
  const gap = 3 * s;
  const nameBaseline = r + gap + nameSize;
  const top = isOwner ? r + 5 * s : nameBaseline + gap;
  const barHeight = Math.max(5, 7 * s, Math.min(10 * s, r * 0.34));
  const manaHeight = hasMana ? Math.max(4, barHeight * 0.8) : 0;
  const detachmentHeight = hasDetachment ? Math.max(3.5, barHeight * 0.68) : 0;
  const width = Math.max(36 * s, Math.min(80 * s, r * 3.2));
  const barGap = Math.max(1.5, 2 * s);
  const detachmentY = top + (hasMana ? manaHeight + barGap : 0);
  const barY = detachmentY + (hasDetachment ? detachmentHeight + barGap : 0);
  return {
    width, manaWidth: width * .82, detachmentWidth: width * .66,
    barY, barHeight, nameSize, nameBaseline, top, manaHeight, detachmentHeight, detachmentY,
    levelY: barY + barHeight + 2 * s,
    levelSize: nameSize * 0.82,
  };
}
