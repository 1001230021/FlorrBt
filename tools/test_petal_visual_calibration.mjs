import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { PETAL_IDS } from '../web/src/generated_ids.js';
import { PETAL_NATIVE_BOXES } from '../web/src/native_petal_geometry.js';
import { clayStrokeGeometry, CLAY_REFERENCE_BORDER_RATIO, drawProceduralPetal } from '../web/src/procedural_petal_renderer.js';
import { CLAY_ART } from '../web/src/native_petal_geometry.js';
import { PETAL_ART_METRICS } from '../web/src/petal_centroid_data.js';
import { centroidPetalFrame } from '../web/src/petal_art_geometry.js';
import { MECHA_MISSILE_FRAME_COUNT, MECHA_MISSILE_THRUST_HZ,
  mechaMissileFrame, mechaMissileThrust } from '../web/src/mecha_missile_motion.js';
import { petalAssetFor, petalAssetInfo, petalVisualSizeScale, PETAL_VISUAL_SIZE_SCALE } from '../web/src/petal_asset_catalog.js';
import { drawDeathPortrait } from '../web/src/death_portrait.js';
import { deathPresentation } from '../web/src/death_presentation.js';

const targetSide = Math.max(...PETAL_NATIVE_BOXES.cutter.slice(2));
assert.equal(Math.max(...PETAL_NATIVE_BOXES.basic.slice(2)), 34.172342);
assert.equal(targetSide, 52);
assert.equal(petalVisualSizeScale(PETAL_IDS.basic), 1);
assert.equal(petalVisualSizeScale(PETAL_IDS.cutter), 1);
assert.equal(Object.keys(PETAL_VISUAL_SIZE_SCALE).length, 35);

const rows = Object.entries(PETAL_IDS).filter(([, id]) => id > 0).map(([key, id]) => {
  const asset = petalAssetFor(id, 1);
  const file = asset.split('/').at(-1).replace('.svg', '');
  const info = petalAssetInfo(id, 1);
  const box = PETAL_NATIVE_BOXES[file] || info?.viewBox?.split(/\s+/).map(Number) || [];
  const side = box.length >= 4 ? Math.max(box[2], box[3]) : 0;
  const scale = petalVisualSizeScale(id);
  assert(scale > 0 && scale <= 1, `${key}: invalid visual scale ${scale}`);
  assert.ok(side * scale <= targetSide + .02, `${key}: exceeds Cutter size baseline`);
  return { key, side, scale, visibleSide: side * scale };
});
assert.equal(rows.length, 131);
assert.ok(new Set(rows.filter(row => row.scale < 1).map(row => Math.round(row.visibleSide))).size > 5,
  'manual calibrations preserve different body sizes instead of one bounding-box cap');

assert.equal(CLAY_ART.length, 2);
assert.deepEqual(CLAY_ART.map(path => path.fill), ['rgb(184, 130, 112)', 'rgb(149, 105, 91)']);
assert.deepEqual(clayStrokeGeometry(123).paths, CLAY_ART);
assert.ok(CLAY_REFERENCE_BORDER_RATIO > .09 && CLAY_REFERENCE_BORDER_RATIO < .11);
assert.ok(PETAL_ART_METRICS.pincer.centroid[0] > PETAL_ART_METRICS.pincer.bounds[0] + PETAL_ART_METRICS.pincer.bounds[2]/2,
  'asymmetric pincer is centered on area centroid, not bounding-box center');
const pincerFrame=centroidPetalFrame('./assets/petals/pincer.svg',[43.186561,35.443761,30.026815,30.026815]);
assert.ok(Math.abs(pincerFrame[0]+pincerFrame[2]/2-PETAL_ART_METRICS.pincer.centroid[0])<1e-8);
assert.equal(mechaMissileFrame(0),mechaMissileFrame(1/MECHA_MISSILE_THRUST_HZ));
assert.notEqual(mechaMissileThrust(0).length,mechaMissileThrust(MECHA_MISSILE_FRAME_COUNT/2).length);
const calls = [];
const ctx = new Proxy({}, {
  get: (object, key) => key in object ? object[key] : (...args) => calls.push([key, ...args]),
  set: (object, key, value) => { object[key] = value; calls.push([key, value]); return true; },
});
globalThis.Path2D = class { constructor(path) { this.path=path; } };
assert.equal(drawProceduralPetal(ctx, PETAL_IDS.clay, 1, { pos: {x:0,y:0}, radius:20 }), true);
assert.equal(calls.filter(([op]) => op === 'fill' && op !== 'fillStyle').length, 2);
assert.ok(calls.some(([key, value]) => key === 'fillStyle' && value === CLAY_ART[0].fill));
assert.ok(calls.some(([key, value]) => key === 'fillStyle' && value === CLAY_ART[1].fill));

// Card art must keep its source-frame body size, not normalize every body to 54.
calls.length = 0;
drawProceduralPetal(ctx, PETAL_IDS.clay, 1, { radius: 27, card: true });
assert.ok(calls.some(([op, x, y]) => op === 'scale' &&
  Math.abs(x - 2/PETAL_NATIVE_BOXES.clay[2]) < 1e-8 && x === y));
delete globalThis.Path2D;

// Domino bypasses the normalized procedural branch, but still needs exactly
// one world calibration. A portrait's normalized radius is already calibrated.
globalThis.Path2D = class { constructor() {} };
try {
  calls.length = 0;
  drawProceduralPetal(ctx, PETAL_IDS.domino, 1, { radius: 20 });
  const expected = 20 * 4 / 110 * petalVisualSizeScale(PETAL_IDS.domino);
  assert.ok(calls.some(([op, x, y]) => op === 'scale' && Math.abs(x - expected) < 1e-8 && x === y));
  calls.length = 0;
  drawProceduralPetal(ctx, PETAL_IDS.domino, 1, { radius: 20, normalizedRadius: true });
  assert.ok(calls.some(([op, x]) => op === 'scale' && Math.abs(x - 40 / PETAL_NATIVE_BOXES.domino[2]) < 1e-8));
} finally { delete globalThis.Path2D; }

// A frozen world radius must not be multiplied by the per-type scale again.
const portraitCtx = new Proxy({}, { get: (_, key) => (...args) => calls.push([key, ...args]), set: () => true });
const portraitImage = { complete: true, naturalWidth: 110 };
calls.length = 0;
drawDeathPortrait({ width: 0, height: 0, getContext: () => portraitCtx }, {
  portrait: { flowerRadius: deathPresentation.flowerRadius,
    petals: [{ petalType: PETAL_IDS.magnet, rarity: 1, x: 0, y: 0, angle: 0, radius: 10 }] },
}, 0, { getImage: () => portraitImage });
assert.ok(calls.some(([op, img, x, y, w, h]) => op === 'drawImage' &&
  img === portraitImage && x === -10 && y === -10 && w === 20 && h === 20));

const game = readFileSync(new URL('../web/src/game.js', import.meta.url), 'utf8');
assert.match(game, /function petalCardIconImage[^]*?return proceduralPetalImage\(petalType, rarity\)/,
  'dropped Canvas cards use the same procedural art as DOM slots');

console.log(`PASS ${rows.length} petal size calibrations (Basic 34.17, Cutter 52), rounded octagonal Clay`);
