import { OUTPUT_SAMPLE_RATE, pcmDurationMs } from "./audio.ts";
import { Compressor } from "./loudness.ts";
import { Pacer } from "./pacer.ts";
import type { InputSampleRate, ServerMessage, ToyMessage } from "./protocol.ts";
import type { VoiceProvider, VoiceSession } from "./provider.ts";

// A shorter press is treated as an accidental tap: it only stops the reply
const MIN_PHRASE_MS = 600;
// Protects from a stuck button
const MAX_PHRASE_MS = 60_000;
const REPLY_TIMEOUT_MS = 15_000;

type Phase = "idle" | "listening" | "replying";

export interface ToyConnection {
  sendMessage(message: ServerMessage): void;
  sendAudio(pcm: Buffer): void;
}

export interface ConversationOptions {
  provider: VoiceProvider;
  toy: ToyConnection;
  log: (text: string) => void;
  logTranscripts: boolean;
}

/** One toy talking to one AI session */
export class Conversation {
  readonly #options: ConversationOptions;
  readonly #pacer: Pacer;
  readonly #compressor = new Compressor(OUTPUT_SAMPLE_RATE);
  #session: Promise<VoiceSession> | undefined;
  #phase: Phase = "idle";
  #sampleRate: InputSampleRate = 16_000;
  #phraseMs = 0;
  // Holds the start of a phrase until it is long enough to count
  #pending: Buffer[] = [];
  #turnSent = false;
  #turnId = 0;
  #stoppedAt = 0;
  #replyStarted = false;
  #replyTimer: NodeJS.Timeout | undefined;
  #userText = "";
  #toyText = "";
  #disposed = false;

  constructor(options: ConversationOptions) {
    this.#options = options;
    this.#pacer = new Pacer(
      (chunk) => options.toy.sendAudio(chunk),
      () => this.#finishReply(),
    );
  }

  handleMessage(message: ToyMessage): void {
    if (message.type === "start") {
      this.#startPhrase(message.sampleRate);
    } else {
      this.#stopPhrase();
    }
  }

  handleAudio(pcm: Buffer): void {
    if (this.#phase !== "listening" || this.#phraseMs >= MAX_PHRASE_MS) {
      return;
    }
    this.#phraseMs += pcmDurationMs(pcm.length, this.#sampleRate);

    if (this.#turnSent) {
      this.#withSession((session) => session.sendAudio(pcm, this.#sampleRate));
      return;
    }
    this.#pending.push(pcm);
    if (this.#phraseMs >= MIN_PHRASE_MS) {
      const start = Buffer.concat(this.#pending);
      this.#pending = [];
      this.#turnSent = true;
      this.#withSession((session) => {
        session.startTurn();
        session.sendAudio(start, this.#sampleRate);
      });
    }
  }

  dispose(): void {
    this.#disposed = true;
    this.#reset();
    const session = this.#session;
    this.#session = undefined;
    session?.then((opened) => opened.close()).catch(() => {});
  }

  #startPhrase(sampleRate: InputSampleRate): void {
    // Pressing the button while the toy talks cuts it off
    this.#reset();
    this.#phase = "listening";
    this.#sampleRate = sampleRate;
    this.#turnId++;
    // Connect while the user is still talking, so the reply comes sooner
    this.#withSession(() => {});
  }

  #stopPhrase(): void {
    if (this.#phase !== "listening") {
      return;
    }
    if (!this.#turnSent) {
      this.#reset();
      this.#options.toy.sendMessage({ type: "reply_end" });
      return;
    }
    this.#phase = "replying";
    this.#stoppedAt = performance.now();
    this.#replyTimer = setTimeout(() => this.#fail("no reply in time"), REPLY_TIMEOUT_MS);
    this.#withSession((session) => session.endTurn());
  }

  #onAudio(pcm: Buffer): void {
    // Leftovers of an interrupted reply arrive while the user is already talking
    if (this.#phase !== "replying" || pcm.length === 0) {
      return;
    }
    if (!this.#replyStarted) {
      this.#replyStarted = true;
      this.#compressor.reset();
      clearTimeout(this.#replyTimer);
      const delayMs = Math.round(performance.now() - this.#stoppedAt);
      this.#options.log(`first sound ${delayMs} ms after the button was released`);
      this.#options.toy.sendMessage({ type: "reply_start", sampleRate: OUTPUT_SAMPLE_RATE });
    }
    this.#pacer.push(this.#compressor.process(pcm));
  }

  #onReplyEnd(): void {
    if (this.#phase === "replying") {
      this.#pacer.end();
    }
  }

  #finishReply(): void {
    this.#logTranscripts();
    this.#reset();
    this.#options.toy.sendMessage({ type: "reply_end" });
  }

  #fail(reason: string): void {
    this.#options.log(`AI problem: ${reason}`);
    const wasBusy = this.#phase !== "idle";
    this.#reset();
    const session = this.#session;
    this.#session = undefined;
    session?.then((opened) => opened.close()).catch(() => {});
    if (wasBusy && !this.#disposed) {
      this.#options.toy.sendMessage({ type: "error", code: "ai_unavailable" });
    }
  }

  #reset(): void {
    clearTimeout(this.#replyTimer);
    this.#pacer.clear();
    this.#phase = "idle";
    this.#phraseMs = 0;
    this.#pending = [];
    this.#turnSent = false;
    this.#replyStarted = false;
    this.#userText = "";
    this.#toyText = "";
  }

  #logTranscripts(): void {
    if (this.#options.logTranscripts) {
      this.#options.log(`user: ${this.#userText.trim() || "(no text)"}`);
      this.#options.log(`toy:  ${this.#toyText.trim() || "(no text)"}`);
    }
  }

  /** Runs the action in order once the AI session is open, opening it when needed */
  #withSession(action: (session: VoiceSession) => void): void {
    const turnId = this.#turnId;
    const session = (this.#session ??= this.#openSession());
    session
      .then((opened) => {
        if (this.#session === session && this.#turnId === turnId) {
          action(opened);
        }
      })
      .catch((error: unknown) => {
        if (this.#session === session) {
          this.#fail(error instanceof Error ? error.message : String(error));
        }
      });
  }

  #openSession(): Promise<VoiceSession> {
    const isCurrent = (): boolean => this.#session === session;
    const session: Promise<VoiceSession> = this.#options.provider.connect({
      onAudio: (pcm) => {
        if (isCurrent()) {
          this.#onAudio(pcm);
        }
      },
      onReplyEnd: () => {
        if (isCurrent()) {
          this.#onReplyEnd();
        }
      },
      onUserText: (text) => {
        this.#userText += text;
      },
      onToyText: (text) => {
        this.#toyText += text;
      },
      onClosed: (reason) => {
        if (isCurrent()) {
          this.#onSessionClosed(reason);
        }
      },
    });
    return session;
  }

  #onSessionClosed(reason: string): void {
    // The whole reply is already here: let the toy finish it, reconnect on the next press
    if (this.#phase === "replying" && this.#replyStarted) {
      this.#options.log(`AI session ended: ${reason}`);
      this.#session = undefined;
      this.#pacer.end();
      return;
    }
    this.#fail(reason);
  }
}
