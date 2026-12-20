// Exercise the actual codex view with fake DOM/dependencies; no browser or
// app bootstrap. The existing UI module still belongs to a legacy cycle.
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import vm from "node:vm";
import { createVirtualRows } from "../web/src/virtual_rows.js";
import { createMockDOM } from "./mock_virtual_dom.mjs";
import * as ids from "../web/src/game_ids.js";
import { EXPANSION_MOBS } from '../web/src/expansion_content.js';
import { MOB_IDS } from '../web/src/generated_ids.js';
import { nazarGuardSeconds } from '../web/src/expansion_petal_info.js';
import { renderMobStats } from '../web/src/mob_info_view.js';

const env = createMockDOM();
const { element } = env;
const dom = Object.fromEntries(["codexBtn", "codexDetail", "codexGrid", "codexPanel"].map(key => [key, element()]));
dom.codexDetail.className = 'codex-detail';
dom.codexGrid.className = 'codex-grid';
dom.codexGrid.clientHeight = 600;
env.document.body.appendChild(dom.codexPanel);
dom.codexPanel.appendChild(dom.codexGrid);
env.document.body.appendChild(dom.codexDetail);
const scrollbar = element();
scrollbar.className = "custom-scrollbar";
dom.codexGrid.appendChild(scrollbar);
const state = { authenticated: true, codexOpen: true, codex: new Map(), codexLoot: new Map() };
let language = "en";
const scope = {
  ui: { panelManager: { panels: new Map(), closeGroup() {}, noteOpen() {} } },
  mobInfo: { subscribe() {}, select() {}, clearSelection() {}, get() { return { status: 'loading' }; } },
  renderMobStats: (container, result, translate) => renderMobStats(container, result, translate, env.document),
  createVirtualRows: options => createVirtualRows({ ...env.options, ...options }),
  nazarGuardSeconds,
  mobPresentations: new Map(EXPANSION_MOBS.map(entry => [MOB_IDS[entry.key], entry])),
  presentationImage: entry => ({ src: entry.asset, complete: false }),
  setTimeout, clearTimeout,
  ...ids, dom, state, document: env.document, window: { innerWidth: 1920, innerHeight: 1080 },
  MobNames: {}, mobTypeName: type => `${language} Mob ${type}`, rarityName: rarity => `R${rarity}`,
  rarityColor: () => "#ffff00", translationSlug: name => name.toLowerCase(), t: key => key,
  assetImage: src => ({ src, complete: false }), petalBaseImage: rarity => ({ src: `rarity_${rarity}.svg` }),
  assignVisualImage(target, resource) { target.visualResource = resource; target.src = resource.src; },
  makePetalStack: () => element(), formatShortCount: String,
  toggleBackpack() {}, toggleCraft() {}, toggleSettings() {}, toggleTalent() {}, updateQuickActionButtons() {},
  transitionPanel(el, visible) { el.classList.toggle("open", visible); el.setAttribute("aria-hidden", String(!visible)); },
  setAnimatedVisibility: (el, visible) => el.classList.toggle("hidden", !visible),
};
const source = readFileSync(new URL("../web/src/ui_codex.js", import.meta.url), "utf8")
  .replace(/^import[\s\S]*?from "[^"]+";\r?\n/gm, "").replace(/^export /gm, "");
const codex = vm.runInNewContext(`${source}\n;({renderCodexPanel, codexKillCount, codexKey, moveCodexDetail, toggleCodex, codexRarityOrder, codexMobOrder})`, scope);
const common = ids.rarityDisplayOrder[0], mob = ids.beetleType;
const key = codex.codexKey(mob, common);
state.codex.set(key, 1);
codex.renderCodexPanel(); env.drain();
assert.equal(dom.codexGrid.children.length, codex.codexRarityOrder.length + 1);
assert.equal(scrollbar.parentElement, dom.codexGrid, "rendering must not delete the managed scrollbar");
assert.equal(dom.codexGrid.style["--codex-columns"], String(codex.codexRarityOrder.length));
const cell = dom.codexGrid.children.find(cell => cell.dataset.rarity === String(common));
assert.ok(cell.querySelector(".card-icon-layer"), "first-load SVG must mount even before decoding");
const image = cell.querySelector(".card-bg-layer");
dom.codexGrid.scrollTop = 90;
state.codex.set(key, 4); codex.renderCodexPanel(); env.drain();
assert.equal(dom.codexGrid.children.find(el => el === cell), cell);
assert.equal(cell.querySelector(".card-bg-layer"), image);
assert.equal(dom.codexGrid.scrollTop, 90);
assert.equal(cell.querySelector(".petal-count").textContent, "x4");
assert.equal(scrollbar.parentElement, dom.codexGrid);
state.codex.set(codex.codexKey(mob, ids.rarityExpensive), 3);
assert.equal(codex.codexKillCount(mob, common), 4, 'expensive kills are not merged into common');
assert.equal(codex.codexKillCount(mob, ids.rarityExpensive), 3, 'expensive remains queryable but is not a codex column');
// Add and remove a whole row, not only a count: reordering must preserve
// both existing cards and the overlay scrollbar alongside the grid cells.
const otherKey = codex.codexKey(ids.beeType, common);
state.codex.set(otherKey, 3); codex.renderCodexPanel(); env.drain();
assert.equal(dom.codexGrid.children.length, codex.codexRarityOrder.length * 2 + 1);
assert.equal(cell.querySelector(".card-bg-layer"), image);
assert.equal(scrollbar.parentElement, dom.codexGrid);
state.codex.delete(otherKey); codex.renderCodexPanel(); env.drain();
assert.equal(dom.codexGrid.children.length, codex.codexRarityOrder.length + 1);
assert.equal(scrollbar.parentElement, dom.codexGrid);
codex.moveCodexDetail({ target: cell });
const rebuilds = dom.codexDetail.replacements;
for (let i = 0; i < 30; i++) codex.moveCodexDetail({ target: cell });
assert.equal(dom.codexDetail.replacements, rebuilds, "pointer movement must not rebuild loot cards");
language = "zh"; codex.moveCodexDetail({ target: cell });
assert.equal(dom.codexDetail.replacements, rebuilds + 1);
codex.moveCodexDetail({ target: dom.codexPanel });
codex.moveCodexDetail({ target: dom.codexDetail });
await new Promise(resolve => setTimeout(resolve, 200));
assert(!dom.codexDetail.classList.contains('hidden'), '浮窗里的鼠标事件会冒泡到面板，不能触发延迟关闭');
const drops = Array.from({ length: 11 }, (_, index) => ({ petalType: 4, dropRarity: index + 1, dropRate: .01 * (index + 1) }));
state.codexLoot.set(key, drops);
codex.moveCodexDetail({ target: cell });
const lootGroup = dom.codexDetail.children.find(el => el.className === 'codex-loot').children[0];
assert.equal(lootGroup.children.length, drops.length);
for (const item of lootGroup.children) {
  assert.equal(item.children.length, 2, '卡片和概率一起换行，不能分成两个独立的网格');
  assert.match(item.children[1].textContent, /^\d+\.\d%$/);
}
codex.toggleCodex(false);
assert.ok(dom.codexDetail.classList.contains("hidden"));
state.codex.clear(); codex.toggleCodex(true); codex.renderCodexPanel(); env.drain();
assert.equal(dom.codexGrid.children.length, 1);
assert.equal(dom.codexGrid.children[0], scrollbar, "clearing kills must remove only cards");
state.codex.set(key, 8); codex.renderCodexPanel(); env.drain();
assert.equal(dom.codexGrid.children.length, codex.codexRarityOrder.length + 1);
assert.equal(scrollbar.parentElement, dom.codexGrid, "gallery must keep scrolling after becoming empty and refilling");

const css = readFileSync(new URL("../web/styles.css", import.meta.url), "utf8");
const rule = selector => css.slice(css.indexOf(`${selector} {`)).split("}", 1)[0];
assert.match(rule(".codex-cell"), /overflow:\s*visible\s*;/, "rotated kill counts must not be clipped by their card");
assert.match(rule(".codex-grid"), /padding:\s*10px 16px 6px 4px\s*;/, "first-row/last-column counts need scroll-edge clearance");
assert.match(rule(".codex-grid"), /grid-template-columns:\s*repeat\(var\(--codex-columns/);
assert.match(rule(".codex-cell > .petal-count"), /top:\s*2px\s*;/);
assert.match(rule(".codex-cell > .card-bg-layer"), /width:\s*110%\s*;/, "card SVG transparent margins must not shrink occupied cells");
assert.match(rule(".codex-cell > .card-bg-layer"), /clip-path:\s*inset\(/, "round the artwork, not the count container");
const panel = rule(".game-panel.codex-panel");
assert.match(panel, /--game-panel-background:\s*var\(--florr-yellow-surface\)\s*;/);
assert.match(css, /--florr-yellow-surface:\s*#[0-9a-f]{6}\s*;/i);
assert.match(panel, /--game-panel-well:\s*var\(--game-panel-background\)\s*;/, "no second gold/brown panel behind the grid");
assert.match(rule(".game-panel.codex-panel .panel-title > span"), /-webkit-text-stroke:\s*2px #202020/);
assert.match(rule(".codex-grid .custom-scrollbar-thumb"), /box-shadow:\s*none/);
// Run the actual codex and shared row module at a narrow phone viewport.
state.codex.clear(); codex.renderCodexPanel(); env.drain();
dom.codexGrid.clientHeight = 180; dom.codexGrid.scrollTop = 0;
env.resize(); env.drain();
for (const type of codex.codexMobOrder) state.codex.set(codex.codexKey(type, common), 3);
codex.renderCodexPanel();
assert.equal(dom.codexGrid.querySelectorAll('.codex-cell').length, 0, 'opening does not build every rarity card synchronously');
env.tick(); assert.equal(dom.codexGrid.querySelectorAll('.codex-cell').length, 8, 'codex shares the eight-card frame bound');
env.drain();
const phoneCells = dom.codexGrid.querySelectorAll('.codex-cell');
assert.equal(phoneCells.length, 5 * codex.codexRarityOrder.length, 'four visible rows and one overscan row');
assert(phoneCells.length < codex.codexMobOrder.length * codex.codexRarityOrder.length);
const phoneFirst = phoneCells[0], phoneImage = phoneFirst.querySelector('.card-icon-layer');
const phoneType = Number(phoneFirst.dataset.mobType);
assert.match(phoneImage.src, /\.svg$/, 'native image URLs are kept');
const unlocked = phoneCells[1], unlockedKey = codex.codexKey(phoneType, Number(unlocked.dataset.rarity));
state.codex.set(unlockedKey, 5); codex.renderCodexPanel();
assert.equal(unlocked.dataset.killCount, '0', 'new native artwork stays in the scheduled budget');
env.drain(); assert.equal(unlocked.querySelector('.petal-count').textContent, 'x5');
state.codex.delete(unlockedKey); codex.renderCodexPanel(); env.drain();
assert(unlocked.classList.contains('empty')); assert.equal(unlocked.children.length, 0);
assert.equal(phoneFirst.querySelector('.card-icon-layer'), phoneImage);
phoneFirst.focus(); const detachments = phoneFirst.removals;
dom.codexGrid.scrollTop = 700; dom.codexGrid.scrollLeft = 96; dom.codexGrid.emit('scroll'); env.drain();
assert(phoneFirst.isConnected); assert.equal(phoneFirst.removals, detachments);
assert(dom.codexGrid.querySelectorAll('.codex-cell').length <= 7 * codex.codexRarityOrder.length + 1);
state.codex.set(codex.codexKey(phoneType, common), 99);
codex.renderCodexPanel(); env.drain();
assert.equal(phoneFirst.querySelector('.petal-count').textContent, 'x99');
assert.equal(dom.codexGrid.scrollTop, 700); assert.equal(dom.codexGrid.scrollLeft, 96);
assert.equal(phoneFirst.querySelector('.card-icon-layer'), phoneImage);
dom.codexGrid.scrollTop = 0; dom.codexGrid.emit('scroll'); env.drain();
assert.equal(dom.codexGrid.querySelectorAll('.codex-cell')[0], phoneFirst);
language = 'ja'; codex.renderCodexPanel(); env.drain();
assert.match(phoneFirst.getAttribute('aria-label'), /^ja /, 'labels update even when kill counts do not change');
assert.equal(phoneFirst.querySelector('.card-icon-layer'), phoneImage);
env.document.body.focus();
dom.codexGrid.scrollTop = 1200; dom.codexGrid.emit('scroll');
assert(env.frames.size > 0); codex.toggleCodex(false);
assert.equal(env.frames.size, 0, 'close cancels pending virtual card preparation immediately');
codex.renderCodexPanel(); env.drain(); assert.equal(env.frames.size, 0);
codex.toggleCodex(true); env.drain();
assert.equal(dom.codexGrid.scrollTop, 1200);
assert.equal(scrollbar.parentElement, dom.codexGrid);
state.codex.clear(); dom.codexGrid.scrollTop = 0; codex.renderCodexPanel(); env.drain();
assert.equal(dom.codexGrid.children.length, 1);
assert.equal(dom.codexGrid.style.gridTemplateRows, 'none');
console.log("PASS codex native SVG, phone row virtualization, eight-card frames, focus/count/scroll reuse, close/resume, existing expansion descriptions, persistent scrollbar and tooltip caching");
