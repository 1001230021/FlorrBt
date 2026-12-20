// 房间配置的地图选点：把目标地图按小地图样式渲成缩略图，点击换算成地图像素坐标。
// 与游戏内小地图共用 loadMapResource + rasterizeMinimapTerrain，只读，不修改世界状态。
import { clientRuntimeConfig } from '../../client_config.js';
import { loadMapResource } from '../../map_resources.js';
import { rasterizeMinimapTerrain } from '../../minimap_raster.js';
import { setAnimatedVisibility } from '../../ui_motion.js';

// 与 map_renderer.js 的 parseMinimapTileDefinition 同构：只解析贴图文件名，不读取像素。
function parseTileDefinition(source) {
  const normalized = String(source || '').replaceAll('\\', '/').toLowerCase();
  const filename = normalized.slice(normalized.lastIndexOf('/') + 1);
  const extensionMatch = filename.match(/\.([^.]+)$/);
  const extension = extensionMatch?.[1] || '';
  const basename = filename.replace(/\.[^.]+$/, '');
  const parts = basename.split('_');
  const hasVariant = /^\d+$/.test(parts.at(-1) || '');
  const variant = hasVariant ? Number(parts.pop()) : null;
  const shape = parts.length > 1 ? parts.pop() : '';
  return { material: parts.join('_'), shape, variant, extension };
}

function colorBytes(color) {
  const rgb = Number.parseInt(String(color || '#000000').slice(1), 16);
  return { r: (rgb >>> 16) & 255, g: (rgb >>> 8) & 255, b: rgb & 255 };
}

export function createRoomConfigMapPicker() {
  const root = document.createElement('div');
  root.className = 'room-config-map-picker hidden';
  root.dataset.uiMotion = 'center';
  root.setAttribute('role', 'dialog');
  root.setAttribute('aria-label', '选择坐标');
  root.innerHTML = `
    <div class="room-config-map-frame">
      <div class="panel-title">
        <span>选择坐标</span>
        <button class="panel-close" type="button" aria-label="关闭">×</button>
      </div>
      <div class="room-config-map-status" role="status"></div>
      <div class="room-config-map-stage">
        <canvas class="room-config-map-canvas"></canvas>
        <span class="room-config-map-marker hidden" aria-hidden="true"></span>
      </div>
      <div class="room-config-map-footer">
        <span class="room-config-map-value"></span>
        <button class="room-config-map-confirm" type="button">确定</button>
      </div>
    </div>`;
  document.body.appendChild(root);

  const status = root.querySelector('.room-config-map-status');
  const stage = root.querySelector('.room-config-map-stage');
  const canvas = root.querySelector('.room-config-map-canvas');
  const marker = root.querySelector('.room-config-map-marker');
  const valueLabel = root.querySelector('.room-config-map-value');
  const confirm = root.querySelector('.room-config-map-confirm');
  const context = canvas.getContext('2d');
  const cache = new Map();
  let current = null; // {mapPixelWidth, mapPixelHeight, picked:{x,y}}
  let resolveOpen = null;
  let epoch = 0;

  function setStatus(text, error = false) {
    status.textContent = text || '';
    status.classList.toggle('error', !!error);
  }

  function close(result) {
    ++epoch;
    setAnimatedVisibility(root, false);
    marker.classList.add('hidden');
    const resolve = resolveOpen;
    resolveOpen = null;
    current = null;
    resolve?.(result);
  }

  root.querySelector('.panel-close').addEventListener('click', () => close(null));
  confirm.addEventListener('click', () => {
    if (!current?.picked) return;
    close({ x: current.picked.x, y: current.picked.y });
  });

  function render(resource) {
    const tmj = resource.inputMap || {};
    const widthTiles = Number(tmj.width || resource.layers?.[0]?.width || 0);
    const heightTiles = Number(tmj.height || resource.layers?.[0]?.height || 0);
    const tileWidth = Number(tmj.tilewidth || 512);
    const tileHeight = Number(tmj.tileheight || 512);
    if (!widthTiles || !heightTiles) throw new Error('地图尺寸无效');

    // 与游戏内小地图同一套分级；限制像素总量，避免大图一次性占用过多内存。
    let subdivisions = Math.max(1, Math.min(4, Math.floor(clientRuntimeConfig.minimapTileSubdivisions) || 1));
    while (subdivisions > 1 && widthTiles * subdivisions * heightTiles * subdivisions > 2_000_000) subdivisions--;
    const columns = widthTiles * subdivisions;
    const rows = heightTiles * subdivisions;

    const definitions = new Map();
    for (const [gid, source] of resource.tileSources || []) definitions.set(gid, parseTileDefinition(source));
    const mapLike = { layers: resource.layers || [], minimapTileDefinitions: definitions };

    const pixels = context.createImageData(columns, rows);
    const background = colorBytes(clientRuntimeConfig.minimapBackgroundColor);
    for (let offset = 0; offset < pixels.data.length; offset += 4) {
      pixels.data[offset] = background.r;
      pixels.data[offset + 1] = background.g;
      pixels.data[offset + 2] = background.b;
      pixels.data[offset + 3] = 255;
    }
    // 生成器按批让出；这里一次性跑完，缩略图规模已被像素上限约束。
    const iterator = rasterizeMinimapTerrain(pixels.data, columns, rows, mapLike, { subdivisions });
    while (!iterator.next().done) { /* 同步耗尽 */ }
    return { mapPixelWidth: widthTiles * tileWidth, mapPixelHeight: heightTiles * tileHeight, pixels };
  }

  async function prepare(mapPath) {
    if (cache.has(mapPath)) return cache.get(mapPath);
    const resource = await loadMapResource(mapPath);
    const prepared = render(resource);
    cache.set(mapPath, prepared);
    if (cache.size > 3) cache.delete(cache.keys().next().value);
    return prepared;
  }

  function moveMarker(x, y) {
    if (!current) return;
    current.picked = {
      x: Math.min(Math.max(x, 0), current.mapPixelWidth),
      y: Math.min(Math.max(y, 0), current.mapPixelHeight),
    };
    const rect = canvas.getBoundingClientRect();
    const stageRect = stage.getBoundingClientRect();
    if (!rect.width || !rect.height) return;
    const u = current.picked.x / current.mapPixelWidth;
    const v = current.picked.y / current.mapPixelHeight;
    marker.style.left = `${rect.left - stageRect.left + u * rect.width}px`;
    marker.style.top = `${rect.top - stageRect.top + v * rect.height}px`;
    marker.classList.remove('hidden');
    valueLabel.textContent = `X ${Math.round(current.picked.x)} · Y ${Math.round(current.picked.y)}`;
    confirm.disabled = false;
  }

  canvas.addEventListener('click', event => {
    if (!current) return;
    const rect = canvas.getBoundingClientRect();
    if (!rect.width || !rect.height) return;
    const u = (event.clientX - rect.left) / rect.width;
    const v = (event.clientY - rect.top) / rect.height;
    moveMarker(u * current.mapPixelWidth, v * current.mapPixelHeight);
  });

  async function open({ mapPath, x = 0, y = 0 } = {}) {
    if (!mapPath) return null;
    // 重复打开时先结束上一次等待，避免悬空 Promise。
    if (resolveOpen) close(null);
    const requestEpoch = ++epoch;
    setAnimatedVisibility(root, true);
    marker.classList.add('hidden');
    confirm.disabled = true;
    valueLabel.textContent = '';
    setStatus('加载地图…');
    try {
      const prepared = await prepare(mapPath);
      // 加载期间被关闭：不要再回到“等待点击”状态。
      if (requestEpoch !== epoch) return null;
      current = { ...prepared, picked: null };
      canvas.width = prepared.pixels.width;
      canvas.height = prepared.pixels.height;
      context.putImageData(prepared.pixels, 0, 0);
      setStatus('点击缩略图选择坐标');
      // 已有坐标时先标出当前位置。
      if (Number.isFinite(x) && Number.isFinite(y) && (x > 0 || y > 0)) moveMarker(Number(x), Number(y));
    } catch (error) {
      if (requestEpoch !== epoch) return null;
      current = null;
      setStatus(`地图加载失败：${error?.message || error}`, true);
      return null;
    }
    return new Promise(resolve => { resolveOpen = resolve; });
  }

  return { open, close: () => close(null), isOpen: () => root.getAttribute('aria-hidden') === 'false', element: root };
}
