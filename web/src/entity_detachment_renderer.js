import { detachmentGeometry, detachmentLevel, detachmentOpacity } from "./native_ghost_renderer.js";
import { DETACHMENT_DARK_FLOOR } from "./detachment_style.js";
import { sceneRasterBudget } from './raster_budget.js';
import { createCanvasSurface, releaseCanvas } from './canvas_memory.js';

const TAU = Math.PI * 2;
const surfaces = new Map();

export function detachmentFilter(value) {
  const level = detachmentLevel(value);
  const grayscale = Math.min(1, level * 2);
  const contrast = 1 + 2 * Math.max(0, level - .5);
  const filter = 'grayscale(' + grayscale + ') contrast(' + contrast + ')';
  // Lift the dark endpoint to the common gray floor after contrast clips its input.
  // These two filters map x to floor + (1-floor)*x without changing alpha.
  const floor = Math.max(0, (level - .5) * 2) * DETACHMENT_DARK_FLOOR;
  return floor > 0 ? filter + ' contrast(' + ((1 - floor) / (1 + floor)) + ') brightness(' + (1 + floor) + ')' : filter;
}

function drawSector(ctx, image, center, meshRadius, previous, next) {
  const determinant = previous.x * next.y - previous.y * next.x;
  if (Math.abs(determinant) < 1e-7) return;
  const px = previous.x * previous.scale, py = previous.y * previous.scale;
  const nx = next.x * next.scale, ny = next.y * next.scale;
  ctx.save();
  ctx.beginPath();
  ctx.moveTo(0, 0);
  ctx.lineTo(px * meshRadius, py * meshRadius);
  ctx.lineTo(nx * meshRadius, ny * meshRadius);
  ctx.closePath();
  ctx.clip();
  // Map the two source rays to the corresponding points on the polygon edge.
  ctx.transform(
    (px * next.y - nx * previous.y) / determinant,
    (py * next.y - ny * previous.y) / determinant,
    (nx * previous.x - px * next.x) / determinant,
    (ny * previous.x - py * next.x) / determinant,
    0, 0,
  );
  ctx.drawImage(image, -center, -center);
  ctx.restore();
}

export function drawDetachedSprite(ctx, { pos, extent, worldRadius, time, seed, value }, paint) {
  if (!(extent > 0) || !Number.isFinite(extent)) return;
  const transform = ctx.getTransform();
  const pixelRatio = Math.max(Math.hypot(transform.a, transform.b), Math.hypot(transform.c, transform.d));
  if (!(pixelRatio > 0) || !Number.isFinite(pixelRatio)) return;
  const side = extent * 3; // Reserve room for outward motion at the strongest detachment.
  const size = Math.max(32, Math.min(1024, 2 ** Math.ceil(Math.log2(side * pixelRatio))));
  const center = size / 2, scale = size / side;
  if (!surfaces.has(size)) {
    const key = {};
    let sourceCanvas = null, warpedCanvas = null;
    if (sceneRasterBudget.store(key,size*size*8,()=>{
      releaseCanvas(sourceCanvas);releaseCanvas(warpedCanvas);surfaces.delete(size);
    })) {
      sceneRasterBudget.touch(key);
      sourceCanvas = createCanvasSurface(size,size);
      warpedCanvas = createCanvasSurface(size,size);
      if (sourceCanvas && warpedCanvas) surfaces.set(size,{sourceCanvas,warpedCanvas,key});
      else sceneRasterBudget.remove(key);
    }
    if (!surfaces.has(size)) {
      ctx.save();ctx.globalAlpha*=detachmentOpacity(value);ctx.filter=detachmentFilter(value);
      try { paint(ctx); } finally { ctx.restore(); }
      return;
    }
  }
  // Six size buckets are shared by every entity, including the HUD and observer.
  const { sourceCanvas, warpedCanvas, key } = surfaces.get(size);
  sceneRasterBudget.touch(key);

  const source = sourceCanvas.getContext("2d");
  source.clearRect(0, 0, size, size);
  source.save();
  source.setTransform(scale, 0, 0, scale, center - pos.x * scale, center - pos.y * scale);
  try { paint(source); } finally { source.restore(); }

  const { count, points } = detachmentGeometry(worldRadius, time, seed, value);
  const angle = Math.atan2(points[0].y, points[0].x);
  const meshRadius = size * .72;
  const angularVertices = points.map(point => ({
    angle: (Math.atan2(point.y, point.x) - angle + TAU) % TAU,
    radius: Math.hypot(point.x, point.y),
  }));
  angularVertices[0].angle = 0;
  angularVertices.push({ angle: TAU, radius: angularVertices[0].radius });
  const output = warpedCanvas.getContext("2d");
  output.clearRect(0, 0, size, size);
  output.save();
  output.translate(center, center);
  // Add partial coverage at adjacent sector edges to avoid transparent seams.
  output.globalCompositeOperation = "lighter";
  let previous = { x: Math.cos(angle), y: Math.sin(angle), scale: Math.hypot(points[0].x, points[0].y) };
  // Fixed sampling rays avoid near-zero mesh triangles while a new outline
  // vertex separates from its parent. Each ray samples the current polygon edge.
  let edge = 0;
  for (let ray = 1; ray <= 48; ray++) {
    const offset = ray * TAU / 48;
    while (edge < count - 1 && angularVertices[edge + 1].angle < offset) edge++;
    const first = angularVertices[edge], last = angularVertices[edge + 1];
    const span = last.angle - first.angle;
    const within = offset - first.angle;
    const radius = first.radius * last.radius * Math.sin(span) /
      (first.radius * Math.sin(within) + last.radius * Math.sin(span - within));
    const direction = angle + offset;
    const next = { x: Math.cos(direction), y: Math.sin(direction), scale: radius };
    drawSector(output, sourceCanvas, center, meshRadius, previous, next);
    previous = next;
  }
  // All antialiased sector tips overlap at the origin; additive coverage there
  // can brighten opaque art and increase translucent art's alpha. Replace only
  // the center once from the source, including intentional transparent holes.
  // Keep a small screen-space core independent of the offscreen raster scale.
  const core = Math.max(4, Math.ceil(scale * 6));
  output.clearRect(-core, -core, core * 2, core * 2);
  output.drawImage(sourceCanvas, center - core, center - core, core * 2, core * 2,
    -core, -core, core * 2, core * 2);
  output.restore();

  ctx.save();
  ctx.globalAlpha *= detachmentOpacity(value);
  const filter = detachmentFilter(value);
  ctx.filter = ctx.filter && ctx.filter !== "none" ? ctx.filter + " " + filter : filter;
  ctx.drawImage(warpedCanvas, pos.x - side / 2, pos.y - side / 2, side, side);
  ctx.restore();
}
