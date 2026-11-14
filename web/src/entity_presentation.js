import { MOB_IDS, PETAL_IDS, RARITY_IDS, STATE_IDS } from './generated_ids.js';
import { EXPANSION_MOBS, EXPANSION_PETALS } from './expansion_content.js';
import { prepareSvgImage } from './visual_assets.js';
import { centerPetalArtSvg, stripLivePetalLabel } from './petal_svg.js';
import { drawSpriteImage } from './sprite_raster_cache.js';
import { NETWORK_MISSILE_ENTITY_TYPE } from './protocol.js';
import { clientRuntimeConfig } from './client_config.js';
import { getEntityAppearance } from './entity_motion.js';
import { drawProceduralCactus } from './cactus_renderer.js';
import { drawNativeMob, nativeMobRig, cleanNativeMobSvg } from './native_mob_renderer.js';
import { drawProceduralPetal } from './procedural_petal_renderer.js';
import { petalAssetFor, petalAssetInfo, preparePetalAssetSvg, petalWorldRadiusScale } from './petal_asset_catalog.js';
import { LEGACY_PETAL_WORLD_SCALE } from './petal_geometry.js';
import { drawBeetle } from './beetle_sprite.js';
import { drawSandstorm } from './garden_mob_sprite.js';
import { drawLeechBody, leechHeadFacing } from './leech_body.js';
import { WASP_MISSILE_GEOMETRY } from './wasp_missile_geometry.js';
export { drawProceduralCactus, cactusGeometry } from './cactus_renderer.js';

export const PresentationAction = Object.freeze({
  Idle: 0, Windup: 1, Attack: 2, Recover: 3, Burrow: 4, Emerge: 5,
  Teleport: 6, Summon: 7, Guard: 8, DeathLock: 9, Drain: 10,
});
const TAU = Math.PI * 2;
const finite = (n, fallback = 0) => Number.isFinite(n) ? n : fallback;
const clamp = (n, a = 0, b = 1) => Math.max(a, Math.min(b, finite(n)));

// No numeric fallbacks: holes reserved for server mod proxies are deliberately absent.
export const mobPresentations = new Map(EXPANSION_MOBS.filter(e => Number.isInteger(MOB_IDS[e.key]))
  .map(e => [MOB_IDS[e.key], Object.freeze({ ...e, id: MOB_IDS[e.key] })]));
export const petalPresentations = new Map(EXPANSION_PETALS.filter(e => Number.isInteger(PETAL_IDS[e.key]))
  .map(e => [PETAL_IDS[e.key], Object.freeze({ ...e, asset: petalAssetFor(PETAL_IDS[e.key]), id: PETAL_IDS[e.key] })]));

// 召唤物保留自己的网络身份，渲染复用原生身体素材。
export const mobRenderAliases = new Map([
  [MOB_IDS.summoned_mummy, { key: 'summoned_mummy', name: 'SummonedMummy', asset: './assets/bandage_beetle.svg' }],
  [MOB_IDS.summoned_sandstorm, { key: 'summoned_sandstorm', name: 'SummonedSandstorm', asset: './assets/sandstorm.svg' }],
].filter(([id]) => Number.isInteger(id)));

export function expansionPetalAsset(type, rarity) {
  return petalPresentations.has(type) || (type === PETAL_IDS.fragment && rarity === RARITY_IDS.unique)
    ? petalAssetFor(type,rarity) : '';
}

// The snapshot itself is the timeline. Wall clock never advances a combat action,
// synthesizes a projectile, or carries a previous action across Idle/sequence wrap.
export function snapshotPresentation(snap) {
  const p = snap?.presentation;
  if (p) {
    const duration = Math.max(0, finite(p.duration));
    const elapsed = Math.max(0, finite(p.elapsed));
    return { action: clamp(p.action, 0, 10), variant: clamp(p.variant, 0, 255),
      sequence: finite(p.sequence) & 65535, elapsed, duration,
      progress: duration > 0 ? clamp(elapsed / duration) : 0,
      aimAngle: finite(p.aimAngle, finite(snap.angle)), authoritative: true };
  }
  const flags = snap?.flags || 0;
  return { action: flags & 0xf000 ? PresentationAction.Windup : flags & 1 ? PresentationAction.Attack : PresentationAction.Idle,
    variant: (flags >> 4) & 7, sequence: 0, elapsed: 0, duration: 0, progress: 0,
    aimAngle: finite(snap?.angle), authoritative: false };
}

export function presentationIdentity(snap, scene = 0) {
  return `${scene}:${snap.entityId}:${snap.entityGeneration ?? 'legacy'}:${snap.entityType}`;
}

// Caches hold art only. Entity motion lives on entity objects and is guarded by
// incarnation + scene; reused network IDs cannot inherit timing or poses.
export class PresentationScene {
  constructor() { this.reset(); }
  reset() { this.generation = (this.generation || 0) + 1; this.actors = new WeakMap(); this.remnants = new Map(); }
  pruneRemnants(now) {
    for (const [key, remnant] of this.remnants) if (now >= remnant.expiresAt) this.remnants.delete(key);
  }
  observe(entity, snap, now = 0, { recordDeath = true } = {}) {
    const key = presentationIdentity(snap, this.generation);
    let actor = this.actors.get(entity);
    if (!actor || actor.key !== key) {
      actor = { key, bornAt: now, sequence: null };
      this.actors.set(entity, actor);
    }
    actor.sequence = snap.presentation?.sequence ?? null;
    actor.action = snapshotPresentation(snap).action;
    // Visibility loss is never death. Only authoritative HP/dead flag creates a
    // short-lived decorative tomb; it never enters the entity/collision map.
    if (recordDeath && snap.entityType === MOB_IDS.tomb) {
      this.pruneRemnants(now);
      if ((snap.flags & 4) || snap.hpPercent <= 0) {
        // Repeated dead snapshots cannot restart or extend an expired fade.
        if (!actor.deathObserved) {
          actor.deathObserved = true;
          const duration = clientRuntimeConfig.deathFadeDuration;
          if (duration > 0) this.remnants.set(key, { ...snap, pos: { ...snap.pos }, key,
            createdAt: now, duration, expiresAt: now + duration });
          if (this.remnants.size > 256) this.remnants.delete(this.remnants.keys().next().value);
        }
      } else {
        actor.deathObserved = false;
        this.remnants.delete(key);
      }
    }
    return actor;
  }
}
export const presentationScene = new PresentationScene();

export function prepareMobSvg(svg, entry = {}) {
  const clean = cleanNativeMobSvg(svg);
  if (typeof DOMParser === 'undefined') return clean;
  const root = new DOMParser().parseFromString(clean, 'image/svg+xml').documentElement;
  const paths = [...root.querySelectorAll('path')];
  // 删去卡片标签，部件裁剪与定位由原生分件描述决定。
  if (entry.key === 'ghost') paths.slice(0, 10).forEach(n => n.remove());
  if (entry.key === 'mecha_wasp') paths.slice(0, 6).forEach(n => n.remove());
  if (entry.key === 'hel_wasp') paths.slice(0, 10).forEach(n => n.remove());
  if (entry.key === 'wasp') paths.slice(0, 2).forEach(n => n.remove());
  if (entry.key === 'scorpion') paths.slice(22, 24).forEach(n => n.remove());
  if (['centipede', 'evil_centipede', 'desert_centipede', 'hel_centipede'].includes(entry.key))
    paths.slice(0, 4).forEach(n => n.remove());
  return centerPetalArtSvg(new XMLSerializer().serializeToString(root));
}
export function prepareExpansionPetalSvg(svg, entry = {}, options = {}) {
  return preparePetalAssetSvg(svg, entry.id ?? entry.key, options.rarity ?? 0, options);
}
export function expansionCardSvg(svg, src) {
  const entry = EXPANSION_PETALS.find(e => e.asset === src);
  if (!entry || typeof DOMParser === 'undefined') return stripLivePetalLabel(svg);
  const centered = prepareExpansionPetalSvg(svg, entry, {single:true});
  const root = new DOMParser().parseFromString(centered, 'image/svg+xml').documentElement;
  root.setAttribute('x','26'); root.setAttribute('y','19');
  root.setAttribute('width','58'); root.setAttribute('height','58');
  return `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 110 110">${new XMLSerializer().serializeToString(root)}</svg>`;
}
export function presentationImage(entry, petal = false) {
  return prepareSvgImage(entry.asset, petal ? 'expansion-petal-centered-v2' : 'expansion-mob-centered-v2',
    petal ? svg => prepareExpansionPetalSvg(svg, entry) : svg => prepareMobSvg(svg, entry));
}

// 按本体与体节身份缓存显式分件。
export function mobRig(entry, bodyPart = 0) { return nativeMobRig(entry, bodyPart); }
const ready = image => image && !image.failed && image.complete && image.naturalWidth > 0;
function sprite(ctx, image, radius) {
  if (!ready(image)) return false;
  drawSpriteImage(ctx, image, -radius, -radius, radius * 2, radius * 2);
  return true;
}

export function drawCutterGear(ctx, pos, radius, time) {
  if (!(radius > 0)) return;
  const entry = petalPresentations.get(PETAL_IDS.cutter);
  if (!entry) return;
  // The original SVG's clip path cuts the circular hole out of its gear path.
  // Keep that native geometry intact and only rotate the prepared source image.
  const gear = prepareSvgImage(entry.asset, 'cutter-native-gear', text => prepareExpansionPetalSvg(text, entry));
  ctx.save(); ctx.translate(pos.x, pos.y); ctx.rotate(finite(time) * 2.8);
  sprite(ctx, gear, radius * 1.23); ctx.restore();
}

function animatePetal(ctx, style, phase, amount, p) {
  // Authoritative actions pose the native art itself, without added rings,
  // arrows, arcs or decorative lightning. No wall-clock action prediction.
  const progress = clamp(p.progress ?? (p.duration > 0 ? p.elapsed / p.duration : 0));
  if (p.action === PresentationAction.Windup) ctx.scale(1 - .1 * progress, 1 + .04 * progress);
  else if (p.action === PresentationAction.Attack) ctx.scale(1 + .08 * (1 - progress), 1 - .03 * (1 - progress));
  else if (p.action === PresentationAction.Recover) ctx.scale(1 + .04 * (1 - progress), 1 - .02 * (1 - progress));
  else if (p.action === PresentationAction.Summon) ctx.scale(1, 1 + .04 * Math.sin(progress * Math.PI));
  else if (p.action === PresentationAction.Guard) ctx.scale(.97, .97);
  else if (p.action === PresentationAction.Drain) ctx.scale(1.04, .96);
  const swing = Math.sin(phase), idle = Math.sin(phase * .3);
  switch (style) {
    case 'fly': ctx.scale(1 + .045 * Math.sin(phase * 4), 1 - .025 * Math.sin(phase * 4)); ctx.rotate(.025 * swing); break;
    case 'crawl': ctx.scale(1 + .055 * swing * amount, 1 - .035 * swing * amount); ctx.rotate(.045 * swing * amount); break;
    case 'walk': case 'crab': ctx.rotate(.035 * swing * amount); ctx.scale(1, 1 + .025 * Math.abs(swing) * amount); break;
    case 'mantis': case 'scorpion': ctx.rotate(.03 * swing * amount); ctx.scale(1 + (p.action === 2 ? .09 : 0), 1); break;
    case 'spin': case 'gear': ctx.rotate(phase * (style === 'gear' ? .45 : .08)); break;
    case 'sway': ctx.rotate(.055 * idle); break;
    case 'breathe': case 'shell': ctx.scale(1 + .025 * idle, 1 - .025 * idle); break;
    case 'ghost': ctx.globalAlpha *= .64 + .12 * idle; ctx.scale(1 + .025 * swing, 1 - .025 * swing); break;
    case 'pinch': ctx.scale(1 + .06 * swing, 1 - .025 * swing); break;
    case 'shimmer': case 'electric': ctx.globalAlpha *= .9 + .1 * Math.cos(phase); break;
    case 'missile': ctx.scale(1 + .035 * swing, 1); break;
    // Stone, nests and inert objects deliberately stay anchored. Combat cues are
    // driven by snapshotPresentation, including summon/emerge and death lock.
    default: break;
  }
}

export function drawRegisteredMob(ctx, entity, { pos, radius, time = 0, scene = presentationScene, inert = false, leechChain = null } = {}) {
  const snap = entity.snapshot;
  const entry = mobPresentations.get(snap.entityType) || mobRenderAliases.get(snap.entityType);
  if (!entry) return false;
  if (!(radius > 0)) return true;
  const actor = scene.observe(entity, snap, finite(entity.snapshotAt, time), { recordDeath: false });
  const p = inert ? { action: 0, aimAngle: snap.angle } : snapshotPresentation(snap);
  if (!inert && (p.action === PresentationAction.Burrow || snap.states?.some(s=>s.type===STATE_IDS.digging))) {
    ctx.save();ctx.fillStyle='#000';ctx.beginPath();ctx.arc(pos.x,pos.y,radius,0,TAU);ctx.fill();ctx.restore();
    return true;
  }
  if (entry.key === 'leech' && leechChain) {
    const rig=nativeMobRig(entry);
    if (leechChain.representative === entity) {
      const origin=entity.renderPos || snap.pos,scale=radius/snap.radius;
      for (const head of leechChain.members) {
        if (head.snapshot.segment || ((head.snapshot.flags>>4)&7)) continue;
        const headPos=head.renderPos || head.snapshot.pos;
        const headActor=scene.observe(head,head.snapshot,finite(head.snapshotAt,time),{recordDeath:false});
        const headPresentation=snapshotPresentation(head.snapshot);
        drawNativeMob(ctx,entry,head,headActor,headPresentation,{
          pos:{x:pos.x+(headPos.x-origin.x)*scale,y:pos.y+(headPos.y-origin.y)*scale},
          radius:head.snapshot.radius*scale,time,inert,hideBody:true,facingAngle:leechHeadFacing(head,leechChain,
            headPresentation.action===PresentationAction.Drain?headPresentation.aimAngle:null)});
      }
    }
    drawLeechBody(ctx,leechChain,entity,pos,radius,rig.leechStrokes);
    return true;
  }
  if (entry.key === 'summoned_mummy') {
    ctx.save();
    if (p.action === PresentationAction.Emerge) ctx.globalAlpha *= .35 + .65 * p.progress;
    drawBeetle(ctx, entry.asset, pos, radius, snap.entityId, finite(entity.renderAngle, snap.angle),
      inert ? 0 : clamp(entity.motionBlend), inert ? 0 : time, { summoned: false, forwardOffset: radius * .42 });
    ctx.restore();
    return true;
  }
  if (entry.key === 'summoned_sandstorm') {
    drawSandstorm(ctx,pos,radius,snap.entityId,inert?0:time,true);return true;
  }
  ctx.save();
  // 出土只改变显隐，不对身体做弹性缩放。
  if (p.action === PresentationAction.Emerge) ctx.globalAlpha *= .35 + .65 * p.progress;
  if (entry.key === 'cactus') drawProceduralCactus(ctx, pos, radius, snap.radius, snap.entityId);
  else drawNativeMob(ctx, entry, entity, actor, p, { pos, radius, time, inert, bodyPart: (snap.flags >> 4) & 7,
    hideBody: entry.key === 'leech' && !!leechChain,
    facingAngle:entry.key==='leech'?leechHeadFacing(entity,null,p.action===PresentationAction.Drain?p.aimAngle:null):null });
  ctx.restore(); return true;
}

export function drawRegisteredPetal(ctx, type, rarity, { pos, radius, angle = 0, time = 0, entityId = 0, presentation = null, equipmentOnFlower = false, beamLength = 0 } = {}) {
  const entry = petalPresentations.get(type);
  if (!entry) return false;
  if (!(radius > 0)) return true;
  if (equipmentOnFlower && ['cutter','pharaoh_crown','champion_crown','paranormal_goggles','mecha_antennae'].includes(entry.key)) return true;
  const options = { pos, radius, angle, time, entityId, presentation, equipmentOnFlower, beamLength };
  if (drawProceduralPetal(ctx, type, rarity, options)) return true;
  const phase = finite(time) * 6 + entityId * .73;
  ctx.save(); ctx.translate(pos.x, pos.y); ctx.rotate(finite(angle));
  animatePetal(ctx, entry.animation, phase, 1, presentation || { action: 0 });
  const asset = petalAssetFor(type, rarity);
  const single = prepareSvgImage(asset, `petal-native-single-v6-${rarity}`, text => preparePetalAssetSvg(text, type, rarity, {single:true}));
  // Centered art replaces the old six-radius card frame and its empty margins.
  sprite(ctx, single, radius * petalWorldRadiusScale(type,rarity));
  if (type === PETAL_IDS.card && presentation) {
    ctx.fillStyle='#fff';ctx.font=`bold ${Math.max(8,radius*.65)}px sans-serif`;
    ctx.textAlign='center';ctx.textBaseline='top';ctx.fillText(`×${(presentation.variant&3)+1}`,0,radius*1.25);
  }
  ctx.restore(); return true;
}

// The variant is EExpansionMissileKind from the authoritative snapshot. Legacy
// missiles have no presentation trailer and keep their existing renderer.
export function drawRegisteredProjectile(ctx, snap, pos, radius, angle) {
  if (snap.entityType !== NETWORK_MISSILE_ENTITY_TYPE || !snap.presentation) return false;
  const kind = snap.presentation.variant;
  if (!Number.isInteger(kind) || kind < 0 || kind > 9) return false;
  if (kind === 1 || kind === 3 || kind === 8 || kind === 9) {
    const mounts=WASP_MISSILE_GEOMETRY[kind===1?'scorpion':kind===9?'hel_wasp':kind===3?'wasp':'mecha_wasp'];
    const mount=mounts[Math.max(0,Math.min(mounts.length-1,Math.round(finite(snap.runtimeValue))))];
    const art=prepareSvgImage(mount.asset,'native-wasp-missile-v1',text=>text);
    if(!ready(art))return true;
    const scale=radius/mount.radius,box=mount.box;
    ctx.save();ctx.translate(pos.x,pos.y);ctx.rotate(finite(angle)-mount.sourceAngle);
    ctx.scale(scale,scale);ctx.translate(-mount.anchor[0],-mount.anchor[1]);
    drawSpriteImage(ctx,art,box.x,box.y,box.w,box.h);ctx.restore();return true;
  }
  // 传送预警使用红圈与五角星描边。
  if (kind === 7) {
    ctx.save(); ctx.translate(pos.x, pos.y); ctx.strokeStyle = '#ed202f'; ctx.lineWidth = Math.max(1.5, radius * .05);
    ctx.beginPath(); ctx.arc(0, 0, radius, 0, TAU); ctx.stroke(); ctx.beginPath();
    for (let i = 0; i <= 5; i++) { const a = -Math.PI / 2 + (i * 2 % 5) * TAU / 5;
      if (!i) ctx.moveTo(Math.cos(a) * radius, Math.sin(a) * radius); else ctx.lineTo(Math.cos(a) * radius, Math.sin(a) * radius); }
    ctx.stroke(); ctx.restore(); return true;
  }
  const type = kind === 2 ? PETAL_IDS.peas : kind === 4 ? PETAL_IDS.mecha_missile : kind === 5 ? PETAL_IDS.pearl : kind === 6 ? PETAL_IDS.basic : PETAL_IDS.missile;
  const info = petalAssetInfo(type, snap.rarity);
  const asset = kind === 2 ? './assets/petals/pea_missile.svg' : petalAssetFor(type, snap.rarity);
  const art = prepareSvgImage(asset, `native-projectile-v5-${kind}`, text => preparePetalAssetSvg(text, type, snap.rarity, { single: true }));
  ctx.save(); ctx.translate(pos.x, pos.y);
  if (kind <= 4 && kind !== 2) ctx.rotate(finite(angle) - (info?.sourceAngle ?? -Math.PI * .75));
  sprite(ctx, art, radius * (kind === 6 ? petalWorldRadiusScale(type, snap.rarity) * LEGACY_PETAL_WORLD_SCALE : 1.2));
  ctx.restore(); return true;
}

// Functional petals with no orbiting body are visible on the flower itself.
export function drawExpansionEquipment(ctx, snap, pos, radius, time, layer = 'over') {
  const slots = (snap.primarySlots || []).filter(s => s.petalType > 0 &&
    (!s.copies?.length || s.copies.some(copy => copy.state === 0)));
  if (layer === 'under') {
    if (slots.some(s => s.petalType === PETAL_IDS.cutter)) drawCutterGear(ctx, pos, radius, time);
    return;
  }
  for (const key of ['pharaoh_crown', 'champion_crown', 'paranormal_goggles', 'mecha_antennae']) {
    const slot = slots.find(s => s.petalType === PETAL_IDS[key]);
    if (!slot) continue;
    const info = petalAssetInfo(slot.petalType, slot.rarity);
    if (!info) continue;
    const layout = info.equipment;
    ctx.save(); ctx.translate(pos.x, pos.y + radius * (layout?.offsetY ?? -.05));
    const equipment = prepareSvgImage(info.asset, 'native-equipment-v6', text => preparePetalAssetSvg(text, slot.petalType, slot.rarity, {equipment:true}));
    sprite(ctx, equipment, radius * (layout?.radiusScale ?? .85)); ctx.restore();
  }
}

export function tombRemnantAppearance(remnant, now) {
  return getEntityAppearance({ visualMotion: {
    kind: 'exit', age: Math.max(0, now - remnant.createdAt), duration: remnant.duration,
    from: { alpha: .48, scale: 1, rotation: 0 }, mob: true,
  } });
}

export function drawTombRemnants(ctx, worldToScreen, worldLengthToScreen, liveEntities = new Map(), scene = presentationScene, now = performance.now() / 1000) {
  // Expire even when the sprite is offscreen or a retiring live entity covers it.
  scene.pruneRemnants(now);
  for (const snap of scene.remnants.values()) {
    const live = liveEntities.get(snap.entityId);
    if (live && presentationIdentity(live.snapshot, scene.generation) === snap.key) continue;
    const pos = worldToScreen(snap.pos), radius = worldLengthToScreen(snap.radius);
    if (pos.x + radius < 0 || pos.y + radius < 0 || pos.x - radius > ctx.canvas.width || pos.y - radius > ctx.canvas.height) continue;
    const appearance = tombRemnantAppearance(snap, now);
    ctx.save(); ctx.globalAlpha *= appearance.alpha;
    ctx.translate(pos.x, pos.y); ctx.rotate(finite(snap.angle));
    sprite(ctx, presentationImage(mobPresentations.get(MOB_IDS.tomb)), radius * 1.15 * appearance.scale);
    ctx.restore();
  }
}
