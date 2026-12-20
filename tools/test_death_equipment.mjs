// Execute the real equipment renderer with native SVG files. Only the browser
// image-decoding boundary is mocked; no account or server connection is used.
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { freezeDeathPortrait, drawDeathPortrait, isPortraitEquipmentPetal } from '../web/src/death_portrait.js';
import { PETAL_IDS } from '../web/src/generated_ids.js';

const commands = [], layers = [], images = [], sources = [];
const ctx = new Proxy({ globalAlpha: 1 }, {
  get: (object, key) => key in object ? object[key] : (...args) => {
    for (const arg of args) if (typeof arg === 'number') assert.ok(Number.isFinite(arg));
    commands.push([key, ...args]);
  },
  set: (object, key, value) => { object[key] = value; commands.push([key, value]); return true; },
});
const canvas = { width: 0, height: 0, getContext: () => ctx };
const localContext = new Proxy({ getTransform: () => ({a:1,b:0,c:0,d:1,e:0,f:0}) }, {
  get: (object, key) => object[key] || (() => {}), set: (object, key, value) => (object[key] = value, true),
});
globalThis.Path2D = class { rect() {} addPath() {} };
globalThis.DOMMatrix = class {
  constructor(values = [1,0,0,1,0,0]) { [this.a,this.b,this.c,this.d,this.e,this.f] = values; }
  multiply() { return this; } inverse() { return this; }
};
globalThis.document = { baseURI: 'http://death.local/', getElementById: () => canvas,
  createElement: () => { const surface = { getContext: () => localContext }; images.push(surface); return surface; } };
globalThis.Image = class {
  constructor() { this.complete = false; this.naturalWidth = 0; images.push(this); }
  set src(value) {
    this._src = value; this.complete = true; this.naturalWidth = 110;
    queueMicrotask(() => this.onload?.());
  }
  get src() { return this._src; }
  async decode() {}
};
globalThis.fetch = async src => {
  const file = new URL(src, new URL('../web/', import.meta.url));
  assert.equal(file.protocol, 'file:', 'equipment is loaded from repository SVGs only');
  const svg = await readFile(file, 'utf8');
  assert.match(svg, /<svg\b/);
  sources.push(file.pathname);
  return { ok: true, text: async () => svg };
};
const { drawExpansionEquipment } = await import('../web/src/entity_presentation.js');

const types = ['cutter', 'pharaoh_crown', 'champion_crown', 'mecha_antennae', 'paranormal_goggles'];
for (const type of types) assert.equal(isPortraitEquipmentPetal(PETAL_IDS[type]), true, type);
for (const type of [PETAL_IDS.basic, PETAL_IDS.sawblade, PETAL_IDS.bandage, 0, -1, undefined]) {
  assert.equal(isPortraitEquipmentPetal(type), false, 'predicate is limited to the five extension body decorations');
}
const input = {
  flowerRadius: 25, attachments: {},
  petals: types.map(type => ({ petalType: PETAL_IDS[type], rarity: 8, x: 25, y: 35, angle: 0, radius: 19, alpha: 1 })),
  equipment: {
    primarySlots: types.map((type, index) => ({
      petalType: PETAL_IDS[type], rarity: index + 1, copies: [{ state: 0 }, { state: 1 }],
    })),
    timeSeconds: 12.375,
  },
};
const frozen = freezeDeathPortrait(input);
assert.equal(frozen.petals.length, 0, 'freezing also excludes duplicate orbital samples of body decorations');
assert.ok(Object.isFrozen(frozen.equipment) && Object.isFrozen(frozen.equipment.primarySlots));
for (const slot of frozen.equipment.primarySlots) {
  assert.ok(Object.isFrozen(slot) && Object.isFrozen(slot.copies) && Object.isFrozen(slot.copies[0]));
}
input.equipment.primarySlots[0].copies[0].state = 1;
input.equipment.primarySlots[1].petalType = PETAL_IDS.basic;
input.equipment.timeSeconds = 99;
assert.equal(frozen.equipment.primarySlots[0].copies[0].state, 0);
assert.equal(frozen.equipment.primarySlots[1].petalType, PETAL_IDS.pharaoh_crown);
assert.equal(frozen.equipment.timeSeconds, 12.375);

const summary = { portrait: structuredClone(frozen) };
const draw = (now, currentSummary = summary) => {
  commands.length = 0; layers.length = 0;
  drawDeathPortrait(canvas, currentSummary, now, {
    getImage: () => { throw new Error('equipment must not be reconstructed as orbital petals'); },
    drawEquipment: (context, snap, pos, radius, time, layer) => {
      layers.push({ snap, pos, radius, time, layer });
      commands.push(['equipment-begin', layer]);
      const start = commands.length;
      drawExpansionEquipment(context, snap, pos, radius, time, layer);
      assert.ok(!commands.slice(start).some(([op]) => ['fill', 'stroke', 'arc', 'lineTo'].includes(op)),
        'equipment draws native SVGs, never replacement geometry');
      commands.push(['equipment-end', layer]);
    },
  });
  assert.equal(commands.filter(([op]) => op === 'save').length, commands.filter(([op]) => op === 'restore').length);
  return commands.map(command => [...command]);
};

draw(0); // Prepare the same native SVG resources used by the live equipment renderer.
await Promise.all(images.map(image => image.visualReady));
assert.equal(images.length, 5);
assert.ok(images.every(image => image.visualState === 'ready'));
for (const type of types) {
  const file = ({pharaoh_crown:'crown',mecha_antennae:'antennae_red'})[type] || type;
  assert.ok(images.some(image => image.referenceSource?.endsWith('/' + file + '.svg')), type);
}

const first = draw(100);
assert.equal(first.filter(([op]) => op === 'drawImage').length, 5, 'all five extension decorations render');
assert.deepEqual(layers.map(({ layer, time }) => ({ layer, time })), [
  { layer: 'under', time: 12.375 }, { layer: 'over', time: 12.375 },
]);
assert.ok(layers.every(({ snap }) => Object.isFrozen(snap) && Object.isFrozen(snap.primarySlots)));
assert.ok(first.some(([op, angle]) => op === 'rotate' && angle === 12.375 * 2.8), 'Cutter uses the captured phase');
const underEnd = first.findIndex(([op, layer]) => op === 'equipment-end' && layer === 'under');
const overStart = first.findIndex(([op, layer]) => op === 'equipment-begin' && layer === 'over');
const body = first.findIndex(([op]) => op === 'arc');
assert.ok(underEnd < body && body < overStart, 'under/body/over ordering matches the world renderer');
assert.deepEqual(draw(60000), first, 'elapsed time cannot spin Cutter or change equipment');

summary.portrait.equipment.primarySlots[0].copies[0].state = 1;
summary.portrait.equipment.primarySlots[1].petalType = PETAL_IDS.basic;
summary.portrait.equipment.timeSeconds = 9876;
summary.slots = [{ petalType: PETAL_IDS.basic, rarity: 10 }];
summary.snapshot = { primarySlots: [] };
assert.deepEqual(draw(120000), first, 'later slot contents, copy state and clock cannot change the captured equipment');
summary.portrait.equipment = { primarySlots: [], timeSeconds: 0 };
assert.deepEqual(draw(130000), first, 'replacing equipment inside the same death event cannot restart it');

const inactive = structuredClone(frozen);
for (const slot of inactive.equipment.primarySlots) slot.copies = [{ state: 1 }, { state: 1 }];
assert.equal(draw(0, { portrait: inactive }).filter(([op]) => op === 'drawImage').length, 0,
  'fully inactive equipment stays invisible, exactly as in the last living frame');
const emptyCopies = structuredClone(frozen);
for (const slot of emptyCopies.equipment.primarySlots) slot.copies = [];
assert.equal(draw(0, { portrait: emptyCopies }).filter(([op]) => op === 'drawImage').length, 5,
  'empty-copy slots retain the native equipment visibility rule');

const next = structuredClone(frozen); next.equipment.timeSeconds = 23;
const nextFrame = draw(0, { portrait: next });
assert.ok(nextFrame.some(([op, angle]) => op === 'rotate' && angle === 23 * 2.8), 'a new death event captures a new phase');
assert.notDeepEqual(nextFrame, first);
draw(0, { slots: input.equipment.primarySlots, snapshot: { primarySlots: input.equipment.primarySlots } });
assert.equal(layers.length, 0, 'missing pre-death equipment never falls back to post-death slots');
assert.deepEqual(freezeDeathPortrait().equipment, { primarySlots: [], timeSeconds: 0 });
console.log('PASS frozen last-frame equipment slots/copy states/phase, five native SVG decorations, layer order and new-death reset');
