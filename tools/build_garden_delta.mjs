// Run after build_garden_terraces.mjs. Coordinates are in tiles until rasterization.
import fs from 'node:fs';
import assert from 'node:assert/strict';
import { honeycombPalette } from './generators/honeycomb_palette.mjs';
const W=36,H=22,tiles=[],lookup=new Map();
const map={type:'map',version:'1.10',tiledversion:'1.11.2',orientation:'orthogonal',renderorder:'right-down',
 width:W,height:H,tilewidth:512,tileheight:512,infinite:false,compressionlevel:-1,nextobjectid:1,layers:[],
 tilesets:[{firstgid:1,source:'../tiles/garden_delta.tsj'}]};
const read=file=>fs.readFileSync('data/tiles/'+file,'utf8');
function write(file,data){
 fs.writeFileSync('data/'+file,typeof data==='string'?data:JSON.stringify(data,null,1)+'\n');
}
const geom=(pts,kind='polygon',name='wall')=>({type:'',name,x:0,y:0,width:0,height:0,visible:true,rotation:0,
 [kind]:pts.map(([x,y])=>({x,y}))});
function register(image,svg,objects=[],props={}){
 if(lookup.has(image))return lookup.get(image);
 const id=tiles.length,tile={id,image,imagewidth:256,imageheight:256};
 if(objects.length)tile.objectgroup={draworder:'index',type:'objectgroup',objects:objects.map((o,i)=>({...o,id:i+1}))};
 tile.properties=Object.entries(props).map(([name,value])=>({name,value,type:typeof value==='number'?'float':'string'}));
 if(svg)write('tiles/'+image,'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 256 256" width="256" height="256" stroke-linejoin="round" stroke-linecap="round">'+svg+'</svg>');
 tiles.push(tile);lookup.set(image,id+1);return id+1;
}
function use(file){
 const src=JSON.parse(read(file+'.tsj'));
 return src.tiles.map(t=>({...t,ref:()=>register(t.image,null,t.objectgroup?.objects,Object.fromEntries((t.properties||[]).map(p=>[p.name,p.value])))}));
}
function layer(name,fn){
 map.layers.push({name,id:map.layers.length+1,type:'tilelayer',visible:true,opacity:1,x:0,y:0,width:W,height:H,
 data:Array.from({length:W*H},(_,i)=>fn(i%W,Math.floor(i/W))||0)});
}
const body=f=>read(f).replace(/^[\s\S]*?<svg[^>]*>|<\/svg>\s*$/g,'');
const path=p=>'M'+p.join('L')+'Z';
const cut=(key,d,s)=>'<defs><clipPath id="'+key+'"><path d="'+d+'"/></clipPath></defs><g clip-path="url(#'+key+')">'+s+'</g>';
const maskAt=(x,y,test)=>+test(x,y)+2*test(x+1,y)+4*test(x,y+1)+8*test(x+1,y+1);
const rot=([x,y],k)=>[[x,y],[256-y,x],[256-x,256-y],[y,256-x]][k];
const turns=[0,0,1,0,3,3,0,1,2,1,1,2,2,0,3,0];
// Common edge anchors let one continuous hedge change material mid-turn.
function outline(m,wall=false){
 if(!m)return [];
 if(m===15)return [[[0,0],[256,0],[256,256],[0,256]]];
 if(m===6||m===9)return (m===6?[2,4]:[1,8]).flatMap(k=>outline(k,wall));
 const n=m.toString(2).split('1').length-1;
 const shape=(wall?[
 [[128,0],[133,29],[119,49],[122,78],[101,98],[72,93],[60,118],[34,126],[21,117],[0,128]],
 [[0,128],[25,114],[43,128],[72,119],[104,142],[124,127],[144,136],[176,111],[201,128],[229,116],[256,128]],
 [[128,0],[117,25],[140,48],[131,66],[151,95],[179,92],[182,115],[210,130],[227,115],[256,128]]
 ]:[
 [[128,0],[119,38],[104,54],[108,80],[74,105],[34,110],[0,128]],
 [[0,128],[38,114],[81,120],[113,143],[151,151],[182,129],[223,111],[256,128]],
 [[128,0],[133,34],[153,57],[149,79],[182,101],[229,108],[256,128]]
 ])[n-1];
 return [[...shape,...[[[0,0]],[[256,0],[0,0]],[[256,256],[0,256],[0,0]]][n-1]].map(p=>rot(p,turns[m]))];
}
const biomes=[
 ['meadow','meadow_grove_spring_c_','meadow_grove_hedge_c_0',()=>true],
 ['garden','grass_c_','bush_c_0',(x,y)=>x<11+1.45*Math.cos(y*.7)&&y>8+1.7*Math.sin(x*.58)],
 ['apiary','garden_apiary_floor_1_','garden_apiary_wall_c_0',(x,y)=>x<11.5+1.5*Math.cos(y*.83)&&y<7.9+1.2*Math.cos(x*.76)],
 ['autumn','garden_autumn_floor_0_','garden_autumn_wall_c_0',(x,y)=>x>22+1.5*Math.sin(y*.77)&&y<9.8+1.3*Math.cos(x*.66)],
 ['moss','garden_moss_floor_0_','garden_moss_wall_c_0',(x,y)=>x>20+1.5*Math.sin(y*.6)&&y>10.4+1.3*Math.sin(x*.68)]
];
const zones=(x,y)=>biomes.map(([name,floor,wall,test])=>({name,floor,wall,m:maskAt(x,y,test)}));
function visibleZones(x,y){
 const z=zones(x,y).filter(a=>a.m);
 return z.slice(z.findLastIndex(a=>a.m===15));
}
for(const [name,base,,test] of biomes)layer(name,(x,y)=>{
 const m=maskAt(x,y,test);if(!m)return 0;
 if(m===15)return register(base+((x*71+y*23+x*y)%4)+'.svg');
 return register('delta_ground_'+name+'_'+m+'.svg',cut('g',outline(m).map(path).join(''),body(base+(m%4)+'.svg')));
});
// Small secondary clearings pick up the second floor material of each habitat.
for(const [name,cx,cy,rx,ry] of [['apiary',6,4,2.6,1.6],['moss',23,19,2.8,1.7]]){
 layer(name+'_glade',(x,y)=>{
  const m=maskAt(x,y,(a,b)=>((a-cx)/rx)**2+((b-cy)/ry)**2<1);if(!m)return 0;
  const base='garden_'+name+'_floor_'+(name==='apiary'?0:1)+'_'+(m%4)+'.svg';
  if(m===15)return register(base);
  return register('delta_glade_'+name+'_'+m+'.svg',cut('patch',outline(m).map(path).join(''),body(base)));
 });
}
function clip(poly,x,y){
 let p=poly.map(([a,b])=>[256*(a-x),256*(b-y)]);
 for(const k of [0,1])for(const limit of [0,256]){
  const next=[];
  p.forEach((a,i)=>{
   const b=p[(i+1)%p.length],ok=z=>limit?z[k]<=limit:z[k]>=limit;
   if(ok(a))next.push(a);
   if(ok(a)!==ok(b))next.push(a.map((v,j)=>v+(b[j]-v)*(limit-a[k])/(b[k]-a[k])));
  });p=next;
 }
 p=p.map(a=>a.map(v=>Math.round(v*100)/100));
 p=p.filter((a,i)=>String(a)!==String(p[(i+1)%p.length]));
 if(p.length<3||Math.abs(p.reduce((s,[a,b],i)=>s+a*p[(i+1)%p.length][1]-b*p[(i+1)%p.length][0],0))<1)return [];
 return p;
}
const full=p=>p.length===4&&p.every(a=>a.every(v=>v===0||v===256));
function patch(name,x,y,p,kind,dx=0,dy=0){
 if(!p.length)return 0;
 const color=kind==='water'?'35b6de':'64d6d6';
 const props={surface:kind,current_x:dx,current_y:dy};
 const key=full(p)?'full_'+kind+'_'+dx+'_'+dy:name+'_'+x+'_'+y;
 return register('delta_'+key+'.svg','<path fill="#'+color+'" d="'+path(p)+'"/>',full(p)?[]:[geom(p,'polygon','surface')],props);
}
const center=y=>17.5+1.7*Math.sin((y-5.5)*.53)+.45*Math.sin((y-5.5)*1.1);
function strip(y,width){
 const side=s=>Array.from({length:5},(_,i)=>{const a=y+i*.25;return [center(a)+s*(width+.13*Math.sin(a*2.7)),a]});
 return [...side(-1),...side(1).reverse()];
}
for(const [kind,r,speed] of [['shallow_water',1.8,38],['water',1.07,88]]){
 layer('stream_'+kind,(x,y)=>patch('stream_'+kind,x,y,clip(strip(y,r),x,y),kind,Math.round(speed*(center(y+1)-center(y))),speed));
}
const pond=Array.from({length:110},(_,i)=>{
 const a=i*2*Math.PI/110,r=1+.07*Math.cos(5*a)+.05*Math.sin(9*a)+.025*Math.cos(16*a);
 return [28.4+5.82*r*Math.cos(a),15.7+4.55*r*Math.sin(a)];
});
layer('pond',(x,y)=>patch('pool',x,y,clip(pond,x,y),'water'));
const ford=use('ford');
layer('bridges',(x,y)=>[5,16].includes(y)&&Math.abs(x+.5-Math.round(center(y+.5)-.5)-.5)<=2?ford.find(t=>t.image==='ford_bridge.svg').ref():0);

const key=(x,y)=>x+','+y;
const placed=new Map();
const bed=(x,y,mask,floor)=>placed.set(key(x,y),{mask,floor});
// Open terraces with cut-through entrances on the east.
function terrace(x,y,w,h,base){
 for(let a=0;a<w;a++)for(let b=0;b<h;b++){
  const mask=!a?(!b?6:b===h-1?3:5):(!b||b===h-1?10:0);
  bed(x+a,y+b,mask,base);
 }
}
terrace(9,10,5,4,'meadow_grove_hay_c_');
terrace(25,3,5,4,'garden_autumn_floor_1_');
const edges=use('garden_edges');
layer('upper_floor',(x,y)=>{
 const cell=placed.get(key(x,y));
 if(!cell){
  const prev=placed.get(key(x-1,y));if(!prev)return 0;
  // Let the path taper into the lower ground at the walkable end.
  const side=!placed.has(key(x-1,y-1))?0:!placed.has(key(x-1,y+1))?2:1;
  const d=['M0 128C66 128 108 157 115 198S155 227 155 256H0Z',
   'M0 0H155C155 47 120 51 124 94S188 175 155 256H0Z',
   'M0 0H155C143 48 108 37 92 76S46 128 0 128Z'][side];
  return register('delta_ramp_'+prev.floor+side+'.svg',cut('ramp',d,body(prev.floor+side+'.svg')));
 }
 const {mask:m,floor}=cell,src=floor+(x+y)%4+'.svg';if(!m)return register(src);
 const north=m===10&&!placed.has(key(x,y+1));
 const name=north?'north':m;
 const template=body('ford_floor_'+name+'.svg').split('</defs>')[0];
 return register('delta_'+floor+name+'.svg',template+'</defs><g clip-path="url(#upper)">'+body(src)+'</g>');
});
layer('contours',(x,y)=>edges[(placed.get(key(x,y))?.mask||0)-1]?.ref());
// Explicit spine points ensure connected walls straddle zone boundaries.
const runs=[
 [0,0,12],[1,0,5],[2,0,2],[3,0,1],[0,22,36],[1,26,32],[1,35,36],[2,36,36],
 [4,0,1],[4,9,13],[3,11,13],[5,12,12],[6,4,7],[7,4,4],
 [5,32,36],[6,34,36],[7,35,36],[8,35,36],[9,36,36],[10,36,36],[11,35,36],[12,36,36],
 [7,22,23],[8,22,24],[9,23,23],[10,23,23],[11,21,23],[12,21,21],
 [9,0,3],[8,0,1],[10,0,1],[11,0,1],[12,0,0],
 [14,3,6],[15,3,3],[17,9,13],[18,9,11],
 [19,0,1],[20,0,4],[21,0,6],[22,0,11],[22,20,36],[21,22,24],[21,32,36],[20,35,36],[19,36,36]
];
const solid=(x,y)=>runs.some(([j,l,r])=>y===j&&x>=l&&x<=r);
layer('walls',(x,y)=>{
 const m=maskAt(x,y,solid);if(!m)return 0;
 const shapes=outline(m,true),d=shapes.map(path).join('');
 const visible=visibleZones(x,y);
 const textures=visible.map(({name,wall,m})=>{
  const s=body(wall+'.svg');return m===15?s:cut(name,outline(m).map(path).join(''),s)
 }).join('');
 const outlinePath=shapes.map(p=>p.map(([a,b],i)=>{
  const [c,d]=p[(i+1)%p.length];
  return ((a===c&&(a===0||a===256))||(b===d&&(b===0||b===256)))?'':'M'+a+' '+b+'L'+c+' '+d;
 }).join('')).join('');
 return register('delta_wall_'+visible.map(a=>a.name+a.m).join('_')+'_'+m+'.svg',
 cut('solid',d,textures)+'<path d="'+outlinePath+'" fill="none" stroke="#173814" opacity=".35" stroke-width="5"/>',shapes.map(p=>geom(p)));
});
// Each column spans an inclusive range of staggered hex rows. Neighbours
// share vertices in world space, even when a tile edge cuts a cell in two.
const armor=new Map();
function comb(x,y,columns){
 columns.forEach(([top,bottom],i)=>{
  for(let row=top;row<=bottom;row++){
   const u=x*256+66*i,v=y*256+76*row+38*(i%2);
   const hex=[[-44,0],[-22,-38],[22,-38],[44,0],[22,38],[-22,38]]
    .map(([a,b])=>[(u+a)/256,(v+b)/256]);
   for(let a=Math.floor((u-44)/256);a<=Math.floor((u+44)/256);a++)
    for(let b=Math.floor((v-38)/256);b<=Math.floor((v+38)/256);b++){
     const poly=clip(hex,a,b);if(!poly.length)continue;
     const k=key(a,b);
     if(!armor.has(k))armor.set(k,[]);
     armor.get(k).push({poly,u:u-a*256,v:v-b*256,tone:(row+2*(i%2)+6)%3});
    }
  }
 });
}
// Broad shoulder, wrapped elbow and a short tapered spur.
comb(1.5,1.25,[[1,1],[0,1],[-1,1],[-2,1],[-2,0],[-3,0],[-3,0],[-2,0],[-2,1],[-1,0],[-1,0],[-1,-1],[0,0]]);
comb(4,6,[[-1,2],[-1,2],[-1,2],[-2,1],[-1,1],[-1,0],[0,1],[-1,1],[-1,2],[-2,1],[-1,1],[-1,0],[0,0]]);
comb(9,4,[[0,0],[-1,0],[-1,1],[-1,1],[-2,1],[-2,0],[-1,0],[-1,-1]]);
function shells(cells){
 // Opposite directed edges cancel. Walk each remaining perimeter once.
 const edges=new Map();
 for(const {poly} of cells)poly.forEach((a,i)=>{
  const b=poly[(i+1)%poly.length];
  if(!edges.delete(b+'>'+a))edges.set(a+'>'+b,[a,b]);
 });
 const next=new Map([...edges.values()].map(([a,b])=>[String(a),b]));
 assert.equal(next.size,edges.size,'Ambiguous honeycomb junction');
 const loops=[];
 while(next.size){
  const start=next.keys().next().value,loop=[];
  let at=start;
  do{
   const b=next.get(at);assert.ok(b,'Open honeycomb perimeter');
   next.delete(at);loop.push(b);at=String(b);
  }while(at!==start);
  loops.push(geom(loop));
 }
 return loops;
}
layer('wax',(x,y)=>{
 const cells=armor.get(key(x,y));if(!cells)return 0;
 assert.ok(maskAt(x,y,solid)&&zones(x,y).find(z=>z.name==='apiary').m,'Detached honeycomb '+key(x,y));
 // Raise the flat face slightly inside the rim, keeping the footprint unchanged.
 const hex=({u,v})=>'M'+(u-44)+' '+v+'l22-38h44l22 38-22 38h-44Z';
 const inset=({u,v})=>'M'+(u-41)+' '+(v-1.5)+'l20.5-35h41l20.5 35-20.5 35h-41Z';
 // Core radius is 60% of the outer radius, centered on the raised face.
 const core=({u,v})=>'M'+(u-26.4)+' '+(v-1.5)+'l13.2-22.8h26.4l13.2 22.8-13.2 22.8h-26.4Z';
 const art='<path fill="#b96416" d="'+cells.map(hex).join('')+'"/>'+
 honeycombPalette.map((color,i)=>{
  const group=cells.filter(c=>c.tone===i);
  if(!group.length)return '';
  return '<path fill="#'+color.face+'" d="'+group.map(inset).join('')+'"/>'+
   '<path fill="#'+color.core+'" d="'+group.map(core).join('')+'"/>';
 }).join('');
 return register('delta_armor_'+x+'_'+y+'.svg',cut('tile','M0 0H256V256H0Z',art),shells(cells));
});
// The wedge remains water. The petal art and the dry polygon share the same transform.
const leaves=[[25,12,4,0],[29,16,3,180]],lily=body('garden_moss_lily.svg');
layer('lily',(x,y)=>{
 const entry=leaves.find(([a,b,n])=>x>=a&&x<a+n&&y>=b&&y<b+n);
 if(!entry)return 0;
 const [a,b,n,angle]=entry;
 // Include the 3.5-unit outer stroke in the exposed dry area.
 const points=[[146,123],...Array.from({length:81},(_,i)=>{
  const u=-.545-(Math.PI*2-.515)*i/80;
  return [128+113.5*Math.cos(u),128+113.5*Math.sin(u)];
 })];
 const p=clip(points.map(([u,v])=>[a+n*(angle?256-u:u)/256,b+n*(angle?256-v:v)/256]),x,y);
 if(!p.length)return 0;
 const s='<g transform="translate('+((a-x)*256)+' '+((b-y)*256)+') scale('+n+') rotate('+angle+' 128 128)">'+lily+'</g>';
 return register('delta_lily_'+n+'_'+(x-a)+'_'+(y-b)+'.svg',s,[geom(p,'polygon','surface')],{surface:'bridge',landmark:'lily'});
});
map.nextlayerid=map.layers.length+1;
const set={type:'tileset',name:'garden_delta',version:'1.10',tiledversion:'1.11.2',tilewidth:256,tileheight:256,columns:0,margin:0,spacing:0,tilerendersize:'grid',grid:{orientation:'orthogonal',width:1,height:1},tilecount:tiles.length,tiles};
write('tiles/garden_delta.tsj',set);
write('maps/garden_delta.tmj',map);
console.log(map.layers.map(l=>[l.name,l.data.filter(Boolean).length]),tiles.length);
const script=readFile('web/src/water_surface.js').replaceAll('export function','function');
function readFile(path){return fs.readFileSync(path,'utf8')}
const images=tiles.map(t=>'data:image/svg+xml;base64,'+fs.readFileSync('data/tiles/'+t.image).toString('base64'));
// Keep debug metadata in the offline viewer, outside the Tiled map format.
const boundaries=Array.from({length:W*H},(_,i)=>{
 const x=i%W,y=Math.floor(i/W);
 return {zones:visibleZones(x,y).map(({name,m})=>[name,m]),wall:maskAt(x,y,solid)};
});
const html=readFile('tools/garden_delta.html').replace('/*WATER*/',()=>script)
 .replace('/*DATA*/',()=> 'const input='+JSON.stringify(map)+',ts='+JSON.stringify(set)+',boundaries='+JSON.stringify(boundaries)+',sources='+JSON.stringify(images)+';');
fs.mkdirSync('artifacts/delta',{recursive:true});
fs.writeFileSync('artifacts/delta/garden.html',html);
