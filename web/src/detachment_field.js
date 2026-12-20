const DEFAULT_CELL_SIZE = 64;
const CHUNK_EDGE = 16;
const CHUNK_CELLS = CHUNK_EDGE * CHUNK_EDGE;
const RELATIVE_SCALE = 32767;
const UINT32_MASK = 0xffffffff;

const finite = value => Number.isFinite(value) ? value : 0;
const clamp01 = value => Math.max(0, Math.min(1, finite(value)));
const smoothstep = (low, high, value) => {
  if (!(high > low)) return value >= high ? 1 : 0;
  const t = clamp01((value - low) / (high - low));
  return t * t * (3 - 2 * t);
};
const chunkKey = (x, y) => (((y & 0xffff) << 16) | (x & 0xffff)) >>> 0;
const nextSequence = value => ((value + 1) >>> 0) || 1;

function allZero(values) {
  for (let i = 0; i < values.length; i++) if (values[i] !== 0) return false;
  return true;
}

function relativeValues(values, background) {
  if (!values || values.length !== CHUNK_CELLS) return null;
  if (values instanceof Int16Array) {
    if (values.includes(-32768)) return null;
    return values.slice();
  }
  // Legacy snapshots carry absolute u8 concentrations. Convert once at the
  // boundary so every stored cell is relative to its plane's background.
  if (!(values instanceof Uint8Array)) return null;
  return Int16Array.from(values, value => Math.round((value - background) * RELATIVE_SCALE / 255));
}

/**
 * Client-owned, sparse signed deviations from the plane background. Packets are applied as atomic
 * batches so a multi-packet baseline or delta never exposes half a field.
 */
export function createDetachmentFieldStore({
  cellSize = DEFAULT_CELL_SIZE,
  chunkSize = CHUNK_EDGE,
  requestDraw = () => {},
  now = () => performance.now(),
} = {}) {
  const worldField = makePlane();
  const planes = [worldField, worldField]; // Legacy packet plane IDs share one field.
  let worldId = 0;
  let worldGeneration = "";
  let revision = 0;

  function makePlane() {
    return {
      ready: false,
      sequence: null,
      cellSize,
      background: 0,
      chunks: new Map(),
      staging: null,
      baselinePending: false,
      previousVisual: null,
      visualStartedAt: 0,
    };
  }

  function resetPlane(plane) {
    plane.ready = false;
    plane.sequence = null;
    plane.background = 0;
    plane.chunks.clear();
    plane.staging = null;
    plane.baselinePending = false;
    plane.previousVisual = null;
  }

  function setScope(nextWorldId, nextWorldGeneration) {
    const id = Number(nextWorldId);
    const generation = String(nextWorldGeneration || "").toLowerCase();
    if (id === worldId && generation === worldGeneration) return false;
    worldId = Number.isInteger(id) && id >= 0 && id <= UINT32_MASK ? id : 0;
    worldGeneration = generation;
    for (const plane of planes) resetPlane(plane);
    revision += 1;
    requestDraw();
    return true;
  }

  function clear() {
    worldId = 0;
    worldGeneration = "";
    for (const plane of planes) resetPlane(plane);
    revision += 1;
    requestDraw();
  }

  function invalidate(plane) {
    plane.ready = false;
    plane.sequence = null;
    plane.chunks.clear();
    plane.staging = null;
    plane.baselinePending = true;
    plane.previousVisual = null;
    revision += 1;
    requestDraw();
  }

  function accept(message) {
    if (!message || message.worldId !== worldId ||
        String(message.worldGeneration || "").toLowerCase() !== worldGeneration ||
        !Number.isInteger(message.plane) || message.plane < 0 || message.plane > 1 ||
        !Number.isInteger(message.sequence) || message.sequence < 0 || message.sequence > UINT32_MASK ||
        !Number.isInteger(message.cellSize) || message.cellSize < 32 || message.cellSize > 256 ||
        !Number.isInteger(message.background) || message.background < 0 || message.background > 255 ||
        !Array.isArray(message.chunks) || message.chunks.length > 64) return false;

    const plane = planes[message.plane];
    const baseline = message.baseline === true;
    const batchBegin = message.batchBegin === true;
    const batchEnd = message.batchEnd === true;
    if (message.baseline !== true && message.baseline !== false) return false;
    if (message.batchBegin !== true && message.batchBegin !== false) return false;
    if (message.batchEnd !== true && message.batchEnd !== false) return false;
    if (!baseline && (!plane.ready || plane.cellSize !== message.cellSize)) {
      invalidate(plane);
      return false;
    }

    if (batchBegin) {
      if (plane.staging) plane.staging = null;
      if (!baseline && (!plane.ready || message.sequence !== nextSequence(plane.sequence))) {
        invalidate(plane);
        return false;
      }
      const chunks = baseline ? new Map() : new Map(plane.chunks);
      plane.staging = {
        baseline,
        sequence: message.sequence >>> 0,
        background: message.background,
        cellSize: message.cellSize,
        chunks,
        seen: new Set(),
      };
      plane.baselinePending = baseline;
    }

    const staging = plane.staging;
    if (!staging || staging.baseline !== baseline || staging.sequence !== (message.sequence >>> 0) ||
        staging.background !== message.background || staging.cellSize !== message.cellSize) {
      if (!baseline && plane.ready) invalidate(plane);
      return false;
    }

    for (const chunk of message.chunks) {
      if (!chunk || !Number.isInteger(chunk.chunkX) || chunk.chunkX < -32768 || chunk.chunkX > 32767 ||
          !Number.isInteger(chunk.chunkY) || chunk.chunkY < -32768 || chunk.chunkY > 32767 ||
          !((chunk.values instanceof Int16Array || chunk.values instanceof Uint8Array) &&
            chunk.values.length === CHUNK_CELLS)) {
        if (!baseline) invalidate(plane);
        else { plane.staging = null; plane.baselinePending = false; }
        return false;
      }
      const values = relativeValues(chunk.values, staging.background);
      if (!values) {
        if (!baseline) invalidate(plane);
        else { plane.staging = null; plane.baselinePending = false; }
        return false;
      }
      const key = chunkKey(chunk.chunkX, chunk.chunkY);
      if (staging.seen.has(key)) {
        if (!baseline) invalidate(plane);
        else { plane.staging = null; plane.baselinePending = false; }
        return false;
      }
      staging.seen.add(key);
      if (allZero(values)) staging.chunks.delete(key);
      else staging.chunks.set(key, values);
    }

    if (batchEnd) {
      const timestamp = now();
      const previous = plane.ready ? freezeVisual(plane, timestamp) : null;
      plane.chunks = staging.chunks;
      plane.sequence = staging.sequence;
      plane.background = staging.background;
      plane.cellSize = staging.cellSize;
      plane.ready = true;
      plane.staging = null;
      plane.baselinePending = false;
      plane.previousVisual = previous;
      plane.visualStartedAt = timestamp;
      revision += 1;
      requestDraw();
    }
    return true;
  }

  function getCell(plane, cellX, cellY) {
    if (!plane.ready || !Number.isInteger(cellX) || !Number.isInteger(cellY)) return plane.background / 255;
    const chunkX = Math.floor(cellX / chunkSize), chunkY = Math.floor(cellY / chunkSize);
    if (chunkX < -32768 || chunkX > 32767 || chunkY < -32768 || chunkY > 32767) return plane.background / 255;
    const values = plane.chunks.get(chunkKey(chunkX, chunkY));
    if (!values) return plane.background / 255;
    const localX = cellX - chunkX * chunkSize, localY = cellY - chunkY * chunkSize;
    return clamp01(plane.background / 255 + values[localY * chunkSize + localX] / RELATIVE_SCALE);
  }

  function sample(x, y, layer = 0) {
    const plane = planes[layer];
    if (!plane || !plane.ready || !Number.isFinite(x) || !Number.isFinite(y)) return 0;
    // Cell values represent cell centers, so interpolation is continuous across
    // both active chunk and sparse/empty boundaries.
    const gridX = x / plane.cellSize - 0.5, gridY = y / plane.cellSize - 0.5;
    const x0 = Math.floor(gridX), y0 = Math.floor(gridY);
    const tx = gridX - x0, ty = gridY - y0;
    const a = getCell(plane, x0, y0), b = getCell(plane, x0 + 1, y0);
    const c = getCell(plane, x0, y0 + 1), d = getCell(plane, x0 + 1, y0 + 1);
    return (a * (1 - tx) + b * tx) * (1 - ty) + (c * (1 - tx) + d * tx) * ty;
  }

  function visualProgress(plane, timestamp) {
    if (!plane.previousVisual) return 1;
    return smoothstep(0, 180, timestamp - plane.visualStartedAt);
  }

  function visualCell(plane, x, y, progress) {
    const current = getCell(plane, x, y);
    if (progress === 1) return current;
    const previous = getCell(plane.previousVisual, x, y);
    return previous + (current - previous) * progress;
  }

  function freezeVisual(plane, timestamp) {
    const progress = visualProgress(plane, timestamp);
    if (progress === 1) return { ready: true, background: plane.background, chunks: plane.chunks };
    const background = plane.previousVisual.background +
      (plane.background - plane.previousVisual.background) * progress;
    const chunks = new Map();
    const keys = new Set([...plane.previousVisual.chunks.keys(), ...plane.chunks.keys()]);
    for (const key of keys) {
      const old = plane.previousVisual.chunks.get(key), next = plane.chunks.get(key);
      const values = new Float32Array(CHUNK_CELLS);
      for (let cell = 0; cell < CHUNK_CELLS; cell++) {
        const from = clamp01(plane.previousVisual.background / 255 + (old?.[cell] || 0) / RELATIVE_SCALE);
        const to = clamp01(plane.background / 255 + (next?.[cell] || 0) / RELATIVE_SCALE);
        values[cell] = (from + (to - from) * progress - background / 255) * RELATIVE_SCALE;
      }
      chunks.set(key, values);
    }
    return { ready: true, background, chunks };
  }

  function sampleVisual(x, y, layer = 0, timestamp = now()) {
    const plane = planes[layer];
    if (!plane?.ready || !Number.isFinite(x) || !Number.isFinite(y)) return 0;
    const progress = visualProgress(plane, timestamp);
    if (progress === 1) return sample(x, y, layer);
    const gridX = x / plane.cellSize - .5, gridY = y / plane.cellSize - .5;
    const left = Math.floor(gridX), top = Math.floor(gridY);
    const tx = gridX - left, ty = gridY - top;
    const a = visualCell(plane, left, top, progress), b = visualCell(plane, left + 1, top, progress);
    const c = visualCell(plane, left, top + 1, progress), d = visualCell(plane, left + 1, top + 1, progress);
    return (a + (b - a) * tx) * (1 - ty) + (c + (d - c) * tx) * ty;
  }

  return {
    setScope,
    clear,
    accept,
    sample,
    sampleVisual,
    visualProgress(layer = 0) { return visualProgress(planes[layer] || worldField, now()); },
    background(layer = 0) { return planes[layer]?.background / 255 || 0; },
    isReady(layer = 0) { return planes[layer]?.ready === true; },
    baselinePending(layer = 0) { return planes[layer]?.baselinePending === true; },
    sequence(layer = 0) { return planes[layer]?.sequence ?? null; },
    revision() { return revision; },
    scope() { return { worldId, worldGeneration }; },
    getVisibleChunks(layer = 0) { return planes[layer]?.ready ? planes[layer].chunks : new Map(); },
    cellSize(layer = 0) { return planes[layer]?.cellSize || cellSize; },
  };
}

export function detachmentSmoothstep(low, high, value) {
  return smoothstep(low, high, value);
}

export function detachmentVisualAnchor(field, ownerPosition, ownerRadius, ownerDetachment, plane = 0) {
  return clamp01(ownerDetachment);
}

export function detachmentEntityVisualValue(field, {
  position,
  observerPosition,
  ownerAnchor = 0,
  entityDetachment = 0,
  plane = 0,
  ...options
} = {}) {
  const raw = clamp01(entityDetachment);
  const target = (raw + clamp01(ownerAnchor)) / 2;
  return {
    value: target,
    target,
    concentration: raw, weight: 1,
  };
}

export function detachmentGroundVisualValue(field, {
  position,
  observerPosition,
  ownerAnchor = 0,
  plane = 0,
  ...options
} = {}) {
  const concentration = field?.isReady?.(plane) && position
    ? field.sample(position.x, position.y, plane) : 0;
  const target = (concentration + clamp01(ownerAnchor)) / 2;
  return { value: target, concentration, weight: 1 };
}
