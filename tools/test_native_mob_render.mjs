// 仅拦截本地素材请求，在真实 Edge 中运行；不启动游戏或连接正式服务。
import assert from 'node:assert/strict';
import { readFile, writeFile, mkdir } from 'node:fs/promises';
import { resolve, extname, sep } from 'node:path';
import { fileURLToPath } from 'node:url';
import { chromium } from '../build/render-qa/node_modules/playwright-core/index.mjs';

const webRoot = fileURLToPath(new URL('../web', import.meta.url));
const evidence = fileURLToPath(new URL('../artifacts/native-mob-render', import.meta.url));
await mkdir(evidence, { recursive: true });
const browser = await chromium.launch({ headless: true, executablePath:
  process.env.FLORRBT_BROWSER_EXECUTABLE || 'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe' });
const page = await browser.newPage({ viewport: { width: 1500, height: 1200 }, deviceScaleFactor: 1 });
const errors = [];
const referenceRequests = [];
const artworkOnly = process.argv.length === 2;
page.on('pageerror', error => errors.push(String(error)));
await page.route('**/*', async route => {
  const url = new URL(route.request().url());
  if (url.hostname !== 'native-mob.local') return route.abort();
  if (artworkOnly && url.pathname.endsWith('.svg')) {
    referenceRequests.push(url.pathname);
    return route.abort();
  }
  if (url.pathname === '/qa/reference.js') return route.fulfill({contentType:'application/javascript',
    body:await readFile(new URL('./fixtures/svg_reference_helpers.js', import.meta.url))});
  if (url.pathname === '/') return route.fulfill({ contentType: 'text/html', body:
    '<!doctype html><meta charset="UTF-8"><body style="margin:0;background:#658c65;color:white;font:15px sans-serif"></body>' });
  const path = resolve(webRoot, '.' + decodeURIComponent(url.pathname));
  if (!path.startsWith(webRoot + sep)) return route.abort();
  try { return route.fulfill({ body: await readFile(path), contentType:
    ({ '.js': 'application/javascript', '.html': 'text/html', '.svg': 'image/svg+xml', '.css': 'text/css' })[extname(path)] || 'application/octet-stream' }); }
  catch { return route.fulfill({ status: 404, body: 'Missing fixture resource' }); }
});
try {
  await page.goto('http://native-mob.local/');
  if (process.argv.includes('--inspect')) {
    const topology = await page.evaluate(async () => {
      const { EXPANSION_MOBS } = await import('/src/expansion_content.js');
      const all = {};
      for (const entry of EXPANSION_MOBS) {
        const cell = document.createElement('div');
        cell.style.cssText = 'display:inline-flex;flex-direction:column;align-items:center;width:185px;height:185px;vertical-align:top';
        cell.innerHTML = `<span>${entry.name}</span>${await (await fetch(entry.asset)).text()}`;
        document.body.append(cell);
        const svg = cell.querySelector('svg'); svg.style.cssText = 'width:160px;height:160px;overflow:visible';
        all[entry.key] = [...svg.querySelectorAll('path')].map((n, i) => {
          const b = n.getBBox(); return { i, fill: n.getAttribute('fill'), stroke: n.getAttribute('stroke'),
            d: n.getAttribute('d').slice(0, 65), box: [b.x, b.y, b.width, b.height].map(v => +v.toFixed(2)) };
        });
      }
      return all;
    });
    await writeFile(resolve(evidence, 'source-topology.json'), JSON.stringify(topology, null, 2));
    await page.screenshot({ path: resolve(evidence, 'original-svg.png'), fullPage: true });
    console.log('Source topology and native SVG contact sheet written.');
  } else if(process.argv.includes('--round2')) {
    const result=await page.evaluate(async()=>{
      document.body.innerHTML='<canvas id="game" hidden></canvas>';
      const {EXPANSION_MOBS}=await import('/src/expansion_content.js');
      const {MOB_IDS}=await import('/src/generated_ids.js');
      const {drawRegisteredMob,mobRig}=await import('/src/entity_presentation.js');
      const {cleanNativeMobSvg,loadReferenceImage}=await import('/qa/reference.js');
      const {prepareBeetleSprites}=await import('/src/beetle_sprite.js');
      const {ghostGeometry}=await import('/src/native_ghost_renderer.js');
      const {state}=await import('/src/app_context.js');
      const {collectSceneRenderPasses}=await import('/src/scene_passes.js');
      const canvas=document.createElement('canvas');canvas.width=1500;canvas.height=1200;document.body.append(canvas);
      const ctx=canvas.getContext('2d'),compare=[];
      const make=(id,key,pos,radius,angle=0)=>({snapshot:{entityId:id,entityGeneration:'1',entityType:MOB_IDS[key],pos,radius,flags:0,rarity:1,
        states:[],presentation:{action:0,variant:0,sequence:1,aimAngle:angle}},renderPos:pos,renderAngle:angle,motionBlend:0});
      for(const [row,key]of ['moth','fly','diver_ant'].entries()){
        const entry=EXPANSION_MOBS.find(e=>e.key===key),rig=mobRig(entry);await rig.promise;
        if(rig.error)throw new Error(rig.error);
        const original=await loadReferenceImage(entry.asset,cleanNativeMobSvg);
        const scale=2.3,offset={x:20,y:50+row*300},d=rig.definition;
        ctx.fillStyle='#fff';ctx.font='19px sans-serif';ctx.fillText(`${entry.name}: original SVG / animated rig at rest`,20,offset.y-10);
        ctx.drawImage(original,offset.x,offset.y,253,253);
        const e=make(row,key,{x:offset.x+330+d.anchor[0]*scale,y:offset.y+d.anchor[1]*scale},d.bodyRadius*scale,d.facing);
        drawRegisteredMob(ctx,e,{pos:e.renderPos,radius:e.snapshot.radius,time:0,inert:true});
        const a=ctx.getImageData(offset.x,offset.y,253,253).data,b=ctx.getImageData(offset.x+330,offset.y,253,253).data;
        let square=0;for(let i=0;i<a.length;i++)square+=(a[i]-b[i])**2;
        compare.push({key,rmse:Math.sqrt(square/a.length)});
      }
      await prepareBeetleSprites();
      const mummy=make(8,'summoned_mummy',{x:1120,y:955},42,-Math.PI*.75);
      const transparent=document.createElement('canvas');transparent.width=transparent.height=300;const clear=transparent.getContext('2d');
      mummy.renderPos={x:150,y:150};drawRegisteredMob(clear,mummy,{pos:mummy.renderPos,radius:42,time:0,inert:true});
      let green=0,yellow=0;const pixels=clear.getImageData(0,0,300,300).data;
      for(let i=0;i<pixels.length;i+=4){if(pixels[i+3]<250)continue;
        if(pixels[i+1]>pixels[i]+25&&pixels[i+1]>pixels[i+2]+40)green++;
        if(pixels[i]>200&&pixels[i+1]>160&&pixels[i+2]<120)yellow++;
      }
      ctx.drawImage(transparent,970,805);ctx.fillStyle='#fff';ctx.fillText('Summoned Mummy: original palette',920,1120);
      const ghost=EXPANSION_MOBS.find(e=>e.key==='ghost');await mobRig(ghost).promise;
      const alphas=[];
      for(const [row,action]of [0,2,8].entries()){
        const e=make(50+row,'ghost',{x:1080,y:140+row*250},78,0);e.snapshot.presentation.action=action;
        drawRegisteredMob(ctx,e,{pos:e.renderPos,radius:78,time:2+row});
        ctx.fillStyle='#fff';ctx.fillText(`Ghost: ${['neutral','attack','defend'][row]}`,980,250+row*250);
        clear.clearRect(0,0,300,300);drawRegisteredMob(clear,e,{pos:{x:150,y:150},radius:78,time:2+row});
        alphas.push(clear.getImageData(150,150,1,1).data[3]);
      }
      let maxDeviation=0,maxStep=0;
      for(let seed=0;seed<12;seed++)for(let tick=0;tick<100;tick++){
        const a=ghostGeometry(36,tick*.1,seed),b=ghostGeometry(36,tick*.1+.001,seed);
        a.points.forEach((p,i)=>{maxDeviation=Math.max(maxDeviation,Math.abs(Math.hypot(p.x,p.y)-1));
          maxStep=Math.max(maxStep,Math.hypot(p.x-b.points[i].x,p.y-b.points[i].y));});
      }
      const beetle=EXPANSION_MOBS.find(e=>e.key==='hel_beetle');await mobRig(beetle).promise;
      const teleport=[];
      for(const [column,action]of [0,6].entries()){
        const e=make(80+column,'hel_beetle',{x:160+column*350,y:1040},42,0);e.snapshot.presentation.action=action;
        clear.clearRect(0,0,300,300);drawRegisteredMob(clear,e,{pos:{x:150,y:150},radius:42,time:0});
        teleport.push([...clear.getImageData(150,150,1,1).data]);
        drawRegisteredMob(ctx,e,{pos:e.renderPos,radius:42,time:0});
      }
      ctx.fillStyle='#fff';ctx.fillText('Hel Beetle: idle / teleport (same body opacity)',20,1150);
      const helRoot=new DOMParser().parseFromString(await (await fetch('./assets/expansion/mobs/hel_centipede.svg')).text(),'image/svg+xml');
      const bodyVariants=helRoot.querySelectorAll('path').length===9?1:0;
      const shot={snapshot:{entityId:100,entityType:98,pos:{x:0,y:0},radius:10,flags:1024},renderPos:{x:0,y:0}};
      const host=make(101,'wasp',{x:0,y:0},30);state.entities=new Map([[100,shot],[101,host]]);state.ownerEntityId=-1;
      const passes=collectSceneRenderPasses({scale:1,isEntityInRenderView:()=>true});
      return {compare,mummy:{green,yellow},ghost:{alphas,maxDeviation,maxStep},teleport,helBodyVariants:bodyVariants,
        missileUnderBody:passes.underlay.includes(shot)&&passes.world.includes(host)};
    });
    assert.deepEqual(errors,[]);assert(result.compare.every(c=>c.rmse<10),JSON.stringify(result.compare));
    assert(result.mummy.green>100&&result.mummy.yellow===0,JSON.stringify(result.mummy));
    assert(result.ghost.maxDeviation>.1&&result.ghost.maxDeviation<.18&&result.ghost.maxStep<.003,JSON.stringify(result.ghost));
    assert(result.ghost.alphas.every(a=>a>=157&&a<=159));assert.deepEqual(result.teleport[0],result.teleport[1]);
    assert.equal(result.helBodyVariants,1);assert.equal(result.missileUnderBody,true);
    await page.screenshot({path:resolve(evidence,'review-round2.png')});
    await writeFile(resolve(evidence,'review-round2.json'),JSON.stringify(result,null,2));
    console.log('PASS source paint order, original Mummy palette, Ghost deformation/single alpha, teleport opacity and projectile underlay',JSON.stringify(result));
  } else if(process.argv.includes('--petals')) {
    await page.goto('http://native-mob.local/tools/native_petal_preview.html');
    await page.waitForFunction(()=>window.nativePetalPreviewReady);
    await page.waitForTimeout(1500);
    assert.deepEqual(errors,[]);
    await page.screenshot({path:resolve(evidence,'petals-and-equipment.png'),fullPage:true});
  } else {
    await page.goto('http://native-mob.local/tools/native_mob_preview.html');
    try { await page.waitForFunction(() => window.nativeMobPreview?.ready); }
    catch(error) {
      console.log(JSON.stringify({errors,state:await page.evaluate(()=>window.nativeMobPreview?.actors.map(a=>({key:a.entry.key,ready:a.rig.ready,error:a.rig.error}))) }));
      throw error;
    }
    assert.deepEqual(errors, []);
    const rigErrors = await page.evaluate(() => window.nativeMobPreview.errors);
    await writeFile(resolve(evidence, 'rig-errors.json'), JSON.stringify(rigErrors, null, 2));
    assert.deepEqual(rigErrors, []);
    await page.waitForFunction(() => window.nativeMobPreview.actors.every(({canvas}) => {
      const pixels = canvas.getContext('2d').getImageData(0, 0, canvas.width, canvas.height).data;
      return pixels.some((value, i) => i % 4 === 3 && value > 32);
    }), null, {timeout:5000});
    assert.deepEqual(referenceRequests, [], 'all 37 mobs must paint with SVG requests blocked');
    await page.screenshot({ path: resolve(evidence, 'all-mobs.png'), fullPage: true });
  }
} finally { await browser.close(); }
