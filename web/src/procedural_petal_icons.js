import { drawProceduralPetal, proceduralPetalKind } from './procedural_petal_renderer.js';
import { PETAL_IDS } from './generated_ids.js';
import { mechaMissileFrameTime } from './mecha_missile_motion.js';
import { sceneRasterBudget } from './raster_budget.js';
import { canAllocateCanvas, releaseCanvas, resizeCanvasSurface, reportCanvasFailure } from './canvas_memory.js';

const images = new Map();
export function proceduralPetalImage(type, rarity, variant = null) {
  if (!proceduralPetalKind(type) || typeof document === 'undefined') return null;
  const key = `${type}:${rarity}:${variant ?? 'card'}`;
  if (images.has(key)) { const cached=images.get(key);images.delete(key);images.set(key,cached);cached.ensureRaster();return cached; }
  const canvas = document.createElement('canvas');
  releaseCanvas(canvas);
  const missileFrame = type === PETAL_IDS.mecha_missile && Number.isInteger(variant)
    ? variant : 0;
  const time = type === PETAL_IDS.mecha_missile ? mechaMissileFrameTime(missileFrame) : 0;
  canvas.drawTexture=(ctx,x,y,width,height)=>{
    ctx.save();ctx.translate(x,y);ctx.scale(width/110,height/110);
    try { drawProceduralPetal(ctx,type,rarity,{pos:{x:55,y:55},radius:27,
      card:true,presentation:variant===null?null:{variant},time}); }
    finally {ctx.restore();}
  };
  canvas.ensureRaster=()=>{
    if(canvas.width===220&&canvas.height===220&&sceneRasterBudget.touch(canvas))return true;
    if(!canAllocateCanvas()||!sceneRasterBudget.store(canvas,220*220*4,()=>releaseCanvas(canvas)))return false;
    sceneRasterBudget.touch(canvas);
    try {
      if(!resizeCanvasSurface(canvas,220,220)) {sceneRasterBudget.remove(canvas);return false;}
      const context=canvas.getContext('2d',{willReadFrequently:true});
      if(!context||context.isContextLost?.())throw new Error('Petal context unavailable');
      canvas.drawTexture(context,0,0,220,220);
      return true;
    } catch {sceneRasterBudget.remove(canvas);reportCanvasFailure();return false;}
  };
  canvas.complete = true;
  canvas.naturalWidth = canvas.naturalHeight = 220;
  if(type===PETAL_IDS.mecha_missile)canvas.petalAnimationFrame=missileFrame;
  canvas.visualState = "ready";
  canvas.ensureRaster();
  images.set(key, canvas);
  while (images.size > 96) images.delete(images.keys().next().value);
  return canvas;
}
