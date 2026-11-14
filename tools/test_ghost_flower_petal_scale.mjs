import assert from 'node:assert/strict';
import { readFile, writeFile, mkdir } from 'node:fs/promises';
import { resolve, extname, sep } from 'node:path';
import { fileURLToPath } from 'node:url';
import { chromium } from '../build/render-qa/node_modules/playwright-core/index.mjs';

const webRoot = fileURLToPath(new URL('../web', import.meta.url));
const output = fileURLToPath(new URL('../artifacts/ghost-flower-petal-review', import.meta.url));
await mkdir(output, { recursive: true });
const helper = `
export function __petalScaleReview(target,type,pos,radius){
 const old=ctx,oldTime=currentRenderTimeSeconds;
 try{ctx=target;currentRenderTimeSeconds=2;drawLivePetal(type,1,pos,radius,0,0);}
 finally{ctx=old;currentRenderTimeSeconds=oldTime;}
}
`;
const browser = await chromium.launch({ headless: true,
  executablePath: process.env.FLORRBT_BROWSER_EXECUTABLE || 'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe' });
try {
  const page = await browser.newPage({ viewport: { width: 1100, height: 880 }, deviceScaleFactor: 1 });
  const errors = []; page.on('pageerror', error => errors.push(String(error)));
  await page.addInitScript(() => {
    localStorage.clear();
    window.WebSocket = class extends EventTarget {
      static OPEN = 1; static CLOSED = 3;
      constructor() { super(); this.readyState = 3; } send() {} close() {}
    };
  });
  await page.route('**/*', async route => {
    const url = new URL(route.request().url());
    if (url.hostname !== 'ghost-flower.local') return route.abort();
    const path = resolve(webRoot, '.' + decodeURIComponent(url.pathname === '/' ? '/index.html' : url.pathname));
    if (!path.startsWith(webRoot + sep)) return route.abort();
    try {
      let body = await readFile(path);
      if (url.pathname === '/src/game.js') body = Buffer.from(body.toString('utf8') + helper);
      return route.fulfill({ body, contentType: ({ '.js': 'application/javascript', '.html': 'text/html; charset=utf-8',
        '.css': 'text/css', '.json': 'application/json', '.svg': 'image/svg+xml', '.ttf': 'font/ttf' })[extname(path)] || 'application/octet-stream' });
    } catch { return route.fulfill({ status: 404, body: 'Missing fixture resource' }); }
  });
  await page.goto('http://ghost-flower.local/');
  const result = await page.evaluate(async () => {
    const { __petalScaleReview } = await import('/src/game.js');
    const { drawGhostComposite, GHOST_PALETTE } = await import('/src/native_ghost_renderer.js');
    const { drawFlowerDisc, drawFlowerFace, stepFlowerFace } = await import('/src/flower_renderer.js');
    const { PETAL_IDS } = await import('/src/generated_ids.js');
    const { LEGACY_PETAL_WORLD_SCALE } = await import('/src/petal_geometry.js');
    const { prepareSvgImage, whenVisualReady } = await import('/src/visual_assets.js');
    const { stripLivePetalLabel } = await import('/src/petal_svg.js');
    const { getPetalIconPath } = await import('/src/petal_info.js');
    const { drawRegisteredPetal } = await import('/src/entity_presentation.js');
    const { petalAssetFor, preparePetalAssetSvg } = await import('/src/petal_asset_catalog.js');
    const make = (size = 256) => { const canvas = document.createElement('canvas'); canvas.width = canvas.height = size; return canvas; };
    const sheet = make(); sheet.width = 1100; sheet.height = 880; sheet.id = 'review';
    sheet.style.cssText = 'position:fixed;inset:0;z-index:999999;width:1100px;height:880px'; document.body.append(sheet);
    const ctx = sheet.getContext('2d'); ctx.fillStyle = '#41664c'; ctx.fillRect(0, 0, 1100, 880);
    const caption = (text, x, y) => { ctx.fillStyle = '#fff'; ctx.font = '17px sans-serif'; ctx.fillText(text, x, y); };
    const faces = [];
    for (const [column, mode] of ['neutral', 'attack', 'defend', 'dead'].entries()) {
      const face = stepFlowerFace(null, { attacking: mode === 'attack', defending: mode === 'defend',
        dead: mode === 'dead', lookX: .65, lookY: -.3 }, 0);
      const ghost = make(), reference = make(), opaque = make(), center = { x: 128, y: 128 };
      drawGhostComposite(ghost.getContext('2d'), center, 80, 36, 2.2, 123, {}, face);
      const off = opaque.getContext('2d'); off.translate(128, 128);
      drawFlowerDisc(off, 80, GHOST_PALETTE); drawFlowerFace(off, 80, face, GHOST_PALETTE);
      const ref = reference.getContext('2d'); ref.globalAlpha = .62; ref.drawImage(opaque, 0, 0);
      const a = ghost.getContext('2d').getImageData(84, 84, 88, 88).data;
      const b = ref.getImageData(84, 84, 88, 88).data;
      let squared = 0, maxAlpha = 0;
      for (let index = 0; index < a.length; ++index) squared += (a[index] - b[index]) ** 2;
      for (let index = 3; index < a.length; index += 4) maxAlpha = Math.max(maxAlpha, a[index]);
      faces.push({ mode, rmse: Math.sqrt(squared / a.length), maxAlpha });
      caption(`Flower template: ${mode}`, column * 270 + 15, 25); ctx.drawImage(reference, column * 270 + 5, 28);
      caption(`Ghost: ${mode}`, column * 270 + 15, 300); ctx.drawImage(ghost, column * 270 + 5, 305);
    }
    const bounds = canvas => {
      const pixels = canvas.getContext('2d').getImageData(0, 0, canvas.width, canvas.height).data;
      let left = Infinity, right = -1;
      for (let i = 3; i < pixels.length; i += 4) if (pixels[i] > 32) { const x = ((i - 3) / 4) % canvas.width; left = Math.min(left, x); right = Math.max(right, x); }
      return right - left + 1;
    };
    const petals = [];
    for (const [column, key] of ['basic', 'rose', 'leaf', 'missile'].entries()) {
      const type = PETAL_IDS[key];
      await whenVisualReady(prepareSvgImage(getPetalIconPath(type, 1, { live: true }), 'live', stripLivePetalLabel));
      const before = make(), after = make();
      __petalScaleReview(before.getContext('2d'), type, { x: 128, y: 128 }, 12 / LEGACY_PETAL_WORLD_SCALE);
      __petalScaleReview(after.getContext('2d'), type, { x: 128, y: 128 }, 12);
      petals.push({ key, oldWidth: bounds(before), width: bounds(after) });
      caption(`${key}: previous / current`, column * 270 + 15, 620);
      ctx.drawImage(before, column * 270 - 35, 620); ctx.drawImage(after, column * 270 + 55, 620);
    }
    const ankh = prepareSvgImage(petalAssetFor(PETAL_IDS.ankh, 1), 'petal-native-single-v6-1',
      svg => preparePetalAssetSvg(svg, PETAL_IDS.ankh, 1, { single: true })); await whenVisualReady(ankh);
    caption('Current new petals: Ankh / Dice (same world radius)', 15, 845);
    drawRegisteredPetal(ctx, PETAL_IDS.ankh, 1, { pos: { x: 650, y: 835 }, radius: 12 });
    drawRegisteredPetal(ctx, PETAL_IDS.dice, 1, { pos: { x: 780, y: 835 }, radius: 12, presentation: { variant: 6 } });
    return { faces, petals };
  });
  await page.screenshot({ path: resolve(output, 'comparison.png') });
  await writeFile(resolve(output, 'verification.json'), JSON.stringify(result, null, 2));
  assert.deepEqual(errors, []);
  assert(result.faces.every(face => face.rmse < 1 && face.maxAlpha === 158), JSON.stringify(result.faces));
  assert(result.petals.every(petal => petal.oldWidth > 0 && Math.abs(petal.width / petal.oldWidth - 1.5) < .1), JSON.stringify(result.petals));
  console.log('PASS Ghost Flower faces/single transparency and actual legacy game petal scale', JSON.stringify(result));
} finally { await browser.close(); }
