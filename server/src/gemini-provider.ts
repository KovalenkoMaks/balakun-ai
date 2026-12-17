import { GoogleGenAI, Modality, type LiveServerMessage, type Session } from "@google/genai";
import type { VoiceProvider, VoiceSession, VoiceSessionEvents } from "./provider.ts";

export interface GeminiOptions {
  apiKey: string;
  model: string;
  voice: string;
  systemPrompt: string;
}

const SETUP_TIMEOUT_MS = 10_000;
// The SDK defaults to v1, which has no Live API and answers 404
const API_VERSION = "v1beta";

export function createGeminiProvider(options: GeminiOptions): VoiceProvider {
  const ai = new GoogleGenAI({ apiKey: options.apiKey, apiVersion: API_VERSION });

  return {
    name: `gemini (${options.model}, ${options.voice})`,

    async connect(events: VoiceSessionEvents): Promise<VoiceSession> {
      let closed = false;

      const handleClosed = (reason: string): void => {
        if (closed) {
          return;
        }
        closed = true;
        events.onClosed(reason);
      };

      const handleMessage = (message: LiveServerMessage): void => {
        if (closed) {
          return;
        }
        const content = message.serverContent;
        for (const part of content?.modelTurn?.parts ?? []) {
          if (part.inlineData?.data && part.inlineData.mimeType?.startsWith("audio/")) {
            events.onAudio(Buffer.from(part.inlineData.data, "base64"));
          }
        }
        if (content?.inputTranscription?.text) {
          events.onUserText(content.inputTranscription.text);
        }
        if (content?.outputTranscription?.text) {
          events.onToyText(content.outputTranscription.text);
        }
        // turnComplete waits for the expected playback time, generationComplete comes earlier
        if (content?.generationComplete || content?.turnComplete) {
          events.onReplyEnd();
        }
      };

      // Resolves after the server confirms the setup
      const connecting = ai.live.connect({
        model: options.model,
        config: {
          responseModalities: [Modality.AUDIO],
          systemInstruction: options.systemPrompt,
          speechConfig: { voiceConfig: { prebuiltVoiceConfig: { voiceName: options.voice } } },
          // The button marks where the phrase starts and ends
          realtimeInputConfig: { automaticActivityDetection: { disabled: true } },
          inputAudioTranscription: {},
          outputAudioTranscription: {},
          // Drops the oldest talk instead of ending a long session
          contextWindowCompression: { slidingWindow: {} },
        },
        callbacks: {
          onmessage: handleMessage,
          onerror: (event) => handleClosed(`error: ${event.message}`),
          onclose: (event) => handleClosed(`closed: ${event.code} ${event.reason}`),
        },
      });

      const timeout = Promise.withResolvers<never>();
      const timer = setTimeout(() => {
        handleClosed("setup timed out");
        timeout.reject(new Error("setup timed out"));
        // The connection may still open later, nobody needs it by then
        connecting.then(
          (late) => late.close(),
          () => {},
        );
      }, SETUP_TIMEOUT_MS);

      let session: Session;
      try {
        session = await Promise.race([connecting, timeout.promise]);
      } finally {
        clearTimeout(timer);
      }

      return {
        startTurn() {
          session.sendRealtimeInput({ activityStart: {} });
        },
        sendAudio(pcm, sampleRate) {
          session.sendRealtimeInput({
            audio: { data: pcm.toString("base64"), mimeType: `audio/pcm;rate=${sampleRate}` },
          });
        },
        endTurn() {
          session.sendRealtimeInput({ activityEnd: {} });
        },
        close() {
          closed = true;
          session.close();
        },
      };
    },
  };
}
