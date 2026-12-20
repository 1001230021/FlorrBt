import { createReferenceTexture, getReferenceTexture } from './reference_textures.js';
import { EXPANSION_PETALS } from './expansion_content.js';
import { petalAssetInfo } from './petal_asset_catalog.js';
import { centroidPetalFrame } from './petal_art_geometry.js';

const expansionByAsset = new Map(EXPANSION_PETALS.map(entry => [entry.asset, entry]));
const multipleCopies = new Set(['grapes', 'sand', 'peas', 'blueberries']);
const liveCrops = new Map([
  ['single-ant-egg', [2, 74]], ['wax', [2, 52]], ['dandelion', [3, 68]],
  ['trapper', [Infinity, 110]], ['hallucinogenic-mushroom', [Infinity, 52]],
]);
const textures = new Map();

export function layerBounds(layers) {
  let left = Infinity, top = Infinity, right = -Infinity, bottom = -Infinity;
  for (const layer of layers) {
    if (!layer.bounds) continue;
    const [x, y, w, h] = layer.bounds;
    left = Math.min(left, x); top = Math.min(top, y);
    right = Math.max(right, x + w); bottom = Math.max(bottom, y + h);
  }
  return Number.isFinite(left) ? [left, top, right - left, bottom - top] : null;
}

export function squareViewBox(box, padding = .04, minSide = 0) {
  if (!box || !box.every(Number.isFinite) || (box[2] <= 0 && box[3] <= 0)) return undefined;
  const [x,y,w,h] = box;
  const side = Math.max(minSide, Math.max(w,h) * (1 + 2 * padding));
  return [x + (w - side) / 2, y + (h - side) / 2, side, side];
}

function parseBox(value) {
  return value ? value.split(/\s+/).map(Number) : undefined;
}

// Render in the same source coordinate system as the baked petal bounds.
export function getPetalTexture(src, variant = 'live', type, rarity = 0) {
  if (!src) return null;
  // The asset key already identifies rarity-specific art. Reuse one immutable surface
  // across all rarities which resolve to the same drawing.
  const cacheKey = `${src}|${variant}|${type ?? ''}`;
  if (textures.has(cacheKey)) return textures.get(cacheKey);
  const reference = getReferenceTexture(src);
  if (!reference) return null;
  const entry = expansionByAsset.get(src);
  const info = type != null || entry ? petalAssetInfo(type ?? entry.key, rarity) : null;
  let keep = layer => !layer.isLabel;
  let viewBox;
  let centroidVariant = '', center = true, fit = false;
  if (variant === 'card-label' || variant === 'mimic-label') {
    center = false;
    if (variant === 'mimic-label') {
      const hasLabel = reference.layers.some(layer => layer.isLabel && layer.kind === 'path');
      keep = hasLabel ? layer => layer.isLabel && layer.kind === 'path' : () => true;
      if (hasLabel) viewBox = [24,68,64,22];
    } else keep = layer => !!layer.isLabel;
  } else if (variant === 'moon') {
    center = false;
    keep = layer => layer.pathIndex == null || layer.pathIndex >= 2;
  } else if (variant === 'centered' || variant === 'portrait' || variant === 'bandage-overlay') {
    center = variant === 'centered'; fit = true;
    if (variant === 'portrait') keep = () => true;
    if (variant === 'bandage-overlay') keep = layer => !layer.isLabel && (layer.fillOpacity ?? 1) === 1;
    viewBox = squareViewBox(layerBounds(reference.layers.filter(keep)));
  } else if (liveCrops.has(variant)) {
    centroidVariant = variant; fit = true;
    const [limit,minSide] = liveCrops.get(variant);
    keep = layer => !layer.isLabel && (limit === Infinity || (layer.pathIndex != null && layer.pathIndex < limit));
    viewBox = squareViewBox(layerBounds(reference.layers.filter(keep)), .01, minSide);
  } else if (variant === 'single' || variant === 'equipment' || variant === 'expansion-body' ||
             (variant === 'card-stripped' && entry)) {
    const single = variant === 'single' || variant === 'card-stripped';
    const equipment = variant === 'equipment';
    const firstCopy = single && multipleCopies.has(info?.key);
    center = !equipment && (variant !== 'card-stripped' || !entry);
    fit = variant !== 'card-stripped';
    centroidVariant = firstCopy ? 'single' : '';
    keep = layer => !layer.isLabel && (!equipment || (layer.fillOpacity ?? 1) !== .2) &&
      (!firstCopy || layer.cleanPathIndex == null || layer.cleanPathIndex < 2) &&
      !(info?.key === 'laser' && ['red','#f00','#ff0000'].includes(layer.fill) && layer.fillOpacity < 1);
    viewBox = parseBox(equipment ? info?.equipmentViewBox : info?.viewBox);
    // Expansion card textures are cropped views of official 110x110 artwork.
    // Keep its native frame so small single/multi-copy petals do not grow to a
    // fixed 58-unit diameter merely because their collision scale is smaller.
    if (variant === 'card-stripped' && reference.viewBox) viewBox = reference.viewBox;
  }
  const originalBox = viewBox || reference.viewBox;
  if(center) viewBox = centroidPetalFrame(src, originalBox, centroidVariant, fit);
  // DOM cards display a bitmap; keep cropped art sharp at normal and high display densities.
  // World sprites can replay the same drawing at their requested scale.
  const image = createReferenceTexture(src, {filter:keep, viewBox, width:128, cacheKey});
  if (image) {
    image.petalFrameScale = (viewBox?.[2] || originalBox[2]) / originalBox[2];
    textures.set(cacheKey, image);
  }
  return image;
}
