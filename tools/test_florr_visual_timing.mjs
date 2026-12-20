import assert from 'node:assert/strict';
import { recordHitFlash, sampleHitFlash } from '../web/src/hit_flash.js';
import { sampleSnapshotRadius, stepSnapshotRadius, syncEntityRenderToSnapshot } from '../web/src/snapshot_pose.js';
import { deathOverlayPose } from '../web/src/death_presentation.js';

const near = (a, b) => assert.ok(Math.abs(a - b) < 1e-7, `${a} != ${b}`);
const entity = {};
recordHitFlash(entity, 1);
assert.equal(sampleHitFlash(entity, 1).color, '#ffffff');
assert.equal(sampleHitFlash(entity, 1.01).color, '#ffffff');
assert.equal(sampleHitFlash(entity, 1.02).color, '#ff0000');
near(sampleHitFlash(entity, 1.075).alpha, 0.5);
near(sampleHitFlash(entity, 1.151).alpha, 0);
recordHitFlash(entity, 1.08);
const overlap = sampleHitFlash(entity, 1.085);
assert.ok(overlap.alpha > 0.98 && overlap.white > 0.9, 'a second hit flashes white during an existing red tail');
near((1 - overlap.red) * (1 - overlap.white), 1 - overlap.alpha);
recordHitFlash(entity, 1.09, true);
assert.equal(entity.hitFlashes.length, 2, 'snapshot fallback does not duplicate an explicit hit');
recordHitFlash(entity, 2, true);
assert.deepEqual(entity.hitFlashes, [2], 'a later health drop starts its own flash and retires old events');
for (let n = 0; n < 100; n++) recordHitFlash(entity, 2 + n * 0.001);
assert.ok(entity.hitFlashes.length <= 16, 'dense combat has a bounded presentation history');

for (const fps of [30, 60, 120]) {
  const old = Object.freeze({ radius: 25, pos: Object.freeze({x:0,y:0}) });
  const snapshot = Object.freeze({ radius: 50, pos: old.pos });
  const body = { snapshot, renderRadius: 25 };
  sampleSnapshotRadius(body, snapshot, old);
  stepSnapshotRadius(body, 0.06);
  near(body.renderRadius, 37.5);
  sampleSnapshotRadius(body, {radius: 20}, snapshot);
  body.snapshot = Object.freeze({radius:20, pos:old.pos});
  stepSnapshotRadius(body, 0);
  near(body.renderRadius, 37.5);
  for (let frame = 0; frame < fps; frame++) stepSnapshotRadius(body, 1 / fps);
  near(body.renderRadius, 20);
  assert.equal(snapshot.radius, 50, 'visual interpolation never edits authoritative geometry');
  syncEntityRenderToSnapshot(body, {radius: 80, pos:{x:3000,y:0}});
  near(body.renderRadius, 80);
  assert.equal(body.radiusMotion, null, 'a teleport cancels an obsolete size transition');
}

const initial = deathOverlayPose(0, 900);
near(initial.offset, -48); near(initial.shade, 0); near(initial.opacity, 0);
const moving = deathOverlayPose(150, 900);
assert.ok(moving.offset < 0 && moving.offset > -48);
assert.ok(moving.shade > 0 && moving.shade < .25 && moving.opacity > 0 && moving.opacity < 1);
const settled = {offset:0, shade:0.25, opacity:1};
assert.deepEqual(deathOverlayPose(450, 900), settled);
assert.deepEqual(deathOverlayPose(0, 900, true), settled);
console.log('PASS original white/red hit phases, overlapping hits, bounded history, continuous 120ms radius changes, death slide and reduced motion');
