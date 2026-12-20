// 天赋图布局和请求计划遵循实际前置关系与价格。
export function collectTalentChain(node, owned, byKey) {
  const chain = [], seen = new Set();
  while (node && !owned.has(node.key) && !seen.has(node.key)) {
    seen.add(node.key);
    chain.push(node);
    node = node.base ? byKey.get(node.base) : null;
  }
  return chain.reverse();
}

export function collectTalentRemoval(node, owned, nodes) {
  const keys = new Set([node.key]);
  // 输入数据不要求拓扑排序。
  let changed = true;
  while (changed) {
    changed = false;
    for (const next of nodes) {
      if (owned.has(next.key) && keys.has(next.base) && !keys.has(next.key)) {
        keys.add(next.key);
        changed = true;
      }
    }
  }
  return nodes.filter(next => owned.has(next.key) && keys.has(next.key));
}

export function buildTalentLayout(nodes) {
  const byKey = new Map(nodes.map(node => [node.key, node]));
  const children = new Map();
  const roots = [];
  for (const node of nodes) {
    if (!node.base || !byKey.has(node.base)) roots.push(node);
    else {
      if (!children.has(node.base)) children.set(node.base, []);
      children.get(node.base).push(node);
    }
  }
  const leaves = new Map();
  function weight(node) {
    if (leaves.has(node.key)) return leaves.get(node.key);
    leaves.set(node.key, 1); // 防止损坏数据中的循环递归。
    const result = Math.max(1, (children.get(node.key) || []).reduce((sum, child) => sum + weight(child), 0));
    leaves.set(node.key, result);
    return result;
  }
  // 每个根分配方向，真实分叉较多时保留更大角空间。
  const branchOrder = [4, 8, 1, 14, 10, 11, 5, 3, 7];
  roots.sort((a, b) => (branchOrder.indexOf(a.id) + 1 || 99) - (branchOrder.indexOf(b.id) + 1 || 99));
  const weights = roots.map(node => 1 + Math.sqrt(weight(node)));
  const total = weights.reduce((a, b) => a + b, 0);
  const positions = new Map();
  const edges = [];
  let outerRadius = 0;
  function place(node, depth, start, span, parentRadius = 0) {
    if (positions.has(node.key)) return;
    // Stagger ranks within their sector, moving tight forks out for clearance.
    let radius = depth === 1 ? 152 : parentRadius + 60;
    let position;
    for (;;) {
      const offset = depth === 1 ? 0 : Math.min(31 / radius, span * .28) * (depth % 2 ? 1 : -1);
      const angle = start + span / 2 + offset;
      position = { x: Math.cos(angle) * radius, y: Math.sin(angle) * radius };
      if (![...positions.values()].some(p => Math.hypot(position.x-p.x, position.y-p.y) < 84)) break;
      radius += 6;
    }
    outerRadius = Math.max(outerRadius, radius);
    positions.set(node.key, position);
    edges.push({ from: byKey.has(node.base) ? node.base : null, to: node.key });
    const kids = children.get(node.key) || [];
    const sum = kids.reduce((n, kid) => n + weight(kid), 0);
    let cursor = start;
    for (const kid of kids) {
      const part = span * weight(kid) / sum;
      place(kid, depth + 1, cursor, part, radius);
      cursor += part;
    }
  }
  // 分支围绕根花朵铺满整圈；视口显示上方扇区，通过旋转查看其余部分。
  let start = -Math.PI;
  roots.forEach((node, index) => {
    const span = weights[index] / total * Math.PI * 2;
    place(node, 1, start, span);
    start += span;
  });
  return { positions, edges, roots, outerRadius };
}

// Every orbit must intersect the inset viewport. In landscape the outer
// ranks can be reached diagonally. Reserve room for the root and cost labels.
export function fitTalentView(width, height, outerRadius) {
  let lo = 0, hi = Math.min(1.15, width / 100, height / 108);
  for (let i = 0; i < 16; i++) {
    const scale = (lo + hi) / 2;
    const dx = Math.max(0, width * .44 - 48 * scale);
    const dy = height - 102 * scale;
    if (outerRadius * scale <= Math.hypot(dx, dy)) lo = scale;
    else hi = scale;
  }
  return { x: width / 2, y: height - 48 * lo, scale: lo };
}
