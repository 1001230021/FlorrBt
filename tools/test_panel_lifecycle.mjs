// 运行完整客户端：被动同步不得开窗；模态输入阻断与 Esc 统一关闭。
import assert from 'node:assert/strict';
import { readFile, mkdir } from 'node:fs/promises';
import { resolve, extname, sep } from 'node:path';
import { fileURLToPath } from 'node:url';
import { chromium } from '../build/render-qa/node_modules/playwright-core/index.mjs';

const root=fileURLToPath(new URL('..',import.meta.url)),web=resolve(root,'web');
const output = resolve(root, 'build/render-qa/panel-lifecycle');
await mkdir(output, {recursive:true});
const helper=`\nexport function __panelLifecycle(){return {state,ui,roomConfigPanel,roomConfigClient,receiveBytes,
flushInput,readMoveInput,closeTopPanel,setEmailBindingPanel};}\n`;
const browser=await chromium.launch({headless:true,
  executablePath:process.env.FLORRBT_BROWSER_EXECUTABLE||'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe'});
try {
  const page=await browser.newPage({viewport:{width:1280,height:800}}),errors=[];
  page.on('pageerror',error=>errors.push(error.message));
  await page.addInitScript(()=>{
    localStorage.clear();
    const frames = new Map();
    let nextFrame = 0;
    window.requestAnimationFrame = callback => { const id = ++nextFrame; frames.set(id, callback); return id; };
    window.cancelAnimationFrame = id => frames.delete(id);
    window.flushUiFrames = () => {
      const due = [...frames.values()]; frames.clear();
      for (const callback of due) if (callback.name !== 'tick') callback(performance.now());
    };
    window.WebSocket=class extends EventTarget {
      static OPEN=1; constructor(){super();this.readyState=3;} send(){} close(){}
    };
  });
  await page.route('**/*',async route=>{
    const url=new URL(route.request().url());
    if(url.hostname!=='panel-lifecycle.local')return route.abort();
    const base=url.pathname.startsWith('/data/')?root:web;
    const path=resolve(base,'.'+decodeURIComponent(url.pathname==='/'?'/index.html':url.pathname));
    if(!path.startsWith(base+sep))return route.abort();
    try {
      let body=await readFile(path);
      if(url.pathname==='/src/game.js')body=Buffer.from(body.toString('utf8')+helper);
      return route.fulfill({body,contentType:({'.js':'application/javascript','.html':'text/html; charset=utf-8',
        '.css':'text/css','.json':'application/json','.tmj':'application/json','.tsj':'application/json',
        '.svg':'image/svg+xml','.ttf':'font/ttf'})[extname(path)]||'application/octet-stream'});
    }catch{return route.fulfill({status:404,body:'Missing fixture resource'});}
  });
  await page.goto('http://panel-lifecycle.local/');
  const result=await page.evaluate(async()=>{
    const api=(await import('/src/game.js')).__panelLifecycle();
    const {refreshClientFeatures}=await import('/src/client_features.js');
    const packets=[];
    api.state.ws={readyState:1,send:bytes=>packets.push(Array.from(bytes)),close(){}};
    api.state.connected=api.state.authenticated=true;
    api.state.ownerEntityId=42;
    const owner={snapshot:{entityId:42,entityType:1,entityGeneration:'0000000000000001',flags:0},renderPos:{x:0,y:0}};
    api.state.entities.set(42,owner);
    document.activeElement?.blur();
    const schema={v:1,revision:0,groups:[{id:'room',label:'房间'}],
      fields:[{path:'room.min_players',type:'int',group:'room',label:'人数',default:'1'}],collections:[]};
    const state={v:1,revision:0,values:{'room.min_players':{effective:'1'}},canEdit:true,started:false};
    const passive=[];
    for(let world=1;world<=3;world++) {
      const name=new TextEncoder().encode('data/maps/test.tmj'),body=new Uint8Array(32+name.length),view=new DataView(body.buffer);
      let i=1;view.setUint32(i,1,true);i+=4;view.setBigUint64(i,1n,true);i+=8;view.setUint32(i,42,true);i+=4;
      body[i++]=20;view.setUint32(i,world,true);i+=4;view.setBigUint64(i,BigInt(world),true);i+=8;
      body[i++]=name.length;body.set(name,i);i+=name.length;body[i]=0;
      const framed=new Uint8Array(body.length+2);framed[0]=body.length&255;framed[1]=body.length>>8;framed.set(body,2);
      api.receiveBytes(framed);
      api.roomConfigClient.handle('schema',schema);api.roomConfigClient.handle('state',state);
      refreshClientFeatures();
      passive.push({open:api.state.roomConfigOpen,visible:api.roomConfigPanel.isOpen()});
    }
    api.state.entities.set(42,owner);
    api.state.movementMode='keyboard';api.state.moveVector={x:1,y:0};api.state.sendTimer=1;
    api.flushInput(.05);
    const moving=packets.filter(p=>p[0]===0xf8).at(-1);
    const beforeOpen=packets.length;
    api.roomConfigPanel.show();
    const neutral=packets.slice(beforeOpen).find(p=>p.length===3&&p[0]===0);
    api.state.moveVector={x:1,y:1};api.state.sendTimer=1;api.flushInput(.05);
    const locked=packets.filter(p=>p[0]===0xf8).at(-1);
    const keyboard=api.readMoveInput();api.state.movementMode='mouse';
    const mouse=api.readMoveInput();
    const mobile=api.ui.mobileControls;
    api.ui.mobileControls={hasMovement:()=>true,getMove:()=>({x:1,y:0}),isMobileMode:()=>true};
    const touch=api.readMoveInput();api.ui.mobileControls=mobile;
    window.panelLifecycle=api;
    return {passive,moving,neutral,locked,keyboard,mouse,touch,main:api.ui.panelManager.isAnyOpen('main')};
  });
  assert.ok(result.passive.every(entry=>!entry.open&&!entry.visible),JSON.stringify(result.passive));
  assert.ok(result.moving?.[13]||result.moving?.[14],'keyboard movement works before opening cfg');
  assert.deepEqual(result.neutral,[0,0,0],'opening cfg immediately queues a stop frame');
  assert.deepEqual(result.locked.slice(13,15),[0,0]);
  assert.deepEqual(result.keyboard,{x:0,y:0});assert.deepEqual(result.mouse,{x:0,y:0});
  assert.deepEqual(result.touch,{x:0,y:0});assert.equal(result.main,true);
  await page.locator('.room-config-control input').focus();
  await page.keyboard.press('w');
  await page.keyboard.press('Escape');
  assert.equal(await page.evaluate(()=>window.panelLifecycle.state.roomConfigOpen),false);
  assert.equal(await page.evaluate(()=>window.panelLifecycle.state.settingsOpen),false,'same Esc must not reopen settings');
  for(const panel of ['settingsUi','backpackUiPanel','craftUiPanel','talentUiPanel']) {
    await page.evaluate(key=>window.panelLifecycle.ui[key].setOpen(true),panel);
    await page.keyboard.press('Escape');
    assert.equal(await page.evaluate(key=>window.panelLifecycle.ui[key].isOpen(),panel),false,panel);
  }
  const talentButton = await page.evaluate(async () => {
    const {state} = window.panelLifecycle;
    const {applyClientFeatures} = await import('/src/client_features.js');
    const decimal = value => BigInt('0x' + value).toString();
    const applied = applyClientFeatures({schema:1, revision:1,
      session:decimal(state.playerSessionGeneration), world:state.worldId,
      worldGeneration:decimal(state.worldGeneration), owner:42, ownerGeneration:'1',
      features:['talent','inventory','craft'].map((key, order) => ({key, access:3, surfaces:1, order, visible:true,
        interaction:0, badge:true, title:'', icon:''}))});
    document.getElementById('quickActions').classList.remove('hidden');
    const button = document.getElementById('quickTalentBtn');
    button.click();
    const opened = state.talentOpen;
    const node = document.querySelector('.talent-node');
    const shape = getComputedStyle(node).borderRadius;
    button.click();
    return {applied, opened, closed:!state.talentOpen, shape,
      panelColor:getComputedStyle(document.getElementById('talentPanel')).backgroundColor,
      buttonColor:getComputedStyle(button).backgroundColor};
  });
  assert(talentButton.applied && talentButton.opened && talentButton.closed,
    'the talents button toggles the same panel through its registered callback');
  assert.equal(talentButton.shape, '50%', 'talents retain their circular nodes');
  assert.equal(talentButton.panelColor, 'rgb(210, 87, 91)');
  assert.equal(talentButton.buttonColor, 'rgb(233, 92, 92)');

  // Start from fully closed. The fixture freezes requestAnimationFrame, so
  // poll on a timer while the browser completes the previous exit animation.
  await page.waitForFunction(() => {
    const panel = document.getElementById('settingsPanel');
    return !panel.classList.contains('ui-panel-exiting') && getComputedStyle(panel).visibility === 'hidden';
  }, undefined, {polling: 10, timeout: 3000});
  const sliding = await page.evaluate(async () => {
    const {ui} = window.panelLifecycle;
    const panel = document.getElementById('settingsPanel');
    ui.settingsUi.setOpen(true);
    const animation = panel.getAnimations()[0];
    animation.pause(); animation.currentTime = 40;
    await new Promise(resolve => setTimeout(resolve, 20));
    const style = getComputedStyle(panel);
    const entering = {x:panel.getBoundingClientRect().x, opacity:Number(style.opacity)};
    ui.settingsUi.setOpen(false);
    const exit = panel.getAnimations()[0];
    exit.pause(); exit.currentTime = 40;
    await new Promise(resolve => setTimeout(resolve, 20));
    const leaving = {x:panel.getBoundingClientRect().x, opacity:Number(getComputedStyle(panel).opacity)};
    exit.finish(); await exit.finished;
    return {entering, leaving, hidden:getComputedStyle(panel).visibility};
  });
  assert(sliding.entering.x < -50 && sliding.entering.opacity === 1,
    `the opaque slide remains visible beyond its first few frames ${JSON.stringify(sliding)}`);
  assert(sliding.leaving.x < sliding.entering.x && sliding.leaving.opacity > 0 && sliding.leaving.opacity < 1);
  assert.equal(sliding.hidden, 'hidden');
  const lowFpsX = await page.evaluate(async () => {
    const {settingsUi} = window.panelLifecycle.ui;
    const panel = document.getElementById('settingsPanel');
    document.body.classList.add('low-fps');
    settingsUi.setOpen(true);
    const slide = panel.getAnimations()[0];
    slide.pause(); slide.currentTime = 40;
    const x = panel.getBoundingClientRect().x;
    slide.finish(); await slide.finished;
    settingsUi.setOpen(false);
    const exit = panel.getAnimations()[0];
    exit.finish(); await exit.finished;
    document.body.classList.remove('low-fps');
    return x;
  });
  assert(lowFpsX < sliding.entering.x, 'low FPS distributes travel over more frames');
  // A console search is a child view. Escape returns to the console first.
  await page.evaluate(() => window.panelLifecycle.ui.consoleUi.toggle(true));
  await page.keyboard.press('Control+f');
  await page.keyboard.press('Escape');
  assert.equal(await page.evaluate(() => window.panelLifecycle.state.consoleOpen), true);
  await page.keyboard.press('Escape');
  assert.equal(await page.evaluate(() => window.panelLifecycle.state.consoleOpen), false);

  // The slider is drawn above the console, which is drawn above the main panel.
  await page.evaluate(async () => {
    const api = window.panelLifecycle;
    api.ui.backpackUiPanel.setOpen(true);
    api.ui.consoleUi.toggle(true);
    api.state.slider = { name: 'view_zoom', min: 1, max: 100, step: 1 };
    (await import('/src/game.js')).renderSliderPanel();
  });
  await page.keyboard.press('Escape');
  assert.equal(await page.evaluate(() => window.panelLifecycle.state.slider), null);
  assert.equal(await page.evaluate(() => window.panelLifecycle.state.consoleOpen), true);
  await page.keyboard.press('Escape');
  assert.equal(await page.evaluate(() => window.panelLifecycle.state.consoleOpen), false);
  assert.equal(await page.evaluate(() => window.panelLifecycle.state.backpackOpen), true);
  await page.keyboard.press('Escape');
  assert.equal(await page.evaluate(() => window.panelLifecycle.state.backpackOpen), false);

  // Centered windows retain their layout transform throughout a reversible animation.
  const center = await page.evaluate(async () => {
    const { roomConfigPanel } = window.panelLifecycle;
    const root = roomConfigPanel.element;
    roomConfigPanel.show();
    root.getAnimations()[0].currentTime = 80;
    const entering = getComputedStyle(root);
    const scale = parseFloat(entering.scale);
    const transform = entering.transform;
    roomConfigPanel.hide();
    const reversing = parseFloat(getComputedStyle(root).scale);
    roomConfigPanel.show();
    await Promise.all(root.getAnimations().map(animation => animation.finished));
    const rect = root.getBoundingClientRect();
    return { scale, reversing, transform, x: rect.x + rect.width / 2, y: rect.y + rect.height / 2 };
  });
  assert(center.scale > .9 && center.scale < 1);
  assert(Math.abs(center.scale - center.reversing) < .005, 'reversal starts at the displayed pose');
  assert.match(center.transform, /^matrix\(/);
  assert(Math.abs(center.x - 640) < 1 && Math.abs(center.y - 400) < 1);
  await page.keyboard.press('Escape');

  for (const viewport of [{width:1280,height:800}, {width:390,height:844}, {width:844,height:390}]) {
    await page.setViewportSize(viewport);
    const edges = await page.evaluate(async () => {
      const api = window.panelLifecycle;
      const { calculateUiLayout, writeUiLayoutVariables } = await import('/src/ui_layout.js');
      const layout = calculateUiLayout({width:innerWidth,height:innerHeight,mobile:innerWidth < 900});
      writeUiLayoutVariables(document.documentElement, layout);
      document.body.classList.toggle('mobile-ui', layout.mobile);
      document.body.style.setProperty('--mobile-vv-height', `${innerHeight}px`);
      api.ui.settingsUi.setOpen(true);
      const root = document.getElementById('settingsPanel');
      await Promise.all(root.getAnimations().map(animation => animation.finished));
      const box = root.getBoundingClientRect(), toolbar = document.getElementById('topLeftActions').getBoundingClientRect();
      return { top:layout.top, mobile:layout.mobile, x:box.x, right:box.right, bottom:box.bottom, toolbarX:toolbar.x, toolbarY:toolbar.y,
        panelLayer:parseInt(getComputedStyle(root).zIndex), homeLayer:parseInt(getComputedStyle(document.getElementById('authPanel')).zIndex) };
    });
    assert(Math.abs(edges.x - (edges.mobile ? 0 : edges.top.x)) < 1 && edges.right <= viewport.width + 1);
    assert(edges.bottom <= viewport.height + 1);
    assert(Math.abs(edges.toolbarX - edges.top.x) < 1 && Math.abs(edges.toolbarY - edges.top.y) < 1);
    assert(edges.panelLayer > edges.homeLayer, 'open panels cover the centered start menu');
    const cards = await page.evaluate(async () => {
      const petal = await import('/src/petal_info.js');
      const codex = await import('/src/ui_codex.js');
      const {PETAL_IDS, MOB_IDS} = await import('/src/generated_ids.js');
      const {state} = window.panelLifecycle;
      const inspect = element => {
        const bounds = element.getBoundingClientRect(), style = getComputedStyle(element);
        return {left:bounds.left, right:bounds.right, top:bounds.top, bottom:bounds.bottom,
          background:style.backgroundColor, fontSize:style.fontSize, opacity:Number(style.opacity), visibility:style.visibility};
      };
      petal.showPetalInfoTooltip(PETAL_IDS.phantom_bandage, 3, {clientX:innerWidth-4, clientY:innerHeight-4});
      const petalCard = document.getElementById('petalInfoTooltip');
      getComputedStyle(petalCard).opacity;
      window.flushUiFrames(); window.flushUiFrames();
      const petalAnimation = petalCard.getAnimations()[0];
      const floating = !!petalAnimation && petalAnimation.effect.getKeyframes().some(frame => frame.transform !== 'none');
      await Promise.all(petalCard.getAnimations().map(animation => animation.finished));
      petal.movePetalInfoTooltip({clientX:innerWidth-4, clientY:innerHeight-4});
      const petalResult = inspect(petalCard);
      const petalTitle = getComputedStyle(petalCard.querySelector('.petal-info-title')).fontSize;
      petal.hidePetalInfoTooltip();
      const key = codex.codexKey(MOB_IDS.beetle, 3);
      state.codex.set(key, 1);
      state.codexLoot.set(key, [{petalType:PETAL_IDS.basic,dropRarity:1,dropRate:.5}]);
      codex.toggleCodex(true);
      await Promise.all(document.getElementById('codexPanel').getAnimations().map(animation => animation.finished));
      for (let frame = 0; frame < 4; frame++) window.flushUiFrames();
      const cell = document.querySelector(`.codex-cell[data-mob-type="${MOB_IDS.beetle}"][data-rarity="3"]`);
      codex.moveCodexDetail({target:cell});
      const mobCard = document.getElementById('codexDetail');
      getComputedStyle(mobCard).opacity;
      window.flushUiFrames(); window.flushUiFrames();
      await Promise.all(mobCard.getAnimations().map(animation => animation.finished));
      codex.moveCodexDetail({target:cell});
      const mobResult = inspect(mobCard);
      const mobTitle = getComputedStyle(mobCard.querySelector('.codex-detail-title')).fontSize;
      const loot = mobCard.querySelector('.codex-loot-rate').textContent;
      return {petal:petalResult, mob:mobResult, petalTitle, mobTitle, floating, loot};
    });
    for (const card of [cards.petal, cards.mob]) {
      assert(card.left >= 7 && card.right <= viewport.width-7);
      assert(card.top >= 7 && card.bottom <= viewport.height-7);
      assert.equal(card.background, 'rgba(0, 0, 0, 0.6)');
      assert.equal(card.fontSize, '14px');
      assert.equal(card.opacity, 1, 'the description card is actually painted');
      assert.equal(card.visibility, 'visible');
    }
    assert.equal(cards.petalTitle, '24px');
    assert.equal(cards.mobTitle, '18px');
    assert(cards.floating, 'description cards retain their floating transition');
    assert.equal(cards.loot, '50.0%');
    await page.screenshot({path:resolve(output, `${viewport.width}x${viewport.height}.png`)});
    await page.evaluate(async () => (await import('/src/ui_codex.js')).toggleCodex(false));
  }
  await page.emulateMedia({reducedMotion:'reduce'});
  for (const [field, panelId, buttonId, axis] of [
    ['settingsUi', 'settingsPanel', 'topSettingsBtn', 'x'],
    ['backpackUiPanel', 'backpackPanel', 'quickBackpackBtn', 'y'],
  ]) {
    const playback = await page.evaluate(async ({field, panelId, buttonId, axis}) => {
      const {ui} = window.panelLifecycle;
      const panel = document.getElementById(panelId);
      ui[field].setOpen(false);
      await Promise.all(panel.getAnimations().map(animation => animation.finished));
      document.getElementById(buttonId).click();
      const animation = panel.getAnimations()[0];
      if (!animation) return {missing:true};
      const sample = () => panel.getBoundingClientRect()[axis];
      animation.pause(); animation.currentTime = 30;
      await new Promise(resolve => setTimeout(resolve, 20));
      const early = sample();
      animation.currentTime = 100;
      await new Promise(resolve => setTimeout(resolve, 20));
      const later = sample();
      animation.play();
      await new Promise(resolve => setTimeout(resolve, 40));
      const playing = animation.currentTime > 100;
      await animation.finished;
      return {early, later, playing, reduced:matchMedia('(prefers-reduced-motion: reduce)').matches};
    }, {field, panelId, buttonId, axis});
    assert(!playback.missing && playback.playing && playback.reduced, `${panelId} plays under reduced motion`);
    assert(Math.abs(playback.later - playback.early) <= 12, `${panelId} limits travel with reduced motion`);
    await page.keyboard.press('Escape');
  }
  await page.evaluate(() => window.panelLifecycle.setEmailBindingPanel(true, {required:true}));
  await page.keyboard.press('Escape');
  const bindingBack = await page.evaluate(() => {
    const {state} = window.panelLifecycle;
    return {open:state.emailBindingPanelOpen, required:state.emailBindingRequired, authenticated:state.authenticated};
  });
  assert.deepEqual(bindingBack, {open:false,required:false,authenticated:false}, 'Esc returns from required binding to login');
  assert.deepEqual(errors,[]);
  console.log('PASS full client: passive config, input blocking, Escape layers, reversible slides, talents button and circular style, desktop/mobile description cards, panel playback under reduced motion');
}finally{await browser.close();}
