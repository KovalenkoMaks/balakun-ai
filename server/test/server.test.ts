import assert from "node:assert/strict";
import { once } from "node:events";
import type { AddressInfo } from "node:net";
import { after, before, test } from "node:test";
import { WebSocket } from "ws";
import { createEchoProvider } from "../src/echo-provider.ts";
import { createToyServer } from "../src/server.ts";

const TOKEN = "test-token-test-token";
const server = createToyServer({
  provider: createEchoProvider(),
  deviceToken: TOKEN,
  logTranscripts: false,
  log: () => {},
});
let url = "";

before(async () => {
  server.listen(0, "127.0.0.1");
  await once(server, "listening");
  url = `ws://127.0.0.1:${(server.address() as AddressInfo).port}/toy`;
});

after(() => {
  server.close();
});

test("rejects a wrong token", async () => {
  const client = new WebSocket(url, { headers: { Authorization: "Bearer wrong" } });
  const [error] = (await once(client, "error")) as [Error];
  assert.match(error.message, /401/);
});

test("echoes a phrase back and answers bad messages with an error", async () => {
  const client = new WebSocket(url, { headers: { Authorization: `Bearer ${TOKEN}` } });
  const types: string[] = [];
  let replyBytes = 0;
  const finished = new Promise<void>((resolve) => {
    client.on("message", (data, isBinary) => {
      if (isBinary) {
        replyBytes += (data as Buffer).length;
        return;
      }
      const { type } = JSON.parse(data.toString()) as { type: string };
      types.push(type);
      if (type === "reply_end") {
        resolve();
      }
    });
  });
  await once(client, "open");
  client.send("not json");
  client.send(JSON.stringify({ type: "start", sampleRate: 16_000 }));
  client.send(Buffer.alloc(16_000));
  client.send(JSON.stringify({ type: "stop" }));
  await finished;
  client.terminate();

  assert.deepEqual(types, ["ready", "error", "reply_start", "reply_end"]);
  // Half a second in at 16 kHz, half a second out at 24 kHz
  assert.equal(replyBytes, 24_000);
});
