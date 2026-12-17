import assert from "node:assert/strict";
import { once } from "node:events";
import { createServer } from "node:http";
import type { AddressInfo } from "node:net";
import { test } from "node:test";
import { createGeminiProvider } from "../src/gemini-provider.ts";

test("a refused Gemini connection rejects connect() and does not crash the server", async (t) => {
  const paths: string[] = [];
  const server = createServer();
  server.on("upgrade", (request, socket) => {
    paths.push(request.url ?? "");
    socket.end("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n");
  });
  server.listen(0, "127.0.0.1");
  await once(server, "listening");
  t.after(() => server.close());

  process.env.GOOGLE_GEMINI_BASE_URL = `http://127.0.0.1:${(server.address() as AddressInfo).port}`;
  t.after(() => {
    delete process.env.GOOGLE_GEMINI_BASE_URL;
  });

  const closedReasons: string[] = [];
  const provider = createGeminiProvider({ apiKey: "test", model: "test", voice: "test", systemPrompt: "test" });
  await assert.rejects(
    provider.connect({
      onAudio() {},
      onReplyEnd() {},
      onUserText() {},
      onToyText() {},
      onClosed: (reason) => closedReasons.push(reason),
    }),
  );

  assert.equal(closedReasons.length, 1);
  assert.equal(paths.length, 1);
  assert.match(paths[0] ?? "", /\.v1beta\./);
});
