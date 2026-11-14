import { petalCardVanishPose } from "./card_motion.js";
import { clientRuntimeConfig } from "./client_config.js";

const rest = Object.freeze({ alpha: 1, scale: 1, rotation: 0 });
const clamp01 = value => Math.max(0, Math.min(1, value));

export function getEntityAppearance(entity) {
  const motion = entity?.visualMotion;
  if (!motion) return rest;
  const p = clamp01(motion.age / motion.duration);
  const eased = p * p * (3 - 2 * p);
  if (motion.kind === "exit") {
    const growth = motion.mob ? clientRuntimeConfig.deathScaleBoost : motion.defeated ? 0.12 : 0;
    const pose = motion.card ? petalCardVanishPose(p)
      : { alpha: 1 - eased, scale: 1 + growth * eased, rotation: 0 };
    return { alpha: motion.from.alpha * pose.alpha, scale: motion.from.scale * pose.scale,
      rotation: motion.from.rotation + pose.rotation };
  }
  const settle = 1 - (1 - p) ** 3;
  return {
    alpha: motion.from.alpha + (1 - motion.from.alpha) * settle,
    scale: motion.from.scale + (1 - motion.from.scale) * settle,
    // 重新出现时完成当前旋转，不突然反向。
    rotation: motion.from.rotation + (motion.targetRotation - motion.from.rotation) * settle,
  };
}

export function beginEntityAppearance(entity, { immediate = false, card = false } = {}) {
  entity.visualMotion = immediate ? null : {
    kind: "enter", age: 0, duration: card ? 0.18 : 0.12,
    from: { alpha: 0, scale: card ? 0.88 : 0.97, rotation: 0 }, targetRotation: 0,
  };
}

export function beginEntityExit(entity, now, { card = false, defeated = false, mob = false } = {}) {
  if (entity.dying) return;
  const from = getEntityAppearance(entity);
  entity.visualMotion = { kind: "exit", age: 0,
    duration: card ? 0.3 : mob ? clientRuntimeConfig.deathFadeDuration : defeated ? 0.24 : 0.16,
    from: { ...from }, card, defeated, mob };
  // 生物淡出短暂延续最后轨迹；卡片原地消失，过时采样和传送不产生飞行动画。
  const velocity = entity.snapshotVelocity;
  const fresh = now - (entity.snapshotAt ?? now) < 0.2;
  if (!card && fresh && entity.renderPos && Number.isFinite(velocity?.x) && Number.isFinite(velocity?.y)) {
    const speed = Math.hypot(velocity.x, velocity.y);
    const duration = entity.visualMotion.duration;
    const maxDistance = Math.min(80, Math.max(4, (entity.snapshot?.radius || 0) * 0.65));
    const scale = speed > 0 ? Math.min(1, maxDistance * 6 / (speed * (1 - Math.exp(-6 * duration)))) : 0;
    entity.visualMotion.coast = { origin: { ...entity.renderPos }, velocity: { x: velocity.x * scale, y: velocity.y * scale } };
  }
  entity.dying = true;
  entity.deathAge = 0;
  // 离场后不再按墙钟时间推进部件运动。
  entity.retirementTime = now;
}

export function resumeEntityAppearance(entity) {
  if (!entity.dying) return;
  const from = getEntityAppearance(entity);
  entity.visualMotion = { kind: "enter", age: 0, duration: 0.12, from: { ...from },
    targetRotation: Math.ceil(from.rotation / (Math.PI * 2)) * Math.PI * 2 };
  entity.dying = false;
  entity.deathAge = 0;
  entity.retirementTime = null;
}

export function stepEntityAppearance(entity, dt) {
  if (!Number.isFinite(dt) || dt < 0) return false;
  if (entity.dying) entity.deathAge = (entity.deathAge || 0) + dt;
  const motion = entity.visualMotion;
  if (!motion) return entity.dying && entity.deathAge >= 0.25;
  motion.age = Math.min(motion.duration, motion.age + dt);
  if (motion.coast) {
    const displacementTime = -Math.expm1(-6 * motion.age) / 6;
    entity.renderPos = {
      x: motion.coast.origin.x + motion.coast.velocity.x * displacementTime,
      y: motion.coast.origin.y + motion.coast.velocity.y * displacementTime,
    };
  }
  if (motion.age < motion.duration) return false;
  if (motion.kind === "exit") return true;
  entity.visualMotion = null;
  return false;
}

export function getDropCardTilt(entityId, time) {
  return Math.sin(entityId * 2.39996 + time * 1.3) * 0.08;
}

// 由速度折算固定 20Hz 位移强度，避免包频率或身体尺寸改变步行动画。
export function stepEntityGait(entity, dt, now, snapshotInterval = 0.05) {
  const age = Math.max(0, now - (entity.snapshotAt ?? now));
  const grace = Math.max(0.12, snapshotInterval * 2.5);
  const freshness = clamp01(1 - Math.max(0, age - grace) / 0.15);
  const speed = Math.hypot(entity.snapshotVelocity?.x || 0, entity.snapshotVelocity?.y || 0);
  const referenceMove = speed * 0.05;
  const target = clamp01((referenceMove - 0.16) / 1.25) * freshness;
  const current = entity.motionBlend || 0;
  entity.motionBlend = current + (target - current) * (1 - Math.exp(-(target > current ? 18 : 14) * dt));
}

// 两种观察视图使用同一份位置采样估算动作强度；这里只驱动动画，不外推位置。
export function sampleEntityVelocity(entity,snap,previousSnapshot) {
  if(!entity||!snap?.pos||!previousSnapshot?.pos)return;
  const dt=Math.max(.005,(entity.snapshotAt||0)-(entity.lastSnapshotAt||0));
  const sample={x:(snap.pos.x-previousSnapshot.pos.x)/dt,y:(snap.pos.y-previousSnapshot.pos.y)/dt};
  const previous=entity.snapshotVelocity||sample,blend=clientRuntimeConfig.entitySnapshotVelocityBlend;
  entity.snapshotVelocity={x:previous.x+(sample.x-previous.x)*blend,y:previous.y+(sample.y-previous.y)*blend};
}
