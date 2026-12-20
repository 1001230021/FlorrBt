import assert from 'node:assert/strict';
import {readFile,writeFile,mkdir} from 'node:fs/promises';
import {resolve,extname,sep} from 'node:path';
import {fileURLToPath} from 'node:url';
import {PETAL_VISUAL_SIZE_SCALE} from '../web/src/petal_asset_catalog.js';
import {chromium} from '../build/render-qa/node_modules/playwright-core/index.mjs';
const webRoot=fileURLToPath(new URL('../web',import.meta.url)),out=fileURLToPath(new URL('../artifacts/native-petal-fidelity',import.meta.url));
await mkdir(out,{recursive:true});
const browser=await chromium.launch({headless:true,executablePath:process.env.FLORRBT_BROWSER_EXECUTABLE||'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe'});
try{
 const page=await browser.newPage({viewport:{width:1200,height:1000},deviceScaleFactor:1}),errors=[];page.on('pageerror',e=>errors.push(String(e)));
 await page.route('**/*',async route=>{
  const url=new URL(route.request().url());if(url.hostname!=='petal-fidelity.local')return route.abort();
  if(url.pathname==='/qa/reference.js')return route.fulfill({contentType:'application/javascript',body:await readFile(new URL('./fixtures/svg_reference_helpers.js',import.meta.url))});
  if(url.pathname==='/')return route.fulfill({contentType:'text/html',body:'<!doctype html><meta charset="utf-8"><body style="margin:0;background:#41664c"><canvas id="game" hidden></canvas></body>'});
  const path=resolve(webRoot,'.'+decodeURIComponent(url.pathname));if(!path.startsWith(webRoot+sep))return route.abort();
  try{return route.fulfill({body:await readFile(path),contentType:({'.js':'application/javascript','.svg':'image/svg+xml'})[extname(path)]||'text/plain'});}catch{return route.fulfill({status:404,body:'missing'});}
 });
 await page.goto('http://petal-fidelity.local/');
 const result=await page.evaluate(async()=>{
  const {PETAL_IDS,MOB_IDS}=await import('/src/generated_ids.js');
  const {EXPANSION_PETALS}=await import('/src/expansion_content.js');
  const {drawProceduralPetal,CLAY_REFERENCE_BORDER_RATIO}=await import('/src/procedural_petal_renderer.js');
  const {PETAL_WORLD_CANVAS_SCALE}=await import('/src/petal_geometry.js');
  const {drawRegisteredPetal,drawRegisteredMob}=await import('/src/entity_presentation.js');
  const {PETAL_NATIVE_BOXES,RANDOM_PETAL_ART}=await import('/src/native_petal_geometry.js');
  const {loadReferenceImage,stripLivePetalLabel}=await import('/qa/reference.js');
  const {getPetalTexture}=await import('/src/petal_svg.js');
  const {proceduralPetalImage}=await import('/src/procedural_petal_icons.js');
  const {CLAY_ART}=await import('/src/native_petal_geometry.js');
  const {PETAL_ART_METRICS}=await import('/src/petal_centroid_data.js');
  const {petalAssetFor,petalAssetInfo,petalVisualSizeScale,PETAL_VISUAL_SIZE_SCALE}=await import('/src/petal_asset_catalog.js');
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
   const image=await loadReferenceImage(asset);
   const original=one(),drawn=one();original.getContext('2d').drawImage(image,0,0,110,110);
   if(key!=='sand'){
    const svg=new DOMParser().parseFromString(await(await fetch(asset)).text(),'image/svg+xml');
    const paths=[...svg.querySelectorAll('path')];
    sourcePaths.push({key,identical:RANDOM_PETAL_ART[key].body.every((p,i)=>p.d===paths[i].getAttribute('d'))});
    drawProceduralPetal(drawn.getContext('2d'),type,1,{pos:{x:RANDOM_PETAL_ART[key].anchor[0],y:RANDOM_PETAL_ART[key].anchor[1]},radius:27,card:true});
   }
   else {
    const box=PETAL_NATIVE_BOXES.sand;
    drawRegisteredPetal(drawn.getContext('2d'),type,1,{pos:{x:box[0]+box[2]/2,y:box[1]+box[3]/2},radius:110/PETAL_WORLD_CANVAS_SCALE,time:0});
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
  const multiCopies=new Set(['grapes','sand','peas','blueberries']);
  const expansionById=new Map(EXPANSION_PETALS.map(entry=>[PETAL_IDS[entry.key],entry]));
  const alphaBounds=image=>{
   const c=one();c.getContext('2d').drawImage(image,0,0,110,110);
   const pixels=c.getContext('2d').getImageData(0,0,110,110).data;
   let x0=110,y0=110,x1=-1,y1=-1;
   for(let p=3;p<pixels.length;p+=4)if(pixels[p]>12){const i=(p-3)/4,x=i%110,y=Math.floor(i/110);x0=Math.min(x0,x);y0=Math.min(y0,y);x1=Math.max(x1,x);y1=Math.max(y1,y);}
   return {x:x0,y:y0,w:x1-x0+1,h:y1-y0+1};
  };
  const cardScale=[];
  for(const entry of EXPANSION_PETALS){
   const type=PETAL_IDS[entry.key],url='/'+entry.asset.replace(/^\.\//,'');
   const source=await loadReferenceImage(url,text=>{
    const clean=stripLivePetalLabel(text);
    const root=new DOMParser().parseFromString(clean,'image/svg+xml').documentElement;
    if(multiCopies.has(entry.key))[...root.querySelectorAll('path')].slice(2).forEach(path=>path.remove());
    if(entry.key==='laser')for(const path of root.querySelectorAll('path')){
     const fill=(path.getAttribute('fill')||'').toLowerCase(),opacity=Number(path.getAttribute('fill-opacity')||1);
     if(['red','#f00','#ff0000'].includes(fill)&&opacity<1)path.remove();
    }
    return new XMLSerializer().serializeToString(root);
   });
   const texture=getPetalTexture(entry.asset,'card-stripped',type,1);
   if(!texture?.complete||!texture.naturalWidth)throw new Error(`${entry.key} card texture is not ready`);
   const original=one(),current=one();
   original.getContext('2d').drawImage(source,0,0,110,110);
   current.getContext('2d').drawImage(texture,0,0,110,110);
   const bounds=image=>{
    const pixels=image.getContext('2d').getImageData(0,0,110,110).data;
    let x0=110,y0=110,x1=-1,y1=-1;
    for(let p=3;p<pixels.length;p+=4)if(pixels[p]>12){const i=(p-3)/4,x=i%110,y=Math.floor(i/110);x0=Math.min(x0,x);y0=Math.min(y0,y);x1=Math.max(x1,x);y1=Math.max(y1,y);}
    return {x:x0,y:y0,w:x1-x0+1,h:y1-y0+1};
   };
   const a=alphaBounds(source),b=alphaBounds(texture);
   cardScale.push({key:entry.key,original:a,current:b,delta:{x:b.x-a.x,y:b.y-a.y,w:b.w-a.w,h:b.h-a.h},rmse:measure(original,current)});
  }
  const scaleSheet=document.createElement('canvas'),cardSize=112,cellWidth=132,cellHeight=136,columns=10,headerHeight=60;
  const petalTypes=Object.entries(PETAL_IDS).filter(([,id])=>id>0).sort((a,b)=>a[1]-b[1]);
  scaleSheet.width=columns*cellWidth;scaleSheet.height=headerHeight+Math.ceil(petalTypes.length/columns)*cellHeight;
  const scaleCtx=scaleSheet.getContext('2d');scaleCtx.fillStyle='#41664c';scaleCtx.fillRect(0,0,scaleSheet.width,scaleSheet.height);
  scaleCtx.fillStyle='#fff';scaleCtx.font='15px sans-serif';scaleCtx.fillText(`All ${petalTypes.length} FlorrBt petals · Common`,16,23);
  scaleCtx.fillStyle='#d8e6db';scaleCtx.font='13px sans-serif';
  scaleCtx.fillText('Manual size calibration · Basic = small / Cutter = large · Clay = rounded octagon',16,44);
  const cardBase=await loadReferenceImage('/assets/petals/0_0.svg');
  const renderedBounds=[];
  for(const [i,[key,type]]of petalTypes.entries()){
   const column=i%columns,row=Math.floor(i/columns),x=column*cellWidth,y=headerHeight+row*cellHeight;
   scaleCtx.drawImage(cardBase,x+7,y+2,cardSize,cardSize);
   if(['basic','cutter','clay'].includes(key)){
    scaleCtx.strokeStyle='#ffe2a0';scaleCtx.lineWidth=2;scaleCtx.strokeRect(x+7,y+2,cardSize,cardSize);
   }
   let icon=proceduralPetalImage(type,1);
   const expansion=expansionById.get(type),source=petalAssetFor(type,1);
   if(!icon&&expansion)icon=getPetalTexture(expansion.asset,'card-stripped',type,1);
   if(!icon&&source)icon=await loadReferenceImage('/'+source.replace(/^\.\//,''),stripLivePetalLabel);
   if(!icon?.complete||!icon.naturalWidth)throw new Error(`missing rendered petal texture: ${key}`);
   const iconSize=(cardSize-8)*petalVisualSizeScale(type),centerX=x+7+cardSize/2,centerY=y+2+cardSize/2;
   scaleCtx.drawImage(icon,centerX-iconSize/2,centerY-iconSize/2,iconSize,iconSize);
   const bounds=alphaBounds(icon),factor=iconSize/110;
   renderedBounds.push({key,width:bounds.w*factor,height:bounds.h*factor});
   scaleCtx.fillStyle='#fff';scaleCtx.font='11px sans-serif';scaleCtx.textAlign='center';
   scaleCtx.fillText(`${type} ${key}`,x+7+cardSize/2,y+cardSize+21,cellWidth-8);
  }
  const clayCanvas=one(),clayCtx=clayCanvas.getContext('2d');
  drawProceduralPetal(clayCtx,PETAL_IDS.clay,1,{pos:{x:55,y:55},radius:27,card:true});
  const clayReference=one();clayReference.getContext('2d').drawImage(await loadReferenceImage('/assets/petals/clay.svg'),0,0,110,110);
  const clayReferencePixels=clayReference.getContext('2d').getImageData(0,0,110,110).data;
  const clayRenderedPixels=clayCanvas.getContext('2d').getImageData(0,0,110,110).data;
  let clayRmse=0,clayMass={interior:0,border:0};for(let i=0;i<clayRenderedPixels.length;i+=4){
   for(let c=0;c<3;c++)clayRmse+=(clayRenderedPixels[i+c]*clayRenderedPixels[i+3]/255-
    clayReferencePixels[i+c]*clayReferencePixels[i+3]/255)**2;
   clayRmse+=(clayRenderedPixels[i+3]-clayReferencePixels[i+3])**2;
   for(const pixels of [clayReferencePixels,clayRenderedPixels]){
    const interior=Math.abs(pixels[i]-184)+Math.abs(pixels[i+1]-130)+Math.abs(pixels[i+2]-112);
    const border=Math.abs(pixels[i]-149)+Math.abs(pixels[i+1]-105)+Math.abs(pixels[i+2]-91);
    if(Math.min(interior,border)<90)clayMass[interior<border?'interior':'border']+=pixels[i+3]/255;
   }
  }clayRmse=Math.sqrt(clayRmse/clayRenderedPixels.length);
  const clayReferenceRatio=clayMass.interior/(clayMass.interior+clayMass.border);
  let renderedMass={interior:0,border:0};
  for(let i=0;i<clayRenderedPixels.length;i+=4){
   const interior=Math.abs(clayRenderedPixels[i]-184)+Math.abs(clayRenderedPixels[i+1]-130)+Math.abs(clayRenderedPixels[i+2]-112);
   const border=Math.abs(clayRenderedPixels[i]-149)+Math.abs(clayRenderedPixels[i+1]-105)+Math.abs(clayRenderedPixels[i+2]-91);
   if(Math.min(interior,border)<90)renderedMass[interior<border?'interior':'border']+=clayRenderedPixels[i+3]/255;
  }
  const clayRenderedRatio=renderedMass.interior/(renderedMass.interior+renderedMass.border);
  const visualSizes=petalTypes.map(([key,type])=>{
   const filename=petalAssetFor(type,1).split('/').at(-1).replace('.svg','');
   const info=petalAssetInfo(type,1),box=PETAL_NATIVE_BOXES[filename]||info?.viewBox?.split(/\s+/).map(Number)||[];
   const side=box.length>=4?Math.max(box[2],box[3]):0;
   return {key,type,side,scale:petalVisualSizeScale(type),visualSide:side*petalVisualSizeScale(type)};
  });
  return {compare,masks,sourcePaths,sandstormDifference,sandstormTint,sandBox:PETAL_NATIVE_BOXES.sand,cardScale,visualSizes,
    clayGeometry:{layers:CLAY_ART.map(path=>({fill:path.fill,path:path.d})),borderRatio:CLAY_REFERENCE_BORDER_RATIO,
      centroid:PETAL_ART_METRICS.clay.centroid,rmse:clayRmse,
      interiorRatioDelta:Math.abs(clayReferenceRatio-clayRenderedRatio),
      referenceBounds:alphaBounds(clayReference),renderedBounds:alphaBounds(clayCanvas)},
    renderedBounds,allPetalCount:petalTypes.length,allPetalSheet:scaleSheet.toDataURL('image/png')};
 });
 const sheetPrefix='data:image/png;base64,';
 assert(result.allPetalSheet.startsWith(sheetPrefix),'all-petal comparison sheet was rendered');
 await writeFile(resolve(out,'all-petal-textures.png'),Buffer.from(result.allPetalSheet.slice(sheetPrefix.length),'base64'));
 delete result.allPetalSheet;
 await page.screenshot({path:resolve(out,'comparison.png')});await writeFile(resolve(out,'verification.json'),JSON.stringify(result,null,2));
 assert.deepEqual(errors,[]);assert(result.compare.every(x=>x.rmse<4),JSON.stringify(result.compare));
 assert(result.masks.every(x=>x.maxShellAlphaChanges<10),JSON.stringify(result.masks));assert(result.sandstormDifference>0);
 assert.equal(result.sandstormTint.maxAlphaDifference,0);assert(result.sandstormTint.summonedYellow>result.sandstormTint.normalYellow);
 assert(result.sourcePaths.every(x=>x.identical));
  assert.equal(result.cardScale.length,48);
  assert.equal(result.allPetalCount,131);
  assert.equal(Object.keys(PETAL_VISUAL_SIZE_SCALE).length,35);
  assert.equal(result.clayGeometry.layers.length,2);
  assert.deepEqual(result.clayGeometry.layers.map(layer=>layer.fill),['rgb(184, 130, 112)','rgb(149, 105, 91)']);
  assert(result.clayGeometry.interiorRatioDelta<.02,
    `Clay must retain the reference interior/border area ratio: ${result.clayGeometry.interiorRatioDelta}`);
  for(const k of ['x','y','w','h'])assert(Math.abs(result.clayGeometry.referenceBounds[k]-
    result.clayGeometry.renderedBounds[k])<=1,`Clay ${k} extent drifted`);
  assert(result.visualSizes.every(x=>x.visualSide<=52.02),
    JSON.stringify(result.visualSizes.filter(x=>x.visualSide>52.02)));
  const maxSide=key=>{const row=result.renderedBounds.find(row=>row.key===key);return Math.max(row.width,row.height);};
  assert(maxSide('basic')<maxSide('clay')&&maxSide('clay')<maxSide('cutter'));
  assert(result.renderedBounds.every(row=>Math.max(row.width,row.height)<=maxSide('cutter')+2),
    JSON.stringify(result.renderedBounds.filter(row=>Math.max(row.width,row.height)>maxSide('cutter')+2)));
  assert(result.cardScale.every(x=>Math.abs(x.delta.x)<=1&&Math.abs(x.delta.y)<=1&&
    Math.abs(x.delta.w)<=2&&Math.abs(x.delta.h)<=2),
    JSON.stringify(result.cardScale.filter(x=>Math.abs(x.delta.w)>2||Math.abs(x.delta.h)>2)));
 console.log('PASS native shells/all faces, unclipped Sand, warmer summoned sandstorm with unchanged alpha',JSON.stringify(result));
}finally{await browser.close();}
