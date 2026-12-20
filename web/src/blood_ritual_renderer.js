import { RARITY_IDS } from "./generated_ids.js";

const TAU = Math.PI * 2;
const fadeSurfaces = new Map();
const clamp01 = (value) => Math.max(0, Math.min(1, value));
const smoothstep = (value) => {
  const t = clamp01(value);
  return t * t * (3 - 2 * t);
};
const point = (radius, angle) => [radius * Math.cos(angle), radius * Math.sin(angle)];
const axis = (radius, tangent, angle) => [
  radius * Math.cos(angle) - tangent * Math.sin(angle),
  radius * Math.sin(angle) + tangent * Math.cos(angle),
];
const star = (radius, angle) => [0, 2, 4, 1, 3, 0].map((i) => point(radius, angle + i * TAU / 5));
const print = (radius, angle) => Array.from({ length: 10 }, (_, i) =>
  point(i % 2 === 0 ? radius : radius * .394, angle + i * Math.PI / 5));

function polygon(ctx, points) {
  ctx.moveTo(...points[0]);
  for (const p of points.slice(1)) ctx.lineTo(...p);
  ctx.closePath();
}

function fill(ctx, points, color) {
  ctx.beginPath();
  polygon(ctx, points);
  ctx.fillStyle = color;
  ctx.fill();
}

function line(ctx, points, color, width) {
  ctx.beginPath();
  ctx.moveTo(...points[0]);
  for (const p of points.slice(1)) ctx.lineTo(...p);
  ctx.strokeStyle = color;
  ctx.lineWidth = width;
  ctx.stroke();
}

function strokeStar(ctx, radius, angle, progress, color, width) {
  let remaining = clamp01(progress) * 5;
  if (remaining <= 0) return;
  const points = star(radius, angle), visible = [points[0]];
  for (let i = 0; i < 5 && remaining > 0; i++, remaining--) {
    const a = points[i], b = points[i + 1], fraction = Math.min(1, remaining);
    visible.push([a[0] + (b[0] - a[0]) * fraction, a[1] + (b[1] - a[1]) * fraction]);
  }
  line(ctx, visible, color, width);
}

export function bloodRitualStage(rarity) {
  if (rarity === RARITY_IDS.eternal || rarity === RARITY_IDS.unique) return 3;
  return rarity === RARITY_IDS.primordial ? 5 : 0;
}

export function bloodRitualMainPoints(pos, radius, time = 0, angle = 0) {
  if (!pos || radius <= 0 || ![pos.x, pos.y, radius, time, angle].every(Number.isFinite)) return [];
  const heading = -Math.PI / 2 + .013 * Math.sin((time % 6) * TAU / 6) - angle;
  return star(radius, heading).map(([x, y]) => ({ x: pos.x + x, y: pos.y + y }));
}

// Geometry and flat colors follow tools/blood_ritual_hybrid.py, stages 03 and 05.
// The server owns drawing and fading; the six-second clock only moves ornaments.
export function drawBloodRitualHybrid(ctx, options = {}) {
  if (!ctx || typeof ctx.save !== "function" || !options) return false;
  const { pos, radius, stage, time = 0, angle = 0, drawProgress = 1, alpha = 1 } = options;
  if ((stage !== 3 && stage !== 5) || !pos || radius <= 0 ||
      ![pos.x, pos.y, radius, time, angle, drawProgress, alpha].every(Number.isFinite)) return false;
  const progress = clamp01(drawProgress), opacity = clamp01(alpha);
  if (opacity <= 0 || progress <= 0) return true;
  if (opacity < 1 || ctx.globalAlpha < 1) {
    // Fade the complete print once, so overlapping star lines do not become
    // darker or more opaque than the rest of the ritual during its fade.
    const transform = ctx.getTransform();
    const pixelRatio = Math.max(Math.hypot(transform.a, transform.b), Math.hypot(transform.c, transform.d));
    if (!(pixelRatio > 0) || !Number.isFinite(pixelRatio)) return true;
    const extent = radius * 410 / 285;
    const size = Math.max(64, Math.min(2048, 2 ** Math.ceil(Math.log2(extent * 2 * pixelRatio))));
    if (!fadeSurfaces.has(size)) {
      const canvas = document.createElement("canvas");
      canvas.width = canvas.height = size;
      fadeSurfaces.set(size, canvas);
    }
    const canvas = fadeSurfaces.get(size), off = canvas.getContext("2d");
    off.clearRect(0, 0, size, size);
    drawBloodRitualHybrid(off, { ...options, pos: { x: size / 2, y: size / 2 },
      radius: radius * size / (extent * 2), alpha: 1 });
    ctx.save();
    try {
      ctx.filter = "none";
      ctx.globalCompositeOperation = "source-over";
      ctx.shadowBlur = ctx.shadowOffsetX = ctx.shadowOffsetY = 0;
      ctx.globalAlpha *= opacity;
      ctx.drawImage(canvas, pos.x - extent, pos.y - extent, extent * 2, extent * 2);
    } finally {
      ctx.restore();
    }
    return true;
  }
  const phase = (time % 6) * TAU / 6, wobble = Math.sin(phase);
  const heading = -Math.PI / 2 + .013 * wobble, reveal = smoothstep(progress);
  const primaryPrint = print(stage === 3 ? 317 : 321, heading - .018);

  ctx.save();
  try {
    ctx.filter = "none";
    ctx.globalCompositeOperation = "source-over";
    ctx.globalAlpha *= opacity;
    ctx.shadowBlur = 0;
    ctx.shadowOffsetX = ctx.shadowOffsetY = 0;
    ctx.setLineDash([]);
    ctx.lineCap = ctx.lineJoin = "round";
    ctx.translate(pos.x, pos.y);
    ctx.scale(radius / 285, radius / 285);
    ctx.rotate(-angle);

    if (stage === 5) {
      // Pillow replaces RGBA pixels when prints overlap. Exclude the primary
      // print from this pass so ordinary Canvas blending preserves its opacity.
      ctx.save();
      ctx.beginPath();
      polygon(ctx, [[-500, -500], [500, -500], [500, 500], [-500, 500]]);
      polygon(ctx, primaryPrint);
      ctx.clip("evenodd");
      fill(ctx, print(342, heading + .045), `rgba(215,64,76,${Math.round(22 * reveal) / 255})`);
      ctx.restore();
    }
    fill(ctx, primaryPrint, `rgba(215,64,76,${Math.round((48 + (stage - 1) * 3 + 5 * wobble) * reveal) / 255})`);
    strokeStar(ctx, stage === 3 ? 315 : 322,
      heading + (stage === 3 ? .105 : .13) + .018 * wobble, progress, "#d94b53", 3);
    strokeStar(ctx, 278, heading - .085 - .014 * wobble, progress, "#dc5960", 2.4);

    for (let i = 0; i < 5; i++) {
      const direction = heading + i * TAU / 5;
      const distance = (stage === 3 ? 343 : 372) + 2.5 * Math.sin(phase + i * TAU / 5);
      fill(ctx, [axis(distance - 7, 0, direction), axis(distance, -4, direction),
        axis(distance + 7, 0, direction), axis(distance, 4, direction)], "#e95960");
      if (stage !== 5) continue;
      const a = point(362, direction), b = point(362, direction + TAU / 5);
      const gap = .24 + .015 * wobble, end = gap + (1 - 2 * gap) * reveal;
      line(ctx, [[a[0] + (b[0] - a[0]) * gap, a[1] + (b[1] - a[1]) * gap],
        [a[0] + (b[0] - a[0]) * end, a[1] + (b[1] - a[1]) * end]], "#d94b53", 3.2);
      for (const [r, spread, width] of [[336, 29, 3.4], [397, 18, 3]]) {
        line(ctx, [axis(r - 10, -spread * reveal, direction), axis(r + 6, 0, direction),
          axis(r - 10, spread * reveal, direction)], "#df555d", width);
      }
    }
    strokeStar(ctx, 285, heading, progress, "#bc3e46", 14);
    strokeStar(ctx, 285, heading, progress, "#f55356", 9);
  } finally {
    ctx.restore();
  }
  return true;
}
