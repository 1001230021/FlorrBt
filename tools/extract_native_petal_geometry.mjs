// 离线提取原 SVG 的实际轮廓、描边和随机面素材，运行时不做 DOM 测量。
import {readFile,readdir,writeFile} from 'node:fs/promises';
import {chromium} from '../build/render-qa/node_modules/playwright-core/index.mjs';
const base=new URL('../',import.meta.url),directory=new URL('web/assets/petals/',base);
const inputs=await Promise.all((await readdir(directory)).filter(f=>f.endsWith('.svg')).map(async file=>({file,text:await readFile(new URL(file,directory),'utf8')})));
const browser=await chromium.launch({headless:true,executablePath:process.env.FLORRBT_BROWSER_EXECUTABLE||'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe'});
try{
 const page=await browser.newPage();
 const output=await page.evaluate(inputs=>{
  const boxes={},random={},clay=[];
  const round=n=>+n.toFixed(6),matrixArray=m=>[m.a,m.b,m.c,m.d,m.e,m.f].map(round);
  for(const {file,text}of inputs){
   const name=file.slice(0,-4),host=document.createElement('div');host.innerHTML=text;document.body.append(host);
   const root=host.querySelector('svg');if(!root){host.remove();continue;}
   root.querySelectorAll('text').forEach(n=>n.remove());
   for(const clip of root.querySelectorAll('clipPath')){
    const rect=clip.querySelector('rect');
    if(rect&&Math.abs(+rect.getAttribute('width')-91.667)<.01){
     const ref=`url(#${clip.id})`;root.querySelectorAll('[clip-path]').forEach(n=>{if(n.getAttribute('clip-path')===ref)n.removeAttribute('clip-path');});clip.remove();
    }
   }
   const all=[...root.querySelectorAll('path')].filter(p=>!p.closest('defs,clipPath'));
   for(let i=0;i<all.length-1;i++)if(all[i].getAttribute('fill')==='none'&&/^#000(?:000)?$/.test(all[i].getAttribute('stroke')||'')&&
    /^#fff(?:fff)?$/.test(all[i+1].getAttribute('fill')||'')&&all[i].getAttribute('d')===all[i+1].getAttribute('d')){all[i].remove();all[i+1].remove();i++;}
   const paths=all.filter(p=>p.isConnected);
   const selected=['sand','peas','grapes','blueberries'].includes(name)?paths.slice(0,2):name==='laser'?paths.filter(p=>!(p.getAttribute('fill')==='red'&&p.hasAttribute('fill-opacity'))):paths;
   const inv=root.getCTM().inverse();
   const measure=p=>{
    const b=p.getBBox(),style=getComputedStyle(p),stroke=style.stroke!=='none'?parseFloat(style.strokeWidth)/2:0;
    const m=inv.multiply(p.getCTM());
    const points=[b.x-stroke,b.x+b.width+stroke].flatMap(x=>[b.y-stroke,b.y+b.height+stroke].map(y=>new DOMPoint(x,y).matrixTransform(m)));
    return {x:Math.min(...points.map(p=>p.x)),y:Math.min(...points.map(p=>p.y)),r:Math.max(...points.map(p=>p.x)),b:Math.max(...points.map(p=>p.y))};
   };
   const measured=selected.map(measure);
   if(measured.length){
    const x=Math.min(...measured.map(b=>b.x)),y=Math.min(...measured.map(b=>b.y)),w=Math.max(...measured.map(b=>b.r))-x,h=Math.max(...measured.map(b=>b.b))-y;
    const side=Math.max(w,h)*1.04;
    boxes[name]=[round(x+w/2-side/2),round(y+h/2-side/2),round(side),round(side)];
   }
   if(['dice','domino','chip'].includes(name)){
    const bodyCount=name==='domino'?3:2;
    const descriptor=p=>{const s=getComputedStyle(p);return {d:p.getAttribute('d'),matrix:matrixArray(inv.multiply(p.getCTM())),fill:s.fill,
     stroke:s.stroke,width:parseFloat(s.strokeWidth),opacity:+s.opacity,rule:s.fillRule};};
    const body=paths.slice(0,bodyCount).map(measure),x=Math.min(...body.map(b=>b.x)),y=Math.min(...body.map(b=>b.y));
    const w=Math.max(...body.map(b=>b.r))-x,h=Math.max(...body.map(b=>b.b))-y;
    const pipNodes=paths.slice(bodyCount),centers=pipNodes.map(p=>{const b=p.getBBox();return new DOMPoint(b.x+b.width/2,b.y+b.height/2).matrixTransform(inv.multiply(p.getCTM()));});
    random[name]={anchor:[round(x+w/2),round(y+h/2)],body:paths.slice(0,bodyCount).map(descriptor),dots:pipNodes.map(descriptor),
     centers:centers.map(p=>[round(p.x),round(p.y)]),pip:pipNodes.length?descriptor(pipNodes[0]):null};
    if(name==='dice'){
     random[name].faceCenters=[[round(x+w/2),round(y+h/2)]];random[name].spacing=5.714;
    }else if(name==='domino'){
     random[name].faceCenters=[centers.slice(0,2),centers.slice(2)].map(group=>[round(group.reduce((s,p)=>s+p.x,0)/group.length),round(group.reduce((s,p)=>s+p.y,0)/group.length)]);
     random[name].spacing=4.571;
    }
   }
   if(name==='clay') clay.push(...paths.slice(0,2).map(p=>{
    const s=getComputedStyle(p);
    return {d:p.getAttribute('d'),matrix:matrixArray(inv.multiply(p.getCTM())),fill:s.fill,
      opacity:+s.opacity,rule:s.fillRule};
   }));
   host.remove();
  }
  return {boxes,random,clay};
 },inputs);
 await writeFile(new URL('web/src/native_petal_geometry.js',base),'// 由 tools/extract_native_petal_geometry.mjs 从本地原 SVG 生成。\nexport const PETAL_NATIVE_BOXES=Object.freeze('+JSON.stringify(output.boxes)+');\nexport const RANDOM_PETAL_ART=Object.freeze('+JSON.stringify(output.random)+');\nexport const CLAY_ART=Object.freeze('+JSON.stringify(output.clay)+');\n');
 console.log(`Extracted ${Object.keys(output.boxes).length} native bounds and ${Object.keys(output.random).length} random-petal shells.`);
}finally{await browser.close();}
