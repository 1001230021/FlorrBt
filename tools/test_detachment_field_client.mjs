import assert from "node:assert/strict";
import { createDetachmentFieldStore, detachmentEntityVisualValue, detachmentGroundVisualValue,
  detachmentVisualAnchor } from "../web/src/detachment_field.js";
import { parseServerMessage, ServerType } from "../web/src/protocol.js";

const WORLD = 74;
const GENERATION = "0000000100000002";
const CELL_SIZE = 64;
const RELATIVE_SCALE = 32767;
const approximately = (actual, expected, message) => assert(Math.abs(actual - expected) <= 1 / RELATIVE_SCALE, message);
const blankChunk = value => new Uint8Array(256).fill(value);
const chunk = (chunkX, chunkY, values) => ({ chunkX, chunkY, values });
const packet = ({ worldId = WORLD, worldGeneration = GENERATION, plane = 0, sequence,
  baseline, batchBegin, batchEnd, cellSize = CELL_SIZE, background = 128, chunks = [] }) => ({ worldId, worldGeneration,
  plane, sequence, cellSize, background, baseline, batchBegin, batchEnd, chunks });

function makeWireMessage({ worldId = WORLD, sequence = 7, plane = 0, flags = 7, chunkX = 0, chunkY = 0,
  cellSize = CELL_SIZE, background = 128, values = blankChunk(background) } = {}) {
  const count = values ? 1 : 0;
  const relative = (flags & 8) !== 0;
  const bytes = new Uint8Array(24 + count * (relative ? 516 : 260));
  const view = new DataView(bytes.buffer);
  bytes[0] = ServerType.DetachmentField;
  view.setUint32(1, worldId, true);
  view.setUint32(5, 2, true); // low half of the u64 generation key
  view.setUint32(9, 1, true); // high half
  bytes[13] = plane;
  view.setUint32(14, sequence, true);
  view.setUint16(18, cellSize, true);
  bytes[20] = background;
  bytes[21] = flags;
  view.setUint16(22, count, true);
  if (values) {
    view.setInt16(24, chunkX, true);
    view.setInt16(26, chunkY, true);
    if (relative) {
      for (let cell = 0; cell < values.length; cell++) view.setInt16(28 + cell * 2, values[cell], true);
    } else bytes.set(values, 28);
  }
  return bytes;
}

const parsed = parseServerMessage(makeWireMessage({ values: blankChunk(203), chunkX: -2, chunkY: 1 }));
assert.equal(parsed.type, ServerType.DetachmentField);
assert.equal(parsed.worldGeneration, GENERATION);
assert.deepEqual([parsed.cellSize, parsed.chunks[0].chunkX, parsed.chunks[0].chunkY], [CELL_SIZE, -2, 1]);
assert.equal(parsed.chunks[0].values.length, 256);
assert.equal(parsed.chunks[0].values[0], 203);
assert.equal(parseServerMessage(makeWireMessage()).type, ServerType.DetachmentField);
const worldZero = parseServerMessage(makeWireMessage({ worldId: 0, values: null }));
assert.equal(worldZero.type, ServerType.DetachmentField, "world id zero is valid for the main world");
assert.equal(worldZero.worldId, 0);
const malformed = makeWireMessage();
assert.equal(parseServerMessage(malformed.subarray(0, malformed.length - 1)).type, 0xff,
  "truncated chunks are rejected at the protocol boundary");
assert.equal(parseServerMessage(makeWireMessage({ flags: 0x80 })).type, 0xff,
  "unknown field flags are rejected");
assert.equal(parseServerMessage(makeWireMessage({ cellSize: 96 })).cellSize, 96,
  "the server may choose the startup-configured cell size");
assert.equal(parseServerMessage(makeWireMessage({ cellSize: 31 })).type, 0xff,
  "cell sizes below the server-supported stability limit are rejected");
assert.equal(parseServerMessage(makeWireMessage({ cellSize: 257 })).type, 0xff,
  "cell sizes above the supported limit are rejected");
const signedWireValues = new Int16Array(256);
signedWireValues[0] = -12345;
signedWireValues[1] = 23456;
const relativeWire = makeWireMessage({ flags: 15, values: signedWireValues });
const parsedRelative = parseServerMessage(relativeWire);
assert.equal(parsedRelative.type, ServerType.DetachmentField);
assert(parsedRelative.chunks[0].values instanceof Int16Array);
assert.deepEqual([...parsedRelative.chunks[0].values.slice(0, 2)], [-12345, 23456],
  "relative signed i16 concentrations decode without changing sign");
assert.equal(parseServerMessage(relativeWire.subarray(0, relativeWire.length - 1)).type, 0xff);
const invalidRelative = signedWireValues.slice();
invalidRelative[0] = -32768;
assert.equal(parseServerMessage(makeWireMessage({ flags: 15, values: invalidRelative })).type, 0xff);
assert.equal(parseServerMessage(makeWireMessage({ flags: 14, values: null })).type, ServerType.DetachmentField,
  "relative background-only deltas are valid atomic batches");

const changes = [];
const relativeField = createDetachmentFieldStore();
relativeField.setScope(WORLD, GENERATION);
const signedCells = new Int16Array(256);
signedCells[0] = Math.round(.2 * RELATIVE_SCALE);
signedCells[1] = Math.round(-.15 * RELATIVE_SCALE);
assert.equal(relativeField.accept(packet({ sequence: 1, baseline: true, batchBegin: true, batchEnd: true,
  background: 102, chunks: [chunk(0, 0, signedCells)] })), true);
approximately(relativeField.sample(32, 32), .6, "positive deviations are added to the world background");
approximately(relativeField.sample(96, 32), .25, "negative deviations reduce absolute concentration");
assert(relativeField.getVisibleChunks().values().next().value instanceof Int16Array,
  "client chunks retain signed relative concentrations");
assert.equal(relativeField.accept(packet({ sequence: 2, baseline: false, batchBegin: true, batchEnd: true,
  background: 153 })), true, "background-only deltas preserve stored deviations");
approximately(relativeField.sample(32, 32), .8);
approximately(relativeField.sample(96, 32), .45);
assert.equal(relativeField.sample(10000, 10000), .6, "implicit cells follow the new background");
assert.equal(relativeField.accept(packet({ sequence: 3, baseline: false, batchBegin: true, batchEnd: true,
  background: 255 })), true);
assert.equal(relativeField.sample(32, 32), 1, "positive relative concentrations clamp to the absolute upper bound");
assert.equal(relativeField.accept(packet({ sequence: 4, baseline: false, batchBegin: true, batchEnd: true,
  background: 255, chunks: [chunk(0, 0, new Int16Array(256))] })), true);
assert.equal(relativeField.getVisibleChunks().size, 0, "zero-deviation chunks are removed at every background");

const field = createDetachmentFieldStore({ requestDraw: () => changes.push("draw") });
field.setScope(WORLD, GENERATION);
assert.equal(field.isReady(0), false);
const zeroWorldField = createDetachmentFieldStore();
zeroWorldField.setScope(0, GENERATION);
assert.equal(zeroWorldField.accept({ worldId: 0, worldGeneration: GENERATION, plane: 0, sequence: 1,
  cellSize: CELL_SIZE, background: 64, baseline: true, batchBegin: true, batchEnd: true, chunks: [] }), true);
assert.equal(zeroWorldField.isReady(0), true, "empty baseline in world zero is accepted");
assert.equal(zeroWorldField.sample(32, 32, 0), 64 / 255);
const singleCell = blankChunk(128);
singleCell[0] = 255;
assert.equal(field.accept(packet({ sequence: 5, baseline: true, batchBegin: true, batchEnd: false,
  chunks: [chunk(0, 0, singleCell)] })), true);
assert.equal(field.isReady(0), false, "multi-packet baselines remain hidden until commit");
assert.equal(field.accept(packet({ sequence: 5, baseline: true, batchBegin: false, batchEnd: true })), true);
assert.equal(field.isReady(0), true);
assert.equal(field.sequence(0), 5);
approximately(field.sample(32, 32, 0), 1);
approximately(field.sample(32, 32, 1), 1, "legacy plane identifiers share one world concentration field");

const configuredSizeField = createDetachmentFieldStore();
configuredSizeField.setScope(WORLD, GENERATION);
assert.equal(configuredSizeField.accept(packet({ sequence: 1, baseline: true, batchBegin: true, batchEnd: true,
  cellSize: 96, background: 0, chunks: [chunk(0, 0, blankChunk(255))] })), true,
"a baseline configures the field cell size from the server");
assert.equal(configuredSizeField.cellSize(0), 96);
assert.equal(configuredSizeField.sample(48, 48, 0), 1);
assert.equal(configuredSizeField.accept(packet({ sequence: 2, baseline: false, batchBegin: true, batchEnd: true,
  cellSize: 64, background: 0, chunks: [] })), false, "deltas cannot silently change cell geometry");

// A neighboring implicit-background cell blends continuously with the active
// cell, including at the edge where sparse storage ends.
const edgeA = field.sample(63.9, 32, 0);
const edgeB = field.sample(64.1, 32, 0);
assert(Math.abs(edgeA - edgeB) < 0.01, "cell and empty-field boundaries interpolate smoothly");
assert(edgeA < 1 && edgeA > field.background(0), "bilinear sample fades out of the active cell");

const uniform = blankChunk(102);
assert.equal(field.accept(packet({ sequence: 6, baseline: true, batchBegin: true, batchEnd: true,
  background: 102, chunks: [chunk(0, 0, uniform)] })), true, "a new baseline can resync at any sequence");
assert.equal(field.getVisibleChunks(0).size, 0, "all-background chunks are elided");
assert.equal(field.sample(32, 32, 0), 102 / 255);
assert.equal(field.accept(packet({ sequence: 7, baseline: false, batchBegin: true, batchEnd: true,
  background: 102, chunks: [chunk(0, 0, blankChunk(255))] })), true);
assert.equal(field.sequence(0), 7);
approximately(field.sample(32, 32, 0), 1);
assert.equal(field.accept(packet({ sequence: 9, baseline: false, batchBegin: true, batchEnd: true,
  background: 102 })), false, "a delta gap invalidates the cache");
assert.equal(field.isReady(0), false);
assert.equal(field.baselinePending(0), true);

field.accept(packet({ sequence: 22, baseline: true, batchBegin: true, batchEnd: true,
  background: 102, chunks: [chunk(0, 0, blankChunk(102))] }));
const anchor = detachmentVisualAnchor(field, { x: 32, y: 32 }, 20, 0.2, 0);
assert.equal(anchor, .2, "rendering uses the observer's own concentration directly");
const entity = detachmentEntityVisualValue(field, { position: { x: 32, y: 32 }, observerPosition: { x: 32, y: 32 },
  ownerAnchor: anchor, entityDetachment: 0.3, plane: 0 });
assert.equal(entity.weight, 1);
assert.equal(entity.value, .25, "entity rendering averages the entity and observer concentration");

field.accept(packet({ sequence: 23, baseline: false, batchBegin: true, batchEnd: true,
  background: 102, chunks: [chunk(0, 0, blankChunk(255))] }));
const near = detachmentEntityVisualValue(field, { position: { x: 32, y: 32 }, observerPosition: { x: 32, y: 32 },
  ownerAnchor: anchor, entityDetachment: 0.3, plane: 0 });
const far = detachmentEntityVisualValue(field, { position: { x: 3000, y: 32 }, observerPosition: { x: 32, y: 32 },
  ownerAnchor: anchor, entityDetachment: 0.3, plane: 0 });
assert.equal(near.value, .25);
assert.equal(far.value, .25, "the same concentration formula applies regardless of observer distance");
const ground = detachmentGroundVisualValue(field, { position: { x: 32, y: 32 }, observerPosition: { x: 32, y: 32 },
  ownerAnchor: anchor, plane: 0 });
assert(ground.weight > 0 && ground.value !== ground.concentration,
  "terrain projection uses concentration and observer anchor without entity e");
approximately(ground.value, .6, "ground rendering averages local and observer concentration");

assert.equal(field.accept(packet({ worldGeneration: "0000000100000003", sequence: 24, baseline: false,
  batchBegin: true, batchEnd: true, background: 102 })), false, "stale world generations are rejected");
field.setScope(WORLD + 1, GENERATION);
assert.equal(field.isReady(0), false, "world changes clear both plane caches");
assert(changes.length >= 6);

let visualTime = 0;
const eased = createDetachmentFieldStore({ now: () => visualTime });
eased.setScope(WORLD, GENERATION);
eased.accept(packet({ sequence: 1, baseline: true, batchBegin: true, batchEnd: true,
  background: 0, chunks: [chunk(0, 0, new Int16Array(256))] }));
eased.accept(packet({ sequence: 2, baseline: false, batchBegin: true, batchEnd: true,
  background: 0, chunks: [chunk(0, 0, new Int16Array(256).fill(32767))] }));
assert.equal(eased.sample(32, 32), 1, "authoritative sampling accepts the new value immediately");
assert.equal(eased.sampleVisual(32, 32), 0, "the rendered field starts at its previous concentration");
visualTime = 90;
approximately(eased.sampleVisual(32, 32), .5, "the rendered field moves continuously between snapshots");
eased.accept(packet({ sequence: 3, baseline: false, batchBegin: true, batchEnd: true,
  background: 0, chunks: [chunk(0, 0, new Int16Array(256))] }));
approximately(eased.sampleVisual(32, 32), .5, "an interrupted field transition preserves its visible value");
visualTime = 180;
approximately(eased.sampleVisual(32, 32), .25);
visualTime = 270;
assert.equal(eased.sampleVisual(32, 32), 0);
assert.equal(eased.visualProgress(), 1);
eased.clear();
eased.setScope(WORLD + 1, GENERATION);
eased.accept(packet({ worldId: WORLD + 1, sequence: 1, baseline: true, batchBegin: true, batchEnd: true,
  background: 255 }));
assert.equal(eased.sampleVisual(32, 32), 1, "world changes discard the previous visual transition");
console.log("PASS detachment field signed-relative/legacy wire parsing, background-only updates, atomic sync, interpolation, and local visual math");
