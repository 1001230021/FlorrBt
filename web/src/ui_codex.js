import { dom, state } from "./app_context.js";
import { createVirtualRows } from "./virtual_rows.js";
import { mobInfo } from './codex_mob_info.js';
import { renderMobStats } from './mob_info_view.js';
import { mobPresentations, presentationImage } from './entity_presentation.js';
import { nazarGuardSeconds } from './expansion_petal_info.js';
import {
  antEggMobType,
  antHoleType,
  babyAntType,
  babyFireAntType,
  babyTermiteType,
  bandageBeetleType,
  beeType,
  beetleType,
  bubbleType,
  crabType,
  jellyfishType,
  bumbleBeeType,
  dandelionType,
  dummyType,
  fireAntEggType,
  fireflyType,
  fireflyLarvaType,
  magicFireflyType,
  fireQueenAntType,
  hornetType,
  leafPieceType,
  leafcutterSoldierType,
  mechaFlowerType,
  normalFlowerType,
  normalLadybugType,
  queenAntEggType,
  queenAntType,
  queenFireAntEggType,
  rarityDisplayOrder,
  rockType,
  sandstormType,
  soldierAntType,
  soldierFireAntType,
  soldierTermiteType,
  spiderType,
  summonedBeetleType,
  summonedSoldierAntType,
  termiteEggType,
  termiteOvermindType,
  titanType,
  workerAntType,
  workerFireAntType,
  workerTermiteType,
} from "./game_ids.js";
import { rarityExotic } from "./game_ids.js";
import {
  MobNames,
  mobTypeName,
  rarityColor,
  rarityName,
  translationSlug,
} from "./protocol.js";
import { t } from "./i18n.js";
import {
  assetImage,
  formatShortCount,
  makePetalStack,
  petalBaseImage,
} from "./petal_info.js";
import {
  toggleBackpack,
  toggleCraft,
  toggleSettings,
  toggleTalent,
  updateQuickActionButtons,
} from "./ui_settings.js";
import { setAnimatedVisibility } from "./ui_motion.js";
import { transitionPanel } from "./panel_motion.js";
import { assignVisualImage } from "./visual_assets.js";
import { drawRock } from "./garden_mob_sprite.js";
import { drawFlowerDisc, drawFlowerFace, drawTitanBody, getTitanCoreRadius, getFlowerPalette, stepFlowerFace } from "./flower_renderer.js";

const { codexBtn, codexDetail, codexGrid, codexPanel } = dom;
let detailContentKey = "";
let detailLoot = null;
let detailHideTimer = null;
const proceduralIcons = new Map();
let codexRows = null;
let detailSelection = null;
let detailStats = null;

mobInfo.subscribe(() => {
  if (!detailSelection || !detailStats) return;
  renderMobStats(detailStats, mobInfo.get(detailSelection.mobType, detailSelection.rarity), t);
  positionCodexDetail(detailSelection.cell);
});

function positionCodexDetail(cell) {
  const rect = cell.getBoundingClientRect();
  const detailWidth = codexDetail.offsetWidth || 340;
  let x = rect.right + 8;
  if (x + detailWidth > window.innerWidth - 8) x = Math.max(8, rect.left - detailWidth - 8);
  let y = rect.top;
  if (y + (codexDetail.offsetHeight || 120) > window.innerHeight - 8)
    y = Math.max(8, window.innerHeight - (codexDetail.offsetHeight || 120) - 8);
  codexDetail.style.left = `${x}px`;
  codexDetail.style.top = `${y}px`;
}

function codexMobImage(mobType) {
  const presentation = mobPresentations.get(mobType);
  if (presentation) return presentationImage(presentation);
  const iconName = codexMobIcons[mobType];
  if (iconName) return assetImage(`./assets/${iconName}`);
  if (![rockType, dummyType, titanType].includes(mobType)) return null;
  if (!proceduralIcons.has(mobType)) {
    const canvas = document.createElement('canvas');
    canvas.width = canvas.height = 128;
    const context = canvas.getContext('2d');
    if (!context) return null;
    // 直接复用场景绘制，避免图鉴另造一套外观。
    if (mobType === rockType) drawRock(context, { x: 64, y: 64 }, 52, 16, 52);
    else {
      context.translate(64, 64);
      const options = { titan: mobType === titanType, dummy: mobType === dummyType };
      const palette = getFlowerPalette(options);
      if (options.titan) drawTitanBody(context, 52, palette);
      else drawFlowerDisc(context, 52, palette);
      drawFlowerFace(context, options.titan ? getTitanCoreRadius(52) : 52,
        stepFlowerFace(null, {}, 0), palette, options);
    }
    proceduralIcons.set(mobType, assetImage(canvas.toDataURL()));
  }
  return proceduralIcons.get(mobType);
}

function keepCodexDetail() {
  clearTimeout(detailHideTimer);
  detailHideTimer = null;
}

function scheduleHideCodexDetail() {
  if (detailHideTimer === null) detailHideTimer = setTimeout(hideCodexDetail, 150);
}

export function bindCodexDetailEvents() {
  codexPanel.addEventListener('pointermove', moveCodexDetail);
  codexPanel.addEventListener('pointerdown', event => {
    if (event.pointerType === 'touch') moveCodexDetail(event);
  });
  codexPanel.addEventListener('pointerleave', event => { if (event.pointerType !== 'touch') scheduleHideCodexDetail(); });
  codexDetail.addEventListener('pointerenter', keepCodexDetail);
  codexDetail.addEventListener('pointerleave', event => { if (event.pointerType !== 'touch') scheduleHideCodexDetail(); });
  codexGrid.addEventListener('scroll', hideCodexDetail);
  window.addEventListener('resize', hideCodexDetail);
  document.addEventListener('pointerdown', event => {
    if (!codexPanel.contains(event.target) && !codexDetail.contains(event.target)) hideCodexDetail();
  });
}

export const codexMobOrder = [
  ...mobPresentations.keys(),
  beetleType, bandageBeetleType, normalLadybugType, mechaFlowerType, normalFlowerType,
  soldierAntType, soldierFireAntType, soldierTermiteType, summonedBeetleType,
  summonedSoldierAntType, beeType, hornetType, bumbleBeeType, rockType, bubbleType,
  crabType,
  jellyfishType,
  babyAntType, workerAntType, queenAntType, antHoleType, spiderType, sandstormType, dummyType,
  dandelionType, antEggMobType, fireAntEggType, termiteEggType, queenAntEggType,
  queenFireAntEggType, babyFireAntType, workerFireAntType, fireQueenAntType,
  babyTermiteType, workerTermiteType, termiteOvermindType, leafPieceType,
  leafcutterSoldierType, titanType, fireflyType, magicFireflyType, fireflyLarvaType,
];

// Exotic 与 Common 同阶，击杀数合并到 Common 列。
export const codexRarityOrder = rarityDisplayOrder.filter(
  (rarity) => rarity !== rarityExotic,
);

export function codexKillCount(mobType, rarity) {
  const count = state.codex.get(codexKey(mobType, rarity)) || 0;
  if (rarity === rarityDisplayOrder[0])
    return count + (state.codex.get(codexKey(mobType, rarityExotic)) || 0);
  return count;
}

export function codexMobDescription(mobType, rarity = 0) {
  const fallback = MobNames[mobType] || "Mob" + mobType;
  const description = t(`codex.descriptions.${translationSlug(fallback)}`, {}, {
    defaultValue: "",
  });
  const entry = mobPresentations.get(mobType);
  if (!entry) return description;
  if (entry.key === 'nazar_beetle') return `${description} Guard: ${nazarGuardSeconds(rarity)}s. Super 0.5s; Eternal/Unique 1s; Primordial 3s. Ultra and below, and Exotic: disabled.`.trim();
  const extra = entry.key === 'tomb' ? 'After death, leaves a decorative client-only tomb with no collision. ' : '';
  return `${description} ${extra}Exotic can use all rarity skills; its normal stats are unchanged.`.trim();
}

export function codexKey(mobType, rarity) {
  return (mobType << 8) | rarity;
}

export function toggleCodex(force) {
  if (!state.authenticated && force !== false) return false;
  const next = force !== undefined ? !!force : !state.codexOpen;
  if (next === state.codexOpen) return next;
  state.codexOpen = next;
  transitionPanel(codexPanel, state.codexOpen);
  codexRows?.setVisible(next);
  codexBtn?.setAttribute("aria-pressed", String(state.codexOpen));
  if (state.codexOpen) {
    toggleBackpack(false);
    toggleCraft(false);
    toggleTalent(false);
    toggleSettings(false);
    renderCodexPanel();
    hideCodexDetail();
  } else hideCodexDetail();
  updateQuickActionButtons();
  return state.codexOpen;
}

export function codexKilledMobTypes() {
  const types = new Set();
  for (const key of state.codex.keys()) types.add(key >> 8);
  return codexMobOrder.filter((type) => types.has(type));
}

export function renderCodexPanel() {
  if (!codexGrid) return;
  if (!state.codexOpen) { codexRows?.setVisible(false); return; }
  codexGrid.style.setProperty("--codex-columns", String(codexRarityOrder.length));
  if (!codexRows) codexRows = createVirtualRows({ root: codexGrid, itemClass: "codex-cell card-base",
    isOpen: () => state.codexOpen,
    keyOf: item => `${item.mobType}:${item.rarity}`,
    createGroup: () => ({ element: codexGrid, grid: codexGrid }),
    createItem(item) {
      const cell = document.createElement("button");
      cell.type = "button";
      cell.dataset.codexKey = `${item.mobType}:${item.rarity}`;
      cell.dataset.mobType = String(item.mobType); cell.dataset.rarity = String(item.rarity);
      return { element: cell };
    },
    updateItem: updateCodexCell,
  });
  const items = [];
  const mobTypes = codexKilledMobTypes().sort((a, b) =>
    mobTypeName(a).localeCompare(mobTypeName(b)),
  );
  // 横轴稀有度共 11 列，纵轴按名称排列生物，跳过无击杀记录的行。
  for (const mobType of mobTypes) {
    let anyKill = false;
    for (const rarity of codexRarityOrder) {
      if (codexKillCount(mobType, rarity) > 0) {
        anyKill = true;
        break;
      }
    }
    if (!anyKill) continue;
    for (const rarity of codexRarityOrder) {
      items.push({ mobType, rarity, count: codexKillCount(mobType, rarity) });
    }
  }
  codexRows.setVisible(true);
  codexRows.render([{ key: "codex", items }]);
}

function updateCodexCell(record, { mobType, rarity, count }, prepare) {
  const cell = record.element;
  const label = `${mobTypeName(mobType)} · ${rarityName(rarity)}`;
  if (cell.getAttribute("aria-label") !== label) cell.setAttribute("aria-label", label);
  if (cell.dataset.killCount === String(count)) return true;
  // Creating native image layers is budgeted, while live badge changes remain synchronous.
  if (count > 0 && !(Number(cell.dataset.killCount) > 0) && !prepare) return false;
  cell.dataset.killCount = String(count);
  if (count <= 0) cell.replaceChildren();
  cell.className = `codex-cell card-base${count > 0 ? "" : " empty"}`;
  if (count > 0) {
    if (!cell.querySelector(".card-bg-layer")) {
      const base = petalBaseImage(rarity);
      if (base) {
        const layer = document.createElement("img");
        assignVisualImage(layer, base); layer.className = "card-bg-layer";
        layer.alt = ""; layer.draggable = false; cell.appendChild(layer);
      }
    }
    if (!cell.querySelector(".card-icon-layer")) {
      const resource = codexMobImage(mobType);
      if (resource) {
        const layer = document.createElement("img");
        assignVisualImage(layer, resource); layer.className = "card-icon-layer";
        layer.alt = ""; layer.decoding = "async"; layer.draggable = false; cell.appendChild(layer);
      }
    }
    if (count > 1) {
      let badge = cell.querySelector(".petal-count");
      if (!badge) { badge = document.createElement("span"); badge.className = "petal-count"; cell.appendChild(badge); }
      badge.textContent = `x${formatShortCount(count)}`;
    } else cell.querySelector(".petal-count")?.remove();
  }
  return true;
}

export const codexMobIcons = {
  ...Object.fromEntries([...mobPresentations].map(([id, entry]) => [id, entry.asset.replace('./assets/', '')])),
  [beetleType]: "beetle.svg",
  [bandageBeetleType]: "bandage_beetle.svg",
  [normalLadybugType]: "normal_ladybug.svg",
  [mechaFlowerType]: "mecha_flower.svg",
  [normalFlowerType]: "player_flower.svg",
  [soldierAntType]: "soldier_ant.svg",
  [soldierFireAntType]: "soldier_fire_ant.svg",
  [soldierTermiteType]: "soldier_termite.svg",
  [summonedBeetleType]: "beetle.svg",
  [summonedSoldierAntType]: "soldier_ant.svg",
  [beeType]: "bee.svg",
  [hornetType]: "hornet.svg",
  [bumbleBeeType]: "bumblebee.svg",
  [babyAntType]: "baby_ant.svg",
  [workerAntType]: "worker_ant.svg",
  [queenAntType]: "queen_ant.svg",
  [antHoleType]: "ant_hole.svg",
  [bubbleType]: "bubble.svg",
  [crabType]: "crab.svg",
  [jellyfishType]: "jellyfish.svg",
  [spiderType]: "spider.svg",
  [sandstormType]: "sandstorm.svg",
  [dandelionType]: "dandelion.svg",
  [antEggMobType]: "ant_egg.svg",
  [fireAntEggType]: "fire_ant_egg.svg",
  [termiteEggType]: "termite_egg.svg",
  [queenAntEggType]: "ant_egg.svg",
  [queenFireAntEggType]: "fire_ant_egg.svg",
  [babyFireAntType]: "baby_fire_ant.svg",
  [workerFireAntType]: "worker_fire_ant.svg",
  [fireQueenAntType]: "fire_queen_ant.svg",
  [babyTermiteType]: "baby_termite.svg",
  [workerTermiteType]: "worker_termite.svg",
  [termiteOvermindType]: "termite_overmind.svg",
  [leafPieceType]: "leaf_piece_1.svg",
  [leafcutterSoldierType]: "soldier_leafcutter_ant.svg",
  [fireflyType]: "firefly.svg",
  [magicFireflyType]: "firefly_cyan.svg",
  [fireflyLarvaType]: "firefly_larva.svg",
};

export function mobIconName(mobType) {
  const name = mobTypeName(mobType).toLowerCase().replace(/\s+/g, "_");
  return name || `mob_${mobType}`;
}

export function moveCodexDetail(event) {
  if (event.target.closest('.codex-detail')) {
    keepCodexDetail();
    return;
  }
  const cell = event.target.closest(".codex-cell");
  if (!cell || cell.classList.contains("empty")) {
    scheduleHideCodexDetail();
    return;
  }
  const mobType = Number(cell.dataset.mobType);
  const rarity = Number(cell.dataset.rarity);
  const count = codexKillCount(mobType, rarity);
  if (count <= 0) {
    hideCodexDetail();
    return;
  }

  const loot = state.codexLoot.get(codexKey(mobType, rarity)) || null;
  detailSelection = { mobType, rarity, cell };
  mobInfo.select(mobType, rarity);
  keepCodexDetail();
  const name = mobTypeName(mobType);
  const description = codexMobDescription(mobType, rarity);
  const contentKey = `${mobType}:${rarity}:${count}:${name}:${rarityName(rarity)}:${description}`;
  // 同一卡片上移动只改提示位置，不重复重建全部掉落卡。
  if (contentKey !== detailContentKey || loot !== detailLoot) {
    detailContentKey = contentKey;
    detailLoot = loot;
    codexDetail.replaceChildren();
    const title = document.createElement("div");
    title.className = "codex-detail-title";
    title.textContent = name;
    codexDetail.appendChild(title);

    const rarityLine = document.createElement("div");
    rarityLine.className = "codex-detail-rarity";
    rarityLine.textContent = rarityName(rarity);
    rarityLine.style.color = rarityColor(rarity, 1);
    codexDetail.appendChild(rarityLine);

    const desc = document.createElement("div");
    desc.className = "codex-detail-desc";
    desc.textContent = description;
    codexDetail.appendChild(desc);

    detailStats = document.createElement('div');
    detailStats.className = 'codex-stats';
    renderMobStats(detailStats, mobInfo.get(mobType, rarity), t);
    codexDetail.appendChild(detailStats);

    if (loot?.length > 0) {
      const byPetal = new Map();
      for (const entry of loot) {
        if (!byPetal.has(entry.petalType)) byPetal.set(entry.petalType, []);
        byPetal.get(entry.petalType).push(entry);
      }
      const lootSection = document.createElement("div");
      lootSection.className = "codex-loot";
      for (const entries of byPetal.values()) {
        entries.sort((a, b) => rarityDisplayOrder.indexOf(a.dropRarity) - rarityDisplayOrder.indexOf(b.dropRarity));
        const group = document.createElement("div");
        group.className = "codex-loot-group";
        for (const entry of entries) {
          const item = document.createElement("div");
          item.className = "codex-loot-entry";
          item.appendChild(makePetalStack(entry.petalType, entry.dropRarity, 0));
          const rate = document.createElement("span");
          rate.className = "codex-loot-rate";
          rate.textContent = `${(entry.dropRate * 100).toFixed(1)}%`;
          item.appendChild(rate);
          group.appendChild(item);
        }
        lootSection.appendChild(group);
      }
      codexDetail.appendChild(lootSection);
    }
  }

  setAnimatedVisibility(codexDetail, true, { duration: 140 });
  positionCodexDetail(cell);
}

export function hideCodexDetail() {
  keepCodexDetail();
  mobInfo.clearSelection();
  detailSelection = null;
  setAnimatedVisibility(codexDetail, false, { duration: 120 });
}

