import {createReferenceTexture, getReferenceTexture} from "./reference_textures.js";

// Animated sprites rasterize their fixed layers once and draw the moving paths
// separately. Both use the same geometry and source coordinate system.
export function spriteLayers(src) {
  return getReferenceTexture(src)?.layers || [];
}

export function spriteLayerTexture(src, cacheKey, filter, options = {}) {
  return createReferenceTexture(src, {cacheKey, filter, ...options});
}

export const summonedBodyPalette = Object.freeze({
  "#905db0": "#f4dc59", "#555": "#f4dc59", "#555555": "#f4dc59",
  "#754b8f": "#d7bd3c", "#454545": "#d7bd3c",
});
