import { drawProceduralPetal, proceduralPetalKind } from './procedural_petal_renderer.js';
import { requestRedraw } from './render_invalidate.js';

const images = new Map();
export function proceduralPetalImage(type, rarity, variant = null) {
  if (!proceduralPetalKind(type) || typeof document === 'undefined' || typeof Image === 'undefined') return null;
  const key = `${type}:${rarity}:${variant ?? 'card'}`;
  if (images.has(key)) { const cached=images.get(key);images.delete(key);images.set(key,cached);return cached; }
  const canvas = document.createElement('canvas');
  canvas.width = canvas.height = 220;
  const ctx = canvas.getContext('2d');
  if (!ctx) return null;
  ctx.scale(2, 2);
  if (!drawProceduralPetal(ctx, type, rarity, { pos: {x:55,y:55}, radius:27,
    card: true, presentation: variant === null ? null : {variant}, time:0 })) return null;
  const image = new Image();
  image.onload = requestRedraw;
  image.src = canvas.toDataURL();
  images.set(key, image);
  while (images.size > 96) images.delete(images.keys().next().value);
  return image;
}
