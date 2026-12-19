#!/usr/bin/env node
// The page's sound in headless Chromium (docs/PORT.md, "The page"):
// port/host/audio.c's AudioWorklet, or SDL's ScriptProcessorNode with
// --env PORT_AUDIO_SDL=1.  After DozerEncore's port/tools/web_perf.mjs.
//
//   node port/tools/web_audio.mts BUILD_DIR ROM [options]
//
// Serves BUILD_DIR (a -DPORT_WASM_TARGET=web build) and ROM on a free local
// port, opens fuse64.html in headless Chromium (muted), presses Play, and
// prints every 5 s the game's speed (the samples it made against real
// time) and its sound: the worklet's underruns, the time they were silent,
// trims, its queue (the mean, the low points it steers, the lowest level),
// its rate correction and the longest wait for a buffer; through SDL, the
// ScriptProcessorNode's late callbacks and the gaps SDL filled with
// silence; and the page's animation frames.  At the end, a summary from
// 15 s on (the start, with its loads, apart).
//
//   --secs S             how long to play (default 60)
//   --args "..."         the port's options (?args=: --renderer hle-sw)
//   --env "A=1,B=2"      its environment (?env=: PORT_NO_DRAW=1, PORT_AUDIO_SKEW=1.001)
//   --out PREFIX         PREFIX.log gets the page's whole console (default web_audio)
//   --record OUT.f32     the worklet's output, tapped beside the destination
//                        (interleaved stereo floats at the context's rate)
//   --wav                the port's --wav too (in the page's memory), saved as
//                        PREFIX.wav: the samples the game queued in the same run
//                        (port/tools/web_audio_cmp.mts compares the two)
//   --throttle N         CDP's CPU throttling of the page, N times slower (a busier
//                        page thread: the audio thread isn't throttled)
//   --gesture            Chromium's default autoplay policy (without it, sound may
//                        start without a gesture): the context starts suspended
//                        unless Play's click counts; --key-at S presses a key at S
//   --insecure           the page from a host other than localhost (no secure
//                        context: no AudioWorklet, the sound through SDL)
//   --profile-at S       a CPU profile of the page's thread for 5 s from S:
//                        self time by function
//
// Environment: PLAYWRIGHT_CORE (a node_modules directory holding
// playwright-core, if node can't find it), CHROMIUM (default the one on
// PATH), VW and VH (the viewport, default 960x760).
import { createRequire } from 'module';
import http from 'http';
import type { AddressInfo } from 'net';
import fs from 'fs';
import path from 'path';
import { execSync } from 'child_process';

const argv = process.argv.slice(2);
/* the options: their defaults, then as given (`--NAME VALUE`: a string) */
interface Opts {
  'profile-at': number | string;
  'key-at'?: string;
  throttle: number | string;
  secs: number | string;
  args: string;
  env: string;
  out: string;
  record: string;
  wav: boolean;
  gesture?: boolean;
  insecure?: boolean;
}
const opt: Opts & { [name: string]: unknown } = { 'profile-at': 0, throttle: 1, secs: 60, args: '', env: '', out: 'web_audio', record: '', wav: false };
const pos: string[] = [];
for (let i = 0; i < argv.length; i++) {
  const a = argv[i];
  if (a === '--wav') opt.wav = true;
  else if (a === '--gesture') opt.gesture = true;
  else if (a === '--insecure') opt.insecure = true;
  else if (a.startsWith('--')) opt[a.slice(2)] = argv[++i];
  else pos.push(a);
}
const [dir, rom] = pos;
const require = createRequire(process.env.PLAYWRIGHT_CORE ? path.resolve(process.env.PLAYWRIGHT_CORE) + '/' : import.meta.url);
if (pos.length < 2) {
  console.error('usage: web_audio.mts BUILD_DIR ROM [options] (see the top of this file)');
  process.exit(2);
}
const pw: typeof import('playwright-core') = require('playwright-core');
const chromium = process.env.CHROMIUM || execSync('readlink -f "$(command -v chromium)"').toString().trim();

const types: Record<string, string | undefined> = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm' };
const srv = http.createServer((q, r) => {
  const u = new URL(q.url || '/', 'http://x');
  const f = u.pathname === '/rom.z64' ? rom : path.join(dir, path.normalize(u.pathname));
  fs.readFile(f, (e, d) => {
    if (e) { r.writeHead(404); r.end(); return; }
    r.writeHead(200, { 'Content-Type': types[path.extname(f)] || 'application/octet-stream', 'Cache-Control': 'no-store' });
    r.end(d);
  });
});
await new Promise<void>((ok) => srv.listen(0, '127.0.0.1', ok));
/* (the port it got: listening on TCP, srv.address() is an AddressInfo) */
const srvPort = (srv.address() as AddressInfo).port;
const log = fs.createWriteStream(opt.out + '.log');
function say(s: string): void { log.write(s + '\n'); if (/^\[|fuse64:|audio:/.test(s)) console.log(s); }

const b = await pw.chromium.launch({ executablePath: chromium, headless: true,
  args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader',
         '--mute-audio'].concat(opt.gesture ? [] : ['--autoplay-policy=no-user-gesture-required'])
               .concat(opt.insecure ? ['--host-resolver-rules=MAP insecure.test 127.0.0.1'] : []) });
const ctx = await b.newContext({ viewport: { width: +(process.env.VW || 960), height: +(process.env.VH || 760) } });
const page = await ctx.newPage();
await page.addInitScript((record) => {
  /* the animation frames (the page's turns wait for one: main.c's wait_display) */
  window.__raf = 0;
  (function tick() { window.__raf++; requestAnimationFrame(tick); })();
  /* the pictures the port uploads (SDL's texture, one a retrace while it keeps up) */
  window.__tex = 0;
  for (const C of [window.WebGLRenderingContext, window.WebGL2RenderingContext]) {
    if (!C) continue;
    const f = C.prototype.texSubImage2D;
    C.prototype.texSubImage2D = function (this: WebGLRenderingContextBase, ...a: unknown[]): void { window.__tex++; Reflect.apply(f, this, a); };
  }
  /* SDL's ScriptProcessorNode: each callback's slack and the silences SDL put in */
  const a: WebAudioSdlCounts = window.__aud = { cb: 0, late: 0, minSlack: 1e9, gaps: 0, gapSamples: 0, rate: 0 };
  const csp = AudioContext.prototype.createScriptProcessor;
  type OnAudioProcess = (this: ScriptProcessorNode, e: AudioProcessingEvent) => unknown;
  if (csp) AudioContext.prototype.createScriptProcessor = function (this: AudioContext, ...args: Parameters<typeof csp>) {
    const node = csp.apply(this, args), ctx = this;
    let fn: OnAudioProcess | null = null;
    a.rate = ctx.sampleRate;
    Object.defineProperty(node, 'onaudioprocess', {
      get() { return fn; },
      set(f: OnAudioProcess) {
        fn = f;
        node.addEventListener('audioprocess', e => {
          const slack = e.playbackTime - ctx.currentTime;
          a.cb++;
          if (slack < 0) a.late++;
          a.minSlack = Math.min(a.minSlack, slack);
          f.call(node, e);
          /* (a stretch of exact zeros between sound, across callbacks:
             the game's own silences count too, but they are rare) */
          const d = e.outputBuffer.getChannelData(0);
          for (let i = 0; i < d.length; i++) {
            if (d[i] === 0) { a.run = (a.run || 0) + 1; continue; }
            const run = a.run || 0;
            if (run >= 32 && a.sound) { a.gaps++; a.gapSamples += run; }
            a.run = 0; a.sound = true;
          }
        });
      },
    });
    return node;
  };
  /* --record: the worklet's output, tapped beside the destination */
  if (record) {
    window.__rec = [];
    const conn = AudioNode.prototype.connect;
    /* (connect's to a node, of its two: what the tap is connected with) */
    const connNode: (this: AudioNode, dest: AudioNode) => AudioNode = conn;
    AudioNode.prototype.connect = function (this: AudioNode, dest: AudioNode | AudioParam, ...rest: number[]): unknown {
      const r: unknown = Reflect.apply(conn, this, [dest, ...rest]);
      if (this instanceof AudioWorkletNode && dest === this.context.destination && !this.__tapped) {
        this.__tapped = true;
        const src = this, ctx = this.context;
        const code = `registerProcessor('tap', class extends AudioWorkletProcessor {
          constructor() { super(); this.b = []; }
          process(i, o) { const c = i[0]; if (c.length) { const L = c[0], R = c[1] || c[0];
            const f = new Float32Array(L.length * 2); for (let k = 0; k < L.length; k++) { f[2*k] = L[k]; f[2*k+1] = R[k]; }
            this.b.push(f); if (this.b.length === 64) { this.port.postMessage(this.b); this.b = []; } }
            return true; } });`;
        ctx.audioWorklet.addModule(URL.createObjectURL(new Blob([code], { type: 'text/javascript' }))).then(() => {
          const tap = new AudioWorkletNode(ctx, 'tap', { numberOfInputs: 1, numberOfOutputs: 1, outputChannelCount: [2],
                                                         channelCount: 2, channelCountMode: 'explicit' });
          tap.port.onmessage = (e: MessageEvent<Float32Array[]>) => { for (const f of e.data) window.__rec.push(f); };
          connNode.call(src, tap);
          const g = ctx.createGain(); g.gain.value = 0;
          connNode.call(tap, g); connNode.call(g, ctx.destination);
        });
      }
      return r;
    } as typeof conn;   // (both of connect's overloads, by what conn returns)
  }
}, !!opt.record);
page.on('console', m => say(m.text()));
page.on('pageerror', e => say('[pageerror] ' + e.message));
let args = opt.args;
if (opt.wav) args = (args + ' --wav /w.wav').trim();
const q = new URLSearchParams({ rom: '/rom.z64' });
if (args) q.set('args', args);
if (opt.env) q.set('env', opt.env);
await page.goto(`http://${opt.insecure ? 'insecure.test' : '127.0.0.1'}:${srvPort}/fuse64.html?${q}`);
if (+opt.throttle > 1) {
  const cdp = await ctx.newCDPSession(page);
  await cdp.send('Emulation.setCPUThrottlingRate', { rate: +opt.throttle });
}
await page.waitForFunction(() => !document.getElementById('play')?.hidden, null, { timeout: 120000 });
await page.click('#play');
say(`[web_audio] chromium ${b.version()}, args "${args}", env "${opt.env}", secure ${await page.evaluate(() => isSecureContext)}`);
/* each 5 s's: the sound's (the worklet's has its queue, through SDL not) */
type Delta = { underruns: number; silentMs: number; trims: number } &
  ({ queued: number; low: number; speed: number; dip: number } | { queued?: undefined });
const tot = { underruns: 0, silentMs: 0, trims: 0, lows: [] as number[], queued: [] as number[], speed: [] as number[], dip: 1e9 };
for (let t = 0; t < +opt.secs; t += 5) {
  await page.waitForTimeout(5000);
  const s = await page.evaluate(() => {
    const ac = window.Module && (Module.audioContext || (Module.SDL2 && Module.SDL2.audioContext));
    const st = window.Module && Module.audioStats, au = window.__aud, last = window.__audLast || {};
    let sound = 'none', d: Delta | null = null;
    if (st) {
      d = { underruns: st.underruns - (last.underruns || 0), silentMs: (st.silentFrames - (last.silentFrames || 0)) / st.rate * 1000,
            trims: st.trimmed - (last.trimmed || 0), queued: st.queuedMs, low: st.lowMs || 0,
            speed: (st.written - (last.written || 0)) / st.srcRate / ((performance.now() - (window.__audT || performance.now() - 5000)) / 1000),
            dip: st.dipMs === undefined ? 1e9 : st.dipMs };
      window.__audT = performance.now();
      sound = `game ${(d.speed * 100).toFixed(0)}% of real time; ${d.underruns} underruns (${d.silentMs.toFixed(0)} ms silent), ${d.trims} trims, queued ${st.queuedMs.toFixed(1)} ms ` +
              `(low points ${(st.lowMs || 0).toFixed(1)}, lowest ${st.dipMs === undefined || st.dipMs > 1e6 ? '-' : st.dipMs.toFixed(1)}), rate x${st.ratio.toFixed(4)}, buffers up to ${(st.apartMs || 0).toFixed(0)} ms apart, ctx ${st.rate} Hz`;
      st.apartMs = 0; st.dipMs = undefined;
      window.__audLast = Object.assign({}, st);
    } else if (au.cb) {
      d = { underruns: au.gaps - (last.gaps || 0), silentMs: (au.gapSamples - (last.gapSamples || 0)) / au.rate * 1000, trims: 0 };
      sound = `SDL: ${au.cb - (last.cb || 0)} callbacks, ${au.late - (last.late || 0)} late (min slack ${(au.minSlack * 1000).toFixed(1)} ms), ` +
              `${d.underruns} gaps (${d.silentMs.toFixed(0)} ms), ctx ${au.rate} Hz`;
      window.__audLast = Object.assign({}, au);
      au.minSlack = 1e9;
    }
    sound += `; ${((window.__raf - (window.__rafLast || 0)) / 5).toFixed(1)} animation frames/s, ` +
             `${((window.__tex - (window.__texLast || 0)) / 5).toFixed(1)} texture uploads/s`;
    window.__rafLast = window.__raf; window.__texLast = window.__tex;
    return { sound, d, ctx: ac ?`${ac.state} at ${ac.currentTime.toFixed(1)} s` : 'none' };
  });
  say(`[audio] ${t + 5} s: ${s.sound}; context ${s.ctx}`);
  if (Number(opt['key-at']) && t + 5 === Number(opt['key-at'])) {
    /* the context suspended (as a browser may), then a key: the page resumes it */
    const state = () => page.evaluate(() => { const ac = Module.audioContext || (Module.SDL2 && Module.SDL2.audioContext); return ac ? ac.state : 'none'; });
    await page.evaluate(() => { const ac = Module.audioContext || (Module.SDL2 && Module.SDL2.audioContext); return ac && ac.suspend(); });
    const before = await state();
    await page.keyboard.press('Shift');
    await page.waitForTimeout(200);
    say(`[web_audio] ${t + 5} s: the context suspended (${before}), a key pressed: ${await state()}`);
  }
  /* --profile-at S: a CPU profile of the page's thread for 5 s from S, self time by function */
  if (+opt['profile-at'] && t + 5 === +opt['profile-at']) {
    const cdp = await ctx.newCDPSession(page);
    await cdp.send('Profiler.enable');
    await cdp.send('Profiler.setSamplingInterval', { interval: 500 });
    await cdp.send('Profiler.start');
    await page.waitForTimeout(5000);
    const { profile } = await cdp.send('Profiler.stop');
    const self = new Map<string, number>(), dt = profile.timeDeltas || [], byId = new Map(profile.nodes.map(n => [n.id, n]));
    let total = 0;
    (profile.samples || []).forEach((id, i) => {
      const n = byId.get(id);
      if (!n) return;
      const k = n.callFrame.functionName || '(' + n.callFrame.url.split('/').pop() + ')';
      self.set(k, (self.get(k) || 0) + dt[i]); total += dt[i];
    });
    say('[profile] ' + [...self].sort((a, b) => b[1] - a[1]).slice(0, 25).map(([k, v]) => `${k} ${(v / total * 100).toFixed(1)}%`).join(', '));
    t += 5;
  }
  if (s.d && t >= 10) {     /* (the first 15 s, the start, apart) */
    tot.underruns += s.d.underruns; tot.silentMs += s.d.silentMs; tot.trims += s.d.trims;
    if (s.d.queued !== undefined) { tot.queued.push(s.d.queued); tot.lows.push(s.d.low); tot.speed.push(s.d.speed); tot.dip = Math.min(tot.dip, s.d.dip); }
  }
}
say(`[summary] from 15 s on: ${tot.underruns} underruns, ${tot.silentMs.toFixed(0)} ms silent, ${tot.trims} trims` +
    (tot.queued.length ? `; queued ${Math.min(...tot.queued).toFixed(1)}-${Math.max(...tot.queued).toFixed(1)} ms, low points ${Math.min(...tot.lows).toFixed(1)}-${Math.max(...tot.lows).toFixed(1)} ms, lowest ${tot.dip > 1e6 ? "-" : tot.dip.toFixed(1)} ms; ` +
                           `game ${(Math.min(...tot.speed) * 100).toFixed(1)}-${(Math.max(...tot.speed) * 100).toFixed(1)}% of real time` : ''));
if (opt.record) {
  const n = await page.evaluate(() => window.__rec.length);
  const out = fs.openSync(opt.record, 'w');
  for (let i = 0; i < n; i += 200) {
    const chunk = await page.evaluate(([i]) => {
      const a = window.__rec.slice(i, i + 200);
      let len = 0; for (const f of a) len += f.length;
      const all = new Float32Array(len); let o = 0; for (const f of a) { all.set(f, o); o += f.length; }
      let s = ''; const u = new Uint8Array(all.buffer);
      for (let k = 0; k < u.length; k += 0x8000) s += String.fromCharCode(...u.subarray(k, k + 0x8000));
      return btoa(s);
    }, [i]);
    fs.writeSync(out, Buffer.from(chunk, 'base64'));
  }
  fs.closeSync(out);
  say(`[web_audio] ${opt.record}: ${n} quanta`);
}
if (opt.wav) {
  const w = await page.evaluate(() => {
    const u = FS.readFile('/w.wav'); let s = '';
    for (let k = 0; k < u.length; k += 0x8000) s += String.fromCharCode(...u.subarray(k, k + 0x8000));
    return btoa(s);
  });
  fs.writeFileSync(opt.out + '.wav', Buffer.from(w, 'base64'));
  say(`[web_audio] ${opt.out}.wav`);
}
await b.close();
srv.close();
log.end();
