// 等待房配置入口由服务端特征清单声明：未声明时按钮隐藏，声明后从快捷栏打开，
// 撤销权限时面板关闭。同时校验 game.js 不再用 schema 到达与否控制按钮。
import assert from 'node:assert/strict';
import vm from 'node:vm';
import { readFileSync } from 'node:fs';
import { isNewerUint32Sequence, ServerType } from '../web/src/protocol.js';

const read = path => readFileSync(new URL(path, import.meta.url), 'utf8');

// 1) game.js：注册 room_config 特征并复用快捷栏按钮，入口命令同样走特征层。
const game = read('../web/src/game.js');
const waitingSource = read('../web/src/controllers/waiting/room_config_feature.js');
assert.match(game, /installWaitingRoomConfig\(\{[\s\S]*?button: quickRoomConfigBtn/s,
  'waiting controller installs the room config entry on the quick action button');
assert.match(waitingSource, /registerClientFeature\('room_config',\s*\{\s*button,/s,
  'waiting controller owns feature registration');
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
let panelOpen = false, opened = 0, reset = null, requests = 0, applied = null, rendered = null, result = null;
const handled = [], handlers = new Map();
const panel = {
  toggle(force) { toggles.push(force ?? 'toggle'); panelOpen = force === undefined ? !panelOpen : !!force; },
  hide() { panelOpen = false; }, isOpen: () => panelOpen,
  render(...args) { rendered = args; }, setResult(value) { result = value; },
};
const client = {
  request() { requests++; }, apply(changes) { applied = changes; return true; },
  handle(kind, data) { handled.push([kind, data]); }, reset() { handled.length = 0; },
};
let panelOptions, clientOptions;
const waiting = waitingSource.replace(/^import[^\n]+\n/gm, '').replace(/^export /gm, '');
const install = vm.runInNewContext(`${waiting};installWaitingRoomConfig`, {
  registerClientFeature: api.registerClientFeature, ServerType,
  createRoomConfigPanel: options => { panelOptions = options; return panel; },
  createRoomConfigClient: options => { clientOptions = options; return client; },
});
const installed = install({ manager: {}, state, button, send() {}, onOpen() { opened++; },
  registerMessageHandler: (type, callback) => handlers.set(type, callback),
  registerConnectionReset: callback => { reset = callback; } });
assert.equal(installed.panel, panel); assert.equal(installed.client, client);
panelOptions.onOpen(); assert.equal(opened, 1); assert.equal(requests, 1);
panelOptions.onRefresh(); assert.equal(requests, 2);
const changes = [{path:'controller.start_team',value:'3'}];
assert.equal(panelOptions.onApply(changes), true); assert.equal(applied, changes);
for (const [type, kind] of [[ServerType.RoomConfigSchema, 'schema'],
  [ServerType.RoomConfigState, 'state'], [ServerType.RoomConfigResult, 'result']]) {
  const data = { v:1, source:kind }; handlers.get(type)({ data });
  assert.equal(handled.at(-1)[0],kind); assert.equal(handled.at(-1)[1],data);
}
clientOptions.onUpdate({ schema:{revision:1}, state:{revision:1}, lastResult:{accepted:true}, pending:false });
assert.equal(rendered[0].revision,1); assert.equal(rendered[1].revision,1); assert.equal(rendered[2].pending,false);
assert.equal(result.accepted,true);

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
panelOpen = true; reset(); assert.equal(panelOpen, false); assert.equal(handled.length,0);

console.log('PASS waiting room config entry: feature-driven quick action, read-only access and revocation');
