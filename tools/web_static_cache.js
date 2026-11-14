"use strict";

const crypto = require("node:crypto");
const fs = require("node:fs");
const zlib = require("node:zlib");

// Identity is the fallback unless explicitly weighted. Explicit exclusions take
// precedence over '*'; an empty/missing field keeps the unencoded response.
function selectEncoding(header, compressible) {
  const weights = new Map();
  for (const item of String(header || "").split(",")) {
    const [name, ...parameters] = item.trim().toLowerCase().split(";");
    const coding = name.trim() === "x-gzip" ? "gzip" : name.trim();
    if (!coding) continue;
    let quality = 1;
    if (parameters.length) {
      const match = /^\s*q\s*=\s*(0(?:\.\d{0,3})?|1(?:\.0{0,3})?)\s*$/.exec(parameters[0]);
      quality = parameters.length === 1 && match ? Number(match[1]) : 0;
    }
    weights.set(coding, Math.min(weights.get(coding) ?? 1, quality));
  }
  const identity = weights.get("identity") ?? (weights.get("*") === 0 ? 0 : -1);
  let selected = identity === 0 ? null : "identity";
  let best = identity;
  if (compressible) {
    // Brotli wins ties, but a higher explicit identity weight is respected.
    for (const coding of ["br", "gzip"]) {
      const quality = weights.get(coding) ?? weights.get("*") ?? 0;
      if (quality > 0 && (quality > best || (quality === best && selected === "identity"))) {
        selected = coding;
        best = quality;
      }
    }
  }
  return selected;
}

function signature(stat) {
  return `${stat.dev}:${stat.ino}:${stat.size}:${stat.mtimeMs}:${stat.ctimeMs}`;
}

function representation(body, cacheable) {
  return {
    body,
    etag: cacheable ? `"${crypto.createHash("sha256").update(body).digest("base64")}"` : undefined,
  };
}

// One LRU budget covers source buffers AND all compressed variants. Entries are
// keyed by resolved filename (never query strings), and stat is checked on every
// request. In-flight reads/compressions are shared, but never retained on error.
function createStaticFileCache(options = {}) {
  const maxBytes = options.maxBytes ?? 32 * 1024 * 1024;
  const maxEntries = options.maxEntries ?? 256;
  const maxFileBytes = options.maxFileBytes ?? 8 * 1024 * 1024;
  for (const value of [maxBytes, maxEntries, maxFileBytes]) {
    if (!Number.isSafeInteger(value) || value < 0) throw new RangeError("Invalid static cache limit");
  }
  const entries = new Map();
  const pending = new Map();
  let bytes = 0;

  function remove(filePath) {
    const entry = entries.get(filePath);
    if (entry) bytes -= entry.bytes;
    entries.delete(filePath);
  }

  function touch(entry) {
    entries.delete(entry.filePath);
    entries.set(entry.filePath, entry);
  }

  function makeRoom(extraBytes, extraEntries) {
    while (bytes + extraBytes > maxBytes || entries.size + extraEntries > maxEntries) {
      remove(entries.keys().next().value);
    }
  }

  async function get(filePath, cacheable = true) {
    let stat;
    try {
      stat = await fs.promises.stat(filePath);
      if (!stat.isFile()) throw Object.assign(new Error("Not a file"), { code: "ENOENT" });
    } catch (error) {
      remove(filePath);
      pending.delete(filePath);
      throw error;
    }
    const version = signature(stat);
    const cached = entries.get(filePath);
    if (cached && cached.version !== version) remove(filePath);
    if (cacheable && cached?.version === version) {
      touch(cached);
      return cached;
    }
    if (cacheable && pending.get(filePath)?.version === version) return pending.get(filePath).promise;

    const job = { version };
    const retain = cacheable && stat.size <= maxFileBytes && stat.size <= maxBytes && maxEntries > 0 &&
      (pending.has(filePath) || pending.size < maxEntries);
    if (retain) pending.set(filePath, job);
    job.promise = (async () => {
      const body = await fs.promises.readFile(filePath);
      // A write/replace during read must not publish a stale cache entry.
      const after = await fs.promises.stat(filePath);
      const entry = {
        filePath, version, bytes: body.length, cacheable,
        variants: new Map([["identity", representation(body, cacheable)]]),
        pending: new Map(),
      };
      if (retain && pending.get(filePath) === job && after.isFile() &&
          signature(after) === version && body.length === stat.size) {
        remove(filePath);
        makeRoom(entry.bytes, 1);
        entries.set(filePath, entry);
        bytes += entry.bytes;
      }
      return entry;
    })();
    try {
      return await job.promise;
    } finally {
      if (pending.get(filePath) === job) pending.delete(filePath);
    }
  }

  async function encode(entry, coding) {
    if (entry.variants.has(coding)) return entry.variants.get(coding);
    if (entry.pending.has(coding)) return entry.pending.get(coding);
    const job = new Promise((resolve, reject) => {
      const done = (error, body) => error ? reject(error) : resolve(representation(body, entry.cacheable));
      const source = entry.variants.get("identity").body;
      if (coding === "br") {
        zlib.brotliCompress(source, { params: { [zlib.constants.BROTLI_PARAM_QUALITY]: 5 } }, done);
      } else if (coding === "gzip") {
        zlib.gzip(source, { level: 6 }, done);
      } else {
        reject(new Error("Unsupported content coding"));
      }
    });
    entry.pending.set(coding, job);
    try {
      const result = await job;
      if (entries.get(entry.filePath) === entry && entry.bytes + result.body.length <= maxBytes) {
        touch(entry);
        makeRoom(result.body.length, 0);
        entry.variants.set(coding, result);
        entry.bytes += result.body.length;
        bytes += result.body.length;
      }
      return result;
    } finally {
      entry.pending.delete(coding);
    }
  }

  return { get, encode };
}

module.exports = { createStaticFileCache, selectEncoding };
