import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import vm from "node:vm";
import * as ids from "../web/src/game_ids.js";
import { PETAL_IDS, RARITY_IDS, RARITY_NAMES } from "../web/src/generated_ids.js";
import { initI18n, changeLanguage, t } from "../web/src/i18n.js";
import { rarityDescription, rarityName, clamp } from "../web/src/protocol.js";
import { authResultText, phantomBandageText } from "../web/src/client_text.js";
import { expansionBaseCopies, addExpansionPetalInfo } from "../web/src/expansion_petal_info.js";

const locales = ["en", "zh-Hans", "zh-Hant"];
const catalogs = Object.fromEntries(await Promise.all(locales.map(async locale => [locale,
  JSON.parse(await readFile(new URL(`../web/locales/${locale}.json`, import.meta.url), "utf8"))])));
const flatten = (value, path = "") => Object.fromEntries(Object.entries(value).flatMap(([key, item]) => {
  const full = path ? `${path}.${key}` : key;
  return typeof item === "object" ? Object.entries(flatten(item, full)) : [[full, item]];
}));
const english = flatten(catalogs.en);
const placeholders = text => [...String(text).matchAll(/\{([A-Za-z0-9_]+)\}/g)].map(match => match[1]).sort();
for (const locale of locales) {
  const entries = flatten(catalogs[locale]);
  assert.deepEqual(Object.keys(entries).sort(), Object.keys(english).sort(), `${locale}: locale key parity`);
  for (const [key, value] of Object.entries(entries)) {
    assert.equal(typeof value, "string");
    assert.deepEqual(placeholders(value), placeholders(english[key]), `${locale}: ${key} placeholders`);
  }
  assert.equal(catalogs[locale].entities.rarities.expensive, { en: "Expensive", "zh-Hans": "扩展", "zh-Hant": "擴展" }[locale]);
}
assert.equal(RARITY_IDS.expensive, 12);
assert.equal(RARITY_NAMES[12], "Expensive");
assert.equal(ids.rarityExpensive, 12);
assert.equal(ids.rarityShortNames[12], "Ex");
assert.equal(ids.rarityShortNames[RARITY_IDS.unusual], "Un");
assert.equal(ids.rarityDisplayOrder.indexOf(12), ids.rarityDisplayOrder.indexOf(RARITY_IDS.ultra) + 1);

const chatSource = await readFile(new URL("../web/src/chat_ui.js", import.meta.url), "utf8");
const matchRarity = vm.runInNewContext(`(${chatSource.slice(chatSource.indexOf("function matchRarity("))})`, {
  rarityExpensive: ids.rarityExpensive,
});
for (const alias of ["Ex", "ex", "exp", "expensive", "EXPENSIVE"]) assert.equal(matchRarity(alias), 12);
assert.equal(matchRarity("un"), 2, "Unusual keeps its distinct shortcut");

const petalSource = await readFile(new URL("../web/src/petal_info.js", import.meta.url), "utf8");
const localizeStart = petalSource.indexOf("const petalInfoStatKeys =");
const localizeEnd = petalSource.indexOf("export function rarityLevel(", localizeStart);
const copyStart = petalSource.indexOf("export function getPetalBaseCopy(");
const copyEnd = petalSource.indexOf("\nexport function ", copyStart + 1);
const petalModel = vm.runInNewContext(`${petalSource.slice(copyStart, copyEnd)}
  ${petalSource.slice(localizeStart, localizeEnd)}
  ;({ buildPetalInfo, getPetalBaseCopy })`.replace(/^export /gm, ""), {
  ...ids, PETAL_IDS, RARITY_IDS, t, rarityName, rarityDescription, clamp, expansionBaseCopies, addExpansionPetalInfo,
  bandageUndeadDuration: () => 1.5,
  rarityLevel: () => 1, rarityValueLevel: () => 1, petalRarityScale: () => 1, effectivePetalCardCopy: () => 1,
  formatPetalStat: String,
});

const previous = { fetch: globalThis.fetch, document: globalThis.document, window: globalThis.window,
  CustomEvent: globalThis.CustomEvent };
globalThis.fetch = async url => ({ ok: true, json: async () => JSON.parse(await readFile(url, "utf8")) });
globalThis.document = { documentElement: {}, querySelectorAll: () => [] };
globalThis.window = { dispatchEvent() {} };
globalThis.CustomEvent = class { constructor(type, options) { this.type = type; this.detail = options.detail; } };
try {
  await initI18n("en");
  for (const locale of locales) {
    await changeLanguage(locale);
    const catalog = catalogs[locale];
    assert.equal(rarityName(12), catalog.entities.rarities.expensive);
    assert.equal(rarityDescription(12), catalog.entities.expensive.description);
    assert.equal(rarityDescription(RARITY_IDS.common), "");
    assert.equal(authResultText("Invitation code is invalid or already used"), catalog.status.authMessages.invitationUnavailable);
    assert.equal(authResultText("Wrong password"), catalog.status.authMessages.incorrectPassword);
    assert.equal(authResultText("Verification code expired"), catalog.status.authMessages.codeExpired);
    for (const [message, key] of [
      ["Logged in", "loggedIn"], ["Registered", "registered"], ["Reconnected", "reconnected"],
      ["Logged out", "loggedOut"], ["Account is already online", "accountOnline"],
      ["Registration is still being saved; try again shortly", "registrationSaving"],
      ["Authentication service is unavailable", "authBusy"], ["Auth failed", "authFailed"],
    ]) assert.equal(authResultText(message), catalog.status.authMessages[key]);
    assert.equal(authResultText(""), catalog.status.authFailed);
    assert.equal(authResultText("Custom server message"), "Custom server message");
    const locked = phantomBandageText({ ready: true, lockSeconds: 1.2, plane: 1, detachment: .426 });
    assert.ok(locked.includes(t("ui.pallid.locked", { seconds: 2 })));
    assert.ok(!locked.includes(catalog.ui.pallid.pallidPlane));
    assert.match(locked, /43%/);
    assert.ok(phantomBandageText({ lockSeconds: 0 }).includes(catalog.ui.pallid.settling));
    const expensive = petalModel.buildPetalInfo(PETAL_IDS.basic, 12);
    assert.ok(expensive.rows.some(row => row.label === catalog.entities.expensive.modifier && row.value === catalog.entities.expensive.description));
    for (const [key, textKey] of [["phantom_bandage", "phantomBandage"], ["phantom_fang", "phantomFang"], ["phantom_glass", "phantomGlass"]]) {
      assert.equal(petalModel.getPetalBaseCopy(PETAL_IDS[key], 1), 1);
      assert.ok(petalModel.buildPetalInfo(PETAL_IDS[key], 1).rows.some(row => row.value === catalog.ui.pallid.petals[textKey]));
    }
  }
} finally {
  for (const [key, value] of Object.entries(previous)) {
    if (value === undefined) delete globalThis[key]; else globalThis[key] = value;
  }
}
console.log("PASS Expensive ID/shortcuts, locale key and placeholder parity, live rarity/auth translations and Pallid action/petal descriptions");
