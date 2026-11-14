// 校验 C++ 与 JS 两份命令注册表一致，并确认命令编码器输出与原 pack 函数逐字节相同。
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import {
  CommandId,
  commands,
  coreCommandHash,
  findCommand,
  commandById,
} from '../web/src/command_ids.js';
import { encodeCommand } from '../web/src/command_codec.js';
import {
  packChat,
  packInputFrame,
  packSkill,
  packTalentRequest,
} from '../web/src/protocol.js';

const header = readFileSync(new URL('../src/Shared/command_ids.h', import.meta.url), 'utf8');
const cppRows = [...header.matchAll(
  /\{(ECommandId::\w+),\s*"([\w.]+)",\s*ECommandShape::(\w+),\s*ECommandWire::(\w+),\s*0x([0-9a-f]+),\s*(\d+)\}/g,
)].map(match => ({
  name: match[2],
  shape: match[3],
  wire: match[4],
  packetType: parseInt(match[5], 16),
  sinceVersion: Number(match[6]),
}));

assert.equal(cppRows.length, commands.length, 'registry entry count must match');
const shapeNames = ['Instant', 'Sustained', 'Transactional'];
const wireNames = ['Binary', 'ControlJson'];
for (let index = 0; index < cppRows.length; index += 1) {
  const cpp = cppRows[index];
  const js = commands[index];
  assert.equal(cpp.name, js.name, `name mismatch at ${index}`);
  assert.equal(cpp.shape, shapeNames[js.shape], `shape mismatch for ${js.name}`);
  assert.equal(cpp.wire, wireNames[js.wire], `wire mismatch for ${js.name}`);
  assert.equal(cpp.packetType, js.packetType, `packet type mismatch for ${js.name}`);
  assert.equal(cpp.sinceVersion, js.sinceVersion, `sinceVersion mismatch for ${js.name}`);
}

assert.equal(new Set(commands.map(spec => spec.id)).size, commands.length, 'command ids must be unique');
assert.equal(new Set(commands.map(spec => spec.name)).size, commands.length, 'command names must be unique');
assert.equal(findCommand('chat.say').id, CommandId.chatSay);
assert.equal(commandById(CommandId.roomConfigApply).name, 'room_config.apply');
assert.equal(coreCommandHash(), 0xf59b0e86, 'core command hash changed; update both sides together');

const same = (actual, expected, label) => {
  assert.ok(actual && expected, `${label} encoder returned null`);
  assert.deepEqual(Array.from(actual), Array.from(expected), `${label} bytes changed`);
};
same(
  encodeCommand(CommandId.chatSay, { flag: 1, message: 'hello' }),
  packChat(1, 'hello'),
  'chat.say',
);
same(
  encodeCommand(CommandId.skillUse, { skillIndex: 3 }),
  packSkill(3),
  'skill.use',
);
same(
  encodeCommand(CommandId.talentAllocate, { action: 'remove', talents: [{ id: 15, rarity: 1, rank: 0 }] }),
  packTalentRequest('remove', [{ id: 15, rarity: 1, rank: 0 }]),
  'talent.allocate',
);
same(
  encodeCommand(CommandId.inputFrame, {
    sequence: 7, targetServerTick: 0, moveX: 1, moveY: -1, attacking: true, defending: false, digging: false,
  }),
  packInputFrame(7, 0, 1, -1, true, false, false),
  'input.frame',
);
// packChat 会截断超长文本（最多 180 字节），编码器必须保持同样的截断结果。
const longChat = 'x'.repeat(400);
assert.deepEqual(
  Array.from(encodeCommand(CommandId.chatSay, { flag: 0, message: longChat })),
  Array.from(packChat(0, longChat)),
  'over-long chat must be truncated the same way as packChat',
);
assert.equal(encodeCommand(CommandId.roomConfigApply, {}), null, 'control-plane command has no binary encoder');

console.log('PASS command registry parity, hash and byte-identical encoding');
