import { t } from "./i18n.js";

const authMessageKeys = new Map([
  ["Logged in", "loggedIn"],
  ["Registered", "registered"],
  ["Reconnected", "reconnected"],
  ["Logged out", "loggedOut"],
  ["Account is already online", "accountOnline"],
  ["Registration is still being saved; try again shortly", "registrationSaving"],
  ["Authentication service is unavailable", "authBusy"],
  ["Auth failed", "authFailed"],
  ["Invitation code is invalid or already used", "invitationUnavailable"],
  ["Account name is empty", "accountEmpty"],
  ["Password is empty", "passwordEmpty"],
  ["Account already exists", "accountExists"],
  ["Account does not exist", "accountMissing"],
  ["Incorrect password", "incorrectPassword"],
  ["Invalid password", "incorrectPassword"],
  ["Wrong password", "incorrectPassword"],
  ["Password or recovery credential is required", "passwordRequired"],
  ["Recovery credential expired or revoked; enter your password", "recoveryExpired"],
  ["Invalid recovery credential", "recoveryExpired"],
  ["Invalid or expired recovery credential", "recoveryExpired"],
  ["Too many login attempts; try again later", "loginRateLimited"],
  ["Too many registration attempts; try again later", "registrationRateLimited"],
  ["Authentication already in progress", "authPending"],
  ["Authentication service is busy", "authBusy"],
  ["Invalid registration request", "registrationInvalid"],
  ["Email address is invalid", "emailInvalid"],
  ["Email address is already in use", "emailInUse"],
  ["Email binding is disabled", "emailDisabled"],
  ["Email verification service is unavailable", "emailUnavailable"],
  ["Bind and verify an email address", "emailBindingRequired"],
  ["Verify the bound email address", "emailVerificationRequired"],
  ["Login again before binding an email address", "bindingSessionExpired"],
  ["Sending verification code", "codeSending"],
  ["Verification code sent", "codeSent"],
  ["Email verification failed", "codeFailed"],
  ["Request a verification code first", "codeRequired"],
  ["Verification code expired", "codeExpired"],
  ["Incorrect verification code", "codeIncorrect"],
  ["Email bound", "emailBound"],
  ["Entered game", "enteredGame"],
]);

export function authResultText(message, fallbackKey = "status.authFailed") {
  const text = String(message || "");
  const key = authMessageKeys.get(text);
  return key ? t("status.authMessages." + key) : text || t(fallbackKey);
}

export function phantomBandageText({ lockSeconds = 0, detachment = 0 } = {}) {
  const action = lockSeconds > 0
    ? t("ui.pallid.locked", { seconds: Math.ceil(lockSeconds) })
    : t("ui.pallid.settling");
  return t("ui.pallid.actionStatus", {
    action,
    detachment: Math.round(Math.max(0, Math.min(1, Number(detachment) || 0)) * 100),
  });
}
