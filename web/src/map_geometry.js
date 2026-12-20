import { mapLayerRole } from './terrain_rules.js';
const clamp = (v,lo,hi) => Math.max(lo,Math.min(hi,v));
const checkpointObjectTypes = new Set(['checkpoint','respawn_area','new_players']);

export function objectProperty(obj, name) {
  for (const prop of obj?.properties || []) {
    if (String(prop?.name || "").toLowerCase() === name) return prop.value;
  }
  return undefined;
}

export function objectNumberProperty(obj, name, fallback = 0) {
  const value = objectProperty(obj, name);
  const number = Number(value);
  return Number.isFinite(number) ? number : fallback;
}

export function buildMapSpawnZones(tmj) {
  const zones = [];
  for (const layer of tmj?.layers || []) {
    if (layer?.type !== "objectgroup") continue;
    for (const object of layer.objects || []) {
      const objectType = String(object?.class || object?.type || "")
        .trim()
        .toLowerCase();
      if (objectType !== "spawn_mobs") continue;

      const region = buildCollisionWallFromObject(object);
      if (!region?.closed || region.vertices.length < 3) continue;
      zones.push({
        ...region,
        difficulty: objectNumberProperty(object, "difficulty", 0),
      });
    }
  }
  return zones;
}

export function buildMapCheckpointZones(tmj) {
  const zones = [];
  for (const layer of tmj?.layers || []) {
    if (layer?.type !== "objectgroup") continue;
    for (const object of layer.objects || []) {
      const objectType = String(object?.class || object?.type || "")
        .trim()
        .toLowerCase();
      if (!checkpointObjectTypes.has(objectType)) continue;

      const region = buildCollisionWallFromObject(object);
      if (!region?.closed || region.vertices.length < 3) continue;
      zones.push({ ...region, type: objectType });
    }
  }
  return zones;
}


export function polylineIntersectsRectInterior(
  vertices,
  left,
  top,
  right,
  bottom,
  epsilon,
) {
  for (let index = 0; index + 1 < (vertices?.length || 0); index += 1) {
    if (
      segmentIntersectsRectInterior(
        vertices[index],
        vertices[index + 1],
        left,
        top,
        right,
        bottom,
        epsilon,
      )
    )
      return true;
  }
  return false;
}

export function buildMinimapCollisionCells(walls, mapWidth, mapHeight, tileWidth, tileHeight, subdivisions) { return finishSteps(buildMinimapCollisionCellsSteps(walls, mapWidth, mapHeight, tileWidth, tileHeight, subdivisions)); }
export function* buildMinimapCollisionCellsSteps(
  walls,
  mapWidth,
  mapHeight,
  tileWidth,
  tileHeight,
  subdivisions,
) {
  const columns = mapWidth * subdivisions;
  const rows = mapHeight * subdivisions;
  if (columns <= 0 || rows <= 0) return [];

  const cellWidth = tileWidth / subdivisions;
  const cellHeight = tileHeight / subdivisions;
  const occupied = new Set();
  let wallIndex = 0;
  const addCell = (x, y) => {
    if (x < 0 || x >= columns || y < 0 || y >= rows) return;
    occupied.add(y * columns + x);
  };

  for (const wall of walls || []) {
    if ((wallIndex++ & 63) === 0) yield;
    if (!wall?.vertices?.length) continue;
    if (!wall.closed) {
      addMinimapPolylineCells(
        wall.vertices,
        cellWidth,
        cellHeight,
        addCell,
      );
      continue;
    }
    if (
      wall.maxX <= 0 ||
      wall.maxY <= 0 ||
      wall.minX >= columns * cellWidth ||
      wall.minY >= rows * cellHeight
    )
      continue;

    const minCellX = clamp(
      Math.floor(wall.minX / cellWidth),
      0,
      columns - 1,
    );
    const minCellY = clamp(
      Math.floor(wall.minY / cellHeight),
      0,
      rows - 1,
    );
    const maxCellX = clamp(
      Math.ceil(wall.maxX / cellWidth) - 1,
      0,
      columns - 1,
    );
    const maxCellY = clamp(
      Math.ceil(wall.maxY / cellHeight) - 1,
      0,
      rows - 1,
    );

    for (let y = minCellY; y <= maxCellY; y += 1) {
      for (let x = minCellX; x <= maxCellX; x += 1) {
        const left = x * cellWidth;
        const top = y * cellHeight;
        if (
          closedWallOverlapsRect(
            wall.vertices,
            left,
            top,
            left + cellWidth,
            top + cellHeight,
          )
        )
          addCell(x, y);
      }
    }
  }

  return [...occupied]
    .sort((left, right) => left - right)
    .map((index) => ({
      x: index % columns,
      y: Math.floor(index / columns),
    }));
}

function addMinimapPolylineCells(vertices, cellWidth, cellHeight, addCell) {
  for (let index = 0; index + 1 < vertices.length; index += 1) {
    const start = vertices[index];
    const end = vertices[index + 1];
    const steps = Math.max(
      1,
      Math.ceil(
        Math.max(
          Math.abs(end.x - start.x) / cellWidth,
          Math.abs(end.y - start.y) / cellHeight,
        ) * 4,
      ),
    );
    for (let step = 0; step <= steps; step += 1) {
      const t = step / steps;
      addCell(
        Math.floor((start.x + (end.x - start.x) * t) / cellWidth),
        Math.floor((start.y + (end.y - start.y) * t) / cellHeight),
      );
    }
  }
}

function closedWallOverlapsRect(vertices, left, top, right, bottom) {
  const epsilon = Math.max(1e-6, Math.min(right - left, bottom - top) * 1e-6);
  const insetLeft = left + epsilon;
  const insetTop = top + epsilon;
  const insetRight = right - epsilon;
  const insetBottom = bottom - epsilon;
  const probes = [
    { x: (left + right) * 0.5, y: (top + bottom) * 0.5 },
    { x: insetLeft, y: insetTop },
    { x: insetRight, y: insetTop },
    { x: insetRight, y: insetBottom },
    { x: insetLeft, y: insetBottom },
  ];
  if (probes.some((point) => pointInPolygon(point, vertices))) return true;

  for (const point of vertices) {
    if (
      point.x > insetLeft &&
      point.x < insetRight &&
      point.y > insetTop &&
      point.y < insetBottom
    )
      return true;
  }

  for (let index = 0; index < vertices.length; index += 1) {
    if (
      segmentIntersectsRectInterior(
        vertices[index],
        vertices[(index + 1) % vertices.length],
        left,
        top,
        right,
        bottom,
        epsilon,
      )
    )
      return true;
  }
  return false;
}

function segmentIntersectsRectInterior(
  start,
  end,
  left,
  top,
  right,
  bottom,
  epsilon,
) {
  const dx = end.x - start.x;
  const dy = end.y - start.y;
  let minT = 0;
  let maxT = 1;
  for (const [direction, distance] of [
    [-dx, start.x - left],
    [dx, right - start.x],
    [-dy, start.y - top],
    [dy, bottom - start.y],
  ]) {
    if (Math.abs(direction) <= epsilon) {
      if (distance < -epsilon) return false;
      continue;
    }
    const t = distance / direction;
    if (direction < 0) minT = Math.max(minT, t);
    else maxT = Math.min(maxT, t);
    if (minT > maxT) return false;
  }

  const middleT = (minT + maxT) * 0.5;
  const middleX = start.x + dx * middleT;
  const middleY = start.y + dy * middleT;
  return (
    middleX > left + epsilon &&
    middleX < right - epsilon &&
    middleY > top + epsilon &&
    middleY < bottom - epsilon
  );
}

export function buildSpawnDifficultyCells(tmj, zones, blockedCellIndices, mapWidth, mapHeight, subdivisions) { return finishSteps(buildSpawnDifficultyCellsSteps(tmj, zones, blockedCellIndices, mapWidth, mapHeight, subdivisions)); }
export function* buildSpawnDifficultyCellsSteps(
  tmj,
  zones,
  blockedCellIndices,
  mapWidth,
  mapHeight,
  subdivisions,
) {
  const tileWidth = Math.max(1, Number(tmj?.tilewidth) || 512);
  const tileHeight = Math.max(1, Number(tmj?.tileheight) || 512);
  const cellWidth = tileWidth / subdivisions;
  const cellHeight = tileHeight / subdivisions;
  const columns = mapWidth * subdivisions;
  const rows = mapHeight * subdivisions;
  if (columns <= 0 || rows <= 0 || !zones?.length) return [];

  const difficultyByCell = new Map();
  for (const zone of zones) {
    const minCellX = clamp(Math.floor(zone.minX / cellWidth), 0, columns - 1);
    const minCellY = clamp(
      Math.floor(zone.minY / cellHeight),
      0,
      rows - 1,
    );
    const maxCellX = clamp(
      Math.ceil(zone.maxX / cellWidth) - 1,
      0,
      columns - 1,
    );
    const maxCellY = clamp(
      Math.ceil(zone.maxY / cellHeight) - 1,
      0,
      rows - 1,
    );

    for (let y = minCellY; y <= maxCellY; y += 1) {
      yield;
      for (let x = minCellX; x <= maxCellX; x += 1) {
        const index = y * columns + x;
        if (blockedCellIndices?.has(index)) continue;
        const center = {
          x: (x + 0.5) * cellWidth,
          y: (y + 0.5) * cellHeight,
        };
        if (!pointInPolygon(center, zone.vertices)) continue;

        const previous = difficultyByCell.get(index);
        if (previous === undefined || zone.difficulty > previous)
          difficultyByCell.set(index, zone.difficulty);
      }
    }
  }

  return [...difficultyByCell.entries()]
    .sort(([left], [right]) => left - right)
    .map(([index, difficulty]) => ({
      x: index % columns,
      y: Math.floor(index / columns),
      difficulty,
    }));
}


export function canonicalTileGid(raw) {
  return (raw >>> 0) & 0x1fffffff;
}

export function buildTileCollisionDefinition(tile, tileset = {}) {
  const sourceWidth = Math.max(
    1,
    Number(tile?.imagewidth || tileset?.tilewidth) || 256,
  );
  const sourceHeight = Math.max(
    1,
    Number(tile?.imageheight || tileset?.tileheight) || 256,
  );
  const walls = [];
  for (const object of tile?.objectgroup?.objects || []) {
    if (object.name === "surface" && !object.polyline &&
        ["shallow_water", "water", "deep_water", "bridge", "sand"].includes(objectProperty(tile, "surface"))) continue;
    const wall = buildCollisionWallFromObject(object);
    if (wall) walls.push(wall);
  }
  if (!walls.length) {
    const hasSolidProperty = (tile?.properties || []).some((prop) => {
      const name = String(prop?.name || "").toLowerCase();
      return (
        (name === "collision" ||
          name === "collidable" ||
          name === "solid" ||
          name === "wall") &&
        prop.value !== false
      );
    });
    if (hasSolidProperty) {
      walls.push(
        finalizeCollisionWall(
          [
            { x: 0, y: 0 },
            { x: sourceWidth, y: 0 },
            { x: sourceWidth, y: sourceHeight },
            { x: 0, y: sourceHeight },
          ],
          true,
        ),
      );
    }
  }
  return walls.length ? { sourceWidth, sourceHeight, walls } : null;
}

export function buildMapCollisionWalls(tmj, layers, collisionDefs) { return finishSteps(buildMapCollisionWallsSteps(tmj, layers, collisionDefs)); }
export function* buildMapCollisionWallsSteps(tmj, layers, collisionDefs) {
  const walls = [];
  const tileWidth = Math.max(1, Number(tmj?.tilewidth) || 512);
  const tileHeight = Math.max(1, Number(tmj?.tileheight) || 512);

  for (const layer of layers || []) {
    if (mapLayerRole(layer.name) === "shortcut_cover") continue;
    if (!layer.width || !layer.height || !layer.tiles?.length) continue;
    for (let y = 0; y < layer.height; y += 1) {
      yield;
      for (let x = 0; x < layer.width; x += 1) {
        const raw = (layer.tiles[y * layer.width + x] || 0) >>> 0;
        const def = collisionDefs.get(canonicalTileGid(raw));
        if (!def) continue;

        const flipH = (raw & 0x80000000) !== 0;
        const flipV = (raw & 0x40000000) !== 0;
        const flipD = (raw & 0x20000000) !== 0;
        for (const sourceWall of def.walls) {
          const vertices = sourceWall.vertices.map((point) => {
            const scaledX = (point.x / def.sourceWidth) * tileWidth;
            const scaledY = (point.y / def.sourceHeight) * tileHeight;
            const transformed = transformTilePoint(
              scaledX,
              scaledY,
              tileWidth,
              tileHeight,
              flipH,
              flipV,
              flipD,
            );
            return {
              x: x * tileWidth + transformed.x,
              y: y * tileHeight + transformed.y,
            };
          });
          const wall = finalizeCollisionWall(vertices, sourceWall.closed);
          if (wall) wall.shortcut = mapLayerRole(layer.name) === "shortcut";
          walls.push(wall);
        }
      }
    }
  }

  for (const layer of tmj?.layers || []) {
    if (layer?.type !== "objectgroup") continue;
    for (const object of layer.objects || []) {
      if (!isMapWallObject(layer, object)) continue;
      const wall = buildCollisionWallFromObject(object);
      if (wall) walls.push(wall);
    }
  }
  return walls.filter(Boolean);
}

function isMapWallObject(layer, object) {
  const layerName = String(layer?.name || "").toLowerCase();
  if (
    layerName === "collision" ||
    layerName === "collisions" ||
    layerName === "wall" ||
    layerName === "walls"
  )
    return true;
  const type = String(object?.type || "").toLowerCase();
  const name = String(object?.name || "").toLowerCase();
  return (
    type === "wall" ||
    type === "collision" ||
    type === "collisions" ||
    name === "wall" ||
    name === "collision" ||
    name === "collisions"
  );
}

function buildCollisionWallFromObject(object) {
  if (!object) return null;
  let localVertices = [];
  let closed = true;
  if (Array.isArray(object.polygon)) {
    localVertices = object.polygon;
  } else if (Array.isArray(object.polyline)) {
    localVertices = object.polyline;
    closed = false;
  } else {
    const width = Number(object.width) || 0;
    const height = Number(object.height) || 0;
    if (width <= 0 || height <= 0) return null;
    localVertices = [
      { x: 0, y: 0 },
      { x: width, y: 0 },
      { x: width, y: height },
      { x: 0, y: height },
    ];
  }

  if (localVertices.length < (closed ? 3 : 2)) return null;
  const originX = Number(object.x) || 0;
  const originY = Number(object.y) || 0;
  const angle = ((Number(object.rotation) || 0) * Math.PI) / 180;
  const sin = Math.sin(angle);
  const cos = Math.cos(angle);
  const vertices = localVertices.map((point) => {
    const localX = Number(point.x) || 0;
    const localY = Number(point.y) || 0;
    return {
      x: originX + localX * cos - localY * sin,
      y: originY + localX * sin + localY * cos,
    };
  });
  return finalizeCollisionWall(vertices, closed);
}

function finalizeCollisionWall(vertices, closed) {
  if (!vertices?.length) return null;
  let minX = vertices[0].x;
  let minY = vertices[0].y;
  let maxX = minX;
  let maxY = minY;
  for (const point of vertices) {
    minX = Math.min(minX, point.x);
    minY = Math.min(minY, point.y);
    maxX = Math.max(maxX, point.x);
    maxY = Math.max(maxY, point.y);
  }
  return { vertices, closed, minX, minY, maxX, maxY };
}

export function pointInPolygon(point, vertices) {
  let inside = false;
  for (let i = 0, j = vertices.length - 1; i < vertices.length; j = i, i += 1) {
    const a = vertices[i];
    const b = vertices[j];
    const crosses =
      a.y > point.y !== b.y > point.y &&
      point.x <
        ((b.x - a.x) * (point.y - a.y)) / (b.y - a.y || Number.EPSILON) + a.x;
    if (crosses) inside = !inside;
  }
  return inside;
}

export function transformTilePoint(x, y, width, height, flipH, flipV, flipD) {
  if (flipD) {
    const oldX = x;
    x = y;
    y = oldX;
  }
  if (flipH) x = width - x;
  if (flipV) y = height - y;
  return { x, y };
}


function finishSteps(iterator) { let step; do { step=iterator.next(); } while(!step.done); return step.value; }
export function* deriveMapSteps({tmj,layers,collisionDefs,subdivisions,wallRemovals=[]}) {
  let walls=yield* buildMapCollisionWallsSteps(tmj,layers,collisionDefs);
  if(wallRemovals.length) walls=walls.filter(w=>!wallRemovals.some(r=>w.maxX>=r.minX&&w.minX<=r.maxX&&w.maxY>=r.minY&&w.minY<=r.maxY));
  const width=tmj.width||layers[0]?.width||0,height=tmj.height||layers[0]?.height||0;
  const collisionCells=yield* buildMinimapCollisionCellsSteps(walls,width,height,tmj.tilewidth||512,tmj.tileheight||512,subdivisions);
  const blocked=new Set(collisionCells.map(c=>c.y*width*subdivisions+c.x));
  const difficultyCells=yield* buildSpawnDifficultyCellsSteps(tmj,buildMapSpawnZones(tmj),blocked,width,height,subdivisions);
  return {collisionWalls:walls,minimapCollisionCells:collisionCells,spawnDifficultyCells:difficultyCells};
}
