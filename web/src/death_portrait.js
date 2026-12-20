import { drawFlowerDisc, drawFlowerFace, drawFlowerBandage, drawFlowerAntennae, getFlowerPalette, stepFlowerFace,
  flowerAttachmentLayout } from "./flower_renderer.js";
import { PETAL_IDS, STATE_IDS } from "./generated_ids.js";
import { getPetalTexture } from "./petal_svg.js";
import { drawProceduralPetal } from './procedural_petal_renderer.js';
import { deathPresentation } from './death_presentation.js';
import { drawRasterImage } from './map_raster_geometry.js';

const contexts = new WeakMap();
const portraitWidth = 192, portraitHeight = 144;
const equipmentPetals = new Set([
  PETAL_IDS.cutter, PETAL_IDS.pharaoh_crown, PETAL_IDS.champion_crown,
  PETAL_IDS.paranormal_goggles, PETAL_IDS.mecha_antennae,
]);

// 与 drawExpansionEquipment 的五种身体装饰一致，不将它们重复采样为环绕花瓣。
export function isPortraitEquipmentPetal(type) {
  return equipmentPetals.has(type);
}

function portraitPetalImage(image) {
  return image?.referenceSource ? getPetalTexture(image.referenceSource, "centered") || image : image;
}

/** 应用死亡快照前，从最后一帧存活世界绘制结果复制。
 * x/y：相对花心的绘制坐标；angle：相同坐标系下的弧度。
 * radius：原生美术可见半径（不含 SVG 透明留白）。每个可见副本单独记录，不由槽位重建。
 * 可选 palette 保存该帧花朵颜色，包括受击变色。
 * equipment: { primarySlots: [{ petalType, rarity, copies: [{ state }] }], timeSeconds }
 * equipment 保存同一存活帧传给 drawExpansionEquipment 的原始输入。
 * 保留全部 copies[].state（含失效副本），由共用绘制器决定装饰是否可见。
 * timeSeconds 为该帧 currentRenderTimeSeconds，单位是秒。
 */
export function freezeDeathPortrait(portrait = {}) {
  portrait ||= {};
  const petals = (portrait.petals || []).filter(petal => petal?.petalType > 0 && petal.rarity > 0 &&
    !isPortraitEquipmentPetal(petal.petalType) &&
    [petal.x, petal.y, petal.radius].every(Number.isFinite) && petal.radius > 0)
    .map(petal => Object.freeze({
      petalType: petal.petalType, rarity: petal.rarity, x: petal.x, y: petal.y,
      angle: Number.isFinite(petal.angle) ? petal.angle : 0, radius: petal.radius,
      alpha: Number.isFinite(petal.alpha) ? Math.max(0, Math.min(1, petal.alpha)) : 1,
      presentation: petal.presentation ? Object.freeze({...petal.presentation}) : null,
      animationTime: Number.isFinite(petal.animationTime) ? petal.animationTime : 0,
      entityId: petal.entityId || 0,
    }));
  const attachments = Object.fromEntries(['bandage', 'antennae', 'thirdEye', 'douli', 'disc', 'magicEye']
    .map(kind => [kind, !!portrait.attachments?.[kind]]));
  const palette = portrait.palette?.fill && portrait.palette?.border
    ? Object.freeze({ fill: portrait.palette.fill, border: portrait.palette.border }) : null;
  const equipment = Object.freeze({
    primarySlots: Object.freeze((portrait.equipment?.primarySlots || [])
      .filter(slot => slot?.petalType > 0).map(slot => Object.freeze({
        petalType: slot.petalType, rarity: slot.rarity,
        copies: Object.freeze((slot.copies || []).map(copy => Object.freeze({ state: copy.state }))),
      }))),
    timeSeconds: Number.isFinite(portrait.equipment?.timeSeconds) ? portrait.equipment.timeSeconds : 0,
  });
  return Object.freeze({
    flowerRadius: Number.isFinite(portrait.flowerRadius) && portrait.flowerRadius > 0 ? portrait.flowerRadius : 25,
    petals: Object.freeze(petals), attachments: Object.freeze(attachments), palette, equipment,
    states: Object.freeze((portrait.states || []).map(state => Object.freeze({ type: state.type }))),
  });
}

function fitPortraitPetals(portrait) {
  const flowerScale = deathPresentation.flowerRadius / portrait.flowerRadius;
  const sizeScale = Math.min(flowerScale, 27 / Math.max(1, ...portrait.petals.map(petal => petal.radius)));
  // Recompose only the captured copies; neither attack reach nor later equipment
  // changes affect the compact ellipse in the original death presentation.
  return portrait.petals.map((petal, index) => {
    const angle = deathPresentation.orbitPhase + index * Math.PI * 2 / portrait.petals.length;
    const x = Math.cos(angle) * deathPresentation.orbitX, y = Math.sin(angle) * deathPresentation.orbitY;
    const extent = Math.abs(Math.cos(petal.angle)) + Math.abs(Math.sin(petal.angle));
    const limit = Math.min(portraitWidth / 2 - 2 - Math.abs(x), portraitHeight / 2 - 2 - Math.abs(y)) / extent;
    // radius is already the calibrated visible radius captured from the world.
    return { ...petal, x, y, radius: Math.min(petal.radius * sizeScale, limit) };
  });
}

// drawEquipment 直接传入现有 drawExpansionEquipment，共用原生 SVG 制备；
// 画像不读取当前实体、配装或时钟。
export function drawDeathPortrait(canvas, summary, _now, {
  getImage, getAttachmentImage, drawEquipment,
} = {}) {
  if (!canvas || !summary) return;
  let cached = contexts.get(canvas);
  if (!cached) {
    const ctx = canvas.getContext("2d");
    if (!ctx) return;
    cached = { ctx, summary: null, petals: [] };
    contexts.set(canvas, cached);
  }
  const { ctx } = cached;
  const dpr = Math.max(1, Math.min(3, Number(globalThis.devicePixelRatio) || 1));
  if (canvas.width !== Math.round(portraitWidth * dpr) || canvas.height !== Math.round(portraitHeight * dpr)) {
    canvas.width = Math.round(portraitWidth * dpr);
    canvas.height = Math.round(portraitHeight * dpr);
  }
  if (cached.summary !== summary) {
    cached.summary = summary;
    cached.portrait = freezeDeathPortrait(summary.portrait);
    cached.petals = fitPortraitPetals(cached.portrait);
  }
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.clearRect(0, 0, portraitWidth, portraitHeight);
  ctx.translate(portraitWidth / 2, portraitHeight / 2);
  const { portrait } = cached;
  const has = kind => portrait.attachments[kind];
  const state = type => portrait.states.some(entry => entry.type === type);
  // 静止聚拢原生 SVG；上方花瓣置于花朵背后，让满配装时的 X 眼仍清晰。
  const drawPetals = behind => {
    for (const petal of cached.petals) {
      if ((petal.y < 0) !== behind || petal.alpha <= 0) continue;
      ctx.save(); ctx.globalAlpha = petal.alpha;
      const procedural = drawProceduralPetal(ctx, petal.petalType, petal.rarity, {
        pos:{x:petal.x,y:petal.y},radius:petal.radius,angle:petal.angle,time:petal.animationTime,
        entityId:petal.entityId,presentation:petal.presentation,
        normalizedRadius:true,
      });
      ctx.restore();
      if (procedural) continue;
      const source = getImage?.(petal.petalType, petal.rarity);
      if (!source?.complete || source.naturalWidth <= 0) continue;
      const image = portraitPetalImage(source);
      ctx.save(); ctx.globalAlpha = petal.alpha;
      ctx.translate(petal.x, petal.y); ctx.rotate(petal.angle);
      drawRasterImage(ctx,image, -petal.radius, -petal.radius, petal.radius * 2, petal.radius * 2); ctx.restore();
    }
  };
  drawPetals(true);
  const palette = portrait.palette || getFlowerPalette({ poisoned: state(STATE_IDS.poison),
    undead: state(STATE_IDS.undead), corrupted: state(STATE_IDS.corruption),
    psionic: state(STATE_IDS.psionic_connection), antiHeal: state(STATE_IDS.anti_heal) });
  const radius = deathPresentation.flowerRadius;
  const drawEquipmentLayer = layer => {
    if (!drawEquipment || !portrait.equipment.primarySlots.length) return;
    ctx.save();
    drawEquipment(ctx, portrait.equipment, { x: 0, y: 0 }, radius, portrait.equipment.timeSeconds, layer);
    ctx.restore();
  };
  // 沿用世界绘制层次：齿轮在身体下方，冠饰/护目镜/机甲触角在身体上方。
  // 两层均不继承死亡花朵的倾斜，并始终使用冻结的装备动画时刻。
  drawEquipmentLayer('under');
  const face = stepFlowerFace(null, { dead: true, deadTilt: deathPresentation.flowerTilt }, 0);
  ctx.save();
  ctx.rotate(deathPresentation.flowerTilt);
  drawFlowerDisc(ctx, radius, palette, has('disc'));
  if (has('bandage')) drawFlowerBandage(ctx, radius, getAttachmentImage?.("bandage"));
  drawFlowerFace(ctx, radius, face, palette, { magicEye: has('magicEye') });
  if (has('antennae')) drawFlowerAntennae(ctx, radius, getAttachmentImage?.("antennae"));
  if (has('thirdEye')) {
    const y = radius * flowerAttachmentLayout.thirdEye.y;
    ctx.strokeStyle = "#222"; ctx.lineWidth = 2; ctx.lineCap = "round";
    ctx.beginPath(); ctx.moveTo(-3, y - 3); ctx.lineTo(3, y + 3);
    ctx.moveTo(3, y - 3); ctx.lineTo(-3, y + 3); ctx.stroke();
  }
  if (has('douli')) {
    const image = getAttachmentImage?.("douli");
    const layout = flowerAttachmentLayout.douli;
    const width = radius * layout.size;
    if (image?.complete && image.naturalWidth > 0)
      drawRasterImage(ctx,image, -width / 2, radius * layout.y - width / 2, width, width);
  }
  ctx.restore();
  drawEquipmentLayer('over');
  drawPetals(false);
}
