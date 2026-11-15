// 等待房配置入口由服务端特征清单声明：未声明时按钮隐藏，声明后从快捷栏打开，
// 撤销权限时面板关闭。同时校验 game.js 不再用 schema 到达与否控制按钮。
import assert from 'node:assert/strict';
import vm from 'node:vm';
import { readFileSync } from 'node:fs';
import { isNewerUint32Sequence } from '../web/src/protocol.js';

const read = path => readFileSync(new URL(path, import.meta.url), 'utf8');

// 1) game.js：注册 room_config 特征并复用快捷栏按钮，入口命令同样走特征层。
const game = read('../web/src/game.js');
assert.match(game, /registerClientFeature\('room_config',\s*\{\s*button: quickRoomConfigBtn/s,
  'room config feature is registered on the quick action button');
assert.match(game, /case 'room_config': return invokeClientFeature\('room_config'\)/);
assert.doesNotMatch(game, /quickRoomConfigBtn\?\.classList\.toggle\('hidden', !schema\)/,
  'button visibility must follow the feature manifest, not the schema payload');
assert.doesNotMatch(game, /quickRoomConfigBtn\?\.addEventListener/, 'registerClientFeature owns the click handler');

// 2) client_features.js：真实模块在等待房清单下的可见性、权限与撤销行为。
const source = read('../web/src/client_features.js')
  .replace(/^import[^\n]+\n/gm, '').replace(/^export /gm, '');
const state = { authenticated: true, playerSessionGeneration: '0000000000000001', worldId: 7,
  worldGeneration: '00000000000000ff', ownerEntityId: 9,
  entities: new Map([[9, { snapshot: { entityGeneration: '0000000000000003' } }]]) };
const hidden = new Map();
let click = null;
const button = { classList: { toggle: (key, value) => hidden.set(key, value) }, style: {}, dataset: {},
  disabled: false, addEventListener: (type, handler) => { click = handler; } };
const toggles = [];
const api = vm.runInNewContext(`${source};({registerClientFeature,applyClientFeatures,featureAllowed,invokeClientFeature,resetClientFeatures})`,
  { state, dom: {}, ui: {}, t: text => text, isNewerUint32Sequence });
api.registerClientFeature('room_config', {
  button, title: 'ui.quick.roomConfig', toggle: force => { toggles.push(force ?? 'toggle'); },
});

const manifest = revision => ({ schema: 1, revision, session: '1', world: 7, worldGeneration: '255', owner: 9, ownerGeneration: '3',
  features: [{ key: 'room_config', order: 40, surfaces: 1, visible: true, access: 3, interaction: 0, badge: false,
    title: 'ui.quick.roomConfig', icon: 'settings' }] });

// 没有清单时按钮不可见，点击不会打开面板。
assert.equal(hidden.size, 0);
assert.equal(api.featureAllowed('room_config'), false);
click();
assert.equal(toggles.length, 0, 'click without manifest does nothing');

// 进入等待世界：快捷栏出现齿轮入口，点击打开面板。
assert.equal(api.applyClientFeatures(manifest(1)), true);
assert.equal(hidden.get('hidden'), false, 'waiting room manifest reveals the quick action');
assert.equal(api.featureAllowed('room_config', 2), true);
click();
assert.deepEqual(toggles.at(-1), 'toggle', 'manifest click opens the panel');

// 只读房间仍可打开面板核对设置，但不能提交。
const readOnly = manifest(2); readOnly.features[0].access = 1;
assert.equal(api.applyClientFeatures(readOnly), true);
assert.equal(api.featureAllowed('room_config', 1), true);
assert.equal(api.featureAllowed('room_config', 2), false);
assert.equal(api.invokeClientFeature('room_config'), true);

// 离开等待世界：清单不再包含该入口，按钮隐藏且面板关闭。
const left = manifest(3); left.features = [];
assert.equal(api.applyClientFeatures(left), true);
assert.equal(hidden.get('hidden'), true);
assert.deepEqual(toggles.at(-1), false, 'revoked feature closes the panel');

api.resetClientFeatures();
assert.equal(hidden.get('hidden'), true);

console.log('PASS waiting room config entry: feature-driven quick action, read-only access and revocation');
