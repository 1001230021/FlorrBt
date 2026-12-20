export const DETACHMENT_DARK_COLOR = "#888888";
export const DETACHMENT_DARK_FLOOR = 136 / 255;

const transitions = new WeakMap();
const transitionSeconds = .14;

// Only the displayed concentration is eased. The server snapshot stays authoritative.
// Sharing the actor key keeps its body, attachments and HUD on the same value.
export function sampleDetachmentTransition(actor, time, concentration) {
  const target = Math.max(0, Math.min(1, Number.isFinite(concentration) ? concentration : 0));
  if (!actor || !Number.isFinite(time)) return target;
  const previous = transitions.get(actor);
  if (!previous || time < previous.time) {
    transitions.set(actor, { time, value: target, target });
    return target;
  }
  const elapsed = time - previous.time;
  previous.value += (previous.target - previous.value) * -Math.expm1(-elapsed / transitionSeconds);
  previous.time = time;
  previous.target = target;
  if (Math.abs(previous.value - target) < 1e-6) previous.value = target;
  return previous.value;
}
