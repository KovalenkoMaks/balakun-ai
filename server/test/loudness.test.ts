import assert from "node:assert/strict";
import { test } from "node:test";
import { Compressor } from "../src/loudness.ts";

const RATE = 24_000;

function tone(amplitude: number, ms: number): Buffer {
  const count = (RATE * ms) / 1000;
  const pcm = Buffer.alloc(count * 2);
  for (let i = 0; i < count; i++) {
    pcm.writeInt16LE(Math.round(amplitude * 32767 * Math.sin((2 * Math.PI * 300 * i) / RATE)), i * 2);
  }
  return pcm;
}

function peak(pcm: Buffer, fromMs = 0): number {
  let max = 0;
  for (let i = (RATE * fromMs * 2) / 1000; i < pcm.length; i += 2) {
    max = Math.max(max, Math.abs(pcm.readInt16LE(i)));
  }
  return max / 32767;
}

test("makes quiet speech louder", () => {
  const output = new Compressor(RATE).process(tone(0.05, 300));
  assert.ok(peak(output, 100) > 0.12, `peak ${peak(output, 100)}`);
});

test("keeps loud speech below the limit and keeps its length", () => {
  const input = tone(0.99, 300);
  const output = new Compressor(RATE).process(input);
  assert.equal(output.length, input.length);
  assert.ok(peak(output) <= 0.951, `peak ${peak(output)}`);
});

test("loud parts get less boost than quiet ones", () => {
  const quiet = peak(new Compressor(RATE).process(tone(0.05, 300)), 100) / 0.05;
  const loud = peak(new Compressor(RATE).process(tone(0.5, 300)), 100) / 0.5;
  assert.ok(loud < quiet, `loud x${loud.toFixed(2)}, quiet x${quiet.toFixed(2)}`);
});
