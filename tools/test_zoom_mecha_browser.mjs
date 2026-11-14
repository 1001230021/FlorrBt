import assert from 'node:assert/strict';
import { readFile, writeFile, mkdir } from 'node:fs/promises';
import { resolve, extname, sep } from 'node:path';
import { fileURLToPath } from 'node:url';
import { chromium } from '../build/render-qa/node_modules/playwright-core/index.mjs';
import { radiusForViewZoom, viewZoomForRadius } from '../web/src/view_zoom.js';
import { stepRenderZoom } from '../web/src/render_timing.js';

for (const radius of [768, 1024, 3072, 6144, 12288, 65536]) {
  assert.equal(radiusForViewZoom(radius, 25), 768);
  assert.equal(radiusForViewZoom(radius, 100), radius);
  for (const percent of [25, 35, 67, 100]) if (radius > 768)
    assert.ok(Math.abs(viewZoomForRadius(radius, radiusForViewZoom(radius, percent)) - percent) < 1e-8);
}
assert.equal(radiusForViewZoom(512, 25), 512, '不能显示超出权威视野的实体');
assert.equal(radiusForViewZoom(0, 25), 0);
assert.equal(radiusForViewZoom(3072, NaN), 3072);
for (const fps of [30, 60, 120]) {
  let current = 100;
  for (let frame = 0; frame < fps / 2; frame++) current = stepRenderZoom(current, 25, 1 / fps);
  assert.ok(current > 25 && current < 25.2);
  assert.ok(stepRenderZoom(current, 100, 1 / fps) > current);
}

const webRoot = fileURLToPath(new URL('../web', import.meta.url));
const out = fileURLToPath(new URL('../artifacts/zoom-mecha-leech-review', import.meta.url));
await mkdir(out, { recursive: true });
const errors = [];
const helper = `
export function __zoomFixture(radius=3072, percent=100) {
 state.viewRadius=radius;state.targetViewRadius=radius;state.viewRadiusTransition=null;
 state.viewZoomPercent=percent;state.renderViewZoomPercent=percent;state.deathViewFactor=1;
 state.mouse.inUi=false;
}
export function __zoomStep(dt) {updateViewZoom(dt);return {target:state.viewZoomPercent,render:state.renderViewZoomPercent,radius:effectiveViewRadius()};}
export function __drawMechaFixture(target,flags,time,paletteState=[]) {
 const old=ctx,oldTime=currentRenderTimeSeconds;
 const snap={entityId:90001,entityType:mechaFlowerType,entityGeneration:'1',flags,states:paletteState,rarity:1,pos:{x:0,y:0},radius:90};
 try { ctx=target;currentRenderTimeSeconds=time;drawMechaFlower(snap,{x:0,y:0},90,0); }
 finally {ctx=old;currentRenderTimeSeconds=oldTime;}
}
`;
const browser = await chromium.launch({ headless: true,
  executablePath: process.env.FLORRBT_BROWSER_EXECUTABLE || 'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe' });
try {
  const page = await browser.newPage({ viewport: { width: 1000, height: 800 }, deviceScaleFactor: 1 });
  page.on('pageerror', error => errors.push(String(error)));
  await page.addInitScript(() => {
    window.requestAnimationFrame = () => 0;
    class OfflineSocket extends EventTarget {
      static CONNECTING=0;static OPEN=1;static CLOSING=2;static CLOSED=3;
      constructor(){super();this.readyState=3;this.bufferedAmount=0;}
      send(){} close(){}
    }
    window.WebSocket=OfflineSocket;
  });
  await page.route('**/*', async route => {
    const url = new URL(route.request().url());
    if (url.hostname !== 'zoom-mecha.local') return route.abort();
    const pathname = decodeURIComponent(url.pathname === '/' ? '/index.html' : url.pathname);
    const path = resolve(webRoot, '.' + pathname);
    if (!path.startsWith(webRoot + sep)) return route.abort();
    try {
      let body = await readFile(path);
      if (pathname === '/src/game.js') body = Buffer.from(body.toString('utf8') + helper);
      return route.fulfill({ body, contentType: ({'.js':'application/javascript','.html':'text/html; charset=utf-8',
        '.css':'text/css','.json':'application/json','.svg':'image/svg+xml','.ttf':'font/ttf','.woff2':'font/woff2'})[extname(path)] || 'application/octet-stream' });
    } catch { return route.fulfill({ status: 404, body: 'Missing test asset' }); }
  });
  await page.goto('http://zoom-mecha.local/', { waitUntil: 'networkidle' });
  const result = await page.evaluate(async () => {
    const game = await import('/src/game.js');
    const { state } = await import('/src/app_context.js');
    const { prepareMechaFlower, drawMechaFlowerBody, mechaFlowerGeometry } = await import('/src/mecha_flower_renderer.js');
    const { getFlowerPalette } = await import('/src/flower_renderer.js');
    const rig = prepareMechaFlower(); await rig.promise;
    if (!rig.ready) throw rig.error;
    const wheel = deltaY => window.dispatchEvent(new WheelEvent('wheel', {deltaY,clientX:500,clientY:400,cancelable:true}));
    const traces = [];
    for (const radius of [1024,3072,12288]) {
      game.__zoomFixture(radius);wheel(-120);
      const start = game.__zoomStep(0), first = game.__zoomStep(1/60);
      for(let i=0;i<40;i++)wheel(-120);
      const beforeLimit = game.__zoomStep(0), limitTrace=[];
      for(let i=0;i<120;i++)limitTrace.push(game.__zoomStep(1/60));
      wheel(120);const reverse = game.__zoomStep(1/60);
      traces.push({radius,start,first,beforeLimit,end:limitTrace.at(-1),reverse,
        monotonic:limitTrace.every((entry,i)=>!i||entry.radius<=limitTrace[i-1].radius)});
    }
    game.__zoomFixture(12288,25);
    const inputCanvas=document.getElementById('game');
    inputCanvas.setPointerCapture=()=>{};
    const touch=(type,id,x)=>inputCanvas.dispatchEvent(new PointerEvent(type,
      {pointerId:id,pointerType:'touch',clientX:x,clientY:400,bubbles:true,cancelable:true}));
    touch('pointerdown',11,200);touch('pointerdown',12,400);
    for(let x=398;x>=320;x-=2)touch('pointermove',12,x);
    touch('pointerup',12,320);touch('pointerup',11,200);
    const pinch=game.__zoomStep(1/60);
    // 真正游戏入口负责表情和身体组合；SVG 原始路径负责旋转几何。
    const canvas=document.createElement('canvas');canvas.width=1000;canvas.height=800;
    const ctx=canvas.getContext('2d');
    const drawBoard=time=>{
      ctx.fillStyle='#658c65';ctx.fillRect(0,0,1000,800);
      ctx.fillStyle='#fff';ctx.font='22px sans-serif';ctx.fillText('Mecha Flower / native SVG polygons / 6 rad/s in opposite directions',20,32);
      const labels=['normal','attack','defend','dead'];
      [0,1,2,4].forEach((flags,i)=>{
        ctx.save();ctx.translate(130+i*245,190);game.__drawMechaFixture(ctx,flags,time);ctx.restore();
        ctx.fillStyle='#fff';ctx.fillText(labels[i],95+i*245,318);
      });
      for(let i=0;i<4;i++){
        ctx.save();ctx.translate(130+i*245,480);game.__drawMechaFixture(ctx,1,time+i*.06);ctx.restore();
        ctx.fillStyle='#fff';ctx.fillText('t + '+(i*.06).toFixed(2),90+i*245,610);
      }
      ctx.font='18px sans-serif';ctx.fillText('Fixed closest view: 768 world units (base view / antennae / larger controlled mobs)',20,695);
      ctx.fillText('Wheel and pinch: smooth display only; authoritative snapshot range is preserved.',20,731);
    };
    drawBoard(0);
    const still=canvas.toDataURL();
    const square=document.createElement('canvas');square.width=square.height=240;
    const sc=square.getContext('2d');
    const draw=time=>{sc.clearRect(0,0,240,240);sc.save();sc.translate(120,120);game.__drawMechaFixture(sc,1,time);sc.restore();return sc.getImageData(0,0,240,240).data;};
    const a=draw(0),b=draw(.073);let changed=0,yellow=0,faceChanged=0;
    for(let y=0;y<240;y++)for(let x=0;x<240;x++){
      const i=(y*240+x)*4;
      if(a[i+3]&&a[i]>a[i+2]+50&&a[i+1]>a[i+2]+30)yellow++;
      if(a[i]!==b[i]||a[i+1]!==b[i+1]||a[i+2]!==b[i+2]||a[i+3]!==b[i+3]){
        changed++;if(x>=82&&x<=158&&y>=78&&y<=165)faceChanged++;
      }
    }
    const rotations=[],recordCtx=new Proxy({}, {get:(_,key)=>key==='rotate'?angle=>rotations.push(angle):()=>{}});
    drawMechaFlowerBody(recordCtx,90,getFlowerPalette({mechanical:true}),.123);
    const animations=[];
    for(let frame=0;frame<36;frame++){drawBoard(frame/24);animations.push(canvas.toDataURL());}
    return {traces,pinch,rigReady:rig.ready,layers:rig.layers.length,changed,yellow,faceChanged,rotations,
      speed:mechaFlowerGeometry.angularSpeed,still,animations,entityCount:state.entities.size};
  });
  assert.deepEqual(errors, []);
  for(const trace of result.traces){
    assert.equal(trace.start.render,100);
    assert.ok(trace.first.render>trace.first.target&&trace.first.render<100);
    assert.equal(trace.beforeLimit.target,25);
    assert.ok(Math.abs(trace.end.radius-768)<.001);
    assert.ok(trace.monotonic);
    assert.ok(trace.reverse.radius>trace.end.radius);
  }
  assert.equal(result.layers,3);assert.ok(result.changed>100);
  assert.ok(result.pinch.target>25&&result.pinch.render>25&&result.pinch.render<result.pinch.target,
    '微小连续双指变化必须累计，并从最近端平滑拉远');
  assert.equal(result.yellow,0,'眉部不能留下黄色补色块');
  assert.equal(result.faceChanged,0,'身体转动不能带动表情');
  assert.equal(result.rotations[0],-result.rotations[1]);assert.equal(result.rotations[1],result.rotations[2]);
  await writeFile(resolve(out,'mecha-flower.png'),Buffer.from(result.still.split(',')[1],'base64'));
  await mkdir(resolve(out,'frames'),{recursive:true});
  for(const [index,data] of result.animations.entries())
    await writeFile(resolve(out,'frames',String(index).padStart(3,'0')+'.png'),Buffer.from(data.split(',')[1],'base64'));
  delete result.still;delete result.animations;
  await writeFile(resolve(out,'verification.json'),JSON.stringify(result,null,2));
  console.log('PASS actual wheel input, fixed closest radius, reversible smoothing, native polygon rotation and neutral face mask',JSON.stringify(result));
} finally {await browser.close();}
