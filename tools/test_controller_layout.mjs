// Directory ownership is part of the public controller contribution contract.
import assert from 'node:assert/strict';
import { existsSync, readFileSync, readdirSync } from 'node:fs';
import { dirname, resolve, relative, sep } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = fileURLToPath(new URL('../', import.meta.url));
const server = resolve(root, 'src/Server/Game/controllers');
const modes = ['waiting', 'mutable_terrain', 'pvp', 'ant_kingdom', 'deathmatch', 'sandbox', 'mob_pvp', 'termite_mound'];
const read = path => readFileSync(path, 'utf8');
const project = read(resolve(root, 'FlorrBt.Server.vcxproj'));
function* files(base) {
  for (const entry of readdirSync(base, { withFileTypes: true })) {
    const path = resolve(base, entry.name);
    if (entry.isDirectory()) yield* files(path);
    else yield path;
  }
}
assert(existsSync(resolve(server, 'README.md')));
assert(existsSync(resolve(root, 'web/src/controllers/README.md')));
for (const name of modes) {
  for (const extension of ['h', 'cpp']) {
    const path = resolve(server, name, `${name}_controller.${extension}`);
    assert(existsSync(path), `${name} controller must live in its own directory`);
    const item = relative(root, path).split(sep).join('\\');
    assert(project.includes(`Include="${item}"`), `MSBuild must include ${item}`);
  }
}
for (const path of files(resolve(root, 'src/Server/Game'))) {
  if (!path.endsWith('.h')) continue;
  const source = read(path);
  for (const match of source.matchAll(/SnapshotKey\(\)\s*const\s*override\s*\{\s*return\s*"world_controller\.([a-z_]+)"/g)) {
    const name = match[1];
    if (name === 'open') {
      assert.equal(path, resolve(root, 'src/Server/Game/gamecontrollers/opencontroller.h'));
      continue;
    }
    assert(path.startsWith(resolve(server, name) + sep), `${path}: mode must be under controllers/${name}/`);
  }
}
for (const path of files(server)) {
  if (!/\.(h|cpp)$/.test(path)) continue;
  for (const [, token] of read(path).matchAll(/^\s*#\s*include\s*"([^"]+)"/gm)) {
    if (!token.startsWith('.')) continue;
    assert(existsSync(resolve(dirname(path), token)), `${path}: broken relative include ${token}`);
  }
}
for (const name of ['eou_team.h', 'eou_slot_proxy.h', 'entities/eou_mob.h'])
  assert(existsSync(resolve(server, 'ant_kingdom', name)), 'EOU-only helpers must stay in ant_kingdom');
assert(existsSync(resolve(server, 'shared/match_rules.cpp')));
assert(existsSync(resolve(server, 'world_controller_factory.cpp')));

const client = resolve(root, 'web/src/controllers');
for (const path of files(client)) {
  if (path.endsWith('.js')) {
    for (const [, token] of read(path).matchAll(/(?:from\s+|import\s*)['"]([^'"]+)['"]/g)) {
      if (token.startsWith('.')) assert(existsSync(resolve(dirname(path), token)), `${path}: broken import ${token}`);
    }
  } else if (path.endsWith('.css')) {
    for (const [, token] of read(path).matchAll(/@import\s+url\(['"]([^'"]+)['"]\)/g))
      assert(existsSync(resolve(dirname(path), token)), `${path}: broken stylesheet ${token}`);
  }
}
for (const module of ['client', 'ui', 'map_picker']) {
  assert(existsSync(resolve(client, `shared/room_config_${module}.js`)));
  assert(!existsSync(resolve(root, `web/src/room_config_${module}.js`)), 'retired flat modules must not linger');
}
assert(read(resolve(root, 'web/index.html')).includes('./src/controllers/waiting/room_config_feature.css'));
console.log('PASS controller ownership, names, guides, C++/JS/CSS dependencies and MSBuild entries');
