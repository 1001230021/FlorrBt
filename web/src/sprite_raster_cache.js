import { state } from "./app_context.js";
import { sceneRasterBudget } from "./raster_budget.js";
import { requestRedraw } from "./render_invalidate.js";
import { enqueuePreparation } from "./preparation_queue.js";
import { createCanvasSurface } from "./canvas_memory.js";

// 按设备像素尺寸从几何重绘缓存，避免每实体每帧重新生成路径。
// 桶按 1.25 倍递增并向上取整，绘制只轻微缩小。
const spriteRasterCache = new Map();
// 超过缓存尺寸时回退矢量图，避免放大低分辨率位图；全部变体共享字节预算。
const maxBucketPx = 2048;
const minBucketPx = 8;
const bucketLogRatio = Math.log(1.25);
const pixelBuckets = new Uint16Array(maxBucketPx + 1);
const pendingRasters = new Map();
let pendingRasterCount = 0;

// 场景提供共用帧标记，避免每次绘制及缓存访问都读取时钟。
export function setSpriteRasterFrameTime(now = performance.now()) {
  sceneRasterBudget.beginFrame(Number.isFinite(now) ? now : performance.now());
}

// 受击闪光使用预着色缓存轮廓，避免画布滤镜创建临时表面。
let whiteTintActive = false;
let hitTintColor = "#ffffff";
const whiteSourceVariants = new WeakMap(); // 非图片源的弱引用着色缓存。
const redSourceVariants = new WeakMap();

export function setSpriteHitTint(active, color = "#ffffff") {
  whiteTintActive = !!active;
  hitTintColor = color === "#ff0000" ? color : "#ffffff";
}

function bucketPx(sizePx) {
  const clamped = Math.ceil(Math.max(minBucketPx, Math.min(maxBucketPx, sizePx)));
  if (pixelBuckets[clamped]) return pixelBuckets[clamped];
  const power = Math.ceil(
    Math.log(clamped / minBucketPx) / bucketLogRatio - 1e-6,
  );
  return pixelBuckets[clamped] = Math.min(
    maxBucketPx,
    Math.ceil(minBucketPx * Math.pow(1.25, Math.max(0, power))),
  );
}

export function drawSpriteImage(ctx, image, dx, dy, dw, dh) {
  if (!(dw > 0) || !(dh > 0)) return;
  if (image?.drawTexture || (typeof HTMLImageElement !== "undefined" && image instanceof HTMLImageElement)) {
    const transform=typeof ctx.getTransform==='function'?ctx.getTransform():null;
    const fallback=state.dpr||1;
    const scaleX=transform?Math.hypot(transform.a,transform.b):fallback;
    const scaleY=transform?Math.hypot(transform.c,transform.d):fallback;
    if(!Number.isFinite(scaleX)||!Number.isFinite(scaleY)||scaleX<=0||scaleY<=0)return;
    // 超大尺寸使用矢量源，避免拉伸有限尺寸缓存造成模糊。
    if (Math.max(dw*scaleX, dh*scaleY) > maxBucketPx && !whiteTintActive) {
      paintSource(ctx, image, dx, dy, dw, dh);
      return;
    }
    const entry = rasterizedSprite(image, dw, dh, false, scaleX, scaleY);
    if (entry) {
      const source = whiteTintActive
        ? whiteVariantForEntry(entry) || entry.canvas
        : entry.canvas;
      ctx.drawImage(source, dx, dy, dw, dh);
      return;
    }
    // 未加载图像无法着色，保留普通绘制回退。
    if (whiteTintActive && image.drawTexture) {
      const white = whiteVariantForSource(image);
      if (white) {
        ctx.drawImage(white, dx, dy, dw, dh);
        return;
      }
    }
    paintSource(ctx, image, dx, dy, dw, dh);
    return;
  }
  // 画布/位图直接绘制；着色副本以弱映射保存，允许按实体创建的画布回收。
  if (whiteTintActive) {
    const white = whiteVariantForSource(image);
    if (white) {
      ctx.drawImage(white, dx, dy, dw, dh);
      return;
    }
  }
  ctx.drawImage(image, dx, dy, dw, dh);
}

function paintSource(ctx, image, x, y, width, height) {
  // Entity fades, tints and shadows apply to the combined sprite. Painting its
  // paths separately under that compositing state would darken overlaps.
  const grouped = ctx.globalAlpha < 1 ||
    (ctx.globalCompositeOperation && ctx.globalCompositeOperation !== "source-over") ||
    (ctx.filter && ctx.filter !== "none") || ctx.shadowBlur > 0 ||
    ctx.shadowOffsetX || ctx.shadowOffsetY;
  if (image.drawTexture && (!grouped || (image.ensureRaster && !image.ensureRaster()))) image.drawTexture(ctx, x, y, width, height);
  else ctx.drawImage(image, x, y, width, height);
}

function rasterizedSprite(image, dw, dh, prepare = false, scaleX=state.dpr||1, scaleY=scaleX) {
  if (!image.complete || image.naturalWidth <= 0) return null;

  let cached = spriteRasterCache.get(image);
  const src = image.currentSrc || image.src || "";
  if (cached && cached.src !== src) {
    // 图像源被替换后丢弃旧栅格。
    for (const entry of cached.buckets.values()) sceneRasterBudget.remove(entry);
    cached = null;
  }
  if (!cached) {
    cached = { src, buckets: new Map() };
    spriteRasterCache.set(image, cached);
  }

  const bucketW = bucketPx(dw * scaleX);
  const bucketH = bucketPx(dh * scaleY);
  const key = bucketW * 100000 + bucketH;
  let entry = cached.buckets.get(key);
  if (!entry) {
    if (!prepare) {
      queueSpriteRaster(image, dw, dh, key, src, scaleX, scaleY);
      // 缩小时可复用更清晰缓存等待目标桶，不能放大粗糙缓存或漏绘。
      let fallback = null;
      for (const candidate of cached.buckets.values()) {
        if (candidate.canvas.width >= bucketW && candidate.canvas.height >= bucketH &&
            (!fallback || candidate.bytes < fallback.bytes)) fallback = candidate;
      }
      if (fallback) { sceneRasterBudget.touch(fallback); return fallback; }
      return null; // 位图就绪前直接绘制已解码矢量图。
    }
    const bytes = bucketW * bucketH * 4;
    if (!sceneRasterBudget.makeRoom(bytes)) return null;
    const canvas = createCanvasSurface(bucketW, bucketH);
    if (!canvas) return null;
    const context = canvas.getContext("2d");
    if (!context) { canvas.width = canvas.height = 0; return null; }
    try {
      paintSource(context, image, 0, 0, bucketW, bucketH);
    } catch {
      canvas.width = canvas.height = 0;
      return null;
    }
    entry = { canvas, white: null, red: null, bytes };
    const owner = cached, created = entry;
    if (!sceneRasterBudget.store(entry, entry.bytes, () => {
      if (created.white) sceneRasterBudget.remove(created.white);
      if (created.red) sceneRasterBudget.remove(created.red);
      owner.buckets.delete(key);
      if (!owner.buckets.size && spriteRasterCache.get(image) === owner) spriteRasterCache.delete(image);
      canvas.width = canvas.height = 0;
    })) {
      canvas.width = canvas.height = 0;
      return null;
    }
    // 存入新桶可能淘汰该图像最后一个旧桶。
    spriteRasterCache.set(image, cached);
    cached.buckets.set(key, entry);
  }
  sceneRasterBudget.touch(entry);
  return entry;
}

function queueSpriteRaster(image, dw, dh, key, src, scaleX, scaleY) {
  let pending = pendingRasters.get(image);
  const existing = pending?.get(key);
  const dpr = state.dpr || 1;
  if (existing) {
    // The same pixel bucket can be requested at a new zoom/DPR or image URL.
    // Keep one queued job, using the most recent visible request.
    Object.assign(existing, { dw, dh, src, dpr, scaleX, scaleY, frame: sceneRasterBudget.frame });
    return;
  }
  if (pendingRasterCount >= 128) return;
  if (!pending) { pending = new Map(); pendingRasters.set(image, pending); }
  const job = { image, dw, dh, key, src, dpr, scaleX, scaleY, frame: sceneRasterBudget.frame };
  pending.set(key, job);
  pendingRasterCount++;
  const finish = () => {
    if (pending.get(key) !== job) return;
    pending.delete(key);
    if (!pending.size) pendingRasters.delete(image);
    pendingRasterCount--;
  };
  enqueuePreparation((function* () {
    try { prepareSpriteRaster(job.image, job.dw, job.dh, job.scaleX, job.scaleY); }
    finally { finish(); }
  })(), {
    priority: 2,
    valid: () => sceneRasterBudget.frame - job.frame <= 3 &&
      (state.dpr || 1) === job.dpr && (image.currentSrc || image.src || "") === job.src,
  }).then(finish, finish); // A cancelled iterator may never enter its try/finally.
}

function prepareSpriteRaster(image, dw, dh, scaleX=state.dpr||1, scaleY=scaleX) {
  // A single SVG draw is indivisible; the shared queue budgets and records CPU
  // time between images. Do not record the same preparation time here again.
  if (rasterizedSprite(image, dw, dh, true, scaleX, scaleY)) requestRedraw();
}

export function primeSpriteRasters(images) {
  return enqueuePreparation((function* () {
    for (const image of images) {
      if (image?.complete && image.naturalWidth > 0 && !image.failed)
        prepareSpriteRaster(image, 64, 64);
      yield;
    }
  })(), { priority: -1 });
}

function whitenedCanvas(source, width, height) {
  if (!(width > 0) || !(height > 0)) return null;
  if (!sceneRasterBudget.makeRoom(width * height * 4)) return null;
  const canvas = createCanvasSurface(width, height);
  if (!canvas) return null;
  const context = canvas.getContext("2d");
  if (!context) { canvas.width = canvas.height = 0; return null; }
  try {
    if (source.ensureRaster && !source.ensureRaster()) { canvas.width=canvas.height=0;return null; }
    context.drawImage(source, 0, 0, width, height);
  } catch {
    canvas.width = canvas.height = 0;
    return null;
  }
  context.globalCompositeOperation = "source-in";
  context.fillStyle = hitTintColor;
  context.fillRect(0, 0, width, height);
  return canvas;
}

function whiteVariantForEntry(entry) {
  const key = hitTintColor === "#ff0000" ? "red" : "white";
  if (entry[key]) { sceneRasterBudget.touch(entry[key]); return entry[key]; }
  const white = whitenedCanvas(
    entry.canvas,
    entry.canvas.width,
    entry.canvas.height,
  );
  if (!white) return null;
  if (!sceneRasterBudget.store(white, entry.bytes, () => {
    if (entry[key] === white) entry[key] = null;
    white.width = white.height = 0;
  })) { white.width = white.height = 0; return null; }
  entry[key] = white;
  sceneRasterBudget.touch(white);
  return white;
}

function whiteVariantForSource(source) {
  const variants = hitTintColor === "#ff0000" ? redSourceVariants : whiteSourceVariants;
  const width = Math.floor(source.width || source.naturalWidth || 0);
  const height = Math.floor(source.height || source.naturalHeight || 0);
  if (!(width > 0) || !(height > 0)) return null;
  // A canvas owned by the shared budget is visible too; keep it alive while
  // making room for the copy, just as rasterizedSprite pins image entries.
  sceneRasterBudget.touch(source);
  const cached = variants.get(source);
  if (cached && cached.width === width && cached.height === height) {
    sceneRasterBudget.touch(cached.canvas);
    return cached.canvas;
  }
  if (cached) sceneRasterBudget.remove(cached.canvas);
  const canvas = whitenedCanvas(source, width, height);
  if (!canvas) return null;
  if (!sceneRasterBudget.store(canvas, width * height * 4, () => {
    if (variants.get(source)?.canvas === canvas) variants.delete(source);
    canvas.width = canvas.height = 0;
  })) { canvas.width = canvas.height = 0; return null; }
  variants.set(source, { canvas, width, height });
  sceneRasterBudget.touch(canvas);
  return canvas;
}
