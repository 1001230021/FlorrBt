import assert from "node:assert/strict";
import { readFile, mkdir } from "node:fs/promises";
import { resolve, extname, sep } from "node:path";
import { fileURLToPath } from "node:url";
import { chromium } from "../build/render-qa/node_modules/playwright-core/index.mjs";

const webRoot = fileURLToPath(new URL("../web", import.meta.url));
const output = fileURLToPath(new URL("../artifacts/entity-detachment", import.meta.url));
await mkdir(output, { recursive: true });
// Exercise the production entry points with isolated snapshots and no game connection.
const helper = String.raw`
export function __renderDetachmentReview(canvas, entity, portrait = false, dependencies = []) {
  entity = { ...entity };
  const previousContext = ctx, previousTime = currentRenderTimeSeconds;
  try {
    ctx = canvas.getContext("2d", { willReadFrequently: true });
    currentRenderTimeSeconds = 2.4;
    currentRenderFrameId++;
    const width = canvas.width, height = canvas.height;
    return withDebugRenderState(state, {
      entities: new Map([entity, ...dependencies].map(value => [value.snapshot.entityId, value])),
      canvasWidth: width, canvasHeight: height, dpr: 1,
      camera: { x: 0, y: 0 }, screenShake: { x: 0, y: 0 },
      ownerEntityId: entity.snapshot.entityId,
      viewRadius: Math.hypot(width, height) / 2, viewZoomPercent: 100, renderViewZoomPercent: 100, deathViewFactor: 1,
    }, () => {
      const pos = { x: width / 2, y: height / 2 };
      if (portrait) drawActorPortrait(entity, pos, 50, true);
      else drawEntity(entity, { visualOnly: true, screenPosition: pos, screenRadius: 50 });
    });
  } finally { ctx = previousContext; currentRenderTimeSeconds = previousTime; }
}

export function __renderDetachmentFieldReview(canvas, entity, withField = false) {
  const previousContext = ctx, previousTime = currentRenderTimeSeconds;
  const ownerId = entity.snapshot.entityId;
  const worldId = 74, worldGeneration = "0000000100000002";
  try {
    ctx = canvas.getContext("2d", { willReadFrequently: true });
    currentRenderTimeSeconds = 2.4;
    currentRenderFrameId++;
    if (withField) {
      detachmentField.setScope(worldId, worldGeneration);
      detachmentField.accept({ worldId, worldGeneration, plane: 0, sequence: 1, cellSize: 64, background: 128,
        baseline: true, batchBegin: true, batchEnd: true,
        chunks: [{ chunkX: 0, chunkY: 0, values: new Uint8Array(256).fill(255) }] });
    } else detachmentField.clear();
    const width = canvas.width, height = canvas.height;
    return withDebugRenderState(state, {
      entities: new Map([[ownerId, entity]]), canvasWidth: width, canvasHeight: height, dpr: 1,
      camera: { x: 0, y: 0 }, screenShake: { x: 0, y: 0 }, ownerEntityId: ownerId,
      viewRadius: Math.hypot(width, height) / 2, viewZoomPercent: 100, renderViewZoomPercent: 100, deathViewFactor: 1,
    }, () => drawEntity(entity, { visualOnly: true, screenPosition: { x: width / 2, y: height / 2 }, screenRadius: 50 }));
  } finally {
    detachmentField.clear();
    ctx = previousContext; currentRenderTimeSeconds = previousTime;
  }
}

export function __renderDetachmentGroundFieldReview(canvas, owner, withField = false) {
  const previousContext = ctx;
  const ownerId = owner.snapshot.entityId;
  const worldId = 74, worldGeneration = "0000000100000002";
  try {
    ctx = canvas.getContext("2d", { willReadFrequently: true });
    ctx.fillStyle = "#1ea761"; ctx.fillRect(0, 0, canvas.width, canvas.height);
    if (withField) {
      detachmentField.setScope(worldId, worldGeneration);
      detachmentField.accept({ worldId, worldGeneration, plane: 0, sequence: 1, cellSize: 64, background: 128,
        baseline: true, batchBegin: true, batchEnd: true,
        chunks: [{ chunkX: 0, chunkY: 0, values: new Uint8Array(256).fill(255) }] });
    } else detachmentField.clear();
    return withDebugRenderState(state, {
      entities: new Map([[ownerId, owner]]), canvasWidth: canvas.width, canvasHeight: canvas.height, dpr: 1,
      camera: { x: 32, y: 32 }, screenShake: { x: 0, y: 0 }, ownerEntityId: ownerId,
      viewRadius: Math.hypot(canvas.width, canvas.height) / 2, viewZoomPercent: 100, renderViewZoomPercent: 100, deathViewFactor: 1,
    }, () => {
      const source = document.createElement("canvas"); source.width = canvas.width; source.height = canvas.height;
      const ground = source.getContext("2d"); ground.fillStyle = "#1ea761"; ground.fillRect(0, 0, source.width, source.height);
      ctx.clearRect(0, 0, canvas.width, canvas.height);
      renderDetachmentMap(ctx, source, { field: detachmentField, observer: owner.snapshot.pallid?.detachment || 0,
        camera: state.camera, scale: worldScale(), width: canvas.width, height: canvas.height });
    });
  } finally {
    detachmentField.clear();
    ctx = previousContext;
  }
}

export function __renderDetachmentBarsReview(canvas, entity) {
  const previousContext = ctx;
  try {
    ctx = canvas.getContext("2d", { willReadFrequently: true });
    playerHud.clear();
    return withDebugRenderState(state, {
      entities: new Map([[entity.snapshot.entityId, entity]]), ownerEntityId: entity.snapshot.entityId,
    }, () => {
      const pos = { x: 150, y: 90 }, radius = 40;
      drawPlayerFlower(entity.snapshot, pos, radius, 0, true);
      drawFlowerFrame(entity.snapshot, pos, radius);
      const status = entity.snapshot.pallid;
      const hasDetachment = status?.detachment > 0 || status?.lockSeconds > 0 || Math.abs(status?.deferredDelta || 0) > 0;
      return getFlowerFrameLayout(radius, mobileUiScale(), true, { hasMana: true, hasDetachment });
    });
  } finally { ctx = previousContext; }
}
`;

const browser = await chromium.launch({ headless: true, executablePath:
  process.env.FLORRBT_BROWSER_EXECUTABLE || "C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe" });
try {
  const page = await browser.newPage({ viewport: { width: 1200, height: 1600 }, deviceScaleFactor: 1 });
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
    if (url.hostname !== "entity-detachment.local") return route.abort();
    const path = resolve(webRoot, "." + decodeURIComponent(url.pathname === "/" ? "/index.html" : url.pathname));
    if (!path.startsWith(webRoot + sep)) return route.abort();
    try {
      let body = await readFile(path);
      if (url.pathname === "/src/game.js") body = Buffer.from(body.toString("utf8") + helper);
      return route.fulfill({ body, contentType: ({ ".js": "application/javascript", ".html": "text/html; charset=utf-8",
        ".css": "text/css", ".json": "application/json", ".ttf": "font/ttf" })[extname(path)] || "application/octet-stream" });
    } catch { return route.fulfill({ status: 404, body: "Missing fixture resource" }); }
  });
  await page.goto("http://entity-detachment.local/");
  try { await page.waitForFunction(() => document.documentElement.dataset.clientReady === "true"); }
  catch (error) { console.error("page errors before client ready", errors); throw error; }
  const result = await page.evaluate(async () => {
    const { __renderDetachmentReview, __renderDetachmentFieldReview,
      __renderDetachmentGroundFieldReview, __renderDetachmentBarsReview } = await import("/src/game.js");
    const { stepFlowerFace, getFlowerPalette, detachmentBarEndpoint } = await import("/src/flower_renderer.js");
    const { drawDetachmentTexture } = await import("/src/native_ghost_renderer.js");
    const { MOB_IDS, PETAL_IDS } = await import("/src/generated_ids.js");
    const protocol = await import("/src/protocol.js");
    const make = () => { const canvas = document.createElement("canvas"); canvas.width = canvas.height = 240; return canvas; };
    const pixels = canvas => canvas.getContext("2d").getImageData(0, 0, canvas.width, canvas.height).data;
    const metrics = data => {
      let painted = 0, maxAlpha = 0, gray = 0;
      for (let i = 0; i < data.length; i += 4) if (data[i + 3]) {
        painted++;
        maxAlpha = Math.max(maxAlpha, data[i + 3]);
        gray += (Math.abs(data[i] - data[i + 1]) + Math.abs(data[i + 1] - data[i + 2])) * data[i + 3] / 255;
      }
      return { painted, maxAlpha, gray: gray / Math.max(1, painted) };
    };
    const difference = (left, right) => {
      let sum = 0;
      for (let i = 0; i < left.length; i++) sum += Math.abs(left[i] - right[i]);
      return sum;
    };
    const rows = [
      ["Flower", MOB_IDS.player_flower],
      ["Beetle", MOB_IDS.beetle],
      ["Aggregate", MOB_IDS.square],
      ["Spider", MOB_IDS.spider],
      ["Petal", 100 + PETAL_IDS.wing],
      ["Projectile", protocol.NETWORK_DANDELION_MISSILE_ENTITY_TYPE],
      ["Drop", protocol.NETWORK_DROP_ENTITY_TYPE],
      ["Portal", protocol.NETWORK_PORTAL_ENTITY_TYPE],
      ["Area", protocol.NETWORK_SPIDER_WEB_ENTITY_TYPE],
      ["Ritual", protocol.NETWORK_BLOOD_SACRIFICE_ENTITY_TYPE],
      ["Chain", protocol.NETWORK_CHAIN_ENTITY_TYPE],
    ];
    const sheet = document.createElement("canvas");
    sheet.width = 1200; sheet.height = rows.length * 170 + 70;
    sheet.style.cssText = "position:fixed;inset:0;z-index:999999;width:1200px;height:auto";
    document.body.append(sheet);
    const context = sheet.getContext("2d");
    context.fillStyle = "#41664c"; context.fillRect(0, 0, sheet.width, sheet.height);
    const caption = (text, x, y) => { context.fillStyle = "#fff"; context.font = "16px sans-serif"; context.fillText(text, x, y); };
    const levels = [0, .1, .5, 1];
    levels.forEach((level, column) => caption("e = " + level, 260 + column * 235, 35));
    const checks = [];
    for (const [row, [name, type]] of rows.entries()) {
      const entity = {
        snapshot: { entityId: 41, entityGeneration: "0000000000000001", entityType: type, team: 1,
          pos: { x: 0, y: 0 }, radius: 36, angle: 0, hpPercent: .8, shieldPercent: 0, rarity: 1,
          flags: 1, name: "", states: [], primarySlots: [] },
        renderPos: { x: 0, y: 0 }, renderAngle: 0, snapshotAt: 2.4,
        flowerFace: stepFlowerFace(null, { attacking: true, lookX: .3, lookY: -.4 }, 0),
      };
      if (name === "Drop") { entity.snapshot.team = PETAL_IDS.wing; entity.snapshot.dropPetalType = PETAL_IDS.wing; }
      const dependencies = [];
      if (name === "Chain") {
        entity.snapshot.name = "chain:42:1:43:1:100:1:.1";
        for (const [entityId, x] of [[42, -40], [43, 40]])
          dependencies.push({ snapshot: { entityId, entityGeneration: "0000000000000001" }, renderPos: { x, y: 0 } });
      }
      const rendered = [];
      for (const [column, level] of levels.entries()) {
        entity.snapshot.pallid = { plane: 0, phase: name === "Aggregate" ? 2 : 0, detachment: level, lockSeconds: 0 };
        const canvas = make();
        __renderDetachmentReview(canvas, entity, false, dependencies);
        rendered.push(pixels(canvas));
        context.drawImage(canvas, 180 + column * 235, 50 + row * 170, 170, 170);
      }
      caption(name, 20, 135 + row * 170);
      const before = metrics(rendered[0]), after = metrics(rendered.at(-1));
      checks.push({ name, before, after, difference: difference(rendered[0], rendered.at(-1)) });
      if (name === "Spider") {
        const core = rendered.at(-1), reference = (120 * 240 + 130) * 4;
        let centerColorDifference = 0, centerAlphaDifference = 0;
        for (let y = 117; y < 123; y++) for (let x = 117; x < 123; x++) {
          const index = (y * 240 + x) * 4;
          for (let channel = 0; channel < 3; channel++)
            centerColorDifference = Math.max(centerColorDifference, Math.abs(core[index + channel] - core[reference + channel]));
          centerAlphaDifference = Math.max(centerAlphaDifference, Math.abs(core[index + 3] - core[reference + 3]));
        }
        Object.assign(checks.at(-1), { centerColorDifference, centerAlphaDifference });
      }
      if (name === "Flower") {
        const hud = make();
        __renderDetachmentReview(hud, entity, true);
        checks.at(-1).hudDifference = difference(pixels(hud), rendered.at(-1));
      }
    }
    // The brow cover is an opaque part of the face before the entire sprite fades.
    const browCanvas = make(), browContext = browCanvas.getContext("2d");
    const face = stepFlowerFace(null, { attacking: true }, 0);
    drawDetachmentTexture(browContext, { x: 120, y: 120 }, 75, 36, 2.4, 17, {}, face, .75, getFlowerPalette());
    const masked = Array.from(browContext.getImageData(120, 78, 1, 1).data);
    const body = Array.from(browContext.getImageData(120, 120, 1, 1).data);
    const fieldEntity = {
      snapshot: { entityId: 91, entityGeneration: "0000000000000001", entityType: MOB_IDS.player_flower, team: 1,
        pos: { x: 32, y: 32 }, radius: 36, angle: 0, hpPercent: .8, shieldPercent: 0, rarity: 1,
        flags: 1, name: "", states: [], primarySlots: [], pallid: { plane: 0, phase: 0, detachment: 0, lockSeconds: 0 } },
      renderPos: { x: 32, y: 32 }, renderAngle: 0, snapshotAt: 2.4,
      flowerFace: stepFlowerFace(null, { attacking: true, lookX: .3, lookY: -.4 }, 0),
    };
    const fieldBefore = make(), fieldAfter = make();
    __renderDetachmentFieldReview(fieldBefore, fieldEntity, false);
    __renderDetachmentFieldReview(fieldAfter, fieldEntity, true);
    const groundBefore = make(), groundAfter = make();
    __renderDetachmentGroundFieldReview(groundBefore, fieldEntity, false);
    __renderDetachmentGroundFieldReview(groundAfter, fieldEntity, true);
    sheet.style.display = "none";
    const barSheet = document.createElement("canvas"); barSheet.width = 1200; barSheet.height = 560;
    barSheet.id = "detachment-bars-review";
    barSheet.style.cssText = "position:fixed;inset:0;z-index:999999;width:1200px;height:560px";
    document.body.append(barSheet);
    const barContext = barSheet.getContext("2d");
    barContext.fillStyle = "#41664c"; barContext.fillRect(0, 0, 1200, 560);
    const barChecks = [];
    const cleanCanvas = document.createElement("canvas"); cleanCanvas.width = 300; cleanCanvas.height = 200;
    const clean = { ...fieldEntity, snapshot: { ...fieldEntity.snapshot, maxMana: 100, mana: 80 } };
    const cleanLayout = __renderDetachmentBarsReview(cleanCanvas, clean);
    const lockedLayout = __renderDetachmentBarsReview(make(), { ...clean,
      snapshot: { ...clean.snapshot, pallid: { ...clean.snapshot.pallid, lockSeconds: 2 } } });
    const cleanPixels = cleanCanvas.getContext("2d").getImageData(90, 132, 120, 45).data;
    let cleanWhitePixels = 0;
    for (let i = 0; i < cleanPixels.length; i += 4)
      if (cleanPixels[i] > 230 && cleanPixels[i+1] > 230 && cleanPixels[i+2] > 230 && cleanPixels[i+3] > 200) cleanWhitePixels++;
    for (const [index, debt] of [0, .35, 2, -.9].entries()) {
      const sample = document.createElement("canvas"); sample.width = 300; sample.height = 200;
      const entity = { ...fieldEntity, snapshot: { ...fieldEntity.snapshot, maxMana: 100, mana: 80,
        pallid: { plane: 0, phase: 0, detachment: .6, lockSeconds: debt ? 2 : 0, deferredDelta: debt } } };
      const layout = __renderDetachmentBarsReview(sample, entity);
      const sampleContext = sample.getContext("2d");
      const samplePixel = (x, y) => Array.from(sampleContext.getImageData(Math.round(x), Math.round(y), 1, 1).data);
      const detachmentY = 90 + layout.detachmentY + layout.detachmentHeight / 2;
      const start = 150 - layout.detachmentWidth / 2;
      const check = { debt, layout, white: samplePixel(start + layout.detachmentWidth * .15, detachmentY),
        mana: samplePixel(140, 90 + layout.top + layout.manaHeight / 2),
        health: samplePixel(140, 90 + layout.barY + layout.barHeight / 2),
        gray: debt ? samplePixel(start + layout.detachmentWidth * (.6 + detachmentBarEndpoint(.6 + debt)) / 2, detachmentY) : null };
      barChecks.push(check);
      barContext.drawImage(sample, index * 300, 40);
      barContext.fillStyle = "#fff"; barContext.font = "17px sans-serif";
      barContext.fillText(`stored ${debt >= 0 ? "+" : ""}${debt * 100}%`, index * 300 + 72, 30);
    }
    const { buildPetalInfo, getPetalDisplayName, getPetalIconPath } = await import("/src/petal_info.js");
    const { getPetalTexture } = await import("/src/petal_svg.js");
    const petalChecks = [];
    for (const [index, key] of ["phantom_bandage", "phantom_fang", "phantom_glass"].entries()) {
      const type = PETAL_IDS[key], info = buildPetalInfo(type, 9);
      const icon = getPetalTexture(getPetalIconPath(type, 9), "single", type, 9);
      barContext.drawImage(icon, index * 400 + 140, 255, 100, 100);
      barContext.fillStyle = "#fff"; barContext.font = "17px sans-serif";
      barContext.fillText(getPetalDisplayName(type, 9), index * 400 + 145, 385);
      info.rows.filter(row => row.value.length < 50).forEach((row, n) =>
        barContext.fillText(`${row.label} ${row.value}`, index * 400 + 80, 420 + n * 24));
      petalChecks.push({key, name: getPetalDisplayName(type, 9), rows: info.rows});
    }
    return { checks, masked, body, fieldDifference: difference(pixels(fieldBefore), pixels(fieldAfter)),
      fieldSnapshotDetachment: fieldEntity.snapshot.pallid.detachment,
      groundDifference: difference(pixels(groundBefore), pixels(groundAfter)), barChecks, petalChecks,
      cleanLayout, lockedLayout, cleanWhitePixels };
  });
  await page.locator("#detachment-bars-review").screenshot({ path: resolve(output, "resource-bars.png") });
  assert.deepEqual(errors, []);
  for (const check of result.checks) {
    assert(check.before.painted > 5 && check.after.painted > 5, JSON.stringify(check));
    assert(check.difference > 1000, check.name + " must use detachment through drawEntity");
    assert(check.after.maxAlpha < check.before.maxAlpha, JSON.stringify(check));
    assert(check.after.gray < 2, JSON.stringify(check));
    if (check.name === "Spider") {
      assert(check.centerColorDifference <= 3, "the spider center must not have an additive bright dot: " + JSON.stringify(check));
      assert(check.centerAlphaDifference <= 1, "the spider center must retain the body opacity: " + JSON.stringify(check));
    }
  }
  assert.equal(result.checks[0].hudDifference, 0, "the self HUD must match the world flower at high detachment");
  assert(result.masked.every((value, index) => Math.abs(value - result.body[index]) <= 1),
    "the attack brow cover must blend into the flower body, including its alpha");
  assert.equal(result.fieldDifference, 0, "entity rendering uses entity and observer concentrations directly");
  assert.equal(result.fieldSnapshotDetachment, 0, "field visuals leave authoritative detachment unchanged");
  assert(result.groundDifference > 1000, "a sparse local field adds a bounded terrain tint");
  for (const check of result.barChecks) {
    assert(check.layout.top + check.layout.manaHeight < check.layout.detachmentY);
    assert(check.layout.detachmentY + check.layout.detachmentHeight < check.layout.barY);
    assert(check.mana[2] > check.mana[0] + 60);
    assert(check.health[1] > check.health[0] + 60);
    if (check.gray) assert(check.gray.slice(0, 3).every(value => Math.abs(value - 146) < 12), JSON.stringify(check));
    if (check.debt >= 0) assert(check.white.slice(0, 3).every(value => value > 230), JSON.stringify(check));
  }
  assert(result.petalChecks.every(check => !/幻影|Phantom/.test(check.name)));
  assert.equal(result.cleanLayout.detachmentHeight, 0, "zero detachment reserves no row");
  assert.equal(result.cleanWhitePixels, 0, "zero detachment draws no white bar");
  assert(result.lockedLayout.detachmentHeight > 0, "Bandage lock remains visible at zero detachment");
  console.log("PASS all entity render paths, self HUD, and attack brow compositing", JSON.stringify(result));
} finally { await browser.close(); }
