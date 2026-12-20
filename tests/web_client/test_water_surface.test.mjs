import test from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { buildTileCollisionDefinition } from "../../web/src/map_geometry.js";
import { buildWaterTiles, drawWater } from "../../web/src/water_surface.js";

const read = path => JSON.parse(readFileSync(new URL("../../data/"+path, import.meta.url)));
const ford = read("tiles/ford.tsj");
const demo = read("maps/river_demo.tmj");
const byName = image => ford.tiles.find(t => t.image === image);
function water(set) {
  const previous = globalThis.Path2D;
  globalThis.Path2D = class { constructor(d) { this.d = d; } };
  try { return buildWaterTiles([{ref:{firstgid:1},tileset:set}]); }
  finally { if (previous) globalThis.Path2D = previous; else delete globalThis.Path2D; }
}

test("legacy water keeps collision and ocean stays visual", () => {
  const set = read("tiles/tileset.tsj"), defs = water(set);
  for (const tile of set.tiles.filter(t=>/^(ocean|water)_/.test(t.image))) {
    assert.ok(defs.has(tile.id+1));
    assert.equal(!!buildTileCollisionDefinition(tile,set),tile.image.startsWith("water_"));
  }
  assert.ok(defs.size >= 8);
});

test("garden delta has two walkable lilies and layered river banks", () => {
  const set = read("tiles/garden_delta.tsj"), defs = water(set);
  const map = read("maps/garden_delta.tmj");
  const layer = name => map.layers.find(l => l.name === name).data;
  const cell = (name, i) => set.tiles[layer(name)[i]-1];
  assert.equal(defs.islands.size, 16+9);
  for (const [i,id] of layer("lily").entries()) if (id) {
    assert.ok(defs.islands.has(id));
    assert.equal(defs.get(layer("pond")[i]).y, 0);
    assert.ok(!buildTileCollisionDefinition(cell("lily",i),set));
  }
  const i = layer("stream_water").findIndex((id,i) =>
    defs.get(id)?.shape && layer("stream_shallow_water")[i] && !layer("bridges")[i]);
  assert.ok(i>=0);
  const paints=[];
  const ctx=new Proxy({}, {get:(obj,k)=>obj[k] ?? (()=>{}),
    set:(obj,k,v)=>{if(k==="fillStyle") paints.push(v);obj[k]=v;return true;}});
  drawWater(ctx,{...map,tileWidth:32,tileHeight:32,waterTiles:defs,
    renderLayers:map.layers.map(l=>({...l,tiles:l.data}))},
    {x:-(i%map.width)*32,y:-Math.floor(i/map.width)*32},1,32,32,500);
  assert.deepEqual(paints.slice(0,2),["#64d6d6","#35b6de"]);
});

test("honeycomb armor joins across walls with matching collision seams", () => {
  const set = read("tiles/garden_delta.tsj"), map = read("maps/garden_delta.tmj");
  const layer = name => map.layers.find(l => l.name === name).data;
  const wax = layer("wax"), walls = layer("walls");
  const seams = new Map();
  for (const [i,id] of wax.entries()) if (id) {
    const tile = set.tiles[id-1];
    assert.match(set.tiles[walls[i]-1].image,/apiary/);
    assert.ok(buildTileCollisionDefinition(tile,set));
    for (const {polygon} of tile.objectgroup.objects) {
      const world = p => [p.x + 256*(i%map.width),p.y + 256*Math.floor(i/map.width)];
      for (const [j,a] of polygon.entries()) {
        const b = polygon[(j+1)%polygon.length];
        if (!["x","y"].some(k=>a[k]===b[k] && [0,256].includes(a[k]))) continue;
        const edge = [world(a),world(b)].sort().join("|");
        if (!seams.has(edge)) seams.set(edge,[]);
        seams.get(edge).push(i);
      }
    }
  }
  assert.ok(seams.size > 0);
  // The short spur terminates exactly at y=4. Its last horizontal hex
  // edge is exposed, unlike the cuts through the interior of the plates.
  assert.equal(seams.get("2744,1024|2788,1024")?.length,1);
  seams.delete("2744,1024|2788,1024");
  for (const [edge,indices] of seams) {
    assert.equal(indices.length,2,edge);
    assert.notEqual(indices[0],indices[1]);
  }
  for (const [x,y] of [[3,1],[5,6],[9,4]]) {
    const i = y*map.width+x;
    assert.ok(wax[i] && wax[i+1] && wax[i-map.width]);
  }
});

test("ford shoreline is traversable, ledge is a line and bridge hides waves", () => {
  const defs=water(ford);
  assert.ok(!buildTileCollisionDefinition(byName("ford_bank.svg"),ford));
  assert.ok(buildTileCollisionDefinition(byName("ford_curve_5.svg"),ford));
  const map = {...demo,tileWidth:96,tileHeight:96,waterTiles:defs,
    renderLayers:demo.layers.map(l=>({...l,tiles:l.data}))};
  function draw(row,ms) {
    const ops=[];
    const ctx=new Proxy({}, {get:(_,name)=>(...args)=>ops.push([name,...args])});
    drawWater(ctx,map,{x:-5*96,y:-row*96},1,96,96,ms);
    return ops;
  }
  assert.deepEqual(draw(4,0),[]);
  assert.ok(draw(2,0).length>0);
  assert.notDeepEqual(draw(2,0),draw(2,800));
});
