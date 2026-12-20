import assert from 'node:assert/strict';
import { readFile, mkdir, writeFile } from 'node:fs/promises';
import { resolve, extname, sep } from 'node:path';
import { fileURLToPath } from 'node:url';
import { promisify } from 'node:util';
import { execFile } from 'node:child_process';
import { setTimeout as delay } from 'node:timers/promises';

export async function checkTalentRotationBrowser() {
  const { chromium } = await import('../build/render-qa/node_modules/playwright-core/index.mjs');
  const root = resolve(fileURLToPath(new URL('..',import.meta.url)));
  const out = resolve(root,'artifacts/talent-rotation'); await mkdir(out,{recursive:true});
  const browser = await chromium.launch({headless:true,
    executablePath:process.env.FLORRBT_BROWSER_EXECUTABLE || 'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe'});
  try {
    const page = await browser.newPage({viewport:{width:1100,height:800}}), errors=[];
    page.on('pageerror',e=>errors.push(String(e)));
    await page.route('**/*',async route=>{
      const url=new URL(route.request().url());
      if(url.hostname!=='talents.local')return route.abort();
      if(url.pathname==='/')return route.fulfill({contentType:'text/html',body:`<!doctype html><html><head>
        <link rel="stylesheet" href="/styles.css"><link rel="stylesheet" href="/mobile.css"><link rel="stylesheet" href="/layout.css"><link rel="stylesheet" href="/ui_theme.css">
        </head><body class="florr-ui"><section id="talentPanel" class="game-panel talent-panel open">
        <div class="panel-title">Talents</div><div id="talentPoints" class="talent-points"></div><div id="talentTree" class="talent-tree"></div>
        </section></body></html>`});
      const base=resolve(root,'web'),path=resolve(base,'.'+decodeURIComponent(url.pathname));
      if(!path.startsWith(base+sep))return route.abort();
      try{return route.fulfill({body:await readFile(path),contentType:({'.css':'text/css','.js':'application/javascript','.json':'application/json','.svg':'image/svg+xml','.ttf':'font/ttf'})[extname(path)]});}
      catch{return route.fulfill({status:404,body:'Missing fixture'});}
    });
    await page.goto('http://talents.local/');
    await page.evaluate(async()=>{
      const {initI18n}=await import('/src/i18n.js');await initI18n('en');
      const {createTalentTree}=await import('/src/ui_talents.js');
      const {talentNodes}=await import('/src/talent_data.js');
      window.qaState={authenticated:true,talentPoints:1000,talents:talentNodes.filter(n=>[4,8,10].includes(n.id)&&n.rarity<=3)};
      window.qaRequests=[];
      window.qaTree=createTalentTree({panel:document.querySelector('#talentPanel'),viewport:document.querySelector('#talentTree'),
        points:document.querySelector('#talentPoints'),getState:()=>window.qaState,request:(action,nodes)=>{window.qaRequests.push({action,nodes});return true;}});
      window.qaTree.render();await document.fonts.ready;
    });
    await delay(100);
    const pose=()=>page.evaluate(()=>{
      const root=document.querySelector('.talent-root'),graph=document.querySelector('.talent-graph'),node=document.querySelector('[data-talent-key="1:1:0"]');
      const center=el=>{const r=el.getBoundingClientRect();return{x:r.x+r.width/2,y:r.y+r.height/2};};
      const matrix=new DOMMatrixReadOnly(getComputedStyle(graph).transform);
      const angle=Math.atan2(matrix.b,matrix.a), raw=getComputedStyle(node).rotate;
      const inverse=parseFloat(raw)*(raw.endsWith('deg')?Math.PI/180:1);
      return{root:center(root),node:center(node),angle,scale:Math.hypot(matrix.a,matrix.b),inverse,requests:qaRequests.length};
    });
    const before=await pose(), p=before.root;
    await page.mouse.move(p.x-120,p.y-220);await page.mouse.down();
    await page.mouse.move(p.x+120,p.y-220,{steps:12});
    const during=await pose();await page.mouse.up();await delay(80);const coasting=await pose();
    assert(coasting.angle>during.angle+.01,'released drag keeps a short glide, including lostpointercapture');
    await delay(1200);const settled=await pose();
    assert(Math.abs(settled.angle-before.angle)>.5,'tree actually rotates');
    for(const sample of [during,coasting,settled]){
      assert(Math.hypot(sample.root.x-p.x,sample.root.y-p.y)<.01,'root stays fixed');
      assert(Math.abs(Math.hypot(sample.node.x-p.x,sample.node.y-p.y)-Math.hypot(before.node.x-p.x,before.node.y-p.y))<.1,'node follows a circle');
      assert(Math.abs(Math.atan2(Math.sin(sample.angle+sample.inverse),Math.cos(sample.angle+sample.inverse)))<.0001,'glyph and cost stay upright');
      assert.equal(sample.requests,0,'dragging cannot learn a talent');
    }
    await page.mouse.wheel(0,120);await delay(550);const wheeled=await pose();
    assert(Math.abs(wheeled.angle-settled.angle)>.15);
    assert(Math.abs(wheeled.scale-settled.scale)<1e-5,'wheel only changes angle; tolerate serialized CSS matrix rounding');
    await page.keyboard.down('Control');await page.mouse.wheel(0,-120);await page.keyboard.up('Control');await delay(100);
    const zoomed=await pose();assert(Math.abs(zoomed.scale-wheeled.scale)<1e-5,'Ctrl+wheel cannot zoom');assert(Math.hypot(zoomed.root.x-p.x,zoomed.root.y-p.y)<.01);
    await page.locator('.talent-root').click();await delay(700);
    assert(Math.abs((await pose()).angle)<.001,'clicking the root returns to the initial sector');
    const target=page.locator('[data-talent-key="1:1:0"]');await target.focus();
    await page.keyboard.down('Enter');await delay(600);await page.keyboard.up('Enter');
    assert.equal((await pose()).requests,1,'stationary hold still requests a talent');
    await page.evaluate(()=>{qaState.talents.push(...qaRequests[0].nodes);qaTree.acknowledge();});
    assert.equal(await target.getAttribute('aria-pressed'),'true');
    await page.locator('#talentTree').focus();await page.keyboard.press('Home');await delay(700);
    const baseline=await pose();
    const panel=await page.locator('#talentPanel').boundingBox();
    await page.mouse.move(baseline.root.x,baseline.root.y-250);
    const frames=[];
    for(let i=0;i<24;i++){
      if(i%4===0)await page.mouse.wheel(0,i<12?100:-100);
      await delay(45);
      frames.push(await pose());
      await page.screenshot({path:resolve(out,`rotation-${String(i).padStart(2,'0')}.png`),clip:panel});
    }
    // Verify the real scaled hit boxes at fixed scale over a complete turn.
    for (const [width,height,mobile] of [[1280,720,false],[390,844,true],[844,390,true],[320,568,true],[568,320,true]]) {
      await page.mouse.move(1,1);
      await page.setViewportSize({width,height});
      await page.evaluate(async mobile=>{
        const {calculateUiLayout,writeUiLayoutVariables}=await import('/src/ui_layout.js');
        document.body.classList.toggle('mobile-ui',mobile);
        writeUiLayoutVariables(document.documentElement,calculateUiLayout({width:innerWidth,height:innerHeight,mobile}));
        qaTree.render();
      },mobile);
      await delay(150);
      const metrics=await page.evaluate(()=>{
        const graph=document.querySelector('.talent-graph'),view=graph.parentNode.getBoundingClientRect();
        const pivot=document.querySelector('.talent-root').getBoundingClientRect();
        const cx=pivot.x+pivot.width/2,cy=pivot.y+pivot.height/2;
        const nodes=[...graph.querySelectorAll('.talent-node')];
        const unseen=nodes.filter(node=>{
          const rect=node.getBoundingClientRect();
          const radius=Math.hypot(rect.x+rect.width/2-cx,rect.y+rect.height/2-cy);
          const margin=rect.width*.69;
          for(let a=0;a<=180;a++){
            const x=cx+radius*Math.cos(a*Math.PI/180),y=cy-radius*Math.sin(a*Math.PI/180);
            if(x-margin>view.left && x+margin<view.right && y-margin>view.top && y+margin<view.bottom)return false;
          }
          return true;
        });
        return {count:nodes.length,unseen:unseen.map(n=>n.dataset.talentKey),dx:cx-view.x-view.width/2,bottom:view.bottom-pivot.bottom};
      });
      assert.equal(metrics.count,await page.evaluate(async ()=>(await import('/src/talent_data.js')).talentNodes.length));
      assert.deepEqual(metrics.unseen,[]);
      assert(Math.abs(metrics.dx)<1 && metrics.bottom>=0 && metrics.bottom<8,JSON.stringify(metrics));
      await page.screenshot({path:resolve(out,'talents-'+width+'.png'),clip:await page.locator('#talentPanel').boundingBox()});
      const clipped=await page.evaluate(()=>{
        const view=document.querySelector('.talent-tree').getBoundingClientRect();
        const failures=[];
        for(const node of document.querySelectorAll('.talent-node')){
          node.focus({preventScroll:true});
          const box=node.getBoundingClientRect();
          if(box.left<view.left-.1||box.top<view.top-.1||box.bottom>view.bottom+.1||box.right>view.right+.1)
            failures.push(node.dataset.talentKey);
        }
        document.activeElement.blur();
        return failures;
      });
      assert.deepEqual(clipped,[], 'keyboard focus reveals off-screen branches at '+width);
      await page.locator('.talent-root').click();await delay(650);
    }
    await page.setViewportSize({width:1100,height:800});
    await page.evaluate(()=>{
      document.body.classList.remove('mobile-ui');
      document.documentElement.removeAttribute('style');
      qaTree.render();
    });
    await delay(150);
    await page.mouse.move(baseline.root.x,baseline.root.y-250);
    await page.evaluate(()=>qaTree.close());const closed=await pose();await delay(250);
    assert(Math.abs((await pose()).angle-closed.angle)<1e-6,'closed tree stops animation');
    await page.emulateMedia({reducedMotion:'reduce'});await page.mouse.wheel(0,120);await delay(60);
    const reduced=await pose();await delay(150);assert(Math.abs((await pose()).angle-reduced.angle)<1e-6);
    await page.screenshot({path:resolve(out,'talents-rotation.png'),clip:panel});
    assert.deepEqual(errors,[]);
    await writeFile(resolve(out,'browser-results.json'),JSON.stringify({before,during,coasting,settled,wheeled,zoomed,reduced,frames,errors},null,2));
    await promisify(execFile)('ffmpeg',['-hide_banner','-loglevel','error','-y','-framerate','12','-i',resolve(out,'rotation-%02d.png'),
      '-filter_complex','split[a][b];[a]palettegen[p];[b][p]paletteuse','-loop','0',resolve(out,'talents-rotation.gif')]);
    console.log('PASS Chromium: circular dragging, release inertia, upright glyphs, fixed pivot, wheel rotation without zoom, hold safety, closed/reduced-motion stop');
  }finally{await browser.close();}
}
