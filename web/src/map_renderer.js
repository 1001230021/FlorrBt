import { loadMapResource } from "./map_resources.js";
import { buildWaterTiles, drawWater } from "./water_surface.js";
import { prepareMapGeometry } from "./map_geometry_jobs.js";
import { enqueuePreparation } from "./preparation_queue.js";
import { sceneRasterBudget } from "./raster_budget.js";
import { objectProperty, objectNumberProperty, buildMapCheckpointZones, polylineIntersectsRectInterior, canonicalTileGid, pointInPolygon, transformTilePoint } from "./map_geometry.js";
import { clamp } from "./protocol.js";
import { dom, state as appState } from "./app_context.js";
import { clientRuntimeConfig } from "./client_config.js";
import { t } from "./i18n.js";
import { createMapChunkCache, getMapRasterBounds } from "./map_chunk_cache.js";
import { loadVisualImage, whenVisualReady } from "./visual_assets.js";
import { mapLayerRole, shortcutReveal } from "./terrain_rules.js";
import { drawRasterImage } from "./map_raster_geometry.js";
import { createCanvasSurface, releaseCanvas } from "./canvas_memory.js";

const mapTransitionDurationMs = 360;
const {
  minimapTileSubdivisions,
  minimapTextureSampleSizePx,
  minimapTextureCoverageThreshold,
  minimapCollisionSamplesPerAxis,
  minimapCollisionCoverageThreshold,
} = clientRuntimeConfig;
const manualMinimapTileMatrices = Object.freeze({
  l: Object.freeze([
    Object.freeze([1, 0]),
    Object.freeze([1, 0]),
  ]),
  tl: Object.freeze([
    Object.freeze([1, 0]),
    Object.freeze([0, 0]),
  ]),
  tri: Object.freeze([
    Object.freeze([1, 0]),
    Object.freeze([1, 1]),
  ]),
  c: Object.freeze([
    Object.freeze([1, 1]),
    Object.freeze([1, 1]),
  ]),
});

function createOverlayCoverage(layers, width, height) {
  const span = 8, columns = Math.ceil(width / span), rows = Math.ceil(height / span);
  const counts = new Uint32Array(columns * rows);
  const update = (row, col, before, after) => {
    if (before === after || row < 0 || col < 0 || row >= height || col >= width) return;
    const index = Math.floor(row / span) * columns + Math.floor(col / span);
    counts[index] += after ? 1 : -1;
  };
  for (const layer of layers) {
    if (layer.visible === false || (layer.opacity ?? 1) <= 0) continue;
    for (let row = 0; row < Math.min(height, layer.height); row++)
      for (let col = 0; col < Math.min(width, layer.width); col++)
        if (layer.tiles[row * layer.width + col]) update(row, col, false, true);
  }
  return { update, intersects(left, top, right, bottom) {
    if (![left, top, right, bottom].every(Number.isFinite)) return true;
    const firstX = Math.max(0, Math.floor(left / span)), lastX = Math.min(columns - 1, Math.floor(right / span));
    const firstY = Math.max(0, Math.floor(top / span)), lastY = Math.min(rows - 1, Math.floor(bottom / span));
    for (let y = firstY; y <= lastY; y++) for (let x = firstX; x <= lastX; x++)
      if (counts[y * columns + x]) return true;
    return false;
  } };
}

export function createMapRenderer({
  ctx = dom.ctx,
  state = appState,
  defaultMapName = "garden.tmj",
  addConsoleLine = () => {},
  requestDraw = () => {},
  setLoadingVisible = () => {},
  onProgress = () => {},
  worldScale,
  worldToScreen,
  renderSurface = null,
  needsSurface = () => true,
} = {}) {
  let mapTransition = null;
  let transitionCanvas = null;
  let overlayCanvas = null;
  let surfaceCanvas = null;
  let pendingAbort = null;
  const surfaceKeys = { scene: {}, overlay: {}, transition: {} };

  function renderCanvas(current, key, width, height) {
    if (current?.width === width && current.height === height && sceneRasterBudget.touch(key)) return current;
    sceneRasterBudget.remove(key);
    releaseCanvas(current);
    let canvas = null;
    if (!sceneRasterBudget.store(key, width * height * 4, () => releaseCanvas(canvas))) return null;
    sceneRasterBudget.touch(key);
    canvas = createCanvasSurface(width, height, {factory:createMapRenderCanvas});
    if (!canvas) sceneRasterBudget.remove(key);
    return canvas;
  }

  async function loadMap(mapName, { showLoading = true, freshInstance = false } = {}) {
    const path = normalizeMapPath(mapName);
    if (!path) return null;
    if (!freshInstance && state.map?.path === path) {
      if (state.mapLoadPromise && state.mapLoadPath !== path) {
        pendingAbort?.abort();
      state.mapLoadToken += 1;
        state.mapLoadPromise = null;
        state.mapLoadPath = "";
        setLoadingVisible(false);
      }
      return state.map;
    }
    if (!freshInstance && path === state.mapLoadPath && state.mapLoadPromise) {
      if (!showLoading) return state.mapLoadPromise;
      setLoadingVisible(true);
      try {
        return await state.mapLoadPromise;
      } finally {
        if (!state.mapLoadPromise || state.mapLoadPath === path)
          setLoadingVisible(false);
      }
    }

    pendingAbort?.abort();
    pendingAbort = new AbortController();
    const token = ++state.mapLoadToken;
    state.mapLoadPath = path;
    state.mapDisplayName = String(mapName || path);
    addConsoleLine(t("status.mapLoading", { path }));
    if (showLoading) setLoadingVisible(true);
    const loadPromise = loadMapData(path, token, pendingAbort.signal);
    state.mapLoadPromise = loadPromise;
    try {
      return await loadPromise;
    } finally {
      if (token === state.mapLoadToken) {
        state.mapLoadPromise = null;
        state.mapLoadPath = "";
        setLoadingVisible(false);
      }
    }
  }

  async function loadMapData(path, token, signal) {
    let map = null;
    const current = () => token === state.mapLoadToken && !signal?.aborted;
    const progress=(stage,done,total)=>{if(current())onProgress({stage,done,total});};
    try {
      progress('map',0,1);
      const resource = await loadMapResource(path, {signal});
      if (!current()) return null;
      const tmj = resource.inputMap;
      const layers = resource.layers.map(layer => ({...layer,tiles:layer.tiles.slice()}));
      const tileImages = new Map(), minimapTileDefinitions = new Map();
      for (const [gid, src] of resource.tileSources) minimapTileDefinitions.set(gid,parseMinimapTileDefinition(src));
      map = {
        path,width:tmj.width||layers[0]?.width||0,height:tmj.height||layers[0]?.height||0,
        tileWidth:tmj.tilewidth||512,tileHeight:tmj.tileheight||512,backgroundColor:tmj.backgroundcolor||'#1ea761',
        layers,tileImages,minimapTileDefinitions,decorations:[],collisionGids:new Set(resource.collisionDefs.keys()),
        collisionWalls:[],checkpointZones:buildMapCheckpointZones(tmj),minimapCollisionCells:[],spawnDifficultyCells:[],
        minimapSubdivisions:Math.max(1,Math.floor(minimapTileSubdivisions)),minimapTileMasks:new Map(),
        chunkCache:new Map(),chunkBuildQueue:[],terrainRevision:0,geometryReady:false,
        resource,wallRemovals:[],_disposed:false,
      };
      map.renderLayers = layers.filter(layer=>layer.role==='terrain');
      map.waterTiles = buildWaterTiles(resource.sets);
      map.overlayPasses = ['shortcut','shortcut_cover'].map(role=>{
        const selected = layers.filter(layer=>layer.role===role);
        return {...map,role,layers:selected,renderLayers:selected,tileCoverage:createOverlayCoverage(selected,map.width,map.height)};
      }).filter(pass=>pass.layers.length);
      const ensureImage = (gid, required = true) => {
        if (!gid || !resource.tileSources.has(gid)) return Promise.resolve(true);
        let image = tileImages.get(gid);
        if (!image || image.failed) { image=loadVisualImage(resource.tileSources.get(gid),{retry:true}); tileImages.set(gid,image); }
        return whenVisualReady(image).then(ok=>{
          if (!ok && required) throw new Error(`Tile preparation failed: ${resource.tileSources.get(gid)}`);
          return ok;
        });
      };
      const visibleGids = (bounds, selected = layers) => {
        const gids=new Set();
        for(const layer of selected) {
          if(layer.visible===false || layer.opacity<=0 || !layer.width || !layer.height) continue;
          const x0=Math.max(0,Math.min(layer.width-1,Math.floor(bounds.left/map.tileWidth)-1));
          const x1=Math.max(0,Math.min(layer.width-1,Math.floor(bounds.right/map.tileWidth)+1));
          const y0=Math.max(0,Math.min(layer.height-1,Math.floor(bounds.top/map.tileHeight)-1));
          const y1=Math.max(0,Math.min(layer.height-1,Math.floor(bounds.bottom/map.tileHeight)+1));
          for(let y=y0;y<=y1;y++) for(let x=x0;x<=x1;x++) {
            const gid=canonicalTileGid(layer.tiles[y*layer.width+x]); if(gid) gids.add(gid);
          }
        }
        return gids;
      };
      map.ensureTiles = bounds => Promise.all([...visibleGids(bounds)].map(gid=>ensureImage(gid)));
      map.ensureImage = ensureImage;
      const bounds = getMapRasterBounds(state,Math.max(.000001,worldScale()));
      const initialGids=[...visibleGids(bounds)];let imagesReady=0;
      progress('tiles',0,initialGids.length);
      await Promise.all(initialGids.map(gid=>ensureImage(gid).then(()=>progress('tiles',++imagesReady,initialGids.length))));
      if (!current()) { releaseMapRasters(map); return null; }
      const makeRaster = (pass, transparent = false) => createMapChunkCache({map:pass,state,worldScale,worldToScreen,
        createCanvas:createMapRenderCanvas,drawTile:drawTileImage,requestDraw,layers:pass.renderLayers,transparent,
        isActive:()=>!map._disposed && (current() || state.map===map)});
      map.rasterCache=makeRaster(map);
      for(const pass of map.overlayPasses) { pass.ensureTiles=map.ensureTiles; pass.rasterCache=makeRaster(pass,true); }
      // 只预热首屏完整块。远景概览和小地图几何不阻塞进入。
      progress('scene',0,1+map.overlayPasses.length);
      await map.rasterCache.warm();let readyPasses=1;
      progress('scene',readyPasses,1+map.overlayPasses.length);
      for(const pass of map.overlayPasses) {await pass.rasterCache.warm();progress('scene',++readyPasses,1+map.overlayPasses.length);}
      if (!current()) { releaseMapRasters(map); return null; }
      const previous=state.map;
      if(mapTransition?.from && mapTransition.from!==previous) releaseMapRasters(mapTransition.from);
      state.map=map; state.mapName=path;
      const transitionBytes=(state.canvasWidth||1)*(state.canvasHeight||1)*(state.dpr||1)**2*4;
      if(previous && previous!==map && transitionBytes<=16*1024*1024 && !isMobileScene())
        mapTransition={from:previous,to:map,startedAt:performance.now()};
      else { if(previous && previous!==map) releaseMapRasters(previous); mapTransition=null; }
      map.refreshGeometry = () => scheduleGeometry(map);
      scheduleGeometry(map);
      map.backgroundReady=enqueuePreparation((function*(){
        const used=new Set();
        for(const layer of layers) {
          if(layer.visible===false || layer.opacity<=0) continue;
          for(let i=0;i<layer.tiles.length;i++) { if((i&2047)===0) yield; const gid=canonicalTileGid(layer.tiles[i]);if(gid)used.add(gid); }
        }
        for(const gid of used) yield ensureImage(gid,false);
        if(map._disposed) return;
        map.minimapTileMasks=buildMinimapTileMasks(tileImages,minimapTileDefinitions,resource.collisionDefs,map.minimapSubdivisions);
        map.terrainRevision++;
        yield loadMapDecorations(tmj,path,token,state).then(value=>{if(!map._disposed)map.decorations=value;});
        for(const pass of [map,...map.overlayPasses]) {
          if(map._disposed) return;
          yield buildFullMapOverview(pass,token);
        }
        if(!map._disposed)requestDraw();
      })(),{priority:0,valid:()=>!map._disposed}).catch(error=>addConsoleLine(String(error),'error'));
      addConsoleLine(t('status.mapLoaded',{path,layers:layers.length,tiles:tileImages.size}));
      progress('ready',1,1);
      requestDraw(); return map;
    } catch(error) {
      if(map && state.map!==map) releaseMapRasters(map);
      if(current()) addConsoleLine(t('status.mapLoadFailed',{path,error:error.message}),'error');
      return null;
    }
  }

  function scheduleGeometry(map) {
    if(map._disposed || map.geometryPending) return;
    const revision=map.geometryRevision||0;
    map.geometryPending=true;
    const resource=map.resource;
    const input={tmj:resource.inputMap,layers:map.layers,collisionDefs:resource.collisionDefs,
      subdivisions:map.minimapSubdivisions,wallRemovals:map.wallRemovals};
    let job;
    if(!revision) {
      if(!resource.geometry) {
        const baseline=prepareMapGeometry({...input,layers:resource.layers,wallRemovals:[]},{valid:()=>!map._disposed});
        resource.geometry=baseline;
        baseline.then(value=>{if(!value && resource.geometry===baseline)resource.geometry=null;},()=>{if(resource.geometry===baseline)resource.geometry=null;});
      }
      job=resource.geometry;
    } else job=prepareMapGeometry(input,{valid:()=>!map._disposed && revision===(map.geometryRevision||0)});
    let retry=false;
    map.geometryReadyPromise=job.then(result=>{
      if(map._disposed) return;
      retry=!result;
      if(result && revision===(map.geometryRevision||0)) {
        map.collisionWalls=result.collisionWalls;
        map.minimapCollisionCells=result.minimapCollisionCells;
        map.spawnDifficultyCells=result.spawnDifficultyCells;
        map.geometryReady=true; map.terrainRevision++; requestDraw();
      }
    }).catch(error=>addConsoleLine(String(error),'error')).finally(()=>{
      map.geometryPending=false;
      if(!map._disposed && (revision!==(map.geometryRevision||0) || retry))
        enqueuePreparation(()=>scheduleGeometry(map),{priority:1,valid:()=>!map._disposed});
    });
  }

  async function buildFullMapOverview(map, token) {
      const worldWidth=Math.max(1,map.width*map.tileWidth),worldHeight=Math.max(1,map.height*map.tileHeight);
    const overviewScale=Math.min(1,(isMobileScene()?512:1024)/Math.max(worldWidth,worldHeight));
    const width=Math.max(1,Math.ceil(worldWidth*overviewScale)),height=Math.max(1,Math.ceil(worldHeight*overviewScale));
    const key={};
    let canvas=null;
    let retained=true;
    const release=()=>{
      retained=false; releaseCanvas(canvas);
      if(map.overviewCanvas===canvas)map.overviewCanvas=null;
      for(const tile of map.overviewTileImagesCache?.values()||[])tile.width=tile.height=0;
      map.overviewTileImagesCache=null;
    };
    const tileWidth=Math.max(1,Math.ceil(map.tileWidth*overviewScale));
    const tileHeight=Math.max(1,Math.ceil(map.tileHeight*overviewScale));
    if(!sceneRasterBudget.store(key,width*height*4+map.tileImages.size*tileWidth*tileHeight*4,release)){release();return;}
    sceneRasterBudget.touch(key);
    canvas=createCanvasSurface(width,height,{factory:createMapRenderCanvas});
    if(!canvas){sceneRasterBudget.remove(key);return;}
    map.overviewBudgetKey=key;
    const valid=()=>retained && !map._disposed && token===state.mapLoadToken;
    try {
      await enqueuePreparation((function*(){
        const target=canvas.getContext('2d');if(!target)return;
        const tw=map.tileWidth*overviewScale,th=map.tileHeight*overviewScale;
        map.overviewTileImagesCache=buildOverviewTileImages(map.tileImages,tw,th);
        let steps=0;
        for(const layer of map.renderLayers||map.layers||[]) {
          if(layer.visible===false || !layer.tiles?.length)continue;
          target.globalAlpha=layer.opacity??1;
          for(let y=0;y<layer.height;y++)for(let x=0;x<layer.width;x++) {
            if((steps++&63)===0){sceneRasterBudget.touch(key);yield;}
            const raw=layer.tiles[y*layer.width+x]>>>0;
            const image=map.overviewTileImagesCache?.get(canonicalTileGid(raw));
            if(image)drawTileImage(image,{x:x*tw,y:y*th},tw,th,raw,target);
          }
        }
        if(!valid())return;
        map.overviewCanvas=canvas;map.overviewWorldWidth=worldWidth;map.overviewWorldHeight=worldHeight;map.overviewScale=overviewScale;
        for(const cell of map.overviewDirtyCells?.values()||[])updateOverviewTile(map,cell.row,cell.col);
        map.overviewDirtyCells?.clear();requestDraw();
      })(),{priority:0,valid});
    } finally { if(map.overviewCanvas!==canvas)sceneRasterBudget.remove(key); }
  }

  function buildOverviewTileImages(tileImages, tileWidth, tileHeight) {
    const rasterWidth = Math.max(1, Math.ceil(tileWidth));
    const rasterHeight = Math.max(1, Math.ceil(tileHeight));
    const result = new Map();
    for (const [gid, image] of tileImages || []) {
      if (!imageReady(image)) continue;
      const canvas = createCanvasSurface(rasterWidth, rasterHeight,{factory:createMapRenderCanvas});
      if (!canvas) continue;
      const rasterCtx = canvas.getContext("2d");
      if (!rasterCtx) continue;
      rasterCtx.imageSmoothingEnabled = true;
      drawRasterImage(rasterCtx,image, 0, 0, rasterWidth, rasterHeight);
      result.set(gid, canvas);
    }
    return result;
  }


  function drawGrid(now = performance.now()) {
    if (!renderSurface || !needsSurface()) {
      sceneRasterBudget.remove(surfaceKeys.scene);
      return drawGridContents(now);
    }
    const dpr = state.dpr || 1;
    const width = Math.max(1, Math.floor(state.canvasWidth * dpr));
    const height = Math.max(1, Math.floor(state.canvasHeight * dpr));
    surfaceCanvas = renderCanvas(surfaceCanvas, surfaceKeys.scene, width, height);
    if (!surfaceCanvas) return drawGridContents(now);
    const output = ctx;
    const local = surfaceCanvas.getContext("2d");
    if (!local || local.isContextLost?.()) { sceneRasterBudget.remove(surfaceKeys.scene); return drawGridContents(now); }
    ctx = local;
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    try { drawGridContents(now); } finally { ctx = output; }
    ctx.clearRect(0, 0, state.canvasWidth, state.canvasHeight);
    if (surfaceCanvas.width && surfaceCanvas.height) renderSurface(ctx, surfaceCanvas);
  }

  function drawGridContents(now = performance.now()) {
    const transition = mapTransition;
    let progress = 1;
    if (transition) {
      const linearProgress = clamp(
        (now - transition.startedAt) / mapTransitionDurationMs,
        0,
        1,
      );
      progress = linearProgress * linearProgress * (3 - 2 * linearProgress);
      if (progress >= 1) {
        releaseMapRasters(transition.from);
        mapTransition = null;
        sceneRasterBudget.remove(surfaceKeys.transition);
        transitionCanvas = null;
      }
    }

    // 图层未覆盖区域使用花园底色。
    ctx.fillStyle = state.map ? "#1ea761" : "#edf3f7";
    ctx.fillRect(0, 0, state.canvasWidth, state.canvasHeight);

    if (transition && progress < 1) {
      // 过渡期间旧地图只复用现有块，把构建预算留给新地图。
      drawMapLayer(transition.from, 1, false, now);
      drawMapLayer(transition.to, progress, true, now);
    } else {
      drawMapLayer(state.map, 1, true, now);
    }

    if (!state.map) {
      ctx.save();
      ctx.font = "13px Segoe UI, Microsoft YaHei, sans-serif";
      ctx.textAlign = "left";
      ctx.textBaseline = "top";
      ctx.fillStyle = "rgba(57, 70, 88, 0.72)";
      ctx.fillText(
        t("status.mapLoading", {
          path: state.mapDisplayName || defaultMapName,
        }),
        14,
        72,
      );
      ctx.restore();
    }

  }

  function drawMapLayer(map, alpha, prepare, now) {
    if (!map || alpha <= 0) return;
    // 过渡透明度在完整地图合成后应用一次。
    const output = ctx;
    let composite = alpha < 1;
    if (composite) {
      const dpr = state.dpr || 1;
      const width = Math.max(1, Math.floor(state.canvasWidth * dpr));
      const height = Math.max(1, Math.floor(state.canvasHeight * dpr));
      transitionCanvas = renderCanvas(transitionCanvas, surfaceKeys.transition, width, height);
      const local = transitionCanvas?.getContext("2d");
      composite = !!local && !local.isContextLost?.();
      if (composite) {
        ctx = local;
        ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
        ctx.clearRect(0, 0, state.canvasWidth, state.canvasHeight);
      }
    }
    try {
      ctx.save();
      ctx.fillStyle = map.backgroundColor || "#1ea761";
      ctx.fillRect(0, 0, state.canvasWidth, state.canvasHeight);
      drawMapOverview(map, worldScale());
      map.rasterCache?.draw(ctx, now, prepare);
      if (map.waterTiles?.size) {
        const owner = map === state.map && state.entities?.get(state.ownerEntityId);
        const pos = owner?.renderPos || owner?.snapshot?.pos;
        drawWater(ctx, map, worldToScreen({x:0,y:0}), worldScale(), state.canvasWidth, state.canvasHeight, now,
          pos && { ...pos, radius: owner.renderRadius || owner.snapshot?.radius || 25 });
      }
      drawMapDecorations(map);
      ctx.restore();
    } finally { ctx = output; }
    if (composite) {
      ctx.save(); ctx.globalAlpha *= alpha;
      ctx.drawImage(transitionCanvas, 0, 0, transitionCanvas.width, transitionCanvas.height,
        0, 0, state.canvasWidth, state.canvasHeight);
      ctx.restore();
    }
  }

  function drawShortcutPass(map, role, alpha, prepare, now) {
    const pass = map?.overlayPasses?.find(item => item.role === role);
    if (!pass || alpha <= 0) return;
    const scale = worldScale();
    if (!(scale > 0)) return;
    const origin = worldToScreen({ x: 0, y: 0 });
    // 稀疏索引只负责保守排除空区域；保留一整格余量，覆盖镜头抖动与边缘采样。
    if (pass.tileCoverage && !pass.tileCoverage.intersects(
      -origin.x / scale / map.tileWidth - 1, -origin.y / scale / map.tileHeight - 1,
      (state.canvasWidth - origin.x) / scale / map.tileWidth + 1,
      (state.canvasHeight - origin.y) / scale / map.tileHeight + 1)) return;
    const dpr = state.dpr || 1;
    const width = Math.max(1, Math.floor(state.canvasWidth * dpr));
    const height = Math.max(1, Math.floor(state.canvasHeight * dpr));
    overlayCanvas = renderCanvas(overlayCanvas, surfaceKeys.overlay, width, height);
    if (!overlayCanvas) return;
    const output = ctx;
    const local = overlayCanvas.getContext("2d");
    if (!local || local.isContextLost?.()) { sceneRasterBudget.remove(surfaceKeys.overlay); return; }
    ctx = local;
    try {
      ctx.setTransform(1, 0, 0, 1, 0, 0);
      ctx.clearRect(0, 0, width, height);
      ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
      ctx.save();
      drawMapOverview(pass, worldScale());
      pass.rasterCache?.draw(ctx, now, prepare);
      const reveal = shortcutReveal(state, map);
      if (reveal) {
        const center = worldToScreen(reveal.center);
        ctx.globalCompositeOperation = "destination-out";
        ctx.globalAlpha = role === "shortcut_cover" ? 0.95 : 0.5;
        ctx.fillStyle = "#000";
        ctx.beginPath();
        ctx.arc(center.x, center.y, reveal.radius * worldScale(), 0, Math.PI * 2);
        ctx.fill();
      }
      ctx.restore();
    } finally { ctx = output; }
    ctx.save(); ctx.globalAlpha *= alpha;
    if (renderSurface) renderSurface(ctx, overlayCanvas);
    else ctx.drawImage(overlayCanvas, 0, 0, width, height, 0, 0, state.canvasWidth, state.canvasHeight);
    ctx.restore();
  }

  function drawShortcutLayer(role, now) {
    if (mapTransition) {
      const linear = clamp((now - mapTransition.startedAt) / mapTransitionDurationMs, 0, 1);
      const progress = linear * linear * (3 - 2 * linear);
      drawShortcutPass(mapTransition.from, role, 1 - progress, false, now);
      drawShortcutPass(mapTransition.to, role, progress, true, now);
    } else drawShortcutPass(state.map, role, 1, true, now);
  }

  function drawShortcutSurface(now = performance.now()) {
    drawShortcutLayer("shortcut", now);
  }

  function drawShortcutCover(now = performance.now()) {
    drawShortcutLayer("shortcut_cover", now);
  }

  function drawMapOverview(map, scale) {
    if (!map?.overviewCanvas?.width || !map.overviewCanvas.height || scale <= 0) return;
    if(map.overviewBudgetKey)sceneRasterBudget.touch(map.overviewBudgetKey);
    const halfWidth = state.canvasWidth / (2 * scale);
    const halfHeight = state.canvasHeight / (2 * scale);
    const left = clamp(state.camera.x - halfWidth, 0, map.overviewWorldWidth);
    const top = clamp(state.camera.y - halfHeight, 0, map.overviewWorldHeight);
    const right = clamp(state.camera.x + halfWidth, 0, map.overviewWorldWidth);
    const bottom = clamp(
      state.camera.y + halfHeight,
      0,
      map.overviewWorldHeight,
    );
    if (right <= left || bottom <= top) return;

    const pos = worldToScreen({ x: left, y: top });
    const overviewScale = map.overviewScale || 1;
    ctx.save();
    ctx.imageSmoothingEnabled = true;
    ctx.drawImage(
      map.overviewCanvas,
      left * overviewScale,
      top * overviewScale,
      (right - left) * overviewScale,
      (bottom - top) * overviewScale,
      pos.x,
      pos.y,
      (right - left) * scale,
      (bottom - top) * scale,
    );
    ctx.restore();
  }

  function drawMapDecorations(map = state.map) {
    if (!map?.decorations?.length) return;

    const scale = worldScale();
    const visibleBounds = {
      left: state.camera.x - (state.canvasWidth * 0.5) / scale,
      top: state.camera.y - (state.canvasHeight * 0.5) / scale,
      right: state.camera.x + (state.canvasWidth * 0.5) / scale,
      bottom: state.camera.y + (state.canvasHeight * 0.5) / scale,
    };

    for (const decor of map.decorations) {
      if (!imageReady(decor.image)) continue;
      if (!rectsOverlap(decor, visibleBounds)) continue;

      const pos = worldToScreen({ x: decor.x, y: decor.y });
      const frame = decorationFrame(decor);
      ctx.save();
      ctx.globalAlpha *= decor.opacity;
      if (decor.rotation) {
        ctx.translate(
          pos.x + decor.width * scale * 0.5,
          pos.y + decor.height * scale * 0.5,
        );
        ctx.rotate(decor.rotation);
        drawDecorationImage(
          decor,
          frame,
          -decor.width * scale * 0.5,
          -decor.height * scale * 0.5,
          decor.width * scale,
          decor.height * scale,
        );
      } else {
        drawDecorationImage(
          decor,
          frame,
          pos.x,
          pos.y,
          decor.width * scale,
          decor.height * scale,
        );
      }
      ctx.restore();
    }
  }

  function decorationFrame(decor) {
    if (
      !decor ||
      decor.frameCount <= 1 ||
      decor.frameWidth <= 0 ||
      decor.frameHeight <= 0
    )
      return null;
    const index =
      Math.floor(performance.now() / decor.frameMs) % decor.frameCount;
    return {
      sx: (index % decor.frameColumns) * decor.frameWidth,
      sy: Math.floor(index / decor.frameColumns) * decor.frameHeight,
      sw: decor.frameWidth,
      sh: decor.frameHeight,
    };
  }

  function drawDecorationImage(decor, frame, x, y, width, height) {
    if (frame)
      ctx.drawImage(
        decor.image,
        frame.sx,
        frame.sy,
        frame.sw,
        frame.sh,
        x,
        y,
        width,
        height,
      );
    else drawRasterImage(ctx,decor.image, x, y, width, height);
  }


  function applyTerrainDelta(layerIndex, row, col, gid) {
    const map = state.map;
    if (!map) return false;
    const layer = map.layers[layerIndex];
    if (!layer || !layer.tiles || !layer.width || !layer.height) return false;
    if (!Number.isInteger(row) || !Number.isInteger(col) || row < 0 || col < 0 || row >= layer.height || col >= layer.width)
      return false;
    const index = row * layer.width + col;
    if (index < 0 || index >= layer.tiles.length) return false;
    if (layer.tiles[index] === gid) return false;
    if (layer.visible !== false && (layer.opacity ?? 1) > 0)
      map.overlayPasses?.find(pass => pass.role === layer.role)?.tileCoverage?.update(row, col, !!layer.tiles[index], !!gid);
    layer.tiles[index] = gid;
    map.terrainRevision = (map.terrainRevision || 0) + 1;
    map.geometryRevision=(map.geometryRevision||0)+1;
    map.refreshGeometry?.();
    for(const pass of [map,...(map.overlayPasses||[])]) {
      pass.overviewDirtyCells ??= new Map();
      pass.overviewDirtyCells.set(`${row}:${col}`,{row,col});
    }
    if(gid && !imageReady(map.tileImages.get(canonicalTileGid(gid))))
      map.ensureImage?.(canonicalTileGid(gid),false).then(ok=>{
        if(!ok || map._disposed)return;
        map.rasterCache?.invalidate(row,col);
        for(const pass of [map,...map.overlayPasses]) {
          if(pass!==map)pass.rasterCache?.invalidate(row,col);
          updateOverviewTile(pass,row,col);
        }
        map.minimapTileMasks=buildMinimapTileMasks(map.tileImages,map.minimapTileDefinitions,map.resource.collisionDefs,map.minimapSubdivisions);
        map.terrainRevision++;requestDraw();
      });

    map.rasterCache?.invalidate(row, col);
    for (const pass of map.overlayPasses || []) pass.rasterCache?.invalidate(row, col);

    // 新瓦片图像就绪后失效光栅缓存，使下次总览重建包含它。
    if (gid && map.overviewTileImagesCache) {
      const canonicalGid = canonicalTileGid(gid);
      if (
        !map.overviewTileImagesCache.has(canonicalGid) &&
        imageReady(map.tileImages.get(canonicalGid))
      )
        map.overviewTileImagesCache = null;
    }

    // 地形变化时立即更新后备图，避免等待整图重建期间仍显示已删除墙体。
    updateOverviewTile(map, row, col);
    for (const pass of map.overlayPasses || []) updateOverviewTile(pass, row, col);
    requestDraw();
    return true;
  }

  function updateOverviewTile(map, row, col) {
    const target = map.overviewCanvas?.getContext("2d");
    if (!target) return;
    const width = map.tileWidth * map.overviewScale, height = map.tileHeight * map.overviewScale;
    const x = col * width, y = row * height;
    target.save(); target.beginPath(); target.rect(x, y, width, height); target.clip();
    target.clearRect(x, y, width, height);
    for (const layer of map.renderLayers || map.layers) {
      if (layer.visible === false || row >= layer.height || col >= layer.width) continue;
      const raw = layer.tiles[row * layer.width + col] >>> 0;
      const image = map.tileImages.get(canonicalTileGid(raw));
      if (!imageReady(image)) continue;
      target.globalAlpha = layer.opacity ?? 1;
      drawTileImage(image, { x, y }, width, height, raw, target);
    }
    target.restore();
  }

  function applyWallRemove(minPos, maxPos) {
    const map = state.map;
    if (!map || !map.collisionWalls) return false;
    const minX = Math.min(minPos.x, maxPos.x);
    const minY = Math.min(minPos.y, maxPos.y);
    const maxX = Math.max(minPos.x, maxPos.x);
    const maxY = Math.max(minPos.y, maxPos.y);
    if(![minX,minY,maxX,maxY].every(Number.isFinite))return false;
    map.wallRemovals.push({minX,minY,maxX,maxY});
    map.terrainRevision = (map.terrainRevision || 0) + 1;
    map.geometryRevision=(map.geometryRevision||0)+1;
    map.refreshGeometry?.();
    requestDraw();
    return true;
  }

  return {
    drawGrid,
    drawShortcutSurface,
    drawShortcutCover,
    loadMap,
    applyTerrainDelta,
    applyWallRemove,
    dispose() {
      pendingAbort?.abort();
      state.mapLoadToken += 1;
      releaseMapRasters(state.map);
      if (mapTransition?.from !== state.map) releaseMapRasters(mapTransition?.from);
      state.map = null;
      state.mapLoadPromise = null;
      state.mapLoadPath = "";
      mapTransition = null;
      for (const key of Object.values(surfaceKeys)) sceneRasterBudget.remove(key);
      if (transitionCanvas) transitionCanvas.width = transitionCanvas.height = 0;
      transitionCanvas = null;
      if (overlayCanvas) overlayCanvas.width = overlayCanvas.height = 0;
      overlayCanvas = null;
      if (surfaceCanvas) surfaceCanvas.width = surfaceCanvas.height = 0;
      surfaceCanvas = null;
    },
  };
}

function isMobileScene() { return !!globalThis.matchMedia?.("(pointer: coarse)")?.matches || (globalThis.innerWidth || 2000) <= 720 || globalThis.document?.body?.classList?.contains("mobile-ui"); }

function releaseMapRasters(map) {
  for (const pass of map?.overlayPasses || []) releaseMapRasters(pass);
  if (!map) return;
  map._disposed = true;
  if(map.overviewBudgetKey) sceneRasterBudget.remove(map.overviewBudgetKey);
  map.rasterCache?.dispose();
  if (map.overviewCanvas) map.overviewCanvas.width = map.overviewCanvas.height = 0;
  for (const canvas of map.overviewTileImagesCache?.values() || []) canvas.width = canvas.height = 0;
}

async function loadMapDecorations(tmj, mapPath, token, state = appState) {
  const decorations = [];
  const loadPromises = [];

  for (const layer of tmj.layers || []) {
    if (layer.type !== "objectgroup") continue;
    const layerName = String(layer.name || "").toLowerCase();
    if (layerName !== "img" && layerName !== "images" && layerName !== "decor")
      continue;

    const layerOpacity = Number.isFinite(layer.opacity) ? layer.opacity : 1;
    for (const obj of layer.objects || []) {
      if (obj.visible === false) continue;
      const imagePath =
        objectProperty(obj, "image") || objectProperty(obj, "src");
      if (!imagePath) continue;

      const width = Math.max(1, Number(obj.width) || 1);
      const height = Math.max(1, Number(obj.height) || 1);
      const anchor = String(
        objectProperty(obj, "anchor") || "top-left",
      ).toLowerCase();
      const x = Number(obj.x) || 0;
      const y = Number(obj.y) || 0;
      const src = joinAssetPath(mapPath, imagePath);
      const decor = {
        image: loadVisualImage(src, { retry: true }),
        src,
        x: anchor === "center" ? x - width * 0.5 : x,
        y: anchor === "center" ? y - height * 0.5 : y,
        width,
        height,
        frameWidth: objectNumberProperty(obj, "frame_width", 0),
        frameHeight: objectNumberProperty(obj, "frame_height", 0),
        frameCount: Math.max(
          1,
          Math.floor(objectNumberProperty(obj, "frame_count", 1)),
        ),
        frameColumns: Math.max(
          1,
          Math.floor(objectNumberProperty(obj, "frame_columns", 1)),
        ),
        frameMs: Math.max(1, objectNumberProperty(obj, "frame_ms", 100)),
        rotation: ((Number(obj.rotation) || 0) * Math.PI) / 180,
        opacity: clamp(
          layerOpacity * objectNumberProperty(obj, "opacity", 1),
          0,
          1,
        ),
      };
      loadPromises.push(
        whenVisualReady(decor.image).then((ok) => {
          if (!ok && token === state.mapLoadToken) decor.image.failed = true;
        }),
      );
      decorations.push(decor);
    }
  }

  await Promise.all(loadPromises);
  decorations.sort((a, b) => a.y + a.height - (b.y + b.height));
  return decorations;
}

function parseMinimapTileDefinition(source) {
  const normalized = String(source || "")
    .replaceAll("\\", "/")
    .toLowerCase();
  const filename = normalized.slice(normalized.lastIndexOf("/") + 1);
  const extensionMatch = filename.match(/\.([^.]+)$/);
  const extension = extensionMatch?.[1] || "";
  const basename = filename.replace(/\.[^.]+$/, "");
  const parts = basename.split("_");
  const hasVariant = /^\d+$/.test(parts.at(-1) || "");
  const variant = hasVariant ? Number(parts.pop()) : null;
  const shape = parts.length > 1 ? parts.pop() : "";
  return {
    material: parts.join("_"),
    shape,
    variant,
    extension,
  };
}

function buildManualMinimapTileMask(definition, subdivisions) {
  if (definition?.extension !== "svg" || definition.variant === null)
    return null;
  const matrix = manualMinimapTileMatrices[definition?.shape];
  if (!matrix || subdivisions !== 2) return null;

  let mask = 0;
  for (let y = 0; y < 2; y += 1) {
    for (let x = 0; x < 2; x += 1) {
      if (matrix[y][x]) mask |= 1 << (y * 2 + x);
    }
  }
  return mask;
}

function buildMinimapTileMasks(
  tileImages,
  minimapTileDefinitions,
  collisionDefs,
  subdivisions,
) {
  const masks = new Map();
  const fullMask = 2 ** (subdivisions * subdivisions) - 1;
  const requestedSampleSize = Math.max(
    subdivisions,
    Math.floor(minimapTextureSampleSizePx),
  );
  const sampleSize =
    Math.ceil(requestedSampleSize / subdivisions) * subdivisions;
  const canvas = createCanvasSurface(sampleSize, sampleSize, {factory:createMapRenderCanvas, software:true});
  const context = canvas?.getContext("2d", { willReadFrequently: true });
  if (!context) {
    for (const gid of tileImages.keys()) {
      const manualMask = buildManualMinimapTileMask(
        minimapTileDefinitions?.get(gid),
        subdivisions,
      );
      masks.set(gid, manualMask ?? fullMask);
    }
    return masks;
  }

  const sampleCellSize = sampleSize / subdivisions;
  const sampleCellPixels = sampleCellSize * sampleCellSize;
  const threshold = clamp(minimapTextureCoverageThreshold, 0, 1);
  for (const [gid, image] of tileImages) {
    let mask = fullMask;
    const manualMask = buildManualMinimapTileMask(
      minimapTileDefinitions?.get(gid),
      subdivisions,
    );
    const collisionDef = collisionDefs?.get(gid);
    if (manualMask !== null) {
      mask = manualMask;
    } else if (collisionDef) {
      mask = buildMinimapCollisionTileMask(collisionDef, subdivisions);
    } else if (imageReady(image)) {
      try {
        context.clearRect(0, 0, sampleSize, sampleSize);
        drawRasterImage(context, image, 0, 0, sampleSize, sampleSize);
        const pixels = context.getImageData(0, 0, sampleSize, sampleSize).data;
        mask = 0;
        for (let cellY = 0; cellY < subdivisions; cellY += 1) {
          for (let cellX = 0; cellX < subdivisions; cellX += 1) {
            let alpha = 0;
            const startX = cellX * sampleCellSize;
            const startY = cellY * sampleCellSize;
            for (let y = startY; y < startY + sampleCellSize; y += 1) {
              for (let x = startX; x < startX + sampleCellSize; x += 1) {
                alpha += pixels[(y * sampleSize + x) * 4 + 3];
              }
            }
            if (alpha / (sampleCellPixels * 255) >= threshold)
              mask |= 1 << (cellY * subdivisions + cellX);
          }
        }
      } catch {
        mask = fullMask;
      }
    }
    masks.set(gid, mask);
  }
  releaseCanvas(canvas);
  return masks;
}

function buildMinimapCollisionTileMask(definition, subdivisions) {
  const sampleCount = Math.max(
    1,
    Math.floor(minimapCollisionSamplesPerAxis),
  );
  const coverageThreshold = clamp(minimapCollisionCoverageThreshold, 0, 1);
  const cellWidth = definition.sourceWidth / subdivisions;
  const cellHeight = definition.sourceHeight / subdivisions;
  const sampleTotal = sampleCount * sampleCount;
  let mask = 0;

  for (let cellY = 0; cellY < subdivisions; cellY += 1) {
    for (let cellX = 0; cellX < subdivisions; cellX += 1) {
      const left = cellX * cellWidth;
      const top = cellY * cellHeight;
      const right = left + cellWidth;
      const bottom = top + cellHeight;
      const epsilon = Math.max(1e-6, Math.min(cellWidth, cellHeight) * 1e-6);
      const hasPolyline = (definition.walls || []).some(
        (wall) =>
          !wall.closed &&
          polylineIntersectsRectInterior(
            wall.vertices,
            left,
            top,
            right,
            bottom,
            epsilon,
          ),
      );
      let coveredSamples = 0;
      if (!hasPolyline) {
        for (let sampleY = 0; sampleY < sampleCount; sampleY += 1) {
          const y = top + ((sampleY + 0.5) / sampleCount) * cellHeight;
          for (let sampleX = 0; sampleX < sampleCount; sampleX += 1) {
            const x = left + ((sampleX + 0.5) / sampleCount) * cellWidth;
            if (
              (definition.walls || []).some(
                (wall) => wall.closed && pointInPolygon({ x, y }, wall.vertices),
              )
            )
              coveredSamples += 1;
          }
        }
      }

      if (hasPolyline || coveredSamples / sampleTotal >= coverageThreshold)
        mask |= 1 << (cellY * subdivisions + cellX);
    }
  }
  return mask;
}

function rectsOverlap(a, b) {
  return (
    a.x <= b.right &&
    a.x + a.width >= b.left &&
    a.y <= b.bottom &&
    a.y + a.height >= b.top
  );
}

function normalizeMapPath(path) {
  let normalized = String(path || "").trim()
    .replace(/\\/g, "/")
    .replace(/^(?:\.\/|\/)+/, "");
  if (!normalized) return "";
  // 旧调试服务发送地图简称，需补全文件名；显式路径保持原样。
  const suffixIndex = normalized.search(/[?#]/);
  const suffix = suffixIndex < 0 ? "" : normalized.slice(suffixIndex);
  if (suffixIndex >= 0) normalized = normalized.slice(0, suffixIndex);
  if (!normalized) return "";
  if (!/\.[^/]+$/.test(normalized)) normalized += ".tmj";
  normalized += suffix;
  if (normalized.startsWith("data/")) return `/${normalized}`;
  if (normalized.startsWith("maps/") || normalized.startsWith("tiles/"))
    return `/data/${normalized}`;
  return `/data/maps/${normalized}`;
}

function joinAssetPath(basePath, relativePath) {
  const relative = String(relativePath || "").replace(/\\/g, "/");
  if (!relative) return "";
  if (relative.startsWith("/") || /^[a-z]+:\/\//i.test(relative))
    return relative;
  const base = String(basePath || "").replace(/\\/g, "/");
  const parts = base.split("/");
  parts.pop();
  for (const part of relative.split("/")) {
    if (!part || part === ".") continue;
    if (part === "..") parts.pop();
    else parts.push(part);
  }
  return parts.join("/");
}

function imageReady(image) {
  return image && !image.failed && image.complete && image.naturalWidth > 0;
}

export function drawTileImage(image, pos, width, height, raw, targetCtx) {
  const flipH = (raw & 0x80000000) !== 0;
  const flipV = (raw & 0x40000000) !== 0;
  const flipD = (raw & 0x20000000) !== 0;

  targetCtx.save();
  targetCtx.translate(pos.x, pos.y);
  if (flipH || flipV || flipD) {
    const origin = transformTilePoint(0, 0, width, height, flipH, flipV, flipD);
    const xAxis = transformTilePoint(
      width,
      0,
      width,
      height,
      flipH,
      flipV,
      flipD,
    );
    const yAxis = transformTilePoint(
      0,
      height,
      width,
      height,
      flipH,
      flipV,
      flipD,
    );
    targetCtx.transform(
      (xAxis.x - origin.x) / width,
      (xAxis.y - origin.y) / width,
      (yAxis.x - origin.x) / height,
      (yAxis.y - origin.y) / height,
      origin.x,
      origin.y,
    );
  }
  drawRasterImage(targetCtx, image, 0, 0, width, height);
  targetCtx.restore();
}

function createMapRenderCanvas(width, height) {
  if (typeof OffscreenCanvas !== "undefined")
    return new OffscreenCanvas(width, height);
  const canvas = document.createElement("canvas");
  canvas.width = width;
  canvas.height = height;
  return canvas;
}
