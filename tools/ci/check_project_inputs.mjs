// Run from a checkout, before fetching native dependencies.
import assert from "node:assert/strict";
import { readFileSync, readdirSync } from "node:fs";
import { planWebData } from "../generators/publish_web_data.mjs";
import { fileURLToPath } from "node:url";
import { appVersion } from "../../web/src/version.js";
import { textureKeys } from "../../web/src/reference_texture_data.js";

const root = fileURLToPath(new URL("../../", import.meta.url));
const read = name => readFileSync(root + name, "utf8").replace(/^\uFEFF/, "");
const cmake = read("CMakeLists.txt");
const header = read("src/Shared/version.h");
const protocol = ["major", "minor", "patch"].map(key => {
  const field = header.match(new RegExp("version_" + key + "\\s*=\\s*(\\d+)\\s*;"));
  assert.ok(field, "Missing C++ version_" + key);
  return field[1];
}).join(".");
assert.equal(appVersion, protocol, "Browser handshake differs from C++");
assert.equal(header.match(/\bversion\s*=\s*"([^"]+)"/)?.[1], protocol, "C++ display version");
assert.equal(cmake.match(/project\(FlorrBt\s+VERSION\s+([\d.]+)/)?.[1], protocol, "CMake version");

function files(dir) {
  return readdirSync(root + dir, {withFileTypes:true}).flatMap(entry => {
    const name = dir + "/" + entry.name;
    return entry.isDirectory() ? files(name) : entry.isFile() ? [name] : [];
  });
}
// Compare source ownership per project. The launcher shares the JSON codec.
const cpp = files("src").filter(p => p.endsWith(".cpp"));
const targets = {
  EngineShared: p => /^src\/(Engine|Shared)\//.test(p),
  Server: p => p.startsWith("src/Server/"),
  Launcher: p => p.startsWith("src/Launcher/") || p === "src/Engine/json_value.cpp",
};
for (const [target, belongs] of Object.entries(targets)) {
  const project = "FlorrBt." + target + ".vcxproj";
  const actual = [...read(project).matchAll(/<ClCompile\s+Include="([^"]+)"/g)]
    .map(m => m[1].replaceAll("\\", "/")).filter(p => p.startsWith("src/") && p.endsWith(".cpp"));
  assert.deepEqual(actual.sort(), cpp.filter(belongs).sort(), project + " source list is stale");
}
for (const p of cpp) assert.ok(Object.values(targets).some(fn => fn(p)), "Unassigned source " + p);

// Use CMake's generated target model rather than parsing its build language.
const modelArg = process.argv.slice(2).find(arg => arg === "--cmake" || arg.startsWith("--cmake="));
if (modelArg) {
  const buildDir = modelArg === "--cmake" ? "build/ci" : modelArg.slice("--cmake=".length);
  const dir = buildDir + "/.cmake/api/v1/reply/";
  const index = readdirSync(root + dir).filter(f => /^index-.*\.json$/.test(f)).sort().at(-1);
  assert.ok(index, "Request codemodel-v2 before configuring " + buildDir);
  const model = read(dir + index);
  const reply = JSON.parse(model).reply["codemodel-v2"];
  const config = JSON.parse(read(dir + reply.jsonFile)).configurations.find(c => c.name === "Release");
  function sources(name, prefix = "src/") {
    const target = config.targets.find(t => t.name === "FlorrBt_" + name);
    assert.ok(target, "Missing CMake target " + name);
    return JSON.parse(read(dir + target.jsonFile)).sources.map(s => s.path).filter(p => p.endsWith(".cpp") && p.startsWith(prefix));
  }
  assert.deepEqual(sources("Launcher").sort(), cpp.filter(targets.Launcher).sort());
  assert.deepEqual([...sources("Server"), ...sources("ServerCore")].sort(),
    cpp.filter(p => targets.Server(p) || targets.EngineShared(p)).sort());
  assert.deepEqual(sources("RuntimeTests", "tests/runtime/").sort(),
    files("tests/runtime").filter(p => p.endsWith(".cpp")).sort(),
    "Register all runtime test sources in tests/RuntimeTests.cmake");
  console.log("PASS CMake Release and Visual Studio compile the same production sources");
}

const resources = planWebData();
for (const name of resources.keys()) {
  if (name.endsWith(".svg")) assert.ok(Object.hasOwn(textureKeys, "data/" + name),
    "Missing Canvas drawing: " + name + ". Run node tools/build_reference_textures.mjs");
}
console.log(`PASS protocol ${protocol}, ${cpp.length} C++ sources, ${resources.size} published resources`);
