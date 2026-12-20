import { drawings, geometry, textureKeys } from './reference_texture_data.js';
import { sceneRasterBudget } from './raster_budget.js';
import { canAllocateCanvas, createCanvasSurface, releaseCanvas, reportCanvasFailure, resizeCanvasSurface } from './canvas_memory.js';
import { renderProfile } from './render_profile.js';

// The paths are offline-authored Canvas geometry. Building a texture touches only the
// selected drawing, and the very same layers can be replayed into a larger atlas slot.
const identity = Object.freeze([1, 0, 0, 1, 0, 0]);
const defaults = { id:'', fill:'#000', stroke:'none', lineWidth:1, lineCap:'butt', lineJoin:'miter',
  miterLimit:4, opacity:1, fillOpacity:1, strokeOpacity:1, rule:'nonzero', transform:identity,
  ownTransform:identity, groups:Object.freeze([]), clips:Object.freeze([]), data:Object.freeze({}) };
const references = new Map();
const paths = new Map();
const clipPaths = new WeakMap();
const surfaces = new Map();

function artworkKey(src) {
  if (!src) return '';
  const path = String(src).split(/[?#]/, 1)[0].replaceAll('\\', '/');
  let decoded;
  try { decoded = decodeURIComponent(path); } catch { return ''; }
  return decoded.match(/(?:^|\/)((?:assets|data\/(?:tiles|decor))\/[^?#]+)$/)?.[1] || '';
}

export function getReferenceTexture(src) {
  const key = artworkKey(src);
  if (!Object.hasOwn(textureKeys, key)) return null;
  const index = textureKeys[key];
  if (references.has(index)) return references.get(index);
  const art = drawings[index];
  const ref = {
    ...art, width:art.size?.[0] ?? art.viewBox[2], height:art.size?.[1] ?? art.viewBox[3],
    layers:art.layers.map(layer => ({...defaults, ...layer, d:geometry[layer.d]})),
    clips:Object.fromEntries(Object.entries(art.clips || {}).map(([id, shapes]) =>
      [id, shapes.map(shape => ({...shape, d:geometry[shape.d]}))])),
  };
  references.set(index, ref);
  return ref;
}

function paintPath(d) {
  if (!paths.has(d)) paths.set(d, new Path2D(d));
  return paths.get(d);
}

function getClip(ref, clip) {
  if (clipPaths.has(clip)) return clipPaths.get(clip);
  const joined = new Path2D(), transform = new DOMMatrix(clip.transform);
  for (const shape of ref.clips[clip.id] || [])
    joined.addPath(paintPath(shape.d), transform.multiply(new DOMMatrix(shape.transform)));
  clipPaths.set(clip, joined);
  return joined;
}

function paintColor(value, palette, layer) {
  if (!palette) return value;
  return (typeof palette === 'function' ? palette(value,layer) : palette[value] ?? palette[value.toLowerCase()]) || value;
}

function paint(ctx, layer, d, ref, value, opacity, stroke, palette) {
  if (value === 'none' || !value || opacity <= 0) return;
  ctx.save();
  ctx.globalAlpha *= opacity;
  const id=value.match(/^url\(["']?#([^"')]+)["']?\)$/)?.[1];
  const gradient = id && ref.gradients?.[id];
  let outline = d !== undefined && paintPath(d);
  let color;
  if (gradient) {
    const m = new DOMMatrix(gradient.transform ?? identity);
    // Paint in gradient space (elliptical gradients may use a nonuniform transform).
    // Current reference artwork uses user-space gradients; object-bounds gradients are
    // normalized here as well for newly authored shapes.
    const b=layer.bounds;
    const gm=gradient.relative ? new DOMMatrix().translate(b[0],b[1]).scale(b[2],b[3]).multiply(m) : m;
    if (!gm.isIdentity && outline) {
      const adjusted=new Path2D(); adjusted.addPath(outline,gm.inverse()); outline=adjusted;
      ctx.transform(gm.a,gm.b,gm.c,gm.d,gm.e,gm.f);
    }
    color=ctx.createRadialGradient(gradient.fx,gradient.fy,0,gradient.x,gradient.y,gradient.r);
    for (const [offset,stop,alpha] of gradient.stops) {
      const rgb=paintColor(stop,palette,layer);
      const hex=rgb.match(/^#([0-9a-f]{6})$/i);
      color.addColorStop(offset,alpha===1 ? rgb : hex ?
        rgb+Math.round(alpha*255).toString(16).padStart(2,'0') : `color-mix(in srgb,${rgb} ${alpha*100}%,transparent)`);
    }
  } else color=paintColor(value,palette,layer);
  if (stroke) ctx.strokeStyle=color; else ctx.fillStyle=color;
  if (layer.kind==='text') {
    ctx.font=layer.font; ctx.textAlign=layer.align;
    if (stroke) ctx.strokeText(layer.text,layer.x,layer.y); else ctx.fillText(layer.text,layer.x,layer.y);
  } else if (stroke) ctx.stroke(outline);
  else ctx.fill(outline,layer.rule);
  ctx.restore();
}

function drawLayer(ctx, ref, layer, options) {
  ctx.save();
  options.transformLayer?.(ctx,layer);
  for (const clip of layer.clips) {
    if (options.ignoreCardClip && ref.cardClips?.includes(clip.id)) continue;
    ctx.clip(getClip(ref,clip),ref.clips[clip.id]?.[0]?.rule || 'nonzero');
  }
  if (layer.transform !== identity) ctx.transform(...layer.transform);
  ctx.globalAlpha *= layer.opacity;
  if (layer.stroke !== 'none') {
    ctx.lineWidth=layer.lineWidth; ctx.lineJoin=layer.lineJoin;
    ctx.lineCap=layer.lineCap; ctx.miterLimit=layer.miterLimit;
  }
  const d=options.pathOverride?.(layer) ?? layer.d;
  if (layer.strokeFirst) paint(ctx,layer,d,ref,layer.stroke,layer.strokeOpacity,true,options.palette);
  paint(ctx,layer,d,ref,layer.fill,layer.fillOpacity,false,options.palette);
  if (!layer.strokeFirst) paint(ctx,layer,d,ref,layer.stroke,layer.strokeOpacity,true,options.palette);
  ctx.restore();
}

function paintDrawing(ctx, ref, x, y, width, height, options) {
  if (!(width>0 && height>0)) return;
  const [left,top,w,h]=options.viewBox ?? ref.viewBox;
  if (!(w>0 && h>0)) return;
  ctx.save();
  // drawImage preserves the caller's current path. Keep that contract on vector replay.
  try {
  const viewport=new Path2D(); viewport.rect(x,y,width,height); ctx.clip(viewport);
  const scale=Math.min(width/w,height/h);
  ctx.translate(x+(width-w*scale)/2,y+(height-h*scale)/2); ctx.scale(scale,scale); ctx.translate(-left,-top);
  for(let i=0; i<ref.layers.length; i++) {
    const layer=ref.layers[i];
    const blurred=layer.groups.find(g=>g.blur);
    const isolated=!blurred && layer.opacity<1 && layer.stroke!=='none' && layer.fill!=='none';
    if (!blurred && !isolated) {
      if (!options.filter || options.filter(layer)) drawLayer(ctx,ref,layer,options);
      continue;
    }
    if (isolated && options.filter && !options.filter(layer)) continue;
    // Composite and blur the whole glow before clipping to the mushroom cap. A local
    // surface avoids applying the blur to the underlying stem/body or to the whole scene.
    const m=ctx.getTransform(), density=Math.max(.1,Math.min(8,Math.max(Math.hypot(m.a,m.b),Math.hypot(m.c,m.d)),2048/Math.max(w,h)));
    const width = Math.max(1, Math.ceil(w*density)), height = Math.max(1, Math.ceil(h*density));
    const bytes = width * height * 4;
    const surface = sceneRasterBudget.makeRoom(bytes) && createCanvasSurface(width, height, {software:true});
    if (!surface) {
      // Keep the underlying artwork visible when an optional isolation surface
      // cannot be allocated. Blur can resume when memory becomes available.
      if (!options.filter || options.filter(layer)) drawLayer(ctx,ref,layer,options);
      continue;
    }
    if (!sceneRasterBudget.store(surface, bytes, () => releaseCanvas(surface))) { releaseCanvas(surface); continue; }
    sceneRasterBudget.touch(surface);
    const local=surface.getContext('2d');
    try {
    local.scale(density,density); local.translate(-left,-top);
    let j=i;
    if (isolated) { drawLayer(local,ref,{...layer,opacity:1,clips:[]},options); j++; }
    else while(j<ref.layers.length && ref.layers[j].groups.some(g=>g.id===blurred.id && g.blur)) {
        const item=ref.layers[j++];
        if (!options.filter || options.filter(item)) drawLayer(local,ref,{...item,clips:[]},options);
      }
    ctx.save();
    for (const clip of layer.clips) if (!(options.ignoreCardClip && ref.cardClips?.includes(clip.id))) ctx.clip(getClip(ref,clip));
    if (isolated) ctx.globalAlpha*=layer.opacity;
    else ctx.filter=`blur(${blurred.blur*Math.max(Math.hypot(m.a,m.b),Math.hypot(m.c,m.d))}px)`;
    ctx.drawImage(surface,left,top,surface.width/density,surface.height/density);
    ctx.restore(); i=j-1;
    } finally { sceneRasterBudget.remove(surface); }
  }
  } finally {ctx.restore();}
}

export function drawReferenceTexture(ctx, src, x,y,width,height,options={}) {
  const ref=getReferenceTexture(src);
  if (!ref) return false;
  paintDrawing(ctx,ref,x,y,width,height,options);
  return true;
}

export function createReferenceTexture(src, options={}) {
  const key=artworkKey(src), ref=getReferenceTexture(key);
  if (!ref) return null;
  const box=options.viewBox;
  const aspectW=box?.[2] ?? ref.width, aspectH=box?.[3] ?? ref.height;
  const sourceScale = options.width || options.height ? 1 : Math.min(1, renderProfile.sourceTextureSize / Math.max(aspectW, aspectH));
  const width=Math.max(1, Math.round(options.width ?? (options.height ? options.height*aspectW/aspectH : aspectW*sourceScale)));
  const height=Math.max(1, Math.round(options.height ?? width*aspectH/aspectW));
  const cacheable=options.cacheKey!=null || (!options.filter && !options.palette && !options.transformLayer && !options.pathOverride);
  const cacheKey=cacheable && JSON.stringify([key,width,height,box,!!options.ignoreCardClip,options.cacheKey]);
  if (cacheable && surfaces.has(cacheKey)) {
    const cached = surfaces.get(cacheKey);
    cached.ensureRaster();
    return cached;
  }
  const surface=typeof document!=='undefined' ? document.createElement('canvas') : new OffscreenCanvas(0,0);
  releaseCanvas(surface);
  surface.complete=true; surface.naturalWidth=width; surface.naturalHeight=height; surface.visualState='ready';
  surface.visualReady=Promise.resolve(true); surface.referenceSource=key;
  // Match drawImage(surface, x, y, w, h), including independent X/Y scaling in
  // sprite cache buckets. Fit the drawing's viewBox to its intrinsic size only once.
  surface.drawTexture=(ctx,x,y,w,h) => {
    if (!(w>0 && h>0)) return;
    ctx.save(); ctx.translate(x,y); ctx.scale(w/width,h/height);
    try {paintDrawing(ctx,ref,0,0,width,height,options);}
    finally {ctx.restore();}
  };
  surface.ensureRaster = () => {
    if (surface.width === width && surface.height === height && sceneRasterBudget.touch(surface)) return true;
    if (!canAllocateCanvas()) return false;
    const bytes = width * height * 4;
    if (!sceneRasterBudget.store(surface, bytes, () => releaseCanvas(surface))) return false;
    sceneRasterBudget.touch(surface);
    try {
      if (!resizeCanvasSurface(surface, width, height)) { sceneRasterBudget.remove(surface); return false; }
      const context = surface.getContext('2d', {willReadFrequently:Math.min(width,height)>=4});
      if (!context || context.isContextLost?.()) throw new Error('Reference texture context unavailable');
      surface.drawTexture(context,0,0,width,height);
      return surface.width === width && surface.height === height && !context.isContextLost?.();
    } catch {
      sceneRasterBudget.remove(surface);
      reportCanvasFailure();
      return false;
    }
  };
  surface.addEventListener?.('contextlost', event => {
    event.preventDefault(); sceneRasterBudget.remove(surface); reportCanvasFailure();
  });
  surface.ensureRaster();
  if (cacheable) surfaces.set(cacheKey,surface);
  return surface;
}
