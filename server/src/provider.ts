// The only contract between the server and a voice AI.
// To switch to another AI, implement VoiceSession and add it to main.ts.

export interface VoiceSessionEvents {
  /** A piece of the reply: PCM at OUTPUT_SAMPLE_RATE */
  onAudio(pcm: Buffer): void;
  /** The AI has sent the whole reply */
  onReplyEnd(): void;
  onUserText(text: string): void;
  onToyText(text: string): void;
  /** The session is gone; the next turn opens a new one */
  onClosed(reason: string): void;
}

export interface VoiceSession {
  startTurn(): void;
  sendAudio(pcm: Buffer, sampleRate: number): void;
  endTurn(): void;
  close(): void;
}

export interface VoiceProvider {
  readonly name: string;
  /** resolves when the session is ready to receive audio */
  connect(events: VoiceSessionEvents): Promise<VoiceSession>;
}
