import { OUTPUT_SAMPLE_RATE, pcmByteLength, pcmDurationMs } from "./audio.ts";

const CHUNK_MS = 40;
const TICK_MS = 20;
// How far ahead of playback the toy may be. Covers Wi-Fi hiccups, about 24 KB on the toy.
const LEAD_MS = 500;

/**
 * The AI answers faster than speech, but the toy has no memory for a whole reply.
 * The pacer keeps the reply here and hands it out at playback speed.
 */
export class Pacer {
  readonly #send: (chunk: Buffer) => void;
  readonly #onDrained: () => void;
  #queue: Buffer = Buffer.alloc(0);
  #timer: NodeJS.Timeout | undefined;
  #startedAt = 0;
  #sentMs = 0;
  #ended = false;

  constructor(send: (chunk: Buffer) => void, onDrained: () => void) {
    this.#send = send;
    this.#onDrained = onDrained;
  }

  push(pcm: Buffer): void {
    this.#queue = Buffer.concat([this.#queue, pcm]);
    this.#start();
  }

  /** No more audio will come: calls onDrained after the last chunk */
  end(): void {
    this.#ended = true;
    this.#start();
  }

  /** Drops everything that was not sent yet */
  clear(): void {
    clearInterval(this.#timer);
    this.#timer = undefined;
    this.#queue = Buffer.alloc(0);
    this.#sentMs = 0;
    this.#ended = false;
  }

  #start(): void {
    if (this.#timer) {
      return;
    }
    this.#startedAt = performance.now();
    this.#timer = setInterval(() => this.#tick(), TICK_MS);
    this.#tick();
  }

  #tick(): void {
    const elapsedMs = performance.now() - this.#startedAt;
    // The reply paused for longer than the lead: continue from now, do not rush to catch up
    if (this.#sentMs < elapsedMs) {
      this.#sentMs = elapsedMs;
    }

    const chunkBytes = pcmByteLength(CHUNK_MS, OUTPUT_SAMPLE_RATE);
    while (this.#sentMs < elapsedMs + LEAD_MS) {
      const isFullChunk = this.#queue.length >= chunkBytes;
      if (!isFullChunk && !(this.#ended && this.#queue.length > 0)) {
        break;
      }
      const chunk = this.#queue.subarray(0, chunkBytes);
      this.#queue = this.#queue.subarray(chunk.length);
      this.#sentMs += pcmDurationMs(chunk.length, OUTPUT_SAMPLE_RATE);
      this.#send(chunk);
    }

    if (this.#ended && this.#queue.length === 0) {
      this.clear();
      this.#onDrained();
    }
  }
}
