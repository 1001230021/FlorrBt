import { TalentId } from "./talent_data.js";
import { flowerGeometry } from "./flower_renderer.js";
import { glyphCanvas } from "./ui_glyphs.js";

const path = (d, width = 1, fill = true, color = "white") => ctx => {
  const shape = new Path2D(d);
  if (fill) ctx.fill(shape);
  ctx.strokeStyle = color;
  ctx.lineWidth = width;
  ctx.stroke(shape);
};
const ellipse = (x, y, a, b, angle = 0) => ctx => {
  ctx.beginPath();
  ctx.ellipse(x, y, a, b, angle, 0, 2 * Math.PI);
  ctx.fill();
  ctx.stroke();
};
const rect = (x, y, fill, width) => ctx => {
  ctx.beginPath();
  ctx.roundRect(x, y, 15, 20, 4);
  if (fill) ctx.fill();
  ctx.lineWidth = width;
  ctx.stroke();
};
const health = [ellipse(13, 14, 8, 8), path("M22 16v12m-6-6h12", 5)];
const glyphs = {
  [TalentId.PetalHealth]: health,
  [TalentId.FlowerHealth]: health,
  [TalentId.PetalSplit]: [rect(4,6,true,1), rect(13,10,false,3)],
  [TalentId.PetalRotationSpeed]: [path("M25 9a11 11 0 1 0 1 13M25 3v8h-8",4,false)],
  [TalentId.BodyDamage]: [path("m5 25 7-21 4 13 4-13 7 21-11-5Z")],
  [TalentId.BodyDamagePoison]: [path("M16 3C12 12 6 15 6 21a10 10 0 0 0 20 0c0-6-6-9-10-18Z"), path("M16 17v10m-5-5h10",2,false,"#666")],
  [TalentId.PoisonDamage]: [path("M16 2C13 12 6 16 6 22a10 10 0 0 0 20 0c0-6-7-10-10-20Z")],
  [TalentId.PetalReload]: [path("M16 17c8 4 10-8 1-10-12-3-17 16-6 21M17 17c-7 4 1 13 8 6 9-9-4-23-14-17M17 17c0-8-13-6-12 3",3,false)],
  [TalentId.SecondChance]: [path("M16 28 5 18C-1 9 8 1 16 10 24 1 33 9 27 18Z"), path("m13 13 6 4-6 4",3,false,"#888")],
  [TalentId.SlotNum]: [path("m10 4 12 0-3 7 7 8c6 11-26 11-20 0l7-8Z"), path("M11 11h10",2,false,"#999")],
  [TalentId.Regen]: [path("M12 3h8v9h9v8h-9v9h-8v-9H3v-8h9Z")],
  [TalentId.Reach]: [path("M4 16h24M9 10l-6 6 6 6m14-12 6 6-6 6",4,false)],
  [TalentId.Magnetism]: [path("M6 5v13a10 10 0 0 0 20 0V5h-7v13a3 3 0 0 1-6 0V5Z")],
  [TalentId.Summoner]: [ellipse(16,18,10,13)],
  [TalentId.Antennae]: [path("M14 28C11 12 7 6 3 3 3 15 8 22 14 28m4 0C21 12 25 6 29 3c0 12-5 19-11 25Z")],
  [TalentId.ConcentratedPoison]: [path("M12 3h8v9l9 13q2 5-5 5H8q-7 0-5-5l9-13ZM7 21h18")],
  [TalentId.Movement]: [ellipse(11,10,6,9,-25*Math.PI/180), ellipse(22,23,6,9,-25*Math.PI/180)],
};
const tiles = new Map();
export function getTalentGlyph(id) {
  if (!tiles.has(id)) tiles.set(id, glyphCanvas(96, 32, ctx => {
    for (const paint of glyphs[id] || health) paint(ctx);
  }).toDataURL());
  const image = document.createElement("img");
  image.alt = "";
  image.draggable = false;
  image.src = tiles.get(id);
  return image;
}

export function getTalentRootGlyph() {
  const g = flowerGeometry;
  const canvas = glyphCanvas(216, 54, ctx => {
    ctx.translate(27,27);
    ctx.fillStyle = "#ffe763"; ctx.strokeStyle = "#cfbc50"; ctx.lineWidth = g.outline;
    ellipse(0,0,23.8,23.8)(ctx);
    const eyes = new Path2D();
    for (const x of [-g.eyeX,g.eyeX]) {
      eyes.moveTo(x + g.eyeRX, g.eyeY);
      eyes.ellipse(x,g.eyeY,g.eyeRX,g.eyeRY,0,0,2*Math.PI);
    }
    ctx.fillStyle = ctx.strokeStyle = "#222"; ctx.lineWidth = 1;
    ctx.fill(eyes); ctx.stroke(eyes);
    ctx.save(); ctx.clip(eyes); ctx.fillStyle = "white";
    for (const x of [-g.eyeX, g.eyeX]) {
      ctx.beginPath(); ctx.arc(x,-8,3,0,Math.PI*2); ctx.fill();
    }
    ctx.restore();
    path("M-6 10Q0 16 6 10",1.5,false,"#222")(ctx);
  });
  canvas.setAttribute("aria-hidden","true");
  return canvas;
}
