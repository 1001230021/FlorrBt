import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import vm from "node:vm";
import { createPreparationQueue } from "../web/src/preparation_queue.js";
import { RasterBudget } from "../web/src/raster_budget.js";
import { recordRenderPreparationCost, takeRenderPreparationCost } from "../web/src/render_timing.js";

const code = readFileSync(new URL("../web/src/sprite_raster_cache.js", import.meta.url), "utf8")
  .replace(/^import[^\n]+\r?\n/gm, "").replace(/^export /gm, "");

function cache({ drawCost = 3, budgetMs = 2, limit = 16 * 1024 * 1024 } = {}) {
  let now = 0, redraws = 0, failAllocation = false;
  const frames = [], canvases = [], rasters = [], draws = [], steps = [], events = [];
  const state = { dpr: 1 }, budget = new RasterBudget(limit);
  const queue = createPreparationQueue({ clock: () => now, budgetMs, schedule: fn => frames.push(fn) });
  class Image {
    complete = true; naturalWidth = 64;
    constructor(src = "original.svg") { this.src = src; }
  }
  const enqueuePreparation = (work, options) => queue.enqueue({
    next(value) {
      const before = rasters.length;
      try { return work.next(value); }
      finally {
        steps.push(rasters.length - before);
        assert.ok(steps.at(-1) <= 1, "each sprite iterator step rasterizes at most one image");
      }
    },
    return() { return work.return?.(); },
  }, options);
  const api = vm.runInNewContext(`${code};
    ({drawSpriteImage,setSpriteRasterFrameTime,setSpriteHitTint,primeSpriteRasters})`, {
    state, sceneRasterBudget: budget, HTMLImageElement: Image, enqueuePreparation,
    createCanvasSurface(width, height) {
      const canvas = createCanvas();
      canvas.width = width; canvas.height = height;
      return canvas;
    },
    performance: { now: () => now },
    recordRenderPreparationCost, requestRedraw: () => { redraws++; },
    // Any independent scheduler would fail; all preparation must use the queue.
    requestAnimationFrame() { throw Error("sprite scheduled its own animation frame"); },
    setTimeout() { throw Error("sprite scheduled its own timer"); },
  });
  function createCanvas() {
      if (failAllocation) { failAllocation = false; throw Error("allocation failed"); }
      const canvas = { width: 0, height: 0, getContext: () => ({
        drawImage(image) {
          rasters.push({ image, src: image.currentSrc || image.src, canvas });
          events.push(image.src); now += drawCost;
        },
        fillRect() {},
      }) };
      canvases.push(canvas); return canvas;
  }
  api.setSpriteRasterFrameTime(0);
  return {
    ...api, state, budget, queue, frames, canvases, rasters, draws, steps, events,
    image: src => new Image(src),
    get redraws() { return redraws; },
    advance(ms) { now += ms; },
    failNextAllocation() { failAllocation = true; },
    draw(image, width = 64, height = width) {
      api.drawSpriteImage({ drawImage: (...args) => draws.push(args) }, image, 0, 0, width, height);
      return draws.at(-1)?.[0];
    },
    async pump() {
      assert.ok(frames.length, "shared queue has scheduled a pump");
      frames.shift()();
      // Let task completion/cancellation handlers remove pending dedup entries.
      await Promise.resolve(); await Promise.resolve();
    },
    async drain() {
      for (let i = 0; frames.length; i++) {
        assert.ok(i < 1000, "queue eventually drains");
        await this.pump();
      }
    },
  };
}

// The real shared queue arbitrates map, visible sprite and bulk warm-up work.
takeRenderPreparationCost();
const shared = cache(), background = [shared.image("warm-a.svg"), shared.image("warm-b.svg")];
let warmed = false;
const warming = shared.primeSpriteRasters(background).then(() => { warmed = true; });
const visible = shared.image("visible.svg");
for (let i = 0; i < 100; i++) assert.equal(shared.draw(visible), visible);
assert.equal(shared.queue.pending, 2, "one prewarm iterator plus one deduplicated visible request");
assert.equal(shared.frames.length, 1, "sprite does not create a separate pump");
assert.equal(shared.canvases.length, 0, "neither priming nor a draw miss prepares synchronously");
const mapWork = shared.queue.enqueue((function* () {
  shared.events.push("map"); shared.advance(2.5); yield;
  shared.events.push("map-done");
})(), { priority: 5 });
await shared.pump();
assert.deepEqual(shared.events, ["map"]);
assert.equal(shared.canvases.length, 0, "map preparation consumes the shared slice");
await shared.pump();
assert.deepEqual(shared.events, ["map", "map-done", "visible.svg"]);
assert.equal(shared.rasters.length, 1, "one indivisible image may exceed the slice, then yields");
assert.equal(warmed, false);
await shared.drain(); await Promise.all([warming, mapWork]);
assert.deepEqual(shared.events, ["map", "map-done", "visible.svg", "warm-a.svg", "warm-b.svg"]);
assert.equal(takeRenderPreparationCost(), 11.5,
  "map 2.5ms + visible 3ms + warm-up 6ms is counted once by the shared queue");
assert.equal(shared.redraws, 3);
assert.equal(shared.queue.pending, 0);

// Priming and draw misses share the original image/bucket cache, not a URL cache.
const reuse = cache(), image = reuse.image("shared.svg"), sameUrl = reuse.image("shared.svg");
const primed = reuse.primeSpriteRasters([image, sameUrl, image]);
reuse.draw(image);
await reuse.drain(); await primed;
assert.equal(reuse.canvases.length, 2, "same image/bucket is reused; distinct image objects stay distinct");
const bitmap = reuse.draw(image);
assert.notEqual(bitmap, image);
assert.equal(reuse.draw(image, 32), bitmap, "zoom-out keeps a sharper cached image while queued");
assert.equal(reuse.canvases.length, 2);
await reuse.drain();
const smaller = reuse.draw(image, 32);
assert.notEqual(smaller, bitmap);
assert.equal(reuse.draw(image, 3000), image, "oversized SVGs still draw the vector source");
assert.equal(reuse.queue.pending, 0);
takeRenderPreparationCost();
reuse.setSpriteHitTint(true); reuse.draw(image);
const oldTint = reuse.draws.at(-1)[0];
assert.notEqual(oldTint, bitmap);
assert.equal(takeRenderPreparationCost(), 0, "inline hit tint is part of rendering, not queue preparation");
reuse.setSpriteHitTint(false); image.src = "replacement.svg";
assert.equal(reuse.draw(image), image);
assert.equal(bitmap.width, 0); assert.equal(smaller.width, 0); assert.equal(oldTint.width, 0);
await reuse.drain();
assert.notEqual(reuse.draw(image), image);

// Cancellation before first next() must clear dedup and the pending cap too.
for (const change of ["source", "dpr", "age"]) {
  const stale = cache(), image = stale.image();
  stale.draw(image);
  if (change === "source") image.src = "new.svg";
  if (change === "dpr") stale.state.dpr = 2;
  if (change === "age") for (let frame = 1; frame <= 4; frame++) stale.setSpriteRasterFrameTime(frame);
  await stale.drain();
  assert.equal(stale.canvases.length, 0, `${change} change cancels before any allocation`);
  assert.equal(stale.redraws, 0);
  stale.draw(image); await stale.drain();
  assert.equal(stale.canvases.length, 1, `${change} cancellation permits a fresh request`);
}
const refreshed = cache(), refreshedImage = refreshed.image();
refreshed.draw(refreshedImage);
refreshed.state.dpr = 2; refreshedImage.src = "latest.svg";
refreshed.draw(refreshedImage, 32); // Same 64px bucket, different DPR and source.
assert.equal(refreshed.queue.pending, 1);
await refreshed.drain();
assert.equal(refreshed.rasters[0].src, "latest.svg");
assert.equal(refreshed.draw(refreshedImage, 32), refreshed.canvases[0]);
const recentlyVisible = cache(), recentImage = recentlyVisible.image();
recentlyVisible.draw(recentImage);
for (let frame = 1; frame <= 8; frame++) {
  recentlyVisible.setSpriteRasterFrameTime(frame); recentlyVisible.draw(recentImage);
}
assert.equal(recentlyVisible.queue.pending, 1);
await recentlyVisible.drain();
assert.equal(recentlyVisible.canvases.length, 1, "repeated visible use refreshes expiry without duplicates");

const capped = cache(), many = Array.from({ length: 129 }, () => capped.image());
for (const image of many) capped.draw(image, 8);
assert.equal(capped.queue.pending, 128);
for (let frame = 1; frame <= 4; frame++) capped.setSpriteRasterFrameTime(frame);
await capped.drain();
assert.equal(capped.canvases.length, 0);
capped.draw(many.at(-1), 8); await capped.drain();
assert.equal(capped.canvases.length, 1, "cancelled requests release the entire pending cap");

// Queue execution does not advance the scene frame and accidentally expire pins.
const pinned = cache({ limit: 256 }), overview = {};
pinned.budget.store(overview, 256, () => {}); pinned.budget.touch(overview);
const smallImage = pinned.image();
pinned.draw(smallImage, 8); await pinned.drain();
assert.equal(pinned.canvases.length, 0);
assert.equal(pinned.budget.entries.has(overview), true);
pinned.setSpriteRasterFrameTime(1); pinned.draw(smallImage, 8); await pinned.drain();
assert.equal(pinned.canvases.length, 1);
assert.equal(pinned.budget.bytes, 256);

// Failure/retry and invalid warm-up images settle without blocking later work.
const failure = cache(), failedImage = failure.image();
failure.failNextAllocation(); failure.draw(failedImage); await failure.drain();
failure.draw(failedImage); await failure.drain();
assert.equal(failure.canvases.length, 1);
const warmFailure = cache(), toWarm = warmFailure.image();
warmFailure.failNextAllocation();
const rejected = assert.rejects(warmFailure.primeSpriteRasters([toWarm]), /allocation failed/);
await warmFailure.drain(); await rejected;
const retry = warmFailure.primeSpriteRasters([null, { complete: false },
  { complete: true, naturalWidth: 0 }, { complete: true, naturalWidth: 64, failed: true }, toWarm]);
await warmFailure.drain(); await retry;
assert.equal(warmFailure.canvases.length, 1);
assert.ok(warmFailure.steps.every(count => count <= 1));

console.log("PASS shared preparation scheduling/priorities, CPU counted once, one-image steps, awaitable warm-up, image/bucket reuse, stale-job cancellation/cap cleanup, scene pins and retry");

const transformed=cache(),transformedImage=transformed.image('zoomed.svg');
const transformedContext={getTransform:()=>({a:0,b:8,c:-4,d:0}),drawImage:(...args)=>transformed.draws.push(args)};
transformed.drawSpriteImage(transformedContext,transformedImage,0,0,10,20);
await transformed.drain();
const physical=transformed.canvases[0];assert(physical.width>=80&&physical.height>=80,'raster dimensions include the complete rotated/scaled canvas transform');
transformed.drawSpriteImage(transformedContext,transformedImage,0,0,10,20);
assert.equal(transformed.draws.at(-1)[0],physical,'prepared transformed bucket is reused');
