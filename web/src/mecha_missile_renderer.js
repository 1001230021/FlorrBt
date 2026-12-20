import { createReferenceTexture } from './reference_textures.js';
import { drawRasterImage } from './map_raster_geometry.js';
import { petalArtMetrics } from './petal_art_geometry.js';
import { PETAL_NATIVE_BOXES } from './native_petal_geometry.js';
import { PETAL_WORLD_CANVAS_SCALE } from './petal_geometry.js';
import { MECHA_MISSILE_THRUST_HZ, MECHA_MISSILE_FRAME_COUNT,
  mechaMissileFrame, mechaMissileThrust } from './mecha_missile_motion.js';
export { MECHA_MISSILE_THRUST_HZ, MECHA_MISSILE_FRAME_COUNT, mechaMissileFrame, mechaMissileThrust };

const asset = './assets/petals/missile_guided.svg';
// Flame attachment in rendered SVG coordinates. The native path transform adds
// (+10.764,+25.45) before painting, so the pivot is expressed after that matrix.
export const MECHA_MISSILE_SOURCE_ANGLE = Math.atan2(58.436-(31.104+43.454)/2,61.792-(57.824+38.591)/2);
export const MECHA_MISSILE_FLAME_ANCHOR = Object.freeze([57.7365,60.8055]);
export const MECHA_MISSILE_ANCHOR = Object.freeze([...petalArtMetrics(asset,'body').centroid]);
const nativeSide = PETAL_NATIVE_BOXES.missile_guided[2];
const frames=new Map();

// One absolute render clock, no per-slot timers or frame-rate accumulation.
// Sharing these immutable frames also bounds DOM URL/raster-cache growth.
export function mechaMissileImage(time = 0) {
  const frame=mechaMissileFrame(time);
  if(frames.has(frame))return frames.get(frame);
  const thrust=mechaMissileThrust(frame),[x,y]=MECHA_MISSILE_FLAME_ANCHOR;
  const image=createReferenceTexture(asset,{width:220,viewBox:[0,0,110,110],
    filter:layer=>!layer.isLabel&&layer.cleanPathIndex<6,cacheKey:`mecha-missile-thrust:${frame}`,
    transformLayer(ctx,layer){
      // Preserve the exact native red/yellow plume paths; only stretch those two
      // layers around their attachment edge. The gray missile body never moves.
      if(layer.cleanPathIndex>=2)return;
      ctx.translate(x,y);ctx.rotate(MECHA_MISSILE_SOURCE_ANGLE);
      ctx.scale(thrust.length,thrust.width);ctx.rotate(-MECHA_MISSILE_SOURCE_ANGLE);
      ctx.translate(-x,-y);
    }});
  if(image){image.petalAnimationFrame=frame;frames.set(frame,image);}
  return image;
}
export function drawMechaMissile(ctx, {pos={x:0,y:0},radius=0,angle=0,time=0,card=false,normalizedRadius=false}={}) {
  if (!(radius>0)) return false;
  const texture=mechaMissileImage(time);if(!texture)return false;
  const scale=card ? radius/27 : normalizedRadius ? radius*2/nativeSide : radius*PETAL_WORLD_CANVAS_SCALE/110;
  const [cx,cy]=MECHA_MISSILE_ANCHOR;
  ctx.save();ctx.translate(pos.x,pos.y);
  ctx.rotate(angle);ctx.scale(scale,scale);ctx.translate(-cx,-cy);
  drawRasterImage(ctx,texture,0,0,110,110);ctx.restore();return true;
}
