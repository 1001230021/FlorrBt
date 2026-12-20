// Build the static client's data directory. The Node gateway serves data/ directly.
import assert from "node:assert/strict";
import { copyFileSync, existsSync, mkdirSync, readFileSync, readdirSync } from "node:fs";
import { dirname, posix } from "node:path";
import { fileURLToPath } from "node:url";

const root = fileURLToPath(new URL("../../", import.meta.url));
const json = file => JSON.parse(readFileSync(file, "utf8").replace(/^\uFEFF/, ""));
const manifest = json(root + "tools/generators/web_data_manifest.json");
const output = root + "build/web/data/";
const allowed = /^(?:maps\/[\w/-]+\.tmj|tiles\/[\w/-]+\.(?:tsj|svg|png))$/;

function collect(dir, prefix = "") {
  const files = [];
  for (const entry of readdirSync(dir + prefix, {withFileTypes:true})) {
    const name = prefix + entry.name;
    if (entry.isDirectory()) files.push(...collect(dir, name + "/"));
    else if (entry.isFile()) files.push(name);
    else throw new Error("Unexpected resource entry: " + name);
  }
  return files;
}

function references(name, source) {
  if (!/\.(tmj|tsj)$/.test(name)) return [];
  const doc = json(source);
  const refs = [];
  for (const set of doc.tilesets ?? [doc]) {
    if (set.source) refs.push(set.source);
    if (set.image) refs.push(set.image);
    for (const tile of set.tiles ?? []) if (tile.image) refs.push(tile.image);
  }
  return refs.map(ref => posix.join(posix.dirname(name), ref));
}

export function planWebData() {
  const server = root + "data/", client = root + "web/data/";
  const shared = new Set(["maps/", "tiles/"].flatMap(prefix => collect(server, prefix)).filter(f => allowed.test(f)));
  const overrides = new Set(manifest.client);
  const local = new Set(collect(client));
  assert.deepEqual(local, overrides, "Declare client-only resources in web_data_manifest.json; generated copies belong in build/web/data");
  const roots = [...manifest.client, ...manifest.shared];
  assert.equal(new Set(roots).size, roots.length, "Duplicate static resource root");
  for (const name of shared) {
    for (const ref of references(name, server + name))
      assert.ok(shared.has(ref), name + " references missing server resource " + ref);
  }
  const result = new Map();
  function include(name, owner) {
    if (result.has(name)) return;
    assert.ok(allowed.test(name), "Unsupported static resource: " + name);
    const override = overrides.has(name);
    assert.ok((override ? local : shared).has(name), owner + " references missing resource " + name);
    const source = (override ? client : server) + name;
    result.set(name, source);
    for (const ref of references(name, source)) include(ref, name);
  }
  for (const name of roots) include(name, "web_data_manifest.json");
  return result;
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const plan = planWebData();
  // Refuse to mix an old release with the new one or silently publish extra files.
  if (existsSync(output)) {
    for (const name of collect(output)) assert.ok(plan.has(name), "Stale static output: " + name);
  }
  for (const [name, source] of plan) {
    mkdirSync(dirname(output + name), {recursive:true});
    copyFileSync(source, output + name);
  }
  console.log("Published", plan.size, "resources to build/web/data");
}
