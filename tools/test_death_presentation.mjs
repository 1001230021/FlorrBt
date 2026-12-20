// Pure visual death tests. No game/browser is launched and no account data
// is touched; every authoritative position object stays frozen below.
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { beginDeathMotion, stepDeathMotion, clearDeathMotion, getDeathTilt,
  stepDeathViewFactor, captureDeathLoadout } from "../web/src/death_motion.js";
import { freezeDeathPortrait, drawDeathPortrait } from "../web/src/death_portrait.js";
import { stepFlowerFace, flowerAttachmentLayout } from "../web/src/flower_renderer.js";
import { PETAL_IDS } from "../web/src/generated_ids.js";

const near = (a, b, epsilon = 1e-6) => assert.ok(Math.abs(a - b) < epsilon, `${a} != ${b}`);
const snap = Object.freeze({ pos: Object.freeze({ x: 100, y: 200 }), radius: 36, flags: 4 });
const makeEntity = () => ({ snapshot: snap, renderPos: { ...snap.pos }, snapshotVelocity: { x: 180, y: -60 } });
let reference;
for (const fps of [30, 60, 120]) {
  const entity = makeEntity();
  const motion = beginDeathMotion(entity, 1);
  let zoom = 1;
  for (let frame = 0; frame < fps; frame++) {
    stepDeathMotion(entity, 1 / fps);
    zoom = stepDeathViewFactor(zoom, true, 1 / fps);
    entity.snapshotVelocity = { x: 0, y: 0 }; // subsequent dead snapshots
    assert.equal(beginDeathMotion(entity, 2), motion, "must not restart on another dead snapshot");
  }
  assert.ok(entity.renderPos.x > 120 && entity.renderPos.y < 200);
  assert.equal(entity.snapshot, snap);
  assert.deepEqual(snap.pos, { x: 100, y: 200 });
  assert.ok(Math.abs(getDeathTilt(entity)) < 0.5);
  if (!reference) reference = { ...entity.renderPos, zoom };
  else { near(entity.renderPos.x, reference.x); near(entity.renderPos.y, reference.y); near(zoom, reference.zoom); }
  const atRest = { ...entity.renderPos };
  stepDeathMotion(entity, 10);
  assert.deepEqual(entity.renderPos, atRest);
  for (let frame = 0; frame < fps; frame++) zoom = stepDeathViewFactor(zoom, false, 1 / fps);
  near(zoom, 1);
  clearDeathMotion(entity);
  assert.equal(stepDeathMotion(entity, 1 / fps), false);
}
const stationary = makeEntity();
beginDeathMotion(stationary, 1, { velocity: { x: 0, y: 0 } }); stepDeathMotion(stationary, 1);
assert.deepEqual(stationary.renderPos, snap.pos);
const loadedDead = makeEntity();
beginDeathMotion(loadedDead, 1, { resting: true }); stepDeathMotion(loadedDead, 1);
assert.deepEqual(loadedDead.renderPos, snap.pos);
const thrown = makeEntity();
beginDeathMotion(thrown, 1, { velocity: { x: 1e8, y: 1e8 } }); stepDeathMotion(thrown, 1);
assert.ok(Math.hypot(thrown.renderPos.x - 100, thrown.renderPos.y - 200) <= 36 * 3);
const teleport = makeEntity(); teleport.renderPos = { x: 10000, y: 20000 };
beginDeathMotion(teleport, 1); stepDeathMotion(teleport, 1);
assert.deepEqual(teleport.renderPos, snap.pos);
let face = stepFlowerFace(null, {}, 0);
for (let i = 0; i < 120; i++) face = stepFlowerFace(face, { dead: true, deadTilt: -0.3 }, 1 / 120);
assert.ok(face.dead && Math.abs(face.tilt + 0.3) < 0.001);

const living = { primarySlots: [
  { petalType: PETAL_IDS.bubble, rarity: 6, copies: [{ state: 0 }, { state: 1 }] },
  { petalType: PETAL_IDS.antennae, rarity: 6, copies: [] },
  { petalType: PETAL_IDS.bandage, rarity: 6, copies: [] },
] };
const loadout = captureDeathLoadout(living);
living.primarySlots[0].copies[0].state = 1;
living.primarySlots[0].petalType = PETAL_IDS.basic;
assert.equal(loadout[0].petalType, PETAL_IDS.bubble);
assert.equal(loadout[0].copies[0].state, 0);
const lastLivingFrame = {
  flowerRadius: 25,
  petals: [
    { petalType: PETAL_IDS.bubble, rarity: 6, x: -55, y: -28, angle: 0.3, radius: 18, alpha: 1 },
    { petalType: PETAL_IDS.bubble, rarity: 6, x: 43, y: 32, angle: -0.4, radius: 18, alpha: 0.45 },
  ],
  attachments: { antennae: true, bandage: true }, states: [],
};
const frozenFrame = freezeDeathPortrait(lastLivingFrame);
assert.ok(Object.isFrozen(frozenFrame) && Object.isFrozen(frozenFrame.petals[0]) && Object.isFrozen(frozenFrame.attachments));
lastLivingFrame.petals[0].x = 999;
lastLivingFrame.attachments.bandage = false;
assert.equal(frozenFrame.petals[0].x, -55);
assert.equal(frozenFrame.attachments.bandage, true);

let saves = 0, restores = 0, images = 0;
const imageCalls = [];
const operations = [];
const ctx = new Proxy({}, { get: (_, key) => (...args) => {
  operations.push([key, ...args]);
  if (key === "save") saves++; if (key === "restore") restores++; if (key === "drawImage") images++;
  if (key === "drawImage") imageCalls.push(args);
  for (const arg of args) if (typeof arg === "number") assert.ok(Number.isFinite(arg));
}, set: (_, key, value) => { operations.push([`set:${String(key)}`, value]); return true; } });
const canvas = { width: 0, height: 0, getContext: () => ctx };
const attachmentImages = {
  antennae: { complete: true, naturalWidth: 110, id: "antennae-svg" },
  bandage: { complete: true, naturalWidth: 110, id: "bandage-svg" },
};
drawDeathPortrait(canvas, { portrait: frozenFrame }, 300, {
  getImage: () => ({ complete: true, naturalWidth: 100 }),
  getAttachmentImage: kind => attachmentImages[kind],
});
assert.equal(saves, restores); assert.equal(images, 4);
assert.ok(imageCalls.findIndex(call => call[0] === attachmentImages.bandage) > 0,
  "upper petals are drawn behind the flower and its attachments");
for (const kind of ["antennae", "bandage"]) {
  const layout = flowerAttachmentLayout[kind];
  const size = 37.5 * layout.size;
  assert.deepEqual(imageCalls.find(call => call[0] === attachmentImages[kind]),
    [attachmentImages[kind], -size / 2, 37.5 * layout.y - size / 2, size, size]);
}
assert.equal(canvas.width, 192);
assert.equal(canvas.height, 144);

const originalSvg = { complete: true, naturalWidth: 110, id: "original-petal-svg" };
const summary = { portrait: structuredClone(frozenFrame), slots: loadout, snapshot: { states: [] }, startedAt: 0 };
const drawBuild = time => {
  imageCalls.length = 0; operations.length = 0;
  drawDeathPortrait(canvas, summary, time, {
    getImage: (type, rarity) => {
      assert.equal(type, PETAL_IDS.bubble); assert.equal(rarity, 6); return originalSvg;
    },
    getCopyCount: () => { throw new Error('must never query current copy count'); },
    getAttachmentImage: kind => attachmentImages[kind],
  });
  return operations.map(call => [...call]);
};
const initialCluster = drawBuild(0);
assert.deepEqual(drawBuild(60000), initialCluster, "portrait petals remain gathered instead of orbiting");
assert.equal(imageCalls.filter(call => call[0] === originalSvg).length, 2, "only the two visible copies from the living frame");
assert.ok(initialCluster.some(([op, angle]) => op === 'rotate' && angle === 0.3), 'first captured heading is preserved');
assert.ok(initialCluster.some(([op, angle]) => op === 'rotate' && angle === -0.4), 'second captured heading is preserved');
summary.slots = [{ petalType: PETAL_IDS.pearl, rarity: 7 }];
summary.portrait.petals[0].petalType = PETAL_IDS.pearl;
summary.portrait.petals[0].x = 1e6; summary.portrait.petals[0].angle = 2;
summary.portrait.petals.push({ petalType: PETAL_IDS.basic, rarity: 8, x: 0, y: 0, radius: 18 });
summary.portrait.attachments.antennae = false; summary.portrait.attachments.bandage = false;
summary.portrait.states.push({ type: 1 });
assert.deepEqual(drawBuild(61000), initialCluster, "later slots, snapshot positions, decorations and states cannot change the frozen death frame");
summary.portrait = { petals: [], attachments: {} };
assert.deepEqual(drawBuild(61500), initialCluster, "replacing portrait data within the same death event cannot restart it");
globalThis.devicePixelRatio = 2;
drawBuild(62000);
assert.equal(canvas.width, 384); assert.equal(canvas.height, 288);
delete globalThis.devicePixelRatio;
drawDeathPortrait(canvas, { slots: [] }, 0);
imageCalls.length = 0;
drawDeathPortrait(canvas, { slots: loadout }, 0, { getImage: () => originalSvg, getAttachmentImage: kind => attachmentImages[kind] });
assert.equal(imageCalls.length, 0, "missing pre-death frame must not reconstruct petals or attachments from post-death slots");
assert.equal(saves, restores, "all portrait layers restore the shared context");

const game = readFileSync(new URL("../web/src/game.js", import.meta.url), "utf8");
const ownerHandler = game.slice(game.indexOf("function handleOwnerSnapshot("), game.indexOf("function shouldFadeMissingEntity("));
assert.match(ownerHandler, /if \(wasDead && !isDead\)/, "only revival resets the presentation pose");
assert.doesNotMatch(ownerHandler, /Prediction|correction/, "no input prediction or correction after death");
console.log("PASS death coast/zoom at 30/60/120fps, repeated snapshots, zero speed, teleport/respawn, frozen loadout and portrait");
