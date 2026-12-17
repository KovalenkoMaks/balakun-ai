// All audio is raw PCM: 16-bit signed little-endian, one channel
export const BYTES_PER_SAMPLE = 2;

// Gemini Live always answers at this rate
export const OUTPUT_SAMPLE_RATE = 24_000;

export function pcmDurationMs(byteLength: number, sampleRate: number): number {
  return (byteLength / BYTES_PER_SAMPLE / sampleRate) * 1000;
}

export function pcmByteLength(durationMs: number, sampleRate: number): number {
  return Math.floor((durationMs / 1000) * sampleRate) * BYTES_PER_SAMPLE;
}
