// 从原生 SVG 提取挂弹；服务端尺寸、挂点与客户端图像共用测量结果。
import { readFile, writeFile } from 'node:fs/promises';
import { chromium } from '../build/render-qa/node_modules/playwright-core/index.mjs';
const base = new URL('../', import.meta.url);
const browser = await chromium.launch({headless:true, executablePath:process.env.FLORRBT_BROWSER_EXECUTABLE || 'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe'});
try {
  const page = await browser.newPage();
  const sources = await Promise.all(['mecha_wasp','hel_wasp','wasp','scorpion'].map(async key => ({key,
    text:await readFile(new URL(`web/assets/expansion/mobs/${key}.svg`,base),'utf8')})));
  const result = await page.evaluate(sources => {
    const output = {};
    const round = n => +n.toFixed(9), facing = -Math.PI*.75;
    for (const {key,text} of sources) {
      const host = document.createElement('div'); host.innerHTML=text;document.body.append(host);
      const root=host.querySelector('svg'); root.querySelectorAll('[clip-path]').forEach(n=>n.removeAttribute('clip-path'));
      const paths=[...root.querySelectorAll('path')], hel=key==='hel_wasp', scorpion=key==='scorpion';
      const anchor=scorpion?[53,53]:hel?[61.7,61.7]:[60.9,60.9],bodyRadius=scorpion?27:hel?29.57:30.39;
      output[key]=Array.from({length:hel?5:1},(_,slot)=>{
        const indices=scorpion?[22,23]:hel?[slot*2,slot*2+1]:key==='wasp'?[0,1]:[0,1,2,3,4,5];
        const boxes=indices.map(i=>paths[i].getBBox());
        const padding=scorpion?1.3335:0;
        const x=Math.min(...boxes.map(b=>b.x))-padding,y=Math.min(...boxes.map(b=>b.y))-padding;
        const w=Math.max(...boxes.map(b=>b.x+b.width))-x+padding,h=Math.max(...boxes.map(b=>b.y+b.height))-y+padding;
        const center=[x+w/2,y+h/2],radius=Math.max(w,h)/2;
        const vertices=(paths[hel?slot*2:key==='wasp'?0:3].getAttribute('d').match(/[-+]?(?:\d*\.\d+|\d+\.?\d*)/g)||[]).map(Number);
        // 两种原图的三角形均为相对 m 后连续两条 l，第二条位移从上一顶点继续累加。
        const [a,b,c,d,e,f]=vertices;
        const tip=[a,b],base=[a+c+e/2,b+d+f/2];
        if(scorpion){tip[0]=62.071;tip[1]=62.071;base[0]=65.371;base[1]=65.371;}
        const angle=Math.atan2(tip[1]-base[1],tip[0]-base[0]);
        const dx=(center[0]-anchor[0])/bodyRadius,dy=(center[1]-anchor[1])/bodyRadius;
        const clone=root.cloneNode(true);
        [...clone.querySelectorAll('path')].forEach((p,i)=>{if(!indices.includes(i))p.remove();});
        clone.querySelectorAll('clipPath,text').forEach(n=>n.remove());
        clone.setAttribute('viewBox',`${x-.1} ${y-.1} ${w+.2} ${h+.2}`);
        clone.setAttribute('width',String((w+.2)*8));clone.setAttribute('height',String((h+.2)*8));
        const filename=hel?`hel_wasp_missile${slot?`_${slot}`:''}.svg`:`${key}_missile.svg`;
        return {slot,paths:indices,anchor:center.map(round),radius:round(radius),box:{x:round(x-.1),y:round(y-.1),w:round(w+.2),h:round(h+.2)},
          sourceAngle:round(angle),offset:[round(dx*Math.cos(facing)+dy*Math.sin(facing)),round(-dx*Math.sin(facing)+dy*Math.cos(facing))],
          radiusScale:round(radius/bodyRadius),facingOffset:round(Math.atan2(Math.sin(angle-facing),Math.cos(angle-facing))),
          asset:`./assets/expansion/mobs/${filename}`,filename,svg:new XMLSerializer().serializeToString(clone)};
      });
      host.remove();
    }
    return output;
  },sources);
  for(const entries of Object.values(result))for(const item of entries){
    await writeFile(new URL(`web/assets/expansion/mobs/${item.filename}`,base),item.svg+'\n');delete item.svg;
  }
  await writeFile(new URL('web/src/wasp_missile_geometry.js',base),`// 由 tools/extract_wasp_missiles.mjs 从原 SVG 生成。\nexport const WASP_MISSILE_GEOMETRY = Object.freeze(${JSON.stringify(result,null,2)});\n`);
  const cpp=entries=>entries.map(i=>`    SWaspMissileMount{${[...i.offset,i.radiusScale,i.facingOffset].map(v=>v.toFixed(9)+'f').join(', ')}}`).join(',\n');
  await writeFile(new URL('src/Shared/wasp_missile_geometry.h',base),`#pragma once\n#include <array>\n#include <span>\n// 由 tools/extract_wasp_missiles.mjs 从原 SVG 生成；偏移和半径以宿主半径为单位。\nstruct SWaspMissileMount { float forward, side, radius, angle; };\nenum class EWaspMissileModel { Normal, Mecha, Hel, Scorpion };\ninline constexpr std::array wasp_missile_mounts{\n${cpp(result.wasp)}\n};\ninline constexpr std::array scorpion_missile_mounts{\n${cpp(result.scorpion)}\n};\ninline constexpr std::array mecha_wasp_missile_mounts{\n${cpp(result.mecha_wasp)}\n};\ninline constexpr std::array hel_wasp_missile_mounts{\n${cpp(result.hel_wasp)}\n};\ninline std::span<const SWaspMissileMount> WaspMissileMounts(EWaspMissileModel model)\n{\n    switch (model)\n    {\n    case EWaspMissileModel::Scorpion: return scorpion_missile_mounts;\n    case EWaspMissileModel::Normal: return wasp_missile_mounts;\n    case EWaspMissileModel::Hel: return hel_wasp_missile_mounts;\n    default: return mecha_wasp_missile_mounts;\n    }\n}\n`);
  console.log(JSON.stringify(result));
} finally {await browser.close();}
