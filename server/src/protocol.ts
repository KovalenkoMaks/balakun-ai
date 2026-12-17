// Messages between the toy and the server. Described in docs/PROTOCOL.md.

export const INPUT_SAMPLE_RATES = [16_000, 24_000] as const;
export type InputSampleRate = (typeof INPUT_SAMPLE_RATES)[number];

export type ToyMessage = { type: "start"; sampleRate: InputSampleRate } | { type: "stop" };

export type ServerMessage =
  | { type: "ready" }
  | { type: "reply_start"; sampleRate: number }
  | { type: "reply_end" }
  | { type: "error"; code: "bad_message" | "ai_unavailable" };

export function parseToyMessage(text: string): ToyMessage | undefined {
  let value: unknown;
  try {
    value = JSON.parse(text);
  } catch {
    return undefined;
  }
  if (typeof value !== "object" || value === null || !("type" in value)) {
    return undefined;
  }
  if (value.type === "stop") {
    return { type: "stop" };
  }
  if (value.type === "start" && "sampleRate" in value) {
    const sampleRate = INPUT_SAMPLE_RATES.find((rate) => rate === value.sampleRate);
    if (sampleRate) {
      return { type: "start", sampleRate };
    }
  }
  return undefined;
}
