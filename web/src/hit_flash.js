const duration = 0.15;
const maxEvents = 16;
const noFlash = Object.freeze({ alpha: 0, white: 0, red: 0, color: '#ff0000' });

export function recordHitFlash(entity, now, fallback = false) {
  if (!entity || !Number.isFinite(now)) return;
  const events = (entity.hitFlashes || []).filter(at => now - at < duration);
  // The health snapshot can describe a hit already delivered as combat feedback.
  if (fallback && events.some(at => Math.abs(now - at) < 0.075)) return;
  events.push(now);
  entity.hitFlashes = events.slice(-maxEvents);
  entity.hurtFlashAge = 0;
}

export function sampleHitFlash(entity, now) {
  const events = entity?.hitFlashes;
  const count = events?.length || 0;
  const fallbackAge = entity?.hurtFlashAge ?? duration;
  if (count ? now - events[count - 1] >= duration : fallbackAge >= duration) return noFlash;
  let alpha = 0, white = 0;
  for (let index = 0; index < (count || 1); index++) {
    const age = count ? now - events[index] : fallbackAge;
    if (!(age >= 0 && age < duration)) continue;
    const amount = 1 - age / duration;
    white *= 1 - amount;
    if (age <= duration * 0.1) white += amount;
    alpha = alpha * (1 - amount) + amount;
  }
  if (!(alpha > 0)) return noFlash;
  const channel = alpha > 0 ? Math.round(255 * white / alpha) : 0;
  const hex = channel.toString(16).padStart(2, "0");
  return { alpha, white, red: white < 1 ? Math.max(0, (alpha - white) / (1 - white)) : 0,
    color: `#ff${hex}${hex}` };
}
