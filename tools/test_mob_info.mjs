import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { createMobInfoClient, mobStatKeys } from '../web/src/mob_info_client.js';
import { renderMobStats } from '../web/src/mob_info_view.js';
import { packMobInfoRequest, parseServerMessage, ServerType } from '../web/src/protocol.js';
import { createMockDOM } from './mock_virtual_dom.mjs';

const bytes = packMobInfoRequest(0x89abcdef, 0x1234, 10);
assert.deepEqual([...bytes], [0xf6, 0xef, 0xcd, 0xab, 0x89, 0x34, 0x12, 10]);
assert.equal(packMobInfoRequest(1, 65536, 1), null);
const stats = Object.fromEntries(mobStatKeys.map(key => [key, 1]));
Object.assign(stats, { health: 35, healthMax: 52.5, radius: 20, radiusMax: 30, turnSpeed: Math.PI, segments: 9 });
const response = (requestId, mobType = 1, rarity = 1) => ({ schema: 1, requestId, mobType, rarity, available: true, stats });
const payload = new TextEncoder().encode(JSON.stringify(response(1)));
const packet = new Uint8Array(3 + payload.length); packet[0] = ServerType.MobInfo;
new DataView(packet.buffer).setUint16(1, payload.length, true); packet.set(payload, 3);
assert.deepEqual(parseServerMessage(packet).data, response(1));
assert.notEqual(parseServerMessage(packet.subarray(0, packet.length - 1))?.type, ServerType.MobInfo);

let time = 0, serial = 0, notifications = 0;
const timers = new Map(), sent = [];
const advance = delta => {
  time += delta;
  for (const [id, timer] of [...timers]) if (timer.at <= time) { timers.delete(id); timer.fn(); }
};
const client = createMobInfoClient({ send: bytes => { sent.push(bytes); return true; }, now: () => time,
  setTimer: (fn, ms) => { timers.set(++serial, { fn, at: time + ms }); return serial; }, clearTimer: id => timers.delete(id) });
client.subscribe(() => ++notifications);
client.select(1, 1); client.select(2, 1); advance(80);
assert.equal(sent.length, 1, 'rapid hover sends only the final selection');
assert.equal(new DataView(sent.at(-1).buffer).getUint16(5, true), 2);
assert(!client.accept(response(1, 1)), 'late or mismatched responses cannot change the current card');
assert(client.accept(response(1, 2))); assert.equal(client.get(2, 1).status, 'ready');
assert.equal(notifications, 1);
client.select(2, 1); advance(80); assert.equal(sent.length, 1, 'fresh cached cards do not send requests');
client.select(3, 1); advance(80); advance(2500); assert.equal(sent.length, 3, 'timeout retries once');
advance(2500); assert.equal(client.get(3, 1).status, 'unavailable'); assert.equal(timers.size, 0);
client.select(4, 1); client.clearSelection(); advance(80); assert.equal(sent.length, 3, 'closed tooltip cancels deferred work');
client.reset(); assert.equal(client.get(2, 1).status, 'loading');
client.select(2, 1); advance(80); assert(!client.accept(response(1, 2)), 'connection reset rejects previous responses');
const id = new DataView(sent.at(-1).buffer).getUint32(1, true);
assert(client.accept({ ...response(id, 2), available: false, reason: 'busy' }));
advance(200); const retryId = new DataView(sent.at(-1).buffer).getUint32(1, true);
assert(client.accept(response(retryId, 2)));
advance(30001); client.select(2, 1); advance(80); assert.equal(sent.length, 6, 'expired stats are refreshed');
assert(!client.accept({ ...response(6, 2), stats: { ...stats, health: NaN } }));
assert.equal(client.get(2, 1).status, 'unavailable');

const env = createMockDOM(), container = env.element();
const zh = JSON.parse(readFileSync(new URL('../web/locales/zh-Hans.json', import.meta.url))).codex.stats;
const translate = key => zh[key.replace('codex.stats.', '')] || key;
renderMobStats(container, { status: 'ready', stats }, translate, env.document);
const rows = container.children.filter(row => row.className === 'petal-info-row');
assert.equal(rows[0].children[0].textContent, '生命值');
assert.equal(rows[0].children[1].textContent, '35–52.5');
assert.equal(rows.find(row => row.children[0].textContent === '转向速度').children[1].textContent, '180 °/秒');
assert.equal(container.children.at(-1).textContent, zh.randomSize);
renderMobStats(container, { status: 'loading' }, translate, env.document);
assert.equal(container.children[0].textContent, zh.loading);
for (const locale of ['en', 'zh-Hans', 'zh-Hant']) {
  const entries = JSON.parse(readFileSync(new URL(`../web/locales/${locale}.json`, import.meta.url))).codex.stats;
  assert(entries.health && !entries.health.includes('?'));
}
console.log('PASS mob info protocol, deferred requests, timeout/retry, stale response rejection, TTL, reset and localized stat rows');
