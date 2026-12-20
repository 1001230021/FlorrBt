import assert from 'node:assert/strict';
import {readFile,mkdir,writeFile} from 'node:fs/promises';
import {resolve,extname,sep} from 'node:path';
import {fileURLToPath} from 'node:url';
import {chromium} from '../build/render-qa/node_modules/playwright-core/index.mjs';
const root=fileURLToPath(new URL('../',import.meta.url)),web=resolve(root,'web');
const out=resolve(root,'artifacts/native-petal-fidelity');await mkdir(out,{recursive:true});
const browser=await chromium.launch({headless:true,executablePath:
  process.env.FLORRBT_BROWSER_EXECUTABLE||'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe'});
try{
 const page=await browser.newPage({viewport:{width:1080,height:420}}),errors=[];
 page.on('pageerror',error=>errors.push(String(error)));
 await page.route('**/*',async route=>{
  const url=new URL(route.request().url());if(url.hostname!=='mecha-missile.local')return route.abort();
  if(url.pathname==='/')return route.fulfill({contentType:'text/html',body:'<!doctype html><meta charset="utf-8"><body style="margin:0;background:#41664c"></body>'});
  const path=resolve(web,'.'+decodeURIComponent(url.pathname));if(!path.startsWith(web+sep))return route.abort();
  try{return route.fulfill({body:await readFile(path),contentType:({'.js':'application/javascript','.svg':'image/svg+xml'})[extname(path)]||'text/plain'});}
  catch{return route.fulfill({status:404,body:'missing'});}
 });
 await page.goto('http://mecha-missile.local/');
 const result=await page.evaluate(async()=>{
  const [{drawMechaMissile,mechaMissileImage,MECHA_MISSILE_ANCHOR,MECHA_MISSILE_SOURCE_ANGLE},
    motion,{PETAL_IDS},{proceduralPetalImage},{getReferenceTexture}]=await Promise.all([
      import('/src/mecha_missile_renderer.js'),import('/src/mecha_missile_motion.js'),
      import('/src/generated_ids.js'),import('/src/procedural_petal_icons.js'),import('/src/reference_textures.js')]);
  const frames=[0,6,12,18],samples=[];
  const art=(frame)=>{
    const canvas=document.createElement('canvas');canvas.width=canvas.height=220;
    const ctx=canvas.getContext('2d',{willReadFrequently:true});ctx.scale(2,2);
    drawMechaMissile(ctx,{pos:{x:55,y:55},radius:27,card:true,
      time:motion.mechaMissileFrameTime(frame)});
    const pixels=ctx.getImageData(0,0,220,220).data;
    let fx=0,fy=0,fw=0,flamePixels=0;
    for(let i=3;i<pixels.length;i+=4){
      const p=(i-3)/4,x=p%220,y=Math.floor(p/220),a=pixels[i]/255;
      const r=pixels[i],g=pixels[i+1],b=pixels[i+2];
      const red=Math.abs(r-235)+Math.abs(g-76)+Math.abs(b-52);
      const yellow=Math.abs(r-235)+Math.abs(g-232)+Math.abs(b-52);
      if(Math.min(red,yellow)<48){fx+=(x+.5)*a;fy+=(y+.5)*a;fw+=a;flamePixels++;}
    }
    return {canvas,flame:{x:fx/fw,y:fy/fw,pixels:flamePixels},
      frame:mechaMissileImage(motion.mechaMissileFrameTime(frame)).petalAnimationFrame};
  };
  for(const frame of frames)samples.push(art(frame));
  const axis={x:Math.cos(MECHA_MISSILE_SOURCE_ANGLE),y:Math.sin(MECHA_MISSILE_SOURCE_ANGLE)};
  const projections=samples.map(s=>(s.flame.x-110)*axis.x+(s.flame.y-110)*axis.y);
  const slotFrame=motion.mechaMissileFrame(.137);
  const slotImage=proceduralPetalImage(PETAL_IDS.mecha_missile,1,slotFrame);
  const source=getReferenceTexture('./assets/petals/missile_guided.svg');
  const {PETAL_ART_METRICS}=await import('/src/petal_centroid_data.js');
  const board=document.createElement('canvas');board.width=1080;board.height=390;
  const ctx=board.getContext('2d');ctx.fillStyle='#41664c';ctx.fillRect(0,0,board.width,board.height);
  ctx.fillStyle='#fff';ctx.font='bold 20px sans-serif';
  ctx.fillText('Mecha Missile · original red/yellow flame layers',24,30);
  ctx.font='13px sans-serif';ctx.fillStyle='#dce8dc';
  ctx.fillText('Only the native flame stretches; the gray body remains centered and unchanged.',24,51);
  samples.forEach((sample,i)=>{
    const x=i*270+25;ctx.drawImage(sample.canvas,x+24,65,220,220);
    ctx.fillStyle='#fff';ctx.textAlign='center';ctx.font='14px sans-serif';
    ctx.fillText(`frame ${frames[i]} · ${frames[i]/60}s`,x+134,315);
  });
  return {samples:samples.map(({canvas,...sample})=>sample),projections,slotFrame,
    bodyAnchor:MECHA_MISSILE_ANCHOR,bodyOnlyCentroid:PETAL_ART_METRICS.missile_guided.centroid,
    slotImageFrame:slotImage?.petalAnimationFrame,sourcePathCount:source.layers.filter(layer=>layer.cleanPathIndex<6).length,
    sheet:board.toDataURL('image/png')};
 });
 const prefix='data:image/png;base64,';
 assert(result.sheet.startsWith(prefix));
 await writeFile(resolve(out,'mecha-missile-thrust.png'),Buffer.from(result.sheet.slice(prefix.length),'base64'));
 assert.deepEqual(errors,[]);assert.deepEqual(result.samples.map(sample=>sample.frame),[0,6,12,18]);
 assert.deepEqual(result.bodyAnchor,result.bodyOnlyCentroid,
  'missile centering is measured from body layers, excluding animated flame paths');
 assert(result.projections.every(value=>value<0),'native red/yellow plume stays behind the body');
 assert(result.projections[1]<result.projections[0]-.3,'longer thrust extends farther from the attachment edge');
 assert.equal(result.slotImageFrame,result.slotFrame,'live slot and world renderer use the same flame frame');
 assert.equal(result.sourcePathCount,6,'use the source missile SVG paths rather than a replacement drawing');
 console.log('PASS native rear flame direction, fixed body centroid, pulsing plume and synchronized slot frame',
  JSON.stringify({...result,sheet:undefined}));
}finally{await browser.close();}
