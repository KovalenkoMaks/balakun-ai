import assert from "node:assert/strict";
import { mkdtempSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { test } from "node:test";
import { loadConfig, readAppOptions } from "../src/config.ts";

test("reads the Home Assistant app settings", () => {
  const path = join(mkdtempSync(join(tmpdir(), "balakun-")), "options.json");
  writeFileSync(
    path,
    JSON.stringify({
      gemini_api_key: "key",
      device_token: "0123456789abcdef0123",
      gemini_model: "model",
      gemini_voice: "Zephyr",
      log_transcripts: false,
    }),
  );

  const config = loadConfig(readAppOptions(path));
  assert.equal(config.provider, "gemini");
  assert.equal(config.geminiApiKey, "key");
  assert.equal(config.deviceToken, "0123456789abcdef0123");
  assert.equal(config.port, 8787);
  assert.equal(config.logTranscripts, false);
});

test("without the app settings nothing changes", () => {
  assert.deepEqual(readAppOptions("/nonexistent/options.json"), {});
});
