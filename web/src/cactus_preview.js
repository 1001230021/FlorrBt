import { loadVisualImage, whenVisualReady } from './visual_assets.js';
import { CACTUS_SVG } from './cactus_svg_data.js';
import { drawProceduralCactus, cactusGeometry, cactusNativeGeometry, CACTUS_REFERENCE_WORLD_RADIUS } from './cactus_renderer.js';

const canvas=document.querySelector('#comparison'),ctx=canvas.getContext('2d');
const original=loadVisualImage('./assets/expansion/mobs/cactus.svg');
if(!await whenVisualReady(original)) throw new Error('原生 Cactus SVG 加载失败');
const referenceRadius=CACTUS_REFERENCE_WORLD_RADIUS, screenRadius=115;
const sourceScale=screenRadius/cactusNativeGeometry.bodyRadius;
function raw(context,x,y){const s=sourceScale;context.drawImage(original,x-55*s,y-55*s,110*s,110*s);}
function generated(context,x,y){drawProceduralCactus(context,{x,y},screenRadius,referenceRadius,0);}
function label(text,x,y,size=17){ctx.fillStyle='#26392b';ctx.font=`600 ${size}px system-ui`;ctx.textAlign='center';ctx.fillText(text,x,y);}
ctx.fillStyle='#ecdeb7';ctx.fillRect(0,0,1320,1050);
label('Wiki 原 SVG：Mob_2.svg',220,35);raw(ctx,220,205);
label('程序生成：Common / 10 根原生黑刺',660,35);generated(ctx,660,205);
label('原 SVG 与程序生成叠加',1100,35);raw(ctx,1100,205);ctx.save();ctx.globalAlpha=.5;generated(ctx,1100,205);ctx.restore();

// Native browser raster comparison of source and procedural reference sizes.
const a=document.createElement('canvas'),b=document.createElement('canvas');
a.width=a.height=b.width=b.height=380;
raw(a.getContext('2d'),190,190);generated(b.getContext('2d'),190,190);
const pa=a.getContext('2d').getImageData(0,0,380,380).data,pb=b.getContext('2d').getImageData(0,0,380,380).data;
let sum=0,changed=0,max=0;
for(let i=0;i<pa.length;i+=4){let pixel=0;for(let k=0;k<4;k++){const d=Math.abs(pa[i+k]-pb[i+k]);sum+=d;pixel=Math.max(pixel,d);max=Math.max(max,d);}if(pixel>8)changed++;}
const error=sum/pa.length;
label(`浏览器像素平均通道差 ${error.toFixed(4)} / 255；差值 > 8 的像素 ${changed}`,660,385,15);

label('同一世界缩放：圆身变大，黑色尖刺路径与尺寸不变',660,445,21);
for(const [worldRadius,x] of [[36,150],[108,430],[324,930]]){
  const zoom=.66,geometry=cactusGeometry(worldRadius);
  drawProceduralCactus(ctx,{x,y:700},worldRadius*zoom,worldRadius,0);
  label(`世界半径 ${worldRadius} · ${geometry.spikes.length} 根`,x,965,17);
}
const length=cactusNativeGeometry.spines[0].length*cactusNativeGeometry.sourceToWorld;
const width=cactusNativeGeometry.spines[0].width*cactusNativeGeometry.sourceToWorld;
document.querySelector('#status').textContent='原 SVG / 程序生成已渲染';
document.querySelector('#geometry').textContent=`固定原生尖刺高度约 ${length.toFixed(4)}、底边约 ${width.toFixed(4)} 世界单位。十种原路径各自保留导出精度，不随稀有度缩放；Common 身体和描边也直接使用原始路径。无内部尖刺。`;
document.querySelector('#source').textContent=`原文件 SHA-256: ${CACTUS_SVG.sha256}`;
canvas.dataset.comparison=JSON.stringify({meanChannelError:error,changedPixelsOver8:changed,maxChannelError:max,referenceSpines:10,length,width,sourceHash:CACTUS_SVG.sha256});
