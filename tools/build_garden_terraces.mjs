// Generate the garden tile libraries and the two Tiled samples from the repository root.
import fs from 'node:fs';
import assert from 'node:assert/strict';
import { honeycombPalette } from './generators/honeycomb_palette.mjs';
const out='artifacts/terraces';
fs.mkdirSync(out,{recursive:true});
function write(file,content){
  fs.writeFileSync('data/'+file,typeof content==='string'?content:JSON.stringify(content,null,2)+'\n');
}
const read=file=>JSON.parse(fs.readFileSync('data/'+file));
const repeat=(n,f)=>Array.from({length:n},(_,i)=>f(i)).join('');
const svg=(s,w=256,h=256)=>`<svg xmlns="http://www.w3.org/2000/svg" width="${w}" height="${h}" viewBox="0 0 ${w} ${h}" stroke-linejoin="round" stroke-linecap="round">${s}</svg>`;
const path=(d,c)=>`<path fill="#${c}" fill-rule="evenodd" d="${d}"/>`;
const group=(s,x,y,a=0,z=1)=>`<g transform="translate(${x} ${y}) rotate(${a}) scale(${z})">${s}</g>`;
const hex='M-14 0L-7-12H7L14 0L7 12H-7Z';
const leaf='M-15 3Q-5-13 15-3Q4 12-15 3Z';
const blank=name=>({type:'tileset',name,version:'1.10',tiledversion:'1.11.2',tilewidth:256,tileheight:256,
 columns:0,margin:0,spacing:0,tilerendersize:'grid',grid:{width:1,height:1,orientation:'orthogonal'},tiles:[]});
function add(set,key,body,paths=[],field='polygon'){
 const id=set.tiles.length,image=key+'.svg',entry={id,image,imagewidth:256,imageheight:256};
 write('tiles/'+image,svg(body));
 if(paths.length)entry.objectgroup={type:'objectgroup',draworder:'index',name:'',objects:paths.map((pts,i)=>({
 id:i+1,name:field==='polyline'?'ledge':'wall',type:'',visible:true,width:0,height:0,x:0,y:0,rotation:0,
 [field]:pts.map(([x,y])=>({x,y}))}))};
 set.tiles.push(entry);return id+1;
}
function finish(set){set.tilecount=set.tiles.length;write('tiles/'+set.name+'.tsj',set)}
const rot=([x,y],i)=>[[x,y],[256-y,x],[256-x,256-y],[y,256-x]][i%4];
const spin=(s,i)=>'<g transform="rotate('+90*i+' 128 128)">'+s+'</g>';
const dir=['n','e','s','w'];
const ids=[0,1,2,3];
const edges=blank('garden_edges');
const strokes={};
// N/E/S/W = 1/2/4/8. Every port meets the next cell at its midpoint.
function curves(m){
 const corner=ids.find(i=>m===((1<<i)|(1<<((i+1)%4))));
 if(corner!==undefined)return [[[128,0],[128,84],[171,128],[256,128]].map(p=>rot(p,corner))];
 return ids.filter(i=>m&(1<<i)).map(i=>[[128,0],[128,54],[156,74],[128,128]].map(p=>rot(p,i)));
}
function sample([a,b,c,d]){
 return Array.from({length:17},(_,i)=>a.map((v,j)=>{
 const t=i/16,u=1-t;
 return +(u*u*u*v+3*u*u*t*b[j]+3*u*t*t*c[j]+t*t*t*d[j]).toFixed(3);
 }));
}
const curve=([a,b,c,d])=>'M'+a+'C'+b+' '+c+' '+d;
for(let m=1;m<16;m++){
 const segments=curves(m),name=ids.filter(i=>m&(1<<i)).map(i=>dir[i]).join('');
 const d=segments.map(curve).join('');
 const ink='<path fill="none" stroke="#547b3d" stroke-width="6" d="'+d+'"/>';
 strokes[m]=ink;
 assert.equal(add(edges,'garden_edge_'+name,ink,segments.map(sample),'polyline'),m);
}
finish(edges);
function layer(map,name,fn){
 map.layers.push({type:'tilelayer',width:map.width,height:map.height,visible:true,opacity:1,x:0,y:0,name,id:map.layers.length+1,
 data:Array.from({length:map.width*map.height},(_,i)=>fn(i%map.width,Math.floor(i/map.width))||0)});
 map.nextlayerid=map.layers.length+1;
}
const ford=read('tiles/ford.tsj'),river=read('maps/river_demo.tmj');
ford.tiles=ford.tiles.slice(0,20);
assert.equal(ford.tiles.at(-1).image,'ford_bridge.svg');
river.layers=river.layers.slice(0,3);
// A patch of upper grass follows the exact same Bezier as the transparent line.
const floorIds={},edgeIds={};
for(const m of [6,5,3,10]){
 const [a,b]=curves(m);
 let d=curve(a);
 if(b)d+='C'+b[2]+' '+b[1]+' '+b[0];
 const grass=fs.readFileSync('data/tiles/meadow_grove_hay_c_'+(m%4)+'.svg','utf8').replace(/^.*?<svg[^>]*>|<\/svg>\s*$/g,'');
 const patch=(key,close)=>add(ford,'ford_floor_'+key,'<defs><clipPath id="upper">'+path(d+close,'fff')+'</clipPath></defs><g clip-path="url(#upper)">'+grass+'</g>');
 floorIds[m]=patch(m,({6:'H256Z',5:'H256V0Z',3:'V0Z',10:'V256H256Z'})[m]);
 if(m===10)floorIds.north=patch('north','V0H256Z');
 edgeIds[m]=add(ford,'ford_curve_'+m,strokes[m],curves(m).map(sample),'polyline');
}
const side=(x,y)=>x<8||x>10||y<1||y>3?0:x===8?[0,6,5,3][y]:y===2?0:10;
river.layers[0].data.forEach((gid,i)=>{
 const x=i%16,y=Math.floor(i/16);
 if(side(x,y))river.layers[0].data[i]=1+(x+y)%4;
});
layer(river,'upper_ground',(x,y)=>floorIds[y===3&&side(x,y)===10?"north":side(x,y)]);
layer(river,'level_edge',(x,y)=>edgeIds[side(x,y)]);
finish(ford);write('maps/river_demo.tmj',river);

// Terrain and solids use the four Tiled corners TL, TR, BL, BR.
const mask=['','tl','tr','t','bl','l','diag1','bri','br','diag2','r','bli','b','tri','tli','c'];
const turns=[0,0,1,0,3,3,0,1,2,1,1,2,2,0,3,0];
function polygons(m,k){
 if(m===6||m===9)return (m===6?[2,4]:[1,8]).flatMap(n=>polygons(n,k));
 if(m===15)return [[[0,0],[256,0],[256,256],[0,256]]];
 const q=m.toString(2).split('1').length-1;
 const shape=[
  [[[128,0],[128,44],[91,65],[91,105],[49,128],[0,128]],
   [[0,128],[36,149],[73,128],[109,149],[146,128],[183,149],[220,128],[256,128]],
   [[128,0],[128,44],[166,65],[166,107],[203,128],[256,128]]],
  [[[128,0],[133,21],[115,41],[118,75],[87,105],[51,103],[32,129],[0,128]],
   [[0,128],[35,122],[49,108],[85,106],[121,129],[131,143],[163,147],[202,119],[233,117],[256,128]],
   [[128,0],[122,29],[147,58],[150,89],[182,115],[207,108],[229,126],[256,128]]],
  [[[128,0],[133,27],[110,35],[125,53],[104,75],[97,98],[65,92],[68,116],[41,123],[24,111],[0,128]],
   [[0,128],[19,114],[44,134],[57,119],[85,145],[111,137],[121,116],[142,130],[174,110],[195,131],[231,139],[256,128]],
   [[128,0],[119,23],[144,54],[133,69],[154,101],[189,93],[177,116],[212,130],[238,114],[256,128]]]
 ][k][q-1];
 return [[...shape,...[[[0,0]],[[256,0],[0,0]],[[256,256],[0,256],[0,0]]][q-1]].map(p=>rot(p,turns[m]))];
}
const themes=[
 {name:'apiary',ground:['a8d96d','f0d56b'],wall:'f0ac36',border:'bd7629',mark:'da8c29',motif:hex},
 {name:'moss',ground:['74cd98','5db7ae'],wall:'35895f',border:'276f50',mark:'2d7c58',motif:'M-14-1Q-4-15 12-6Q18 1 8 9Q-8 12-14-1'},
 {name:'autumn',ground:['e6b65c','e89a50'],wall:'b85831',border:'914329',mark:'9e4b2d',motif:leaf}
];
const many=repeat;
const ink=(d,c,b,w=6)=>'<path d="'+d+'" fill="#'+c+'" stroke="#'+b+'" stroke-width="'+w+'"/>';
const pad=ink('M135 126L220.31 68.18A110 110 0 1 0 238 128Z','6bbb52','3b903e',7)+
 group(many(5,i=>group(path('M-3-27L0-91L4-27Z','51a247'),0,0,60*i-62)),126,126);
// Four flat-topped cells share five internal edges. One outer collision
// polygon keeps movement smooth across the joins between adjacent cells.
const rim=[[13,148],[36,108],[82,108],[105,68],[151,68],[174,108],[220,108],
 [243,148],[220,188],[174,188],[151,228],[105,228],[82,188],[36,188]];
const wax=path('M'+rim.join('L')+'Z','b96416')+
 [[59,148,1],[128,108,2],[197,148,1],[128,188,0]]
 .map(([x,y,tone])=>group(path('M-43 0L-21.5-37H21.5L43 0L21.5 37H-21.5Z',honeycombPalette[tone].face)+
  path('M-27.6 0L-13.8-24H13.8L27.6 0L13.8 24H-13.8Z',honeycombPalette[tone].core),x,y-1.5)).join('');
const props=[
 [['crystal',wax,rim]],
 [['lily',pad,null]],
 []
];
const tint=(c,k)=>c.match(/../g).map(v=>Math.min(255,parseInt(v,16)+k).toString(16).padStart(2,'0')).join('');
function ground(t,c,i){
 let seed=1289+i*1234;
 const n=v=>Math.floor((seed=seed*16807%2147483647)/2147483647*v);
 return path('M0 0H256V256H0Z',c)+many(13,j=>group(path(j%3?t.motif:'M-8-4Q-8-10 4-6Q11 4 1 9Q-8 7-8-4',tint(c,j%2?-11:9)),
  18+j%4*60+n(35),16+Math.floor(j/4)*62+n(40),t.name==='apiary'?0:n(160),.48+n(6)/10));
}
function wall(t,m,k,p){
 const id=t.name+m,shape=p.map(a=>'M'+a.join('L')+'Z').join('');
 const marks=many(k===0?25:16,i=>{
  const x=k===0?24+i%5*51:30+i%4*61+9*Math.sin(i*22),y=k===0?12+Math.floor(i/5)*51+(i%5%2)*23:34+Math.floor(i/4)*60+12*Math.sin(i*7);
  return group(path(t.motif,i%4===0?tint(t.wall,13):t.mark),x,y,k===0?0:i*71,k===0?1.35:1.15);
 });
 const lines=m===15?'':p.map(points=>{
  const count=p.length===2?1:m.toString(2).split('1').length-1;
  return '<path fill="none" stroke="#'+t.border+'" stroke-width="6" d="M'+points.slice(0,-count).join('L')+'"/>';
 }).join('');
 return '<defs><clipPath id="'+id+'">'+path(shape,'fff')+'</clipPath></defs>'+path(shape,t.wall)+'<g clip-path="url(#'+id+')">'+marks+'</g>'+lines;
}
const demo={...river,width:21,height:7,layers:[],tilesets:[]};
let firstgid=1;
const packs=themes.map((t,k)=>{
 const name='garden_'+t.name,set=blank(name);
 const floors=t.ground.map((c,j)=>ids.map(i=>add(set,name+'_floor_'+j+'_'+i,ground(t,c,i))));
 const walls=[0],banks=[0];
 for(let i=1;i<=15;i++){
  const p=polygons(i,k);
  walls.push(add(set,name+'_wall_'+mask[i]+'_0',wall(t,i,k,p),p));
  if(i===15){banks.push(floors[1][0]);continue}
  const d=polygons(i,1).map(a=>'M'+a.join('L')+'Z').join('');
  banks.push(add(set,name+'_patch_'+mask[i],'<defs><clipPath id="bank">'+path(d,'fff')+'</clipPath></defs><g clip-path="url(#bank)">'+ground(t,t.ground[1],i)+'</g>'));
 }
 const landmarks=props[k].map(([key,s,p])=>add(set,name+'_'+key,s,p?[p]:[]));
 finish(set);
 const offset=firstgid-1;
 demo.tilesets.push({source:'../tiles/'+name+'.tsj',firstgid});
 firstgid+=set.tilecount;
 return {set,offset,floors,walls,banks,landmarks};
});
function region(x,y,f){return +f(x,y)+2*f(x+1,y)+4*f(x,y+1)+8*f(x+1,y+1)}
const layout=[
 ['11110000','11100000','10000000','00000000','00000001','00000011','00000111','00001111'],
 ['00000111','00000011','00000001','00000000','00000000','10000000','11100000','11110000'],
 ['11100000','11000000','10000000','00000000','00000000','00000011','00000111','00011111']];
function themed(name,fn){layer(demo,name,(a,y)=>{
 const i=Math.floor(a/7),p=packs[i],id=fn(p,a%7,y,i);
 return id?id+p.offset:0;
})}
themed('floor',(p,x,y)=>p.floors[0][(x+3*y+x*y)%4]);
themed('patch',(p,x,y,k)=>p.banks[region(x,y,(a,b)=>k===0?a>=[5,5,4,5,6,7,7,7][b]:k===1?a>=[6,5,4,3,2,3,4,4][b]:a<=[1,1,1,2,3,3,2,1][b])]);
themed('solid',(p,x,y,k)=>p.walls[region(x,y,(a,b)=>layout[k][b][a]==='1')]);
themed('landmarks',(p,x,y,k)=>k===0&&x===1&&y===1?p.landmarks[0]:0);
write('maps/garden_terraces.tmj',demo);
function render(map,sets,name,size){
 let s='';
 for(const layer of map.layers)layer.data.forEach((raw,i)=>{
  if(!raw)return;
  const id=raw&0x0fffffff;
  const j=map.tilesets.findLastIndex(t=>t.firstgid<=id);
  const tile=sets[j].tiles[id-map.tilesets[j].firstgid];
  const body=fs.readFileSync('data/tiles/'+tile.image,'utf8');
  const x=i%map.width*size,y=Math.floor(i/map.width)*size;
  s+='<image x="'+x+'" y="'+y+'" width="'+size+'" height="'+size+'" href="data:image/svg+xml;base64,'+Buffer.from(body).toString('base64')+'"'+(raw>>>31?' transform="translate('+(2*x+size)+' 0) scale(-1 1)"':'')+'/>';
 });
 fs.writeFileSync(out+'/'+name+'.svg',svg(s,map.width*size,map.height*size));
}
render(demo,packs.map(p=>p.set),'biomes',64);
render(river,[ford],'river',80);
const grid=[[0,6,10,14,10,12,0],[2,15,10,11,8,7,8],[0,3,10,8,2,9,0]];
const board={...demo,width:7,height:3,layers:[],tilesets:[{firstgid:1,source:'../tiles/garden_edges.tsj'}]};
layer(board,'curves',(x,y)=>grid[y][x]);write('maps/garden_edges.tmj',board);
fs.writeFileSync(out+'/links.svg',svg(path('M0 0H700V300H0Z','a1da77')+grid.map((r,y)=>r.map((m,x)=>m?group(strokes[m],x*100,y*100,0,100/256):'').join('')).join(''),700,300));
