// The Emscripten runtime the page's script (port/web/shell.ts) runs beside,
// and what the C side puts on Module for it (port/host/web's libraries):
// declarations only, the runtime itself is the generated fuse64.js.  The
// headless checks (port/tools/web_*.mts) read the same from the page.

/* the lobby's roster (port/host/netlobby.c's show(), as JSON) */
interface LobbyEntry {
  id: string;
  name: string;
  slot: number;        // 1-4, 0: none (watching or waiting)
  watch: number;
  wait: number;
  ready: number;
  host: number;
  self: number;
}
interface LobbyRoster {
  room: string;
  host: number;
  canStart: number;
  started: number;
  entries: LobbyEntry[];
}

/* the worklet's counts (port/host/audio.c's web_audio_open) */
interface AudioStats {
  rate: number;
  srcRate: number;
  underruns: number;
  silentFrames: number;
  trimmed: number;
  written: number;
  queuedMs: number;
  ratio: number;
  lowMs?: number;
  apartMs?: number;
  dipMs?: number;
}

interface EmscriptenFS {
  mkdir(path: string): void;
  mount(type: object, options: object, mountpoint: string): void;
  syncfs(populate: boolean, callback: (err: unknown) => void): void;
  stat(path: string): { size: number };
  writeFile(path: string, data: string | ArrayBufferView): void;
  readFile(path: string): Uint8Array;
  readFile(path: string, opts: { encoding: 'utf8' }): string;
  unlink(path: string): void;
}

/* Module: what the page gives it (port/web/shell.ts) */
interface FusePage {
  canvas: HTMLCanvasElement;
  print(s: string): void;
  printErr(s: string): void;
  netplayLobby(r: LobbyRoster): void;
  setStatus(s: string): void;
  preRun: (() => void)[];
  onRuntimeInitialized(): void;
  syncSave(): void;
}

/* ... and what the runtime and the program add to the same object, there
   once the runtime is (onRuntimeInitialized) */
interface FuseModule extends FusePage {
  // the runtime's (-sEXPORTED_RUNTIME_METHODS, port/CMakeLists.txt)
  ENV: Record<string, string>;
  IDBFS?: object;
  callMain(args: string[]): void;
  // the program's exports (EMSCRIPTEN_KEEPALIVE: netlobby.c, main.c)
  _fuse64_lobby(what: number, value: number): void;
  _host_reset_button(): void;
  _host_retraces(): number;
  // port/host/audio.c's worklet, or SDL2's ScriptProcessorNode; audio.c's counts
  audioContext?: AudioContext;
  webAudio?: { ctx: AudioContext; node: AudioWorkletNode | null };
  SDL2?: { audioContext?: AudioContext };
  audioStats?: AudioStats;
}

declare const FS: EmscriptenFS;
declare const IDBFS: object;
