// Real Edge touch input, CSS pan-y arbitration, native capture and virtual rows.
// No game bootstrap, server/account I/O or source rewriting.
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { resolve, extname, sep } from 'node:path';
import { fileURLToPath } from 'node:url';
import { setTimeout as delay } from 'node:timers/promises';
import { chromium } from '../build/render-qa/node_modules/playwright-core/index.mjs';

const webRoot = fileURLToPath(new URL('../web', import.meta.url));
const browser = await chromium.launch({ headless: true,
  executablePath: process.env.FLORRBT_BROWSER_EXECUTABLE || 'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe' });
async function fixture() {
  const page = await browser.newPage({ viewport: { width: 390, height: 844 }, isMobile: true, hasTouch: true });
  const errors = [];
  page.on('pageerror', error => errors.push(String(error)));
  await page.route('**/*', async route => {
    const url = new URL(route.request().url());
    if (url.hostname !== 'equipment-drag.local') return route.abort();
    if (url.pathname === '/') return route.fulfill({ contentType: 'text/html', body: `<!doctype html>
      <html><head><meta name="viewport" content="width=device-width,initial-scale=1">
      ${['styles.css', 'layout.css', 'ui_theme.css', 'mobile.css'].map(file => `<link rel="stylesheet" href="/${file}">`).join('')}</head>
      <body class="florr-ui mobile-ui mobile-inventory-open">
      <section id="panel" style="position:fixed;left:15px;top:80px;width:360px;height:350px">
      <div id="root" class="inventory-list" style="position:relative;width:350px;height:320px;max-height:320px"></div></section>
      <div id="dock" style="position:fixed;left:50px;top:650px;display:flex;gap:20px">
      <button class="slot" data-drop-kind="primary" data-drop-index="0" style="width:60px;height:60px">A</button>
      <button class="slot" data-drop-kind="primary" data-drop-index="1" style="width:60px;height:60px">B</button></div>
      <button id="outside" style="position:fixed;top:760px">Outside</button></body></html>` });
    const path = resolve(webRoot, '.' + decodeURIComponent(url.pathname));
    if (!path.startsWith(webRoot + sep)) return route.abort();
    try { return route.fulfill({ body: await readFile(path), contentType: ({ '.js': 'application/javascript',
      '.css': 'text/css', '.svg': 'image/svg+xml', '.ttf': 'font/ttf' })[extname(path)] || 'application/octet-stream' }); }
    catch { return route.fulfill({ status: 404, body: 'Missing fixture resource' }); }
  });
  await page.goto('http://equipment-drag.local/');
  await page.evaluate(async () => {
    const { createEquipmentDragController } = await import('/src/equipment_drag.js');
    const { createInventoryView } = await import('/src/inventory_view.js');
    const root = document.querySelector('#root'), panel = document.querySelector('#panel');
    const state = { drag: null, suppressClickUntil: 0, backpackOpen: true };
    const f = window.fixture = { state, root, panel, context: 'world1/owner1/account', editable: true,
      drops: [], taps: 0, cancels: 0, lost: 0, detaches: 0, touchMoves: [], closes: [], source: null, pointer: null };
    f.frames = async (n = 3) => { for (let i = 0; i < n; i++) await new Promise(requestAnimationFrame); };
    f.controller = createEquipmentDragController({ state, window, document,
      canEdit: () => f.editable, contextKey: () => f.context, copyItem: item => ({ ...item }),
      makeGhost(item) { const ghost = document.createElement('div'); ghost.className = 'drag-ghost'; ghost.textContent = String(item.petalType); return ghost; },
      positionGhost(drag) { drag.ghost.style.transform = `translate(${drag.ghostX}px, ${drag.ghostY}px)`; },
      dropTarget(x, y) { const element = document.elementFromPoint(x, y)?.closest('[data-drop-kind]');
        return element ? { element, kind: element.dataset.dropKind, index: Number(element.dataset.dropIndex) } : null; },
      highlight(target, drag) { drag.targetElement?.classList.remove('drag-target'); target?.element.classList.add('drag-target'); },
      performDrop(target, drag) { f.drops.push({ index: target.index, item: drag.item, x: drag.x, y: drag.y }); },
      unequipSlot() { throw new Error('unexpected unequip'); }, clearSecondarySlot() { throw new Error('unexpected secondary clear'); },
      setBackpackOpen(open) { f.closes.push(open); state.backpackOpen = open; panel.hidden = !open; },
      clearMobileSelection() { f.selectionCleared = true; },
    });
    window.addEventListener('pointermove', f.controller.move, { passive: false });
    window.addEventListener('pointerup', f.controller.finish);
    window.addEventListener('pointercancel', () => f.cancels++);
    document.addEventListener('lostpointercapture', () => f.lost++, true);
    // A passive observer does not alter native scroll arbitration.
    document.addEventListener('touchmove', event => f.touchMoves.push({ cancelable: event.cancelable, prevented: event.defaultPrevented }), { passive: true });
    f.items = Array.from({ length: 100 }, (_, i) => ({ petalType: i + 1, rarity: 1, count: 4 }));
    f.view = createInventoryView({
      groupInventoryItems: items => [{ rarity: 1, showHeader: true, items }],
      makePetalStack() { const span = document.createElement('span'); span.className = 'petal-stack'; return span; },
      effectivePetalCardCopy: () => 1, getPetalDisplayName: String, formatPetalItem: String,
      attachPetalInfoTooltip() {}, shouldSuppressClick: () => performance.now() < state.suppressClickUntil,
      equipFromInventory() { f.taps++; }, isOpen: () => state.backpackOpen,
      beginDrag(event, element, source, index, item) {
        f.source = element; f.pointer = event.pointerId;
        f.controller.begin(event, element, source, index, item);
      },
    });
    new MutationObserver(records => {
      for (const record of records) for (const node of record.removedNodes)
        if (node === f.source || node.contains?.(f.source)) f.detaches++;
    }).observe(root, { subtree: true, childList: true });
    f.view.render(root, f.items); await f.frames(10);
    f.snapshot = () => ({ active: !!state.drag?.active, pending: !!state.drag, open: state.backpackOpen,
      scroll: root.scrollTop, captured: !!f.source?.hasPointerCapture(f.pointer), connected: !!f.source?.isConnected,
      ghost: !!document.querySelector('.drag-ghost'), sourceOpacity: f.source && getComputedStyle(f.source).opacity,
      focused: document.activeElement === f.source,
      taps: f.taps, cancels: f.cancels, lost: f.lost, detaches: f.detaches, drops: f.drops, touchMoves: f.touchMoves, closes: f.closes });
  });
  const cdp = await page.context().newCDPSession(page);
  const touch = (type, x, y) => cdp.send('Input.dispatchTouchEvent', { type,
    touchPoints: type === 'touchEnd' || type === 'touchCancel' ? [] : [{ x, y, id: 1, radiusX: 4, radiusY: 4 }] });
  const point = await page.locator('.inventory-item').nth(6).boundingBox();
  const start = { x: point.x + point.width / 2, y: point.y + point.height / 2 };
  assert.equal(await page.locator('.inventory-item').first().evaluate(element => getComputedStyle(element).touchAction), 'pan-y');
  return { page, errors, touch, start, snap: () => page.evaluate(() => fixture.snapshot()),
    async end() { assert.deepEqual(errors, []); await page.close(); } };
}

try {
  {
    const f = await fixture(), { x, y } = f.start;
    await f.touch('touchStart', x, y); await delay(60); await f.touch('touchEnd');
    await f.page.evaluate(() => fixture.frames());
    const result = await f.snap(); assert.equal(result.taps, 1); assert.equal(result.ghost, false); assert.equal(result.pending, false);
    assert.equal(result.captured, false); assert.equal(result.drops.length, 0); await f.end();
    console.log('PASS native short touch: one click, no ghost/equipment drag');
  }
  {
    const f = await fixture(), { x, y } = f.start;
    await f.touch('touchStart', x, y);
    for (const dy of [12, 28, 50, 80, 110]) { await f.touch('touchMove', x, y - dy); await delay(35); }
    await f.touch('touchEnd'); await delay(360);
    const result = await f.snap(); assert(result.scroll > 20, JSON.stringify(result));
    assert.equal(result.ghost, false); assert.equal(result.pending, false); assert.equal(result.taps, 0); assert.equal(result.drops.length, 0);
    assert(result.touchMoves.every(event => !event.prevented)); await f.end();
    console.log('PASS native pan-y scroll wins before long press');
  }
  {
    const f = await fixture(), { x, y } = f.start;
    await f.touch('touchStart', x, y); await delay(360);
    let result = await f.snap(); assert.equal(result.active, true); assert.equal(result.captured, true);
    assert.equal(result.open, true); assert.equal(result.sourceOpacity, '1'); assert.deepEqual(result.closes, []);
    const ghost = await f.page.locator('.drag-ghost').boundingBox();
    assert(ghost.x > 0 && ghost.y > 0 && ghost.y + ghost.height < y, JSON.stringify({ ghost, x, y }));
    for (const dy of [-20, -45, -70]) { await f.touch('touchMove', x, y + dy); await delay(30); }
    result = await f.snap();
    assert.equal(result.active, true, JSON.stringify(result)); assert.equal(result.cancels, 0);
    assert.equal(result.scroll, 0); assert(result.touchMoves.length > 0 && result.touchMoves.every(event => event.prevented));
    await f.touch('touchMove', 80, 680); await f.touch('touchEnd'); await f.page.evaluate(() => fixture.frames());
    result = await f.snap(); assert.equal(result.drops.length, 1, JSON.stringify(result)); assert.equal(result.drops[0].index, 0);
    assert.equal(result.taps, 0); assert.equal(result.pending, false); assert.equal(result.captured, false); assert.equal(result.ghost, false);
    await f.end(); console.log('PASS stationary long press blocks native scrolling only when active; finger hits real dock');
  }
  {
    const f = await fixture(), { x, y } = f.start;
    await f.touch('touchStart', x, y); await delay(360); await f.touch('touchMove', x + 1, y);
    await f.page.evaluate(async () => {
      fixture.view.render(fixture.root, fixture.items.slice(60)); await fixture.frames(8);
      fixture.view.render(fixture.root, fixture.items); await fixture.frames(8);
      fixture.root.scrollTop = 800; await fixture.frames(8);
    });
    let result = await f.snap(); assert.equal(result.connected, true); assert.equal(result.captured, true); assert(result.scroll >= 800);
    assert.equal(result.detaches, 0); assert.equal(result.active, true);
    await f.touch('touchCancel'); await f.page.evaluate(() => fixture.frames(8));
    result = await f.snap(); assert.equal(result.pending, false); assert.equal(result.captured, false); assert.equal(result.ghost, false);
    assert.equal(result.connected, false, 'offscreen pointer pin must be released after native cancel: ' + JSON.stringify(result));
    assert.equal(result.drops.length, 0); await f.end();
    console.log('PASS native capture survives virtual filtering/scrolling without detaching source; cancel releases pin');
  }
  {
    const f = await fixture(), { x, y } = f.start;
    await f.touch('touchStart', x, y); await delay(360);
    await f.page.evaluate(() => { fixture.context = 'world1/owner2/account'; }); await delay(80);
    let result = await f.snap(); assert.equal(result.pending, false); assert.equal(result.captured, false);
    await f.touch('touchMove', 80, 680); await f.touch('touchEnd');
    result = await f.snap(); assert.equal(result.drops.length, 0); assert.equal(result.ghost, false);
    await f.end(); console.log('PASS context generation changes revoke held gesture before release');
  }
  for (const active of [false, true]) {
    const f = await fixture(), { x, y } = f.start;
    await f.touch('touchStart', x, y); if (active) await delay(360);
    await f.page.evaluate(async () => {
      fixture.root.scrollTop = 800; await fixture.frames(2);
      fixture.controller.cancel(); await fixture.frames(4);
    });
    const result = await f.snap(); assert.equal(result.pending, false); assert.equal(result.captured, false);
    assert.equal(result.connected, false, 'script cancel must release pin without waiting for another pointer event: ' + JSON.stringify(result));
    await f.touch('touchEnd'); await f.end();
    console.log(`PASS script cancel releases ${active ? 'active' : 'pending'} virtual pin while finger is still held`);
  }
  {
    const f = await fixture(), { x, y } = f.start;
    await f.touch('touchStart', x, y); await delay(360);
    await f.page.evaluate(() => fixture.controller.cancel()); await delay(450);
    await f.touch('touchEnd'); await f.page.evaluate(() => fixture.frames());
    const result = await f.snap();
    assert.equal(result.taps, 0, 'a cancelled long press must not become a click on a delayed release');
    assert.equal(result.drops.length, 0); await f.end();
    console.log('PASS delayed release after script cancellation cannot become a tap');
  }
} finally { await browser.close(); }
