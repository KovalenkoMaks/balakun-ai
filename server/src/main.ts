import { loadConfig, readAppOptions, type Config } from "./config.ts";
import { createEchoProvider } from "./echo-provider.ts";
import { createGeminiProvider } from "./gemini-provider.ts";
import type { VoiceProvider } from "./provider.ts";
import { createToyServer } from "./server.ts";

function createProvider(config: Config): VoiceProvider {
  switch (config.provider) {
    case "echo":
      return createEchoProvider();
    case "gemini":
      return createGeminiProvider({
        apiKey: config.geminiApiKey,
        model: config.geminiModel,
        voice: config.geminiVoice,
        systemPrompt: config.systemPrompt,
      });
  }
}

function log(text: string): void {
  console.log(`[${new Date().toISOString().slice(11, 19)}] ${text}`);
}

try {
  const config = loadConfig({ ...process.env, ...readAppOptions() });
  const provider = createProvider(config);
  const server = createToyServer({
    provider,
    deviceToken: config.deviceToken,
    logTranscripts: config.logTranscripts,
    log,
  });
  server.listen(config.port, () => log(`listening on port ${config.port}, voice: ${provider.name}`));
} catch (error) {
  console.error(error instanceof Error ? error.message : error);
  process.exitCode = 1;
}
