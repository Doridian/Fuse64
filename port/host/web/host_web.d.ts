// What the host's libraries (audio_web.ts, host_web.ts) use beyond
// ../../net/web/emscripten_library.d.ts (the runtime) and
// ../../web/emscripten.d.ts (Module's fields): declarations only.

/* the runtime's Module, inside the generated JavaScript */
declare const Module: FuseModule;

/* an older Safari's AudioContext */
declare var webkitAudioContext: typeof AudioContext | undefined;

/* node's process (the node build's host_node_exit) */
declare const process: { exit(code: number): never };

/* the AudioWorklet's global scope (audio_web.ts's processor runs there,
   not on the page: the DOM's lib has none of these) */
declare class AudioWorkletProcessor {
  readonly port: MessagePort;
  constructor(options?: AudioWorkletNodeOptions);
}
declare function registerProcessor(name: string,
  ctor: new (options: AudioWorkletNodeOptions) => AudioWorkletProcessor): void;
declare const sampleRate: number;
declare const currentTime: number;
