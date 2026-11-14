import { test } from "node:test";
import assert from "node:assert/strict";
import { createRequire } from "node:module";
import { spawn } from "node:child_process";
import { once } from "node:events";
import crypto from "node:crypto";
import fs from "node:fs";
import http from "node:http";
import os from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";
import zlib from "node:zlib";

const require = createRequire(import.meta.url);
const { createFileSender } = require("../../tools/web_bridge_lib.js");
const repoRoot = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "../..");
const source = Buffer.from('const greeting = "hello static world";\n'.repeat(400));

function fixture(t, options) {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), "florrbt-static-"));
  const web = path.join(root, "web"), data = path.join(root, "data");
  fs.mkdirSync(web); fs.mkdirSync(data);
  t.after(() => {
    const target = fs.realpathSync(root), tempRoot = fs.realpathSync(os.tmpdir());
    assert.equal(path.dirname(target), tempRoot);
    assert.ok(path.basename(target).startsWith("florrbt-static-"));
    fs.rmSync(target, { recursive: true, force: true });
  });
  const sender = createFileSender(web, data, options);
  const write = (url, body = source) => {
    const file = path.join(root, url.startsWith("/data/") ? url.slice(1) : `web/${url}`);
    fs.mkdirSync(path.dirname(file), { recursive: true });
    fs.writeFileSync(file, body);
    return file;
  };
  write("/src/main.js");
  const request = (url = "/src/main.js", headers = {}, method = "GET", existing = {}) => new Promise(resolve => {
    const result = {};
    sender({
      req: { method },
      getHeader(name) { return existing[name.toLowerCase()]; },
      writeHead(status, responseHeaders) { result.status = status; result.headers = responseHeaders; },
      end(body) { result.body = body; resolve(result); },
    }, url, headers);
  });
  return { root, write, request };
}

function decoded(reply) {
  switch (reply.headers["Content-Encoding"]) {
    case "gzip": return zlib.gunzipSync(reply.body);
    case "br": return zlib.brotliDecompressSync(reply.body);
    default: return reply.body;
  }
}

test("static encoding negotiation respects weights, exclusions, wildcard and identity", async t => {
  const { request } = fixture(t);
  const cases = [
    [undefined, "identity"], ["", "identity"], ["deflate", "identity"],
    ["gzip", "gzip"], ["br", "br"], ["gzip, br", "br"],
    ["br;q=0.4, gzip;q=0.8", "gzip"], ["gzip;q=0.001", "gzip"],
    ["br;q=0, gzip", "gzip"], ["gzip;q=0, br;q=0", "identity"],
    ["GZip; Q=1.000, BR; q=0", "gzip"], ["x-gzip", "gzip"],
    ["*", "br"], ["gzip;q=0, *;q=0.5", "br"], ["br;q=0, *;q=1", "gzip"],
    ["gzip;q=0, br;q=0, *;q=1", "identity"],
    ["*;q=0, gzip;q=0.1", "gzip"], ["*;q=0, identity;q=0.5", "identity"],
    ["identity", "identity"], ["identity;q=1, gzip;q=0.5", "identity"],
    ["identity;q=0.1, br;q=0.5", "br"], ["identity;q=0, gzip;q=0.1", "gzip"],
    ["*;q=0", null], ["identity;q=0", null], ["identity;q=0, gzip;q=0, br;q=0", null],
    ["deflate, identity;q=0", null], ["gzip;q=banana", "identity"],
    ["gzip;q=1.5", "identity"], ["gzip;q=0;q=1", "identity"],
    ["gzip, gzip;q=0, br;q=0", "identity"],
  ];
  for (const [accept, expected] of cases) {
    const reply = await request(undefined, accept === undefined ? {} : { "accept-encoding": accept });
    assert.equal(reply.status, expected === null ? 406 : 200, String(accept));
    assert.equal(reply.headers.Vary, "Accept-Encoding");
    if (expected === null) {
      assert.match(reply.headers["Cache-Control"], /no-store/);
      continue;
    }
    assert.equal(reply.headers["Content-Encoding"], expected === "identity" ? undefined : expected, String(accept));
    assert.deepEqual(decoded(reply), source);
    assert.equal(reply.headers["Content-Length"], reply.body.length);
  }
});

test("compression preserves MIME types and leaves encoded media alone", async t => {
  const { write, request } = fixture(t);
  const types = [
    ["/src/main.js", "text/javascript; charset=utf-8", true],
    ["/src/main.mjs", "text/javascript; charset=utf-8", true],
    ["/styles.css", "text/css; charset=utf-8", true],
    ["/assets/manifest.json", "application/json; charset=utf-8", true],
    ["/data/maps/test.tmj", "application/json; charset=utf-8", true],
    ["/data/tiles/test.tsj", "application/json; charset=utf-8", true],
    ["/assets/icon.svg", "image/svg+xml", true],
    ["/assets/code.wasm", "application/wasm", true],
    ["/index.html", "text/html; charset=utf-8", true],
    ["/assets/icon.png", "image/png", false],
    ["/assets/font.woff2", "font/woff2", false],
    ["/assets/audio.ogg", "audio/ogg", false],
    ["/assets/file.unknown", "application/octet-stream", false],
  ];
  for (const [url, type, compressed] of types) {
    write(url);
    const reply = await request(url, { "accept-encoding": "br, gzip" });
    assert.equal(reply.headers["Content-Type"], type);
    assert.equal(reply.headers["Content-Encoding"], compressed ? "br" : undefined);
    assert.deepEqual(decoded(reply), source);
  }
  assert.equal((await request("/assets/icon.png", { "accept-encoding": "gzip, identity;q=0" })).status, 406);
});

test("variant ETags, weak/list/wildcard validation and HEAD agree with GET", async t => {
  const { request } = fixture(t);
  const tags = new Set();
  for (const coding of ["identity", "gzip", "br"]) {
    const headers = { "accept-encoding": coding };
    const get = await request(undefined, headers);
    tags.add(get.headers.ETag);
    assert.match(get.headers.ETag, /^"[^"]+"$/);
    assert.equal(get.headers["Cache-Control"], "public, max-age=0, must-revalidate");
    assert.doesNotMatch(get.headers["Cache-Control"], /immutable/);
    const head = await request(undefined, headers, "HEAD");
    assert.deepEqual(head.headers, get.headers);
    assert.equal(head.body, undefined);
    for (const tag of [get.headers.ETag, `"unmatched", W/${get.headers.ETag}`, "*"]) {
      for (const method of ["GET", "HEAD"]) {
        const reply = await request(undefined, { ...headers, "if-none-match": tag }, method);
        assert.equal(reply.status, 304);
        assert.equal(reply.body, undefined);
        assert.equal(reply.headers.ETag, get.headers.ETag);
        assert.equal(reply.headers.Vary, "Accept-Encoding");
        assert.equal(reply.headers["Content-Encoding"], get.headers["Content-Encoding"]);
      }
    }
  }
  assert.equal(tags.size, 3, "strong ETags must distinguish encoded representations");
  const identityTag = (await request()).headers.ETag;
  assert.equal((await request(undefined, { "accept-encoding": "gzip", "if-none-match": identityTag })).status, 200);
  for (const [existing, expected] of [["Origin", "Origin, Accept-Encoding"], ["accept-encoding", "accept-encoding"], ["*", "*"]]) {
    assert.equal((await request(undefined, {}, "GET", { vary: existing })).headers.Vary, expected);
  }
});

test("HEAD errors have no body, and unsupported methods never enter the cache", async t => {
  const { request } = fixture(t);
  for (const [url, status] of [["/missing.js", 404], ["/%E0%A4%A", 400], ["/../outside.js", 403], ["/".repeat(8193), 414]]) {
    const reply = await request(url, {}, "HEAD");
    assert.equal(reply.status, status);
    assert.equal(reply.body, undefined);
    assert.match(reply.headers["Cache-Control"], /no-store/);
  }
  const refused = await request(undefined, { "accept-encoding": "*;q=0" }, "HEAD");
  assert.equal(refused.status, 406); assert.equal(refused.body, undefined);
  const post = await request(undefined, {}, "POST");
  assert.equal(post.status, 405); assert.equal(post.headers.Allow, "GET, HEAD");
  assert.equal(post.headers.ETag, undefined);
});

test("HTML, dynamic paths and credential-bearing requests bypass both caches and validators", async t => {
  const { write, request } = fixture(t);
  for (const url of ["/index.html", "/login.js", "/api/status.json", "/config.json", "/assets/access_token.json"]) write(url);
  const read = t.mock.method(fs.promises, "readFile");
  const cases = [
    ["/"], ["/login.js"], ["/api/status.json"], ["/config.json"], ["/assets/access_token.json"],
    ["/assets/../api/status.json"],
    ["/src/main.js?token=secret"], ["/src/main.js?access%5Ftoken=secret"],
    ["/src/main.js?v=1&ticket=secret"], ["/src/main.js?code=secret"],
    ["/src/main.js", { authorization: "Bearer secret" }],
    ["/src/main.js", { cookie: "session=secret" }],
    ["/src/main.js", { "x-access-token": "secret" }],
    ["/src/main.js", { "cache-control": "no-store" }],
    ["/src/main.js", {}, { "set-cookie": "session=secret" }],
    ["/src/main.js", {}, { "cache-control": "private" }],
  ];
  await request(); // A public warm entry must not be reused by no-store requests.
  for (const [url, headers = {}, existing = {}] of cases) {
    const before = read.mock.callCount();
    for (let i = 0; i < 2; i++) {
      const reply = await request(url, { ...headers, "accept-encoding": "gzip", "if-none-match": "*" }, "GET", existing);
      assert.equal(reply.status, 200, url);
      assert.equal(reply.headers["Cache-Control"], "no-store, max-age=0", url);
      assert.equal(reply.headers.ETag, undefined, url);
      assert.deepEqual(decoded(reply), source);
    }
    assert.equal(read.mock.callCount() - before, 2, `${url} must not use the memory cache`);
  }
});

const privateDataUrls = [
  "/data", "/data/", "/data/server.cfg", "/data/accounts.json", "/data/hot_reload/snapshot.json",
  "/data/server.cfg?v=1", "/data/accounts.json?token=fake", "/data/unknown/public.svg",
  "/data/maps_backup/secret.tmj", "/data/decor-private/secret.svg", "/data/tiles.json",
  "/data/maps/../accounts.json", "/data/tiles/../server.cfg", "/data/decor/../hot_reload/snapshot.json",
  "/data/assets/../accounts.json", "/data/maps/nested/../../accounts.json",
  "/data/maps/%2e%2e/accounts.json", "/data/maps/..%2faccounts.json",
  "/data/maps/%2e%2e%5caccounts.json", "/data/maps/..\\accounts.json",
  "/data/maps/..%20/accounts.json", "/data/maps/.../accounts.json",
  "/data/%61ccounts.json", "/data%2faccounts.json", "/data/maps/../accounts.json/extra/..",
];

function writePrivateData(write) {
  for (const url of ["/data/server.cfg", "/data/accounts.json", "/data/hot_reload/snapshot.json",
    "/data/unknown/public.svg", "/data/maps_backup/secret.tmj", "/data/decor-private/secret.svg", "/data/tiles.json"]) {
    write(url, "temporary fake private content");
  }
}

test("private data and normalized aliases are denied before any filesystem access", async t => {
  const { write, request } = fixture(t);
  writePrivateData(write);
  write("/data/maps/public.tmj");
  const stat = t.mock.method(fs.promises, "stat"), read = t.mock.method(fs.promises, "readFile");
  for (const url of privateDataUrls) {
    for (const method of ["GET", "HEAD"]) {
      const reply = await request(url, { "accept-encoding": "br, gzip", "if-none-match": "*" }, method);
      assert.equal(reply.status, 404, `${method} ${url}`);
      assert.equal(reply.body, method === "HEAD" ? undefined : "Not found");
      assert.equal(reply.headers.ETag, undefined);
      assert.match(reply.headers["Cache-Control"], /no-store/);
    }
  }
  assert.equal(stat.mock.callCount(), 0, "denied paths must not even be statted");
  assert.equal(read.mock.callCount(), 0, "no-store alone must not permit private reads");
});

test("maps, tiles and decor retain normal serving, compression and validation", async t => {
  const { write, request } = fixture(t);
  for (const url of ["/data/maps/nested/public.tmj", "/data/tiles/public.svg", "/data/decor/nested/public.svg"]) {
    write(url);
    for (const coding of ["identity", "gzip", "br"]) {
      const headers = { "accept-encoding": coding };
      const reply = await request(`${url}?v=1`, headers);
      assert.equal(reply.status, 200, url);
      assert.deepEqual(decoded(reply), source);
      assert.equal(reply.headers["Cache-Control"], "public, max-age=0, must-revalidate");
      assert.equal((await request(url, { ...headers, "if-none-match": reply.headers.ETag })).status, 304);
      const head = await request(url, headers, "HEAD");
      assert.equal(head.status, 200); assert.equal(head.body, undefined);
      assert.deepEqual(head.headers, reply.headers);
    }
  }
  const alias = await request("/data/maps/../tiles/public.svg");
  assert.equal(alias.status, 200); assert.deepEqual(alias.body, source);
});

test("warm and concurrent requests reuse reads, hashes and compressed results across version queries", async t => {
  const { request } = fixture(t);
  const read = t.mock.method(fs.promises, "readFile");
  const hash = t.mock.method(crypto, "createHash");
  const gzip = t.mock.method(zlib, "gzip"), brotli = t.mock.method(zlib, "brotliCompress");
  const replies = await Promise.all(Array.from({ length: 16 }, (_, i) =>
    request(`/src/main.js?v=${i}`, { "accept-encoding": i % 2 ? "gzip" : "br" })));
  for (const reply of replies) assert.deepEqual(decoded(reply), source);
  assert.equal(read.mock.callCount(), 1);
  assert.equal(gzip.mock.callCount(), 1);
  assert.equal(brotli.mock.callCount(), 1);
  assert.equal(hash.mock.callCount(), 3);
  for (const accept of ["identity", "gzip", "br"]) {
    const first = await request(undefined, { "accept-encoding": accept });
    const again = await request("/src/main.js?version=changed", { "accept-encoding": accept });
    assert.strictEqual(first.body, again.body);
    assert.equal((await request(undefined, { "accept-encoding": accept, "if-none-match": first.headers.ETag })).status, 304);
  }
  assert.equal(read.mock.callCount(), 1);
  assert.equal(hash.mock.callCount(), 3);
  assert.equal(gzip.mock.callCount() + brotli.mock.callCount(), 2);
});

test("mtime/size updates, deletion and recreation invalidate every representation", async t => {
  const { write, request } = fixture(t);
  const file = write("/src/main.js");
  const read = t.mock.method(fs.promises, "readFile");
  const previous = new Map();
  const verify = async body => {
    for (const coding of ["identity", "gzip", "br"]) {
      const reply = await request(undefined, { "accept-encoding": coding, "if-none-match": previous.get(coding) || '"missing"' });
      assert.equal(reply.status, 200);
      assert.deepEqual(decoded(reply), body);
      assert.notEqual(reply.headers.ETag, previous.get(coding));
      previous.set(coding, reply.headers.ETag);
    }
  };
  await verify(source);
  const before = fs.statSync(file);
  const sameSize = Buffer.alloc(source.length, 0x62);
  fs.writeFileSync(file, sameSize);
  fs.utimesSync(file, before.atime, new Date(before.mtimeMs + 2000));
  assert.equal(fs.statSync(file).size, before.size);
  await verify(sameSize);
  const fixedTime = new Date("2020-01-01T00:00:00Z");
  fs.utimesSync(file, fixedTime, fixedTime);
  await request();
  const larger = Buffer.concat([sameSize, Buffer.from(" appended")]);
  fs.writeFileSync(file, larger);
  fs.utimesSync(file, fixedTime, fixedTime);
  assert.equal(fs.statSync(file).mtimeMs, fixedTime.getTime());
  await verify(larger);
  fs.unlinkSync(file);
  assert.equal((await request(undefined, { "if-none-match": "*" })).status, 404);
  write("/src/main.js", "recreated");
  await verify(Buffer.from("recreated"));
  assert.equal(read.mock.callCount(), 5, "one read per observed file version, not per encoding");
});

test("LRU file/byte limits include compressed buffers and bypass oversized entries", async t => {
  const { write, request } = fixture(t, { maxEntries: 2, maxBytes: source.length * 3 });
  write("/a.js"); write("/b.js"); write("/c.js");
  const read = t.mock.method(fs.promises, "readFile");
  await request("/a.js"); await request("/b.js"); await request("/a.js"); await request("/c.js");
  assert.equal(read.mock.callCount(), 3);
  await request("/a.js"); assert.equal(read.mock.callCount(), 3, "recently used a survives eviction");
  await request("/b.js"); assert.equal(read.mock.callCount(), 4, "least recently used b is reloaded");

  const limited = fixture(t, { maxBytes: source.length * 2, maxEntries: 10 });
  limited.write("/a.js"); limited.write("/b.js");
  await limited.request("/a.js"); await limited.request("/b.js");
  const count = read.mock.callCount();
  await limited.request("/b.js", { "accept-encoding": "gzip" });
  await limited.request("/b.js", { "accept-encoding": "br" });
  assert.equal(read.mock.callCount(), count);
  await limited.request("/a.js");
  assert.equal(read.mock.callCount(), count + 1, "compressed bytes must evict a source buffer when the budget is full");

  for (const options of [{ maxFileBytes: 8 }, { maxBytes: 8 }, { maxEntries: 0 }]) {
    const oversize = fixture(t, options);
    const before = read.mock.callCount();
    for (let i = 0; i < 2; i++) assert.deepEqual(decoded(await oversize.request(undefined, { "accept-encoding": "gzip" })), source);
    assert.equal(read.mock.callCount(), before + 2);
  }
  const noVariantRoom = fixture(t, { maxBytes: source.length });
  const gzip = t.mock.method(zlib, "gzip");
  const before = read.mock.callCount();
  await noVariantRoom.request(undefined, { "accept-encoding": "gzip" });
  await noVariantRoom.request(undefined, { "accept-encoding": "gzip" });
  assert.equal(read.mock.callCount(), before + 1);
  assert.equal(gzip.mock.callCount(), 2, "variants that exceed the byte budget are not retained");
});

test("a file modified during a read cannot poison the cache", async t => {
  const { write, request } = fixture(t);
  const file = write("/src/main.js");
  const originalRead = fs.promises.readFile;
  let changed = false;
  t.mock.method(fs.promises, "readFile", async (...args) => {
    const body = await originalRead(...args);
    if (!changed && args[0] === file) {
      changed = true;
      fs.writeFileSync(file, "replacement content");
    }
    return body;
  });
  const first = await request(undefined, { "accept-encoding": "gzip" });
  assert.deepEqual(decoded(first), source);
  const next = await request(undefined, { "accept-encoding": "gzip", "if-none-match": first.headers.ETag });
  assert.equal(next.status, 200);
  assert.equal(decoded(next).toString(), "replacement content");
});

test("late compression of an old version cannot replace a newer cached version", async t => {
  const { write, request } = fixture(t);
  const read = t.mock.method(fs.promises, "readFile");
  const originalGzip = zlib.gzip;
  let releaseOld, started;
  const oldStarted = new Promise(resolve => { started = resolve; });
  let first = true;
  const gzip = t.mock.method(zlib, "gzip", (...args) => {
    if (first) {
      first = false;
      releaseOld = () => originalGzip(...args);
      started();
    } else {
      return originalGzip(...args);
    }
  });
  const headers = { "accept-encoding": "gzip" };
  const oldRequest = request(undefined, headers);
  await oldStarted;
  let current;
  try {
    write("/src/main.js", "new version");
    current = await request(undefined, headers);
    assert.equal(decoded(current).toString(), "new version");
  } finally {
    releaseOld();
    assert.deepEqual(decoded(await oldRequest), source);
  }
  const cached = await request(undefined, { ...headers, "if-none-match": current.headers.ETag });
  assert.equal(cached.status, 304);
  assert.equal(read.mock.callCount(), 2);
  assert.equal(gzip.mock.callCount(), 2);
});

test("failed reads and compressions are retried without retaining rejected work", async t => {
  const { request } = fixture(t);
  const originalRead = fs.promises.readFile, originalGzip = zlib.gzip;
  let failRead = true, failGzip = true;
  t.mock.method(fs.promises, "readFile", (...args) => {
    if (failRead) { failRead = false; return Promise.reject(Object.assign(new Error("test read failure"), { code: "EIO" })); }
    return originalRead(...args);
  });
  t.mock.method(zlib, "gzip", (...args) => {
    if (failGzip) { failGzip = false; queueMicrotask(() => args.at(-1)(new Error("test compression failure"))); return; }
    return originalGzip(...args);
  });
  const headers = { "accept-encoding": "gzip" };
  assert.equal((await request(undefined, headers)).status, 500);
  assert.equal((await request(undefined, headers)).status, 500);
  assert.deepEqual(decoded(await request(undefined, headers)), source);
});

function rawRequest(port, url, headers = {}, method = "GET") {
  return new Promise((resolve, reject) => {
    const req = http.request({ host: "127.0.0.1", port, path: url, method, headers, agent: false }, res => {
      const chunks = [];
      res.on("data", chunk => chunks.push(chunk));
      res.on("end", () => resolve({ status: res.statusCode, headers: res.headers, body: Buffer.concat(chunks) }));
      res.on("error", reject);
    });
    req.setTimeout(10000, () => req.destroy(new Error("HTTP test timeout")));
    req.on("error", reject);
    req.end();
  });
}

async function startBridge(t, root = repoRoot) {
  const child = spawn(process.execPath, [path.join(repoRoot, "tools/web_client_server.js")], {
    env: { ...process.env, WEB_HOST: "127.0.0.1", WEB_PORT: "0", FLORRBT_ROOT: root },
    stdio: ["ignore", "pipe", "pipe"], windowsHide: true,
  });
  const exited = once(child, "exit");
  t.after(async () => { if (child.exitCode === null && child.signalCode === null) child.kill(); await exited; });
  return new Promise((resolve, reject) => {
    let output = "";
    const timer = setTimeout(() => reject(new Error(`Server startup timed out: ${output}`)), 10000);
    const collect = chunk => {
      output += chunk.toString();
      const match = /http:\/\/127\.0\.0\.1:(\d+)/.exec(output);
      if (match) { clearTimeout(timer); resolve(Number(match[1])); }
    };
    child.stdout.on("data", collect); child.stderr.on("data", collect);
    child.once("error", error => { clearTimeout(timer); reject(error); });
    child.once("exit", () => { clearTimeout(timer); reject(new Error(`Server exited: ${output}`)); });
  });
}

test("production HTTP rejects private data aliases using only temporary fake files", { timeout: 20000 }, async t => {
  const { root, write } = fixture(t);
  write("/index.html");
  writePrivateData(write);
  for (const dir of ["maps", "tiles", "decor"]) write(`/data/${dir}/public.svg`);
  const port = await startBridge(t, root);
  for (const url of privateDataUrls) {
    for (const method of ["GET", "HEAD"]) {
      const reply = await rawRequest(port, url, { "accept-encoding": "gzip", "if-none-match": "*" }, method);
      assert.equal(reply.status, 404, `${method} ${url}`);
      assert.equal(reply.body.toString(), method === "HEAD" ? "" : "Not found");
      assert.equal(reply.headers.etag, undefined);
    }
  }
  for (const dir of ["maps", "tiles", "decor"]) {
    const reply = await rawRequest(port, `/data/${dir}/public.svg`, { "accept-encoding": "gzip" });
    assert.equal(reply.status, 200);
    assert.deepEqual(zlib.gunzipSync(reply.body), source);
  }
});

test("production server keeps its call signature and compresses the real garden map", { timeout: 20000 }, async t => {
  const port = await startBridge(t);
  const map = fs.readFileSync(path.join(repoRoot, "data/maps/garden.tmj"));
  for (const coding of ["identity", "gzip", "br"]) {
    const headers = { "accept-encoding": coding };
    const get = await rawRequest(port, "/data/maps/garden.tmj", headers);
    assert.equal(get.status, 200);
    assert.equal(get.headers["content-type"], "application/json; charset=utf-8");
    assert.equal(Number(get.headers["content-length"]), get.body.length);
    assert.deepEqual(decoded({ ...get, headers: { "Content-Encoding": get.headers["content-encoding"] } }), map);
    if (coding !== "identity") assert.ok(get.body.length < map.length / 10);
    t.diagnostic(`garden.tmj ${coding}: ${get.body.length} bytes (${(100 * (1 - get.body.length / map.length)).toFixed(2)}% reduction)`);
    const head = await rawRequest(port, "/data/maps/garden.tmj", headers, "HEAD");
    assert.equal(head.status, 200); assert.equal(head.body.length, 0);
    for (const name of ["content-length", "content-type", "content-encoding", "etag", "vary"]) assert.equal(head.headers[name], get.headers[name]);
    const cached = await rawRequest(port, "/data/maps/garden.tmj", { ...headers, "if-none-match": get.headers.etag });
    assert.equal(cached.status, 304); assert.equal(cached.body.length, 0);
  }
  for (const url of ["/styles.css", "/src/asset_manifest.js"]) {
    const reply = await rawRequest(port, url, { "accept-encoding": "gzip" });
    assert.equal(reply.status, 200); assert.equal(reply.headers["content-encoding"], "gzip");
    assert.equal(reply.headers["cache-control"], "public, max-age=0, must-revalidate");
  }
  const credential = await rawRequest(port, "/src/asset_manifest.js?token=secret", { "if-none-match": "*" });
  assert.equal(credential.status, 200); assert.match(credential.headers["cache-control"], /no-store/);
  assert.equal(credential.headers.etag, undefined);
  const oauth = await rawRequest(port, "/oauth/callback/discord?code=secret");
  assert.equal(oauth.status, 200); assert.equal(oauth.headers["cache-control"], "no-store");
  assert.equal(oauth.headers.etag, undefined);
});
