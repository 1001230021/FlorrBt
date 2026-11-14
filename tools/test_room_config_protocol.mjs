// 验证等待房配置的三个控制面消息：客户端打包、服务端长度头解析、拒绝条件。
import assert from 'node:assert/strict';
import { packRoomConfigRequest, parseServerMessage, ServerType } from '../web/src/protocol.js';

const request = packRoomConfigRequest({ v: 1, requestId: '7', changes: [{ path: 'room.min_players', value: '2' }] });
assert.ok(request, 'request must pack');
assert.equal(request[0], 0xfd);
assert.equal(request[1] | (request[2] << 8), request.length - 3);
const decoded = JSON.parse(new TextDecoder().decode(request.subarray(3)));
assert.equal(decoded.requestId, '7');

assert.ok(packRoomConfigRequest({ v: 1, changes: [] }), 'empty change list is a server-side decision, not a framing error');
assert.equal(packRoomConfigRequest('x'.repeat(16385)), null, 'oversized request rejected');

function frame(type, payload) {
  const body = new TextEncoder().encode(JSON.stringify(payload));
  const out = new Uint8Array(3 + body.length);
  out[0] = type;
  out[1] = body.length & 0xff;
  out[2] = (body.length >> 8) & 0xff;
  out.set(body, 3);
  return out;
}

for (const [type, name] of [
  [ServerType.RoomConfigSchema, 'schema'],
  [ServerType.RoomConfigState, 'state'],
  [ServerType.RoomConfigResult, 'result'],
]) {
  assert.ok(type, `${name} type registered`);
  const parsed = parseServerMessage(frame(type, { v: 1, tag: name }));
  assert.equal(parsed.type, type, `${name} type kept`);
  assert.equal(parsed.data.tag, name, `${name} payload decoded`);
}

// 长度与实际不一致时必须拒绝，不能把坏包当成合法配置。
const truncated = frame(ServerType.RoomConfigState, { v: 1 });
truncated[1] += 5;
assert.notEqual(parseServerMessage(truncated).type, ServerType.RoomConfigState, 'length mismatch rejected');

// 未知类型仍安全忽略，老客户端不会因此断线。
assert.equal(parseServerMessage(new Uint8Array([0x7f, 0, 0])).type, 0xff);

console.log('PASS room config packets: request framing, schema/state/result decode and rejection');
