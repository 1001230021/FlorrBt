import assert from "node:assert/strict";
import {readFile} from "node:fs/promises";
import {fileURLToPath} from "node:url";
import {chromium} from "../build/render-qa/node_modules/playwright-core/index.mjs";

const browser = await chromium.launch({headless: true, executablePath:
  process.env.FLORRBT_BROWSER_EXECUTABLE || "C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe"});
try {
  const page = await browser.newPage();
  const svgRequests = [];
  await page.route("**/*", async route => {
    const {pathname} = new URL(route.request().url());
    if (pathname === "/") return route.fulfill({contentType: "text/html", body: '<canvas id="game"></canvas>'});
    if (/\.svg$/i.test(pathname)) { svgRequests.push(pathname); return route.abort(); }
    if (!pathname.startsWith("/src/") || !pathname.endsWith(".js")) return route.abort();
    const file = fileURLToPath(new URL(`../web${pathname}`, import.meta.url));
    return route.fulfill({contentType: "text/javascript", body: await readFile(file)});
  });
  await page.goto("http://animated-textures.local");
  const results = await page.evaluate(async () => {
    const [bee, beetle, crab, larva, garden, jelly, ladybug, soldier, spider] = await Promise.all(
      ["bee","beetle","crab","firefly_larva","garden_mob","jellyfish","ladybug","soldier_ant","spider"]
        .map(name => import(`/src/${name}_sprite.js`)));
    await Promise.all([bee.prepareBeeSprites(), beetle.prepareBeetleSprites(), crab.prepareCrabSprites(),
      larva.prepareFireflyLarvaSprites(), garden.prepareGardenSprites(), jelly.prepareJellyfishSprites(),
      ladybug.prepareLadybugSprites(), soldier.prepareSoldierAntSprites(), spider.prepareSpiderSprites()]);

    const ctx = document.querySelector("canvas").getContext("2d", {willReadFrequently: true});
    ctx.canvas.width = ctx.canvas.height = 240;
    const p = {x: 120, y: 120}, radius = 35, seed = 1, angle = -Math.PI * .75;
    const moving = fn => t => fn(ctx, p, radius, seed, angle, 1, t);
    const beetlePose = (t, summoned = false) =>
      beetle.drawBeetle(ctx, "./assets/beetle.svg", p, radius, seed, angle, 1, t, {summoned});
    const larvaPose = role => t => larva.drawFireflyLarva(ctx, p, radius, seed, angle, 1, t, role);
    const cases = {bee: moving(bee.drawBee), beetle: beetlePose, crab: moving(crab.drawCrab),
      spider: moving(spider.drawSpider), queen: moving(garden.drawQueenAnt), soldier: moving(soldier.drawSoldierAnt),
      firefly: moving(garden.drawFirefly), jelly: t => jelly.drawJellyfish(ctx, p, radius, seed, t),
      larvaHead: larvaPose(0), larvaThorax: larvaPose(1)};
    const capture = draw => {
      ctx.clearRect(0, 0, 240, 240);
      draw();
      return ctx.getImageData(0, 0, 240, 240).data;
    };
    const opaque = data => data.reduce((n, value, i) => n + (i % 4 === 3 && value > 128), 0);
    const changed = (a, b) => a.reduce((n, value, i) => n + (Math.abs(value - b[i]) > 16), 0);
    const stats = {};
    for (const [name, draw] of Object.entries(cases)) {
      const before = capture(() => draw(0));
      const after = capture(() => draw(.09));
      stats[name] = {painted: opaque(before), moved: changed(before, after)};
    }
    const beetleNormal = capture(() => beetlePose(.09));
    const beetleSummoned = capture(() => beetlePose(.09, true));
    const spots = id => capture(() => ladybug.drawNormalLadybug(ctx, p, radius, id, angle));
    const pollen = capture(() => bee.drawPollen(ctx, p, radius, seed, 0));
    // Applying entity opacity to overlapping paths individually makes cold frames too dark.
    const {createReferenceTexture} = await import("/src/reference_textures.js");
    const {drawSpriteImage} = await import("/src/sprite_raster_cache.js");
    const storm = createReferenceTexture("./assets/sandstorm.svg", {width: 103, height: 103});
    ctx.globalAlpha = .47;
    const faded = capture(() => drawSpriteImage(ctx, storm, 0, 0, 103, 103));
    const expected = capture(() => ctx.drawImage(storm, 0, 0, 103, 103));
    if (faded.some((value, i) => value !== expected[i])) throw Error("faded sprite was not composited as one image");
    return {stats, palette: changed(beetleNormal, beetleSummoned), spots: changed(spots(1), spots(9)), pollen: opaque(pollen)};
  });
  for (const [name, {painted, moved}] of Object.entries(results.stats)) {
    assert.ok(painted > 200, `${name} should paint a body: ${painted}`);
    assert.ok(moved > 30, `${name} should animate its limbs: ${moved}`);
  }
  assert.ok(results.palette > 500, "summoned beetle retains its distinct palette");
  assert.ok(results.spots > 100, "ladybug spots still vary by seed");
  assert.ok(results.pollen > 100, "single pollen grain is visible");
  assert.deepEqual(svgRequests, [], "no SVG network requests during sprite preparation or rendering");
  console.log("PASS all animated sprite textures render and animate without SVG requests");
} finally {
  await browser.close();
}
