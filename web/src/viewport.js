import { dom, state } from "./app_context.js";
import { renderProfile } from "./render_profile.js";
import { canvasMemoryScale, onCanvasMemoryPressure, reportCanvasFailure, resizeCanvasSurface } from "./canvas_memory.js";
import { requestRedraw } from "./render_invalidate.js";

// 独立管理画布尺寸、像素比与渲染比例，避免依赖游戏模块。
const { canvas, ctx } = dom;
let appliedDpr = 0;

// 最多四倍渲染比例，兼容高像素比及主动超采样。
export const maxRenderScale = 4;
export const minRenderScale = 0.75;

export function nativeDpr() {
  return Math.max(1, Math.min(maxRenderScale, window.devicePixelRatio || 1));
}

export function initialAutoDpr() {
  return Math.min(maxAutoDpr(), renderProfile.initialAutoDpr);
}

export function maxAutoDpr() {
  return Math.min(nativeDpr(), renderProfile.maxAutoDpr);
}

// auto 按帧预算调整原生像素比；native 固定原生比例；数值配置使用固定比例。
export function resolveRenderScale() {
  const mode = state.renderScaleMode;
  if (typeof mode === "number" && Number.isFinite(mode) && mode > 0)
    return mode;
  if (mode === "native") return nativeDpr();
  return state.adaptiveDpr > 0
    ? Math.min(state.adaptiveDpr, maxAutoDpr())
    : initialAutoDpr();
}

export function limitRenderScale(requested, width, height) {
  const sizeLimit = Math.min(renderProfile.maxCanvasDimension / width,
    renderProfile.maxCanvasDimension / height, Math.sqrt(renderProfile.maxCanvasPixels / (width * height)));
  return Math.max(.1, Math.min(requested, sizeLimit) * canvasMemoryScale());
}

export function resizeCanvas() {
  const requested = Math.max(
    minRenderScale,
    Math.min(maxRenderScale, resolveRenderScale()),
  );
  state.canvasWidth = Math.max(1, window.innerWidth);
  state.canvasHeight = Math.max(1, window.innerHeight);
  state.dpr = limitRenderScale(requested, state.canvasWidth, state.canvasHeight);
  const width = Math.max(1, Math.floor(state.canvasWidth * state.dpr));
  const height = Math.max(1, Math.floor(state.canvasHeight * state.dpr));
  const resized = canvas.width !== width || canvas.height !== height;
  // Assigning even the same size clears/reallocates a canvas and resets its context.
  if (!resizeCanvasSurface(canvas, width, height)) return false;
  const cssWidth = `${state.canvasWidth}px`, cssHeight = `${state.canvasHeight}px`;
  if (canvas.style.width !== cssWidth) canvas.style.width = cssWidth;
  if (canvas.style.height !== cssHeight) canvas.style.height = cssHeight;
  if (resized || appliedDpr !== state.dpr) {
    if (!ctx || ctx.isContextLost?.()) return false;
    ctx.setTransform(state.dpr, 0, 0, state.dpr, 0, 0);
    appliedDpr = state.dpr;
  }
  return resized;
}

let recoveryQueued = false;
onCanvasMemoryPressure(() => {
  if (recoveryQueued) return;
  recoveryQueued = true;
  queueMicrotask(() => { recoveryQueued = false; resizeCanvas(); requestRedraw(); });
});
canvas.addEventListener?.("contextlost", event => { event.preventDefault(); reportCanvasFailure(); });
canvas.addEventListener?.("contextrestored", () => { appliedDpr = 0; resizeCanvas(); requestRedraw(); });
