// 客户端指令层：本地展开、绑定持久化、与通讯命令的分界。
import assert from 'node:assert/strict';
import { createClientInstructions, clientInstructionPrefix } from '../web/src/client_instructions.js';

const storage = new Map();
globalThis.localStorage = {
  getItem: key => (storage.has(key) ? storage.get(key) : null),
  setItem: (key, value) => storage.set(key, String(value)),
  removeItem: key => storage.delete(key),
};

const chats = [];
const roomChanges = [];
let opened = null;
const roomConfig = { apply: changes => { roomChanges.push(changes); return true; } };
const instructions = createClientInstructions({
  sendChat: message => chats.push(message),
  roomConfig,
  roomConfigPanel: { show: () => { opened = 'room_config'; } },
  openPanel: name => { opened = name; return name !== 'missing'; },
});

assert.deepEqual(instructions.execute('say hello world'), { ok: true });
assert.deepEqual(chats, ['hello world'], 'say expands to one chat command');

assert.equal(instructions.execute('bind q say hi').ok, true);
assert.equal(instructions.isBound('q'), true);
const keyEvent = { key: 'Q', repeat: false, ctrlKey: false, altKey: false, metaKey: false, prevented: false,
  preventDefault() { this.prevented = true; } };
assert.equal(instructions.handleKey(keyEvent, { typing: false, dead: false }), true);
assert.equal(keyEvent.prevented, true);
assert.deepEqual(chats, ['hello world', 'hi'], 'bound key executes instruction');

// 输入框、死亡、按住重复与组合键都不触发绑定。
for (const flags of [{ typing: true }, { dead: true }]) {
  const event = { ...keyEvent, prevented: false, preventDefault() { this.prevented = true; } };
  assert.equal(instructions.handleKey(event, flags), false);
  assert.equal(event.prevented, false);
}
const repeatEvent = { ...keyEvent, repeat: true, prevented: false, preventDefault() { this.prevented = true; } };
assert.equal(instructions.handleKey(repeatEvent, {}), false);
const ctrlEvent = { ...keyEvent, ctrlKey: true, prevented: false, preventDefault() { this.prevented = true; } };
assert.equal(instructions.handleKey(ctrlEvent, {}), false);

// 绑定持久化：新实例读回同一张表。
const restored = createClientInstructions({ sendChat: () => {}, roomConfig, roomConfigPanel: { show() {} }, openPanel: () => true });
assert.equal(restored.isBound('q'), true);

assert.equal(instructions.execute('ui.open inventory').ok, true);
assert.equal(opened, 'inventory');
assert.equal(instructions.execute('ui.open missing').ok, false);

assert.equal(instructions.execute('room.set controller.start_team=9').ok, true);
assert.deepEqual(roomChanges.at(-1), [{ path: 'controller.start_team', value: '9' }]);
assert.equal(instructions.execute('/room set room.min_players=2').ok, true);
assert.deepEqual(roomChanges.at(-1), [{ path: 'room.min_players', value: '2' }]);
assert.equal(instructions.execute('room.apply').ok, true);
assert.equal(opened, 'room_config');

assert.equal(instructions.execute('nonsense').ok, false, 'unknown instruction rejected');
assert.equal(instructions.execute('say').ok, false, 'say needs text');

// 只有白名单前缀走本地指令层，其余聊天仍发往服务器。
assert.equal(clientInstructionPrefix('/bind q say hi'), true);
assert.equal(clientInstructionPrefix('/room set room.min_players=2'), true);
assert.equal(clientInstructionPrefix('/room apply'), true);
assert.equal(clientInstructionPrefix('/setting start_team 2'), false);
assert.equal(clientInstructionPrefix('hello'), false);

console.log('PASS client instructions: say/bind/ui.open/room.set, guards and chat boundary');
