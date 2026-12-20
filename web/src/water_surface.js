// Static map chunks stay valid while waves move in world space.
const colors = {shallow_water:"#64d6d6", water:"#35b6de", deep_water:"#338fd0"};
const legacyEdges = {
  l:"M128 0c0 28.3-13.3 42-1.7 72.1s17.9 71.4-4.4 109c-15 25.2 6.1 45 6.1 74.9",
  tl:"M128 0s-2.83 42.17 5 80c6 29-6 72-44 68-43.5-4.58-56.69-20-89-20",
  tri:"M128 0c0 15-12.81 25.01-9 58 3 26 35.24 54.75 50 61 52 22 73 9 87 9"
};
const closing = {l:"H0V0Z",tl:"V0Z",tri:"V256H0V0Z"};

export function buildWaterTiles(sets) {
  const out = new Map();
  // A walkable leaf can cover only part of the water tile below it.
  out.islands = new Map();
  for (const {ref,tileset} of sets || []) for (const tile of tileset.tiles || []) {
    const props = Object.fromEntries((tile.properties || []).map(p=>[p.name,p.value]));
    const old = /^(water|ocean)_(c|l|tl|tri)_\d+\.svg$/.exec(tile.image?.split("/").pop());
    const type = props.surface ?? (old && (old[1]==="ocean" ? "deep_water" : "water"));
    if (!Object.hasOwn(colors,type) && props.landmark!=="lily") continue;
    const variant = old?.[2];
    let edge = legacyEdges[variant], shape = edge && edge + closing[variant];
    const regions = tile.objectgroup?.objects?.filter(o=>o.name==="surface") || [];
    if (regions.length) {
      // Partial tiles use the same local polygon as the server. Only the
      // shoreline (not the closing grid edges) gets a foam stroke.
      shape = ""; edge = "";
      for (const region of regions) {
        const points = region.polygon;
        if (!points || region.rotation) continue;
        const w = tile.imagewidth || 256, h = tile.imageheight || 256;
        const p = points.map(v=>[(v.x+region.x)*256/w,(v.y+region.y)*256/h]);
        shape += "M"+p.join("L")+"Z";
        p.forEach((a,i)=>{
          const b=p[(i+1)%p.length];
          if (a.some((v,k)=>v===b[k] && (v===0||v===256))) return;
          edge += "M"+a+"L"+b;
        });
      }
      if (!shape) continue;
    }
    if (props.landmark==="lily") {
      if (shape) out.islands.set((ref.firstgid||1)+tile.id,new Path2D("M0 0H256V256H0Z"+shape));
      continue;
    }
    const depth = type==="deep_water" ? 3 : type==="water" ? 2 : 1;
    out.set((ref.firstgid||1)+tile.id, {depth, color:colors[type], shape:shape && new Path2D(shape),
      edge:edge && new Path2D(edge), x:Number(props.current_x)||0, y:Number(props.current_y)||0});
  }
  return out;
}

// Keep both ends of a moving depth contour aligned across tile boundaries.
function depthEdge(ctx, neighbor, side, t, ocean) {
  ctx.save();
  if (side > 0) { ctx.translate(256,0); ctx.scale(-1,1); }
  const offset = 18 + 7*Math.sin(t*1.4);
  const bend = 16*Math.sin(t*1.1);
  ctx.fillStyle = neighbor.color;
  ctx.beginPath();
  ctx.moveTo(0,0); ctx.lineTo(offset,0);
  ctx.bezierCurveTo(offset+bend,72,offset-bend,184,offset,256);
  ctx.lineTo(0,256); ctx.fill();
  if (ocean) {
    const phase = (t*.27)%1;
    const x = offset + 55*(1-phase);
    ctx.globalAlpha = .44*Math.sin(phase*Math.PI);
    ctx.strokeStyle = "#b6f8fa";
    ctx.lineWidth = 5;
    ctx.beginPath(); ctx.moveTo(x,0);
    ctx.bezierCurveTo(x+bend,72,x-bend,184,x,256);
    ctx.stroke();
  }
  ctx.restore();
}

function paint(ctx, tile, t, seed, detail, left, right) {
  if (tile.shape) ctx.clip(tile.shape);
  ctx.fillStyle=tile.color;
  ctx.fillRect(0,0,256,256);
  if (left?.depth < tile.depth) depthEdge(ctx,left,-1,t,!tile.y);
  if (right?.depth < tile.depth) depthEdge(ctx,right,1,t,!tile.y);
  ctx.lineCap="round";
  if (tile.edge) {
    const swell=0.5+0.5*Math.sin(t*1.8);
    ctx.strokeStyle="rgba(210,255,249,.32)";
    ctx.lineWidth=28+22*swell;
    ctx.stroke(tile.edge);
    ctx.strokeStyle="rgba(244,255,249,.88)";
    ctx.lineWidth=6+6*swell;
    ctx.stroke(tile.edge);
  }
  if (!detail) return;
  const glint = Math.max(0,Math.sin(t*2.3+seed*1.7))**8;
  if (glint>.04) {
    const x=40+(seed*31%176), y=35+(seed*43%186), r=glint*12;
    ctx.fillStyle="#edffff";
    ctx.beginPath(); ctx.moveTo(x,y-r);
    ctx.quadraticCurveTo(x,y,x+r,y); ctx.quadraticCurveTo(x,y,x,y+r);
    ctx.quadraticCurveTo(x,y,x-r,y); ctx.quadraticCurveTo(x,y,x,y-r); ctx.fill();
  }
  const flow = Math.hypot(tile.x,tile.y);
  ctx.translate(128,128);
  if (flow) ctx.rotate(Math.atan2(tile.y,tile.x));
  for (let i=0;i<10;i++) {
    const hash=Math.imul(seed+i*379,0x9e3779b1)>>>0;
    const age=(t*(flow ? .31 : .21)+(hash&65535)/65536)%1;
    const pulse=Math.sin(age*Math.PI);
    const x=((hash>>>16)%148)-74+(age-.5)*(flow?88:31);
    const y=((hash>>>8)%214)-107+Math.sin(t*1.4+i)*3;
    const len=(10+(hash%18))*pulse;
    ctx.globalAlpha=pulse*(i%3===0 ? .28 : .62);
    ctx.strokeStyle=i%3===0?"#177fb6":"#d9ffff";
    ctx.lineWidth=i%3===0?7:4;
    ctx.beginPath();
    ctx.moveTo(x-len,y);
    ctx.quadraticCurveTo(x,y+4*Math.sin(i+t),x+len,y);
    ctx.stroke();
    if(i%4===1) {
      ctx.beginPath();ctx.moveTo(x+4,y+10);ctx.lineTo(x+4+len*.65,y+10);ctx.stroke();
    }
  }
}

export function drawWater(ctx,map,origin,scale,width,height,now,owner) {
  const w=map.tileWidth*scale,h=map.tileHeight*scale;
  if (!(w>=8 && h>=8) || !map.waterTiles?.size) return;
  const x1=Math.min(map.width,Math.ceil((width-origin.x)/w));
  const y1=Math.min(map.height,Math.ceil((height-origin.y)/h));
  const x0=Math.max(0,Math.floor(-origin.x/w)),y0=Math.max(0,Math.floor(-origin.y/h));
  const ripples=[];
  let wet=false;
  const point=owner && ctx.getTransform().transformPoint({
    x:origin.x+owner.x*scale, y:origin.y+owner.y*scale
  });
  for(let y=y0;y<y1;y++) for(let x=x0;x<x1;x++) {
    let exposed, bottom=-1, top=-1;
    for(let i=map.renderLayers.length-1;i>=0;i--) {
      const l=map.renderLayers[i];
      if(l.visible===false||l.opacity===0||x>=l.width||y>=l.height) continue;
      const raw=l.tiles[y*l.width+x]>>>0;
      if(!raw) continue;
      const island=map.waterTiles.islands?.get(raw&0x0fffffff);
      if(island && !(raw&0xe0000000)) { exposed=island; continue; }
      const tile=map.waterTiles.get(raw&0x0fffffff);
      if(!tile || l.opacity<1) break;
      // A river bend may cross both banks of a shallow strip in one cell.
      // Paint from the shallow layer up, stopping at the first opaque tile.
      if(top<0) top=i;
      bottom=i;
      if(!tile.shape) break;
    }
    if(bottom<0) continue;
    for(let i=bottom;i<=top;i++) {
      const l=map.renderLayers[i];
      if(l.visible===false||l.opacity===0||x>=l.width||y>=l.height) continue;
      const raw=l.tiles[y*l.width+x]>>>0;
      if(!raw) continue;
      const tile=map.waterTiles.get(raw&0x0fffffff);
      if(!tile) continue;
      ctx.save();
      ctx.translate(origin.x+(x+.5)*w,origin.y+(y+.5)*h);
      if (exposed) {
        const base=ctx.getTransform();
        ctx.scale(w/256,h/256);
        ctx.translate(-128,-128);
        ctx.clip(exposed,"evenodd");
        ctx.setTransform(base);
      }
      ctx.scale((raw&0x80000000?-w:w)/256,(raw&0x40000000?-h:h)/256);
      if(raw&0x20000000)ctx.transform(0,1,1,0,0,0);
      ctx.translate(-128,-128);
      ctx.beginPath();ctx.rect(0,0,256,256);ctx.clip();
      const at=y*l.width+x;
      const left=x>0 && map.waterTiles.get(l.tiles[at-1]&0x0fffffff);
      const right=x+1<l.width && map.waterTiles.get(l.tiles[at+1]&0x0fffffff);
      const flip=raw&0x80000000;
      if (owner) {
        const dx=owner.x/map.tileWidth-x, dy=owner.y/map.tileHeight-y;
        const reach=owner.radius*3/Math.min(map.tileWidth,map.tileHeight);
        if (dx>=-reach && dx<1+reach && dy>=-reach && dy<1+reach) {
          ripples.push({x,y,raw,tile,exposed});
          if (dx>=0 && dx<1 && dy>=0 && dy<1)
            wet ||= (!exposed || ctx.isPointInPath(exposed,point.x,point.y,"evenodd")) &&
              (!tile.shape || ctx.isPointInPath(tile.shape,point.x,point.y));
        }
      }
      paint(ctx,tile,now*.001,x*73+y*173,w>=40,flip?right:left,flip?left:right);
      ctx.restore();
    }
  }
  if (!wet) return;
  for (const {x,y,raw,tile,exposed} of ripples) {
    ctx.save();
    const transform=ctx.getTransform();
    ctx.translate(origin.x+(x+.5)*w,origin.y+(y+.5)*h);
    ctx.scale((raw&0x80000000?-w:w)/256,(raw&0x40000000?-h:h)/256);
    if(raw&0x20000000)ctx.transform(0,1,1,0,0,0);
    ctx.translate(-128,-128);
    ctx.beginPath(); ctx.rect(0,0,256,256); ctx.clip();
    if(exposed) ctx.clip(exposed,"evenodd");
    if(tile.shape) ctx.clip(tile.shape);
    ctx.setTransform(transform);
    for(let i=0;i<2;i++) {
      const age=(now/1350+.5*i)%1;
      const r=owner.radius*scale*(1.04+1.8*age);
      ctx.globalAlpha=.65*(1-age);
      ctx.strokeStyle="#efffff";
      ctx.lineWidth=Math.max(1,owner.radius*scale*.10);
      ctx.beginPath();
      ctx.ellipse(origin.x+owner.x*scale,origin.y+owner.y*scale,r,r*.86,0,0,Math.PI*2);
      ctx.stroke();
    }
    ctx.restore();
  }
}
