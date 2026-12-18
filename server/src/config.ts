import { existsSync, readFileSync } from "node:fs";

export type ProviderName = "echo" | "gemini";

export interface Config {
  provider: ProviderName;
  geminiApiKey: string;
  geminiModel: string;
  geminiVoice: string;
  deviceToken: string;
  port: number;
  logTranscripts: boolean;
  systemPrompt: string;
}

// Home Assistant writes the settings from its UI here when the server runs as an app
export const APP_OPTIONS_PATH = "/data/options.json";

interface AppOptions {
  gemini_api_key?: string;
  device_token?: string;
  gemini_model?: string;
  gemini_voice?: string;
  log_transcripts?: boolean;
}

/** Turns the Home Assistant app settings into the same variables as server/.env */
export function readAppOptions(path: string = APP_OPTIONS_PATH): NodeJS.ProcessEnv {
  if (!existsSync(path)) {
    return {};
  }
  const options = JSON.parse(readFileSync(path, "utf8")) as AppOptions;
  return {
    VOICE_PROVIDER: "gemini",
    GEMINI_API_KEY: options.gemini_api_key ?? "",
    DEVICE_TOKEN: options.device_token ?? "",
    GEMINI_MODEL: options.gemini_model ?? "",
    GEMINI_VOICE: options.gemini_voice ?? "",
    LOG_TRANSCRIPTS: String(options.log_transcripts ?? false),
  };
}

function readProvider(value: string): ProviderName {
  if (value === "echo" || value === "gemini") {
    return value;
  }
  throw new Error(`VOICE_PROVIDER must be "echo" or "gemini", got "${value}"`);
}

export function loadConfig(env: NodeJS.ProcessEnv = process.env): Config {
  const provider = readProvider(env.VOICE_PROVIDER || "echo");
  const geminiApiKey = env.GEMINI_API_KEY ?? "";
  const deviceToken = env.DEVICE_TOKEN ?? "";
  const port = Number(env.PORT || 8787);

  if (provider === "gemini" && geminiApiKey === "") {
    throw new Error("GEMINI_API_KEY is empty: add it to server/.env");
  }
  if (deviceToken.length < 16) {
    throw new Error("DEVICE_TOKEN must have at least 16 characters: run `openssl rand -hex 24`");
  }
  if (!Number.isInteger(port) || port < 1 || port > 65535) {
    throw new Error(`PORT is not valid: ${env.PORT}`);
  }

  return {
    provider,
    geminiApiKey,
    geminiModel: env.GEMINI_MODEL || "gemini-3.8-live",
    geminiVoice: env.GEMINI_VOICE || "Zephyr",
    deviceToken,
    port,
    logTranscripts: env.LOG_TRANSCRIPTS === "true",
    systemPrompt: readFileSync(new URL("../prompts/toy.md", import.meta.url), "utf8").trim(),
  };
}
