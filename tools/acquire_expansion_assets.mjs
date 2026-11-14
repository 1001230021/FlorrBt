// node tools/acquire_expansion_assets.mjs [research directory] [--refresh]
// Cached Wiki SVGs are verified against the research manifest; official petal SVGs
// are fetched by the catalog's Wiki ID, never by FBT's runtime ID. No GIFs.
import fs from 'node:fs/promises';
import path from 'node:path';
import { createHash } from 'node:crypto';
import { fileURLToPath } from 'node:url';
import { EXPANSION_MOBS, EXPANSION_MOB_PARTS, EXPANSION_PETALS, MJOLNIR_ASSET } from '../web/src/expansion_content.js';
const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const research = process.argv.slice(2).find(arg => !arg.startsWith('--')) || 'D:/VSProject/FlorrResearch-20261110';
const refresh = process.argv.includes('--refresh');
const hash = (data, algorithm = 'sha256') => createHash(algorithm).update(data).digest('hex');
const manifest = JSON.parse(await fs.readFile(path.join(research, 'mob-svg-manifest.json'), 'utf8'));
const outPath = path.join(root, 'web/assets/expansion/sources.json');
let previous = { files: [] };
try { previous = JSON.parse(await fs.readFile(outPath, 'utf8')); } catch {}
const files = [], unavailable = [];
let lastWikiRequest = 0;
async function download(url) {
  if (new URL(url).hostname.endsWith('wiki.gg')) {
    await new Promise(resolve => setTimeout(resolve, Math.max(0, lastWikiRequest + 3100 - Date.now())));
    lastWikiRequest = Date.now();
  }
  const res = await fetch(url, { signal: AbortSignal.timeout(30000) });
  if (!res.ok) throw new Error(`${res.status} ${url}`);
  return Buffer.from(await res.arrayBuffer());
}
async function acquire(entry, kind, override = {}) {
  const target = override.asset || entry.asset;
  const disk = path.join(root, 'web', target.replace(/^\.\//, ''));
  const wiki = kind === 'mobs' && manifest.files.find(f => f.name === `Mob_${entry.wikiId}.svg`);
  const url = override.url || (wiki ? wiki.url : `https://florr.io/petals/${entry.wikiId}.svg`);
  try {
    let data, origin = 'official download';
    const prior = previous.files.find(f => f.asset === target);
    if (!refresh && prior) {
      try { const bytes = await fs.readFile(disk); if (hash(bytes) === prior.sha256) { data = bytes; origin = prior.acquiredFrom; } } catch {}
    }
    if (!data && wiki) {
      try {
        data = await fs.readFile(path.join(research, wiki.localFile));
        if (hash(data) !== wiki.sha256 || hash(data, 'sha1') !== wiki.sha1) throw new Error('Wiki cache hash mismatch');
        origin = 'verified Wiki research cache';
      } catch (error) { if (error.code !== 'ENOENT') throw error; }
    }
    if (!data) data = await download(url);
    if (!/<svg\b/.test(data.toString('utf8')) || /<script\b|<foreignObject\b|<html\b/i.test(data.toString('utf8'))) throw new Error('Not a safe standalone SVG');
    if (wiki && hash(data, 'sha1') !== wiki.sha1) throw new Error('Wiki hash mismatch');
    await fs.mkdir(path.dirname(disk), { recursive: true });
    await fs.writeFile(disk, data);
    files.push({ name: entry.name, kind, wikiId: entry.wikiId, asset: target, source: url,
      sourcePage: wiki?.descriptionurl || 'https://florrio.wiki.gg/wiki/Game_Files',
      acquiredFrom: origin, sha256: hash(data), bytes: data.length });
    console.log(`OK ${kind}/${entry.name}`);
  } catch (error) {
    unavailable.push({ name: entry.name, kind, asset: target, source: url, reason: error.message });
    console.error(`UNAVAILABLE ${entry.name}: ${error.message}`);
  }
}
for (const entry of EXPANSION_MOBS) await acquire(entry, 'mobs');
for (const entry of EXPANSION_MOB_PARTS) await acquire(entry, 'mobs');
for (const entry of EXPANSION_PETALS) await acquire(entry, 'petals');
await acquire({ name: 'Mjolnir (Unique Fragment)', wikiId: 94, asset: MJOLNIR_ASSET }, 'petals', { url: 'https://florr.io/petals/94_9.svg' });
await acquire({ name: 'Sandstorm', wikiId: 25, asset: './assets/sandstorm.svg' }, 'mobs');
await fs.mkdir(path.dirname(outPath), { recursive: true });
await fs.writeFile(outPath, JSON.stringify({
  attribution: 'Original florr.io game artwork by M28; distributed via official Game_Files links and Florr Wiki. Source URLs and hashes retained per file. No claim of original authorship.',
  retrievedAt: new Date().toISOString(), files, unavailable,
}, null, 2) + '\n');
if (unavailable.length) process.exitCode = 1;
