import assert from 'node:assert/strict';
import {createMapResourceCache} from '../web/src/map_resources.js';
import {packMapGeometry,unpackMapGeometry} from '../web/src/packed_map_geometry.js';
import {deriveMapSteps} from '../web/src/map_geometry.js';
const source={width:2,height:1,tilewidth:32,tileheight:32,tilesets:[{firstgid:1,source:'../tiles/unit.tsj'}],
  layers:[{type:'tilelayer',name:'ground',width:2,height:1,data:[1,0]}]};
const tiles={tiles:[{id:0,image:'a.svg',imagewidth:32,imageheight:32,objectgroup:{objects:[{x:0,y:0,width:32,height:32}]}}]};
const docs=new Map([['/data/maps/unit.tmj',source],['/data/tiles/unit.tsj',tiles]]);
const cache=createMapResourceCache({fetcher:async url=>({ok:true,headers:{get:()=>null},text:async()=>JSON.stringify(docs.get(url))})});
const first=await cache.load('/data/maps/unit.tmj');const second=await cache.load('/data/maps/unit.tmj');
assert.equal(first,second,'same resource reuses decoded layers and geometry cache');
const local=first.layers[0].tiles.slice();local[0]=0;
assert.equal((await cache.load('/data/maps/unit.tmj')).layers[0].tiles[0],1,'mutable rooms cannot change the baseline');
tiles.tiles[0].image='b.svg';
const changed=await cache.load('/data/maps/unit.tmj');assert.notEqual(changed,first);assert.equal(changed.tileSources.get(1),'/data/tiles/b.svg');
const iterator=deriveMapSteps({tmj:first.inputMap,layers:first.layers,collisionDefs:first.collisionDefs,subdivisions:2});
let step;do{step=iterator.next();}while(!step.done);
const packed=packMapGeometry(step.value);
const transferred=structuredClone(packed,{transfer:Object.values(packed).filter(v=>ArrayBuffer.isView(v)).map(v=>v.buffer)});
assert.equal(packed.vertices.byteLength,0);
const decoded=unpackMapGeometry(transferred);
for(const key of ['collisionWalls','minimapCollisionCells','spawnDifficultyCells']) {
  const expected=step.value[key].map(v=>key==='collisionWalls'?{...v,shortcut:!!v.shortcut}:v);
  assert.deepEqual([...decoded[key]],expected);
}
assert.equal(decoded.collisionWalls[0].vertices.length,4);
const edited=deriveMapSteps({tmj:first.inputMap,layers:first.layers,collisionDefs:first.collisionDefs,subdivisions:2,
  wallRemovals:[{minX:0,minY:0,maxX:32,maxY:32}]});
do{step=edited.next();}while(!step.done);assert.equal(step.value.collisionWalls.length,0);
console.log('PASS immutable map cache, tileset revalidation, room isolation, transferred geometry buffers and deferred wall removals');
