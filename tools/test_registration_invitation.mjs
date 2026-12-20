import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import vm from "node:vm";
import { AuthMode, packAuth } from "../web/src/protocol.js";
import { createAccountUi } from "../web/src/account_ui.js";
import { createTextInput } from "../web/src/text_input.js";
import { createMockDOM } from "./mock_virtual_dom.mjs";

const wireCode = packet => Buffer.from(packet.subarray(8 + packet[2] + packet[3] + packet[4],
  8 + packet[2] + packet[3] + packet[4] + packet[5])).toString();
for (const mode of [AuthMode.Register, AuthMode.AccountRegister]) {
  const invited = packAuth({ mode, name: "fixture", password: "password", invitationCode: "Az09bC", code: "email-code" });
  assert.equal(wireCode(invited), "Az09bC");
  assert.equal(invited[5], 6);
  assert.equal(packAuth({ mode, name: "fixture" })[5], 0, "servers without the gate accept an empty invitation");
  for (const invitationCode of ["short", "longer7", "abc-12", "é1234", "Ａbc123"]) {
    assert.equal(packAuth({ mode, name: "fixture", invitationCode }), null);
  }
}
for (const mode of [AuthMode.Login, AuthMode.AccountLogin, AuthMode.ConfirmBinding, AuthMode.EnterGame]) {
  const ordinary = { mode, name: "fixture", code: mode === AuthMode.ConfirmBinding ? "12345678" : "" };
  assert.deepEqual(packAuth({ ...ordinary, invitationCode: "not-an-invitation" }), packAuth(ordinary),
    "invitations never enter login, recovery or binding packets");
}

const source = readFileSync(new URL("../web/src/game.js", import.meta.url), "utf8");
function method(name) {
  const start = source.indexOf(`function ${name}(`), end = source.indexOf("\nfunction ", start + 1);
  assert.ok(start >= 0 && end > start);
  return source.slice(start, end);
}
const mock = createMockDOM();
const elements = new Map();
const inputIds = new Set(["invitationCode", "password", "registerMode"]);
mock.document.getElementById = id => {
  if (!elements.has(id)) {
    const element = mock.element(inputIds.has(id) ? "input" : "div");
    element.id = id; element.value = "";
    elements.set(id, element);
  }
  return elements.get(id);
};
const byId = mock.document.getElementById;
const invitationCodeField = createTextInput(byId("invitationCode"));
const state = { connected: true, accountSession: false };
const packets = [], statuses = [];
const flow = vm.runInNewContext(`let authUiMode, reconnectArmed=false, resumingConnection=false;
  ${method("setAuthUiMode")}
  ${method("validateAuthFields")}
  ${method("sendAuth")}
  ;({setAuthUiMode,validateAuthFields,sendAuth})`, {
  state, AuthMode, AuthUiMode: { Register: "register", Login: "login" }, packAuth,
  invitationCodeField, invitationCodeRow: byId("invitationCodeRow"), passwordInput: byId("password"),
  authPasswordRow: byId("authPasswordRow"), registerModeRow: byId("registerModeRow"),
  registerModeInput: byId("registerMode"), connectBtn: byId("connectBtn"),
  accountField: { getValue: () => "fixture", setDisabled() {}, focus() {} },
  passwordField: { getValue: () => "password", focus() {} }, wsUrlField: { getValue: () => "wss://test/ws" },
  authRecovery: { device: () => "a".repeat(32), token: () => "" },
  isEmailBindingMode: () => false, t: key => key, setStatus: value => statuses.push(value),
  clearAuthRequestPending() {}, addConsoleLine() {},
  sendBytes: bytes => { packets.push(bytes); return true; },
});
flow.setAuthUiMode("register");
assert.equal(byId("invitationCodeRow").classList.contains("hidden"), false);
assert.equal(byId("invitationCodeRow").inert, false);
assert.equal(byId("invitationCode").disabled, false);
invitationCodeField.setValue("Az09bC");
flow.sendAuth(AuthMode.AccountRegister);
assert.equal(wireCode(packets.at(-1)), "Az09bC", "the actual game registration flow sends the invitation");
flow.sendAuth(AuthMode.AccountLogin);
assert.equal(wireCode(packets.at(-1)), "", "the actual login flow excludes a still visible invitation");
invitationCodeField.setValue("bad");
const beforeInvalid = packets.length;
flow.sendAuth(AuthMode.AccountRegister);
assert.equal(packets.length, beforeInvalid);
assert.equal(statuses.at(-1), "status.invitationCodeInvalid");
assert.equal(mock.document.activeElement, byId("invitationCode"));
invitationCodeField.clear();
flow.sendAuth(AuthMode.AccountRegister);
assert.equal(packets.length, beforeInvalid + 1, "the server decides whether invitations are required");
invitationCodeField.setValue("Az09bC");
flow.setAuthUiMode("login");
assert.equal(byId("invitationCodeRow").classList.contains("hidden"), true);
assert.equal(byId("invitationCodeRow").inert, true);
assert.equal(byId("invitationCode").disabled, true);
assert.equal(invitationCodeField.getValue(), "");

const previousDocument = globalThis.document, previousMatchMedia = globalThis.matchMedia;
globalThis.document = mock.document;
globalThis.matchMedia = () => ({ matches: true });
try {
  const accountUi = createAccountUi({ state, getAccount: () => "", onOpen() {}, onStart() {}, onLogout() {} });
  accountUi.panel.setOpen(true);
  invitationCodeField.setValue("Az09bC");
  accountUi.panel.dismiss();
  assert.equal(invitationCodeField.getValue(), "", "cancel clears the invitation");
  for (const reset of ["reset", "signedIn", "restoring"]) {
    invitationCodeField.setValue("Az09bC");
    accountUi[reset]();
    assert.equal(invitationCodeField.getValue(), "", `${reset} clears the invitation`);
  }
} finally {
  globalThis.document = previousDocument;
  globalThis.matchMedia = previousMatchMedia;
}
for (const locale of ["en", "zh-Hans", "zh-Hant"]) {
  const catalog = JSON.parse(readFileSync(new URL(`../web/locales/${locale}.json`, import.meta.url), "utf8"));
  assert.ok(catalog.ui.auth.invitationCode && catalog.status.invitationCodeInvalid);
}
const html = readFileSync(new URL("../web/index.html", import.meta.url), "utf8");
assert.match(html, /id="invitationCode"[^>]*autocomplete="off"[^>]*maxlength="6"/s);
console.log("PASS registration invitation packets, login isolation, validation, visibility, cancellation and transient lifecycle");
