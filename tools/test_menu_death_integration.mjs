// Full, unmodified index.html/game.js integration in an isolated real Edge process.
// Run: node tools/test_menu_death_integration.mjs
// Only this test and build/render-qa/menu-death-integration artifacts are written.
// All HTTP is fulfilled locally, every WebSocket is fake, no server/account is used.
import assert from 'node:assert/strict';
import { readFile, readdir, mkdir, writeFile } from 'node:fs/promises';
import { resolve, relative, extname, sep } from 'node:path';
import { fileURLToPath } from 'node:url';
import { createHash } from 'node:crypto';
import { setTimeout as delay } from 'node:timers/promises';
import { chromium } from '../build/render-qa/node_modules/playwright-core/index.mjs';
import { PETAL_IDS, MOB_IDS } from '../web/src/generated_ids.js';

const webRoot = fileURLToPath(new URL('../web/', import.meta.url));
const output = fileURLToPath(new URL('../build/render-qa/menu-death-integration/', import.meta.url));
const origin = 'http://menu-death.integration.invalid';
const account = 'integration_fixture_only';
const sandboxScope = 'sandbox:temporary:menu-death';
const hash = value => createHash('sha256').update(value).digest('hex');
await mkdir(output, { recursive: true });
// Snapshot source bytes before launching: parallel production edits cannot mix modules in one run.
const sources = new Map();
async function snapshotSources(directory) {
  for (const entry of await readdir(directory, { withFileTypes: true })) {
    const path = resolve(directory, entry.name);
    if (entry.isDirectory()) await snapshotSources(path);
    else if (/\.(?:js|css|html|json)$/.test(path)) sources.set(path, await readFile(path));
  }
}
await snapshotSources(webRoot);

class Packet {
  parts = [];
  number(method, size, value) { const b = Buffer.alloc(size); b[method](value); this.parts.push(b); return this; }
  u8(v) { return this.number('writeUInt8', 1, v); }
  u16(v) { return this.number('writeUInt16LE', 2, v); }
  u32(v) { return this.number('writeUInt32LE', 4, v); }
  u64(v) { return this.number('writeBigUInt64LE', 8, BigInt(v)); }
  i16(v) { return this.number('writeInt16LE', 2, Math.round(v)); }
  i32(v) { return this.number('writeInt32LE', 4, Math.round(v)); }
  f32(v) { return this.number('writeFloatLE', 4, v); }
  raw(v) { this.parts.push(Buffer.from(v)); return this; }
  string(v) { const b = Buffer.from(v); return this.u8(b.length).raw(b); }
  bytes() { return Buffer.concat(this.parts); }
}
const authResult = (code, message = 'Fixture response') => new Packet().u8(2).u8(code).string(message).u8(0).u8(0).bytes();
const slot = (petalType, rarity = 3) => ({ petalType, rarity });
const empty = () => slot(0, 0);
const primary = [slot(PETAL_IDS.basic), slot(PETAL_IDS.rose), slot(PETAL_IDS.pearl), empty(), empty()];
const secondary = Array.from({ length: 5 }, empty);
const items = [slot(PETAL_IDS.leaf, 7), slot(PETAL_IDS.basic), slot(PETAL_IDS.rose), slot(PETAL_IDS.pearl)].map(s => ({ ...s, count: 12 }));
function welcome(owner = 101, generation = 11) {
  return new Packet().u8(0).u32(7).u64(31).u32(owner).u8(30).u32(4).u64(generation).string('').u8(0).bytes();
}
function ownerState(a = primary, b = secondary) {
  const p = new Packet().u8(0x10).u8(45).u8(0).u8(a.length).u8(b.length).u16(3000);
  for (const s of [...a, ...b]) p.u8(s.petalType).u8(s.rarity);
  return p.u16(5).u8(0).bytes();
}
function inventory(scope = account, revision = 1, request = 0, actor = '', list = items) {
  const p = new Packet().u8(0x11).u16(list.length);
  for (const s of list) p.u8(s.petalType).u8(s.rarity).u32(s.count);
  return p.u64(revision).u64(request).u8(Buffer.byteLength(scope)).u8(Buffer.byteLength(actor)).raw(scope).raw(actor).bytes();
}
function features(revision = 1, owner = 101, ownerGeneration = 21, worldGeneration = 11) {
  const data = Buffer.from(JSON.stringify({ schema: 1, revision, session: '31', world: 4,
    worldGeneration: String(worldGeneration), owner, ownerGeneration: String(ownerGeneration),
    features: ['inventory', 'talent', 'craft'].map((key, order) => ({ key, access: 3, surfaces: 1, order,
      visible: true, interaction: 0, badge: false, title: key, icon: key })) }));
  return new Packet().u8(0x20).u16(data.length).raw(data).bytes();
}
function entity(p, e) {
  p.u8(3).u32(e.id).u64(e.generation ?? 21).u8(e.type).u8(1).i32(e.x * 64).i32(e.y * 64)
    .u16(e.radius ?? 4).u8(e.dead ? 0 : 255).u8(0).u16(e.flags || 0).i16((e.angle || 0) * 1000).u8(e.rarity || 3);
  if (e.flags & 8) p.f32(100).f32(100);
  p.string(e.name || '').u8((e.slots || []).length);
  for (const s of e.slots || []) {
    p.u8(s.petalType).u8(s.rarity).u8(0).u8(s.petalType ? 1 : 0);
    if (s.petalType) p.u8(0).u8(255);
  }
  p.u8(0).u8(0);
}
function snapshot(id, { dead = false, slots = primary, owner = 101, generation = 21,
    x = 400, y = 300, petals = true, moved = false } = {}) {
  const entities = [{ id: owner, generation, type: MOB_IDS.player_flower, flags: 8 | (dead ? 4 : 0),
    x, y, radius: 25, slots, name: account, dead }];
  if (petals) entities.push(
    { id: 201, type: 100 + PETAL_IDS.basic, flags: 1 << 11, x: x - (moved ? 22 : 65), y: y - 40, angle: 0.3 },
    { id: 202, type: 100 + PETAL_IDS.rose, flags: 1 << 11, x: x + 55, y: y + (moved ? 12 : 35), angle: -0.4 },
    // Same team but no owner bit: must not appear in the owner's portrait.
    { id: 203, type: 100 + PETAL_IDS.pearl, flags: 0, x: x + 35, y: y - 55, angle: 0.7 });
  const p = new Packet().u8(1).u32(id).u32(0xffffffff).u64(id * 3).u32(owner).i32(600 * 64).u16(entities.length).u16(0);
  for (const e of entities) entity(p, e);
  return p.raw([255, 0, 0, 0, 0, 0]).bytes();
}
function economyResult(request, revision, scope = account) {
  return new Packet().u8(0x1e).u8(3).u8(0).u8(1).u64(request).u64(revision).string(scope)
    .u8(1).u8(0).u8(0).u32(0).u16(0).bytes();
}
function frame(...payloads) {
  return Array.from(Buffer.concat(payloads.map(bytes => new Packet().u16(bytes.length).raw(bytes).bytes())));
}
function decodeLoadout(bytes) {
  const b = Buffer.from(bytes);
  assert.equal(b[0], 0xfa); assert.equal(b[1], 3);
  let at = 20 + b[2] + b[3];
  const a = b[at++], c = b[at++];
  const slots = Array.from({ length: a + c }, () => slot(b[at++], b[at++]));
  return { request: String(b.readBigUInt64LE(4)), primary: slots.slice(0, a), secondary: slots.slice(a) };
}

function installFixture() {
  const f = window.__integration = { sockets: [], sent: [], errors: [], portraitCalls: [], portraitFrames: 0, worldDraws: 0 };
  addEventListener('unhandledrejection', event => f.errors.push(String(event.reason?.stack || event.reason)));
  class FakeWebSocket extends EventTarget {
    static CONNECTING = 0; static OPEN = 1; static CLOSING = 2; static CLOSED = 3;
    CONNECTING = 0; OPEN = 1; CLOSING = 2; CLOSED = 3;
    readyState = 0; bufferedAmount = 0; binaryType = 'blob'; closeCalls = 0;
    constructor(url) {
      super();
      if (url !== 'ws://menu-death.integration.invalid/fixture') throw new Error('Non-fixture WebSocket blocked: ' + url);
      this.url = url; this.index = f.sockets.length; f.sockets.push(this);
      setTimeout(() => { this.readyState = 1; this.dispatchEvent(new Event('open')); }, 0);
    }
    send(data) {
      if (this.readyState !== 1) throw new Error('Fixture socket is not open');
      const bytes = data instanceof ArrayBuffer ? new Uint8Array(data) : new Uint8Array(data.buffer, data.byteOffset, data.byteLength);
      f.sent.push({ socket: this.index, bytes: Array.from(bytes), time: performance.now() });
    }
    close() { this.closeCalls++; this.readyState = 3; this.dispatchEvent(new Event('close')); }
    receive(bytes) { this.dispatchEvent(new MessageEvent('message', { data: new Uint8Array(bytes).buffer })); }
  }
  window.WebSocket = FakeWebSocket;
  f.deliver = bytes => { if (f.sockets.length !== 1) throw new Error('Expected exactly one isolated fake socket'); f.sockets[0].receive(bytes); };
  f.frames = async (count = 3) => { for (let i = 0; i < count; i++) await new Promise(requestAnimationFrame); };
  // Observe real drawing calls without replacing modules or changing their behavior.
  const clear = CanvasRenderingContext2D.prototype.clearRect, draw = CanvasRenderingContext2D.prototype.drawImage;
  CanvasRenderingContext2D.prototype.clearRect = function (...args) {
    if (this.canvas.id === 'deathPortrait') { f.portraitCalls = []; f.portraitFrames++; }
    return clear.apply(this, args);
  };
  CanvasRenderingContext2D.prototype.drawImage = function (image, ...args) {
    if (this.canvas.id === 'game') f.worldDraws++;
    if (this.canvas.id === 'deathPortrait') {
      const m = this.getTransform();
      f.portraitCalls.push({ matrix: [m.a, m.b, m.c, m.d, m.e, m.f], args, alpha: this.globalAlpha });
    }
    return draw.call(this, image, ...args);
  };
}

const report = { started: new Date().toISOString(), browser: '', sourceSha256: hash(sources.get(resolve(webRoot, 'src/game.js'))),
  isolation: 'New headless Edge, nonpersistent contexts, local-only routes, fake WebSocket before module load',
  limitations: ['Server CP persistence is not asserted by this client fixture; same socket/session and EnterGame protocol are asserted.'], suites: [] };
const browser = await chromium.launch({ headless: true,
  executablePath: process.env.FLORRBT_BROWSER_EXECUTABLE || 'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe' });
report.browser = await browser.version();

async function suite(viewport) {
  const name = `${viewport.width}x${viewport.height}`;
  const result = { name, checks: [], errors: [], consoleErrors: [], missing: [], blocked: [], screenshots: [] };
  report.suites.push(result);
  const context = await browser.newContext({ viewport, isMobile: true, hasTouch: true, deviceScaleFactor: 1,
    locale: 'en-US', serviceWorkers: 'block' });
  const page = await context.newPage();
  page.setDefaultTimeout(10000);
  page.on('pageerror', error => result.errors.push(String(error.stack || error)));
  page.on('console', message => { if (message.type() === 'error') result.consoleErrors.push(message.text()); });
  await page.route('**/*', async route => {
    const url = new URL(route.request().url());
    if (url.origin !== origin) { result.blocked.push(url.href); return route.abort(); }
    const path = resolve(webRoot, '.' + decodeURIComponent(url.pathname === '/' ? '/index.html' : url.pathname));
    if (!path.startsWith(webRoot.endsWith(sep) ? webRoot : webRoot + sep)) return route.abort();
    try {
      const body = sources.get(path) ?? await readFile(path);
      const contentType = ({ '.html': 'text/html; charset=utf-8', '.js': 'application/javascript; charset=utf-8',
        '.css': 'text/css', '.json': 'application/json', '.svg': 'image/svg+xml', '.ttf': 'font/ttf',
        '.png': 'image/png', '.mp3': 'audio/mpeg', '.tmj': 'application/json', '.tsj': 'application/json' })[extname(path)] || 'application/octet-stream';
      return route.fulfill({ body, contentType });
    } catch { result.missing.push(url.pathname); return route.fulfill({ status: 404, body: 'Missing fixture resource' }); }
  });
  await page.addInitScript(installFixture);
  const deliver = (...packets) => page.evaluate(bytes => __integration.deliver(bytes), frame(...packets));
  const frames = (n = 5) => page.evaluate(n => __integration.frames(n), n);
  const state = () => page.evaluate(() => {
    const s = __integration.state;
    return { authenticated: s.authenticated, accountSession: s.accountSession, connected: s.connected, accountName: s.accountName,
      inventoryLoaded: s.inventoryLoaded, inventoryScope: s.inventoryScope, ownerStateLoaded: s.ownerStateLoaded,
      entities: s.entities.size, owner: s.ownerEntityId, primary: s.ownerSlots, secondary: s.secondarySlots,
      drag: !!s.drag, active: !!s.drag?.active, backpack: s.backpackOpen, dead: s.wasOwnerDead,
      closed: s.deathOverlayClosed, sameSocket: s.ws === __integration.sockets[0], sockets: __integration.sockets.length,
      closes: __integration.sockets.reduce((n, ws) => n + ws.closeCalls, 0) };
  });
  const sent = () => page.evaluate(() => __integration.sent.map(entry => entry.bytes));
  const authModes = async () => (await sent()).filter(b => b[0] === 0xf0).map(b => b[1]);
  const check = label => { result.checks.push(label); console.log(`PASS ${name} ${label}`); };
  const shot = async label => {
    const file = `${name}-${label}.png`; await page.screenshot({ path: resolve(output, file) }); result.screenshots.push(file);
  };
  const until = fn => page.waitForFunction(fn, undefined, { timeout: 10000 });
  const portrait = () => page.evaluate(() => ({ png: document.querySelector('#deathPortrait').toDataURL(),
    calls: __integration.portraitCalls, frames: __integration.portraitFrames }));
  async function stablePortrait() {
    let previous = '', same = 0;
    for (let i = 0; i < 80; i++) {
      await frames(3); const value = await portrait();
      same = value.png === previous && value.calls.length === 2 ? same + 1 : 0;
      if (same >= 4) return value;
      previous = value.png;
    }
    throw new Error('Death portrait never settled to two actual owned petal copies: ' + JSON.stringify((await portrait()).calls));
  }
  async function enterWorld(id = 1, options = {}) {
    await deliver(authResult(1), welcome(options.owner, options.worldGeneration), ownerState(), inventory(), snapshot(id, options));
    await until(() => __integration.state.authenticated && __integration.state.entities.has(__integration.state.ownerEntityId));
    await deliver(features(id, options.owner, options.generation, options.worldGeneration));
    await page.locator('#authPanel').waitFor({ state: 'hidden' });
    await page.locator('#returnMenuBtn').waitFor({ state: 'visible' }); await frames(12);
  }
  let cdp;
  async function touch(type, point) {
    return cdp.send('Input.dispatchTouchEvent', { type, touchPoints: type === 'touchEnd' || type === 'touchCancel' ? [] :
      [{ x: point.x, y: point.y, id: 1, radiusX: 4, radiusY: 4 }] });
  }
  const center = async selector => { const b = await page.locator(selector).first().boundingBox(); assert(b, selector); return { x: b.x + b.width / 2, y: b.y + b.height / 2 }; };
  async function holdInventory() {
    await page.locator('#quickBackpackBtn').click();
    await page.locator('#inventoryList .inventory-item').first().waitFor({ state: 'visible' });
    await delay(280);
    const point = await center('#inventoryList .inventory-item');
    await touch('touchStart', point);
    await until(() => !!__integration.state.drag?.active);
    return point;
  }
  try {
    await page.goto(origin + '/', { waitUntil: 'load' });
    await until(() => document.documentElement.dataset.clientReady === 'true');
    await page.locator('#loadingScreen').waitFor({ state: 'hidden' });
    await page.evaluate(async () => { __integration.state = (await import('/src/app_context.js')).state; });
    assert.deepEqual(result.errors, []); check('unmodified complete game.js boots without ReferenceError');
    await page.locator('#wsUrl').fill('ws://menu-death.integration.invalid/fixture');
    await page.locator('#account').fill(account); await page.locator('#password').fill('fixture-password');
    await page.locator('#connectBtn').click();
    await until(() => __integration.sent.some(e => e.bytes[0] === 0xf0));
    assert.deepEqual(await authModes(), [5]);
    await deliver(authResult(1), inventory(sandboxScope));
    await page.locator('#startGameBtn').waitFor({ state: 'visible' });
    assert.equal((await state()).inventoryScope, sandboxScope);
    check('logged-in menu accepts non-account sandbox inventory scope');
    await shot('signed-in-menu');
    await page.locator('#startGameBtn').click(); assert.deepEqual(await authModes(), [5, 7]);
    await enterWorld();
    cdp = await context.newCDPSession(page);

    // Native touch -> inventory beginDrag -> window move/finish -> game performDrop -> loadout bytes.
    const from = await holdInventory();
    const drag = await page.evaluate(() => { const d = __integration.state.drag; return { item: d.item,
      captured: d.element.hasPointerCapture(d.pointerId), opacity: getComputedStyle(d.element).opacity,
      sourceConnected: d.element.isConnected, source: d.source }; });
    assert.equal(drag.captured, true); assert.equal(drag.opacity, '1'); assert.equal(drag.sourceConnected, true);
    assert.equal(drag.source, 'inventory'); assert.equal((await state()).backpack, true);
    await shot('touch-long-press');
    const to = await center('#primarySlots .slot');
    await touch('touchMove', { x: from.x + 2, y: from.y - 18 });
    await touch('touchMove', to); await touch('touchEnd');
    await until(() => __integration.sent.some(e => e.bytes[0] === 0xfa));
    const requestBytes = (await sent()).filter(b => b[0] === 0xfa);
    assert.equal(requestBytes.length, 1, 'drop sends exactly one loadout, no synthetic-click duplicate');
    const loadout = decodeLoadout(requestBytes[0]);
    assert.deepEqual(loadout.primary[0], slot(drag.item.petalType, drag.item.rarity));
    assert.equal((await state()).drag, false); assert.equal(await page.locator('.drag-ghost').count(), 0);
    await deliver(economyResult(loadout.request, 2), ownerState(loadout.primary, loadout.secondary), inventory(account, 2, loadout.request));
    await frames(); assert.deepEqual((await state()).primary, loadout.primary);
    await page.locator('#backpackCloseBtn').click(); await frames(8);
    check('native long press, ghost/capture, main-module drop and authoritative loadout receipt');

    // Restore an intentionally incomplete live build: two actual owned petals, three occupied slots.
    await deliver(ownerState(), snapshot(2)); await frames(25);
    const frozenGeometry = await page.evaluate(async () => {
      const { drawScene } = await import('/src/game.js');
      const { worldScale, worldToScreen } = await import('/src/camera.js');
      const s = __integration.state, owner = s.entities.get(s.ownerEntityId), scale = worldScale();
      const center = worldToScreen(owner.renderPos);
      drawScene(performance.now());
      const petals = [201, 202].map(id => { const e = s.entities.get(id), p = worldToScreen(e.renderPos);
        return { x: p.x - center.x, y: p.y - center.y, radius: e.snapshot.radius * scale * 3, angle: e.renderAngle }; });
      return { flowerRadius: owner.snapshot.radius * scale, petals };
    });
    await page.locator('#quickBackpackBtn').click(); await frames(10);
    assert.equal((await state()).backpack, true);
    assert.equal(await page.evaluate(() => document.body.classList.contains('mobile-ui')), true);
    const occludedWorldDraws = await page.evaluate(() => __integration.worldDraws);
    const collectedItems = items.map(s => ({ ...s, count: s.count + (s.petalType === PETAL_IDS.rose ? 5 : 0) }));
    await deliver(snapshot(3, { dead: true, petals: false }), inventory(account, 3, loadout.request, '', collectedItems));
    await until(() => __integration.state.wasOwnerDead);
    const before = await stablePortrait();
    assert(before.frames > 0, 'death UI portrait must paint while the mobile backpack occludes the world');
    assert.equal(await page.evaluate(() => __integration.worldDraws), occludedWorldDraws,
      'occluded world must remain paused while the separate UI portrait paints');
    assert.equal((await state()).backpack, true);
    await shot('death-panel-open');
    await page.locator('#backpackCloseBtn').click(); await frames(12);
    await page.locator('#deathOverlay').waitFor({ state: 'visible' });
    assert.equal((await stablePortrait()).png, before.png, 'closing the mobile panel must preserve the already painted portrait');
    assert(await page.locator('#deathLoot .death-loot-item').count() > 0, 'fixture must include visible loot to exercise complete Close');
    check('death while mobile backpack is open paints UI portrait while world drawing stays paused');
    assert.equal(before.calls.length, 2, 'captures only real bit11 petal copies, never reconstructs the extra pearl slot');
    const flowerScale = 36 / frozenGeometry.flowerRadius;
    const sizeScale = Math.min(flowerScale, 27 / Math.max(1, ...frozenGeometry.petals.map(p => p.radius)));
    let positionScale = flowerScale;
    for (const p of frozenGeometry.petals) {
      const extent = p.radius * sizeScale * (Math.abs(Math.cos(p.angle)) + Math.abs(Math.sin(p.angle)));
      if (p.x) positionScale = Math.min(positionScale, (94 - extent) / Math.abs(p.x));
      if (p.y) positionScale = Math.min(positionScale, (70 - extent) / Math.abs(p.y));
    }
    for (let i = 0; i < 2; i++) {
      const expected = frozenGeometry.petals[i], actual = before.calls[i];
      assert(Math.abs(actual.matrix[4] - (96 + expected.x * positionScale)) < 0.01, 'last living render x must survive death');
      assert(Math.abs(actual.matrix[5] - (72 + expected.y * positionScale)) < 0.01, 'last living render y must survive death');
      assert(Math.abs(actual.matrix[0] - Math.cos(expected.angle)) < 0.001, 'last living heading must survive death');
    }
    result.portraitGeometry = { living: frozenGeometry, deathCalls: before.calls };
    await shot('death-frozen');
    await writeFile(resolve(output, `${name}-portrait-before.png`), Buffer.from(before.png.split(',')[1], 'base64'));
    const changed = [slot(PETAL_IDS.pearl, 7), slot(PETAL_IDS.leaf, 7), ...Array.from({ length: 3 }, empty)];
    await deliver(ownerState(changed), inventory(account, 4, loadout.request, '', collectedItems), snapshot(4, { dead: true, slots: changed, moved: true }));
    await frames(20);
    const after = await stablePortrait();
    assert.equal(after.png, before.png, 'dead owner slots/new petal entities must not change portrait pixels');
    assert.deepEqual(after.calls, before.calls);
    result.portraitSha256 = hash(Buffer.from(before.png.split(',')[1], 'base64'));
    await writeFile(resolve(output, `${name}-portrait-after.png`), Buffer.from(after.png.split(',')[1], 'base64'));
    check('last living frame positions/headings/copies preserved; dead slot changes leave identical pixels');

    await page.locator('#deathCloseBtn').click(); await page.locator('#deathOverlay').waitFor({ state: 'hidden' });
    await frames(10);
    const hidden = await page.locator('#deathOverlay').evaluate(element => ({ display: getComputedStyle(element).display,
      aria: element.getAttribute('aria-hidden'), boxes: [...element.querySelectorAll('*')].filter(e => e.getClientRects().length).length,
      rects: element.getClientRects().length }));
    assert.deepEqual(hidden, { display: 'none', aria: 'true', boxes: 0, rects: 0 });
    await shot('death-closed');
    check('close hides entire death card, portrait, loot and actions with no residual layout');

    // Death editing remains wired; a held gesture is cancelled when x begins ReturnToMenu.
    await holdInventory();
    await page.locator('#returnMenuBtn').evaluate(button => button.click());
    assert.equal((await state()).drag, false); await touch('touchEnd');
    const modesBeforeAck = await authModes(); assert.equal(modesBeforeAck.at(-1), 8);
    assert.equal(modesBeforeAck.filter(mode => mode === 8).length, 1);
    assert.equal(await page.locator('#returnMenuBtn').isDisabled(), true);
    const pending = await state(); assert.equal(pending.authenticated, true); assert.equal(pending.sameSocket, true);
    const countAfterReturn = (await sent()).length;
    await page.keyboard.press('w'); await page.keyboard.press('Space'); await delay(350);
    const late = (await sent()).slice(countAfterReturn);
    assert.equal(late.filter(b => b[0] === 0xf8 || b[0] === 0xfa).length, 0, 'pending return blocks gameplay input and loadout traffic');
    await deliver(authResult(6)); await frames(8);
    const returned = await state();
    assert.equal(returned.authenticated, false); assert.equal(returned.accountSession, true);
    assert.equal(returned.connected, true); assert.equal(returned.sameSocket, true); assert.equal(returned.closes, 0);
    assert.equal(returned.sockets, 1); assert.equal(returned.entities, 0); assert.equal(returned.owner, 0);
    assert.equal(returned.inventoryLoaded, false);
    assert.equal(await page.locator('#deathOverlay').isVisible(), false);
    assert.equal(await page.locator('#returnMenuBtn').isVisible(), false);
    check('x sends AuthMode8; Result6 returns menu without logout/socket close; pending input is stopped');

    // Reject body-scoped/empty menu packets, but accept an opaque sandbox account inventory.
    await deliver(inventory('', 5), inventory(sandboxScope, 5, loadout.request, 'old-body:101'));
    assert.equal((await state()).inventoryLoaded, false);
    await deliver(inventory(sandboxScope, 5, loadout.request));
    await page.locator('#startGameBtn').waitFor({ state: 'visible' });
    assert.equal((await state()).inventoryScope, sandboxScope);
    assert.equal(await page.locator('#startGameBtn').isEnabled(), true);
    assert.equal(await page.locator('#authFields').isVisible(), false);
    await shot('returned-sandbox-menu');
    check('returned sandbox menu accepts nonempty scope with empty actor; rejects empty/body scopes');

    await page.locator('#startGameBtn').click();
    assert.equal(await page.locator('#startGameBtn').isDisabled(), true);
    await deliver(authResult(0, 'Fixture EnterGame failure; retry allowed'));
    await until(() => !document.querySelector('#startGameBtn').disabled);
    assert.equal((await state()).accountSession, true); assert.equal((await state()).inventoryLoaded, true);
    assert.equal((await state()).sameSocket, true); assert.equal(await page.locator('#authFields').isVisible(), false);
    await shot('enter-failed-retry');
    await page.locator('#startGameBtn').click();
    const modes = await authModes(); assert.deepEqual(modes, [5, 7, 8, 7, 7]);
    // Controlled re-entry position models the server's retained checkpoint; it does not test server persistence.
    await enterWorld(5, { owner: 102, generation: 22, worldGeneration: 12, x: 980, y: 720 });
    assert.equal((await state()).authenticated, true); assert.equal((await state()).sameSocket, true);
    assert.equal((await state()).sockets, 1); assert.equal((await state()).closes, 0);
    await shot('retry-entered');
    check('EnterGame failure keeps signed-in menu usable; retry sends Mode7 and re-enters on same socket');

    // A living-owner control proves this is returnMenuPending, not merely death, suppressing input.
    await page.keyboard.down('Space');
    await until(() => __integration.sent.some(e => e.bytes[0] === 0xf8 && (e.bytes[15] & 1)));
    await page.keyboard.up('Space');
    const exitBox = await page.locator('#returnMenuBtn').boundingBox();
    assert(exitBox.x < 260 && exitBox.y < 60, 'return button stays in the top-left action group');
    assert.equal(await page.locator('#topLeftActions > button:last-child').getAttribute('id'),'returnMenuBtn');
    await page.locator('#returnMenuBtn').click();
    const livingReturnCount = (await sent()).length;
    assert.equal((await state()).dead, false); assert.equal((await state()).authenticated, true);
    await page.keyboard.down('Space'); await page.keyboard.down('w'); await delay(400);
    await page.keyboard.up('w'); await page.keyboard.up('Space');
    const suppressed = (await sent()).slice(livingReturnCount);
    assert.equal(suppressed.filter(b => b[0] === 0xf8 || b[0] === 0xfa).length, 0,
      'living owner must stop sending input while waiting for ReturnToMenu acknowledgement');
    assert.equal(await page.locator('#returnMenuBtn').isDisabled(), true);
    await deliver(authResult(6), inventory(sandboxScope, 6, loadout.request));
    await page.locator('#startGameBtn').waitFor({ state: 'visible' });
    assert.equal((await state()).sameSocket, true); assert.equal((await state()).closes, 0);
    check('actual top-left x click on living owner stops previously active input until Result6');
    result.authModes = await authModes();
    result.rejections = await page.evaluate(() => __integration.errors);
    assert.deepEqual(result.errors, [], 'uncaught browser errors'); assert.deepEqual(result.rejections, [], 'unhandled rejections');
    assert.deepEqual(result.consoleErrors, [], 'browser console errors');
    assert.deepEqual(result.blocked, [], 'unexpected external requests'); assert.deepEqual(result.missing, [], 'missing resources');
    result.status = 'passed';
  } catch (error) {
    result.status = 'failed'; result.failure = String(error.stack || error);
    try { result.lastState = await state(); result.authModes = await authModes(); await shot('FAILURE'); } catch { /* boot may have failed */ }
    console.error(`FAIL ${name}: ${result.failure}`);
  } finally {
    await context.close();
  }
  return result;
}

try {
  // Independent nonpersistent contexts; no user browser or running game is attached.
  const results = await Promise.allSettled([suite({ width: 390, height: 844 }), suite({ width: 844, height: 390 })]);
  for (const result of results) if (result.status === 'rejected') {
    report.suites.push({ status: 'failed', failure: String(result.reason?.stack || result.reason) });
  }
} finally {
  await browser.close();
  report.finished = new Date().toISOString();
  report.passed = report.suites.length === 2 && report.suites.every(s => s.status === 'passed');
  await writeFile(resolve(output, 'report.json'), JSON.stringify(report, null, 2) + '\n');
  console.log(`Report: ${relative(process.cwd(), resolve(output, 'report.json'))}`);
  if (!report.passed) process.exitCode = 1;
}
