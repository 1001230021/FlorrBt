import { DEBUG_SELECTION_LIMIT } from "./dev_debug_protocol.js";
import { isDropEntity } from './protocol.js';

export function debugGenerationKey(value) {
  try{return BigInt(value).toString(16).padStart(16,'0');}catch{return '0000000000000000';}
}
// 检查器保留十进制身份，绘制快照与普通连接采用相同的 ID、代数及变体字段。
export function debugRenderSnapshot(raw) {
  const team=raw.renderTeam??raw.team;
  return {...raw,team,radius:raw.renderRadius??raw.radius,entityGeneration:debugGenerationKey(raw.generation),
    pallid:raw.pallid?{...raw.pallid}:undefined,
    dropPetalType:isDropEntity(raw.entityType)?team:0,
    segment:raw.segment?{...raw.segment,rootGeneration:debugGenerationKey(raw.segment.rootGeneration)}:undefined};
}

export function getDebugEntityKey(entity) {
  return `${entity.entityId}:${entity.generation}`;
}
export function getDebugWorldKey(world, generation) {
  return `${world}:${generation}`;
}
export function pointToDebugWorld(point, camera, size) {
  return { x: (point.x - size.width / 2) / camera.scale + camera.x,
    y: (point.y - size.height / 2) / camera.scale + camera.y };
}
export function pointToDebugScreen(point, camera, size) {
  return { x: (point.x - camera.x) * camera.scale + size.width / 2,
    y: (point.y - camera.y) * camera.scale + size.height / 2 };
}
export function isDebugEntityInView(entity, position, camera, size, radiusScale = 3) {
  if (!position || !(camera.scale > 0)) return false;
  const extent = Math.max(0, entity.radius || 0) * radiusScale + 120 / camera.scale;
  return Math.abs(position.x - camera.x) <= size.width / (2 * camera.scale) + extent &&
    Math.abs(position.y - camera.y) <= size.height / (2 * camera.scale) + extent;
}
export function zoomDebugCamera(camera, point, size, factor) {
  const anchor = pointToDebugWorld(point, camera, size);
  const scale = Math.max(0.015, Math.min(8, camera.scale * factor));
  return { scale, x: anchor.x - (point.x - size.width / 2) / scale,
    y: anchor.y - (point.y - size.height / 2) / scale };
}
export function hitTestDebugEntities(entities, point, filter = () => true) {
  let hit = null, score = Infinity;
  for (const entity of entities) {
    if (!filter(entity) || !entity.pos || !(entity.radius >= 0)) continue;
    const radius = Math.max(1, entity.radius);
    const distance = Math.hypot(point.x - entity.pos.x, point.y - entity.pos.y);
    // 优先选光标下最小可见实体，避免巨型首领挡住玩家和花瓣选择。
    if (distance <= radius && radius + distance / radius < score) {
      hit = entity; score = radius + distance / radius;
    }
  }
  return hit;
}
export function boxSelectDebugEntities(entities, a, b, filter = () => true, limit = DEBUG_SELECTION_LIMIT) {
  const minX = Math.min(a.x, b.x), maxX = Math.max(a.x, b.x);
  const minY = Math.min(a.y, b.y), maxY = Math.max(a.y, b.y);
  const result = [];
  for (const entity of entities) {
    if (!filter(entity) || !entity.pos) continue;
    if (entity.pos.x >= minX && entity.pos.x <= maxX && entity.pos.y >= minY && entity.pos.y <= maxY) {
      result.push(entity); if (result.length >= limit) break;
    }
  }
  return result;
}
export function toggleDebugSelection(selection, entity, additive = false) {
  const next = additive ? new Map(selection) : new Map();
  if (!entity) return next;
  const key = getDebugEntityKey(entity);
  if (additive && next.has(key)) next.delete(key);
  else if (next.size < DEBUG_SELECTION_LIMIT) next.set(key, { id: entity.entityId, generation: entity.generation });
  return next;
}
export function sortDebugPlayers(players, world, generation) {
  const nearby = player => player.world === world && player.worldGeneration === generation;
  return [...players].sort((a, b) => Number(nearby(b)) - Number(nearby(a)) ||
    String(a.name).localeCompare(String(b.name), "en", { sensitivity: "base", numeric: true }) || a.id - b.id);
}

// 临时渲染上下文必须同步执行，并在任何异步回调前恢复游戏状态。
export function withDebugRenderState(state, patch, draw) {
  const saved = Object.keys(patch).map(key => [key, Object.hasOwn(state, key), state[key]]);
  try { Object.assign(state, patch); return draw(); }
  finally {
    for (const [key, existed, value] of saved) {
      if (existed) state[key] = value; else delete state[key];
    }
  }
}
