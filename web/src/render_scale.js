import { state } from "./app_context.js";
import { normalizeRenderScaleMode } from "./client_settings.js";
import { t } from "./i18n.js";
import { minRenderScale, maxAutoDpr, resizeCanvas, resolveRenderScale, limitRenderScale } from "./viewport.js";

// 根据完整帧与后台准备开销自动调整分辨率，持续超时降低、持续空闲恢复。
// 预算约为观测刷新间隔的四分之三。
let lastDrawCostMs = null;
let lastFrameCostMs = null;
let drawCostEmaMs = 0;
let adaptiveOverMs = 0;
let adaptiveUnderMs = 0;
let observedPeakFps = 0;
let lastSampleTime = null;
const adaptiveStep = 0.25;
const adaptiveDownMs = 1500;
const adaptiveBusyDownMs = 2500;
const adaptiveUpMs = 7000;

// 注入日志和设置回调，避免循环导入。
let notifyConsoleLine = null;
let persistSettings = null;
let isPreparationBusy = null;

export function initRenderScale(options = {}) {
  notifyConsoleLine = options.addConsoleLine || null;
  persistSettings = options.saveSettings || null;
  // Parent can supply the global preparation queue's busy state.
  isPreparationBusy = options.isPreparationBusy || null;
}

export function noteSceneDrawCost(ms) {
  lastDrawCostMs = Number.isFinite(ms) && ms >= 0 ? ms : null;
}

export function noteRenderFrameCost(ms) {
  lastFrameCostMs = Number.isFinite(ms) && ms >= 0 ? ms : null;
}

export function sceneDrawCostEma() {
  return drawCostEmaMs;
}

function resetAdaptiveState() {
  state.adaptiveDpr = 0;
  lastFrameCostMs = null;
  lastDrawCostMs = null;
  drawCostEmaMs = 0;
  adaptiveOverMs = 0;
  adaptiveUnderMs = 0;
  lastSampleTime = null;
  observedPeakFps = 0;
}

// Welcome/scene entry starts a new workload. Menu timings must not carry over.
// This is transient auto state, not a persisted change to the user's setting.
export function resetRenderScaleForScene() {
  if (state.renderScaleMode !== "auto") return;
  resetAdaptiveState();
  resizeCanvas();
}

export function setRenderScaleMode(value) {
  state.renderScaleMode = normalizeRenderScaleMode(value);
  resetAdaptiveState();
  resizeCanvas();
  persistSettings?.();
}

export function updateAdaptiveRenderScale(paused = false, now = performance.now()) {
  // Loading can suppress scene draws entirely; full-frame/preparation cost is
  // still a valid sample. Consume each measurement once, including while paused.
  const costMs = lastFrameCostMs ?? lastDrawCostMs;
  lastFrameCostMs = lastDrawCostMs = null;
  if (paused || state.renderScaleMode !== "auto" || costMs === null || !Number.isFinite(now)) {
    adaptiveOverMs = adaptiveUnderMs = 0;
    lastSampleTime = null;
    return;
  }
  if (Number.isFinite(state.fps) && state.fps > 0)
    observedPeakFps = Math.max(
      observedPeakFps * 0.9995,
      Math.min(240, state.fps),
    );
  const sampleMs = lastSampleTime === null
    ? 1000 / Math.max(30, observedPeakFps || 60)
    : Math.max(0, Math.min(100, now - lastSampleTime));
  lastSampleTime = now;
  if (sampleMs <= 0) return;
  drawCostEmaMs =
    drawCostEmaMs <= 0
      ? costMs
      : drawCostEmaMs + (costMs - drawCostEmaMs) * -Math.expm1(-sampleMs / 325);

  const refreshMs = 1000 / Math.max(30, observedPeakFps || 60);
  const budgetMs = Math.min(12, Math.max(4.5, refreshMs * 0.75));
  const current = resolveRenderScale();
  const autoMax = Math.min(maxAutoDpr(), limitRenderScale(maxAutoDpr(), state.canvasWidth || 1, state.canvasHeight || 1));
  const busy = !!(state.mapLoadPromise || state.map?.chunkBuildQueue?.length ||
    state.map?.chunkBuilding || isPreparationBusy?.() ||
    Math.abs((state.renderViewZoomPercent ?? state.viewZoomPercent) - state.viewZoomPercent) > 0.01);

  const autoMin = Math.max(1, minRenderScale);
  if (drawCostEmaMs > budgetMs && current > autoMin) {
    adaptiveOverMs += sampleMs;
    adaptiveUnderMs = 0;
  } else if (!busy && drawCostEmaMs < budgetMs * 0.45 && current < autoMax) {
    adaptiveUnderMs += sampleMs;
    adaptiveOverMs = 0;
  } else {
    adaptiveOverMs = 0;
    adaptiveUnderMs = 0;
  }

  if (adaptiveOverMs >= (busy ? adaptiveBusyDownMs : adaptiveDownMs)) {
    applyAdaptiveRenderScale(
      Math.max(autoMin, current - adaptiveStep),
      "down",
    );
  } else if (adaptiveUnderMs >= adaptiveUpMs) {
    applyAdaptiveRenderScale(
      Math.min(autoMax, current + adaptiveStep),
      "up",
    );
  }
}

function applyAdaptiveRenderScale(next, direction) {
  adaptiveOverMs = 0;
  adaptiveUnderMs = 0;
  drawCostEmaMs = 0;
  if (Math.abs(next - state.dpr) < 0.01) return;
  state.adaptiveDpr = next;
  resizeCanvas();
  notifyConsoleLine?.(
    t(
      direction === "down"
        ? "status.renderScaleLowered"
        : "status.renderScaleRaised",
      { scale: String(next) },
    ),
  );
}
