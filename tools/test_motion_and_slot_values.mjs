// Pure, offline checks only: no browser, server, sockets or persisted data.
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import vm from "node:vm";
import { getPointerMoveIntent, clampMoveIntent, quantizeMoveIntent } from "../web/src/movement_input.js";
import { getSlotCounter, getSlotCounterColor } from "../web/src/slot_counter.js";
import { petalSlotMotionOffset, petalCopyTookDamage } from "../web/src/petal_slot_motion.js";
import { PETAL_IDS } from "../web/src/generated_ids.js";
import { PetalSlotVisualType, packInputFrame, parseServerMessage, ServerType } from "../web/src/protocol.js";

const near = (a, b) => assert.ok(Math.abs(a - b) < 1e-6, `${a} != ${b}`);
assert.deepEqual(petalSlotMotionOffset(null, 100), { x: 0, y: 0 });
assert.deepEqual(petalSlotMotionOffset({ residualX: NaN }, 100), { x: 0, y: 0 });
assert.equal(petalCopyTookDamage({ progress: .9 }, { progress: .7 }), true);
assert.equal(petalCopyTookDamage({ progress: .5 }, { progress: .7 }), false);
assert.equal(petalCopyTookDamage({ progress: .5, loading: true }, { progress: .2 }), false);
const driftOffset = petalSlotMotionOffset({ residualX: 18, residualY: -9 }, 100);
near(driftOffset.x, 10); near(driftOffset.y, -5);
const collision = { residualX: 9, residualY: -3, residualVx: 2, residualVy: -1 };
const predictedOffset = petalSlotMotionOffset(collision, 100, .05);
near(predictedOffset.x, 9.1 * 100 / 180); near(predictedOffset.y, -3.05 * 100 / 180);
assert.deepEqual(petalSlotMotionOffset(collision, 100, 10), petalSlotMotionOffset(collision, 100, .25),
  "stale snapshots cannot extrapolate indefinitely");
assert.deepEqual(petalSlotMotionOffset({ ...collision, loading: true }, 100), { x: 0, y: 0 });
for (let i = 0; i < 40; i++) {
  const angle = i * Math.PI / 20;
  const normalOrbit = { motionX: 180 * Math.cos(angle), motionY: 180 * Math.sin(angle),
    motionVx: -270 * Math.sin(angle), motionVy: 270 * Math.cos(angle),
    motionAx: -405 * Math.cos(angle), motionAy: -405 * Math.sin(angle) };
  for (const elapsed of [0, .025, .05, .1, .25]) {
    assert.deepEqual(petalSlotMotionOffset(normalOrbit, 100, elapsed), { x: 0, y: 0 },
      "normal rotation must never move the slot icon");
    assert.deepEqual(petalSlotMotionOffset({ ...normalOrbit, ...collision }, 100, elapsed),
      petalSlotMotionOffset(collision, 100, elapsed), "nominal orbit cannot affect contact displacement");
  }
}
const cappedOffset = petalSlotMotionOffset({ residualX: 400, residualY: 300 }, 100);
near(Math.hypot(cappedOffset.x, cappedOffset.y), 24);
assert(cappedOffset.x > 0 && cappedOffset.y > 0, "slot drift keeps its world-space direction");
assert.deepEqual(getPointerMoveIntent(0, 0, 100, 4), { x: 0, y: 0 });
assert.deepEqual(getPointerMoveIntent(4, 0, 100, 4), { x: 0, y: 0 });
near(getPointerMoveIntent(52, 0, 100, 4).x, 0.5);
near(getPointerMoveIntent(100, 0, 100, 4).x, 1);
near(getPointerMoveIntent(200, 0, 100, 4).x, 1);
near(Math.hypot(...Object.values(clampMoveIntent(1, 1))), 1);
assert.deepEqual(clampMoveIntent(NaN, 1), { x: 0, y: 0 });
for (const strength of [0, 0.05, 0.25, 0.5, 1]) {
  const intent = quantizeMoveIntent(strength, 0);
  const packet = packInputFrame(1, 2, intent.y, intent.x, false, false, false);
  near(new DataView(packet.buffer).getInt8(14) / 127, intent.x);
}

const slot = { petalType: PETAL_IDS.battery, rarity: 6 };
const runtime = { ...slot, visualType: PetalSlotVisualType.Counter, copies: [
  { visual: 3, loading: false }, { visual: 2, loading: false }, { visual: 20, loading: true },
] };
assert.equal(getSlotCounter(slot, runtime, "primary"), 5);
assert.equal(getSlotCounter(slot, { ...runtime, banned: true }, "primary"), 0);
assert.equal(getSlotCounter(slot, runtime, "secondary"), 0);
assert.equal(getSlotCounter(slot, { ...runtime, rarity: 7 }, "primary"), undefined);
assert.equal(getSlotCounter({ petalType: PETAL_IDS.basic, rarity: 6 }, null, "primary"), null);
assert.equal(getSlotCounter(null, runtime, "primary"), null);

const lightning = { petalType: PETAL_IDS.lightning, rarity: 6 };
for (const kind of ["primary", "secondary"]) {
  assert.equal(getSlotCounter(lightning, null, kind), null, "Lightning has no pending/side count");
  assert.equal(getSlotCounter(lightning, { ...runtime, ...lightning }, kind), null,
    "legacy Lightning hit accumulation must not appear as a charge count");
  assert.equal(getSlotCounter(lightning, { ...runtime, ...lightning, visualType: PetalSlotVisualType.None }, kind), null);
}
const mimic = { petalType: PETAL_IDS.mimic, rarity: 6 };
assert.equal(getSlotCounter(mimic, { ...runtime, ...mimic }, "primary"), 5,
  "server-advertised counters such as Mimic copying Battery must still work");
for (let rarity = 0; rarity <= 18; rarity++) {
  const index = Math.max(0, Math.min(10, (rarity || 1) - 1));
  const svg = readFileSync(new URL(`../web/assets/petals/0_${index}.svg`, import.meta.url), "utf8");
  const fill = svg.match(/<path\b[^>]*\bfill="(#[a-f0-9]+)"/i)?.[1];
  assert.equal(getSlotCounterColor(rarity), fill, `rarity ${rarity} badge must match its card fill exactly`);
}
const css = readFileSync(new URL("../web/styles.css", import.meta.url), "utf8");
const badgeStyle = css.match(/\.slot-value\s*\{([^}]+)\}/)?.[1] || "";
assert.match(badgeStyle, /background:\s*var\(--slot-rarity-color,/);
assert.match(badgeStyle, /border:\s*0\s*;/);
assert.match(badgeStyle, /box-shadow:\s*none\s*;/);
const game = readFileSync(new URL("../web/src/game.js", import.meta.url), "utf8");
const slotButton = game.slice(game.indexOf("function makeSlotButton("), game.indexOf("function slotVisualPetalType("));
assert.match(slotButton, /setProperty\("--slot-rarity-color", getSlotCounterColor\(slot\.rarity\)\)/);
assert.match(slotButton, /liveVisual: kind === "primary"/);
assert.match(css, /\.slot:not\(\.empty\) \.petal-stack,\s*\.petal-flight \.petal-stack\s*\{[^}]*mask:\s*var\(--texture-slot-base\)/s);
assert.match(css, /\.slot-durability-overlays\s*\{[^}]*z-index:\s*3;[^}]*mask:\s*var\(--texture-slot-base\)/s);
assert.match(css, /left:\s*calc\(50% \+ var\(--live-offset-x/);
assert.match(css, /\.petal-live-hit-flash\s*\{[^}]*z-index:\s*0/s);

// Run the real UI updater too: testing only the math helper missed the caller
// adding the normal orbit back into the offset before passing it to the helper.
let liveIcons = true;
const makeIcon = flash => {
  const properties = new Map();
  return { dataset: { petalCopyIndex: "0", petalVisualType: String(PETAL_IDS.basic) },
    classList: { contains: name => flash && name === "petal-live-hit-flash" },
    style: { setProperty: (key, value) => properties.set(key, value),
      getPropertyValue: key => properties.get(key) || "" } };
};
const icon = makeIcon(false), flash = makeIcon(true);
const button = { clientWidth: 100, querySelectorAll: () => [flash, icon] };
const start = game.indexOf("function updateSlotLiveVisual(");
const end = game.indexOf("export function renderCraftPanel", start);
const uiContext = vm.createContext({ petalSlotMotionOffset, getClientConfigValue: () => liveIcons ? 1 : 0,
  state: { clientConfig: {} }, PETAL_IDS, PetalSlotVisualType, performance: { now: () => 1050 }, hurtFlashDuration: .14 });
vm.runInContext(game.slice(start, end), uiContext);
const update = copy => uiContext.updateSlotLiveVisual(button, { visualType: PetalSlotVisualType.None },
  [{ motionReceivedAt: 1000, ...copy }]);
update({ motionX: 180, motionY: 50, motionVx: 20, motionAy: 400 });
assert.equal(icon.style.getPropertyValue("--live-offset-x"), "0px");
assert.equal(icon.style.getPropertyValue("--live-offset-y"), "0px");
update({ motionX: 180, motionY: 50, motionVx: 20, ...collision });
near(parseFloat(icon.style.getPropertyValue("--live-offset-x")), predictedOffset.x);
near(parseFloat(icon.style.getPropertyValue("--live-offset-y")), predictedOffset.y);
assert.equal(flash.style.getPropertyValue("--live-offset-x"), icon.style.getPropertyValue("--live-offset-x"));
assert.equal(flash.style.getPropertyValue("--live-offset-y"), icon.style.getPropertyValue("--live-offset-y"));
liveIcons = false; update(collision);
assert.equal(icon.style.getPropertyValue("--live-offset-x"), "0px");

// A full snapshot with Counter followed by Angle/Size/None. Verifies every
// payload consumes exactly its bytes and leaves following fields aligned.
const bytes = [];
const u8 = value => bytes.push(value & 255);
const u16 = value => { u8(value); u8(value >>> 8); };
const u32 = value => { u16(value); u16(value >>> 16); };
u8(ServerType.Snapshot); u32(1); u32(0xffffffff); u32(1); u32(0);
u32(42); u32(64000); u16(1); u16(0);
const entityFormatOffset = bytes.length;
u8(0); u32(42); u32(1); u32(0); u8(1); u8(1); u32(640); u32(1280);
u16(36); u8(255); u8(0); u16(8); u16(0); u8(1); u32(0); u32(0); u8(0);
u8(4);
for (const [type, raw] of [[PetalSlotVisualType.Counter, 65535], [PetalSlotVisualType.Angle, 1000],
  [PetalSlotVisualType.Size, 65535], [PetalSlotVisualType.None, 0]]) {
  u8(PETAL_IDS.battery); u8(6); u8(type); u8(1); u8(0); u8(255);
  if (type !== PetalSlotVisualType.None) u16(raw);
  u16(64); u16(-32);
  u16(4); u16(-2); u16(8); u16(-4);
  u16(32); u16(-16); u16(2); u16(-4);
  u8(1);
  u16(65530);
}
u8(0); // states, format 0 has no hallucination trailer
const detachmentTailOffset = bytes.length;
for (let i = 0; i < 6; i++) u8(i); // weather and wind
const parsed = parseServerMessage(Uint8Array.from(bytes));
assert.ok(parsed?.entities?.length === 1, "counter snapshot must decode");
assert.deepEqual(parsed.entities[0].primarySlots.map(s => s.copies[0].visual), [65535, 1, 1, null]);
assert.equal(parsed.entities[0].primarySlots[0].copies[0].motionX, 2);
assert.equal(parsed.entities[0].primarySlots[0].copies[0].motionY, -1);
assert.equal(parsed.entities[0].primarySlots[0].copies[0].motionVx, 2);
assert.equal(parsed.entities[0].primarySlots[0].copies[0].motionAy, -16);
assert.equal(parsed.entities[0].primarySlots[0].copies[0].residualX, 1);
assert.equal(parsed.entities[0].primarySlots[0].copies[0].residualVy, -2);
assert.equal(parsed.entities[0].primarySlots[0].copies[0].hurtFlashMs, 10);
assert.equal(parsed.entities[0].primarySlots[0].copies[0].hurtFlashSequence, 65530);
assert.equal(parsed.entities[0].primarySlots[3].copies[0].motionX, 2);
assert.equal(parsed.windSpeed, 5);
for (const debt of [-2.75, 0, 8.25]) {
  const encodedDebt = new Uint8Array(4);
  new DataView(encodedDebt.buffer).setFloat32(0, debt, true);
  const tail = [2 | (debt ? 8 : 0), 153, 20, 0, ...(debt ? encodedDebt : [])];
  const packet = Uint8Array.from([...bytes.slice(0, detachmentTailOffset), ...tail, ...bytes.slice(detachmentTailOffset)]);
  packet[entityFormatOffset] |= 0x80;
  const restored = parseServerMessage(packet);
  assert.deepEqual(restored.entities[0].pallid,
    { plane: 0, phase: 1, detachment: .6, lockSeconds: 2, deferredDelta: debt });
  assert.equal(restored.windSpeed, 5, "optional detachment debt leaves weather aligned");
}
console.log("PASS analog input, slot counter semantics and wire decoding");
