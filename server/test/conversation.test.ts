import assert from "node:assert/strict";
import { setTimeout as sleep } from "node:timers/promises";
import { test } from "node:test";
import { OUTPUT_SAMPLE_RATE, pcmByteLength } from "../src/audio.ts";
import { Conversation } from "../src/conversation.ts";
import type { ServerMessage } from "../src/protocol.ts";
import type { VoiceSessionEvents } from "../src/provider.ts";

const RATE = 16_000;
const phrase = (ms: number): Buffer => Buffer.alloc(pcmByteLength(ms, RATE), 1);
const reply = (ms: number): Buffer => Buffer.alloc(pcmByteLength(ms, OUTPUT_SAMPLE_RATE), 2);

function setup(connect?: () => Promise<void>) {
  const calls: string[] = [];
  const messages: ServerMessage[] = [];
  const state = { sentBytes: 0, receivedBytes: 0, connections: 0, events: undefined as VoiceSessionEvents | undefined };
  const conversation = new Conversation({
    log: () => {},
    logTranscripts: false,
    toy: {
      sendMessage: (message) => messages.push(message),
      sendAudio: (pcm) => {
        state.sentBytes += pcm.length;
      },
    },
    provider: {
      name: "fake",
      async connect(events) {
        state.connections++;
        await connect?.();
        state.events = events;
        return {
          startTurn: () => calls.push("start"),
          sendAudio: (pcm) => {
            state.receivedBytes += pcm.length;
          },
          endTurn: () => calls.push("end"),
          close: () => calls.push("close"),
        };
      },
    },
  });
  const say = async (ms: number): Promise<void> => {
    conversation.handleMessage({ type: "start", sampleRate: RATE });
    conversation.handleAudio(phrase(ms));
    conversation.handleMessage({ type: "stop" });
    await sleep(5);
  };
  const types = (): string[] => messages.map((message) => message.type);
  return { conversation, calls, state, say, types };
}

test("delivers the whole phrase and the whole reply in order", async () => {
  const t = setup();
  await t.say(800);
  assert.deepEqual(t.calls, ["start", "end"]);
  assert.equal(t.state.receivedBytes, phrase(800).length);

  t.state.events?.onAudio(reply(310));
  t.state.events?.onReplyEnd();
  await sleep(50);
  assert.equal(t.state.sentBytes, reply(310).length);
  assert.deepEqual(t.types(), ["reply_start", "reply_end"]);
});

test("ignores an accidental tap", async () => {
  const t = setup();
  await t.say(450);
  assert.deepEqual(t.calls, []);
  assert.deepEqual(t.types(), ["reply_end"]);
});

test("sends a long reply at playback speed", async () => {
  const t = setup();
  await t.say(800);
  t.state.events?.onAudio(reply(5000));
  await sleep(300);
  const sentMs = (t.state.sentBytes / reply(1000).length) * 1000;
  assert.ok(sentMs >= 700 && sentMs <= 1000, `sent ${sentMs} ms of audio after 300 ms`);
  t.conversation.dispose();
});

test("pressing the button cuts the reply off", async () => {
  const t = setup();
  await t.say(800);
  t.state.events?.onAudio(reply(5000));
  await sleep(30);
  t.conversation.handleMessage({ type: "start", sampleRate: RATE });
  const sentBefore = t.state.sentBytes;
  t.state.events?.onAudio(reply(1000));
  await sleep(100);
  assert.equal(t.state.sentBytes, sentBefore);
  t.conversation.dispose();
});

test("keeps audio that arrives while the AI is still connecting", async () => {
  const t = setup(() => sleep(50));
  await t.say(800);
  assert.deepEqual(t.calls, []);
  await sleep(80);
  assert.deepEqual(t.calls, ["start", "end"]);
  assert.equal(t.state.receivedBytes, phrase(800).length);
  t.conversation.dispose();
});

test("reports a failed connection once and recovers on the next press", async () => {
  let shouldFail = true;
  const t = setup(async () => {
    if (shouldFail) {
      throw new Error("offline");
    }
  });
  await t.say(800);
  assert.deepEqual(t.types(), ["error"]);

  shouldFail = false;
  await t.say(800);
  assert.equal(t.state.connections, 2);
  assert.deepEqual(t.calls, ["start", "end"]);
  t.conversation.dispose();
});
