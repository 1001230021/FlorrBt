import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';
import {resolve,extname,sep} from 'node:path';
import {fileURLToPath} from 'node:url';
import {chromium} from '../build/render-qa/node_modules/playwright-core/index.mjs';

const root=fileURLToPath(new URL('..',import.meta.url));
const browser=await chromium.launch({headless:true,executablePath:
  process.env.FLORRBT_BROWSER_EXECUTABLE||'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe'});
try {
  const page=await browser.newPage({viewport:{width:390,height:844},deviceScaleFactor:3,
    userAgent:'Mozilla/5.0 (iPhone; CPU iPhone OS 18_0 like Mac OS X) AppleWebKit/605.1.15 Mobile'});
  const errors=[];
  page.on('pageerror',error=>errors.push(error.message));
  await page.addInitScript(()=>{
    Object.defineProperty(navigator,'deviceMemory',{get:()=>2});
    window.WebSocket=class extends EventTarget{static OPEN=1;constructor(){super();this.readyState=3;}close(){}send(){}};
  });
  await page.route('**/*',async route=>{
    const url=new URL(route.request().url());
    if(url.hostname!=='canvas-memory.local')return route.abort();
    const base=url.pathname.startsWith('/data/')?root:resolve(root,'web');
    const path=resolve(base,'.'+(url.pathname==='/'?'/index.html':url.pathname));
    if(!path.startsWith(base+sep))return route.abort();
    try{return route.fulfill({body:await readFile(path),contentType:({'.html':'text/html','.js':'application/javascript',
      '.css':'text/css','.json':'application/json','.tmj':'application/json','.tsj':'application/json','.ttf':'font/ttf'})[extname(path)]||'application/octet-stream'});}
    catch{return route.fulfill({status:404,body:''});}
  });
  await page.goto('http://canvas-memory.local/');
  await page.waitForFunction(()=>document.documentElement.dataset.clientReady==='true');
  const result=await page.evaluate(async()=>{
    const {state}=await import('/src/app_context.js');
    const {resizeCanvas}=await import('/src/viewport.js');
    const {sceneRasterBudget}=await import('/src/raster_budget.js');
    const memory=await import('/src/canvas_memory.js');
    const {createReferenceTexture}=await import('/src/reference_textures.js');
    const {drawRasterImage}=await import('/src/map_raster_geometry.js');
    const {visualImageUrl}=await import('/src/visual_assets.js');
    const {renderProfile}=await import('/src/render_profile.js');
    const game=document.getElementById('game');
    state.renderScaleMode=4; resizeCanvas();
    const first={pixels:game.width*game.height,dpr:state.dpr,budget:sceneRasterBudget.limitBytes};
    const source=createReferenceTexture('./assets/bee.svg',{width:96,height:96});
    const url=visualImageUrl(source);
    const sample=document.createElement('canvas');sample.width=sample.height=96;
    const ctx=sample.getContext('2d',{willReadFrequently:true});
    drawRasterImage(ctx,source,0,0,96,96);
    const before=Array.from(ctx.getImageData(0,0,96,96).data);
    sceneRasterBudget.clear();
    const freed=source.width===0&&source.height===0;
    ctx.clearRect(0,0,96,96);drawRasterImage(ctx,source,0,0,96,96);
    const after=Array.from(ctx.getImageData(0,0,96,96).data);
    const identical=before.every((value,index)=>value===after[index]);
    const sameUrl=visualImageUrl(source)===url;
    // Exercise the real map filter, including hardware-context loss where the
    // test browser exposes WEBGL_lose_context. The source remains outside LRU.
    const output=document.createElement('canvas');output.width=output.height=64;
    const out=output.getContext('2d',{willReadFrequently:true});
    const map=document.createElement('canvas');map.width=map.height=64;
    map.getContext('2d').fillRect(0,0,64,64);
    const originalGet=HTMLCanvasElement.prototype.getContext;
    let filterGl;
    HTMLCanvasElement.prototype.getContext=function(type,...args){
      const context=originalGet.call(this,type,...args);
      if(type==='webgl2')filterGl=context;
      return context;
    };
    const {createDetachmentMapRenderer}=await import('/src/detachment_map_renderer.js');
    const drawMap=createDetachmentMapRenderer();
    const filterOptions={field:{isReady:()=>false,sample:()=>0,revision:()=>0},observer:.5,
      camera:{x:0,y:0},scale:1,width:64,height:64};
    drawMap(out,map,filterOptions);
    HTMLCanvasElement.prototype.getContext=originalGet;
    const hardware=!!filterGl;
    const extension=filterGl?.getExtension('WEBGL_lose_context');
    if(extension){extension.loseContext();await new Promise(resolve=>setTimeout(resolve,50));}
    out.clearRect(0,0,64,64);drawMap(out,map,filterOptions);
    const filterVisible=out.getImageData(32,32,1,1).data[3]>0;
    // Move past a simulated loss's cooldown for the separate allocation test.
    if(extension)await new Promise(resolve=>setTimeout(resolve,2100));
    let peak=0;
    for(let i=0;i<80;i++){
      sceneRasterBudget.beginFrame(10000+i);
      createReferenceTexture('./assets/bee.svg',{width:256,height:256,cacheKey:'pressure-'+i});
      peak=Math.max(peak,sceneRasterBudget.bytes);
    }
    const limit=sceneRasterBudget.limitBytes;
    const nativeGetContext=HTMLCanvasElement.prototype.getContext;
    HTMLCanvasElement.prototype.getContext=function(type,...args){
      if(this!==game&&this!==sample&&type==='2d')return null;
      return nativeGetContext.call(this,type,...args);
    };
    const refused=memory.createCanvasSurface(64,64)===null;
    HTMLCanvasElement.prototype.getContext=nativeGetContext;
    await Promise.resolve();await Promise.resolve();
    const lower=state.dpr;
    const cooling=memory.createCanvasSurface(64,64)===null;
    // An evicted source remains paintable through vector replay during cooldown.
    ctx.clearRect(0,0,96,96);drawRasterImage(ctx,source,0,0,96,96);
    const visible=ctx.getImageData(0,0,96,96).data.some((value,index)=>index%4===3&&value>0);
    const {drawSpriteImage,setSpriteHitTint}=await import('/src/sprite_raster_cache.js');
    setSpriteHitTint(true);
    ctx.clearRect(0,0,96,96);drawSpriteImage(ctx,source,0,0,96,96);
    const hitVisible=ctx.getImageData(0,0,96,96).data.some((value,index)=>index%4===3&&value>0);
    ctx.clearRect(0,0,96,96);drawSpriteImage(ctx,map,0,0,96,96);
    const bitmapHitVisible=ctx.getImageData(0,0,96,96).data.some((value,index)=>index%4===3&&value>0);
    setSpriteHitTint(false);
    game.dispatchEvent(new Event('contextrestored'));
    const restoredTransform=game.getContext('2d').getTransform().a;
    const failed=memory.createCanvasSurface(Infinity,64)===null&&memory.createCanvasSurface(999999,64)===null;
    const image={toDataURL(){return 'data:,';}};
    return{mobile:renderProfile.mobile,first,freed,identical,sameUrl,hardware,filterVisible,peak,limit,refused,cooling,lower,visible,hitVisible,bitmapHitVisible,
      restoredTransform,dpr:state.dpr,failed,emptyUrl:visualImageUrl(image),bytes:sceneRasterBudget.bytes};
  });
  assert(result.mobile);
  assert(result.first.pixels<=2*1024*1024);
  assert.equal(result.first.budget,24*1024*1024);
  assert(result.freed&&result.identical&&result.sameUrl,'eviction releases pixels and the same source rehydrates correctly');
  assert(result.filterVisible,'the map filter remains drawable after context loss');
  assert(result.peak<=result.limit);
  assert(result.refused&&result.cooling&&result.visible&&result.failed);
  assert(result.hitVisible&&result.bitmapHitVisible,'hit feedback preserves sprites when tint allocation fails');
  assert(result.lower<result.first.dpr,'allocation failure lowers the main backing resolution');
  assert(Math.abs(result.restoredTransform-result.dpr)<1e-6);
  assert.equal(result.emptyUrl,'');
  assert.deepEqual(errors,[]);
  console.log('PASS mobile canvas pixel limit, bounded reference textures, eviction/repaint, failed allocation cooldown, vector fallback and context restore',result);
}finally{await browser.close();}
