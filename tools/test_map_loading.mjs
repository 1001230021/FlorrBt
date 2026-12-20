// Offline only: evaluate the real loader with fake fetch/images/canvas.
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import vm from "node:vm";
import { createMapChunkCache, getMapRasterBounds } from "../web/src/map_chunk_cache.js";
import * as geometry from "../web/src/map_geometry.js";
import { buildWaterTiles, drawWater } from "../web/src/water_surface.js";
import { createMapResourceCache } from "../web/src/map_resources.js";
import { prepareMapGeometry } from "../web/src/map_geometry_jobs.js";
import { enqueuePreparation } from "../web/src/preparation_queue.js";
import { sceneRasterBudget } from "../web/src/raster_budget.js";
import { mapLayerRole, shortcutReveal } from "../web/src/terrain_rules.js";
import { drawRasterImage } from "../web/src/map_raster_geometry.js";

const source = readFileSync(new URL("../web/src/map_renderer.js", import.meta.url), "utf8")
  .replace(/^import[\s\S]*?from "[^"]+";\r?\n/gm, "").replace(/^export /gm, "");
const requests = [], imagePaths = [], resources = new Map();
const canvasContext = new Proxy({
  getImageData: (_x, _y, width, height) => ({ data: new Uint8ClampedArray(width * height * 4) }),
}, { get: (target, key) => key in target ? target[key] : () => {} });
class FakeImage {
  complete = true;
  naturalWidth = 16;
  naturalHeight = 16;
  set src(value) { imagePaths.push(value); queueMicrotask(() => this.onload?.()); }
  async decode() {}
}
const scope = {
  ...geometry, createMapChunkCache, getMapRasterBounds,prepareMapGeometry,enqueuePreparation,sceneRasterBudget,AbortController,
  mapLayerRole, shortcutReveal, drawRasterImage,
  loadVisualImage: src => { const image = new FakeImage(); image.src = src; return image; },
  whenVisualReady: async image => image.complete && image.naturalWidth > 0,
  buildWaterTiles, drawWater,
  appState: {}, dom: { ctx: canvasContext },
  clientRuntimeConfig: { minimapTileSubdivisions: 2, minimapTextureSampleSizePx: 4,
    minimapTextureCoverageThreshold: 0.002, minimapCollisionSamplesPerAxis: 2, minimapCollisionCoverageThreshold: 0.08 },
  clamp: (value, min, max) => Math.max(min, Math.min(max, value)),
  t: (key, args) => `${key} ${JSON.stringify(args)}`,
  document: { createElement: () => ({ getContext: () => canvasContext }) },
  Image: FakeImage, performance: { now: () => 0 }, window: { setTimeout },
  fetch: async path => {
    requests.push(path);
    const data = resources.get(path);
    return { ok: data !== undefined, status: data === undefined ? 404 : 200, json: async () => structuredClone(data) };
  },
};
scope.loadMapResource=createMapResourceCache({fetcher:scope.fetch}).load;
const { createMapRenderer, normalizeMapPath } = vm.runInNewContext(`${source}\n;({createMapRenderer, normalizeMapPath})`, scope);
for (const [input, expected] of [
  [undefined, ""], ["", ""], ["   ", ""],
  ["garden", "/data/maps/garden.tmj"], ["garden.tmj", "/data/maps/garden.tmj"],
  ["data/maps/garden", "/data/maps/garden.tmj"], ["/data/maps/garden.tmj", "/data/maps/garden.tmj"],
  ["maps/eou_small", "/data/maps/eou_small.tmj"], [".\\data\\maps\\ant_hel.tmj", "/data/maps/ant_hel.tmj"],
  ["custom/garden", "/data/maps/custom/garden.tmj"], ["maps/custom/garden.json", "/data/maps/custom/garden.json"],
  ["garden?v=2", "/data/maps/garden.tmj?v=2"], ["garden.tmj?v=2", "/data/maps/garden.tmj?v=2"],
]) assert.equal(normalizeMapPath(input), expected);

const mapFixture = { width: 1, height: 1, tilewidth: 16, tileheight: 16,
  tilesets: [{ firstgid: 1, source: "../tiles/tileset.tsj" }],
  layers: [{ type: "tilelayer", name: "ground", width: 1, height: 1, data: [1] }] };
resources.set("/data/maps/garden.tmj", mapFixture);
resources.set("/data/tiles/tileset.tsj", { tiles: [{ id: 0, image: "grass.svg", imagewidth: 16, imageheight: 16 }] });
const newState = () => ({ map: null, mapLoadToken: 0, mapLoadPromise: null, mapLoadPath: "" });
const state = newState(), messages = [], loading = [];
const renderer = createMapRenderer({ state, addConsoleLine: (text, level) => messages.push({ text, level }),
  setLoadingVisible: value => loading.push(value), worldScale: () => 1, worldToScreen: point => point });
const loaded = await renderer.loadMap("garden");
assert.ok(loaded, JSON.stringify(messages));
assert.equal(loaded.path, "/data/maps/garden.tmj");
assert.deepEqual(requests, ["/data/maps/garden.tmj", "/data/tiles/tileset.tsj"]);
assert.deepEqual(imagePaths, ["/data/tiles/grass.svg"]);
assert.equal(state.map, loaded);
assert.equal(state.mapLoadPromise, null);
assert.deepEqual(loading, [true, false]);
await renderer.loadMap("data/maps/garden.tmj");
assert.equal(requests.length, 2, "short names and explicit paths must use the same cached map");

renderer.applyTerrainDelta(0, 0, 0, 0);
assert.equal(loaded.layers[0].tiles[0], 0);
const freshRoom = await renderer.loadMap("garden", { freshInstance: true });
assert.notEqual(freshRoom, loaded, "same asset in another room needs a fresh mutable instance");
assert.equal(freshRoom.layers[0].tiles[0], 1, "previous room terrain must not leak into the new baseline");

let releaseFirst;
const firstGate = new Promise(resolve => { releaseFirst = resolve; });
let mapRequests = 0;
const raceScope = { ...scope, fetch: async path => {
  if (path === "/data/maps/garden.tmj" && ++mapRequests === 1) await firstGate;
  return scope.fetch(path);
} };
raceScope.loadMapResource=createMapResourceCache({fetcher:raceScope.fetch}).load;
const { createMapRenderer: createRaceRenderer } = vm.runInNewContext(`${source}\n;({createMapRenderer})`, raceScope);
const raceState = newState();
const raceRenderer = createRaceRenderer({ state: raceState, worldScale: () => 1, worldToScreen: p => p });
const firstRoom = raceRenderer.loadMap("garden", { freshInstance: true });
let timer;
let secondRoom;
try {
  secondRoom = await Promise.race([
    raceRenderer.loadMap("garden", { freshInstance: true }),
    new Promise((_, reject) => { timer = setTimeout(() => reject(new Error("new scene reused an obsolete in-flight load")), 2000); }),
  ]);
} finally {
  clearTimeout(timer);
  releaseFirst();
}
assert.ok(secondRoom);
assert.equal(await firstRoom, null, "late old scene cannot overwrite the newer map");
assert.equal(raceState.map, secondRoom);
raceRenderer.dispose();
console.log("PASS fresh same-asset terrain and superseded in-flight scene loads");

assert.equal(await renderer.loadMap("missing"), null);
assert.match(messages.at(-1).text, /status\.mapLoadFailed.*\/data\/maps\/missing\.tmj.*404/);
assert.equal(state.mapLoadPromise, null, "failed requests cannot leave an in-flight promise blocking a retry");
resources.set("/data/maps/missing.tmj", { ...mapFixture, tilesets: [] });
assert.ok(await renderer.loadMap("missing"));
assert.equal(state.map.path, "/data/maps/missing.tmj");

// Separate observers may load the same map without replacing the game map.
const observerState = newState();
const observer = createMapRenderer({ state: observerState, worldScale: () => 1, worldToScreen: point => point });
await observer.loadMap("garden");
assert.equal(observerState.map.path, "/data/maps/garden.tmj");
assert.equal(state.map.path, "/data/maps/missing.tmj");
console.log("PASS legacy/full map paths, relative tileset/images, cached aliases, failed-load retry and isolated observer state");

// Missing terrain must not publish a map with permanent transparent holes.
const brokenState = newState(), brokenScope = { ...scope,
  whenVisualReady: async () => false };
const { createMapRenderer: createBrokenRenderer } = vm.runInNewContext(`${source}\n;({createMapRenderer})`, brokenScope);
const brokenRenderer = createBrokenRenderer({ state: brokenState, worldScale: () => 1, worldToScreen: p => p });
assert.equal(await brokenRenderer.loadMap("garden"), null);
assert.equal(brokenState.map, null);
assert.equal(brokenState.mapLoadPromise, null);
observer.dispose(); renderer.dispose();
assert.equal(observerState.map, null); assert.equal(state.map, null);
console.log("PASS failed terrain cannot publish, map/observer disposal releases retained resources");

resources.set("/data/maps/grid.tmj", { ...mapFixture, width: 2, height: 2,
  layers: [{ type: "tilelayer", name: "ground", width: 2, height: 2, data: [1, 1, 1, 1] }] });
const gridState = newState();
const gridRenderer = createMapRenderer({ state: gridState, worldScale: () => 1, worldToScreen: p => p });
const grid = await gridRenderer.loadMap("grid");
assert.ok(grid);
for (const [row, col] of [[0, 2], [-1, 2], [0.5, 0], [2, 0], [0, -1]])
  assert.equal(gridRenderer.applyTerrainDelta(0, row, col, 0), false, "invalid coordinates cannot wrap into another row");
assert.deepEqual([...grid.layers[0].tiles], [1, 1, 1, 1]);
assert.equal(gridRenderer.applyTerrainDelta(0, 1, 0, 0), true);
assert.equal(grid.terrainRevision, 1);
assert.equal(gridRenderer.applyTerrainDelta(0, 1, 0, 0), false);
assert.equal(grid.terrainRevision, 1);
gridRenderer.dispose();
console.log("PASS terrain coordinate validation and successful-mutation revision");

// 未使用的资源不能阻断首屏；辅助数据更新不能把旧房间的修改写回基线。
resources.set('/data/maps/lazy.tmj',mapFixture);
resources.set('/data/tiles/tileset.tsj',{tiles:[
  {id:0,image:'grass.svg',imagewidth:16,imageheight:16,objectgroup:{objects:[{x:0,y:0,width:16,height:16}]}},
  {id:9,image:'unused-broken.svg',imagewidth:16,imageheight:16},
]});
const lazyState=newState();
const lazyRenderer=createMapRenderer({state:lazyState,worldScale:()=>1,worldToScreen:p=>p});
const a=await lazyRenderer.loadMap('lazy');
assert(a);assert(!imagePaths.some(p=>p.includes('unused-broken')));
lazyRenderer.applyWallRemove({x:0,y:0},{x:16,y:16});
let attempts=0;
while((!a.geometryReady || a.geometryPending) && attempts++<100)await new Promise(r=>setTimeout(r,5));
assert.equal(a.collisionWalls.length,0);
const b=await lazyRenderer.loadMap('lazy',{freshInstance:true});
await b.geometryReadyPromise;
assert.equal(b.collisionWalls.length,1,'fresh room retains untouched wall baseline');
lazyRenderer.dispose();assert.equal(a._disposed,true);
console.log('PASS unused assets do not block entry, pending geometry preserves wall removals and fresh-room baselines');
