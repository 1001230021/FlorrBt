import { readSvgSource } from "./visual_assets.js";
import { requestRedraw } from "./render_invalidate.js";

export const mechaFlowerGeometry = Object.freeze({
  center: 55, radius: 29.167 + 3.5 / 2, angularSpeed: 6,
});

let rig;
export function prepareMechaFlower() {
  if (rig) return rig;
  rig = { ready: false, layers: [], error: null };
  rig.promise = readSvgSource("./assets/mecha_flower.svg").then(source => {
    const root = new DOMParser().parseFromString(source, "image/svg+xml").documentElement;
    // 原图最后三条路径是后部多边形、前部填充及描边；外围齿轮由真实花瓣绘制。
    const paths = [...root.querySelectorAll("g > path")].slice(-3);
    if (paths.length !== 3 || paths[2].getAttribute("fill") !== "none")
      throw new Error("机械花 SVG 主体分层不完整");
    rig.layers = paths.map(node => ({
      path: new Path2D(node.getAttribute("d")),
      fill: node.getAttribute("fill"), stroke: node.getAttribute("stroke"),
      width: Number(node.getAttribute("stroke-width")) || 0,
      join: node.getAttribute("stroke-linejoin") || "miter",
      cap: node.getAttribute("stroke-linecap") || "butt",
    }));
    rig.ready = true;
  }).catch(error => { rig.error = error; }).finally(requestRedraw);
  return rig;
}

export function drawMechaFlowerBody(ctx, radius, palette, time = 0) {
  const body = prepareMechaFlower();
  if (!body.ready || !(radius > 0)) return false;
  const phase = (Number.isFinite(time) ? time : 0) * mechaFlowerGeometry.angularSpeed;
  ctx.save();
  const scale = radius / mechaFlowerGeometry.radius;
  ctx.scale(scale, scale);
  body.layers.forEach((layer, index) => {
    ctx.save();
    ctx.rotate(index === 0 ? phase : -phase);
    ctx.translate(-mechaFlowerGeometry.center, -mechaFlowerGeometry.center);
    if (layer.fill !== "none") {
      ctx.fillStyle = index === 0 ? palette.border : palette.fill;
      ctx.fill(layer.path);
    }
    if (layer.stroke) {
      ctx.strokeStyle = palette.border; ctx.lineWidth = layer.width;
      ctx.lineJoin = layer.join; ctx.lineCap = layer.cap;
      ctx.stroke(layer.path);
    }
    ctx.restore();
  });
  ctx.restore();
  return true;
}
