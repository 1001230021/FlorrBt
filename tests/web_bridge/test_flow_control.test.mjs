import { test } from "node:test";
import assert from "node:assert/strict";
import { EventEmitter, once } from "node:events";
import { createRequire } from "node:module";
import { spawn } from "node:child_process";
import net from "node:net";
import path from "node:path";
import { fileURLToPath } from "node:url";

const require = createRequire(import.meta.url);
const lib = require("../../tools/web_bridge_lib.js");
const repoRoot = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "../..");

class SlowSocket extends EventEmitter {
  constructor(highWaterMark = 16) {
    super();
    this.destroyed = false;
    this.writableLength = 0;
    this.highWaterMark = highWaterMark;
    this.writes = [];
    this.pauses = 0;
    this.resumes = 0;
  }
  write(data) {
    assert.equal(this.destroyed, false);
    this.writes.push(Buffer.from(data));
    this.writableLength += Buffer.byteLength(data);
    return this.writableLength < this.highWaterMark;
  }
  pause() { this.pauses++; }
  resume() { this.resumes++; }
  destroy() { this.destroyed = true; }
  drain() { this.writableLength = 0; this.emit("drain"); }
}

function websocketFrame(payload, opcode = 2, masked = false) {
  const socket = { write: data => Buffer.from(data) };
  const frame = lib.writeWsFrame(socket, payload, opcode);
  if (!masked) return frame;
  const offset = frame[1] === 126 ? 4 : frame[1] === 127 ? 10 : 2;
  const header = Buffer.from(frame.subarray(0, offset)), mask = Buffer.from([3, 7, 11, 13]);
  header[1] |= 0x80;
  const body = Buffer.from(payload);
  for (let i = 0; i < body.length; i++) body[i] ^= mask[i & 3];
  return Buffer.concat([header, mask, body]);
}

function decodeWebsocket(writes) {
  const messages = [];
  const parse = lib.createFrameParser(payload => messages.push(Buffer.from(payload)),
    () => assert.fail("invalid output frame"), () => {});
  for (const write of writes) parse(write);
  return messages;
}

function gamePacket(type, value, size = 20) {
  const payload = Buffer.alloc(size, value);
  payload[0] = type;
  return lib.frameServerPayload(payload);
}

test("game output pauses a slow browser, preserves partial reliable packets, and resumes on drain", async () => {
  const browser = new SlowSocket(), tcp = new SlowSocket();
  let overflow = 0;
  const forwarder = lib.createServerPacketForwarder(browser, {
    source: tcp, maxBacklogBytes: 256, snapshotBacklogDropBytes: 256,
    onOverflow: () => overflow++,
  });
  forwarder.selectProtocol(Buffer.from([0xfb, 1, 0, 4]));
  const first = gamePacket(2, 10), second = gamePacket(3, 11);
  const snapshot1 = gamePacket(1, 20), snapshot2 = gamePacket(1, 21);
  forwarder.push(first.subarray(0, 1));
  forwarder.push(Buffer.concat([first.subarray(1), second.subarray(0, 5)]));
  assert.equal(tcp.pauses, 1);
  forwarder.push(Buffer.concat([second.subarray(5), snapshot1, snapshot2]));
  await Promise.resolve();
  assert.deepEqual(decodeWebsocket(browser.writes), [first, second, snapshot2]);
  assert.ok(browser.writableLength <= 256);
  assert.equal(overflow, 0);
  browser.drain();
  assert.equal(tcp.resumes, 1);
  forwarder.close();
  browser.drain();
  assert.equal(tcp.resumes, 1, "closed bridges must detach drain handlers");
});

test("reliable output overflow closes the pair before accepting bytes beyond the cap", () => {
  const browser = new SlowSocket(), tcp = new SlowSocket();
  let overflow = 0;
  const forwarder = lib.createServerPacketForwarder(browser, {
    source: tcp, maxBacklogBytes: 64,
    onOverflow: () => { overflow++; lib.closePair(browser, tcp); },
  });
  const packet = gamePacket(2, 10);
  forwarder.push(packet);
  forwarder.push(packet);
  forwarder.push(packet);
  assert.equal(overflow, 1);
  assert.equal(browser.destroyed, true);
  assert.equal(tcp.destroyed, true);
  assert.ok(browser.writableLength <= 64);
  assert.deepEqual(decodeWebsocket(browser.writes), [packet, packet]);
  forwarder.push(packet);
  assert.equal(overflow, 1);
});

test("server partial packet bytes share the output backlog budget", () => {
  const browser = new SlowSocket();
  browser.writableLength = 40;
  let overflow = 0;
  const forwarder = lib.createServerPacketForwarder(browser, {
    maxBacklogBytes: 64, onOverflow: () => overflow++,
  });
  const packet = gamePacket(2, 1, 40);
  forwarder.push(packet.subarray(0, 20));
  assert.equal(overflow, 0);
  forwarder.push(packet.subarray(20, 25));
  assert.equal(overflow, 1);
  assert.equal(browser.writes.length, 0);
  forwarder.push(packet);
  assert.equal(browser.writes.length, 0);
});

test("debug output remains lossless across slow writes and retains its hard cap", () => {
  const browser = new SlowSocket(), tcp = new SlowSocket();
  let overflow = 0;
  const forwarder = lib.createServerPacketForwarder(browser, {
    source: tcp, maxBacklogBytes: 96,
    onOverflow: () => { overflow++; lib.closePair(browser, tcp); },
  });
  forwarder.selectProtocol(Buffer.from([lib.debugProtocolMagic, 1]));
  const chunks = [Buffer.from([0xd0, 1, 40]), Buffer.alloc(40, 7), Buffer.from([0xd0, 1, 2, 0, 0, 0, 9, 8])];
  for (const chunk of chunks) forwarder.push(chunk);
  assert.deepEqual(Buffer.concat(decodeWebsocket(browser.writes)), Buffer.concat(chunks));
  assert.equal(tcp.pauses, 1);
  browser.drain();
  assert.equal(tcp.resumes, 1);
  forwarder.push(Buffer.alloc(97));
  assert.equal(overflow, 1);
  assert.equal(browser.destroyed, true);
  assert.equal(tcp.destroyed, true);
});

function clientFlow(maxBacklogBytes = 128) {
  const browser = new SlowSocket(), tcp = new SlowSocket();
  let parse, overflow = 0;
  const close = () => { overflow++; parse?.close(); lib.closePair(browser, tcp); };
  const writer = lib.createBoundedSocketWriter(tcp, browser, {
    maxBacklogBytes, getBufferedBytes: () => parse.bufferedBytes, onOverflow: close,
  });
  parse = lib.createFrameParser(payload => writer.write(payload), close, () => {}, {
    maxFrameSize: maxBacklogBytes - 14, maxBufferSize: maxBacklogBytes,
    getBacklogBytes: () => tcp.writableLength,
  });
  return { browser, tcp, parse, writer, get overflow() { return overflow; } };
}

test("client frames already in one event keep exact TCP order under backpressure", () => {
  const flow = clientFlow(256);
  const payloads = [Buffer.alloc(30, 1), Buffer.alloc(30, 2), Buffer.alloc(30, 3)];
  const wire = Buffer.concat(payloads.map(payload => websocketFrame(payload, 2, true)));
  flow.parse(wire.subarray(0, 1));
  flow.parse(wire.subarray(1, 45));
  flow.parse(wire.subarray(45));
  assert.deepEqual(flow.tcp.writes, payloads);
  assert.equal(flow.browser.pauses, 1);
  assert.equal(flow.parse.bufferedBytes, 0);
  assert.equal(flow.overflow, 0);
  flow.tcp.drain();
  assert.equal(flow.browser.resumes, 1);
  flow.writer.close();
});

test("client partial frame and TCP queue cannot each consume the whole budget", () => {
  const flow = clientFlow();
  const first = Buffer.alloc(70, 1), second = websocketFrame(Buffer.alloc(70, 2));
  flow.parse(websocketFrame(first));
  flow.parse(second.subarray(0, 40));
  assert.equal(flow.overflow, 0);
  assert.equal(flow.parse.bufferedBytes, 40);
  flow.parse(second.subarray(40));
  assert.equal(flow.overflow, 1);
  assert.equal(flow.browser.destroyed, true);
  assert.equal(flow.tcp.destroyed, true);
  assert.deepEqual(flow.tcp.writes, [first]);
  assert.equal(flow.parse.bufferedBytes, 0);
  flow.parse(websocketFrame(Buffer.from([3])));
  assert.deepEqual(flow.tcp.writes, [first]);
  flow.writer.close();
});

test("parser rejects an oversized announced frame before collecting its payload", () => {
  const flow = clientFlow(128);
  const header = Buffer.from([0x82, 126, 0, 120]);
  flow.parse(header);
  assert.equal(flow.overflow, 1);
  assert.equal(flow.parse.bufferedBytes, 0);
  assert.equal(flow.tcp.writes.length, 0);
  flow.writer.close();
});

test("parser stops delivering coalesced frames immediately after a rejected callback", () => {
  let calls = 0;
  const parse = lib.createFrameParser(() => { calls++; return false; }, () => {}, () => {});
  const frame = websocketFrame(Buffer.from([1]));
  parse(Buffer.concat([frame, frame, frame]));
  parse(frame);
  assert.equal(calls, 1);
  assert.equal(parse.bufferedBytes, 0);
});

test("game and debug client admission both reject an overflowing TCP backlog", () => {
  for (const magic of [0xfb, lib.debugProtocolMagic]) {
    const browser = new SlowSocket();
    let overflow = 0;
    const forwarder = lib.createServerPacketForwarder(browser, { onOverflow: () => overflow++ });
    assert.equal(forwarder.selectProtocol(Buffer.from([magic, 1]), lib.maxBridgeBacklog - 1), false);
    assert.equal(overflow, 1);
    assert.equal(forwarder.selectProtocol(Buffer.from([magic, 1])), false);
  }
});

test("live bridge forwards upgrade head and subsequent partial frames in exact order", { timeout: 10000 }, async t => {
  const connections = new Set();
  let receiveGame;
  const receivedGame = new Promise(resolve => { receiveGame = resolve; });
  const version = Buffer.from([0xfb, 1, 0, 4]), command = Buffer.from([4, 5, 6]);
  const response = gamePacket(2, 7);
  const gameServer = net.createServer(socket => {
    connections.add(socket);
    socket.on("error", () => {});
    let bytes = Buffer.alloc(0), sent = false;
    socket.on("data", chunk => {
      bytes = Buffer.concat([bytes, chunk]);
      const end = bytes.indexOf("\r\n");
      if (end < 0 || bytes.length < end + 2 + version.length + command.length || sent) return;
      sent = true;
      receiveGame(bytes.subarray(end + 2));
      socket.write(response.subarray(0, 1));
      socket.write(response.subarray(1));
    });
  });
  await new Promise(resolve => gameServer.listen(0, "127.0.0.1", resolve));
  const child = spawn(process.execPath, [path.join(repoRoot, "tools", "web_client_server.js")], {
    env: { ...process.env, WEB_HOST: "127.0.0.1", WEB_PORT: "0", GAME_HOST: "127.0.0.1",
      GAME_PORT: String(gameServer.address().port), FLORRBT_ROOT: repoRoot },
    stdio: ["ignore", "pipe", "pipe"],
  });
  const exited = once(child, "exit");
  let browser;
  t.after(async () => {
    browser?.destroy();
    for (const socket of connections) socket.destroy();
    child.kill();
    await exited;
    await new Promise(resolve => gameServer.close(resolve));
  });
  const port = await new Promise((resolve, reject) => {
    let output = "";
    const timer = setTimeout(() => reject(new Error(`bridge startup timeout: ${output}`)), 5000);
    child.stdout.on("data", chunk => {
      output += chunk;
      const match = output.match(/http:\/\/127\.0\.0\.1:(\d+)/);
      if (match) { clearTimeout(timer); resolve(Number(match[1])); }
    });
    child.stderr.on("data", chunk => { output += chunk; });
  });
  browser = net.connect(port, "127.0.0.1");
  browser.on("error", () => {});
  await once(browser, "connect");
  const receivedResponse = new Promise(resolve => {
    let bytes = Buffer.alloc(0), upgraded = false;
    const parse = lib.createFrameParser(payload => resolve(Buffer.from(payload)),
      () => assert.fail("bridge closed the response"), () => {});
    browser.on("data", chunk => {
      if (upgraded) { parse(chunk); return; }
      bytes = Buffer.concat([bytes, chunk]);
      const end = bytes.indexOf("\r\n\r\n");
      if (end < 0) return;
      assert.match(bytes.subarray(0, end).toString(), /^HTTP\/1\.1 101/);
      upgraded = true;
      const frame = websocketFrame(version, 2, true);
      browser.write(Buffer.concat([frame.subarray(3), websocketFrame(command, 2, true)]));
      if (bytes.length > end + 4) parse(bytes.subarray(end + 4));
    });
  });
  const request = Buffer.from("GET /ws HTTP/1.1\r\nHost: 127.0.0.1\r\nUpgrade: websocket\r\n" +
    "Connection: Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n");
  browser.write(Buffer.concat([request, websocketFrame(version, 2, true).subarray(0, 3)]));
  const [gameBytes, browserBytes] = await Promise.all([receivedGame, receivedResponse]);
  assert.deepEqual(gameBytes, Buffer.concat([version, command]));
  assert.deepEqual(browserBytes, response);
});
