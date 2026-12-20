import test from "node:test";
import assert from "node:assert/strict";
import { drawAggregateNetwork } from "../../web/src/chain_renderer.js";

test("aggregate branches share one outline pass before any fill", () => {
  const nodes = [[0, 0, 20], [50, 0, 12], [0, 50, 8], [-50, 0, 16]]
    .map(([x, y, radius]) => ({ pos: { x, y }, radius }));
  const links = nodes.slice(1).map(node => ({ a: nodes[0].pos, b: node.pos, width: 12 }));
  const ops = [];
  const ctx = {
    save() {}, restore() {}, beginPath() {}, moveTo() {}, lineTo() {},
    arc(x, y, radius) { this.radius = radius; },
    stroke() { ops.push(["link", this.strokeStyle, this.lineWidth]); },
    fill() { ops.push(["node", this.fillStyle, this.radius]); },
  };
  drawAggregateNetwork(ctx, nodes, links, 2.5);
  assert.deepEqual(ops, [
    ...links.map(() => ["link", "#40444b", 17]),
    ...nodes.map(node => ["node", "#40444b", node.radius + 2.5]),
    ...links.map(() => ["link", "#e3dfd2", 12]),
    ...nodes.map(node => ["node", "#e3dfd2", node.radius]),
  ]);
});
