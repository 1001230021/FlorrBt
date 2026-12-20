import { UI_FONT_FAMILY } from "./ui_typography.js";
import { dom, state } from "./app_context.js";
import { sceneRasterBudget } from './raster_budget.js';
import { renderProfile } from './render_profile.js';
import { createCanvasSurface, releaseCanvas, onCanvasMemoryPressure } from './canvas_memory.js';

// 文字按内容/样式及量化像素尺寸缓存，减少逐实体字形栅格化。
// 字体尚未加载时直接绘制，避免缓存回退字体。
const outlinedTextCache = new Map();
let outlinedTextCacheBytes = 0;
const outlinedTextCacheMaxBytes = (renderProfile.mobile ? 4 : 48) * 1024 * 1024;
const outlinedTextSizeLogRatio = Math.log(1.12);

function outlinedTextRaster(text, font, fill, stroke, lineWidthRatio, baseline) {
  const sizeMatch = /([\d.]+)px/.exec(font);
  if (!sizeMatch) return null;
  const cssSize = parseFloat(sizeMatch[1]);
  const deviceSize = Math.max(4, Math.min(220, cssSize * (state.dpr || 1)));
  const bucket = Math.ceil(
    Math.log(deviceSize) / outlinedTextSizeLogRatio - 1e-6,
  );
  const rasterSize = Math.exp(bucket * outlinedTextSizeLogRatio);
  const family = font.slice(sizeMatch.index + sizeMatch[0].length);
  const key = `${bucket}|${fill}|${stroke}|${lineWidthRatio}|${baseline}|${font.slice(0, sizeMatch.index)}|${family}|${text}`;
  let entry = outlinedTextCache.get(key);
  if (entry) {
    entry.lastUsed = performance.now();
    sceneRasterBudget.touch(entry.canvas);
    return entry;
  }

  const rasterFont = `${font.slice(0, sizeMatch.index)}${rasterSize.toFixed(2)}px${font.slice(sizeMatch.index + sizeMatch[1].length + 2)}`;
  const lineWidth = lineWidthRatio * rasterSize;
  const measuringCanvas = createCanvasSurface(1,1,{software:true});
  const measure = measuringCanvas?.getContext("2d");
  if (!measure) return null;
  measure.font = rasterFont;
  measure.textBaseline = baseline;
  const metrics = measure.measureText(text);
  releaseCanvas(measuringCanvas);
  const ascent = metrics.actualBoundingBoxAscent;
  const descent = metrics.actualBoundingBoxDescent;
  const bearing = metrics.actualBoundingBoxLeft;
  if (![ascent, descent, bearing, metrics.actualBoundingBoxRight].every(Number.isFinite)) return null;
  const pad = Math.ceil(lineWidth + rasterSize * 0.08) + 2;
  const width = Math.ceil(Math.max(1, bearing + metrics.actualBoundingBoxRight) + pad * 2);
  const height = Math.ceil(Math.max(1, ascent + descent) + pad * 2);

  if (width * height * 4 > outlinedTextCacheMaxBytes) return null;
  if (!sceneRasterBudget.makeRoom(width * height * 4)) return null;
  const canvas = createCanvasSurface(width,height,{software:true});
  if (!canvas) return null;
  const context = canvas.getContext("2d");
  if (!context) return null;
  context.font = rasterFont;
  context.textAlign = "left";
  context.textBaseline = baseline;
  context.lineJoin = "round";
  context.lineWidth = lineWidth;
  context.strokeStyle = stroke;
  context.fillStyle = fill;
  context.strokeText(text, pad + bearing, pad + ascent);
  context.fillText(text, pad + bearing, pad + ascent);

  entry = {
    canvas,
    pad,
    ascent,
    descent,
    bearing,
    textWidth: Math.max(1, metrics.width),
    rasterSize,
    bytes: width * height * 4,
    lastUsed: performance.now(),
  };
  if (!sceneRasterBudget.store(canvas,entry.bytes,()=>{
    if(outlinedTextCache.get(key)===entry) {
      outlinedTextCache.delete(key);outlinedTextCacheBytes-=entry.bytes;
    }
    releaseCanvas(canvas);
  })) {releaseCanvas(canvas);return null;}
  sceneRasterBudget.touch(canvas);
  outlinedTextCache.set(key, entry);
  outlinedTextCacheBytes += entry.bytes;
  if (outlinedTextCacheBytes > outlinedTextCacheMaxBytes)
    evictOutlinedTextRasters(entry);
  return entry;
}

function evictOutlinedTextRasters(protectedEntry) {
  const entries = Array.from(outlinedTextCache.entries()).sort(
    (a, b) => a[1].lastUsed - b[1].lastUsed,
  );
  for (const [key, entry] of entries) {
    if (outlinedTextCacheBytes <= outlinedTextCacheMaxBytes * 0.75) break;
    if (entry === protectedEntry) continue;
    sceneRasterBudget.remove(entry.canvas);
  }
}

function clearTextRasters() {
  for (const entry of outlinedTextCache.values()) sceneRasterBudget.remove(entry.canvas);
  outlinedTextCache.clear();
  outlinedTextCacheBytes = 0;
}
document.fonts?.addEventListener('loadingdone', clearTextRasters);
onCanvasMemoryPressure(clearTextRasters);

export function drawOutlinedText(
  text,
  x,
  y,
  {
    font = `700 14px ${UI_FONT_FAMILY}`,
    fill = "#fff",
    stroke = "#050506",
    lineWidth = 4,
    align = "center",
    baseline = "middle",
  } = {},
  ctx = dom.ctx,
) {
  const label = String(text ?? "");
  if (!label) return;

  if (document.fonts?.status === "loaded" && ctx.direction !== "rtl") {
    const sizeMatch = /([\d.]+)px/.exec(font);
    const cssSize = sizeMatch ? parseFloat(sizeMatch[1]) : 0;
    if (cssSize > 0) {
      const lineWidthRatio =
        Math.round(((lineWidth || 0) / cssSize) * 20) / 20;
      const entry = outlinedTextRaster(label, font, fill, stroke, lineWidthRatio, baseline);
      if (entry) {
        // 从缓存尺寸还原到实际请求尺寸。
        const scale = cssSize / entry.rasterSize;
        const padCss = entry.pad * scale;
        const textWidthCss = entry.textWidth * scale;
        const ascentCss = entry.ascent * scale;
        let left = x - padCss - entry.bearing * scale;
        if (align === "center") left -= textWidthCss * 0.5;
        else if (align === "right" || align === "end") left -= textWidthCss;
        const top = y - padCss - ascentCss;
        ctx.drawImage(
          entry.canvas,
          left,
          top,
          entry.canvas.width * scale,
          entry.canvas.height * scale,
        );
        return;
      }
    }
  }

  ctx.font = font;
  ctx.textAlign = align;
  ctx.textBaseline = baseline;
  ctx.lineJoin = "round";
  ctx.lineWidth = lineWidth;
  ctx.strokeStyle = stroke;
  ctx.fillStyle = fill;
  ctx.strokeText(text, x, y);
  ctx.fillText(text, x, y);
}
