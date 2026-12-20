import assert from "node:assert/strict";
import { mock } from "node:test";
import { readFileSync } from "node:fs";
import * as raster from "../web/src/minimap_raster.js";
import * as legacy from "../tests/fixtures/minimap_reference.js";
import { clientRuntimeConfig as config } from "../web/src/client_config.js";
import { RasterBudget } from "../web/src/raster_budget.js";
import { preparationQueue, createPreparationQueue } from "../web/src/preparation_queue.js";

function rgba(color) {
  if (color.startsWith("#")) return [...color.slice(1).match(/../g).map(hex => parseInt(hex, 16)), 255];
  const values = color.match(/[\d.]+/g).map(Number);
  return [...values.slice(0, 3), Math.round(values[3] * 255)];
}

function finish(iterator) {
  let steps = 0;
  while (!iterator.next().done) assert.ok(++steps < 100000, "pixel helper must finish");
  return steps;
}

let seed = 9731;
function random(n) {
  seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0;
  return seed % n;
}

function fixture(subdivisions = 2, width = 17, height = 9) {
  const materials = [...Object.keys(config.minimapMaterialColors), "unknown-material"];
  const definitions = new Map(materials.map((material, i) => [i + 1, { material }]));
  const fullMask = 2 ** (subdivisions * subdivisions) - 1;
  const masks = new Map(materials.map((_, i) => [i + 1,
    i % 5 === 0 ? 0 : i % 3 === 0 ? fullMask : random(fullMask + 1)]));
  const tiles = Array.from({ length: width * height }, () =>
    (random(materials.length + 2) | (random(8) << 29)) >>> 0);
  const difficulties = [-Infinity, -1, 0, 4, 14.9, 15, 25, 95, 1000, Infinity, NaN,
    undefined, null, "20", "invalid"];
  return {
    path: "/data/maps/shared-room.tmj", terrainRevision: 7,
    width, height, tileWidth: 512, tileHeight: 384, minimapSubdivisions: subdivisions,
    layers: [
      { width, height, tiles: Array(width * height).fill(materials.length + 2) },
      // Shortcut-like material coverage, transparent layer opacity intentionally
      // ignored by the old minimap, and clipped oversized/hidden layers.
      { name: "shortcut", width, height, opacity: 0, tiles },
      { width: width + 2, height: height + 2, tiles: [...tiles].reverse() },
      { width, height, visible: false, tiles: Array(width * height).fill(1) },
      { width: 0, height, tiles: [1] }, { width, height, tiles: [] },
    ],
    minimapTileDefinitions: definitions, minimapTileMasks: masks,
    minimapCollisionCells: Array.from({ length: width * height }, () => ({
      x: random(width * subdivisions + 2) - 1, y: random(height * subdivisions + 2) - 1,
    })),
    spawnDifficultyCells: Array.from({ length: width * height }, (_, i) => ({
      x: i % (width * subdivisions), y: Math.floor(i / (width * subdivisions)),
      difficulty: difficulties[i % difficulties.length],
    })).concat([{ x: -1, y: 0, difficulty: 50 }, { x: width * subdivisions, y: 1, difficulty: 30 }]),
  };
}

function reference(map, colorful, subdivisions = map.minimapSubdivisions, resolve = rgba) {
  const width = Math.max(1, Math.ceil((map.width || map.layers?.[0]?.width || 1) * subdivisions));
  const height = Math.max(1, Math.ceil((map.height || map.layers?.[0]?.height || 1) * subdivisions));
  const terrain = new Uint8ClampedArray(width * height * 4);
  const difficulty = new Uint8ClampedArray(terrain.length);
  legacy.fillMinimapPixels(terrain, resolve(colorful ? config.minimapBackgroundColor : config.minimapMonochromeBackgroundColor));
  if (colorful) legacy.rasterizeMinimapTerrain(terrain, width, height, map, { subdivisions }, resolve);
  else legacy.rasterizeMinimapMonochromeTerrain(terrain, width, height, map, resolve);
  legacy.rasterizeMinimapDifficulty(difficulty, width, height, map, resolve);
  return { terrain, difficulty, width, height };
}

// All current runtime colors have the exact opaque format used by the fast path.
for (const color of [config.minimapBackgroundColor, config.minimapUnknownMaterialColor,
  config.minimapMonochromeBackgroundColor, config.minimapMonochromeWallColor,
  ...Object.values(config.minimapMaterialColors)]) assert.match(color, /^#[\da-f]{6}$/i);

let comparisons = 0;
for (const subdivisions of [1, 2, 3, 4, 5]) {
  const fullMask = 2 ** (subdivisions * subdivisions) - 1;
  const samples = subdivisions === 2 ? Array.from({ length: 16 }, (_, i) => i)
    : [0, 1, fullMask, ...Array.from({ length: 30 }, () => random(fullMask + 1))];
  for (const mask of samples) for (let flip = 0; flip < 8; flip++) {
    const map = { minimapTileMasks: new Map([[1, mask]]) };
    const raw = 1 | (flip << 29);
    assert.equal(raster.transformedMinimapTileMask(map, raw, subdivisions),
      legacy.transformedMinimapTileMask(map, raw, subdivisions));
    comparisons++;
  }
  for (let sample = 0; sample < 15; sample++) for (const colorful of [true, false]) {
    const map = fixture(subdivisions, 11 + sample, 7);
    const expected = reference(map, colorful);
    const terrain = new Uint8ClampedArray(expected.terrain.length);
    const difficulty = new Uint8ClampedArray(terrain.length);
    finish(raster.fillMinimapPixels(terrain, rgba(colorful ? config.minimapBackgroundColor : config.minimapMonochromeBackgroundColor)));
    finish(colorful ? raster.rasterizeMinimapTerrain(terrain, expected.width, expected.height, map, { subdivisions })
      : raster.rasterizeMinimapMonochromeTerrain(terrain, expected.width, expected.height, map));
    finish(raster.rasterizeMinimapDifficulty(difficulty, expected.width, expected.height, map));
    assert.deepEqual(terrain, expected.terrain, `terrain subdivision=${subdivisions} colorful=${colorful}`);
    assert.deepEqual(difficulty, expected.difficulty);
    comparisons++;
  }
}

assert.equal(comparisons, 1334, "retain all original mask and pixel comparisons");

// Wide sparse layers must yield even when no pixel is written.
let reads = 0;
const sparse = { layers: [{ width: 100000, height: 1, tiles: new Proxy({ length: 100000 }, {
  get: (target, key) => key === "length" ? target.length : (reads++, 0),
}) }] };
const sparseWork = raster.rasterizeMinimapTerrain(new Uint8ClampedArray(4), 1, 1, sparse, { subdivisions: 2 });
while (true) {
  const before = reads, step = sparseWork.next();
  assert.ok(reads - before <= 128, "one sparse batch cannot scan the entire row");
  if (step.done) break;
}
assert.equal(reads, 100000);

// Drive the actual shared scheduler one generator step per synthetic frame.
// No module-local timer/rAF fallback or test-only scheduling API is needed.
const frames = [];
const queue = createPreparationQueue({ schedule: run => frames.push(run), clock: () => 0, maxSteps: 1 });
const originalEnqueue = preparationQueue.enqueue;
let queued = 0;
preparationQueue.enqueue = (iterator, options) => { queued++; return queue.enqueue(iterator, options); };
let frame = 0;
async function advance(budget, count = 1) {
  for (let i = 0; i < count && frames.length; i++) {
    budget.beginFrame(++frame);
    frames.shift()();
    await Promise.resolve();
  }
}
async function drain(budget) {
  let remaining = 100000;
  while (frames.length) {
    assert.ok(--remaining > 0, "preparation must settle");
    await advance(budget);
  }
  await Promise.resolve();
}

function harness({ limit = 4 * 1024 * 1024, createCanvas, failure } = {}) {
  const budget = new RasterBudget(limit), canvases = [];
  let draws = 0, uploads = 0;
  const factory = (width, height) => {
    if (failure === "factory") throw new Error("allocation failed");
    let canvas;
    if (createCanvas) canvas = createCanvas(width, height);
    else {
      let w = width, h = height;
      canvas = {
        data: null,
        get width() { return w; }, set width(value) { w = value; this.data = null; },
        get height() { return h; }, set height(value) { h = value; this.data = null; },
        getContext() {
          if (failure === "context") return null;
          return {
            createImageData: (width, height) => ({ width, height, data: new Uint8ClampedArray(width * height * 4) }),
            putImageData(image, dx, dy, sx, sy, sw, sh) {
              if (failure === "upload") throw new Error("upload failed");
              assert.equal(dx, 0); assert.equal(dy, 0); assert.equal(sx, 0);
              assert.equal(sw, canvas.width);
              if (!canvas.data) canvas.data = new Uint8ClampedArray(w * h * 4);
              const from = sy * sw * 4, to = (sy + sh) * sw * 4;
              canvas.data.set(image.data.subarray(from, to), from);
              uploads++;
            },
          };
        },
      };
    }
    canvases.push(canvas);
    return canvas;
  };
  const cache = raster.createMinimapRasterCache({ createCanvas: factory, budget, requestDraw: () => draws++ });
  return { budget, canvases, cache, get draws() { return draws; }, get uploads() { return uploads; } };
}

function checkPixels(cache, map, colorful, subdivisions = map.minimapSubdivisions) {
  const expected = reference(map, colorful, subdivisions);
  const read = canvas => canvas.data || canvas.getContext("2d").getImageData(0, 0, canvas.width, canvas.height).data;
  assert.deepEqual(read(cache.canvas), expected.terrain);
  assert.deepEqual(read(cache.difficultyCanvas), expected.difficulty);
  assert.equal(cache.map, map);
  assert.equal(cache.terrainRevision, map.terrainRevision || 0);
  assert.equal(cache.renderOriginX, 0); assert.equal(cache.renderOriginY, 0);
}

try {
  {
    const h=harness(), map=fixture();
    h.cache.get(map,{difficulty:false});await drain(h.budget);
    const value=h.cache.get(map,{difficulty:false});
    assert(value?.canvas);
    assert.equal(value.difficultyCanvas,null);
    assert.equal(h.budget.entries.size,1,'hidden difficulty overlay allocates no raster');
    assert.equal(h.budget.bytes,value.canvas.width*value.canvas.height*4);
    h.cache.get(map,{difficulty:true});await drain(h.budget);
    assert(h.cache.get(map,{difficulty:true}).difficultyCanvas);
    h.cache.dispose();assert.equal(h.budget.bytes,0);
  }
  {
    const h = harness(), map = fixture();
    const before = queued;
    for (let i = 0; i < 10; i++) assert.equal(h.cache.get(map), null);
    assert.equal(queued - before, 1, "identical requests share the queued work");
    assert.equal(h.canvases.length, 0, "get must not allocate/rasterize synchronously");
    await advance(h.budget, 4);
    assert.equal(h.cache.get(map), null, "partial rasters must not be published");
    const nextRoom = fixture(); // Same path, dimensions and revision; distinct map object.
    h.cache.get(nextRoom);
    assert.equal(h.budget.bytes, 0, "room changes immediately free unfinished canvases");
    assert.ok(h.canvases.every(c => c.width === 0 && c.height === 0));
    await drain(h.budget);
    const complete = h.cache.get(nextRoom);
    checkPixels(complete, nextRoom, true);
    assert.equal(h.draws, 1, "cancelled rooms cannot publish or request draw");
    assert.equal(h.cache.get(nextRoom), complete);
    assert.equal(h.budget.entries.size, 2);
    assert.equal(h.budget.bytes, complete.canvas.width * complete.canvas.height * 8);
    assert.equal(h.cache.get(map), null, "completed rasters cannot cross map identity");
    assert.equal(complete.canvas.width, 0);
    h.cache.dispose();
    await drain(h.budget);
    assert.equal(h.budget.bytes, 0);
  }
  {
    const h = harness(), map = fixture(2, 90, 60);
    h.cache.get(map);
    await advance(h.budget, 10);
    map.terrainRevision++;
    map.layers[0].tiles.fill(0);
    await drain(h.budget); // Invalidate even without a subsequent get().
    assert.equal(h.draws, 0);
    assert.equal(h.budget.bytes, 0);
    h.cache.get(map);
    await drain(h.budget);
    checkPixels(h.cache.get(map), map, true);
    assert.equal(h.draws, 1);
    map.terrainRevision++;
    assert.equal(h.cache.get(map), null, "a completed old revision is also discarded");
    h.cache.dispose();
    await drain(h.budget);
    assert.equal(h.budget.bytes, 0);
  }
  {
    const h = harness(), map = fixture();
    h.cache.get(map);
    await advance(h.budget, 5);
    map.minimapCollisionCells = [...map.minimapCollisionCells];
    await drain(h.budget);
    assert.equal(h.draws, 0, "replacement metadata invalidates pending work too");
    assert.equal(h.budget.bytes, 0);
    const options = { colorful: false, subdivisions: 3, cellWidth: 17, cellHeight: 29 };
    h.cache.get(map, options);
    await drain(h.budget);
    const result = h.cache.get(map, options);
    checkPixels(result, map, false, 3);
    assert.equal(result.cellWidth, 17); assert.equal(result.cellHeight, 29);
    assert.equal(h.cache.get(map, { ...options, colorful: true }), null);
    assert.equal(h.cache.get(null), null);
    assert.equal(h.budget.bytes, 0);
    await drain(h.budget);
    h.cache.get(map); // dispose/get(null) are reusable scene resets.
    await drain(h.budget);
    checkPixels(h.cache.get(map), map, true);
    h.cache.dispose(); h.cache.dispose();
    assert.equal(h.budget.bytes, 0);
  }
  {
    const h = harness(), a = fixture(), b = fixture();
    h.cache.get(a); await advance(h.budget, 4);
    h.cache.get(b); h.cache.get(a);
    await drain(h.budget);
    checkPixels(h.cache.get(a), a, true);
    assert.equal(h.draws, 1, "A-B-A cannot resurrect cancelled work or clear the newest job");
    h.budget.beginFrame(++frame);
    h.cache.get(a);
    assert.equal(h.budget.makeRoom(h.budget.limitBytes), false, "get pins both canvases for drawing");
    h.budget.beginFrame(++frame);
    assert.equal(h.budget.makeRoom(h.budget.limitBytes), true);
    assert.equal(h.budget.bytes, 0, "eviction of one raster releases its sibling atomically");
    assert.equal(h.cache.get(a), null);
    await advance(h.budget, 4);
    const inFlight = [...h.budget.entries.keys()][0];
    h.budget.remove(inFlight);
    assert.equal(h.budget.bytes, 0);
    await drain(h.budget);
    assert.equal(h.draws, 1, "evicted pending rasters cannot publish");
    h.cache.dispose();
  }
  {
    const h = harness({ limit: 1 }), map = fixture();
    h.cache.get(map); await drain(h.budget);
    assert.equal(h.canvases.length, 0, "oversize requests allocate no canvases");
    h.budget.setLimit(1024 * 1024);
    h.cache.get(map); await drain(h.budget);
    checkPixels(h.cache.get(map), map, true);
    h.cache.dispose();
    assert.equal(h.budget.bytes, 0);
  }
  {
    const map = fixture(), bytes = map.width * map.height * 4 * 4;
    const h = harness({ limit: bytes * 2 });
    h.cache.get(map); await advance(h.budget);
    const competingCanvas = {};
    assert.equal(h.budget.store(competingCanvas, bytes, () => {}), true);
    // Keep the competing allocation pinned during the next generator step.
    h.budget.beginFrame(++frame); h.budget.touch(competingCanvas);
    frames.shift()(); await Promise.resolve();
    await drain(h.budget);
    assert.equal(h.draws, 0);
    assert.equal(h.budget.bytes, bytes, "second allocation failure frees the first canvas");
    h.budget.remove(competingCanvas);
    assert.equal(h.budget.bytes, 0);
    h.cache.dispose();
  }
  // Canvas allocation failures trigger a shared two-second retry delay.
  let clock = performance.now();
  mock.method(performance, "now", () => clock);
  for (const failure of ["factory", "context", "upload"]) {
    const h = harness({ failure }), map = fixture();
    h.cache.get(map); await drain(h.budget);
    assert.equal(h.budget.bytes, 0, `${failure} failure must release all allocations`);
    assert.equal(h.draws, 0);
    h.cache.dispose();
    clock += 2001;
  }
  if (process.argv.includes("--pixels")) {
    const { createCanvas } = await import("../build/render-qa/node_modules/@napi-rs/canvas/index.js");
    const parser = createCanvas(1, 1).getContext("2d");
    const resolve = color => {
      parser.clearRect(0, 0, 1, 1); parser.fillStyle = "#000000";
      parser.fillStyle = color; parser.fillRect(0, 0, 1, 1);
      return parser.getImageData(0, 0, 1, 1).data;
    };
    for (const subdivisions of [1, 2, 3, 4]) for (const colorful of [true, false]) {
      const h = harness({ createCanvas }), map = fixture(subdivisions, 137, 65);
      h.cache.get(map, { colorful }); await drain(h.budget);
      const result = h.cache.get(map, { colorful });
      const expected = reference(map, colorful, subdivisions, resolve);
      for (const [canvas, pixels] of [[result.canvas, expected.terrain], [result.difficultyCanvas, expected.difficulty]])
        assert.deepEqual(canvas.getContext("2d").getImageData(0, 0, canvas.width, canvas.height).data, pixels);
      h.cache.dispose(); assert.equal(h.budget.bytes, 0);
    }
    console.log("PASS native canvas pixels equal original browser-color algorithm (8 maps, striped uploads)");
  }
} finally {
  preparationQueue.enqueue = originalEnqueue;
}

const source = readFileSync(new URL("../web/src/minimap_raster.js", import.meta.url), "utf8");
assert.doesNotMatch(source, /\b(requestAnimationFrame|setTimeout|setInterval)\s*\(/);
console.log(`PASS ${comparisons} original-algorithm comparisons: flips, masks, materials, half tiles, shortcuts, mono and difficulty`);
console.log("PASS shared-queue batching, atomic publication, map/revision cancellation, reusable reset, LRU pins/eviction and failure cleanup");
