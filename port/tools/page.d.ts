// The page as the headless checks (web_*.mts) see it in page.evaluate(): the
// runtime's (../web/emscripten.d.ts: Module, FS) and what web_audio.mts's
// init script adds to window.

/* SDL's ScriptProcessorNode, as web_audio.mts counts it */
interface WebAudioSdlCounts {
  cb: number;
  late: number;
  minSlack: number;
  gaps: number;
  gapSamples: number;
  rate: number;
  run?: number;
  sound?: boolean;
}

interface Window {
  Module?: FuseModule;
  __raf: number;
  __rafLast?: number;
  __tex: number;
  __texLast?: number;
  __aud: WebAudioSdlCounts;
  __audLast?: Partial<AudioStats & WebAudioSdlCounts>;
  __audT?: number;
  __rec: Float32Array[];
}

/* (web_audio.mts marks a worklet node it has tapped) */
interface AudioNode {
  __tapped?: boolean;
}

declare const Module: FuseModule;
