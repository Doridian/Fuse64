// The page's sound: an AudioWorklet that plays the game's buffers from a
// ring of its own (port/host/audio.c, which calls these, says how and why;
// docs/PORT.md, "The page's sound").  An emcc --js-library, compiled by tsc
// in the build (port/CMakeLists.txt): a classic script (no import or
// export), and emcc copies each function's source into its output, so
// everything a function uses is a global of the runtime's
// (../../net/web/emscripten_library.d.ts, ./host_web.d.ts).  (No triple
// braces anywhere in this file, comments too: emcc expands them as macros
// in the output.)

/* the worklet's options (processorOptions) */
interface RingOptions {
  srcRate: number;
  skew: number;
  target: number;
}

/* the worklet's counts, posted to the page 4 times a second */
type RingReport = Required<Pick<AudioStats, 'underruns' | 'silentFrames' | 'trimmed' | 'written' | 'queuedMs'
  | 'lowMs' | 'apartMs' | 'dipMs' | 'ratio'>>;

addToLibrary({
  // the AudioContext and its worklet at RATE Hz (the DAC's), playing SKEW
  // times as fast as the game makes sound, its low points steered to TARGET
  // seconds: 1, or 0 where the page has no AudioWorklet (the sound through
  // SDL then)
  web_audio_open: function (rate: number, skew: number, target: number) {
    const AC = globalThis.AudioContext || globalThis.webkitAudioContext;
    if (!AC || typeof AudioWorkletNode === 'undefined' || !globalThis.isSecureContext) return 0;
    let ctx: AudioContext;
    try { ctx = new AC({ sampleRate: rate, latencyHint: 'interactive' }); }
    catch (e) { ctx = new AC({ latencyHint: 'interactive' }); }
    if (!ctx.audioWorklet) { ctx.close(); return 0; }
    const A: NonNullable<FuseModule['webAudio']> = Module.webAudio = { ctx: ctx, node: null };
    Module.audioContext = ctx;
    Module.audioStats = { rate: ctx.sampleRate, srcRate: rate, underruns: 0, silentFrames: 0, trimmed: 0, written: 0, queuedMs: 0, ratio: 1 };
    /* the processor, as source (the page stays one file); it runs in the
       worklet's scope, so it uses nothing from here */
    const src = '(' + (function () {
      class Ring extends AudioWorkletProcessor {
        cap: number; buf: Float32Array; w: number; r: number;
        base: number; target: number; band: number; start: number; max: number;
        playing: boolean; level: number; low: number; wmin: number; wn: number; ratio: number;
        underruns: number; silent: number; trimmed: number; n: number;
        lastPut: number; maxApart: number; dip: number;
        constructor(o: AudioWorkletNodeOptions) {
          super();
          const q: RingOptions = o.processorOptions;
          this.cap = 1 << 15;                 /* frames: 1 s at 32006 Hz */
          this.buf = new Float32Array(this.cap * 2);
          this.w = 0;                         /* frames written, ever */
          this.r = 0;                         /* the read position (frames, fractional) */
          this.base = q.srcRate / sampleRate * q.skew;    /* source frames an output frame */
          this.target = q.srcRate * q.target;  /* the low point steered to (source frames) */
          this.band = q.srcRate * 0.005;
          this.start = q.srcRate * 0.040;     /* queued before playing (again) */
          this.max = q.srcRate * 0.250;
          this.playing = false;
          this.level = 0;                     /* the level, averaged */
          this.low = 0;                       /* its low points, averaged */
          this.wmin = 1e9; this.wn = 0;       /* the low point of the last 32 quanta */
          this.ratio = this.base;
          this.underruns = 0; this.silent = 0; this.trimmed = 0; this.n = 0;
          this.lastPut = -1; this.maxApart = 0;   /* the longest wait for a buffer (s), since the last report */
          this.dip = 1e9;                     /* the lowest level, since the last report */
          this.port.onmessage = (e: MessageEvent<Int16Array>) => { this.put(e.data); };
        }
        put(f: Int16Array) {
          const n = f.length >> 1, cap = this.cap, b = this.buf;
          if (this.w + n - this.r > cap - 4) return;          /* (full: only past the trim) */
          for (let i = 0, j = (this.w % cap) * 2; i < n; i++) {
            b[j] = f[2 * i] / 32768; b[j + 1] = f[2 * i + 1] / 32768;
            j += 2;
            if (j === cap * 2) j = 0;
          }
          this.w += n;
          if (this.lastPut >= 0 && currentTime - this.lastPut > this.maxApart) this.maxApart = currentTime - this.lastPut;
          this.lastPut = currentTime;
        }
        process(inputs: Float32Array[][], outputs: Float32Array[][]) {
          const L = outputs[0][0], R = outputs[0][1] || L, n = L.length, cap = this.cap, b = this.buf;
          let avail = this.w - this.r, i = 0;
          if (avail > this.max) {             /* far behind: on from 40 ms back */
            this.r = this.w - this.start;
            avail = this.start;
            this.playing = false;
            this.trimmed++;
          }
          if (!this.playing && avail >= this.start) {
            this.playing = true;
            this.level = avail;
            this.low = this.target;
            this.wmin = 1e9; this.wn = 0;
          }
          if (this.playing) {
            /* the level, and its low points (each just before the
               next buffer came), over about a second */
            const dt = n / sampleRate;
            this.level += (avail - this.level) * dt;
            if (avail < this.wmin) this.wmin = avail;
            if (avail < this.dip) this.dip = avail;
            if (++this.wn === 32) {
              this.low += (this.wmin - this.low) * 32 * dt;
              this.wmin = 1e9; this.wn = 0;
            }
            const off = this.low - this.target;
            if (off > this.band || off < -this.band) {
              let adj = off / this.target * 0.01;
              if (adj > 0.005) adj = 0.005;
              if (adj < -0.005) adj = -0.005;
              this.ratio = this.base * (1 + adj);
            } else if (this.base === 1 && this.r !== Math.floor(this.r)) {
              /* back in the band: on to the next whole sample, a
                 ten-thousandth faster (under half a second), and
                 from there the samples as they are */
              this.ratio = 1.0001;
            } else {
              this.ratio = this.base;
            }
            let r = this.r;
            const ratio = this.ratio, end = this.w - 2;
            if (ratio === 1 && r === Math.floor(r)) {
              for (; i < n && r < end; i++, r++) {
                const k = (r % cap) * 2;
                L[i] = b[k]; R[i] = b[k + 1];
              }
            } else {
              for (; i < n && r < end; i++, r += ratio) {
                const i0 = Math.floor(r), t = r - i0;
                const km = ((i0 - 1 + cap) % cap) * 2, k0 = (i0 % cap) * 2;
                const k1 = ((i0 + 1) % cap) * 2, k2 = ((i0 + 2) % cap) * 2;
                for (let c = 0; c < 2; c++) {
                  const p0 = b[km + c], p1 = b[k0 + c], p2 = b[k1 + c], p3 = b[k2 + c];
                  const v = p1 + 0.5 * t * (p2 - p0 + t * (2 * p0 - 5 * p1 + 4 * p2 - p3 + t * (3 * (p1 - p2) + p3 - p0)));
                  if (c) R[i] = v; else L[i] = v;
                }
              }
            }
            if (ratio === 1.0001 && r - Math.floor(r) < n * 0.0001)
              r = Math.floor(r);          /* (a shift of a hundredth of a sample) */
            this.r = r;
            if (i < n) {                    /* run dry */
              this.playing = false;
              this.underruns++;
            }
          }
          if (i < n) {
            this.silent += n - i;
            for (; i < n; i++) { L[i] = 0; R[i] = 0; }
          }
          if (++this.n % 64 === 0)            /* (4 times a second at 32 kHz) */
            this.port.postMessage({ underruns: this.underruns, silentFrames: this.silent, trimmed: this.trimmed, written: this.w,
                                    queuedMs: this.level / (this.base * sampleRate) * 1000,
                                    lowMs: this.low / (this.base * sampleRate) * 1000, apartMs: this.maxApart * 1000,
                                    dipMs: this.dip / (this.base * sampleRate) * 1000,
                                    ratio: this.ratio / this.base } satisfies RingReport);
          if (this.n % 64 === 0) { this.maxApart = 0; this.dip = 1e9; }
          return true;
        }
      }
      registerProcessor('port-audio', Ring);
    }).toString() + ')();';
    const url = URL.createObjectURL(new Blob([src], { type: 'text/javascript' }));
    ctx.audioWorklet.addModule(url).then(function () {
      const node = new AudioWorkletNode(ctx, 'port-audio', { numberOfInputs: 0, outputChannelCount: [2],
                                                            processorOptions: { srcRate: rate, skew: skew, target: target } satisfies RingOptions });
      node.port.onmessage = function (e: MessageEvent<RingReport>) {
        const s = Module.audioStats, d = e.data;
        if (!s) return;
        s.underruns = d.underruns; s.silentFrames = d.silentFrames; s.trimmed = d.trimmed;
        s.queuedMs = d.queuedMs; s.lowMs = d.lowMs; s.ratio = d.ratio; s.written = d.written;
        s.apartMs = Math.max(s.apartMs || 0, d.apartMs);
        s.dipMs = Math.min(s.dipMs === undefined ? 1e9 : s.dipMs, d.dipMs);
      };
      node.connect(ctx.destination);
      A.node = node;
    }).catch(function (e: unknown) { console.warn('audio: ' + e); });
    return 1;
  },

  // a buffer (FRAMES frames of host-order s16 pairs at P) to the worklet:
  // none until it has started
  web_audio_push: function (p: number, frames: number) {
    const A = Module.webAudio;
    if (!A || !A.node) return;
    const s = HEAP16.slice(p >> 1, (p >> 1) + frames * 2);  /* (the worklet makes them floats) */
    A.node.port.postMessage(s, [s.buffer]);
  },
});
