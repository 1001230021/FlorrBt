// Static inspection only. Compiling a Module validates it without instantiating it.
// node tools/inspect_wasm.mjs path/to/client.wasm build/wasm-inspection
import { readFile, mkdir, writeFile } from "node:fs/promises";
import { resolve, basename } from "node:path";
import { createHash } from "node:crypto";

const [source, destination] = process.argv.slice(2);
if (!source || !destination) throw new Error("Usage: node tools/inspect_wasm.mjs <wasm> <output-directory>");
const bytes = await readFile(resolve(source));
const module = await WebAssembly.compile(bytes);
const decoder = new TextDecoder("utf-8", { fatal: true });
const sectionNames = ["custom", "type", "import", "function", "table", "memory", "global", "export", "start", "element", "code", "data", "data-count", "tag"];

class Reader {
  constructor(start = 0, end = bytes.length) {
    this.position = start;
    this.end = end;
  }
  byte() {
    if (this.position >= this.end) throw new Error("Truncated WASM section");
    return bytes[this.position++];
  }
  unsigned() {
    let value = 0;
    for (let shift = 0; shift <= 28; shift += 7) {
      const byte = this.byte();
      value += (byte & 127) * 2 ** shift;
      if (!(byte & 128)) return value;
    }
    throw new Error("Invalid unsigned LEB128 integer");
  }
  signed() {
    let value = 0;
    for (let shift = 0; shift <= 28; shift += 7) {
      const byte = this.byte();
      value += (byte & 127) * 2 ** shift;
      if (!(byte & 128)) return byte & 64 ? value - 2 ** (shift + 7) : value;
    }
    throw new Error("Invalid signed LEB128 integer");
  }
  take(size) {
    const start = this.position;
    if (size > this.end - start) throw new Error("Section extends past its boundary");
    this.position += size;
    return bytes.subarray(start, this.position);
  }
  string() { return decoder.decode(this.take(this.unsigned())); }
}

const sections = [], memories = [], dataSegments = [], functions = [], strings = [];
const imports = WebAssembly.Module.imports(module);
const importedFunctions = imports.filter(entry => entry.kind === "function").length;
const file = new Reader(8);
while (file.position < file.end) {
  const offset = file.position;
  const id = file.byte();
  const size = file.unsigned();
  const start = file.position;
  file.take(size);
  const reader = new Reader(start, start + size);
  const section = { id, name: sectionNames[id] ?? "unknown", offset, size };
  if (id === 0) section.customName = reader.string();
  else if (id !== 8) section.count = reader.unsigned();
  sections.push(section);

  if (id === 5) {
    for (let index = 0; index < section.count; index++) {
      const flags = reader.unsigned();
      if (flags & ~3) throw new Error("Memory64 limits require a 64-bit reader");
      const minimumPages = reader.unsigned();
      const maximumPages = flags & 1 ? reader.unsigned() : null;
      memories.push({ minimumPages, maximumPages, initialBytes: minimumPages * 65536, shared: !!(flags & 2) });
    }
  }
  if (id === 10) {
    for (let index = 0; index < section.count; index++) {
      const size = reader.unsigned();
      functions.push({ index: importedFunctions + index, offset: reader.position, size });
      reader.take(size);
    }
  }
  if (id !== 11) continue;
  for (let index = 0; index < section.count; index++) {
    const mode = reader.unsigned();
    if (mode > 2) throw new Error(`Unsupported data segment mode ${mode}`);
    const memoryIndex = mode === 2 ? reader.unsigned() : 0;
    let memoryOffset = null;
    if (mode !== 1) {
      if (reader.byte() !== 0x41) throw new Error("Data offset requires an i32.const expression");
      memoryOffset = reader.signed();
      if (reader.byte() !== 0x0b) throw new Error("Unexpected data offset expression");
    }
    const size = reader.unsigned();
    const fileOffset = reader.position;
    const data = reader.take(size);
    dataSegments.push({ index, memoryIndex, memoryOffset, fileOffset, size });
    let start = 0;
    for (let end = 0; end <= data.length; end++) {
      if (end !== data.length && data[end] !== 0) continue;
      if (end - start >= 4) {
        try {
          const text = decoder.decode(data.subarray(start, end));
          if (!/[\x00-\x08\x0b\x0c\x0e-\x1f\x7f]/.test(text) && /[\p{L}\p{N}]/u.test(text)) {
            strings.push({ fileOffset: fileOffset + start, memoryOffset: memoryOffset === null ? null : memoryOffset + start, text });
          }
        } catch { /* Binary data and strings in other encodings are omitted. */ }
      }
      start = end + 1;
    }
  }
}

const assets = new Set(), urls = new Set(), localization = [], uiKeys = new Set(), languages = new Set();
const palette = {}, namedEntries = { Petals: new Set(), Mobs: new Set(), Talents: new Set(), Achievements: new Set() };
for (const entry of strings) {
  for (const match of entry.text.matchAll(/(?:[\w-]+\/)+[\w.-]+\.(?:svg|png|webp|gif|ttf|woff2?|json)\b/g)) assets.add(match[0]);
  for (const match of entry.text.matchAll(/https?:\/\/[^\s<>"'{}]+/g)) urls.add(match[0]);
  const lines = entry.text.split(/\r?\n/);
  const translations = lines.filter(line => /^[A-Za-z][\w/{}.-]*=/.test(line));
  if (translations.length > 20) localization.push({ fileOffset: entry.fileOffset, memoryOffset: entry.memoryOffset, entries: translations.length, text: translations.join("\n") });
  for (const match of entry.text.matchAll(/(?:^|\n)(UI\/[\w/{}.-]+)(?:=|$)/g)) uiKeys.add(match[1]);
  for (const match of entry.text.matchAll(/(?:^|\n)UI\/Language\/Name=([^\r\n]+)/g)) languages.add(match[1]);
  for (const match of entry.text.matchAll(/(?:^|\n)Colors\/([\w/]+)=(#[\da-fA-F]{6})/g)) palette[match[1]] = match[2];
  for (const [namespace, keys] of Object.entries(namedEntries)) {
    for (const match of entry.text.matchAll(new RegExp(`(?:^|\\n)${namespace}/([^/\\n=]+)/Name=`, "g"))) keys.add(match[1]);
  }
}
const summary = {
  file: basename(source), bytes: bytes.length, sha256: createHash("sha256").update(bytes).digest("hex"),
  version: bytes.readUInt32LE(4), sections, memories,
  imports, exports: WebAssembly.Module.exports(module), importedFunctions,
  definedFunctions: functions.length, totalFunctions: importedFunctions + functions.length,
  largestFunctions: [...functions].sort((a, b) => b.size - a.size).slice(0, 20),
  dataSegmentCount: dataSegments.length, dataBytes: dataSegments.reduce((sum, entry) => sum + entry.size, 0),
  customSections: sections.filter(section => section.id === 0).map(section => section.customName),
  stringCount: strings.length, localizationBlocks: localization.map(({ text, ...entry }) => entry),
  languages: [...languages], palette,
  localizedNames: Object.fromEntries(Object.entries(namedEntries).map(([key, values]) => [key, [...values].sort()])),
  embeddedSvgStrings: strings.filter(entry => entry.text.includes("<svg")).length,
  uiKeys: [...uiKeys].sort(), assets: [...assets].sort(), urls: [...urls].sort(),
};
const directory = resolve(destination);
await mkdir(directory, { recursive: true });
await writeFile(resolve(directory, "summary.json"), JSON.stringify(summary, null, 2) + "\n");
await writeFile(resolve(directory, "strings.json"), JSON.stringify(strings, null, 2) + "\n");
await writeFile(resolve(directory, "data-segments.json"), JSON.stringify(dataSegments, null, 2) + "\n");
for (let index = 0; index < localization.length; index++) {
  await writeFile(resolve(directory, `localization-${index}.txt`), localization[index].text + "\n");
}
console.log(JSON.stringify({ bytes: summary.bytes, sha256: summary.sha256, importedFunctions, definedFunctions: functions.length,
  exports: summary.exports.length, memories, dataSegments: dataSegments.length, stringCount: strings.length,
  localizationBlocks: localization.length, assetPaths: assets.size, uiKeys: uiKeys.size, output: directory }, null, 2));
