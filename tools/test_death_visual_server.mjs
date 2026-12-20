// Manual browser fixture for Mirasim. Uses production markup, CSS, card SVGs
// and flower rendering; no game account or websocket is opened.
// Run: node tools/test_death_visual_server.mjs
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { resolve, extname, sep } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = fileURLToPath(new URL('../web', import.meta.url));
const original = await readFile(resolve(root, 'index.html'), 'utf8');
const section = id => original.match(new RegExp(`<section\\s+id="${id}"[\\s\\S]*?</section>`))[0];
const fixture = `<!doctype html><html><head><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Death visual fixture</title>
${['styles', 'mobile', 'layout', 'ui_theme'].map(name => `<link rel="stylesheet" href="/${name}.css">`).join('')}
<style>body { background:#d8c793; } .fixture-scene { position:fixed; inset:0; overflow:hidden; }
.fixture-scene img { position:absolute; width:30vw; height:45vh; object-fit:contain; }
.fixture-scene img:nth-child(1) { left:6%; top:16%; transform:rotate(18deg); }
.fixture-scene img:nth-child(2) { left:39%; top:10%; transform:rotate(-18deg); }
.fixture-scene img:nth-child(3) { left:68%; top:38%; transform:rotate(29deg); }
.fixture-scene img:nth-child(4) { left:23%; top:65%; transform:rotate(-12deg); }
</style></head><body class="florr-ui"><canvas id="game" class="hidden"></canvas>
<div class="fixture-scene"><img src="/assets/beetle.svg"><img src="/assets/expansion/mobs/scorpion.svg">
<img src="/assets/beetle.svg"><img src="/assets/expansion/mobs/scorpion.svg"></div>
${['deathOverlay', 'topLeftActions', 'slotsPanel'].map(section).join('')}
<script type="module" src="/test_death_visual_fixture.js"></script></body></html>`;

const script = `
import { calculateUiLayout, writeUiLayoutVariables } from '/src/ui_layout.js';
import { drawDeathPortrait } from '/src/death_portrait.js';
import { deathOverlayPose } from '/src/death_presentation.js';
import { drawExpansionEquipment } from '/src/entity_presentation.js';
import { PETAL_IDS } from '/src/generated_ids.js';
import { makePetalStack, getPetalIconPath } from '/src/petal_info.js';
import { installUiTextures, whenVisualReady } from '/src/visual_assets.js';
import { getPetalTexture } from '/src/petal_svg.js';
import { initI18n } from '/src/i18n.js';
await initI18n('en');
installUiTextures(document.documentElement);
const params = new URLSearchParams(location.search);
document.body.classList.toggle('mobile-ui', params.has('mobile'));
for (const id of ['deathOverlay', 'topLeftActions', 'slotsPanel']) document.getElementById(id).classList.remove('hidden');
const overlay = document.getElementById('deathOverlay');
overlay.classList.add('ui-motion-target');
if (!document.getElementById('returnMenuBtn')) {
  const exit = document.createElement('button'); exit.id = 'returnMenuBtn';
  exit.className = 'top-action top-action-exit'; exit.textContent = '×';
  exit.setAttribute('aria-label', 'Return to menu'); document.getElementById('topLeftActions').append(exit);
}
document.getElementById('returnMenuBtn').classList.remove('hidden');
const names = ['sawblade','coin','sawblade','sawblade','bandage','battery','battery','leaf','pearl','air'];
const slots = names.map(name => ({ petalType: PETAL_IDS[name], rarity: 8, copies: [{state:0}] }));
// Fixture-only last-living-frame positions; production captures real entities.
const summary = { portrait: { flowerRadius: 25, attachments: {bandage:true}, states:[], petals:
  slots.filter(slot => ![PETAL_IDS.bandage,PETAL_IDS.air].includes(slot.petalType)).map((slot,index) => {
    const theta = -Math.PI/2 + index*Math.PI/4;
    return { petalType:slot.petalType,rarity:slot.rarity,x:Math.cos(theta)*54,y:Math.sin(theta)*34,
      angle:0,radius:19,alpha:1 };
  }) } };
if (params.has('equipment')) summary.portrait.equipment = {
  primarySlots: ['cutter','pharaoh_crown','champion_crown','mecha_antennae','paranormal_goggles']
    .map(name => ({petalType:PETAL_IDS[name],rarity:8,copies:[{state:0}]})),
  timeSeconds: 12.375,
};
const images = new Map(slots.map(slot => [slot.petalType,
  getPetalTexture(getPetalIconPath(slot.petalType, slot.rarity, {live:true}), 'live')]));
const bandage = getPetalTexture(getPetalIconPath(PETAL_IDS.bandage), 'bandage-overlay');
await Promise.all([...images.values(), bandage].map(whenVisualReady));
const render = () => drawDeathPortrait(document.getElementById('deathPortrait'), summary, performance.now(),
  {getImage:type => images.get(type), drawEquipment:drawExpansionEquipment,
    getAttachmentImage:kind => kind === 'bandage' ? bandage : null});
function sync() {
  const layout = calculateUiLayout({ width:innerWidth, height:innerHeight, mobile:params.has('mobile'), primaryCount:10 });
  writeUiLayoutVariables(document.documentElement, layout);
  document.body.classList.toggle('loadout-overflow', layout.loadout.scroll); render();
}
for (const [index, name] of ['iris','privet_berry','sand','mysterious_stick','cactus','ant_egg','ant_egg','pincer','privet_berry'].entries()) {
  const item = document.createElement('div'); item.className = 'death-loot-item';
  item.append(makePetalStack(PETAL_IDS[name] || PETAL_IDS.basic, index < 4 ? 8 : 6, index === 7 ? 2 : 1));
  document.getElementById('deathLoot').append(item);
}
for (const [rowId, types] of [['primarySlots',names],['secondarySlots', ['antennae','magnet','bulb',...Array(7).fill(null)]]]) {
  const row = document.getElementById(rowId);
  row.style.setProperty('--slot-count', '10');
  for (const name of types) {
    const slot = document.createElement('div'); slot.className = 'slot' + (name ? '' : ' empty');
    if (name) slot.append(makePetalStack(PETAL_IDS[name],8,1)); row.append(slot);
  }
}
document.getElementById('deathCloseBtn').addEventListener('click', () => overlay.classList.add('closed'));
document.getElementById('reviveBtn').addEventListener('click', () => overlay.classList.add('hidden'));
window.addEventListener('resize', sync); sync();
// Production draws every frame, including the asynchronous native SVG decode.
let startedAt = params.has('still') ? -1e6 : performance.now();
function frame() {
  const pose = deathOverlayPose(performance.now() - startedAt, innerHeight,
    matchMedia('(prefers-reduced-motion: reduce)').matches);
  overlay.style.setProperty('--death-entry-offset', pose.offset + 'px');
  overlay.style.setProperty('--death-shade', pose.shade);
  render(); requestAnimationFrame(frame);
} requestAnimationFrame(frame);
await document.fonts.ready;
window.deathVisual = {
  show: () => { overlay.classList.remove('hidden','closed'); startedAt = performance.now(); },
  metrics: () => {
    const ids = ['.death-card','.death-title','.death-source','.death-portrait','#reviveBtn','#deathCloseBtn','.death-loot-panel','#returnMenuBtn'];
    const boxes = Object.fromEntries(ids.map(selector => {
      const el = document.querySelector(selector), rect = el.getBoundingClientRect(), style = getComputedStyle(el);
      return [selector,{x:rect.x,y:rect.y,w:rect.width,h:rect.height,font:style.fontSize,display:style.display}];
    }));
    return {viewport:[innerWidth,innerHeight],boxes,overlay:getComputedStyle(overlay).display,
      backdrop:getComputedStyle(overlay).background,overflow:document.documentElement.scrollWidth > innerWidth};
  },
  check: () => {
    const m = window.deathVisual.metrics(), failures = [];
    const b = m.boxes, card = b['.death-card'], loot = b['.death-loot-panel'];
    if (m.overflow) failures.push('horizontal page overflow');
    if (m.overlay !== 'none') {
      for (const [selector,r] of Object.entries(b)) {
        if (r.x < 0 || r.y < 0 || r.x+r.w > innerWidth+1 || r.y+r.h > innerHeight+1) failures.push(selector+' outside viewport');
      }
      const bottom = parseFloat(getComputedStyle(overlay).paddingBottom) || 0;
      if (Math.abs(card.x+card.w/2-innerWidth/2)>1 || Math.abs(card.y+card.h/2-(innerHeight-bottom)/2)>1) failures.push('card not centered in available game area');
      if (loot.x < card.x+card.w && loot.x+loot.w > card.x && loot.y < card.y+card.h && loot.y+loot.h > card.y) failures.push('loot overlaps central card');
      if (params.has('mobile')) for (const selector of ['#reviveBtn','#deathCloseBtn','#returnMenuBtn']) {
        if (b[selector].w < 44 || b[selector].h < 44) failures.push(selector+' touch target below 44px');
      }
      if (params.has('mobile') && innerWidth>innerHeight) {
        const dock = document.getElementById('slotsPanel').getBoundingClientRect();
        if (b['#deathCloseBtn'].y+b['#deathCloseBtn'].h > dock.top-4) failures.push('Close overlaps equipment dock');
      }
    } else {
      if (document.getElementById('reviveBtn').getClientRects().length) failures.push('Continue remains after Close');
      if (document.getElementById('deathLoot').getClientRects().length) failures.push('loot remains after Close');
    }
    return {pass:!failures.length,failures,...m};
  }
};
document.title = 'Death visual fixture ready';
`;

const mime = { '.css':'text/css', '.js':'application/javascript', '.json':'application/json', '.svg':'image/svg+xml', '.ttf':'font/ttf' };
const server = createServer(async (req, res) => {
  const url = new URL(req.url, 'http://localhost');
  res.setHeader('Cache-Control', 'no-store');
  if (url.pathname === '/') { res.setHeader('Content-Type','text/html; charset=utf-8'); return res.end(fixture); }
  if (url.pathname === '/test_death_visual_fixture.js') { res.setHeader('Content-Type','application/javascript'); return res.end(script); }
  const path = resolve(root, '.' + decodeURIComponent(url.pathname));
  if (!path.startsWith(root + sep)) { res.writeHead(403); return res.end(); }
  try { const body = await readFile(path); res.setHeader('Content-Type',mime[extname(path)] || 'application/octet-stream'); res.end(body); }
  catch { res.writeHead(404); res.end(); }
});
server.listen(0, '127.0.0.1', () => console.log('Death fixture: http://127.0.0.1:' + server.address().port));
