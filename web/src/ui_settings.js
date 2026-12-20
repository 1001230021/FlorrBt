import { dom, state, ui } from "./app_context.js";
import { invokeClientFeature, refreshClientFeatures, featureUsesBadge } from './client_features.js';
import { releaseInputHolds } from "./bindings.js";
import { clientRuntimeConfig } from "./client_config.js";
import {
  loadClientSettings,
  normalizeMobileControlMode,
  normalizeMovementMode,
  saveClientSettings,
} from "./client_settings.js";
import { applyDocumentTranslations, t } from "./i18n.js";
import { formatShortCount, hidePetalInfoTooltip } from "./petal_info.js";
import { packChores, packInput, petalTypeName, rarityName } from "./protocol.js";

import { sendBytes } from "./net_outbound.js";
import { setAnimatedVisibility } from "./ui_motion.js";

let gameActions;
export function installGameUiActions(actions) {
  for (const name of ["getAuthUiMode", "closeSliderPanel", "drawScene", "isOwnerDead", "renderCraftPanel",
    "renderDeathOverlayContent", "renderEmailSettingsRow", "renderInventoryPanel", "renderSliderPanel",
    "renderTalentPanel", "setAuthUiMode", "toggleCodex"])
    if (typeof actions?.[name] !== "function") throw new TypeError(`Missing UI action: ${name}`);
  gameActions = Object.freeze({ ...actions });
}

const defaultMapName = clientRuntimeConfig.loginMapDefaultName;
const {
  codexBtn,
  emailBindingStatus,
  loadingScreen,
  quickActions,
  quickBackpackBtn,
  quickCraftBtn,
  quickTalentBtn,
  quickTalentPoints,
  talentPointsLabel,
  topSettingsBtn,
} = dom;

export function loadSettings() {
  loadClientSettings();
  if (!state.loginMapName) state.loginMapName = defaultMapName;
}

export function saveSettings() {
  saveClientSettings();
}

export function setMobileControlMode(value, announce = true) {
  state.mobileControlMode = normalizeMobileControlMode(value);
  ui.mobileControls?.setMode(state.mobileControlMode);
  saveSettings();
  if (announce)
    addConsoleLine(
      t("commands.toggle.mobile", {
        value: t(`commands.toggle.${state.mobileControlMode}`, {}, {
          defaultValue: state.mobileControlMode,
        }),
      }),
    );
}

export function setMovementMode(value, announce = false) {
  state.movementMode = normalizeMovementMode(value);
  releaseInputHolds();
  state.localMoveInput = { x: 0, y: 0 };
  saveSettings();
  if (announce)
    addConsoleLine(
      t("commands.toggle.movement", {
        value: t(`ui.settings.movementModes.${state.movementMode}`),
      }),
    );
}

export function setHeldAction(action, value) {
  const enabled = !!value;
  if (action === "attack") state.holdAttack = enabled;
  else if (action === "defense") state.holdDefense = enabled;
  saveSettings();
}

export async function setFullscreen(enabled) {
  try {
    const element = document.fullscreenElement;
    if (enabled && !element) await document.documentElement.requestFullscreen?.();
    else if (!enabled && element) await document.exitFullscreen?.();
  } catch (error) {
    addConsoleLine(String(error?.message || error || "Fullscreen failed"), "error");
  }
  // 保存偏好与实际全屏状态同步。
  state.fullscreen = !!document.fullscreenElement;
  saveSettings();
  ui.settingsUi?.render();
}

export function toggleFullscreen() {
  return setFullscreen(!document.fullscreenElement);
}

export function setStatus(text, good = false) {
  ui.consoleUi.setStatus(text, good);
  if (!state.authenticated) {
    const status = document.getElementById("startStatus");
    if (status) { status.textContent = text; status.classList.toggle("good", good); }
  }
  if (emailBindingStatus) {
    emailBindingStatus.textContent = text;
    emailBindingStatus.classList.toggle("good", good);
  }
}

export function addConsoleLine(text, kind = "") {
  ui.consoleUi.addLine(text, kind);
}

export function formatPetalItem(petalType, rarity, count = null) {
  const params = {
    petal: petalTypeName(petalType, rarity),
    rarity: rarityName(rarity),
    count: count === null ? "" : formatShortCount(count),
  };
  return t(count === null ? "formats.item" : "formats.itemCount", params);
}

export function formatRarityPetal(petalType, rarity) {
  return t("formats.rarityPetal", {
    petal: petalTypeName(petalType),
    rarity: rarityName(rarity),
  });
}

export function localizationSlug(value) {
  return String(value || "")
    .replace(/([a-z0-9])([A-Z])/g, "$1_$2")
    .replace(/[^A-Za-z0-9]+/g, "_")
    .replace(/^_+|_+$/g, "")
    .toLowerCase();
}

export function localizedTalentName(node) {
  return t("talents.names." + localizationSlug(node?.name), {}, {
    defaultValue: node?.name || "",
  });
}

export function toggleConsole(force) {
  ui.consoleUi.toggle(force);
  if (!state.consoleOpen) gameActions.closeSliderPanel();
}

export function updateQuickActionButtons() {
  const points = Math.max(0, Math.floor(state.talentPoints || 0));
  quickBackpackBtn?.classList.toggle("active", state.backpackOpen);
  quickCraftBtn?.classList.toggle("active", state.craftOpen);
  quickCraftBtn?.classList.toggle("forge-mode", state.forgeMode);
  quickTalentBtn?.classList.toggle("active", state.talentOpen);
  topSettingsBtn?.classList.toggle("active", state.settingsOpen);
  codexBtn?.classList.toggle("active", state.codexOpen);
  if (talentPointsLabel)
    talentPointsLabel.textContent = t("ui.talents.points", { count: points });
  if (quickTalentPoints) {
    quickTalentPoints.textContent = formatShortCount(points);
    setAnimatedVisibility(quickTalentPoints, points > 0 && featureUsesBadge('talent'), { duration: 140 });
    quickTalentBtn?.setAttribute(
      "title",
      points > 0
        ? t("ui.quick.talentsWithPointsTitle", { count: points })
        : t("ui.quick.talentsTitle"),
    );
  }
}

export function updatePlayUiVisibility() {
  const visible = state.authenticated;
  setAnimatedVisibility(document.getElementById("slotsPanel"), visible);
  setAnimatedVisibility(quickActions, visible, { duration: 220 });
  const topLeftActions = document.getElementById("topLeftActions");
  setAnimatedVisibility(topLeftActions, true, { duration: 220 });
  codexBtn?.classList.toggle("hidden", !visible);
  document.getElementById("returnMenuBtn")?.classList.toggle("hidden", !visible);
  ui.chatUi.setVisible(visible);
  ui.mobileControls?.setMode(state.mobileControlMode);
  ui.mobileControls?.setEnabled(visible);
  gameActions.renderEmailSettingsRow();
  refreshClientFeatures();
}

export function setLoadingScreenVisible(visible) {
  if (!loadingScreen) return;
  setAnimatedVisibility(loadingScreen, visible, { duration: 260 });
  loadingScreen.setAttribute("aria-busy", visible ? "true" : "false");
  if (!visible) return;

  releaseInputHolds();
  state.localMoveInput = { x: 0, y: 0 };
  state.digging = false;
  ui.mobileControls?.reset();
  if (state.authenticated) {
    sendBytes(packInput(0, 0));
    sendBytes(packChores(false, false, false, false, false));
  }
}

export function refreshLocalizedUi() {
  applyDocumentTranslations();
  gameActions.setAuthUiMode(gameActions.getAuthUiMode());
  ui.chatUi.refreshTranslations();
  ui.mobileControls?.refreshTranslations();
  ui.settingsUi.refreshTranslations();
  gameActions.renderEmailSettingsRow();
  updateQuickActionButtons();
  hidePetalInfoTooltip();
  gameActions.renderInventoryPanel({ forceInventory: true });
  if (state.craftOpen) gameActions.renderCraftPanel();
  if (state.talentOpen) gameActions.renderTalentPanel();
  if (gameActions.isOwnerDead()) gameActions.renderDeathOverlayContent();
  if (state.slider) gameActions.renderSliderPanel();
  setStatus(
    t(state.connected ? "status.connected" : "status.disconnected"),
    state.connected,
  );
  requestAnimationFrame(gameActions.drawScene);
}

export function toggleBackpack(force) {
  return invokeClientFeature('inventory', force);
}

export function toggleCraft(force) {
  return invokeClientFeature('craft', force);
}

export function toggleTalent(force) {
  return invokeClientFeature('talent', force);
}

export function toggleSettings(force) {
  const opened = ui.settingsUi.toggle(force);
  if (opened && force !== false) gameActions.toggleCodex(false);
  return state.settingsOpen;
}
