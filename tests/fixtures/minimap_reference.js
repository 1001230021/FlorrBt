// TEST-ONLY fixture: never imported by the running web client.
// Frozen pre-extraction game.js pixel oracle, verified against the read-only
// artifacts/pre-mobile-game.js backup. Tests need neither game.js nor the backup.
// Keep this original algorithm independent of production minimap_raster.js;
// intentional rendering changes require separately reviewed fixture changes.
import { clientRuntimeConfig } from '../../web/src/client_config.js';
import { rarityColor, clamp } from '../../web/src/protocol.js';
import { RARITY_IDS } from '../../web/src/generated_ids.js';
const rarityPrimordial = RARITY_IDS.primordial;
const { minimapMaterialColors, minimapUnknownMaterialColor, minimapMonochromeWallColor } = clientRuntimeConfig;

function minimapTileColor(map, gid) {
  const material = map.minimapTileDefinitions?.get(gid)?.material || "";
  return minimapMaterialColors[material] || minimapUnknownMaterialColor;
}

function minimapCanonicalTileGid(raw) {
  return (raw >>> 0) & 0x1fffffff;
}

function transformedMinimapTileMask(map, raw, subdivisions) {
  const fullMask = 2 ** (subdivisions * subdivisions) - 1;
  const sourceMask =
    map.minimapTileMasks?.get(minimapCanonicalTileGid(raw)) ?? fullMask;
  const transform = minimapTileTransformMatrix(raw, subdivisions);
  if (!transform) return sourceMask;

  let transformed = 0;
  for (let sourceY = 0; sourceY < subdivisions; sourceY += 1) {
    for (let sourceX = 0; sourceX < subdivisions; sourceX += 1) {
      const sourceBit = 1 << (sourceY * subdivisions + sourceX);
      if ((sourceMask & sourceBit) === 0) continue;
      const targetX =
        transform.xx * sourceX +
        transform.xy * sourceY +
        transform.offsetX;
      const targetY =
        transform.yx * sourceX +
        transform.yy * sourceY +
        transform.offsetY;
      transformed |= 1 << (targetY * subdivisions + targetX);
    }
  }
  return transformed;
}

function composeMinimapTransform(outer, inner) {
  return {
    xx: outer.xx * inner.xx + outer.xy * inner.yx,
    xy: outer.xx * inner.xy + outer.xy * inner.yy,
    yx: outer.yx * inner.xx + outer.yy * inner.yx,
    yy: outer.yx * inner.xy + outer.yy * inner.yy,
    offsetX:
      outer.xx * inner.offsetX +
      outer.xy * inner.offsetY +
      outer.offsetX,
    offsetY:
      outer.yx * inner.offsetX +
      outer.yy * inner.offsetY +
      outer.offsetY,
  };
}

function minimapTileTransformMatrix(raw, subdivisions) {
  const unsigned = raw >>> 0;
  const flipH = (unsigned & 0x80000000) !== 0;
  const flipV = (unsigned & 0x40000000) !== 0;
  const flipD = (unsigned & 0x20000000) !== 0;
  if (!flipH && !flipV && !flipD) return null;

  const edge = subdivisions - 1;
  let transform = {
    xx: 1,
    xy: 0,
    yx: 0,
    yy: 1,
    offsetX: 0,
    offsetY: 0,
  };
  if (flipD)
    transform = composeMinimapTransform(
      { xx: 0, xy: 1, yx: 1, yy: 0, offsetX: 0, offsetY: 0 },
      transform,
    );
  if (flipH)
    transform = composeMinimapTransform(
      { xx: -1, xy: 0, yx: 0, yy: 1, offsetX: edge, offsetY: 0 },
      transform,
    );
  if (flipV)
    transform = composeMinimapTransform(
      { xx: 1, xy: 0, yx: 0, yy: -1, offsetX: 0, offsetY: edge },
      transform,
    );
  return transform;
}

function fillMinimapPixels(pixels, rgba) {
  for (let offset = 0; offset < pixels.length; offset += 4) {
    pixels[offset] = rgba[0];
    pixels[offset + 1] = rgba[1];
    pixels[offset + 2] = rgba[2];
    pixels[offset + 3] = rgba[3];
  }
}

function setMinimapPixel(pixels, width, height, x, y, rgba) {
  if (x < 0 || x >= width || y < 0 || y >= height) return;
  const offset = (y * width + x) * 4;
  pixels[offset] = rgba[0];
  pixels[offset + 1] = rgba[1];
  pixels[offset + 2] = rgba[2];
  pixels[offset + 3] = rgba[3];
}

function rasterizeMinimapTerrain(
  pixels,
  width,
  height,
  map,
  grid,
  resolveColor,
) {
  const tileColors = new Map();

  for (const layer of map.layers || []) {
    if (
      layer.visible === false ||
      !layer.width ||
      !layer.height ||
      !layer.tiles?.length
    )
      continue;

    for (let y = 0; y < layer.height; y += 1) {
      for (let x = 0; x < layer.width; x += 1) {
        const raw = layer.tiles[y * layer.width + x] || 0;
        const gid = minimapCanonicalTileGid(raw);
        if (!gid) continue;

        let rgba = tileColors.get(gid);
        if (!rgba) {
          rgba = resolveColor(minimapTileColor(map, gid));
          tileColors.set(gid, rgba);
        }
        const mask = transformedMinimapTileMask(
          map,
          raw,
          grid.subdivisions,
        );
        for (let cellY = 0; cellY < grid.subdivisions; cellY += 1) {
          for (let cellX = 0; cellX < grid.subdivisions; cellX += 1) {
            const bit = 1 << (cellY * grid.subdivisions + cellX);
            if ((mask & bit) === 0) continue;
            setMinimapPixel(
              pixels,
              width,
              height,
              x * grid.subdivisions + cellX,
              y * grid.subdivisions + cellY,
              rgba,
            );
          }
        }
      }
    }
  }
}

function rasterizeMinimapMonochromeTerrain(
  pixels,
  width,
  height,
  map,
  resolveColor,
) {
  const wallColor = resolveColor(minimapMonochromeWallColor);
  for (const cell of map.minimapCollisionCells || [])
    setMinimapPixel(pixels, width, height, cell.x, cell.y, wallColor);
}

function minimapDifficultyRarity(difficulty) {
  const value = Number(difficulty);
  if (!Number.isFinite(value) || value <= 0) return 1;
  return clamp(Math.round(value / 10), 1, rarityPrimordial);
}

function rasterizeMinimapDifficulty(
  pixels,
  width,
  height,
  map,
  resolveColor,
) {
  const rarityColors = new Map();
  for (const cell of map.spawnDifficultyCells || []) {
    const rarity = minimapDifficultyRarity(cell.difficulty);
    let rgba = rarityColors.get(rarity);
    if (!rgba) {
      rgba = resolveColor(rarityColor(rarity, 1));
      rarityColors.set(rarity, rgba);
    }
    setMinimapPixel(pixels, width, height, cell.x, cell.y, rgba);
  }
}

export { minimapTileColor, minimapCanonicalTileGid, transformedMinimapTileMask, composeMinimapTransform, minimapTileTransformMatrix, fillMinimapPixels, setMinimapPixel, rasterizeMinimapTerrain, rasterizeMinimapMonochromeTerrain, minimapDifficultyRarity, rasterizeMinimapDifficulty };
