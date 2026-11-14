import assert from 'node:assert/strict';
import { readFile, mkdir } from 'node:fs/promises';
import { resolve, extname, sep } from 'node:path';
import { fileURLToPath } from 'node:url';
import { chromium } from '../build/render-qa/node_modules/playwright-core/index.mjs';

const webRoot = fileURLToPath(new URL('../web', import.meta.url));
const output = fileURLToPath(new URL('../artifacts/mob-info-review', import.meta.url));
await mkdir(output, { recursive: true });
const html = (await readFile(resolve(webRoot, 'index.html'), 'utf8')).replace(/<script\b[^>]*>[\s\S]*?<\/script>/g, '')
  .replace('</head>', '<style>body {background:#63854f} body > :not(#codexPanel):not(#codexDetail) {display:none!important}</style></head>');
const browser = await chromium.launch({ headless: true,
  executablePath: process.env.FLORRBT_BROWSER_EXECUTABLE || 'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe' });
try {
  for (const [name, width, height, mobile] of [['desktop', 1024, 768, false], ['phone', 390, 844, true],
    ['phone-small', 320, 568, true], ['phone-landscape', 844, 390, true]]) {
    const page = await browser.newPage({ viewport: { width, height }, isMobile: mobile, hasTouch: mobile });
    const errors = []; page.on('pageerror', error => errors.push(String(error)));
    await page.route('**/*', async route => {
      const url = new URL(route.request().url());
      if (url.hostname !== 'mob-info.local') return route.abort();
      if (url.pathname === '/') return route.fulfill({ contentType: 'text/html', body: html });
      const path = resolve(webRoot, '.' + decodeURIComponent(url.pathname));
      if (!path.startsWith(webRoot + sep)) return route.abort();
      try { return route.fulfill({ body: await readFile(path), contentType: ({ '.js': 'application/javascript', '.css': 'text/css',
        '.json': 'application/json', '.svg': 'image/svg+xml', '.ttf': 'font/ttf' })[extname(path)] }); }
      catch { return route.fulfill({ status: 404, body: 'Missing fixture resource' }); }
    });
    await page.goto('http://mob-info.local/');
    await page.evaluate(async mobile => {
      const { initI18n, applyDocumentTranslations } = await import('/src/i18n.js'); await initI18n('zh-Hans'); applyDocumentTranslations();
      const { state, dom } = await import('/src/app_context.js');
      const { mobInfo } = await import('/src/codex_mob_info.js');
      const { MOB_IDS, RARITY_IDS } = await import('/src/generated_ids.js');
      const { calculateUiLayout, writeUiLayoutVariables } = await import('/src/ui_layout.js');
      writeUiLayoutVariables(document.documentElement, calculateUiLayout({ width: innerWidth, height: innerHeight, mobile, primaryCount: 10 }));
      document.body.classList.toggle('mobile-ui', mobile);
      state.authenticated = state.codexOpen = true;
      state.codex = new Map([[(MOB_IDS.cactus << 8) | RARITY_IDS.common, 1]]); state.codexLoot = new Map();
      state.ws = { readyState: WebSocket.OPEN, send(bytes) {
        const packet = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
        setTimeout(() => mobInfo.accept({ schema: 1, requestId: packet.getUint32(1, true), mobType: packet.getUint16(5, true),
          rarity: bytes[7], available: true, stats: { health: 35, healthMax: 52.5, damage: 35, armor: 0, radius: 20, radiusMax: 30,
            mass: 30, horizon: 600, speed: 0, acceleration: 0, turnSpeed: 0, pickupRange: 0, detectionMultiplier: 1, extraHits: 0, segments: 0 } }), 25);
      } };
      const codex = await import('/src/ui_codex.js');
      dom.codexPanel.classList.add('open'); dom.codexPanel.setAttribute('aria-hidden', 'false');
      codex.renderCodexPanel(); codex.bindCodexDetailEvents();
      await document.fonts.ready;
    }, mobile);
    const cell = page.locator('.codex-cell:not(.empty)').first(); await cell.waitFor({ state: 'visible' });
    if (mobile) await cell.tap(); else await cell.hover();
    await page.locator('.codex-stats .petal-info-row').first().waitFor({ state: 'visible' });
    if (!mobile) await page.locator('#codexDetail').hover();
    await page.waitForTimeout(250);
    const layout = await page.locator('#codexDetail').evaluate(detail => ({
      x: detail.getBoundingClientRect().x, y: detail.getBoundingClientRect().y,
      right: detail.getBoundingClientRect().right, bottom: detail.getBoundingClientRect().bottom,
      overflow: [...detail.querySelectorAll('.petal-info-row')].some(row => row.children[0].getBoundingClientRect().right > row.children[1].getBoundingClientRect().left),
      text: detail.textContent,
    }));
    assert(layout.x >= 7 && layout.y >= 7 && layout.right <= width - 7 && layout.bottom <= height - 7, name + JSON.stringify(layout));
    assert(!layout.overflow, 'labels and numbers must not overlap'); assert(layout.text.includes('35–52.5'));
    assert.deepEqual(errors, []);
    await page.screenshot({ path: resolve(output, `${name}.png`) }); await page.close();
  }
  console.log('PASS real codex tooltip request, async rows and desktop/phone/small-phone/landscape layout; screenshots: artifacts/mob-info-review');
} finally { await browser.close(); }
