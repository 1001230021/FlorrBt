import { dom, loadoutPresetCount, state } from "./app_context.js";
import { referenceClient } from "./client_profile.js";
import { defaultSocketEndpoint } from "./socket_endpoint.js";
import {
  clientRuntimeConfig,
  defaultClientConfig,
  normalizeViewZoomPercent,
  normalizeClientConfig,
} from "./client_config.js";

const settingsKey = referenceClient ? "florrbt.reference.settings" : "florrbt.web.settings";
const settingsVersion = 16;
const dandelionRightFacingConfigVersion = 7;
const dandelionTextureAngleConfigVersion = 16;
const loginMapViewDefaultsVersion = 10;
const titanHalfScaleConfigVersion = 14;
const {
  loginMapDefaultName,
  loginMapDefaultX,
  loginMapDefaultY,
  loginMapDefaultHorizon,
} = clientRuntimeConfig;

const { wsUrlInput, accountInput, passwordInput } = dom;

export function normalizeMobileControlMode(value) {
  const text = String(value || "").toLowerCase();
  if (text === "1" || text === "true" || text === "yes" || text === "on")
    return "on";
  if (text === "0" || text === "false" || text === "no" || text === "off")
    return "off";
  return "auto";
}

export function normalizeRenderScaleMode(value) {
  if (value === "native") return "native";
  const number = Number(value);
  if (Number.isFinite(number) && number > 0)
    return Math.min(4, Math.max(0.75, Math.round(number * 4) / 4));
  return "auto";
}

export function normalizeMovementMode(value) {
  const text = String(value || "").trim().toLowerCase();
  if (text === "keyboard" || text === "keys") return "keyboard";
  if (text === "none" || text === "off" || text === "disabled")
    return "none";
  return "mouse";
}

function normalizeLoadoutSlot(value) {
  const petalType = Number(value?.petalType);
  const rarity = Number(value?.rarity);
  if (
    !Number.isInteger(petalType) ||
    !Number.isInteger(rarity) ||
    petalType <= 0 ||
    rarity <= 0 ||
    petalType > 255 ||
    rarity > 255
  )
    return { petalType: 0, rarity: 0 };
  return { petalType, rarity };
}

function normalizeLoadoutPreset(value) {
  return {
    primarySlots: Array.isArray(value?.primarySlots)
      ? value.primarySlots.map(normalizeLoadoutSlot)
      : [],
    secondarySlots: Array.isArray(value?.secondarySlots)
      ? value.secondarySlots.map(normalizeLoadoutSlot)
      : [],
  };
}

function normalizeLoadoutPresets(value) {
  const presets = Array.isArray(value) ? value : [];
  return Array.from({ length: loadoutPresetCount }, (_, index) =>
    normalizeLoadoutPreset(presets[index]),
  );
}

export function loadClientSettings() {
  let saved = {};
  try {
    saved = JSON.parse(localStorage.getItem(settingsKey) || "{}");
  } catch {
    saved = {};
  }

  if (Object.prototype.hasOwnProperty.call(saved, "password")) {
    delete saved.password;
    try {
      localStorage.setItem(settingsKey, JSON.stringify(saved));
    } catch {
      // 存储不可用时设置仍可在本次会话使用。
    }
  }

  wsUrlInput.value =
    saved.wsUrl || defaultSocketEndpoint();
  accountInput.value = saved.account || "";
  passwordInput.value = "";
  state.locale = String(saved.locale || "en");
  state.movementMode = normalizeMovementMode(
    saved.movementMode || (saved.keyboardControl === true ? "keyboard" : "mouse"),
  );
  state.mobileControlMode = normalizeMobileControlMode(
    saved.mobileControlMode || "auto",
  );
  state.loadoutPresets = normalizeLoadoutPresets(saved.loadoutPresets);
  const activeLoadoutPreset = Number(saved.activeLoadoutPreset);
  state.activeLoadoutPreset = Number.isInteger(activeLoadoutPreset)
    ? Math.min(loadoutPresetCount - 1, Math.max(0, activeLoadoutPreset))
    : 0;
  state.loginMapName =
    String(saved.loginMapName || loginMapDefaultName).trim() ||
    loginMapDefaultName;
  const useSavedLoginMapView =
    (saved.version || 0) >= loginMapViewDefaultsVersion;
  state.loginMapX = useSavedLoginMapView
    ? finiteSettingNumber(saved.loginMapX, loginMapDefaultX)
    : loginMapDefaultX;
  state.loginMapY = useSavedLoginMapView
    ? finiteSettingNumber(saved.loginMapY, loginMapDefaultY)
    : loginMapDefaultY;
  state.loginMapHorizon = useSavedLoginMapView
    ? Math.max(
        0,
        finiteSettingNumber(saved.loginMapHorizon, loginMapDefaultHorizon),
      )
    : loginMapDefaultHorizon;
  state.viewZoomPercent = normalizeViewZoomPercent(saved.viewZoomPercent ?? (referenceClient ? 67 : undefined));
  state.clientConfig = normalizeClientConfig(saved.clientConfig);
  state.holdAttack = saved.holdAttack === true;
  state.holdDefense = saved.holdDefense === true;
  state.fullscreen = saved.fullscreen === true;
  state.renderScaleMode = normalizeRenderScaleMode(saved.renderScaleMode);
  if ((saved.version || 0) < titanHalfScaleConfigVersion) {
    state.clientConfig = {
      ...state.clientConfig,
      titanSpriteScale: defaultClientConfig.titanSpriteScale,
    };
  }
  if ((saved.version || 0) < dandelionRightFacingConfigVersion) {
    state.clientConfig = {
      ...state.clientConfig,
      dandeMissileScale: defaultClientConfig.dandeMissileScale,
      dandeMissileAngle: defaultClientConfig.dandeMissileAngle,
      dandeMissileOffset: defaultClientConfig.dandeMissileOffset,
      dandeMissileYOffset: defaultClientConfig.dandeMissileYOffset,
      dandeMissileAnchorX: defaultClientConfig.dandeMissileAnchorX,
      dandeMissileAnchorY: defaultClientConfig.dandeMissileAnchorY,
      dandeBaseX: defaultClientConfig.dandeBaseX,
      dandeBaseY: defaultClientConfig.dandeBaseY,
      dandeBaseScale: defaultClientConfig.dandeBaseScale,
      dandeBaseAngle: defaultClientConfig.dandeBaseAngle,
    };
  } else if ((saved.version || 0) < dandelionTextureAngleConfigVersion &&
             state.clientConfig.dandeMissileAngle === -0.92) {
    state.clientConfig.dandeMissileAngle = defaultClientConfig.dandeMissileAngle;
  }
}

// 恢复玩法/显示默认值；账号、服务器、语言、装备预设及 set 参数各有独立保存或重置入口。
export function resetClientPreferences() {
  state.movementMode = normalizeMovementMode("");
  state.mobileControlMode = normalizeMobileControlMode("auto");
  state.holdAttack = false;
  state.holdDefense = false;
  state.renderScaleMode = normalizeRenderScaleMode("auto");
  state.loginMapName = loginMapDefaultName;
  state.loginMapX = loginMapDefaultX;
  state.loginMapY = loginMapDefaultY;
  state.loginMapHorizon = loginMapDefaultHorizon;
  state.viewZoomPercent = clientRuntimeConfig.viewZoomMaxPercent;
}

export function saveClientSettings() {
  localStorage.setItem(
    settingsKey,
    JSON.stringify({
      version: settingsVersion,
      wsUrl: wsUrlInput.value.trim(),
      account: accountInput.value,
      locale: state.locale,
      movementMode: normalizeMovementMode(state.movementMode),
      mobileControlMode: state.mobileControlMode,
      holdAttack: state.holdAttack,
      holdDefense: state.holdDefense,
      fullscreen: state.fullscreen,
      renderScaleMode: state.renderScaleMode,
      loadoutPresets: normalizeLoadoutPresets(state.loadoutPresets),
      activeLoadoutPreset: state.activeLoadoutPreset,
      loginMapName: state.loginMapName,
      loginMapX: state.loginMapX,
      loginMapY: state.loginMapY,
      loginMapHorizon: state.loginMapHorizon,
      viewZoomPercent: normalizeViewZoomPercent(state.viewZoomPercent),
      clientConfig: normalizeClientConfig(state.clientConfig),
    }),
  );
}

function finiteSettingNumber(value, fallback) {
  const number = Number(value);
  return Number.isFinite(number) ? number : fallback;
}
