// 视频按实际 PTS 逐帧测得：下方工具面板竖直滑入，上方窗口从左滑入；退出沿原方向回退并淡出。
export const panelMotion = Object.freeze({ enterMs: 280, exitMs: 150, decayPerSecond: 30 });
const active = new WeakMap();

export function panelProgress(elapsedMs, durationMs, lowFps = false) {
  if (!(durationMs > 0) || elapsedMs >= durationMs) return 1;
  if (lowFps) {
    const fraction = Math.max(0, elapsedMs) / durationMs;
    return fraction * (2 - fraction);
  }
  const t = Math.max(0, elapsedMs) / 1000, end = durationMs / 1000;
  return -Math.expm1(-panelMotion.decayPerSecond * t) / -Math.expm1(-panelMotion.decayPerSecond * end);
}

export function closedPanelOffset(id, { left = 0, top = 0, width = 0, height = 0,
  viewportWidth = 0, viewportHeight = 0, direction } = {}) {
  const edge = direction || ({ settingsPanel: "left", codexPanel: "left", accountPanel: "left",
    consolePanel: "top" })[id] || "bottom";
  switch (edge) {
    case "center": return { x: 0, y: 0 };
    case "left": return { x: -left - width - 8, y: 0 };
    case "right": return { x: Math.max(0, viewportWidth - left) + 8, y: 0 };
    case "top": return { x: 0, y: -top - height - 8 };
    default: return { x: 0, y: Math.max(0, viewportHeight - top) + 8 };
  }
}

export function transitionPanel(element, visible, applyState = () => {
  element.classList.toggle("open", visible);
  element.setAttribute("aria-hidden", String(!visible));
}, { onFinish = () => {}, enterDuration = panelMotion.enterMs, exitDuration = panelMotion.exitMs } = {}) {
  const previous = active.get(element);
  const wasVisible = element.classList.contains("open") || !!previous || element.getAttribute?.("aria-hidden") === "false";
  let from;
  if (wasVisible && globalThis.getComputedStyle) {
    const style = getComputedStyle(element);
    const translation = style.translate?.split(/\s+/).map(parseFloat);
    from = { x: translation?.[0] || 0, y: translation?.[1] || 0,
      scale: parseFloat(style.scale) || 1, opacity: Number(style.opacity) || 0 };
  }
  if (previous) { previous.cancel(); active.delete(element); }
  element.classList.remove("ui-panel-entering", "ui-panel-exiting");
  applyState();
  element.inert = !visible;
  const direction = element.dataset?.uiMotion;
  const centered = direction === "center";
  const offset = closedPanelOffset(element.id, { left: element.offsetLeft, top: element.offsetTop,
    width: element.offsetWidth, height: element.offsetHeight, direction,
    viewportWidth: globalThis.innerWidth || 0, viewportHeight: globalThis.innerHeight || 0 });
  const reduced = globalThis.matchMedia?.("(prefers-reduced-motion: reduce)")?.matches;
  const lowFps = element.ownerDocument?.body?.classList.contains("low-fps");
  if (reduced) {
    offset.x = Math.sign(offset.x) * 12;
    offset.y = Math.sign(offset.y) * 12;
  }
  from ??= { ...offset, scale: centered && !reduced ? .9 : 1, opacity: centered || reduced ? 0 : 1 };
  const duration = visible ? enterDuration : exitDuration;
  if ((!visible && !wasVisible) || !duration || !element.animate) { onFinish(); return; }
  const phase = visible ? "ui-panel-entering" : "ui-panel-exiting";
  const to = visible ? { x: 0, y: 0, scale: 1, opacity: 1 } : { ...offset, scale: centered && !reduced ? .9 : 1, opacity: 0 };
  element.classList.add(phase);
  const keyframes = Array.from({ length: 21 }, (_, i) => {
    const k = panelProgress(duration * i / 20, duration, lowFps);
    return { offset: i / 20, translate: `${from.x + (to.x - from.x) * k}px ${from.y + (to.y - from.y) * k}px`,
      scale: from.scale + (to.scale - from.scale) * k,
      opacity: from.opacity + (to.opacity - from.opacity) * k };
  });
  const animation = element.animate(keyframes, { duration, easing: "linear" });
  active.set(element, animation);
  animation.finished.then(() => {
    if (active.get(element) !== animation) return;
    active.delete(element); element.classList.remove(phase);
    onFinish();
  }).catch(() => {});
}
