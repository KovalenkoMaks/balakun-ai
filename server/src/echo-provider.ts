import { BYTES_PER_SAMPLE, OUTPUT_SAMPLE_RATE } from "./audio.ts";
import type { VoiceProvider, VoiceSession, VoiceSessionEvents } from "./provider.ts";

// Nearest-sample resampling: rough, but enough to check the audio path
function resample(pcm: Buffer, fromRate: number, toRate: number): Buffer {
  if (fromRate === toRate) {
    return pcm;
  }
  const inputSamples = Math.floor(pcm.length / BYTES_PER_SAMPLE);
  const outputSamples = Math.floor((inputSamples * toRate) / fromRate);
  const output = Buffer.alloc(outputSamples * BYTES_PER_SAMPLE);
  for (let i = 0; i < outputSamples; i++) {
    const source = Math.min(inputSamples - 1, Math.floor((i * fromRate) / toRate));
    output.writeInt16LE(pcm.readInt16LE(source * BYTES_PER_SAMPLE), i * BYTES_PER_SAMPLE);
  }
  return output;
}

/** Plays the user's own voice back. Needs no key and no internet. */
export function createEchoProvider(): VoiceProvider {
  return {
    name: "echo",
    async connect(events: VoiceSessionEvents): Promise<VoiceSession> {
      let recorded: Buffer[] = [];
      let recordedRate = OUTPUT_SAMPLE_RATE;
      return {
        startTurn() {
          recorded = [];
        },
        sendAudio(pcm, sampleRate) {
          recorded.push(pcm);
          recordedRate = sampleRate;
        },
        endTurn() {
          events.onAudio(resample(Buffer.concat(recorded), recordedRate, OUTPUT_SAMPLE_RATE));
          events.onReplyEnd();
        },
        close() {
          recorded = [];
        },
      };
    },
  };
}
