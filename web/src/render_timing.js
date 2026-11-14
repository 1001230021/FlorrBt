let preparationMs = 0;

export function recordRenderPreparationCost(ms) {
  if (Number.isFinite(ms) && ms > 0) preparationMs += ms;
}

export function takeRenderPreparationCost() {
  const value = preparationMs;
  preparationMs = 0;
  return value;
}

export function stepRenderZoom(current, target, dt) {
  if (!Number.isFinite(target)) return current;
  if (!Number.isFinite(current)) return target;
  if (!Number.isFinite(dt) || !(dt > 0)) return current;
  const result = current + (target - current) * -Math.expm1(-12 * Math.min(dt, 0.25));
  return Math.abs(result - target) < 0.00001 ? target : result;
}

export function getRenderFrameTiming(elapsed) {
  const dt = Number.isFinite(elapsed) ? Math.max(0, Math.min(0.25, elapsed)) : 0;
  return { dt };
}
