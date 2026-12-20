import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { resolve, sep } from 'node:path';
import { fileURLToPath } from 'node:url';
import { chromium } from '../build/render-qa/node_modules/playwright-core/index.mjs';

const webRoot = fileURLToPath(new URL('../web', import.meta.url));
const gameSource = await readFile(resolve(webRoot, 'src/game.js'), 'utf8');
const renderer = gameSource.match(/^function drawDandelionMissile\([^]*?^\}/m)?.[0];
assert(renderer, 'the production Dandelion missile renderer must exist');
const browser = await chromium.launch({ headless: true, executablePath:
  process.env.FLORRBT_BROWSER_EXECUTABLE || 'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe' });
try {
  const page = await browser.newPage();
  await page.route('**/*', async route => {
    const url = new URL(route.request().url());
    if (url.hostname !== 'dandelion-orientation.local') return route.abort();
    if (url.pathname === '/') return route.fulfill({ contentType: 'text/html', body:
      '<canvas id="game" width="240" height="240"></canvas><input id="wsUrl"><input id="account"><input id="password">' });
    const path = resolve(webRoot, '.' + decodeURIComponent(url.pathname));
    if (!path.startsWith(webRoot + sep) || !path.endsWith('.js')) return route.abort();
    return route.fulfill({ contentType: 'application/javascript', body: await readFile(path) });
  });
  await page.goto('http://dandelion-orientation.local');
  const result = await page.evaluate(async source => {
    const { getPetalTexture } = await import('/src/petal_svg.js');
    const { getClientConfigValue, defaultClientConfig } = await import('/src/client_config.js');
    const { loadClientSettings } = await import('/src/client_settings.js');
    const { state } = await import('/src/app_context.js');
    const canvas = document.querySelector('#game'), ctx = canvas.getContext('2d', { willReadFrequently: true });
    const texture = getPetalTexture('/assets/petals/dandelion.svg', 'dandelion');
    const render = new Function('ctx', 'state', 'getClientConfigValue', 'livePetalIconImage', 'imageReady',
      'drawCenteredImage', 'drawPetalSilhouette', 'petalDandelionType', source + '\nreturn drawDandelionMissile;')(
      ctx, { clientConfig: defaultClientConfig }, getClientConfigValue, () => texture, () => true,
      (image, size) => ctx.drawImage(image, -size / 2, -size / 2, size, size), () => {}, 0);
    const directions = [];
    for (const angle of [0, Math.PI / 2, Math.PI, -Math.PI / 2, .37]) {
      ctx.clearRect(0, 0, canvas.width, canvas.height);
      render({ x: 120, y: 120 }, 25, angle, 1);
      const data = ctx.getImageData(0, 0, canvas.width, canvas.height).data;
      const stem = { x: 0, y: 0, count: 0 }, tuft = { x: 0, y: 0, count: 0 };
      for (let y = 0; y < canvas.height; y++) for (let x = 0; x < canvas.width; x++) {
        const index = (y * canvas.width + x) * 4;
        if (data[index + 3] < 200) continue;
        const target = data[index] < 90 ? stem : data[index] > 180 ? tuft : null;
        if (target) { target.x += x; target.y += y; target.count++; }
      }
      const measured = Math.atan2(tuft.y / tuft.count - stem.y / stem.count, tuft.x / tuft.count - stem.x / stem.count);
      directions.push({ angle, measured, error: Math.atan2(Math.sin(measured - angle), Math.cos(measured - angle)) });
    }
    const migrated = [];
    for (const [version, angle] of [[15, -.92], [15, .2], [16, -.92], [15, undefined]]) {
      localStorage.setItem('florrbt.web.settings', JSON.stringify({ version,
        clientConfig: { dandeMissileAngle: angle, dandeMissileScale: 3, dandeMissileOffset: .25 } }));
      loadClientSettings();
      migrated.push({ version, original: angle ?? null, angle: state.clientConfig.dandeMissileAngle,
        scale: state.clientConfig.dandeMissileScale, offset: state.clientConfig.dandeMissileOffset });
    }
    return { directions, migrated, defaultAngle: defaultClientConfig.dandeMissileAngle };
  }, renderer);
  assert(result.directions.every(direction => Math.abs(direction.error) < .015), JSON.stringify(result.directions));
  assert.equal(result.migrated[0].angle, result.defaultAngle, 'the previous default is upgraded');
  assert.equal(result.migrated[1].angle, .2, 'an intentional custom calibration is preserved');
  assert.equal(result.migrated[2].angle, -.92, 'new-version custom calibration is preserved');
  assert.equal(result.migrated[3].angle, result.defaultAngle, 'missing saved calibration uses the new default');
  assert(result.migrated.every(saved => saved.scale === 3 && saved.offset === .25));
  console.log('PASS Dandelion radial orientation in five directions and saved-angle migration', JSON.stringify(result));
} finally {
  await browser.close();
}
