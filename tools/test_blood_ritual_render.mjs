import assert from "node:assert/strict";
import { readFile, mkdir } from "node:fs/promises";
import { resolve, extname, sep } from "node:path";
import { fileURLToPath } from "node:url";
import { chromium } from "../build/render-qa/node_modules/playwright-core/index.mjs";

const webRoot = fileURLToPath(new URL("../web", import.meta.url));
const output = fileURLToPath(new URL("../artifacts/blood-ritual-client", import.meta.url));
await mkdir(output, { recursive: true });
// Append a test-only entry point so rarity dispatch and lifecycle use production code.
const helper = String.raw`
export function __renderBloodRitualReview(canvas, rarity, progress, angle = 0, time = 3.15) {
  const previousContext = ctx, previousTime = currentRenderTimeSeconds;
  try {
    ctx = canvas.getContext("2d", { willReadFrequently: true });
    currentRenderTimeSeconds = time;
    drawBloodSacrificeEffect({ x: canvas.width / 2, y: canvas.height / 2 },
      200, progress, angle, { snapshot: { rarity, radius: 400 } }, true);
    return bloodSacrificePhase(progress);
  } finally { ctx = previousContext; currentRenderTimeSeconds = previousTime; }
}
`;
const browser = await chromium.launch({ headless: true, executablePath:
  process.env.FLORRBT_BROWSER_EXECUTABLE || "C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe" });
try {
  const page = await browser.newPage({ viewport: { width: 1200, height: 420 }, deviceScaleFactor: 1 });
  const errors = [];
  page.on("pageerror", error => errors.push(String(error)));
  await page.addInitScript(() => {
    window.WebSocket = class extends EventTarget {
      static OPEN = 1;
      constructor() { super(); this.readyState = 3; }
      send() {} close() {}
    };
  });
  await page.route("**/*", async route => {
    const url = new URL(route.request().url());
    if (url.hostname !== "blood-ritual.local") return route.abort();
    const path = resolve(webRoot, "." + decodeURIComponent(url.pathname === "/" ? "/index.html" : url.pathname));
    if (!path.startsWith(webRoot + sep)) return route.abort();
    try {
      let body = await readFile(path);
      if (url.pathname === "/src/game.js") body = Buffer.from(body.toString("utf8") + helper);
      return route.fulfill({ body, contentType: ({ ".js": "application/javascript", ".html": "text/html; charset=utf-8",
        ".css": "text/css", ".json": "application/json", ".ttf": "font/ttf" })[extname(path)] || "application/octet-stream" });
    } catch { return route.fulfill({ status: 404, body: "Missing fixture resource" }); }
  });
  await page.goto("http://blood-ritual.local/");
  await page.waitForFunction(() => document.documentElement.dataset.clientReady === "true");
  const result = await page.evaluate(async () => {
    const { __renderBloodRitualReview: production } = await import("/src/game.js");
    const { bloodRitualStage, drawBloodRitualHybrid, bloodRitualMainPoints } = await import("/src/blood_ritual_renderer.js");
    const { RARITY_IDS } = await import("/src/generated_ids.js");
    const make = () => {
      const canvas = document.createElement("canvas"); canvas.width = canvas.height = 440;
      canvas.getContext("2d", { willReadFrequently: true });
      return canvas;
    };
    const pixels = canvas => canvas.getContext("2d").getImageData(0, 0, canvas.width, canvas.height).data;
    const difference = (a, b) => a.reduce((sum, value, i) => sum + Math.abs(value - b[i]), 0);
    const metrics = data => {
      let painted = 0, maxAlpha = 0;
      for (let i = 3; i < data.length; i += 4) if (data[i]) { painted++; maxAlpha = Math.max(maxAlpha, data[i]); }
      return { painted, maxAlpha };
    };
    const render = (rarity, progress, angle = 0, time = 3.15) => {
      const canvas = make(), phase = production(canvas, rarity, progress, angle, time);
      return { canvas, phase, data: pixels(canvas) };
    };
    const direct = (stage, drawProgress = 1, alpha = 1, time = 3.15, angle = 0) => {
      const canvas = make();
      drawBloodRitualHybrid(canvas.getContext("2d"), { pos: { x: 220, y: 220 }, radius: 100,
        stage, time, angle, drawProgress, fadeProgress: 1 - alpha, alpha });
      return pixels(canvas);
    };
    const cases = [], legacy = [];
    for (const progress of [0, .2, .5, .56, .68, .8, 1]) {
      for (const name of ["eternal", "unique", "primordial"]) {
        const actual = render(RARITY_IDS[name], progress), { drawProgress, alpha } = actual.phase;
        cases.push({ name, progress, phase: actual.phase, ...metrics(actual.data),
          difference: difference(actual.data, direct(name === "primordial" ? 5 : name === "unique" ? 4 : 3, drawProgress, alpha)) });
      }
      const baseline = render(RARITY_IDS.super, progress).data;
      for (const name of ["common", "unusual", "rare", "epic", "legendary", "mythic", "ultra"])
        legacy.push({ name, progress, difference: difference(baseline, render(RARITY_IDS[name], progress).data) });
    }
    const full = ["super", "eternal", "unique", "primordial"].map(name => render(RARITY_IDS[name], .5));
    const sheet = document.createElement("canvas");
    sheet.id = "blood-ritual-review"; sheet.width = 1200; sheet.height = 350;
    sheet.style.cssText = "position:fixed;inset:0;z-index:999999;width:1200px;height:350px";
    document.body.append(sheet);
    const sheetContext = sheet.getContext("2d");
    sheetContext.fillStyle = "#180c12"; sheetContext.fillRect(0, 0, 1200, 350);
    ["Super (legacy)", "Eternal (03)", "Unique (04)", "Primordial (05)"].forEach((name, i) => {
      sheetContext.drawImage(full[i].canvas, i * 300, 40, 300, 300);
      sheetContext.fillStyle = "#fff"; sheetContext.font = "18px sans-serif"; sheetContext.fillText(name, i * 300 + 15, 28);
    });
    // The particle helper must follow the exact centerline of the partially drawn main star.
    const angle = .37, progress = .213, points = bloodRitualMainPoints({ x: 220, y: 220 }, 100, 3.15, angle);
    const segment = progress * 5, index = Math.floor(segment), fraction = segment - index;
    const head = { x: points[index].x + (points[index + 1].x - points[index].x) * fraction,
      y: points[index].y + (points[index + 1].y - points[index].y) * fraction };
    const headPixels = direct(3, progress, 1, 3.15, angle);
    let headPainted = false;
    for (let y = Math.floor(head.y) - 1; y <= Math.ceil(head.y) + 1; y++)
      for (let x = Math.floor(head.x) - 1; x <= Math.ceil(head.x) + 1; x++) {
        const i = (y * 440 + x) * 4;
        if (headPixels[i + 3] > 240 && Math.abs(headPixels[i] - 245) < 5 &&
            Math.abs(headPixels[i + 1] - 83) < 5 && Math.abs(headPixels[i + 2] - 86) < 5) headPainted = true;
      }
    const context = make().getContext("2d");
    context.translate(12, 14); context.scale(.8, .9); context.globalAlpha = .61;
    context.filter = "blur(2px)"; context.globalCompositeOperation = "screen"; context.setLineDash([3, 5]);
    const state = () => ({ transform: Array.from(context.getTransform().toFloat64Array()), alpha: context.globalAlpha,
      filter: context.filter, composite: context.globalCompositeOperation, dash: context.getLineDash() });
    const before = state();
    drawBloodRitualHybrid(context, { pos: { x: 220, y: 220 }, radius: 100, stage: 5, time: 3.15, drawProgress: .4, alpha: .7 });
    return { cases, legacy, before, after: state(), headPainted, points,
      stages: Object.entries(RARITY_IDS).map(([name, rarity]) => [name, bloodRitualStage(rarity)]),
      eternalUniqueDifference: difference(full[1].data, full[2].data),
      superEternalDifference: difference(full[0].data, full[1].data),
      eternalPrimordialDifference: difference(full[1].data, full[3].data),
      periodic: [3, 4, 5].map(stage => ({ stage, difference: difference(direct(stage), direct(stage, 1, 1, 9.15)),
        atZero: metrics(direct(stage, 1, 1, 0)) })) };
  });
  await page.locator("#blood-ritual-review").screenshot({ path: resolve(output, "comparison.png") });
  assert.deepEqual(errors, []);
  for (const item of result.cases) {
    assert.equal(item.difference, 0, "production dispatch must match renderer: " + JSON.stringify(item));
    assert.equal(item.phase.drawProgress, Math.min(1, item.progress * 2));
    assert(Math.abs(item.phase.alpha - Math.min(1, (1 - item.progress) * 2)) < 1e-9);
    if (item.progress === 0 || item.progress === 1) assert.equal(item.painted, 0, JSON.stringify(item));
    else { assert(item.painted > 100, JSON.stringify(item)); assert(Math.abs(item.maxAlpha - item.phase.alpha * 255) <= 1); }
  }
  assert(result.legacy.every(item => item.difference === 0), "Super and lower must share the legacy effect");
  for (const [name, stage] of result.stages)
    assert.equal(stage, name === "primordial" ? 5 : name === "unique" ? 4 : name === "eternal" ? 3 : 0, name);
  assert(result.eternalUniqueDifference > 1000);
  assert(result.superEternalDifference > 1000 && result.eternalPrimordialDifference > 1000);
  assert.equal(result.points.length, 6); assert(result.points.every(point => Number.isFinite(point.x) && Number.isFinite(point.y)));
  assert(result.headPainted, "particle path must match the partially drawn visible main star");
  assert.deepEqual(result.after, result.before, "renderer must restore caller canvas state");
  for (const item of result.periodic) {
    assert.equal(item.difference, 0, "ornament clock must repeat without restarting the drawing");
    assert(item.atZero.painted > 100, "completed server draw must remain visible at clock zero");
  }
  console.log("PASS blood ritual production dispatch, lifecycle, geometry, and canvas state", JSON.stringify(result));
} finally { await browser.close(); }
