import { clientRuntimeConfig } from "./client_config.js";
import { RarityColors } from "./protocol.js";
import { RARITY_IDS } from "./generated_ids.js";
import { sceneRasterBudget } from "./raster_budget.js";
import { enqueuePreparation } from "./preparation_queue.js";
import { createCanvasSurface } from './canvas_memory.js';

const {
  minimapTileSubdivisions,
  minimapBackgroundColor,
  minimapMaterialColors,
  minimapUnknownMaterialColor,
  minimapMonochromeBackgroundColor,
  minimapMonochromeWallColor,
} = clientRuntimeConfig;

// Each next() does bounded CPU work; the shared preparation queue owns timing.
const pixelBatch = 1024;
const tileBatch = 128;

// Runtime minimap colors are opaque #rrggbb values. Reading their bytes directly
// avoids a parser canvas and synchronous getImageData for every distinct color.
function materialRgba(color) {
  const rgb = Number.parseInt(color.slice(1), 16);
  return [rgb >>> 16 & 255, rgb >>> 8 & 255, rgb & 255, 255];
}

export function* fillMinimapPixels(pixels, rgba) {
  for (let start = 0; start < pixels.length; start += pixelBatch * 4) {
    const end = Math.min(start + pixelBatch * 4, pixels.length);
    for (let offset = start; offset < end; offset += 4) {
      pixels[offset] = rgba[0];
      pixels[offset + 1] = rgba[1];
      pixels[offset + 2] = rgba[2];
      pixels[offset + 3] = rgba[3];
    }
    yield;
  }
}

export function setMinimapPixel(pixels, width, height, x, y, rgba) {
  if (x < 0 || x >= width || y < 0 || y >= height) return;
  const offset = (y * width + x) * 4;
  pixels[offset] = rgba[0];
  pixels[offset + 1] = rgba[1];
  pixels[offset + 2] = rgba[2];
  pixels[offset + 3] = rgba[3];
}

export function transformedMinimapTileMask(map, raw, subdivisions) {
  const unsigned = raw >>> 0;
  const fullMask = 2 ** (subdivisions * subdivisions) - 1;
  const sourceMask = map.minimapTileMasks?.get(unsigned & 0x1fffffff) ?? fullMask;
  if (!(unsigned & 0xe0000000)) return sourceMask;
  const edge = subdivisions - 1;
  let transformed = 0;
  for (let y = 0; y < subdivisions; y += 1) {
    for (let x = 0; x < subdivisions; x += 1) {
      if (!(sourceMask & (1 << (y * subdivisions + x)))) continue;
      // Tiled applies diagonal, horizontal, then vertical flip, in that order.
      let tx = unsigned & 0x20000000 ? y : x;
      let ty = unsigned & 0x20000000 ? x : y;
      if (unsigned & 0x80000000) tx = edge - tx;
      if (unsigned & 0x40000000) ty = edge - ty;
      transformed |= 1 << (ty * subdivisions + tx);
    }
  }
  return transformed;
}

export function* rasterizeMinimapTerrain(pixels, width, height, map, grid) {
  const colors = new Map(), masks = new Map();
  const subdivisions = grid.subdivisions;
  let tiles = 0, cells = 0;
  // Preserve bottom-to-top coverage, including invisible layers, half tiles and
  // shortcut masks. Opacity/layer role deliberately follow the original raster.
  for (const layer of map.layers || []) {
    if (layer.visible !== false && layer.width && layer.height && layer.tiles?.length) {
      for (let y = 0; y < layer.height; y += 1) {
        for (let x = 0; x < layer.width; x += 1) {
          const raw = layer.tiles[y * layer.width + x] || 0;
          const gid = (raw >>> 0) & 0x1fffffff;
          if (gid) {
            let rgba = colors.get(gid);
            if (!rgba) {
              const material = map.minimapTileDefinitions?.get(gid)?.material || "";
              rgba = materialRgba(minimapMaterialColors[material] || minimapUnknownMaterialColor);
              colors.set(gid, rgba);
            }
            let mask = masks.get(raw);
            if (mask === undefined) {
              mask = transformedMinimapTileMask(map, raw, subdivisions);
              masks.set(raw, mask);
            }
            for (let cy = 0; cy < subdivisions; cy += 1) {
              for (let cx = 0; cx < subdivisions; cx += 1) {
                if (mask & (1 << (cy * subdivisions + cx)))
                  setMinimapPixel(pixels, width, height,
                    x * subdivisions + cx, y * subdivisions + cy, rgba);
                if (++cells === pixelBatch) { cells = 0; yield; }
              }
            }
          }
          // Empty tiles must yield too; sparse maps can have millions of them.
          if (++tiles === tileBatch) { tiles = 0; yield; }
        }
      }
    }
    yield;
  }
}

export function* rasterizeMinimapMonochromeTerrain(pixels, width, height, map) {
  const rgba = materialRgba(minimapMonochromeWallColor);
  let count = 0;
  for (const cell of map.minimapCollisionCells || []) {
    setMinimapPixel(pixels, width, height, cell.x, cell.y, rgba);
    if (++count === pixelBatch) { count = 0; yield; }
  }
}

export function minimapDifficultyRarity(difficulty) {
  const value = Number(difficulty);
  if (!Number.isFinite(value) || value <= 0) return 1;
  return Math.max(1, Math.min(RARITY_IDS.primordial, Math.round(value / 10)));
}

export function* rasterizeMinimapDifficulty(pixels, width, height, map) {
  const colors = new Map();
  let count = 0;
  for (const cell of map.spawnDifficultyCells || []) {
    const rarity = minimapDifficultyRarity(cell.difficulty);
    let rgba = colors.get(rarity);
    if (!rgba) {
      const color = RarityColors[rarity] || RarityColors[0];
      rgba = [color[0], color[1], color[2], 255];
      colors.set(rarity, rgba);
    }
    setMinimapPixel(pixels, width, height, cell.x, cell.y, rgba);
    if (++count === pixelBatch) { count = 0; yield; }
  }
}

function requestFor(map, options) {
  const subdivisions = Math.max(1, Math.floor(
    options.subdivisions || map.minimapSubdivisions || minimapTileSubdivisions));
  const width = map.width || map.layers?.[0]?.width || 1;
  const height = map.height || map.layers?.[0]?.height || 1;
  return {
    map,
    revision: map.terrainRevision || 0,
    colorful: options.colorful ?? true,
    includeDifficulty: options.difficulty ?? true,
    subdivisions,
    cellWidth: options.cellWidth ?? map.tileWidth / subdivisions,
    cellHeight: options.cellHeight ?? map.tileHeight / subdivisions,
    width, height,
    columns: Math.max(1, Math.ceil(width * subdivisions)),
    rows: Math.max(1, Math.ceil(height * subdivisions)),
    layers: map.layers,
    masks: map.minimapTileMasks,
    maskCount: map.minimapTileMasks?.size || 0,
    definitions: map.minimapTileDefinitions,
    collisions: map.minimapCollisionCells,
    collisionCount: map.minimapCollisionCells?.length || 0,
    difficulty: map.spawnDifficultyCells,
    difficultyCount: map.spawnDifficultyCells?.length || 0,
  };
}

function sameRequest(a, b) {
  return a && Object.keys(b).every(key => a[key] === b[key]);
}

function stillCurrent(request) {
  const map = request.map;
  return (map.terrainRevision || 0) === request.revision &&
    (map.width || map.layers?.[0]?.width || 1) === request.width &&
    (map.height || map.layers?.[0]?.height || 1) === request.height &&
    map.layers === request.layers && map.minimapTileMasks === request.masks &&
    (map.minimapTileMasks?.size || 0) === request.maskCount &&
    map.minimapTileDefinitions === request.definitions &&
    map.minimapCollisionCells === request.collisions &&
    (map.minimapCollisionCells?.length || 0) === request.collisionCount &&
    map.spawnDifficultyCells === request.difficulty &&
    (map.spawnDifficultyCells?.length || 0) === request.difficultyCount;
}

function defaultCreateCanvas(width, height) {
  const canvas = document.createElement("canvas");
  canvas.width = width;
  canvas.height = height;
  return canvas;
}

function* uploadPixels(target, pixels, width, height) {
  const stripe = Math.max(1, Math.floor(16384 / width));
  for (let y = 0; y < height; y += stripe) {
    target.putImageData(pixels, 0, 0, 0, y, width, Math.min(stripe, height - y));
    yield;
  }
}

/**
 * get() only inspects metadata and queues work. A result is published atomically
 * after both rasters finish, for the exact map instance/revision/options.
 * dispose() cancels and frees everything; the cache can be reused after a scene
 * reset. get(null) does the same. All canvas backing stores are released on reset.
 */
export function createMinimapRasterCache({
  createCanvas = defaultCreateCanvas,
  requestDraw = () => {},
  budget = sceneRasterBudget,
} = {}) {
  let requested = null, pending = null, complete = null;

  function release(job) {
    if (!job || job.releasing) return;
    job.cancelled = true;
    if (complete === job) complete = null;
    job.releasing = true;
    for (const canvas of job.canvases) {
      budget.remove(canvas);
      canvas.width = canvas.height = 0;
    }
    job.canvases.clear();
    job.releasing = false;
  }

  function cancelPending() {
    const job = pending;
    pending = null;
    if (!job) return;
    job.cancelled = true;
    job.iterator.return();
    release(job);
  }

  function valid(job) {
    return pending === job && requested === job.request &&
      !job.cancelled && stillCurrent(job.request);
  }

  function allocate(job, width, height) {
    const bytes = width * height * 4;
    for (const canvas of job.canvases) budget.touch(canvas);
    if (budget.makeRoom && !budget.makeRoom(bytes)) return null;
    const canvas = createCanvasSurface(width, height, {factory:createCanvas,software:true});
    if (!canvas) return null;
    job.canvases.add(canvas);
    if (!budget.store(canvas, bytes, () => {
      canvas.width = canvas.height = 0;
      job.canvases.delete(canvas);
      release(job);
    })) {
      release(job);
      return null;
    }
    // Support factories that return a fresh DOM canvas without setting its size.
    if (canvas.width !== width) canvas.width = width;
    if (canvas.height !== height) canvas.height = height;
    budget.touch(canvas);
    return canvas;
  }

  function* prepare(job) {
    try {
      if (!valid(job)) return;
      const request = job.request;
      const { map, columns, rows } = request;
      const bytes = columns * rows * (request.includeDifficulty ? 8 : 4);
      if (!Number.isSafeInteger(bytes) || bytes <= 0 || bytes > budget.limitBytes) return;
      const canvas = allocate(job, columns, rows);
      const target = canvas?.getContext("2d");
      if (!target) return;
      yield;
      const difficultyCanvas = request.includeDifficulty ? allocate(job, columns, rows) : null;
      const difficultyTarget = difficultyCanvas?.getContext("2d");
      if ((request.includeDifficulty && !difficultyTarget) || !valid(job)) return;
      yield;
      // Only one full ImageData is alive at a time, in addition to the canvases.
      let pixels = target.createImageData(columns, rows);
      yield;
      yield* fillMinimapPixels(pixels.data, materialRgba(request.colorful
        ? minimapBackgroundColor : minimapMonochromeBackgroundColor));
      if (request.colorful)
        yield* rasterizeMinimapTerrain(pixels.data, columns, rows, map, request);
      else
        yield* rasterizeMinimapMonochromeTerrain(pixels.data, columns, rows, map);
      yield* uploadPixels(target, pixels, columns, rows);
      pixels = null;
      yield;
      if (difficultyTarget) {
        pixels = difficultyTarget.createImageData(columns, rows);
        yield;
        yield* rasterizeMinimapDifficulty(pixels.data, columns, rows, map);
        yield* uploadPixels(difficultyTarget, pixels, columns, rows);
      }
      if (!valid(job)) return;
      job.value = {
        map, canvas, difficultyCanvas,
        terrainRevision: request.revision,
        cellWidth: request.cellWidth,
        cellHeight: request.cellHeight,
        renderOriginX: 0,
        renderOriginY: 0,
      };
      complete = job;
      pending = null;
      requestDraw();
    } finally {
      if (complete !== job) release(job);
    }
  }

  function get(map, options = {}) {
    if (!map) { dispose(); return null; }
    const next = requestFor(map, options);
    if (!sameRequest(requested, next)) {
      cancelPending();
      release(complete);
      requested = next;
    }
    if (complete) {
      if (budget.touch(complete.value.canvas) && (!complete.value.difficultyCanvas || budget.touch(complete.value.difficultyCanvas)))
        return complete.value;
      release(complete);
    }
    if (pending && !valid(pending)) cancelPending();
    if (!pending) {
      const job = { request: requested, canvases: new Set(), cancelled: false };
      job.iterator = prepare(job);
      pending = job;
      const finish = () => {
        if (pending === job) pending = null;
        if (complete !== job) release(job);
      };
      try {
        // Unique keys let a fresh revision queue immediately even if the queue
        // has not yet discarded the cancelled iterator for the previous one.
        Promise.resolve(enqueuePreparation(job.iterator, {
          priority: 15, valid: () => valid(job), key: job,
        })).then(finish, finish);
      } catch {
        cancelPending();
      }
    }
    return null;
  }

  function dispose() {
    requested = null;
    cancelPending();
    release(complete);
  }

  return { get, dispose };
}
