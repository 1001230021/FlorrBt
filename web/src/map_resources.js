import { buildTileCollisionDefinition } from './map_geometry.js';
import { mapLayerRole } from './terrain_rules.js';

export function createMapResourceCache({fetcher=(...args)=>fetch(...args)}={}) {
const resources = new Map();
const documents = new Map();
const maxResources = 2;
function relativePath(base, child) {
  const url = new URL(child, new URL(base, 'http://maps.local/'));
  return url.origin === 'http://maps.local' ? url.pathname + url.search : url.href;
}
async function readDocument(path, signal) {
  const old = documents.get(path);
  const response = await fetcher(path, {cache:'no-cache',signal});
  if (!response.ok) throw new Error(`${path}: HTTP ${response.status}`);
  const etag = response.headers?.get?.('etag');
  if (etag && old?.etag === etag) { response.body?.cancel?.(); return old; }
  const text = typeof response.text === 'function' ? await response.text() : JSON.stringify(await response.json());
  if (signal?.aborted) throw new Error('Map request superseded');
  if (old?.text === text) return old;
  const entry = {etag,text,data:JSON.parse(text)};
  documents.delete(path); documents.set(path,entry);
  while(documents.size > 8) documents.delete(documents.keys().next().value);
  return entry;
}
async function decodeMapLayer(layer) {
  if (Array.isArray(layer.data)) return Uint32Array.from(layer.data);
  if (typeof layer.data !== 'string') return new Uint32Array();
  const raw = atob(layer.data.replace(/\s/g,''));
  let bytes = Uint8Array.from(raw,c=>c.charCodeAt(0));
  if (layer.compression) {
    if (!['zlib','gzip'].includes(layer.compression)) throw new Error(`Unsupported map compression: ${layer.compression}`);
    const format = layer.compression === 'zlib' ? 'deflate' : 'gzip';
    bytes = new Uint8Array(await new Response(new Blob([bytes]).stream().pipeThrough(new DecompressionStream(format))).arrayBuffer());
  }
  const view = new DataView(bytes.buffer,bytes.byteOffset,bytes.byteLength);
  const data = new Uint32Array(Math.floor(view.byteLength/4));
  for(let i=0;i<data.length;i++) data[i]=view.getUint32(i*4,true);
  return data;
}
async function loadMapResource(path, {signal} = {}) {
  const source = await readDocument(path,signal);
  const tmj = source.data;
  const sets = await Promise.all((tmj.tilesets || []).map(async ref => {
    const url = ref.source ? relativePath(path,ref.source) : path;
    const doc = ref.source ? await readDocument(url,signal) : source;
    return {ref,url,doc,tileset:ref.source ? doc.data : ref};
  }));
  const cached = resources.get(path);
  if (cached?.source === source && sets.every((s,i)=>cached.sets[i]?.doc===s.doc) && cached.sets.length===sets.length) {
    resources.delete(path); resources.set(path,cached); return cached;
  }
  const tileSources = new Map(), collisionDefs = new Map();
  for(const {ref,url,tileset} of sets) for(const tile of tileset.tiles || []) {
    const gid=(ref.firstgid||1)+(tile.id||0);
    const collision=buildTileCollisionDefinition(tile,tileset);
    if(collision) collisionDefs.set(gid,collision);
    if(tile.image) tileSources.set(gid,relativePath(url,tile.image));
  }
  const layers = await Promise.all((tmj.layers || []).filter(l=>l.type==='tilelayer').map(async l=>({
    name:l.name||'',role:mapLayerRole(l.name),visible:l.visible!==false,opacity:Number.isFinite(l.opacity)?Math.max(0,Math.min(1,l.opacity)):1,
    width:l.width||tmj.width||0,height:l.height||tmj.height||0,tiles:await decodeMapLayer(l),
  })));
  if(signal?.aborted) throw new Error('Map request superseded');
  const inputMap = {...tmj,layers:(tmj.layers || []).filter(l=>l.type==='objectgroup')};
  const result = {source,sets,layers,tileSources,collisionDefs,inputMap,geometry:null};
  resources.set(path,result);
  while(resources.size>maxResources) resources.delete(resources.keys().next().value);
  return result;
}

return {load:loadMapResource,clear(){resources.clear();documents.clear();}};
}
const sharedMapResources=createMapResourceCache();
export const loadMapResource=(path,options)=>sharedMapResources.load(path,options);
