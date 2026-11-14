// Real Edge geometry / focus / pointer capture regression. No game bootstrap,
// server/account I/O, source rewriting, or generated artifacts.
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { resolve, extname, sep } from 'node:path';
import { fileURLToPath } from 'node:url';
import { chromium } from '../build/render-qa/node_modules/playwright-core/index.mjs';

const webRoot = resolve(fileURLToPath(new URL('../web', import.meta.url)));
const browser = await chromium.launch({ headless: true,
  executablePath: process.env.FLORRBT_BROWSER_EXECUTABLE || 'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe' });
try {
  for (const scrollbar of [false, true]) for (const capture of [false, true]) {
    const page = await browser.newPage({ viewport: { width: 390, height: 844 } });
    const errors = [];
    page.on('pageerror', error => errors.push(String(error)));
    await page.route('**/*', async route => {
      const url = new URL(route.request().url());
      if (url.hostname !== 'virtual-rows.local') return route.abort();
      if (url.pathname === '/') return route.fulfill({ contentType: 'text/html', body: `<!doctype html>
        <html><head>${['styles.css', 'layout.css', 'ui_theme.css', 'mobile.css'].map(file => `<link rel="stylesheet" href="/${file}">`).join('')}</head>
        <body class="florr-ui mobile-ui"><section id="panel"><div id="root" class="inventory-list" ${scrollbar ? 'data-scrollbar' : ''}
        style="position:relative;width:350px;height:180px"></div></section><button id="outside">Outside</button></body></html>` });
      const path = resolve(webRoot, '.' + decodeURIComponent(url.pathname));
      if (!path.startsWith(webRoot + sep)) return route.abort();
      try {
        return route.fulfill({ body: await readFile(path), contentType: ({ '.js': 'application/javascript',
          '.css': 'text/css', '.svg': 'image/svg+xml', '.ttf': 'font/ttf' })[extname(path)] || 'application/octet-stream' });
      } catch { return route.fulfill({ status: 404, body: 'Missing fixture resource' }); }
    });
    await page.goto('http://virtual-rows.local/');
    await page.evaluate(async ({ scrollbar, capture }) => {
      const { createInventoryView } = await import('/src/inventory_view.js');
      const { initCustomScrollbars } = await import('/src/custom_scrollbar.js');
      const root = document.querySelector('#root');
      const counters = { frames: 0, reads: 0, resize: 0, mutation: 0, pending: 0 };
      const handles = new Set();
      const items = [...Array.from({ length: 100 }, (_, i) => ({ petalType: i + 1, rarity: 1, count: 1 })),
        ...Array.from({ length: 3 }, (_, i) => ({ petalType: i + 1, rarity: 2, count: 1 }))];
      const bars = scrollbar ? initCustomScrollbars(document) : null;
      const view = createInventoryView({
        groupInventoryItems: values => [...new Set(values.map(item => item.rarity))].map(rarity =>
          ({ rarity, showHeader: true, items: values.filter(item => item.rarity === rarity) })),
        makePetalStack() {
          const stack = document.createElement('span'), image = document.createElement('img');
          stack.className = 'petal-stack'; image.src = '/assets/petals/leaf.svg';
          image.style.width = image.style.height = '100%'; stack.appendChild(image); return stack;
        },
        effectivePetalCardCopy: () => 1, getPetalDisplayName: String,
        formatPetalItem: (type, rarity, count) => `${type}:${rarity}:${count}`,
        attachPetalInfoTooltip() {}, shouldSuppressClick: () => false, equipFromInventory() {},
        beginDrag(event, button) {
          if (capture && event.button === 0) { fixture.pointer = event.pointerId; button.setPointerCapture(event.pointerId); }
        },
        virtualRowsOptions: {
          schedule(fn) {
            const handle = requestAnimationFrame(() => { handles.delete(handle); counters.pending = handles.size; counters.frames++; fn(); });
            handles.add(handle); counters.pending = handles.size; return handle;
          },
          cancel(handle) { cancelAnimationFrame(handle); handles.delete(handle); counters.pending = handles.size; },
          readStyle(element) { counters.reads++; return getComputedStyle(element); },
          ResizeObserver: class extends ResizeObserver { constructor(fn) { super(entries => { counters.resize++; fn(entries); }); } },
          MutationObserver: class extends MutationObserver { constructor(fn) { super(entries => { counters.mutation++; fn(entries); }); } },
        },
      });
      const frames = async count => { for (let i = 0; i < count; i++) await new Promise(requestAnimationFrame); };
      const settle = async () => {
        let stable = 0, previous = '';
        for (let i = 0; i < 60; i++) {
          await frames(1);
          const current = JSON.stringify(counters);
          stable = !counters.pending && current === previous ? stable + 1 : 0;
          if (stable >= 5) return;
          previous = current;
        }
        throw new Error(`Virtual rows did not settle: ${JSON.stringify(counters)}`);
      };
      const fixture = window.fixture = { root, view, items, frames, settle, counters, bars, pointer: null,
        pin: null, group: null, detaches: 0, captureLosses: 0, moves: 0,
        render(filtered) { view.render(root, filtered ? items.filter(item => item.rarity === 2) : items); },
        snapshot() {
          const rect = root.getBoundingClientRect(), box = this.group?.getBoundingClientRect();
          return { ...counters, scrollHeight: root.scrollHeight, scrollTop: root.scrollTop, clientHeight: root.clientHeight,
            scrollWidth: root.scrollWidth, clientWidth: root.clientWidth,
            connected: this.pin?.isConnected, focused: document.activeElement === this.pin,
            captured: this.pointer !== null && this.pin?.hasPointerCapture(this.pointer),
            groupConnected: this.group?.isConnected, groupWidth: box?.width, groupHeight: box?.height,
            groupStyle: this.group?.style.cssText, overflow: this.group && getComputedStyle(this.group).overflow,
            detaches: this.detaches, captureLosses: this.captureLosses, moves: this.moves,
            visible: [...root.querySelectorAll('[data-group-key="rarity:2"] .inventory-item')].filter(cell => {
              const bounds = cell.getBoundingClientRect(); return bounds.bottom > rect.top && bounds.top < rect.bottom;
            }).length };
        },
      };
      fixture.render(false); await settle();
      await Promise.all([...root.querySelectorAll('img')].map(image => image.decode()));
      const group = root.querySelector('[data-group-key="rarity:1"]');
      // Retiring must restore all authored inline styles, including priorities.
      group.style.cssText = 'min-height:12px !important; margin:1px 2px 11px 4px; padding:3px; border:1px solid transparent; opacity:0.85; overflow:visible; pointer-events:auto; --fixture-marker:keep;';
      view.refresh(root); await settle();
      fixture.originalStyle = group.style.cssText;
      root.scrollTop = 1050; await settle();
      const bounds = root.getBoundingClientRect();
      fixture.pin = [...group.querySelectorAll('.inventory-item')].find(cell => {
        const rect = cell.getBoundingClientRect(); return rect.top >= bounds.top + 5 && rect.bottom <= bounds.bottom - 5;
      });
      if (!fixture.pin) throw new Error('No visible pin candidate');
      fixture.group = group; fixture.pin.focus({ preventScroll: true });
      fixture.pin.addEventListener('lostpointercapture', () => fixture.captureLosses++);
      fixture.pin.addEventListener('pointermove', () => fixture.moves++);
      fixture.detachObserver = new MutationObserver(records => {
        for (const record of records) for (const node of record.removedNodes)
          if (node === fixture.pin || node.contains?.(fixture.pin)) fixture.detaches++;
      });
      fixture.detachObserver.observe(root, { childList: true, subtree: true });
    }, { scrollbar, capture });

    if (capture) {
      const point = await page.evaluate(() => { const rect = fixture.pin.getBoundingClientRect(); return { x: rect.x + rect.width / 2, y: rect.y + rect.height / 2 }; });
      await page.mouse.move(point.x, point.y); await page.mouse.down();
      await page.mouse.move(point.x + 1, point.y + 1);
      assert.equal(await page.evaluate(() => fixture.pin.hasPointerCapture(fixture.pointer)), true, 'test must establish native pointer capture');
    }
    const before = await page.evaluate(() => fixture.snapshot());
    assert(before.scrollTop >= 1000 && before.groupHeight > 1000, 'fixture must begin deep inside a tall group');
    for (let cycle = 0; cycle < 2; cycle++) {
      const retired = await page.evaluate(async () => { fixture.render(true); await fixture.settle(); return fixture.snapshot(); });
      assert.equal(retired.groupWidth, 0, 'retired group must have zero border-box width');
      assert.equal(retired.groupHeight, 0, 'retired group must have zero border-box height');
      assert.match(retired.overflow, /hidden|clip/);
      assert.equal(retired.scrollHeight, retired.clientHeight, 'retired tracks must not contribute scroll overflow');
      assert.equal(retired.scrollWidth, retired.clientWidth, 'retired content must not extend horizontal overflow either');
      assert.equal(retired.scrollTop, 0, 'short filtered content clamps immediately into view');
      assert.equal(retired.visible, 3, 'all three surviving cards must be visible');
      assert.equal(retired.connected, true); assert.equal(retired.focused, true); assert.equal(retired.detaches, 0);
      if (capture) { assert.equal(retired.captured, true); assert.equal(retired.captureLosses, 0); }
      const idle = await page.evaluate(async () => { await fixture.frames(30); return fixture.snapshot(); });
      for (const key of ['frames', 'reads', 'resize', 'mutation']) assert.equal(idle[key], retired[key], `retired ${key} must settle`);
      const restored = await page.evaluate(async () => {
        fixture.render(false); await fixture.settle();
        return { ...fixture.snapshot(), originalStyle: fixture.originalStyle,
          sameGroup: fixture.root.querySelector('[data-group-key="rarity:1"]') === fixture.group };
      });
      assert.equal(restored.groupStyle, restored.originalStyle, 'restore exact authored inline styles and priorities');
      assert(restored.groupHeight > 1000 && restored.groupWidth > 0);
      assert(restored.sameGroup && restored.connected && restored.focused);
      assert.equal(restored.detaches, 0);
      if (capture) { assert.equal(restored.captured, true); assert.equal(restored.captureLosses, 0); }
      await page.evaluate(async () => { fixture.root.scrollTop = 1050; await fixture.settle(); });
    }
    await page.evaluate(async () => { fixture.render(true); await fixture.settle(); document.querySelector('#outside').focus(); await fixture.settle(); });
    if (capture) {
      const held = await page.evaluate(() => fixture.snapshot());
      assert(held.connected && held.captured, 'blur alone cannot retire a captured node');
      await page.mouse.move(380, 700);
      assert((await page.evaluate(() => fixture.moves)) > held.moves, 'clipped node still receives captured pointer movement');
      await page.mouse.up();
    }
    const released = await page.evaluate(async () => { await fixture.settle(); return fixture.snapshot(); });
    assert.equal(released.connected, false); assert.equal(released.groupConnected, false);
    assert.equal(released.scrollHeight, released.clientHeight); assert.equal(released.visible, 3);
    assert.deepEqual(errors, []);
    await page.evaluate(() => { fixture.detachObserver.disconnect(); fixture.view.dispose(fixture.root); fixture.bars?.destroy(); });
    await page.close();
    console.log(`PASS Edge 390x844 retired group: scrollbar=${scrollbar}, nativeCapture=${capture}; zero overflow, focus/capture continuity, exact style restoration and idle observers`);
  }
} finally { await browser.close(); }
