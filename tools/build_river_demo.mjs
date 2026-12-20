import fs from 'node:fs';
const read=file=>fs.readFileSync(file,'utf8');
const map=JSON.parse(read('data/maps/river_demo.tmj'));
const ts=JSON.parse(read('data/tiles/ford.tsj'));
const imgs=ts.tiles.map(t=>'data:image/svg+xml;base64,'+fs.readFileSync('data/tiles/'+t.image).toString('base64'));
const script=read('web/src/water_surface.js').replaceAll('export function','function');
fs.mkdirSync('artifacts',{recursive:true});
fs.writeFileSync('artifacts/river-demo.html',`<!doctype html><html lang="zh-CN"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>FBT · 溪流与海岸</title>
<style>*{box-sizing:border-box}body{margin:0;background:#132f2a;color:#f6ffe7;font:16px system-ui;display:grid;min-height:100vh;place-items:center}main{width:min(96vw,145vh,1500px)}header,footer,nav{display:flex;align-items:center;gap:12px;flex-wrap:wrap}header{margin:0 0 14px}footer{margin:14px 0;color:#c9e2d4;font-size:14px}strong{font-size:21px}span{color:#a9df92;font-weight:700}output{margin-left:auto;font-variant-numeric:tabular-nums}canvas{display:block;width:100%;border-radius:15px;touch-action:none;cursor:crosshair}button{cursor:pointer;border:0;border-radius:9px;background:#295046;color:inherit;padding:8px 16px;font:inherit}button:hover,button:focus{background:#42785c}nav{margin-left:auto;gap:7px}</style>
<main><header><span>FBT</span><strong>溪流与海岸</strong><output></output></header>
<canvas width="1536" height="864"></canvas>
<footer>WASD / 方向键移动 · 按住地图跟随 · 空格返回起点<nav></nav></footer></main>
<script>
${script}
const input=${JSON.stringify(map)},ts=${JSON.stringify(ts)},sources=${JSON.stringify(imgs)};
const c=document.querySelector('canvas'),ctx=c.getContext('2d'),T=96;
const layers=input.layers.map(l=>({...l,tiles:l.data}));
const map={...input,tileWidth:T,tileHeight:T,renderLayers:layers,waterTiles:buildWaterTiles([{ref:{firstgid:1},tileset:ts}])};
const background=document.createElement('canvas');background.width=c.width;background.height=c.height;
const bg=background.getContext('2d'),walls=[],keys=new Set();
let x=240,y=432,vx=0,vy=0,aim=null,last=0;
const labels={land:['草地',1,1],sand:['沙滩',1,1],shallow_water:['浅水',.85,.8],water:['水域',.65,.6],deep_water:['深水',.45,.4],bridge:['桥面',1,1]};
function surface(){
 const i=Math.floor(x/T)+16*Math.floor(y/T);
 for(let l=layers.length-1;l>=0;l--){
 const raw=layers[l].data[i],tile=ts.tiles[(raw&0xfffffff)-1];if(!tile?.properties)continue;
 const prop=Object.fromEntries(tile.properties.map(p=>[p.name,p.value]));
 if(!prop.surface)continue;
 const path=map.waterTiles.get(tile.id+1)?.shape;
 let u=x%T/T*256,v=y%T/T*256;if(raw>>>31)u=256-u;
 if(path&&!bg.isPointInPath(path,u,v))continue;
 return [...labels[prop.surface],prop.current_y||0]
 }return [...labels.land,0]
}
function reset(a,b){x=a*T;y=b*T;vx=vy=0;aim=null}
for(const [label,a,b] of [['河流',5.5,1.6],['桥面',5.5,4.5],['高地',7.45,2.5],['海滩',11.5,5.5],['深水',15.4,4.5]]){
 const btn=document.createElement('button');btn.textContent=label;btn.onclick=()=>reset(a,b);document.querySelector('nav').append(btn)}
onkeydown=e=>{if(e.code==='Space'){reset(2.5,4.5);e.preventDefault()}if(e.key.startsWith('Arrow'))e.preventDefault();keys.add(e.code)};
onkeyup=e=>keys.delete(e.code);onblur=()=>{keys.clear();aim=null};
function point(e){const r=c.getBoundingClientRect();aim=[(e.clientX-r.left)*c.width/r.width,(e.clientY-r.top)*c.height/r.height]}
c.onpointerdown=e=>{c.setPointerCapture(e.pointerId);point(e)};c.onpointermove=e=>{if(aim)point(e)};c.onlostpointercapture=()=>aim=null;
function disk(a,b,r,col,edge,w){ctx.beginPath();ctx.arc(a,b,r,0,7);ctx.fillStyle=col;ctx.fill();if(w){ctx.strokeStyle=edge;ctx.lineWidth=w;ctx.stroke()}}
function frame(now){
 const dt=Math.min(.035,(now-last)/1000);last=now;
 const [name,speed,acc,flow]=surface();
 const held=(a,b)=>Number(keys.has(a)||keys.has(b));
 let dx=held('KeyD','ArrowRight')-held('KeyA','ArrowLeft'),dy=held('KeyS','ArrowDown')-held('KeyW','ArrowUp');
 if(aim){dx=(aim[0]-x)/24;dy=(aim[1]-y)/24}
 const scale=220*speed/Math.max(1,Math.hypot(dx,dy)),ax=dx*scale-vx,ay=dy*scale-vy;
 const f=Math.min(1,dt*1250*acc/Math.max(.001,Math.hypot(ax,ay)));vx+=ax*f;vy+=ay*f;
 x=Math.min(c.width-17,Math.max(17,x+vx*dt));y=Math.min(c.height-17,Math.max(17,y+(vy+flow*T/512)*dt));
 for(const [a,b] of walls){
 const ex=b.x-a.x,ey=b.y-a.y;
 const u=Math.max(0,Math.min(1,((x-a.x)*ex+(y-a.y)*ey)/(ex*ex+ey*ey)));
 const px=a.x+u*ex,py=a.y+u*ey;
 const d=Math.hypot(px-x,py-y);if(d>0&&d<17){x=px+(x-px)*17/d;y=py+(y-py)*17/d}
 }
 ctx.drawImage(background,0,0);drawWater(ctx,map,{x:0,y:0},1,c.width,c.height,now,{x,y,radius:17});

 for(let j=0;j<5;j++){let a=now*.0017+j*Math.PI*.4;disk(x+Math.cos(a)*34,y+Math.sin(a)*34,7,'#fff','#dcdcdc',2)}
 disk(x,y,17,'#ffe763','#d3bd46',3);disk(x-5,y-4,2.4,'#343434');disk(x+5,y-4,2.4,'#343434');
 ctx.beginPath();ctx.arc(x,y,8,.52,2.62);ctx.strokeStyle='#343434';ctx.lineWidth=2;ctx.stroke();
 document.querySelector('output').textContent=name+'　移速上限 '+Math.round(speed*100)+'%　'+(flow?'↓ 水流 '+flow:'无水流');
 requestAnimationFrame(frame)
}
Promise.all(sources.map(async src=>{const img=new Image();img.src=src;await img.decode();return img})).then(imgs=>{
 for(let layer of layers)layer.data.forEach((raw,i)=>{if(!raw)return;const id=(raw&0xfffffff)-1,a=i%16*T,b=Math.floor(i/16)*T;
 bg.save();bg.translate(a,b);if(raw>>>31){bg.translate(T,0);bg.scale(-1,1)}bg.drawImage(imgs[id],0,0,T,T);bg.restore();
 for(const o of ts.tiles[id].objectgroup?.objects||[])if(o.polyline){
 const points=o.polyline.map(p=>({x:a+p.x*T/256,y:b+p.y*T/256}));
 for(let j=1;j<points.length;j++)walls.push([points[j-1],points[j]]);
 }});
 if(location.hash==='#river') reset(5.5,1.6);requestAnimationFrame(frame)});
</script></html>`);
