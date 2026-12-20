// Small UI glyphs are cached at display resolution; CSS can tint single-color masks.
export function glyphCanvas(size, units, draw) {
  const canvas = document.createElement("canvas");
  canvas.width = canvas.height = size;
  const ctx = canvas.getContext("2d", {willReadFrequently:true});
  if (!ctx) {canvas.width=canvas.height=0;return canvas;}
  ctx.scale(size / units, size / units);
  ctx.fillStyle = ctx.strokeStyle = "white";
  ctx.lineJoin = ctx.lineCap = "round";
  draw(ctx);
  return canvas;
}

export function installUiGlyphs(root) {
  const shapes = [
    ["account", 40, "M20 5c-5 0-7 3.8-7 8.5 0 3.2 1.4 6.5 3.7 8.2v2C10.3 25 8 28.8 8 34h24c0-5.2-2.3-9-8.7-10.3v-2c2.3-1.7 3.7-5 3.7-8.2C27 8.8 25 5 20 5z", 0],
    ["fold", 24, "M6 9l6 7 6-7z", 2],
    ["chevron", 12, "M1.6 3.4 6 7.8l4.4-4.4", 2.4],
    ["check", 20, "M3.6 10.6 8 15 16.4 5.4", 3.4],
  ];
  for (const [name, units, d, weight] of shapes) {
    const canvas = glyphCanvas(units * 3, units, ctx => {
      const path = new Path2D(d);
      if (name === "account" || name === "fold") ctx.fill(path);
      if (weight) { ctx.lineWidth = weight; ctx.stroke(path); }
    });
    root.style.setProperty(`--glyph-${name}`, `url("${canvas.toDataURL()}")`);
    canvas.width=canvas.height=0;
  }
}
