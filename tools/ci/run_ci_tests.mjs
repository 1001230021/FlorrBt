// Each script runs in its own process. Several fixtures replace browser globals.
import { readdirSync, mkdirSync, writeFileSync } from "node:fs";
import { spawnSync } from "node:child_process";
import { fileURLToPath } from "node:url";

const root = fileURLToPath(new URL("../../", import.meta.url));
const group = process.argv[2];
const suites = { fast: [], browser: [], native: [] };
if (!Object.hasOwn(suites, group)) throw new Error("Expected fast, browser or native");

const browser = new Set([
  "animated_sprite_textures", "blood_ritual_render", "canvas_memory", "dandelion_orientation",
  "detachment_render", "entity_detachment", "equipment_drag_browser", "ghost_flower_petal_scale",
  "leech_wasp_render", "mecha_missile_animation", "menu_death_integration", "mob_info_browser",
  "native_mob_render", "native_petal_fidelity", "panel_lifecycle", "reference_textures",
  "room_config_ui", "start_menu", "virtual_rows_dom", "zoom_mecha_browser",
]);
const optionalBrowser = new Set(["map_seams", "mobile_touch_layout", "scene_layers", "talent_rotation"]);
const native = new Set(["bubble_behavior", "server_lifecycle"]);
const pixels = new Set(["map_seams", "minimap_raster"]);
const files = readdirSync(root + "tools").filter(f => /^test_.*\.mjs$/.test(f)).sort();
for (const file of files) {
  const name = file.slice(5, -4);
  // This interactive preview listens until explicitly stopped.
  if (name === "death_visual_server") continue;
  const suite = browser.has(name) ? "browser" : native.has(name) ? "native" : "fast";
  suites[suite].push([file, ...(pixels.has(name) ? ["--pixels"] : [])]);
  if (optionalBrowser.has(name)) suites.browser.push([file, "--browser"]);
}
for (const name of [...browser, ...optionalBrowser, ...native, ...pixels]) {
  if (!files.includes("test_" + name + ".mjs")) throw new Error("Missing test: " + name);
}
const cases = suites[group];
if (!cases.length) throw new Error("No tests discovered");
const out = root + "artifacts/ci/" + group;
mkdirSync(out, {recursive: true});
const failed = [];
for (const [file, ...args] of cases) {
  const result = spawnSync(process.execPath, ["tools/" + file, ...args], {
    cwd: root, encoding: "utf8", timeout: 180_000, windowsHide: true, maxBuffer: 16 * 1024 * 1024,
  });
  const log = [result.stdout, result.stderr, result.error?.message].filter(Boolean).join("\n");
  writeFileSync(out + "/" + file + ".log", log);
  if (result.status !== 0 || result.error) {
    failed.push(file);
    if (process.env.GITHUB_ACTIONS === "true") {
      console.error("::error file=tools/" + file + "::" + group + " regression failed in " + file);
    }
    console.error("FAIL", file, result.signal || result.status, log.slice(0, 1200), log.slice(1200).slice(-700));
  } else console.log("PASS", file, ...args);
}
console.log(group, cases.length - failed.length, "/", cases.length, "passed", ...failed);
if (failed.length) process.exitCode = 1;
