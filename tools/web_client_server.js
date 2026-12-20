#!/usr/bin/env node
"use strict";

// Static web server + WebSocket-to-TCP bridge for the FlorrBt browser client.
// Core logic (frame parsing, file serving, PROXY header) lives in
// tools/web_bridge_lib.js so it can be tested in isolation.

const fs = require("node:fs");
const http = require("node:http");
const net = require("node:net");
const path = require("node:path");
const { handleOAuthCallback } = require("./oauth_callback.js");

const {
  createFrameParser,
  createFileSender,
  createServerPacketForwarder,
  createBoundedSocketWriter,
  maxBridgeBacklog,
  makeAcceptValue,
  makeProxyV1Header,
  closePair,
} = require("./web_bridge_lib.js");

const root = path.resolve(
  process.env.FLORRBT_ROOT || path.resolve(__dirname, ".."),
);
const webRoot = path.join(root, "web");
const dataRoot = path.join(root, "data");
const listenHost = process.env.WEB_HOST || "127.0.0.1";
const listenPort = Number(process.env.WEB_PORT || 8080);
const gameHost = process.env.GAME_HOST || "127.0.0.1";
const gamePort = Number(process.env.GAME_PORT || 10012);
const snapshotFlushMs = Number(process.env.WEB_SNAPSHOT_FLUSH_MS || 0);
const snapshotBacklogDropBytes = Number(
  process.env.WEB_SNAPSHOT_BACKLOG_DROP_BYTES || 128 * 1024,
);

// A single malformed request or peer must never take the whole bridge down.
// Log and keep serving; the alternative (process exit) turns a trivial URL into
// a denial of service.
process.on("uncaughtException", (error) => {
  console.error(
    `[web-bridge] uncaught exception (keeping server alive): ${
      error && error.stack ? error.stack : error
    }`,
  );
});
process.on("unhandledRejection", (reason) => {
  console.error(`[web-bridge] unhandled rejection: ${reason}`);
});

function main() {
  if (!fs.existsSync(path.join(webRoot, "index.html"))) {
    console.error(`Cannot find web/index.html under root: ${root}`);
    process.exit(1);
  }

  const sendFile = createFileSender(webRoot, dataRoot);
  const server = http.createServer((req, res) => {
    if (!handleOAuthCallback(req, res)) sendFile(res, req.url || "/", req.headers);
  });

  server.on("upgrade", (req, socket, head) => {
    if (req.url && !req.url.startsWith("/ws")) {
      socket.destroy();
      return;
    }

    const key = req.headers["sec-websocket-key"];
    const proxyHeader = makeProxyV1Header(socket, gameHost, gamePort);
    if (!key || !proxyHeader) {
      socket.destroy();
      return;
    }

    socket.write(
      [
        "HTTP/1.1 101 Switching Protocols",
        "Upgrade: websocket",
        "Connection: Upgrade",
        `Sec-WebSocket-Accept: ${makeAcceptValue(key)}`,
        "",
        "",
      ].join("\r\n"),
    );

    const tcp = net.createConnection({ host: gameHost, port: gamePort });
    let parse;
    let forwardServerPackets;
    let tcpWriter;
    const closeBridge = () => {
      parse?.close();
      forwardServerPackets?.close();
      tcpWriter?.close();
      closePair(socket, tcp);
    };
    tcpWriter = createBoundedSocketWriter(tcp, socket, {
      getBufferedBytes: () => parse?.bufferedBytes || 0,
      onOverflow: closeBridge,
    });
    tcpWriter.write(proxyHeader);
    forwardServerPackets = createServerPacketForwarder(socket, {
      snapshotFlushMs,
      snapshotBacklogDropBytes,
      source: tcp,
      onOverflow: closeBridge,
    });
    tcp.on("data", (data) => forwardServerPackets.push(data));
    tcp.on("close", closeBridge);
    tcp.on("error", (error) => {
      forwardServerPackets.writeControl(`TCP error: ${error.message}`, 0x1);
      closeBridge();
    });

    parse = createFrameParser(
      (payload) => {
        if (!forwardServerPackets.selectProtocol(payload, tcp.writableLength || 0)) return false;
        return tcpWriter.write(payload);
      },
      closeBridge,
      (payload) => forwardServerPackets.writeControl(payload, 0xa),
      {
        maxFrameSize: maxBridgeBacklog - 14,
        maxBufferSize: maxBridgeBacklog,
        getBacklogBytes: () => tcp.writableLength || 0,
      },
    );

    socket.on("data", parse);
    socket.on("close", closeBridge);
    socket.on("error", closeBridge);
    // Node may have already read the first (possibly partial) WebSocket frame
    // with the upgrade request. Feed it through the same bounded parser.
    if (head?.length) parse(head);
  });

  server.on("error", (error) => {
    console.error(`Web server error: ${error.message}`);
    if (error.code === "EADDRINUSE") {
      console.error(
        `Port ${listenPort} is already in use. Change WEB_PORT or stop the old web server.`,
      );
    }
    process.exit(1);
  });

  server.listen(listenPort, listenHost, () => {
    const actualPort = server.address() && server.address().port;
    const displayPort = actualPort || listenPort;
    console.log(`FlorrBt web client: http://${listenHost}:${displayPort}`);
    console.log(
      `WebSocket proxy: ws://${listenHost}:${displayPort}/ws -> ${gameHost}:${gamePort}`,
    );
  });
}

if (require.main === module) {
  main();
}

module.exports = { main, root, webRoot, dataRoot };
