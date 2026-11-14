import assert from 'node:assert/strict';
import {readFile,writeFile,mkdir} from 'node:fs/promises';
import {resolve,extname,sep} from 'node:path';
import {fileURLToPath} from 'node:url';
import {chromium} from '../build/render-qa/node_modules/playwright-core/index.mjs';
const webRoot=fileURLToPath(new URL('../web',import.meta.url)),out=fileURLToPath(new URL('../artifacts/native-petal-fidelity',import.meta.url));
await mkdir(out,{recursive:true});
const browser=await chromium.launch({headless:true,executablePath:process.env.FLORRBT_BROWSER_EXECUTABLE||'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe'});
try{
 const page=await browser.newPage({viewport:{width:1200,height:1000},deviceScaleFactor:1}),errors=[];page.on('pageerror',e=>errors.push(String(e)));
 await page.route('**/*',async route=>{
  const url=new URL(route.request().url());if(url.hostname!=='petal-fidelity.local')return route.abort();
  if(url.pathname==='/')return route.fulfill({contentType:'text/html',body:'<!doctype html><meta charset="utf-8"><body style="margin:0;background:#41664c"><canvas id="game" hidden></canvas></body>'});
  const path=resolve(webRoot,'.'+decodeURIComponent(url.pathname));if(!path.startsWith(webRoot+sep))return route.abort();
  try{return route.fulfill({body:await readFile(path),contentType:({'.js':'application/javascript','.svg':'image/svg+xml'})[extname(path)]||'text/plain'});}catch{return route.fulfill({status:404,body:'missing'});}
 });
 await page.goto('http://petal-fidelity.local/');
 const result=await page.evaluate(async()=>{
  const {PETAL_IDS,MOB_IDS}=await import('/src/generated_ids.js');
  const {drawProceduralPetal}=await import('/src/procedural_petal_renderer.js');
  const {drawRegisteredPetal,drawRegisteredMob}=await import('/src/entity_presentation.js');
  const {PETAL_NATIVE_BOXES,RANDOM_PETAL_ART}=await import('/src/native_petal_geometry.js');
  const {prepareSvgImage,whenVisualReady}=await import('/src/visual_assets.js');
  const {prepareGardenSprites,drawSandstorm}=await import('/src/garden_mob_sprite.js');
  await prepareGardenSprites();
  const canvas=document.createElement('canvas');canvas.width=1200;canvas.height=1000;document.body.append(canvas);const ctx=canvas.getContext('2d');
  const one=()=>{const c=document.createElement('canvas');c.width=c.height=110;return c;};
  const measure=(a,b)=>{const x=a.getContext('2d').getImageData(0,0,110,110).data,y=b.getContext('2d').getImageData(0,0,110,110).data;
   // 透明边缘的未预乘 RGB 没有可见意义，比较实际合成颜色和透明度。
   let sum=0;for(let i=0;i<x.length;i+=4){for(let c=0;c<3;c++)sum+=(x[i+c]*x[i+3]/255-y[i+c]*y[i+3]/255)**2;sum+=(x[i+3]-y[i+3])**2;}
   return Math.sqrt(sum/x.length);};
  const compare=[],masks=[],sourcePaths=[];
  for(const [row,key]of ['dice','domino','chip','sand'].entries()){
   const type=PETAL_IDS[key==='chip'?'poker_chip':key],asset=`/assets/petals/${key}.svg`;
   const image=prepareSvgImage(asset,'fidelity-native');await whenVisualReady(image);
   const original=one(),drawn=one();original.getContext('2d').drawImage(image,0,0,110,110);
   if(key!=='sand'){
    const svg=new DOMParser().parseFromString(await(await fetch(asset)).text(),'image/svg+xml');
    const paths=[...svg.querySelectorAll('path')];
    sourcePaths.push({key,identical:RANDOM_PETAL_ART[key].body.every((p,i)=>p.d===paths[i].getAttribute('d'))});
    drawProceduralPetal(drawn.getContext('2d'),type,1,{pos:{x:RANDOM_PETAL_ART[key].anchor[0],y:RANDOM_PETAL_ART[key].anchor[1]},radius:27,card:true});
   }
   else {
    drawRegisteredPetal(drawn.getContext('2d'),type,1,{pos:{x:55,y:55},radius:110/6,time:0});
    await whenVisualReady(prepareSvgImage('./assets/petals/sand.svg','petal-native-single-v6-1'));
    drawn.getContext('2d').clearRect(0,0,110,110);const box=PETAL_NATIVE_BOXES.sand;
    drawRegisteredPetal(drawn.getContext('2d'),type,1,{pos:{x:box[0]+box[2]/2,y:box[1]+box[3]/2},radius:110/6,time:0});
   }
   compare.push({key,rmse:measure(original,drawn)});
   ctx.fillStyle='#fff';ctx.font='19px sans-serif';ctx.fillText(`${key}: original SVG / current rendering`,25,25+row*200);
   ctx.drawImage(original,25,40+row*200,165,165);ctx.drawImage(drawn,235,40+row*200,165,165);
   if(key==='dice'||key==='domino'){
    const baseline=drawn.getContext('2d').getImageData(0,0,110,110).data;let maximum=0;
    for(let variant=key==='dice'?1:0;variant<=(key==='dice'?6:35);variant++){
     const next=one();drawProceduralPetal(next.getContext('2d'),type,1,{pos:{x:55,y:54.957},radius:27,card:true,presentation:{variant}});
     const px=next.getContext('2d').getImageData(0,0,110,110).data;let changed=0;
     for(let i=3;i<px.length;i+=4)if(Math.abs(px[i]-baseline[i])>1)changed++;maximum=Math.max(maximum,changed);
     if(variant%6===0||key==='dice')ctx.drawImage(next,465+((variant-(key==='dice'?1:0))%6)*110,40+row*200,110,110);
    }
    masks.push({key,maxShellAlphaChanges:maximum});
   }
  }
  const normal=one(),summon=one(),time=.7;
  drawSandstorm(normal.getContext('2d'),{x:55,y:55},18,123,time);
  drawRegisteredMob(summon.getContext('2d'),{snapshot:{entityId:123,entityGeneration:'1',entityType:MOB_IDS.summoned_sandstorm,radius:18,flags:0,rarity:1,states:[]},renderAngle:0},{pos:{x:55,y:55},radius:18,time});
  const sandstormDifference=measure(normal,summon);
  const sandstormTint={maxAlphaDifference:0,normalYellow:0,summonedYellow:0};
  const normalPixels=normal.getContext('2d').getImageData(0,0,110,110).data,summonedPixels=summon.getContext('2d').getImageData(0,0,110,110).data;
  for(let i=0;i<normalPixels.length;i+=4){
    sandstormTint.maxAlphaDifference=Math.max(sandstormTint.maxAlphaDifference,Math.abs(normalPixels[i+3]-summonedPixels[i+3]));
    sandstormTint.normalYellow+=((normalPixels[i]+normalPixels[i+1])/2-normalPixels[i+2])*normalPixels[i+3]/255;
    sandstormTint.summonedYellow+=((summonedPixels[i]+summonedPixels[i+1])/2-summonedPixels[i+2])*summonedPixels[i+3]/255;
  }
  ctx.fillStyle='#fff';ctx.fillText('Sandstorm / Summoned Sandstorm: warmer yellow, identical opacity and rotation',25,850);
  ctx.drawImage(normal,25,870,110,110);ctx.drawImage(summon,235,870,110,110);
  return {compare,masks,sourcePaths,sandstormDifference,sandstormTint,sandBox:PETAL_NATIVE_BOXES.sand};
 });
 await page.screenshot({path:resolve(out,'comparison.png')});await writeFile(resolve(out,'verification.json'),JSON.stringify(result,null,2));
 assert.deepEqual(errors,[]);assert(result.compare.every(x=>x.rmse<4),JSON.stringify(result.compare));
 assert(result.masks.every(x=>x.maxShellAlphaChanges<10),JSON.stringify(result.masks));assert(result.sandstormDifference>0);
 assert.equal(result.sandstormTint.maxAlphaDifference,0);assert(result.sandstormTint.summonedYellow>result.sandstormTint.normalYellow);
 assert(result.sourcePaths.every(x=>x.identical));
 console.log('PASS native shells/all faces, unclipped Sand, warmer summoned sandstorm with unchanged alpha',JSON.stringify(result));
}finally{await browser.close();}
