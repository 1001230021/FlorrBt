import { MOB_IDS } from './generated_ids.js';

const key = (id, generation) => `${id}:${generation}`;
const position = entity => entity.renderPos || entity.snapshot.pos;

export function isLeechBodySnapshot(snap) {
  return snap?.entityType===MOB_IDS.leech && (!!snap.segment?.index || ((snap.flags>>4)&7)>0);
}
export function leechHeadFacing(head,chain,aimAngle=null) {
  // 头部独立转向，第二节仅提供旧快照缺失朝向时的回退。
  if(Number.isFinite(aimAngle))return aimAngle;
  if(Number.isFinite(head.renderAngle))return head.renderAngle;
  if(Number.isFinite(head.snapshot.angle))return head.snapshot.angle;
  const next=chain?.members[chain.members.indexOf(head)+1];
  if(next){const a=position(head),b=position(next),x=a.x-b.x,y=a.y-b.y;
    if(x*x+y*y>1e-8)return Math.atan2(y,x);}
  return 0;
}

// 按服务器的根实体代数和体节序号连接，不能用距离猜测归属或跨过缺失的中段。
export function prepareLeechChains(entities, visible) {
  const groups = new Map(), result = new WeakMap(), shown = new Set(visible);
  for (const entity of entities.values()) {
    const snap = entity.snapshot;
    if (snap?.entityType !== MOB_IDS.leech) continue;
    const segment = snap.segment;
    if (!segment && ((snap.flags >> 4) & 7)) continue;
    const id = segment ? key(segment.rootId, segment.rootGeneration) : key(snap.entityId, snap.entityGeneration);
    if (!groups.has(id)) groups.set(id, []);
    groups.get(id).push({entity, index:segment?.index || 0});
  }
  for (const members of groups.values()) {
    members.sort((a,b)=>a.index-b.index);
    let run=[];
    const finish = () => {
      const representative = [...run].reverse().find(item=>shown.has(item.entity))?.entity;
      if (representative) {
        const chain={members:run.map(item=>item.entity),representative};
        chain.detached = chain.members.some(member => member.snapshot.pallid?.detachment > 0);
        if (chain.detached) {
          const halves = leechBodyCurve(chain.members.map(position)).map(splitBodyCurve);
          chain.localCurves = new Map(chain.members.map((member, index) => [member,
            [halves[index - 1]?.[1], halves[index]?.[0]].filter(Boolean)]));
        }
        for (const item of run) result.set(item.entity,chain);
      }
      run=[];
    };
    for (const item of members) {
      if (run.length && item.index !== run.at(-1).index+1) finish();
      run.push(item);
    }
    finish();
  }
  return result;
}

export function leechBodyCurve(points) {
  return points.slice(1).map((b,i)=>{
    const a=points[i],before=points[Math.max(0,i-1)],after=points[Math.min(points.length-1,i+2)];
    const tangent = (from,to,distance) => {
      const x=to.x-from.x,y=to.y-from.y,length=Math.hypot(x,y);
      const scale=length>0?Math.min(1/6,distance/3/length):0;
      return {x:x*scale,y:y*scale};
    };
    const distance=Math.hypot(b.x-a.x,b.y-a.y),u=tangent(before,b,distance),v=tangent(a,after,distance);
    return {a,b,c1:{x:a.x+u.x,y:a.y+u.y},c2:{x:b.x-v.x,y:b.y-v.y}};
  });
}

function splitBodyCurve({ a, c1, c2, b }) {
  const midpoint = (left, right) => ({ x: (left.x + right.x) / 2, y: (left.y + right.y) / 2 });
  const first = midpoint(a, c1), middle = midpoint(c1, c2), last = midpoint(c2, b);
  const before = midpoint(first, middle), after = midpoint(middle, last);
  const center = midpoint(before, after);
  return [{ a, c1: first, c2: before, b: center }, { a: center, c1: after, c2: last, b }];
}

export function drawLeechBody(ctx, chain, entity, pos, radius, strokes) {
  if ((!chain.detached && chain.representative !== entity) || !strokes?.length || !(entity.snapshot.radius>0)) return;
  const origin=position(entity),scale=radius/entity.snapshot.radius;
  const toScreen = point => ({ x: pos.x + (point.x - origin.x) * scale, y: pos.y + (point.y - origin.y) * scale });
  const curve = chain.detached
    ? chain.localCurves.get(entity).map(part => ({
      a: toScreen(part.a), b: toScreen(part.b), c1: toScreen(part.c1), c2: toScreen(part.c2),
    }))
    : leechBodyCurve(chain.members.map(member => toScreen(position(member))));
  const start = curve[0]?.a || pos;
  const path=new Path2D();path.moveTo(start.x,start.y);
  for(const {b,c1,c2} of curve)path.bezierCurveTo(c1.x,c1.y,c2.x,c2.y,b.x,b.y);
  if(!curve.length)path.lineTo(start.x,start.y);
  ctx.save();ctx.lineCap='round';ctx.lineJoin='round';
  // 整条身体先画原 SVG 外描边，再画内描边，接头不留下端帽或黑缝。
  for(const stroke of strokes){ctx.strokeStyle=stroke.color;ctx.lineWidth=radius*stroke.width;ctx.stroke(path);}
  ctx.restore();
}
