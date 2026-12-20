// Compare each runtime Canvas drawing against its offline authoring reference in Chromium.
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { chromium } from '../build/render-qa/node_modules/playwright-core/index.mjs';
import { textureKeys } from '../web/src/reference_texture_data.js';

const repo=fileURLToPath(new URL('../',import.meta.url));
const fixtures={};
for (const key of Object.keys(textureKeys)) {
  fixtures[key]=await readFile(resolve(repo, key.startsWith('assets/') ? 'web/'+key : key),'utf8');
}
const browser=await chromium.launch({headless:true, executablePath:
  process.env.FLORRBT_BROWSER_EXECUTABLE || 'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe'});
try {
  const page=await browser.newPage();
  await page.route('**/*',async route => {
    const path=new URL(route.request().url()).pathname;
    if (path==='/') return route.fulfill({body:'<body></body>',contentType:'text/html'});
    if (!['/src/reference_textures.js','/src/reference_texture_data.js','/src/raster_budget.js','/src/render_profile.js','/src/canvas_memory.js'].includes(path)) return route.abort();
    return route.fulfill({body:await readFile(resolve(repo,'web/.'+path)),contentType:'application/javascript'});
  });
  await page.goto('http://paint.local/');
  const differences=await page.evaluate(async fixtures => {
    const {getReferenceTexture,createReferenceTexture,drawReferenceTexture}=await import('/src/reference_textures.js');
    const {sceneRasterBudget}=await import('/src/raster_budget.js');
    const results=[];
    for(const [key,markup] of Object.entries(fixtures)) {
      const art=getReferenceTexture('https://game.local/sub/client/'+key+'?rev=3#atlas');
      if(!art || (!art.layers.length && key!=='assets/petals/air.svg')) throw new Error('Empty or missing '+key);
      // Use the authored tile grid for thin contours and partial banks. At half
      // resolution a subpixel edge can dominate the entire painted area.
      const size=key.startsWith('data/tiles/') ? 256 : 128;
      const scale=size/Math.max(art.width,art.height), w=Math.max(1,Math.round(scale*art.width)), h=Math.max(1,Math.round(scale*art.height));
      const texture=createReferenceTexture(key,{width:w,height:h});
      if (!texture?.complete || texture.naturalWidth!==w || texture.naturalHeight!==h) throw new Error('Invalid surface '+key);
      if (!texture.ensureRaster()) throw new Error('Could not rasterize '+key);
      const doc=new DOMParser().parseFromString(markup,'image/svg+xml');
      doc.documentElement.setAttribute('width',w); doc.documentElement.setAttribute('height',h);
      const img=new Image(), url=URL.createObjectURL(new Blob([new XMLSerializer().serializeToString(doc)],{type:'image/svg+xml'}));
      img.src=url; await img.decode();
      const orig=document.createElement('canvas'); orig.width=w; orig.height=h;
      const ctx=orig.getContext('2d'); ctx.drawImage(img,0,0); URL.revokeObjectURL(url);
      const a=ctx.getImageData(0,0,w,h).data,b=texture.getContext('2d').getImageData(0,0,w,h).data;
      let total=0, weight=0;
      for(let i=0;i<a.length;i+=4) {
        const alpha=a[i+3]/255,beta=b[i+3]/255;
        weight+=Math.max(alpha,beta);
        total+=Math.abs(a[i+3]-b[i+3]);
        for(let c=0;c<3;c++) total+=Math.abs(a[i+c]*alpha-b[i+c]*beta);
      }
      results.push([key,+(total/(4*Math.max(weight,1))).toFixed(3)]);
      // This offline sweep can exceed a frame's entire raster budget.
      sceneRasterBudget.remove(texture);
      orig.width=orig.height=0;
    }
    const key='assets/expansion/mobs/digger.svg', art=getReferenceTexture(key);
    if (art.layers.some(l=>l.cleanPathIndex===4) || !art.clips.b?.length) throw new Error('Face clip path indexes lost');
    const key2='assets/bee.svg';
    const empty=createReferenceTexture(key2,{filter:()=>false,cacheKey:'empty-test'});
    if(empty.getContext('2d').getImageData(0,0,empty.width,empty.height).data.some(v=>v)) throw new Error('Empty filter drew geometry');
    const selected=createReferenceTexture(key2,{width:64,height:64,palette:()=> '#f90000'});
    const scaled=document.createElement('canvas'); scaled.width=128;scaled.height=128;
    selected.drawTexture(scaled.getContext('2d'),0,0,128,128);
    if (!scaled.getContext('2d').getImageData(0,0,128,128).data.some((v,i)=>i%4===0 && v>220)) throw new Error('Tinted replay failed');
    const pen=scaled.getContext('2d'); pen.beginPath(); pen.rect(1,1,2,2);
    drawReferenceTexture(pen,key2,20,20,64,64); pen.fillStyle='#00ff00'; pen.fill();
    if (pen.getImageData(2,2,1,1).data[1]!==255) throw new Error('Texture replay replaced the active path');
    const tile=createReferenceTexture('data/tiles/grass_c_0.svg');
    pen.clearRect(0,0,128,128); tile.drawTexture(pen,0,0,120,40);
    if (pen.getImageData(3,20,1,1).data[3]!==255 || pen.getImageData(117,20,1,1).data[3]!==255)
      throw new Error('Vector replay letterboxed a stretched sprite');
    if (drawReferenceTexture(scaled.getContext('2d'),'missing',0,0,128,128)) throw new Error('Unknown drawing was accepted');
    return results.sort((a,b)=>b[1]-a[1]);
  },fixtures);
  console.log('Largest premultiplied channel differences over painted pixels:',differences.slice(0,12));
  const failures=differences.filter(([,error])=>error>7);
  assert.deepEqual(failures,[], 'Canvas artwork differs visibly from its reference');
  console.log(`Compared ${differences.length} reference drawings.`);
} finally { await browser.close(); }
