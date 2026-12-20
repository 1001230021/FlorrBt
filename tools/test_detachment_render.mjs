import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';
import {chromium} from '../build/render-qa/node_modules/playwright-core/index.mjs';

const browser=await chromium.launch({headless:true,executablePath:
  process.env.FLORRBT_BROWSER_EXECUTABLE||'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe'});
try {
  const page=await browser.newPage();
  await page.route('**/*',async route=>{
    const {pathname}=new URL(route.request().url());
    if(pathname==='/') return route.fulfill({contentType:'text/html',body:'<canvas id="out" width="320" height="320"></canvas>'});
    if(!['/src/flower_renderer.js','/src/native_ghost_renderer.js','/src/entity_detachment_renderer.js','/src/detachment_style.js',
      '/src/map_raster_geometry.js','/src/raster_budget.js','/src/render_profile.js','/src/canvas_memory.js'].includes(pathname)) return route.abort();
    return route.fulfill({contentType:'application/javascript',body:await readFile(new URL(`../web${pathname}`,import.meta.url))});
  });
  await page.goto('http://detachment-render.local');
  const result=await page.evaluate(async()=>{
    const [{drawFlowerFace,stepFlowerFace,getFlowerPalette},{drawGhostComposite,drawDetachmentTexture,detachmentAppearance,detachmentGeometry}]=await Promise.all([
      import('/src/flower_renderer.js'),import('/src/native_ghost_renderer.js')]);
    const {drawDetachedSprite}=await import('/src/entity_detachment_renderer.js');
    const canvas=document.querySelector('#out'),ctx=canvas.getContext('2d',{willReadFrequently:true});
    const actor={},pos={x:160,y:160},radius=35,worldRadius=36,time=2.4,seed=17;
    const face=stepFlowerFace(null,{attacking:false,defending:false,lookX:.3,lookY:-.4},0);
    const ghostPalette={fill:'#cfcfcf',border:'#a6a6a6'};
    const pixels=()=>Array.from(ctx.getImageData(0,0,320,320).data);
    const draw=(e,palette=getFlowerPalette())=>drawDetachmentTexture(ctx,pos,radius,worldRadius,time,seed,actor,face,e,palette);
    ctx.clearRect(0,0,320,320);drawGhostComposite(ctx,pos,radius,worldRadius,time,seed,actor,face);const ghost=pixels();
    ctx.clearRect(0,0,320,320);draw(.5);const matching=pixels();
    let midpointDifference=0;
    for(let i=0;i<ghost.length;i++)midpointDifference=Math.max(midpointDifference,Math.abs(ghost[i]-matching[i]));
    const byteMidpointDifferences=[127/255,128/255].map(e=>{
      ctx.clearRect(0,0,320,320);draw(e);
      return pixels().reduce((maximum,value,index)=>Math.max(maximum,Math.abs(value-ghost[index])),0);
    });
    const samples=[];
    for(const e of [.05,.25,.5,.75,1]){
      ctx.clearRect(0,0,320,320);const {geometry,appearance}=draw(e);
      const data=pixels();let alpha=0,gray=0,count=0;
      for(let i=3;i<data.length;i+=4)if(data[i]){alpha+=data[i];gray+=Math.abs(data[i-1]-data[i-2])+Math.abs(data[i-2]-data[i-3]);count++;}
      samples.push({e,edges:geometry.count,opacity:appearance.opacity,alpha:count?alpha/count:0,gray:count?gray/count:0});
    }
    // Inspect the opaque source to avoid unpremultiplication noise at faded edges.
    const facePixels=actor.ghostCanvas.getContext('2d').getImageData(0,0,actor.ghostCanvas.width,actor.ghostCanvas.height).data;
    let faceDarkest=255;
    for(let i=0;i<facePixels.length;i+=4)if(facePixels[i+3]===255)
      faceDarkest=Math.min(faceDarkest,facePixels[i],facePixels[i+1],facePixels[i+2]);
    const swatches=[.5,.75,1,10].map(e=>{
      const colors=['#000000','#808080','#ffffff'].map(color=>{
        ctx.clearRect(0,0,320,320);
        drawDetachedSprite(ctx,{pos,extent:70,worldRadius,time,seed,value:e},off=>{
          off.fillStyle=color;off.fillRect(130,130,60,60);
        });
        return Array.from(ctx.getImageData(172,167,1,1).data);
      });
      return{e,colors};
    });
    const centerChecks=[];
    for(const e of [.1,.5,.75,1])for(const sourceAlpha of [1,.4]){
      ctx.clearRect(0,0,320,320);
      drawDetachedSprite(ctx,{pos,extent:70,worldRadius,time,seed,value:e},off=>{
        off.fillStyle=`rgba(128,128,128,${sourceAlpha})`;off.fillRect(130,130,60,60);
      });
      const core=ctx.getImageData(156,156,8,8).data;
      const reference=Array.from(ctx.getImageData(172,167,1,1).data);
      let maxColorDifference=0,maxAlphaDifference=0;
      for(let i=0;i<core.length;i+=4){
        for(let c=0;c<3;c++)maxColorDifference=Math.max(maxColorDifference,Math.abs(core[i+c]-reference[c]));
        maxAlphaDifference=Math.max(maxAlphaDifference,Math.abs(core[i+3]-reference[3]));
      }
      centerChecks.push({e,sourceAlpha,reference,maxColorDifference,maxAlphaDifference});
    }
    const transparentCenters=[.1,.5,1].map(e=>{
      ctx.clearRect(0,0,320,320);
      drawDetachedSprite(ctx,{pos,extent:70,worldRadius,time,seed,value:e},off=>{
        off.fillStyle='#808080';off.fillRect(130,130,60,60);
        off.clearRect(150,150,20,20);
      });
      return Array.from(ctx.getImageData(158,158,4,4).data).filter((_,index)=>index%4===3);
    });
    ctx.clearRect(0,0,320,320);draw(.001);
    const lowFace=Array.from(actor.ghostCanvas.getContext('2d').getImageData(0,0,actor.ghostCanvas.width,actor.ghostCanvas.height).data);
    let lowFaceDarkest=255;
    for(let i=0;i<lowFace.length;i+=4)if(lowFace[i+3]===255)
      lowFaceDarkest=Math.min(lowFaceDarkest,lowFace[i],lowFace[i+1],lowFace[i+2]);
    return{midpointDifference,byteMidpointDifferences,samples,faceDarkest,lowFaceDarkest,swatches,centerChecks,transparentCenters,config:detachmentAppearance(getFlowerPalette(),.5).opacity,
      highEdgeCount:detachmentGeometry(36,time,seed,1).count};
  });
  assert.equal(result.midpointDifference,0,'e=0.5 must draw the same pixels as the Ghost renderer');
  assert(result.highEdgeCount>=7&&result.highEdgeCount<=10);
  assert.equal(result.faceDarkest,136,'the strongest flower border and pupil use #888888');
  assert(result.lowFaceDarkest>0,'small detachment must not turn the expression pure black');
  for(const check of result.centerChecks){
    assert(check.maxColorDifference<=8,'sector tips must not brighten the sprite center: '+JSON.stringify(check));
    assert(check.maxAlphaDifference<=5,'sector tips must not accumulate opacity: '+JSON.stringify(check));
  }
  assert(result.transparentCenters.every(alphas=>alphas.every(alpha=>alpha===0)),
    'center compositing preserves intentional transparent holes in the source');
  for(const {e,colors} of result.swatches){
    const expectedFloor=Math.round(Math.max(0,Math.min(1,(e-.5)*2))*136);
    assert(colors[0].slice(0,3).every(value=>Math.abs(value-expectedFloor)<=2),JSON.stringify({e,colors,expectedFloor}));
    assert(colors[2].slice(0,3).every(value=>value>=253),'white stays white after lifting the black endpoint');
    assert(colors[0][0]<colors[1][0]&&colors[1][0]<colors[2][0],'the lifted filter preserves shade ordering: '+JSON.stringify({e,colors}));
  }
  assert.equal(result.config,.62);
  assert(result.samples[0].opacity>result.samples[2].opacity&&result.samples[2].opacity>result.samples[4].opacity);
  assert(result.samples[0].edges>result.samples[1].edges&&result.samples[1].edges>result.samples[2].edges);
  assert(result.samples[2].edges>result.samples[3].edges&&result.samples[3].edges>result.highEdgeCount);
  assert(result.samples.every(sample=>Number.isFinite(sample.alpha)&&sample.alpha>0));
  console.log('PASS Ghost calibration pixels, seven-side minimum, gray dark endpoint, material fading, and valid alpha',JSON.stringify(result));
} finally {await browser.close();}
