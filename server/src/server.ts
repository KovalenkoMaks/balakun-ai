import { createHash, timingSafeEqual } from "node:crypto";
import { createServer, type IncomingMessage, type Server } from "node:http";
import { WebSocket, WebSocketServer } from "ws";
import { Conversation } from "./conversation.ts";
import { parseToyMessage, type ServerMessage } from "./protocol.ts";
import type { VoiceProvider } from "./provider.ts";

const TOY_PATH = "/toy";
const PING_INTERVAL_MS = 15_000;
const MAX_MESSAGE_BYTES = 64 * 1024;

export interface ServerOptions {
  provider: VoiceProvider;
  deviceToken: string;
  logTranscripts: boolean;
  log: (text: string) => void;
}

function sha256(text: string): Buffer {
  return createHash("sha256").update(text).digest();
}

function isAuthorized(request: IncomingMessage, token: string): boolean {
  return timingSafeEqual(sha256(request.headers.authorization ?? ""), sha256(`Bearer ${token}`));
}

export function createToyServer(options: ServerOptions): Server {
  const { log } = options;
  const http = createServer((request, response) => {
    const isHealthCheck = request.url === "/health";
    response.writeHead(isHealthCheck ? 200 : 404).end(isHealthCheck ? "ok" : "not found");
  });
  const sockets = new WebSocketServer({ noServer: true, maxPayload: MAX_MESSAGE_BYTES });

  http.on("upgrade", (request, socket, head) => {
    socket.on("error", () => socket.destroy());
    if (request.url !== TOY_PATH || !isAuthorized(request, options.deviceToken)) {
      log(`rejected a connection from ${request.socket.remoteAddress}`);
      socket.end("HTTP/1.1 401 Unauthorized\r\nConnection: close\r\n\r\n");
      return;
    }
    sockets.handleUpgrade(request, socket, head, (client) => sockets.emit("connection", client, request));
  });

  sockets.on("connection", (client: WebSocket, request: IncomingMessage) => {
    log(`toy connected from ${request.socket.remoteAddress}`);
    const send = (message: ServerMessage): void => {
      if (client.readyState === WebSocket.OPEN) {
        client.send(JSON.stringify(message));
      }
    };
    const conversation = new Conversation({
      provider: options.provider,
      logTranscripts: options.logTranscripts,
      log,
      toy: {
        sendMessage: send,
        sendAudio: (pcm) => {
          if (client.readyState === WebSocket.OPEN) {
            client.send(pcm, { binary: true });
          }
        },
      },
    });

    let isAlive = true;
    const ping = setInterval(() => {
      if (!isAlive) {
        client.terminate();
        return;
      }
      isAlive = false;
      client.ping();
    }, PING_INTERVAL_MS);

    client.on("pong", () => {
      isAlive = true;
    });
    client.on("message", (data, isBinary) => {
      const bytes = Array.isArray(data) ? Buffer.concat(data) : Buffer.from(data as Buffer);
      if (isBinary) {
        if (bytes.length % 2 === 0) {
          conversation.handleAudio(bytes);
        } else {
          send({ type: "error", code: "bad_message" });
        }
        return;
      }
      const message = parseToyMessage(bytes.toString("utf8"));
      if (message) {
        conversation.handleMessage(message);
      } else {
        send({ type: "error", code: "bad_message" });
      }
    });
    client.on("error", (error) => log(`toy connection error: ${error.message}`));
    client.on("close", () => {
      clearInterval(ping);
      conversation.dispose();
      log("toy disconnected");
    });
    send({ type: "ready" });
  });

  return http;
}
