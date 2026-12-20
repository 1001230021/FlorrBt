// Exercise the actual viewport, adaptive controller and cache without a browser.
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import vm from "node:vm";
import { getRenderProfile } from "../web/src/render_profile.js";
import { RasterBudget } from "../web/src/raster_budget.js";
import { createPreparationQueue } from "../web/src/preparation_queue.js";
import { resizeCanvasSurface, createCanvasSurface } from '../web/src/canvas_memory.js';

const source = name => readFileSync(new URL(`../web/src/${name}`, import.meta.url), "utf8");
const executable = name => source(name)
  .replace(/^import[\s\S]*?from "[^"]+";\r?\n/gm, "")
  .replace(/^export /gm, "");
const normalizeRenderScaleMode = vm.runInNewContext(
  `(${source("client_settings.js").match(/export (function normalizeRenderScaleMode\(value\) \{[\s\S]*?^\})/m)[1]})`,
);
const MiB = 1024 * 1024;
const android = deviceMemory => ({ userAgent: "Mozilla/5.0 (Linux; Android 14) Mobile", deviceMemory });
const desktop = { userAgent: "Mozilla/5.0 (Windows NT 10.0; Win64; x64)", deviceMemory: 2 };
const phone = getRenderProfile({ navigator: android(8) });
const lowMemory = getRenderProfile({ navigator: android(4) });
assert.equal(phone.initialAutoDpr, 1.5);
assert.equal(phone.maxAutoDpr, 2);
assert.equal(phone.rasterBudgetBytes, 40 * MiB);
assert.equal(lowMemory.initialAutoDpr, 1.25);
assert.equal(lowMemory.maxAutoDpr, 1.5);
assert.equal(lowMemory.rasterBudgetBytes, 24 * MiB);
assert.equal(getRenderProfile({ navigator: desktop }).rasterBudgetBytes, 192 * MiB);
assert.equal(getRenderProfile({ navigator: desktop }).maxAutoDpr, Infinity);
assert.equal(getRenderProfile({ navigator: { userAgent: "iPhone" } }).initialAutoDpr, 1.5);
assert.equal(getRenderProfile({ navigator: { platform: "MacIntel", maxTouchPoints: 5 } }).mobile, true);
assert.equal(getRenderProfile({ navigator: { userAgentData: { mobile: true } } }).mobile, true);
assert.equal(getRenderProfile({ window: { innerWidth: 390, innerHeight: 844 } }).mobile, false,
  "a narrow desktop window alone is not a phone");
assert.equal(getRenderProfile({ window: { screen: { width: 844, height: 390 },
  matchMedia: () => ({ matches: true }) } }).mobile, true);
assert.equal(getRenderProfile({ navigator: desktop, window: { screen: { width: 1366, height: 768 },
  matchMedia: () => ({ matches: true }) } }).rasterBudgetBytes, 192 * MiB,
  "touch laptops retain the desktop budget");
for (const memory of [undefined, 0, NaN, Infinity])
  assert.equal(getRenderProfile({ navigator: android(memory) }).rasterBudgetBytes, 40 * MiB);

function renderer({ navigator = android(8), dpr = 3, fps = 60 } = {}) {
  let now = 0, width = 0, height = 0, preparationBusy = false, saved = 0;
  const writes = { width: 0, height: 0, style: 0, transform: 0 }, notifications = [];
  const canvas = {
    get width() { return width; }, set width(value) { writes.width++; width = value; },
    get height() { return height; }, set height(value) { writes.height++; height = value; },
    style: new Proxy({}, { set(object, key, value) { writes.style++; object[key] = value; return true; } }),
  };
  const state = { renderScaleMode: "auto", adaptiveDpr: 0, dpr: 1, fps,
    viewZoomPercent: 100, renderViewZoomPercent: 100 };
  const window = { devicePixelRatio: dpr, innerWidth: 390, innerHeight: 844 };
  const viewport = vm.runInNewContext(`${executable("viewport.js")};
    ({resizeCanvas,resolveRenderScale,initialAutoDpr,maxAutoDpr,nativeDpr,minRenderScale,limitRenderScale})`, {
    state, window, renderProfile: getRenderProfile({ navigator, window }),
    dom: { canvas, ctx: { setTransform() { writes.transform++; } } },
    canvasMemoryScale:()=>1, onCanvasMemoryPressure(){}, reportCanvasFailure(){}, resizeCanvasSurface, requestRedraw(){},
  });
  const scale = vm.runInNewContext(`${executable("render_scale.js")};
    ({initRenderScale,setRenderScaleMode,resetRenderScaleForScene,noteRenderFrameCost,noteSceneDrawCost,updateAdaptiveRenderScale,sceneDrawCostEma})`, {
    ...viewport, state, normalizeRenderScaleMode, performance: { now: () => now }, t: key => key,
  });
  scale.initRenderScale({ isPreparationBusy: () => preparationBusy,
    saveSettings: () => { saved++; },
    addConsoleLine: message => notifications.push({ message, now, dpr: state.dpr }) });
  viewport.resizeCanvas();
  return {
    state, window, canvas, writes, notifications, ...viewport, ...scale,
    get saved() { return saved; },
    busy(value) { preparationBusy = value; },
    advance(ms) { now += ms; },
    run(seconds, cost, { paused = false, drawCost, measure = true } = {}) {
      for (let i = 0; i < Math.round(seconds * fps); i++) {
        now += 1000 / fps;
        if (drawCost !== undefined) scale.noteSceneDrawCost(drawCost);
        if (measure) scale.noteRenderFrameCost(typeof cost === "function" ? cost(i, state) : cost);
        scale.updateAdaptiveRenderScale(paused);
      }
    },
  };
}

// Initial backing dimensions respect device profiles and never change CSS size.
for (const [navigator, expected] of [[android(8), 1.5], [android(2), 1.25], [desktop, 3]]) {
  const r = renderer({ navigator });
  assert.equal(r.state.dpr, expected);
  assert.equal(r.canvas.width, Math.floor(390 * expected));
  assert.equal(r.canvas.style.width, "390px");
  assert.equal(r.canvas.style.height, "844px");
  const initialWrites = { ...r.writes };
  for (let i = 0; i < 50; i++) assert.equal(r.resizeCanvas(), false);
  assert.deepEqual(r.writes, initialWrites, "same resize preserves canvas contents/context");
  r.window.innerHeight = 800;
  assert.equal(r.resizeCanvas(), true);
  assert.equal(r.writes.width, initialWrites.width + 2, "free the old store before resizing either dimension");
  assert.equal(r.writes.height, initialWrites.height + 2);
  assert.equal(r.writes.transform, initialWrites.transform + 1);
  r.window.innerHeight += 0.001;
  assert.equal(r.resizeCanvas(), false, "subpixel CSS changes with identical pixels do not allocate");
  assert.equal(r.writes.transform, initialWrites.transform + 1);
}
assert.equal(renderer({ dpr: 1 }).state.dpr, 1, "auto never supersamples a 1x display");
for (const navigator of [android(4), android(8)]) {
  const r = renderer({ navigator, dpr: 1 });
  r.run(120, 1);
  assert.equal(r.state.dpr, 1, "mobile auto ceiling also respects a lower native DPR");
}

// A long idle login menu cannot raise mobile auto to native DPR 3. Welcome
// resets its quality/evidence, so the first 90 quiet scene frames stay initial.
for (const fps of [30, 60, 120]) {
  for (const [navigator, initial, ceiling] of [[android(4), 1.25, 1.5], [android(8), 1.5, 2]]) {
    const r = renderer({ navigator, dpr: 3, fps });
    r.run(120, 1);
    assert.equal(r.state.dpr, ceiling);
    assert.equal(r.notifications.length, (ceiling - initial) / 0.25);
    assert.ok(r.notifications.every(event => event.dpr <= ceiling));
    const atCeiling = { ...r.writes };
    r.run(60, 1);
    assert.deepEqual(r.writes, atCeiling, "idle auto at its ceiling never reallocates again");
    const notices = r.notifications.length;
    r.resetRenderScaleForScene();
    assert.equal(r.state.dpr, initial);
    assert.equal(r.sceneDrawCostEma(), 0);
    assert.equal(r.state.renderScaleMode, "auto");
    assert.equal(r.saved, 0, "scene reset does not persist a user settings change");
    assert.equal(r.notifications.length, notices, "scene reset is not an adaptive up/down notification");
    r.run(90 / fps, 1);
    assert.equal(r.state.dpr, initial, "first 90 scene frames do not inherit menu headroom");
    r.run(120, 1);
    assert.equal(r.state.dpr, ceiling);
    r.state.adaptiveDpr = 3; r.resizeCanvas();
    assert.equal(r.state.dpr, ceiling, "resize clamps pre-existing auto state to the mobile ceiling");
  }
}

const resetUnder = renderer({ navigator: android(4) });
resetUnder.run(6.8, 1);
resetUnder.resetRenderScaleForScene(); resetUnder.run(0.4, 1);
assert.equal(resetUnder.state.dpr, 1.25, "reset clears the nearly-complete upward counter");
resetUnder.run(6.7, 1);
assert.equal(resetUnder.state.dpr, 1.5, "fresh scene evidence can still raise auto to its cap");
const resetOver = renderer();
resetOver.run(1.2, 30);
resetOver.resetRenderScaleForScene(); resetOver.run(0.5, 30);
assert.equal(resetOver.state.dpr, 1.5, "reset clears the nearly-complete downward counter");
resetOver.run(1.1, 30);
assert.equal(resetOver.state.dpr, 1.25, "fresh overload still permits a downshift");
const resetTiming = renderer();
resetTiming.state.fps = 240; resetTiming.run(1.2, 6);
resetTiming.noteSceneDrawCost(80); resetTiming.noteRenderFrameCost(90);
resetTiming.resetRenderScaleForScene(); resetTiming.state.fps = 60;
resetTiming.updateAdaptiveRenderScale();
assert.equal(resetTiming.sceneDrawCostEma(), 0, "reset discards unconsumed timing samples");
resetTiming.run(3, 8);
assert.equal(resetTiming.state.dpr, 1.5, "reset also discards the previous observed refresh peak");
const sameInitial = renderer({ navigator: android(4) });
const initialWrites = { ...sameInitial.writes };
for (let i = 0; i < 10; i++) sameInitial.resetRenderScaleForScene();
assert.deepEqual(sameInitial.writes, initialWrites, "repeated scene reset at initial DPR does not allocate");

// Every loading/build signal permits sustained downshifts, including frames
// with no scene draw (the game skips drawing during authenticated map loading).
const busySignals = [
  r => { r.state.mapLoadPromise = {}; },
  r => { r.state.map = { chunkBuildQueue: [{}] }; },
  r => { r.state.map = { chunkBuilding: true }; },
  r => r.busy(true),
];
for (const fps of [30, 60, 120]) {
  for (const setBusy of busySignals) {
    const r = renderer({ fps });
    r.state.adaptiveDpr = 3; r.resizeCanvas(); setBusy(r);
    r.run(2, 30);
    assert.equal(r.state.dpr, 2, "short busy spikes stay at the mobile auto ceiling");
    r.run(0.7, 30);
    assert.equal(r.state.dpr, 1.75, "busy overload eventually downshifts at any refresh rate");
    r.run(22, 30);
    assert.equal(r.state.dpr, 1, "prolonged map work cannot trap auto at high DPR");
    r.run(20, 1);
    assert.equal(r.state.dpr, 1, "busy queues block upward churn even when a frame is cheap");
    r.state.mapLoadPromise = null; r.state.map = null; r.busy(false);
    r.run(6, 1);
    assert.equal(r.state.dpr, 1, "recovery requires sustained idle headroom");
    r.run(1.2, 1);
    assert.equal(r.state.dpr, 1.25, "recovery advances only one small step");
  }
}
const low = renderer({ navigator: android(2) });
low.state.mapLoadPromise = {}; low.run(3, 30);
assert.equal(low.state.dpr, 1);

// Full-frame background cost takes precedence over a cheap scene draw.
const background = renderer();
background.run(1.7, 25, { drawCost: 1 });
assert.equal(background.state.dpr, 1.25);
const noFpsYet = renderer({ fps: 60 });
noFpsYet.state.fps = 0; noFpsYet.state.mapLoadPromise = {};
noFpsYet.run(3, 25);
assert.equal(noFpsYet.state.dpr, 1.25, "startup does not require FPS or draw samples first");

// Hysteresis remains stable over minutes, with no alternating up/down resize.
const stable = renderer();
stable.run(60, 8);
stable.run(60, i => i % 2 ? 11.8 : 12.2);
assert.equal(stable.notifications.length, 0);
for (let i = 0; i < 5; i++) { stable.run(0.7, 35); stable.run(3, 8); }
assert.equal(stable.notifications.length, 0, "brief repeated spikes never accumulate into a downshift");
const recovery = renderer({ navigator: desktop });
recovery.state.adaptiveDpr = 1; recovery.resizeCanvas();
recovery.run(70, 1);
assert.equal(recovery.state.dpr, 3);
assert.equal(recovery.notifications.length, 8);
for (let i = 1; i < recovery.notifications.length; i++)
  assert.ok(recovery.notifications[i].now - recovery.notifications[i - 1].now >= 6990);
const steadyLoad = renderer();
steadyLoad.run(120, (_, state) => state.dpr ** 2 * 2);
assert.ok(steadyLoad.notifications.every(n => n.message === "status.renderScaleRaised"),
  "stable pixel-dependent load settles without down/up oscillation");
assert.equal(steadyLoad.state.dpr, 1.75);

// Suspension, missing samples and manual settings do not accumulate evidence.
const suspended = renderer();
suspended.run(1, 30); suspended.run(30, 30, { paused: true });
suspended.run(1, 30);
assert.equal(suspended.state.dpr, 1.5);
suspended.run(30, 30, { measure: false });
assert.equal(suspended.state.dpr, 1.5, "stale timing is never counted again");
suspended.advance(60000); suspended.run(0.1, 30);
assert.equal(suspended.state.dpr, 1.5, "one resumed frame cannot supply a minute of evidence");
for (const mode of ["native", "0.75", "2.25", "4"]) {
  const r = renderer({ navigator: android(2) });
  r.setRenderScaleMode(mode); r.busy(true);
  const expected = Math.min(mode === "native" ? 3 : Number(mode), Math.sqrt(2*MiB/(390*844)));
  r.run(30, 50); r.busy(false); r.run(30, 0.1);
  assert.equal(r.state.dpr, expected);
  const manualWrites = { ...r.writes }, manualState = { ...r.state }, manualSaved = r.saved;
  r.resetRenderScaleForScene();
  assert.deepEqual(r.state, manualState, "scene reset leaves explicit native/numeric settings untouched");
  assert.deepEqual(r.writes, manualWrites);
  assert.equal(r.saved, manualSaved);
  assert.equal(r.canvas.style.width, "390px");
  if (mode === "native") {
    r.window.devicePixelRatio = 2; r.resizeCanvas();
    assert.equal(r.state.dpr, 2);
  }
  r.setRenderScaleMode("auto");
  assert.equal(r.state.dpr, 1.25, "return to auto starts at the device profile");
}

// Map overview, chunks and sprite/tint entries share one byte budget.
for (const profile of [phone, lowMemory, getRenderProfile({ navigator: desktop })]) {
  const budget = vm.runInNewContext(`${executable("raster_budget.js")};sceneRasterBudget`, { renderProfile: profile, onCanvasMemoryPressure(){} });
  assert.equal(budget.limitBytes, profile.rasterBudgetBytes);
  budget.setLimit(96 * MiB);
  const released = [], overview = {}, chunk = {}, sprite = {};
  budget.store(overview, 24 * MiB, () => released.push("overview"));
  budget.store(chunk, 24 * MiB, () => released.push("chunk"));
  budget.store(sprite, 12 * MiB, () => released.push("sprite"));
  budget.beginFrame(1); budget.touch(overview);
  assert.equal(budget.setLimit(36 * MiB), true);
  assert.deepEqual(released, ["chunk"]);
  assert.equal(budget.bytes, 36 * MiB);
  budget.touch(sprite);
  assert.equal(budget.setLimit(8 * MiB), false, "current-frame pins survive shrinking");
  assert.equal(budget.store({}, 1, () => {}), false, "no new allocation while pins exceed the limit");
  budget.beginFrame(1);
  assert.equal(budget.bytes, 36 * MiB, "same frame token does not expire pins");
  budget.beginFrame(2);
  assert.equal(budget.bytes, 0, "new frame reclaims the remaining excess even without a store");
  assert.deepEqual(released, ["chunk", "overview", "sprite"]);
  assert.equal(budget.setLimit(profile.rasterBudgetBytes), true);
}
const lru = new RasterBudget(100), released = [];
for (const key of ["a", "b", "c"]) lru.store(key, 30, () => released.push(key));
lru.beginFrame(1); lru.touch("a", false);
lru.setLimit(60);
assert.deepEqual(released, ["b"], "non-pinning touches still update LRU ordering");
let relinks = 0;
const setEntry = lru.entries.set.bind(lru.entries);
lru.entries.set = (...args) => { relinks++; return setEntry(...args); };
for (let i = 0; i < 10000; i++) lru.touch("a");
assert.equal(relinks, 1, "preserve once-per-frame pin/relink optimization");
lru.setLimit(0); lru.beginFrame(2);
assert.equal(lru.bytes, 0);
for (const invalid of [NaN, Infinity, -1]) {
  assert.throws(() => lru.setLimit(invalid), RangeError);
  assert.equal(lru.store({}, invalid, () => {}), false);
}

// Admission happens before canvas creation and SVG drawing, including tints.
function spriteCache(limit) {
  const budget = new RasterBudget(limit), frames = [], canvases = [], drawn = [];
  const queue = createPreparationQueue({ clock: () => 1, schedule: fn => frames.push(fn) });
  let allocations = 0;
  class Sprite { complete = true; naturalWidth = 64; src = "original.svg"; }
  const createSurface = (width,height) => createCanvasSurface(width,height,{factory:()=>{
    allocations++;
    const canvas={width:0,height:0,getContext:()=>({drawImage(){},fillRect(){}})};
    canvases.push(canvas);return canvas;
  }});
  const sprites = vm.runInNewContext(`${executable("sprite_raster_cache.js")};
    ({drawSpriteImage,setSpriteRasterFrameTime,setSpriteHitTint})`, {
    state: { dpr: 1 }, sceneRasterBudget: budget, HTMLImageElement: Sprite,
    performance: { now: () => 1 }, enqueuePreparation: (work, options) => queue.enqueue(work, options),
    requestRedraw() {},
    createCanvasSurface: createSurface,
    document: { createElement() {
      allocations++;
      const canvas = { width: 0, height: 0, getContext: () => ({ drawImage() {}, fillRect() {} }) };
      canvases.push(canvas); return canvas;
    } },
  });
  const ctx = { drawImage: (...args) => drawn.push(args) }, sprite = new Sprite();
  return { budget, frames, canvases, drawn, sprites, sprite,
    get allocations() { return allocations; },
    draw(image = sprite) { sprites.drawSpriteImage(ctx, image, 0, 0, 8, 8); },
    pump(now) { while (frames.length) frames.shift()(now); },
  };
}
const full = spriteCache(4096), mapOverview = {};
full.budget.store(mapOverview, 4096, () => {});
full.sprites.setSpriteRasterFrameTime(1); full.budget.touch(mapOverview);
full.draw(); full.pump(1);
assert.equal(full.allocations, 0, "pinned budget exhaustion rejects raster work before allocation");
assert.equal(full.drawn.at(-1)[0], full.sprite, "original vector remains drawable");
full.sprites.setSpriteRasterFrameTime(2); full.draw(); full.pump(2);
assert.equal(full.allocations, 1);
assert.equal(full.budget.entries.has(mapOverview), false);
assert.ok(full.budget.bytes <= full.budget.limitBytes);
const tint = spriteCache(256);
tint.sprites.setSpriteRasterFrameTime(1); tint.draw(); tint.pump(1); tint.draw();
assert.equal(tint.allocations, 1);
tint.sprites.setSpriteHitTint(true); tint.draw();
assert.equal(tint.allocations, 1, "rejected tint does not create a temporary canvas");
assert.equal(tint.drawn.at(-1)[0], tint.canvases[0]);
assert.equal(tint.sprite.src, "original.svg");
assert.equal(tint.budget.setLimit(0), false);
tint.budget.beginFrame(2);
assert.equal(tint.canvases[0].width, 0);
assert.equal(tint.budget.bytes, 0);
const coupled = spriteCache(512);
coupled.sprites.setSpriteRasterFrameTime(1); coupled.draw(); coupled.pump(1);
coupled.sprites.setSpriteHitTint(true); coupled.draw();
assert.equal(coupled.budget.bytes, 512);
assert.equal(coupled.budget.setLimit(256), false);
coupled.budget.beginFrame(2);
assert.equal(coupled.budget.bytes, 0, "evicting a base releases its tint exactly once");
assert.ok(coupled.canvases.every(canvas => canvas.width === 0 && canvas.height === 0));
const canvasSource = spriteCache(256), ownedSource = { width: 8, height: 8 };
canvasSource.budget.store(ownedSource, 256, () => { ownedSource.width = ownedSource.height = 0; });
canvasSource.sprites.setSpriteRasterFrameTime(1);
canvasSource.sprites.setSpriteHitTint(true); canvasSource.draw(ownedSource);
assert.equal(ownedSource.width, 8, "tint admission must not evict its visible source canvas");
assert.equal(canvasSource.allocations, 0);

console.log("PASS mobile auto ceilings/scene reset/first 90 frames/manual DPR, busy downshifts at 30/60/120Hz, slow stable recovery, resize reuse, shared budget shrink/LRU/pins and pre-allocation raster/tint admission");
