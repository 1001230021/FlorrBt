// 真实浏览器验证等待房配置面板：控件生成、滑块只提交一次、只读与错误定位。
// 全部本地路由与假 send，不连接服务器、不读写账号。
import assert from 'node:assert/strict';
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { extname, resolve, sep } from 'node:path';
import { fileURLToPath } from 'node:url';
import { chromium } from '../build/render-qa/node_modules/playwright-core/index.mjs';

const webRoot = fileURLToPath(new URL('../web', import.meta.url));
const repoRoot = fileURLToPath(new URL('..', import.meta.url));
const mime = { '.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript',
  '.css': 'text/css', '.json': 'application/json', '.svg': 'image/svg+xml', '.tmj': 'application/json',
  '.tsj': 'application/json', '.png': 'image/png' };

const fixture = `<!doctype html><html><head><meta charset="utf-8">
<link rel="stylesheet" href="/styles.css"></head><body class="florr-ui">
<section id="quickActions" class="quick-actions"><button id="quickRoomConfigBtn"
  class="quick-action quick-action-room-config"></button></section><div id="out"></div>
<script type="module">
import { createRoomConfigPanel } from '/src/room_config_ui.js';
import { createRoomConfigClient } from '/src/room_config_client.js';
const sends = [];
const schema = { v:1, controller:'pvp',
  groups:[{id:'room',label:'房间',order:0},{id:'controller',label:'玩法',order:10}],
  fields:[
    {path:'room.map',type:'enum',label:'地图',description:'房间地图',group:'room',order:0,default:'data/maps/test.tmj',
     options:[{value:'data/maps/test.tmj',label:'test'},{value:'data/maps/garden.tmj',label:'garden'}]},
    {path:'controller.start_team',type:'int',label:'阵营',control:'slider',min:2,max:254,step:1,default:'2',group:'controller',order:0},
    {path:'controller.spectator_team',type:'int',label:'观战',min:1,max:255,step:1,default:'255',group:'controller',order:10},
    {path:'controller.lock_loadout',type:'bool',label:'锁定装备',group:'controller',order:20,default:'0'},
  ],
  collections:[
    {path:'controller.entries',label:'生物',maxItems:32,itemLabel:'{player|默认AI} · {mob} <{rarity}> {team}',
     fields:[
       {name:'player',type:'enum',source:'players',label:'玩家'},
       {name:'team',type:'int',min:0,max:15,step:1,label:'队伍'},
       {name:'mob',type:'enum',label:'生物',options:[{value:'Beetle',label:'Beetle'},{value:'Hornet',label:'Hornet'}]},
       {name:'rarity',type:'enum',label:'实际品质',options:[{value:'Common',label:'Common'},{value:'Super',label:'Super'}]},
       {name:'x',type:'float',label:'X'},
       {name:'y',type:'float',label:'Y'},
     ]},
  ]};
const state = { v:1, revision:3, started:false, canEdit:true, canStart:true,
  players:['alice','bob'],
  values:{ 'room.map':{effective:'data/maps/test.tmj',source:'explicit'},
           'controller.start_team':{effective:'2',source:'config-default'},
           'controller.spectator_team':{effective:'255',source:'config-default'},
           'controller.lock_loadout':{effective:'0',source:'config-default'},
           'controller.entries':{effective:JSON.stringify([
             {player:'',team:2,mob:'Beetle',rarity:'Super',x:100,y:200},
           ]),source:'explicit'} } };
const client = createRoomConfigClient({ send: bytes => { sends.push(bytes); return true; },
  onUpdate: ({ schema: nextSchema, state: nextState }) => panel?.render(nextSchema, nextState) });
let panel = null;
panel = createRoomConfigPanel({
  onApply: changes => client.apply(changes),
  onReset: paths => client.apply(paths.map(path => ({ path, reset: true }))),
});
client.handle('schema', schema); client.handle('state', state);
panel.show();
window.fixture = { panel, client, sends, schema, state,
  rerender(nextState) { panel.render(schema, nextState); },
  accept(values, revision) {
    state.revision = revision;
    Object.assign(state.values, values);
    panel.render(schema, state);
  },
  result(r) { panel.setResult(r); } };
</script></body></html>`;

const server = createServer(async (req, res) => {
  try {
    const url = new URL(req.url, 'http://local');
    if (url.pathname === '/fixture') { res.setHeader('Content-Type', 'text/html'); res.end(fixture); return; }
    const pathname = decodeURIComponent(url.pathname);
    // 地图资源从仓库根读取，其余静态文件来自 web/。
    const base = resolve(pathname.startsWith('/data/') ? repoRoot : webRoot);
    const target = resolve(base, '.' + pathname);
    if (!target.startsWith(base + sep)) { res.statusCode = 403; res.end(); return; }
    const data = await readFile(target);
    res.setHeader('Content-Type', mime[extname(target)] || 'application/octet-stream');
    res.end(data);
  } catch { res.statusCode = 404; res.end(); }
});
await new Promise(ok => server.listen(0, '127.0.0.1', ok));
const url = `http://127.0.0.1:${server.address().port}/fixture`;

const browser = await chromium.launch({ headless: true,
  executablePath: process.env.FLORRBT_BROWSER_EXECUTABLE || 'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe' });
try {
  const page = await browser.newPage({ viewport: { width: 1280, height: 720 } });
  await page.goto(url, { waitUntil: 'load' });
  await page.waitForFunction(() => window.fixture);

  const quickButton = await page.evaluate(() => {
    const button = document.getElementById('quickRoomConfigBtn');
    const style = getComputedStyle(button);
    return { background: style.backgroundImage, width: style.width, height: style.height };
  });
  assert.match(quickButton.background, /settings\.svg/, 'cfg quick action reuses the settings gear');
  assert.equal(quickButton.width, '56px');
  assert.equal(quickButton.height, '56px');

  const controls = await page.evaluate(() => ({
    selects: document.querySelectorAll('.room-config-control select').length,
    ranges: document.querySelectorAll('.room-config-control input[type=range]').length,
    checks: document.querySelectorAll('.room-config-control input[type=checkbox]').length,
    numbers: document.querySelectorAll('.room-config-control input[type=number]').length,
    options: document.querySelectorAll('.room-config-control select option').length,
    groups: document.querySelectorAll('.room-config-group').length,
  }));
  assert.equal(controls.selects, 1, 'map select rendered');
  assert.equal(controls.options, 2, 'map options rendered');
  assert.equal(controls.ranges, 1, 'slider rendered for ranged int');
  assert.equal(controls.numbers, 2, 'two numeric fields');
  assert.equal(controls.checks, 1, 'bool rendered as checkbox');
  assert.equal(controls.groups, 2, 'two groups rendered');

  // 拖动多次只在松手时标记一次；点击应用只发一个请求，值取最后一次。
  const range = page.locator('.room-config-row[data-path="controller.start_team"] input[type=range]');
  for (const value of [5, 6, 7, 9]) {
    await range.evaluate((el, v) => { el.value = v; el.dispatchEvent(new Event('input', { bubbles: true })); }, value);
  }
  await range.evaluate(el => el.dispatchEvent(new Event('change', { bubbles: true })));
  await page.locator('.room-config-panel .room-config-apply').click();
  const applied = await page.evaluate(() => {
    const bytes = window.fixture.sends.at(-1);
    const body = new TextDecoder().decode(bytes.subarray(3));
    return { count: window.fixture.sends.length, request: JSON.parse(body) };
  });
  assert.equal(applied.count, 1, 'one request per apply');
  assert.equal(applied.request.expectedRevision, 3);
  assert.deepEqual(applied.request.changes, [{ path: 'controller.start_team', value: '9' }]);

  // 服务端广播新状态后，基线随之更新，下一次只提交新的改动。
  await page.evaluate(() => window.fixture.accept({ 'controller.start_team': { effective: '9', source: 'explicit' } }, 4));

  // 枚举改动与数值改动可以合并进同一次提交。
  await page.locator('.room-config-row[data-path="room.map"] select').selectOption('data/maps/garden.tmj');
  await page.locator('.room-config-row[data-path="controller.spectator_team"] input[type=number]').fill('10');
  await page.locator('.room-config-row[data-path="controller.spectator_team"] input[type=number]').dispatchEvent('change');
  await page.locator('.room-config-panel .room-config-apply').click();
  const merged = await page.evaluate(() => JSON.parse(new TextDecoder().decode(window.fixture.sends.at(-1).subarray(3))));
  assert.equal(merged.changes.length, 2, 'enum and numeric edits merged');
  const paths = merged.changes.map(change => change.path).sort();
  assert.deepEqual(paths, ['controller.spectator_team', 'room.map']);

  // 恢复默认发送 reset，而不是当前值。
  await page.locator('.room-config-row[data-path="controller.start_team"] .room-config-reset').click();
  const reset = await page.evaluate(() => JSON.parse(new TextDecoder().decode(window.fixture.sends.at(-1).subarray(3))));
  assert.deepEqual(reset.changes, [{ path: 'controller.start_team', reset: true }]);

  // 集合：列表摘要、子编辑界面、增删合并成一次整表提交。
  const summaries = await page.locator('.room-config-collection .room-config-entry-summary').allInnerTexts();
  assert.equal(summaries.length, 1);
  assert.match(summaries[0], /默认AI/);
  assert.match(summaries[0], /Beetle/);
  assert.match(summaries[0], /T2/);

  await page.locator('.room-config-entry-edit').click();
  assert.equal(await page.locator('.room-config-item-head').count(), 1);
  // 玩家选项来自 state.players，且包含“默认AI”。
  const playerOptions = await page.locator('.room-config-row[data-field="player"] select option').allInnerTexts();
  assert.deepEqual(playerOptions, ['默认AI', 'alice', 'bob']);
  await page.locator('.room-config-row[data-field="team"] input[type=number]').fill('3');

  // 坐标：在目标地图缩略图上点选，换算成地图像素写回数值字段。
  await page.locator('.room-config-pick').click();
  const mapCanvas = page.locator('.room-config-map-canvas');
  await mapCanvas.waitFor({ state: 'visible' });
  await page.waitForFunction(() => {
    const canvas = document.querySelector('.room-config-map-canvas');
    const status = document.querySelector('.room-config-map-status');
    return canvas && canvas.width > 1 && status?.textContent.includes('点击');
  }).catch(async error => {
    console.log('picker status:', await page.locator('.room-config-map-status').innerText());
    throw error;
  });
  const mapBox = await mapCanvas.boundingBox();
  await page.mouse.click(mapBox.x + mapBox.width / 2, mapBox.y + mapBox.height / 2);
  assert.match(await page.locator('.room-config-map-value').innerText(), /X \d+ · Y \d+/);
  await page.locator('.room-config-map-confirm').click();
  const pickedX = Number(await page.locator('.room-config-row[data-field="x"] input').inputValue());
  const pickedY = Number(await page.locator('.room-config-row[data-field="y"] input').inputValue());
  // test.tmj 为 16×16 格、每格 512px，中心点约 4096。
  assert.ok(Math.abs(pickedX - 4096) < 256, `picked x ${pickedX}`);
  assert.ok(Math.abs(pickedY - 4096) < 256, `picked y ${pickedY}`);
  // 选点后面板重建，之前的队伍修改仍然保留。
  assert.equal(await page.locator('.room-config-row[data-field="team"] input[type=number]').inputValue(), '3');

  await page.locator('.room-config-back').click();
  assert.match(await page.locator('.room-config-entry-summary').first().innerText(), /T3/);

  // 添加一条后整表提交，而不是逐字段提交。
  await page.locator('.room-config-add').click();
  assert.equal(await page.locator('.room-config-entry-summary').count(), 2);
  await page.locator('.room-config-panel .room-config-apply').click();
  const collectionChange = await page.evaluate(() =>
    JSON.parse(new TextDecoder().decode(window.fixture.sends.at(-1).subarray(3))).changes);
  assert.equal(collectionChange.length, 1);
  assert.equal(collectionChange[0].path, 'controller.entries');
  const submitted = JSON.parse(collectionChange[0].value);
  assert.equal(submitted.length, 2);
  assert.equal(submitted[0].team, 3);
  assert.ok(Math.abs(submitted[0].x - 4096) < 256, `submitted x ${submitted[0].x}`);
  assert.equal(submitted[1].mob, 'Beetle');
  // 新增条目必须是数值坐标，否则服务端整表会拒绝。
  assert.equal(typeof submitted[1].x, 'number');
  assert.equal(typeof submitted[1].y, 'number');
  assert.equal(submitted[1].team, 0);

  // 删除条目同样只影响草稿，直到再次应用。
  await page.locator('.room-config-entry-remove').first().click();
  assert.equal(await page.locator('.room-config-entry-summary').count(), 1);

  // 只读：所有控件禁用，应用按钮禁用。
  await page.evaluate(() => window.fixture.rerender({ ...window.fixture.state, canEdit: false }));
  assert.equal(await page.locator('.room-config-panel .room-config-apply').isDisabled(), true);
  assert.equal(await page.locator('.room-config-row[data-path="room.map"] select').isDisabled(), true);
  assert.equal(await page.locator('.room-config-row[data-path="controller.start_team"] input[type=range]').isDisabled(), true);

  // 字段错误定位到对应行，不清空其它状态。
  await page.evaluate(() => window.fixture.result({ accepted: false,
    errors: [{ path: 'controller.start_team', code: 2, message: '观战阵营冲突' }] }));
  assert.equal(await page.locator('.room-config-row[data-path="controller.start_team"].error').count(), 1);
  assert.match(await page.locator('.room-config-status').innerText(), /观战阵营冲突/);

  console.log('PASS room config panel: controls, single slider commit, merged apply, reset, errors, collection sub-editor and map picking');
} finally {
  await browser.close();
  server.close();
}
