// Geometry runs in Node; --browser adds real CSS cascade and native touch scrolling.
import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import { resolve, extname, sep } from "node:path";
import { fileURLToPath } from "node:url";
import { setTimeout as delay } from "node:timers/promises";
import { calculateUiLayout } from "../web/src/ui_layout.js";

const sizes = [[390, 844], [844, 390], [320, 568], [568, 320], [720, 360]];
for (const [width, height] of sizes) for (const count of [5, 10, 16, 32]) {
  for (const collapsed of [false, true]) for (const insets of [{}, { top: 24, right: 24, bottom: 20, left: 24 }]) {
    const layout = calculateUiLayout({ mobile: true, width, height, primaryCount: count, secondaryCount: count + 1, collapsed, insets });
    const { loadout: slots, panel, action, inventoryDock: dock } = layout;
    assert.ok(slots.primary >= 44 && slots.secondary >= 44, "both rows have 44px targets");
    assert.equal(slots.primaryCount, count);
    assert.equal(slots.secondaryCount, Math.min(32, count + 1));
    for (const [size, gap, total, n] of [[slots.primary, slots.primaryGap, slots.primaryWidth, slots.primaryCount],
      [slots.secondary, slots.secondaryGap, slots.secondaryWidth, slots.secondaryCount]]) {
      const lastLeftAtEnd = (n - 1) * (size + gap) - Math.max(0, total - slots.width);
      assert.ok(lastLeftAtEnd >= 0 && lastLeftAtEnd + size <= slots.width + 1e-6, "last whole slot can scroll into view");
    }
    assert.ok(slots.x + slots.width + 48 <= width - layout.safe.right, "collapse control stays on screen");
    if (width > height) assert.ok(slots.x + slots.width + 48 < width - panel.mobilePadding.right - action.width,
      "landscape actions cannot cover either slot row");
    assert.equal(panel.fullWidth, width); assert.equal(panel.fullHeight, height);
    assert.ok(dock.x >= layout.safe.left && dock.x + dock.width <= width - layout.safe.right);
    assert.equal(dock.height, slots.primary + slots.rowGap + slots.secondary, "inventory always exposes both rows");
    assert.ok(dock.clearance >= dock.bottom + dock.height + 8, "inventory reserves the complete dock and a gap");
    if (panel.splitCraft) assert.ok((panel.contentWidth - 16) / 2 - panel.craftActionWidth - 8 >= panel.craftOrbitRadius * 2 + panel.craftCardSize,
      "craft orbit fits beside its action button");
  }
}
const phone = calculateUiLayout({ mobile: true, width: 390, height: 844 });
assert.equal(phone.loadout.primary, 61.6); assert.equal(phone.loadout.secondary, 44);
assert.ok(phone.loadout.scroll);
console.log("PASS mobile 44px hit targets, 5/10/16/32 slots, last-slot reachability, collapse, safe areas and landscape action separation");

if (process.argv.includes("--browser")) {
  const { chromium } = await import("../build/render-qa/node_modules/playwright-core/index.mjs");
  const webRoot = fileURLToPath(new URL("../web", import.meta.url));
  const original = await readFile(resolve(webRoot, "index.html"), "utf8");
  const section = id => original.match(new RegExp(`<section\\s+id="${id}"[\\s\\S]*?</section>`))[0];
  const fixture = `<!doctype html><html><head><meta name="viewport" content="width=device-width,initial-scale=1">
    ${["styles", "mobile", "layout", "ui_theme"].map(name => `<link rel="stylesheet" href="/${name}.css">`).join("")}
    </head><body class="florr-ui mobile-ui"><div class="quick-actions"><button class="quick-action"><kbd>Z</kbd></button></div>
    ${["slotsPanel", "craftPanel", "talentPanel", "backpackPanel", "settingsPanel", "codexPanel"].map(section).join("")}</body></html>`;
  const browser = await chromium.launch({ headless: true,
    executablePath: process.env.FLORRBT_BROWSER_EXECUTABLE || "C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe" });
  try {
    const page = await browser.newPage({ viewport: { width: 390, height: 844 }, hasTouch: true, isMobile: true });
    const errors = [];
    page.on("pageerror", error => errors.push(String(error)));
    await page.route("**/*", async route => {
      const url = new URL(route.request().url());
      if (url.hostname !== "mobile.local") return route.abort();
      if (url.pathname === "/") return route.fulfill({ contentType: "text/html", body: fixture });
      const path = resolve(webRoot, "." + decodeURIComponent(url.pathname));
      if (!path.startsWith(webRoot + sep)) return route.abort();
      try { return route.fulfill({ body: await readFile(path), contentType: ({ ".css": "text/css", ".js": "application/javascript",
        ".json": "application/json", ".svg": "image/svg+xml", ".ttf": "font/ttf" })[extname(path)] }); }
      catch { return route.fulfill({ status: 404, body: "Missing fixture resource" }); }
    });
    await page.goto("http://mobile.local/");
    await page.evaluate(async () => {
      const { calculateUiLayout, writeUiLayoutVariables } = await import("/src/ui_layout.js");
      const { initI18n } = await import("/src/i18n.js"); await initI18n("en");
      const { createMobileControls, revealMobileSlot } = await import("/src/mobile_controls.js");
      const { bindTouchLongPress } = await import("/src/touch_gestures.js");
      const { createMobileEquipmentSelection } = await import("/src/mobile_equipment.js");
      window.qa = { selected: 9, holds: 0, taps: 0, craft: [], collapsed: false, revealMobileSlot, actions: [], slotActions: [], equips: [], context: 1 };
      qa.equipment = createMobileEquipmentSelection({ context: () => qa.context,
        canEdit: () => document.body.classList.contains("mobile-inventory-open"), hasItem: () => true,
        equip: (index, item) => qa.equips.push({ index, item }) });
      qa.sync = () => {
        qa.layout = calculateUiLayout({ width: innerWidth, height: innerHeight, mobile: true, primaryCount: 10, collapsed: qa.collapsed });
        writeUiLayoutVariables(document.documentElement, qa.layout);
        document.body.classList.toggle("loadout-overflow", qa.layout.loadout.scroll);
        document.body.classList.toggle("slots-collapsed", qa.collapsed);
      };
      document.getElementById("slotsPanel").classList.remove("hidden");
      for (const id of ["primarySlots", "secondarySlots"]) {
        const row = document.getElementById(id); row.style.setProperty("--slot-count", "10");
        for (let i = 0; i < 10; i++) {
          const button = document.createElement("button"); button.className = "slot empty";
          button.classList.toggle("selected", i === qa.selected); button.textContent = String(i + 1);
          button.addEventListener("click", () => { qa.taps++; if (id === "primarySlots") qa.equipment.selectSlot(i); });
          bindTouchLongPress(button, () => {
            qa.holds++;
            qa.controls.showSlotActions({ title: "Basic", onSwap: () => qa.slotActions.push("swap"), onRemove: () => qa.slotActions.push("remove") });
          }); row.append(button);
        }
      }
      qa.controls = createMobileControls({ isUiTarget: () => true, onLayoutChange: qa.sync, onAction: (...args) => qa.actions.push(args) });
      qa.controls.setMode("on"); qa.controls.setEnabled(true); qa.sync();
      const { createCraftMatrix } = await import("/src/craft_matrix.js");
      qa.matrix = createCraftMatrix({ root: document.getElementById("craftList"), Observer: null,
        createStack: item => { const el = document.createElement("div"); el.className = "petal-stack"; el.textContent = item.name; return el; },
        visualKey: item => item.key, describe: item => item.name, formatCount: () => "10", attachTooltip() {}, clearTooltip() {}, vanish() {},
        select: (type, rarity, options) => qa.craft.push({ type, rarity, all: !!options?.all }) });
      qa.matrix.render(Array.from({ length: 90 }, (_, i) => ({ key: String(i), name: String(i), petalType: i, rarity: i % 9 + 1,
        count: 10, baseCount: 10, lit: true })), { columns: 9 });
      for (const id of ["inventoryList", "settingsList", "codexGrid"]) {
        const list = document.getElementById(id);
        if (list) for (let i = 0; i < 40; i++) { const item = document.createElement("div"); item.textContent = String(i); item.style.height = "52px"; list.append(item); }
      }
      const inventoryItem = document.getElementById("inventoryList").firstElementChild;
      inventoryItem.addEventListener("click", () => {
        qa.equipment.selectItem({ petalType: 1, rarity: 1 });
        document.getElementById("backpackPanel").dataset.mobileInstruction = "Basic — Tap a slot to equip";
      });
      const { createTalentTree } = await import("/src/ui_talents.js");
      qa.talentRequests = [];
      qa.tree = createTalentTree({ panel: document.getElementById("talentPanel"), viewport: document.getElementById("talentTree"),
        points: document.getElementById("talentPoints"), getState: () => ({ authenticated: true, talentPoints: 1000, talents: [] }),
        request: (...args) => { qa.talentRequests.push(args); return true; } });
      await document.fonts.ready;
    });
    const cdp = await page.context().newCDPSession(page);
    const touch = (type, x = 0, y = 0) => cdp.send("Input.dispatchTouchEvent", { type,
      touchPoints: type === "touchEnd" || type === "touchCancel" ? [] : [{ x, y, id: 1, radiusX: 2, radiusY: 2 }] });
    async function swipe(selector, dx, dy) {
      const box = await page.locator(selector).boundingBox();
      const x = box.x + Math.min(box.width * .7, box.width - 12), y = box.y + Math.min(box.height * .7, box.height - 12);
      await touch("touchStart", x, y);
      for (let step = 1; step <= 12; step++) { await touch("touchMove", x + dx * step / 12, y + dy * step / 12); await delay(16); }
      await touch("touchEnd"); await delay(250);
    }
    assert.equal(await page.locator(".quick-action kbd").evaluate(el => getComputedStyle(el).display), "none");
    for (const rowId of ["primarySlots", "secondarySlots"]) {
      const card = await page.locator(`#${rowId} .slot`).first().boundingBox();
      assert.ok(card.width >= 44 && card.height >= 44);
      await swipe(`#${rowId}`, -150, 0);
      assert.ok(await page.locator(`#${rowId}`).evaluate(el => el.scrollLeft > 40), `${rowId}: native horizontal scroll`);
      // Wait for native momentum scrolling to settle before revealing a slot.
      await page.waitForFunction(id => {
        const row = document.getElementById(id);
        const stable = row.dataset.previousScroll === String(row.scrollLeft);
        row.dataset.previousScroll = String(row.scrollLeft);
        return stable;
      }, rowId, {polling:80, timeout:3000});
      await page.locator(`#${rowId}`).evaluate(row => qa.revealMobileSlot(row.lastElementChild));
      await page.waitForFunction(id => {
        const row = document.getElementById(id);
        const r = row.getBoundingClientRect(), last = row.lastElementChild.getBoundingClientRect();
        return last.left >= r.left - 1 && last.right <= r.right + 1;
      }, rowId, {timeout:3000});
      assert.equal(await page.locator(`#${rowId} .slot`).count(), 10);
      assert.equal(await page.locator(`#${rowId} .selected`).count(), 1);
    }
    assert.deepEqual(await page.evaluate(() => [qa.holds, qa.taps]), [0, 0], "scroll neither swaps nor long-presses");
    await page.evaluate(() => { qa.collapsed = true; qa.sync(); });
    assert.equal(await page.locator("#secondarySlots").evaluate(el => el.getBoundingClientRect().height), 0);
    await page.evaluate(() => { qa.collapsed = false; qa.sync(); document.getElementById("craftPanel").classList.add("open"); });
    await delay(250);
    const craftBounds = await page.locator("#craftPanel").boundingBox();
    assert.equal(craftBounds.width, 390); assert.equal(craftBounds.height, 844);
    await swipe("#craftList", -140, 0);
    assert.ok(await page.locator("#craftList").evaluate(el => el.scrollLeft > 50), "craft swipes horizontally from cards");
    await swipe("#craftList", 0, -140);
    assert.ok(await page.locator("#craftList").evaluate(el => el.scrollTop > 50), "craft still scrolls vertically");
    assert.equal(await page.evaluate(() => qa.craft.length), 0, "scroll cannot stage ingredients");
    await page.locator("#craftList").evaluate(el => { el.scrollTop = 0; el.scrollLeft = 0; }); await delay(200);
    const firstCell = await page.locator(".craft-matrix-cell").first().boundingBox();
    await touch("touchStart", firstCell.x + 26, firstCell.y + 26); await delay(550); await touch("touchEnd"); await delay(100);
    assert.deepEqual(await page.evaluate(() => qa.craft), [{ type: 0, rarity: 1, all: true }], "long press remains one deliberate all-stack action");
    await delay(1100);
    await touch("touchStart", firstCell.x + 26, firstCell.y + 26); await delay(30); await touch("touchEnd"); await delay(100);
    assert.equal(await page.evaluate(() => qa.craft.at(-1).all), false, "short tap still stages normally");
    for (const [width, height] of sizes) {
      await page.setViewportSize({ width, height }); await page.evaluate(() => qa.sync()); await delay(100);
      const geometry = await page.evaluate(() => {
        const r = id => { const b = document.getElementById(id).getBoundingClientRect(); return { x: b.x, y: b.y, right: b.right, bottom: b.bottom, width: b.width, height: b.height }; };
        return { panel: r("craftPanel"), list: r("craftList"), stage: r("craftStage"), button: r("craftOnceBtn") };
      });
      assert.equal(geometry.panel.width, width); assert.equal(geometry.panel.height, height);
      assert.ok(geometry.list.width > 0 && geometry.list.height >= 52);
      assert.ok(geometry.list.right <= width + 1 && geometry.button.right <= width + 1);
      assert.ok(geometry.button.height >= 44);
      for (const id of ["backpackPanel", "settingsPanel", "codexPanel", "talentPanel"]) {
        const bounds = await page.locator(`#${id}`).evaluate(panel => {
          const rect = panel.getBoundingClientRect(), close = panel.querySelector(".panel-close").getBoundingClientRect();
          return { x: rect.x, y: rect.y, width: rect.width, height: rect.height, closeWidth: close.width, closeHeight: close.height };
        });
        assert.deepEqual([bounds.x, bounds.y, bounds.width, bounds.height], [0, 0, width, height], `${id} fullscreen geometry`);
        assert.ok(bounds.closeWidth >= 44 && bounds.closeHeight >= 44, `${id} close target`);
      }
      const inventory = await page.locator("#inventoryList").evaluate(list => {
        const r = list.getBoundingClientRect(); return { height: r.height, bottom: r.bottom };
      });
      assert.ok(inventory.height >= 100 && inventory.bottom <= height, "inventory list fills remaining panel space");
    }
    // A real inventory dock must receive hits above the fullscreen backpack,
    // retain both existing rows, and leave the last inventory item unobscured.
    await page.evaluate(() => {
      document.getElementById("craftPanel").classList.remove("open");
      document.getElementById("backpackPanel").classList.add("open");
      document.getElementById("backpackPanel").dataset.mobileInstruction = "Select a petal, then tap a slot";
      document.body.classList.add("mobile-inventory-open");
      qa.controls.setBlocked(true);
      qa.collapsed = true; qa.sync();
      qa.originalSlots = [...document.querySelectorAll(".slot")];
    });
    for (const [width, height] of sizes) {
      await page.setViewportSize({ width, height }); await page.evaluate(() => qa.sync()); await delay(100);
      const dockState = await page.evaluate(() => {
        qa.controls.setBlocked(true);
        const panel = document.getElementById("slotsPanel"), box = panel.getBoundingClientRect();
        const list = document.getElementById("inventoryList"); list.scrollTop = list.scrollHeight;
        const last = list.lastElementChild.getBoundingClientRect();
        const rows = ["primarySlots", "secondarySlots"].map(id => {
          const row = document.getElementById(id); qa.revealMobileSlot(row.lastElementChild);
          const r = row.lastElementChild.getBoundingClientRect(), x = r.x + r.width / 2, y = r.y + r.height / 2;
          return { width: r.width, height: r.height, hit: document.elementFromPoint(x, y)?.closest(".slot") === row.lastElementChild };
        });
        return { rows, x: box.x, right: box.right, bottom: box.bottom, top: box.top, listBottom: list.getBoundingClientRect().bottom,
          listHeight: list.clientHeight, lastBottom: last.bottom, sameSlots: qa.originalSlots.every((slot, index) => slot === document.querySelectorAll(".slot")[index]),
          collapseHidden: getComputedStyle(document.getElementById("slotCollapseBtn")).display === "none" };
      });
      assert.ok(dockState.rows.every(row => row.width >= 44 && row.height >= 44 && row.hit), "both dock rows receive actual pointer hits");
      assert.ok(dockState.x >= 0 && dockState.right <= width && dockState.bottom <= height);
      assert.ok(dockState.listBottom + 7 <= dockState.top && dockState.lastBottom <= dockState.listBottom + 1,
        "last inventory item scrolls above the entire dock");
      assert.ok(dockState.listHeight >= 52, "instruction leaves room for a complete inventory item");
      assert.ok(dockState.sameSlots && dockState.collapseHidden, "dock retains nodes and temporarily exposes the collapsed secondary row");
    }
    await page.setViewportSize({ width: 390, height: 844 }); await page.evaluate(() => qa.sync()); await delay(100);
    await page.locator("#inventoryList").evaluate(list => { list.scrollTop = 0; });
    await page.locator("#inventoryList > div").first().tap();
    assert.equal(await page.locator("#backpackPanel").evaluate(panel => getComputedStyle(panel, "::before").content), '"Basic — Tap a slot to equip"',
      "mobile instruction comes from parent dataset through attr()");
    assert.equal(await page.locator("#backpackPanel").evaluate(panel => getComputedStyle(panel, "::before").borderTopWidth), "0px",
      "instruction is plain text without a highlight frame");
    for (const id of ["primarySlots", "secondarySlots"]) {
      await page.locator(`#${id}`).evaluate(row => { row.scrollLeft = 0; });
      await swipe(`#${id}`, -150, 0);
      assert.ok(await page.locator(`#${id}`).evaluate(row => row.scrollLeft > 40), "dock still supports native horizontal scrolling");
    }
    const dockSlot = await page.locator("#primarySlots").evaluate(row => {
      qa.revealMobileSlot(row.lastElementChild); const r = row.lastElementChild.getBoundingClientRect();
      return { x: r.x + r.width / 2, y: r.y + r.height / 2 };
    });
    const tapsBeforeDock = await page.evaluate(() => qa.taps);
    await touch("touchStart", dockSlot.x, dockSlot.y); await delay(30); await touch("touchEnd"); await delay(100);
    assert.equal(await page.evaluate(() => qa.taps), tapsBeforeDock + 1, "a dock tap reaches the existing slot handler");
    assert.deepEqual(await page.evaluate(() => qa.equips), [{ index: 9, item: { petalType: 1, rarity: 1 } }],
      "item tap followed by a dock tap uses the parent equipment selection module");
    await page.locator("#inventoryList > div").first().tap(); await page.evaluate(() => qa.context++);
    await touch("touchStart", dockSlot.x, dockSlot.y); await delay(30); await touch("touchEnd");
    assert.equal(await page.evaluate(() => qa.equips.length), 1, "changed context cannot equip stale pending item");
    const holdsBeforeDock = await page.evaluate(() => qa.holds);
    await touch("touchStart", dockSlot.x, dockSlot.y); await delay(550); await touch("touchEnd");
    assert.equal(await page.evaluate(() => qa.holds), holdsBeforeDock + 1, "the same slot retains long press");
    assert.ok(await page.locator(".mobile-controls").evaluate(root => root.classList.contains("gameplay-blocked")), "dock hold opens while gameplay is blocked");
    await page.evaluate(() => qa.controls.setBlocked(true));
    assert.ok(await page.locator(".mobile-slot-menu .mobile-menu-button").first().evaluate(button => {
      const r = button.getBoundingClientRect(); return document.elementFromPoint(r.x + r.width / 2, r.y + r.height / 2) === button;
    }), "slot action menu stays above backpack");
    await page.locator(".mobile-slot-menu .mobile-menu-button").first().tap();
    assert.deepEqual(await page.evaluate(() => qa.slotActions), ["swap"], "blocked dock swap callback works");
    assert.deepEqual(await page.evaluate(() => qa.actions), [], "opening dock menu never sends gameplay actions");
    for (const id of ["craftPanel", "talentPanel", "settingsPanel", "codexPanel"]) {
      await page.locator(`#${id}`).evaluate(panel => panel.classList.add("open"));
      assert.equal(await page.locator("#slotsPanel").evaluate(panel => getComputedStyle(panel).visibility), "hidden",
        "another panel hides the dock even before parent clears the inventory flag");
      await page.locator(`#${id}`).evaluate(panel => panel.classList.remove("open"));
    }
    await touch("touchStart", dockSlot.x, dockSlot.y); await delay(550); await touch("touchEnd");
    assert.equal(await page.locator(".mobile-slot-menu.hidden").count(), 0, "menu open before parent closes inventory");
    await page.evaluate(() => {
      document.getElementById("backpackPanel").classList.remove("open");
      qa.controls.closeSlotActions(); qa.equipment.reset();
    });
    assert.equal(await page.locator("#slotsPanel").evaluate(panel => getComputedStyle(panel).visibility), "hidden", "closing backpack hides stale dock flag");
    await page.evaluate(() => document.body.classList.remove("mobile-inventory-open"));
    assert.equal(await page.locator(".mobile-slot-menu.hidden").count(), 1);
    assert.equal(await page.locator(".mobile-slot-menu .mobile-menu-button").count(), 0, "parent close removes old action callbacks");
    assert.equal(await page.locator(".mobile-controls.menu-open").count(), 0, "closed inventory cannot leave menu input lock behind");
    assert.equal(await page.locator("#secondarySlots").evaluate(row => row.getBoundingClientRect().height), 0, "gameplay collapse state survives dock closure");
    assert.equal(await page.locator("#primarySlots .selected").count(), 1);
    await page.evaluate(() => qa.controls.setBlocked(false));
    const normalSlot = await page.locator("#primarySlots").evaluate(row => {
      qa.revealMobileSlot(row.lastElementChild); const r = row.lastElementChild.getBoundingClientRect();
      return { x: r.x + r.width / 2, y: r.y + r.height / 2 };
    });
    await touch("touchStart", normalSlot.x, normalSlot.y); await delay(550); await touch("touchEnd");
    await page.locator(".mobile-slot-menu .mobile-menu-button").nth(1).tap();
    assert.deepEqual(await page.evaluate(() => qa.slotActions), ["swap", "remove"], "ordinary primary slot long press still removes");
    await page.setViewportSize({ width: 720, height: 360 }); await page.evaluate(() => { qa.collapsed = false; qa.sync(); });
    await page.evaluate(() => {
      document.getElementById("craftPanel").classList.remove("open");
      document.getElementById("talentPanel").classList.add("open"); qa.tree.render();
    }); await delay(250);
    assert.doesNotMatch(await page.locator(".talent-help").textContent(), /Ctrl|scroll/);
    const glyph = await page.locator(".talent-icon").first().innerHTML();
    assert.ok(glyph.length > 0, "native talent glyph retained");
    const graphBefore = await page.locator(".talent-graph").getAttribute("style");
    await swipe("#talentTree", -130, -30);
    assert.notEqual(await page.locator(".talent-graph").getAttribute("style"), graphBefore, "touch rotates the retained graph");
    assert.equal(await page.evaluate(() => qa.talentRequests.length), 0, "rotating cannot learn a node");
    assert.equal(await page.locator(".talent-icon").first().innerHTML(), glyph);
    await delay(1400);
    const nodePoint = await page.evaluate(() => {
      const view = document.getElementById("talentTree").getBoundingClientRect();
      for (const node of document.querySelectorAll(".talent-node.available")) {
        const r = node.getBoundingClientRect();
        if (r.left > view.left && r.right < view.right && r.top > view.top && r.bottom < view.bottom)
          return { x: r.x + r.width / 2, y: r.y + r.height / 2 };
      }
    });
    assert.ok(nodePoint, "a complete native talent node is available to touch");
    await touch("touchStart", nodePoint.x, nodePoint.y); await delay(100);
    assert.equal(await page.locator(".talent-node.holding").count(), 1);
    assert.match(await page.locator(".talent-help").textContent(), /Hold.*learn/);
    assert.equal(await page.locator(".talent-node.holding .talent-hold-ring").evaluate(el => getComputedStyle(el).animationName), "talent-hold-ring");
    await touch("touchCancel"); await delay(600);
    assert.equal(await page.evaluate(() => qa.talentRequests.length), 0, "cancelling touch cannot learn a talent");
    await touch("touchStart", nodePoint.x, nodePoint.y); await delay(600); await touch("touchEnd");
    assert.equal(await page.evaluate(() => qa.talentRequests.length), 1);
    assert.equal(await page.locator("#talentPanel").getAttribute("aria-busy"), "true");
    assert.equal(await page.locator(".talent-node.owned").count(), 0, "wait for the authoritative talent response");
    assert.deepEqual(errors, []);
    console.log("PASS browser: slots and inventory dock receive touch/scroll/hold; list clears dock; other panels hide dock; selected slots persist; craft X/Y scroll; portrait/landscape panels; native talent rotation");
  } finally { await browser.close(); }
}
