import { CACTUS_SVG } from './cactus_svg_data.js';

const TAU = Math.PI * 2;
const center = Object.freeze({ x: CACTUS_SVG.viewBox[0] + CACTUS_SVG.viewBox[2] / 2,
  y: CACTUS_SVG.viewBox[1] + CACTUS_SVG.viewBox[3] / 2 });
const numbers = d => [...d.matchAll(/[-+]?(?:\d*\.\d+|\d+\.?\d*)(?:e[-+]?\d+)?/gi)].map(m => Number(m[0]));
const distance = (a, b) => Math.hypot(a.x - b.x, a.y - b.y);
const midpoint = (a, b) => ({ x: (a.x + b.x) / 2, y: (a.y + b.y) / 2 });

// These source paths contain one relative move and two relative line segments.
// Points are measured for placement/tests only: drawing uses the original d.
const sourceSpines = CACTUS_SVG.spines.map(source => {
  const [x, y, dx1, dy1, dx2, dy2] = numbers(source.d);
  const points = [{ x, y }, { x: x + dx1, y: y + dy1 }, { x: x + dx1 + dx2, y: y + dy1 + dy2 }];
  const base = midpoint(points[1], points[2]);
  return Object.freeze({ ...source, points, base, angle: Math.atan2(y - center.y, x - center.x),
    length: distance(points[0], base), width: distance(points[1], points[2]) });
});

// The green body is ten quadratic curves. Read its actual control offsets,
// rather than treating its green scallops as the separate black spines.
function sourceBodySegments() {
  const values = numbers(CACTUS_SVG.body.d);
  let point = { x: values[0], y: values[1] };
  const segments = [];
  for (let i = 2; i < values.length; i += 4) {
    const control = { x: point.x + values[i], y: point.y + values[i + 1] };
    const end = { x: point.x + values[i + 2], y: point.y + values[i + 3] };
    segments.push({ start: point, control, end }); point = end;
  }
  return segments;
}
const sourceBody = sourceBodySegments();
const nativeRadius = sourceBody.reduce((sum, edge) => sum + distance(edge.start, center), 0) / sourceBody.length;
const nativeControlInset = sourceBody.reduce((sum, edge) => {
  const middle = midpoint(edge.start, edge.end), r = distance(middle, center);
  return sum + ((middle.x - edge.control.x) * (middle.x - center.x) +
    (middle.y - edge.control.y) * (middle.y - center.y)) / r;
}, 0) / sourceBody.length;
const [outlineX, outlineY] = numbers(CACTUS_SVG.outline.d);
const nativeOutlineWidth = 2 * distance({ x: outlineX, y: outlineY }, sourceBody[0].start);

// Common Cactus currently has a 36-world-unit body (18 * world_unit_scale 2).
// This calibration is fixed; rarity/snapshot radius never rescales a spine.
export const CACTUS_REFERENCE_WORLD_RADIUS = 36;
const sourceToWorld = CACTUS_REFERENCE_WORLD_RADIUS / nativeRadius;
// 单刺比上一轮缩小 15%；身体半径和品质只影响刺的数量及安装位置。
export const CACTUS_SPINE_SIZE_MULTIPLIER = 1.7;
const spineToWorld = sourceToWorld * CACTUS_SPINE_SIZE_MULTIPLIER;
export const cactusNativeGeometry = Object.freeze({ center, bodyRadius: nativeRadius, sourceToWorld,
  outlineWidth: nativeOutlineWidth, controlInset: nativeControlInset,
  spines: Object.freeze(sourceSpines), bodySegments: Object.freeze(sourceBody),
  interiorSpines: CACTUS_SVG.interiorSpines });

export function transformCactusPoint(point, matrix) {
  const [a, b, c, d, e, f] = matrix;
  return { x: a * point.x + c * point.y + e, y: b * point.x + d * point.y + f };
}

export function cactusGeometry(worldRadius) {
  const radius = Math.max(1, Number.isFinite(worldRadius) ? worldRadius : CACTUS_REFERENCE_WORLD_RADIUS);
  const count = Math.max(sourceSpines.length, Math.round(sourceSpines.length * radius / CACTUS_REFERENCE_WORLD_RADIUS));
  const firstAngle = sourceSpines[0].angle;
  const spikes = Array.from({ length: count }, (_, index) => {
    const sourceIndex = index % sourceSpines.length, source = sourceSpines[sourceIndex];
    const angle = count === sourceSpines.length ? source.angle : firstAngle + index * TAU / count;
    const rotation = angle - source.angle, cos = Math.cos(rotation), sin = Math.sin(rotation);
    const a = cos * spineToWorld, b = sin * spineToWorld, c = -b, d = a;
    const anchor = { x: center.x + nativeRadius * Math.cos(source.angle), y: center.y + nativeRadius * Math.sin(source.angle) };
    // Only translation/rotation plus the SAME source-to-world calibration for
    // every rarity. No triangle vertices or edge proportions are rewritten.
    const matrix = [a, b, c, d, radius * Math.cos(angle) - a * anchor.x - c * anchor.y,
      radius * Math.sin(angle) - b * anchor.x - d * anchor.y];
    return { sourceIndex, angle, matrix, d: source.d, fill: source.fill, stroke: source.stroke,
      length: source.length * spineToWorld, width: source.width * spineToWorld };
  });
  const bodySegments = Array.from({ length: count }, (_, i) => {
    const angle = firstAngle + i * TAU / count, next = firstAngle + (i + 1) * TAU / count;
    const start = { x: radius * Math.cos(angle), y: radius * Math.sin(angle) };
    const end = { x: radius * Math.cos(next), y: radius * Math.sin(next) };
    const middle = midpoint(start, end), midpointAngle = angle + Math.PI / count;
    return { start, end, control: {
      x: middle.x - nativeControlInset * sourceToWorld * Math.cos(midpointAngle),
      y: middle.y - nativeControlInset * sourceToWorld * Math.sin(midpointAngle),
    } };
  });
  return { radius, spikes, bodySegments, interiorSpikes: [], sourceToWorld,
    outlineWidth: nativeOutlineWidth * sourceToWorld,
    nativeBody: radius === CACTUS_REFERENCE_WORLD_RADIUS };
}

let paths = null;
const shapes = new Map();
function sourcePaths() {
  if (typeof Path2D !== 'function') return null;
  return paths ||= { spines: sourceSpines.map(spine => new Path2D(spine.d)),
    body: new Path2D(CACTUS_SVG.body.d), outline: new Path2D(CACTUS_SVG.outline.d) };
}
function preparedShape(radius, native) {
  if (shapes.has(radius)) return shapes.get(radius);
  const geometry = cactusGeometry(radius), body = new Path2D();
  const first = geometry.bodySegments[0].start;
  body.moveTo(first.x, first.y);
  for (const edge of geometry.bodySegments) body.quadraticCurveTo(edge.control.x, edge.control.y, edge.end.x, edge.end.y);
  body.closePath();
  let spines = null;
  // Combine original paths once per radius, not thousands of draws per frame.
  if (typeof DOMMatrix === 'function' && typeof body.addPath === 'function') {
    spines = new Path2D();
    for (const spine of geometry.spikes) spines.addPath(native.spines[spine.sourceIndex], new DOMMatrix(spine.matrix));
  }
  const result = { geometry, body, spines };
  shapes.set(radius, result);
  if (shapes.size > 32) shapes.delete(shapes.keys().next().value);
  return result;
}

export function drawProceduralCactus(ctx, pos, radius, worldRadius, seed = 0) {
  if (!(radius > 0) || !(worldRadius > 0) || !Number.isFinite(radius) || !Number.isFinite(worldRadius)) return;
  const native = sourcePaths();
  if (!native) return; // Never substitute a handcrafted spine for missing SVG path support.
  const shape = preparedShape(worldRadius, native), scale = radius / worldRadius;
  ctx.save(); ctx.translate(pos.x, pos.y); ctx.rotate((seed % 17) * .17); ctx.scale(scale, scale);
  // Original paint order: black triangles FIRST, then the green body and its
  // expanded outline cover the triangle bases. The native spines have NO stroke.
  ctx.fillStyle = CACTUS_SVG.spines[0].fill;
  if (shape.spines) ctx.fill(shape.spines);
  else for (const spine of shape.geometry.spikes) {
    ctx.save(); ctx.transform(...spine.matrix); ctx.fill(native.spines[spine.sourceIndex]); ctx.restore();
  }
  if (shape.geometry.nativeBody) {
    ctx.save(); ctx.scale(sourceToWorld, sourceToWorld); ctx.translate(-center.x, -center.y);
    ctx.fillStyle = CACTUS_SVG.body.fill; ctx.fill(native.body);
    ctx.fillStyle = CACTUS_SVG.outline.fill; ctx.fill(native.outline);
    ctx.restore();
  } else {
    ctx.fillStyle = CACTUS_SVG.body.fill; ctx.fill(shape.body);
    ctx.strokeStyle = CACTUS_SVG.outline.fill; ctx.lineWidth = shape.geometry.outlineWidth;
    ctx.lineJoin = 'round'; ctx.lineCap = 'round'; ctx.stroke(shape.body);
  }
  // Mob_2.svg contains no body-interior spikes or speckles. Do not invent them.
  ctx.restore();
}
