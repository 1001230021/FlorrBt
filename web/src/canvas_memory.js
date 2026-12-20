import { renderProfile } from "./render_profile.js";

const listeners = new Set();
let pressureLevel = 0, retryAfter = 0;
let recoveryQueued = false, pressureIncreased = false;

export function onCanvasMemoryPressure(callback) {
  listeners.add(callback);
  return () => listeners.delete(callback);
}

export function canvasMemoryScale() {
  return Math.max(.5, .75 ** pressureLevel);
}

export function reportCanvasFailure() {
  const now = performance.now();
  const increased = now >= retryAfter;
  if (increased) {
    retryAfter = now + 2000;
    pressureLevel = Math.min(3, pressureLevel + 1);
  }
  pressureIncreased ||= increased;
  if (recoveryQueued) return;
  recoveryQueued = true;
  // Finish the current draw stack before invalidating shared surfaces. Nested
  // texture preparation may still be drawing into another cached canvas.
  queueMicrotask(() => {
    recoveryQueued = false;
    const changed = pressureIncreased;
    pressureIncreased = false;
    for (const callback of listeners) callback(changed);
  });
}

export function canAllocateCanvas() {
  return performance.now() >= retryAfter;
}

export function canvasSizeAllowed(width, height) {
  return Number.isSafeInteger(width) && Number.isSafeInteger(height) && width > 0 && height > 0 &&
    Math.max(width, height) <= renderProfile.maxCanvasDimension && width * height <= renderProfile.maxCanvasPixels;
}

export function releaseCanvas(canvas) {
  if (!canvas) return;
  // Reset both dimensions before growing a surface to avoid an intermediate
  // landscape-width × portrait-height allocation during rotation.
  try {canvas.width = 0;canvas.height = 0;} catch { /* The browser may already have discarded the backing store. */ }
}

export function resizeCanvasSurface(canvas, width, height) {
  if (!canvasSizeAllowed(width, height)) return false;
  if (canvas.width === width && canvas.height === height) return true;
  try {
    if (canvas.width || canvas.height) releaseCanvas(canvas);
    canvas.width = width;
    canvas.height = height;
    return true;
  } catch {
    releaseCanvas(canvas);
    reportCanvasFailure();
    return false;
  }
}

export function createCanvasSurface(width, height, { software = false, factory } = {}) {
  if (!canvasSizeAllowed(width, height) || !canAllocateCanvas()) return null;
  let canvas;
  try {
    canvas = factory ? factory(width, height) : typeof document !== "undefined"
      ? document.createElement("canvas") : new OffscreenCanvas(width, height);
    if (!canvas || !resizeCanvasSurface(canvas, width, height)) return null;
    const ctx = canvas.getContext("2d", software ? { willReadFrequently: true } : undefined);
    if (!ctx || ctx.isContextLost?.()) {
      releaseCanvas(canvas);
      reportCanvasFailure();
      return null;
    }
    canvas.addEventListener?.('contextlost', event => {
      event.preventDefault();
      releaseCanvas(canvas);
      reportCanvasFailure();
    });
    return canvas;
  } catch {
    releaseCanvas(canvas);
    reportCanvasFailure();
    return null;
  }
}
