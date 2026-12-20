import { PETAL_IDS } from './generated_ids.js';
import { petalVisualSizeScale } from './petal_asset_catalog.js';
import { loadVisualImage } from './visual_assets.js';
import { createMenuPetalField } from './menu_petal_motion.js';
import { sceneRasterBudget } from './raster_budget.js';
import { createCanvasSurface } from './canvas_memory.js';
import { drawRasterImage } from './map_raster_geometry.js';
import { renderProfile } from './render_profile.js';

// 菜单装饰复用草地和花瓣素材，只由现有渲染循环驱动，不创建游戏实体。
export function createMenuBackdrop({ getPetalImage, isEnabled = () => true }) {
  const icons = new Map();
  const field = createMenuPetalField();
  let ground = null, pattern = null, patternScale = 0, previous = 0;
  const groundBudgetKey={};

  function grass(context, scale) {
    ground ??= [0, 1, 2, 3].map(index => loadVisualImage(`/data/tiles/grass_c_${index}.svg`));
    if (!pattern && ground.every(image => image.visualState === 'ready')) {
      const side = renderProfile.mobile ? 512 : 1024;
      if(!sceneRasterBudget.makeRoom(side*side*4))return null;
      const tile = createCanvasSurface(side, side);
      if (!tile) return null;
      const drawing = tile.getContext('2d');
      if (!drawing) return null;
      ground.forEach((image, index) => drawRasterImage(drawing,image, (index % 2) * side/2, Math.floor(index / 2) * side/2, side/2, side/2));
      if(!sceneRasterBudget.store(groundBudgetKey,side*side*4,()=>{tile.width=tile.height=0;pattern=null;patternScale=0;})){tile.width=tile.height=0;return null;}
      pattern = context.createPattern(tile, 'repeat');
    }
    if(pattern)sceneRasterBudget.touch(groundBudgetKey);
    if (pattern && patternScale !== scale) {
      pattern.setTransform(new DOMMatrix().scale(scale * (renderProfile.mobile ? 2 : 1))); patternScale = scale;
    }
    return pattern;
  }

  function icon(type, rarity) {
    const key = `${type}:${rarity}`;
    if (!icons.has(key)) icons.set(key, { image: getPetalImage(type, rarity), raster: null });
    const entry = icons.get(key);
    if (!entry.raster && entry.image?.visualState === 'ready') {
      if(!sceneRasterBudget.makeRoom(192*192*4))return null;
      const raster = createCanvasSurface(192, 192);
      if (!raster) return null;
      const drawing = raster.getContext('2d');
      if (!drawing) return null;
      drawRasterImage(drawing,entry.image, 0, 0, 192, 192);
      if(!sceneRasterBudget.store(entry,192*192*4,()=>{raster.width=raster.height=0;entry.raster=null;})){raster.width=raster.height=0;return null;}
      entry.raster = raster;
    }
    if(entry.raster)sceneRasterBudget.touch(entry);
    return entry.raster;
  }

  return {
    setInventory(items) {
      field.setInventory(items);
      if (!field.particles.length) {for(const entry of icons.values())sceneRasterBudget.remove(entry);icons.clear();}
    },
    draw(context, { width, height, dpr, scale, now }) {
      sceneRasterBudget.beginFrame(now);
      const dt = previous ? Math.min(.1, Math.max(0, (now - previous) / 1000)) : 0;
      previous = now;
      field.step(dt, { width, height, scale, enabled: isEnabled() });
      context.save();
      context.setTransform(dpr, 0, 0, dpr, 0, 0);
      context.globalAlpha = 1; context.globalCompositeOperation = 'source-over'; context.filter = 'none';
      context.fillStyle = grass(context, scale) || '#1ea761';
      context.fillRect(0, 0, width, height);
      context.fillStyle = 'rgba(0, 0, 0, .035)'; context.fillRect(0, 0, width, height);
      const liveKeys = new Set();
      for (const petal of field.particles) {
        liveKeys.add(`${petal.petalType}:${petal.rarity}`);
        const image = icon(petal.petalType, petal.rarity);
        if (!image) continue;
        const size = petal.size * scale * petalVisualSizeScale(petal.petalType) *
          ([PETAL_IDS.plank, PETAL_IDS.bone].includes(petal.petalType) ? .65 : 1);
        context.save(); context.translate(petal.x, petal.y); context.rotate(petal.angle);
        context.globalAlpha = petal.alpha;
        context.drawImage(image, -size / 2, -size / 2, size, size); context.restore();
      }
      for (const key of icons.keys()) if (!liveKeys.has(key)) {sceneRasterBudget.remove(icons.get(key));icons.delete(key);}
      context.restore();
    },
  };
}
