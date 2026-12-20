import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
const read = file => readFileSync(new URL("../" + file, import.meta.url), "utf8");
const report = read("src/Server/report.cpp"), mail = read("src/Server/Auth/email_verification_service.cpp");
for (const [name, source] of [["reports", report], ["mail", mail]]) {
  assert.doesNotMatch(source, /std::system\s*\(|\b_?popen\s*\(|temp_directory_path|ShellQuote/, name);
}
assert.match(report, /cancellation\.request_stop\(\)/);
assert.match(report, /job\.diagnostic/);
assert.match(mail, /remote_transport::SendMail/);
assert.match(mail, /m_cancellation\.request_stop\(\)/);
assert.match(read("src/Server/main.cpp"), /if \(server\.Init\(\)\) server\.Run\(\)/);
const cmake = ["CMakeLists.txt", "tests/CMakeLists.txt", "tests/RuntimeTests.cmake"].map(read).join("\n");
const workflow = read(".github/workflows/build-server.yml");
assert.match(workflow, /cmake --build --preset ci\b/);
assert.match(workflow, /ctest --preset ci\b/);
const presets = JSON.parse(read("CMakePresets.json"));
const builtTargets = new Set(presets.buildPresets.find(p => p.name === "ci").targets);
assert.ok(builtTargets.has("FlorrBt_Server"));
assert.equal(presets.configurePresets.find(p => p.name === "ci").cacheVariables.FLORRBT_BUILD_RUNTIME_TESTS, "ON");
const registered = [...cmake.matchAll(/add_test\(\s*NAME\s+\S+\s+COMMAND\s+(\w+)/g)];
assert.ok(registered.length > 0, "No native tests found in CMake");
for (const match of registered) {
  assert.ok(builtTargets.has(match[1]), `CTest executable ${match[1]} must be built on a clean CI runner`);
}
assert.match(workflow, /libcurl\.dll/);
assert.match(workflow, /curl-COPYING\.txt/);
const packageScript = read("deploy/windows/package_zip.ps1");
assert.match(packageScript, /Copy-File .*"libcurl\.dll"/);
assert.match(packageScript, /Copy-File .*"curl-COPYING\.txt"/);
assert.match(read("cmake/RemoteTransportDependency.cmake"), /URL_HASH SHA256=[a-f0-9]{64}/);
console.log("PASS shell-free workers, cancellation, explicit startup result, CI test targets and packaged transport");
