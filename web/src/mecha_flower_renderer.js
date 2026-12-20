export const mechaFlowerGeometry = Object.freeze({
  center: 55, radius: 29.167 + 3.5 / 2, angularSpeed: 6,
});

let rig;
function gearDisc(radius) {
  const path = new Path2D();
  for (let i = 0; i < 16; i++) {
    const angle = i * Math.PI / 8;
    const x = radius * Math.cos(angle), y = radius * Math.sin(angle);
    if (i === 0) path.moveTo(x, y);
    else path.lineTo(x, y);
  }
  path.closePath();
  return path;
}

export function prepareMechaFlower() {
  if (rig) return rig;
  const face = gearDisc(29.167);
  rig = {ready: true, layers: [gearDisc(30.625), face, face]};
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
    if (index < 2) {
      ctx.fillStyle = index === 0 ? palette.border : palette.fill;
      ctx.fill(layer);
    } else {
      ctx.strokeStyle = palette.border; ctx.lineWidth = 3.5;
      ctx.lineJoin = "round"; ctx.lineCap = "round";
      ctx.stroke(layer);
    }
    ctx.restore();
  });
  ctx.restore();
  return true;
}
