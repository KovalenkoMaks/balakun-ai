// Pretends to be the toy: sends a WAV phrase as if it came from the microphone and saves the reply.
// Usage: npm run talk -- phrase.wav reply.wav
import { readFileSync, writeFileSync } from "node:fs";
import { setTimeout as sleep } from "node:timers/promises";
import { WebSocket } from "ws";
import { OUTPUT_SAMPLE_RATE, pcmByteLength, pcmDurationMs } from "../src/audio.ts";
import type { ServerMessage } from "../src/protocol.ts";

const CHUNK_MS = 40;

function readWav(path: string): { pcm: Buffer; sampleRate: number } {
  const file = readFileSync(path);
  if (file.toString("latin1", 0, 4) !== "RIFF" || file.toString("latin1", 8, 12) !== "WAVE") {
    throw new Error(`${path} is not a WAV file`);
  }
  let sampleRate = 0;
  for (let offset = 12; offset + 8 <= file.length; ) {
    const id = file.toString("latin1", offset, offset + 4);
    const size = file.readUInt32LE(offset + 4);
    const body = offset + 8;
    if (id === "fmt ") {
      const channels = file.readUInt16LE(body + 2);
      const bits = file.readUInt16LE(body + 14);
      sampleRate = file.readUInt32LE(body + 4);
      if (channels !== 1 || bits !== 16) {
        throw new Error("The WAV must be mono, 16-bit");
      }
    }
    if (id === "data") {
      return { pcm: file.subarray(body, body + size), sampleRate };
    }
    offset = body + size + (size % 2);
  }
  throw new Error(`${path} has no audio`);
}

function toWav(pcm: Buffer, sampleRate: number): Buffer {
  const header = Buffer.alloc(44);
  header.write("RIFF", 0, "latin1");
  header.writeUInt32LE(36 + pcm.length, 4);
  header.write("WAVEfmt ", 8, "latin1");
  header.writeUInt32LE(16, 16);
  header.writeUInt16LE(1, 20);
  header.writeUInt16LE(1, 22);
  header.writeUInt32LE(sampleRate, 24);
  header.writeUInt32LE(sampleRate * 2, 28);
  header.writeUInt16LE(2, 32);
  header.writeUInt16LE(16, 34);
  header.write("data", 36, "latin1");
  header.writeUInt32LE(pcm.length, 40);
  return Buffer.concat([header, pcm]);
}

const [inputPath, outputPath] = process.argv.slice(2);
if (!inputPath || !outputPath) {
  console.error("Usage: npm run talk -- phrase.wav reply.wav");
  process.exit(1);
}

const { pcm, sampleRate } = readWav(inputPath);
const url = process.env.SERVER_URL || `ws://127.0.0.1:${process.env.PORT || 8787}/toy`;
const client = new WebSocket(url, { headers: { Authorization: `Bearer ${process.env.DEVICE_TOKEN}` } });
const reply: Buffer[] = [];
let stoppedAt = 0;

async function speak(): Promise<void> {
  client.send(JSON.stringify({ type: "start", sampleRate }));
  const chunkBytes = pcmByteLength(CHUNK_MS, sampleRate);
  for (let offset = 0; offset < pcm.length; offset += chunkBytes) {
    client.send(pcm.subarray(offset, offset + chunkBytes));
    await sleep(CHUNK_MS);
  }
  client.send(JSON.stringify({ type: "stop" }));
  stoppedAt = performance.now();
  console.log(`sent ${Math.round(pcmDurationMs(pcm.length, sampleRate))} ms of speech`);
}

client.on("error", (error) => {
  console.error(`connection failed: ${error.message}`);
  process.exitCode = 1;
});
client.on("message", (data, isBinary) => {
  if (isBinary) {
    reply.push(data as Buffer);
    return;
  }
  const message = JSON.parse(data.toString()) as ServerMessage;
  switch (message.type) {
    case "ready":
      void speak();
      break;
    case "reply_start":
      console.log(`reply started after ${Math.round(performance.now() - stoppedAt)} ms`);
      break;
    case "reply_end": {
      const audio = Buffer.concat(reply);
      writeFileSync(outputPath, toWav(audio, OUTPUT_SAMPLE_RATE));
      console.log(`saved ${Math.round(pcmDurationMs(audio.length, OUTPUT_SAMPLE_RATE))} ms of reply to ${outputPath}`);
      client.close();
      break;
    }
    case "error":
      console.error(`server error: ${message.code}`);
      process.exitCode = 1;
      client.close();
      break;
  }
});
