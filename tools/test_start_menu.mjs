import assert from "node:assert/strict";
import { readFile, mkdir } from "node:fs/promises";
import { resolve, extname, sep } from "node:path";
import { fileURLToPath } from "node:url";
import { chromium } from "../build/render-qa/node_modules/playwright-core/index.mjs";
import { AuthMode } from "../web/src/protocol.js";

const root = fileURLToPath(new URL("..", import.meta.url));
const webRoot = resolve(root, "web"), dataRoot = resolve(root, "data");
const output = resolve(root, "artifacts/start-menu");
const origin = "http://start-menu.local";
await mkdir(output, { recursive: true });
const account = "1001230021";
const integer = (size, method, value) => { const bytes = Buffer.alloc(size); bytes[method](value); return bytes; };
const u8 = value => Buffer.from([value]);
const u16 = value => integer(2, "writeUInt16LE", value);
const u32 = value => integer(4, "writeUInt32LE", value);
const u64 = value => integer(8, "writeBigUInt64LE", BigInt(value));
const text = value => Buffer.concat([u8(Buffer.byteLength(value)), Buffer.from(value)]);
const packet = (...parts) => Buffer.concat(parts);
const frame = (...messages) => Buffer.concat(messages.flatMap(message => [u16(message.length), message]));
const auth = (code, message = "Fixture accepted") => packet(u8(2), u8(code), text(message), u8(0), u8(0));
const inventory = () => packet(u8(0x11), u16(0), u64(1), u64(0), u8(account.length), u8(0), Buffer.from(account));
const welcome = () => packet(u8(0), u32(7), u64(1), u32(12), u8(20), u32(3), u64(5), text(""), u8(0));

assert.equal(AuthMode.SelectGarden, 9);
const browser = await chromium.launch({ headless: true, executablePath:
  process.env.FLORRBT_BROWSER_EXECUTABLE || "C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe" });
try {
  for (const viewport of [{ width: 1560, height: 720 }, { width: 390, height: 844 }, { width: 844, height: 390 }]) {
    const context = await browser.newContext({ viewport, deviceScaleFactor: 1, locale: "en-US", serviceWorkers: "block" });
    const page = await context.newPage(), errors = [], modes = [];
    page.setDefaultTimeout(12000);
    page.on("pageerror", error => errors.push(String(error)));
    let rejectNextSelection = false;
    await page.routeWebSocket("**/*", socket => {
      socket.onMessage(raw => {
        const bytes = Buffer.from(raw);
        if (bytes[0] !== 0xf0) return;
        modes.push(bytes[1]);
        if (bytes[1] === AuthMode.AccountLogin || bytes[1] === AuthMode.AccountRegister)
          socket.send(frame(auth(1), inventory()));
        else if (bytes[1] === AuthMode.SelectGarden) {
          socket.send(rejectNextSelection ? frame(auth(0, "Garden unavailable")) : frame(auth(6), inventory()));
          rejectNextSelection = false;
        } else if (bytes[1] === AuthMode.EnterGame) socket.send(frame(auth(1), welcome()));
        else if (bytes[1] === AuthMode.ReturnToMenu) socket.send(frame(auth(6), inventory()));
      });
    });
    await page.route("**/*", async route => {
      const url = new URL(route.request().url());
      if (url.origin !== origin) return route.abort();
      const isData = url.pathname.startsWith("/data/");
      const directory = isData ? dataRoot : webRoot;
      const relative = isData ? url.pathname.slice(5) : url.pathname === "/" ? "/index.html" : url.pathname;
      const path = resolve(directory, "." + decodeURIComponent(relative));
      if (!path.startsWith(directory + sep)) return route.abort();
      try {
        return route.fulfill({ body: await readFile(path), contentType: ({
          ".html": "text/html; charset=utf-8", ".js": "application/javascript", ".css": "text/css",
          ".json": "application/json", ".tmj": "application/json", ".tsj": "application/json",
          ".ttf": "font/ttf", ".svg": "image/svg+xml", ".png": "image/png",
        })[extname(path)] || "application/octet-stream" });
      } catch { return route.fulfill({ status: 404, body: "Missing fixture resource" }); }
    });
    await page.goto(origin + "/");
    await page.waitForFunction(() => document.documentElement.dataset.clientReady === "true");
    await page.locator("#loadingScreen").waitFor({ state: "hidden" });
    const start = page.locator("#startGameBtn"), garden = page.locator("#gardenMapBtn");
    assert(await start.isVisible() && await start.isEnabled(), "a logged-out player can request entry");
    assert.equal(await page.locator("#authPanel input").count(), 0, "the landing page has no login fields");
    assert.equal(await page.locator("#accountPanel #authFields").count(), 1, "the account form stays in the account panel");
    assert.equal(await page.locator("#startMapPicker button:disabled").count(), 4, "unfinished maps are disabled");
    assert(await garden.isEnabled());
    const startBox = await start.boundingBox();
    assert(startBox.x + startBox.width <= viewport.width && startBox.y + startBox.height <= viewport.height);
    await page.screenshot({ path: resolve(output, viewport.width + "x" + viewport.height + "-landing.png") });

    await start.click();
    await page.locator("#accountPanel").waitFor({ state: "visible" });
    await page.waitForFunction(() => document.querySelector("#accountPanel").classList.contains("open"));
    assert(await page.locator("#authFields").isVisible(), "entry opens the built-in login panel");
    assert.deepEqual(modes, [], "opening the login panel cannot enter the game");
    await page.locator("#wsUrl").fill("ws://start-menu.local/ws");
    await page.locator("#account").fill(account);
    await page.locator("#password").fill("fixture-only-password");
    const loginMode = viewport.width === 390 ? AuthMode.AccountRegister : AuthMode.AccountLogin;
    if (loginMode === AuthMode.AccountRegister) await page.locator("#registerMode").check();
    await page.locator("#connectBtn").click();
    await page.waitForFunction(async () => {
      const { state } = await import("/src/app_context.js");
      return state.accountSession && state.inventoryLoaded;
    });
    await page.locator("#accountPanel").waitFor({ state: "hidden" });
    assert.equal(await page.locator("#startIdentity").textContent(), account);
    const identityBox = await page.locator("#startIdentity").boundingBox(), readyBox = await start.boundingBox();
    assert(identityBox.x + identityBox.width <= readyBox.x + 1, "the player identity is left of Enter");
    assert.deepEqual(modes, [loginMode], "login and registration wait for explicit entry");
    await page.screenshot({ path: resolve(output, viewport.width + "x" + viewport.height + "-ready.png") });

    await garden.click();
    await page.waitForFunction(() => !document.querySelector("#gardenMapBtn").disabled);
    assert.deepEqual(modes, [loginMode, AuthMode.SelectGarden]);
    assert(await start.isVisible(), "Garden resets the resume location before explicit entry");
    await start.click();
    await page.waitForFunction(async () => (await import("/src/app_context.js")).state.authenticated);
    assert.equal(modes.at(-1), AuthMode.EnterGame);
    await page.locator("#returnMenuBtn").click();
    await page.waitForFunction(async () => {
      const { state } = await import("/src/app_context.js");
      return !state.authenticated && state.accountSession;
    });
    await start.waitFor({ state: "visible" });
    rejectNextSelection = true;
    await garden.click();
    await page.waitForFunction(() => document.querySelector("#startStatus").textContent === "Garden unavailable");
    assert(await start.isEnabled(), "a failed selection leaves the account ready");
    assert(await garden.isEnabled());
    assert.deepEqual(errors, []);
    console.log("PASS start layout, built-in login, identity, map disabling, Garden reset request and explicit entry", viewport);
    await context.close();
  }
} finally { await browser.close(); }
