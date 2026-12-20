import { PETAL_ART_METRICS } from './petal_centroid_data.js';

export function petalArtMetrics(src, variant = '') {
  const file = String(src || '').split(/[/?#]/).filter(Boolean).at(-1)?.replace(/\.svg$/, '');
  return PETAL_ART_METRICS[`${file}:${variant}`] || PETAL_ART_METRICS[file] || null;
}

// Reframing never measures pixels at runtime. fit also prevents a lopsided
// outline being clipped after its area centroid replaces its bounding-box centre.
export function centroidPetalFrame(src, box, variant = '', fit = false) {
  const metrics = petalArtMetrics(src, variant);
  if (!metrics || !box) return box;
  const [cx, cy] = metrics.centroid, [x, y, w, h] = metrics.bounds;
  const side = Math.max(box[2], box[3], fit ? 2 * Math.max(cx-x,x+w-cx,cy-y,y+h-cy) * 1.02 : 0);
  return [cx-side/2, cy-side/2, side, side];
}
