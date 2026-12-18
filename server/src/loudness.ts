import { BYTES_PER_SAMPLE } from "./audio.ts";

// Speech is loud in some places and quiet in others, and the peaks limit the volume.
// The compressor turns the loud places down, then the whole reply goes up.
const THRESHOLD_DB = -24;
const RATIO = 4;
const MAKEUP_DB = 16;
const ATTACK_MS = 1;
const RELEASE_MS = 80;
// Keeps a little headroom below the 16-bit limit
const CEILING = 0.95 * 32767;

const dbToLinear = (db: number): number => 10 ** (db / 20);

/** Makes speech louder and more even. Keeps state between chunks of one reply. */
export class Compressor {
  readonly #attack: number;
  readonly #release: number;
  #envelope = 0;

  constructor(sampleRate: number) {
    this.#attack = Math.exp(-1000 / (ATTACK_MS * sampleRate));
    this.#release = Math.exp(-1000 / (RELEASE_MS * sampleRate));
  }

  /** Call before each new reply */
  reset(): void {
    this.#envelope = 0;
  }

  process(pcm: Buffer): Buffer {
    const count = Math.floor(pcm.length / BYTES_PER_SAMPLE);
    const output = Buffer.alloc(count * BYTES_PER_SAMPLE);

    for (let i = 0; i < count; i++) {
      const sample = pcm.readInt16LE(i * BYTES_PER_SAMPLE) / 32768;
      const level = Math.abs(sample);
      const smoothing = level > this.#envelope ? this.#attack : this.#release;
      this.#envelope = smoothing * this.#envelope + (1 - smoothing) * level;

      const levelDb = 20 * Math.log10(Math.max(this.#envelope, 1e-6));
      const reductionDb = levelDb > THRESHOLD_DB ? (levelDb - THRESHOLD_DB) * (1 / RATIO - 1) : 0;
      const value = sample * 32768 * dbToLinear(reductionDb + MAKEUP_DB);
      output.writeInt16LE(Math.round(Math.max(-CEILING, Math.min(CEILING, value))), i * BYTES_PER_SAMPLE);
    }
    return output;
  }
}
