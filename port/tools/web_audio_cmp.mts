#!/usr/bin/env node
// node port/tools/web_audio_cmp.mts REC.f32 GAME.wav: the worklet's output (web_audio.mts --record)
// against the samples the game queued (--wav of the same run).
//
// The recording is cut into its stretches of sound (between silences of 8
// samples or more: the start, underruns); each stretch's start is found in
// the game's samples (its first 64 frames exactly, times 32768), and from
// there its frames are compared one for one, as long as they agree: a
// stretch played as it was made matches to its end.  Frames that differ
// (the rate correction's interpolation, or a frame the creep shifted) end
// the run; the rest of the stretch is found again from its next frames.
import fs from 'fs';

const rec = new Float32Array(fs.readFileSync(process.argv[2]).buffer.slice(0));
const raw = fs.readFileSync(process.argv[3]);
const rate = raw.readUInt32LE(24);
const game = new Int16Array(raw.buffer.slice(raw.byteOffset + 44, raw.byteOffset + 44 + ((raw.length - 44) >> 2) * 4));
const nr = rec.length >> 1, ng = game.length >> 1;
console.log(`recording ${(nr / rate).toFixed(1)} s, the game's ${(ng / rate).toFixed(1)} s at ${rate} Hz`);

// an index of the game's frames by their first 2 frames' values, to find a run's start
const index = new Map<number, number[]>();
for (let i = 0; i + 1 < ng; i++) {
  const k = game[2 * i] * 65536 + game[2 * i + 1] + game[2 * i + 2] * 7919;
  let a = index.get(k);
  if (!a) index.set(k, a = []);
  if (a.length < 64) a.push(i);
}
const R = (i: number) => Math.round(rec[2 * i] * 32768), Rr = (i: number) => Math.round(rec[2 * i + 1] * 32768);
const isInt = (i: number) => rec[2 * i] * 32768 === R(i) && rec[2 * i + 1] * 32768 === Rr(i);

let exact = 0, other = 0, silent = 0, runs = 0, last = -1, jumps = 0;
const kind = new Uint8Array(nr), offAt = new Float64Array(nr).fill(NaN);   /* 0 silent, 1 exact, 2 other; the offset of exact ones */
let i = 0;
while (i < nr) {
  if (rec[2 * i] === 0 && rec[2 * i + 1] === 0) { silent++; i++; continue; }
  // find where frames i.. are in the game's: 64 frames exactly
  let at = -1;
  if (isInt(i) && i + 64 < nr) {
    const k = R(i) * 65536 + Rr(i) + R(i + 1) * 7919;
    for (const c of index.get(k) || []) {
      let ok = c + 64 < ng;
      for (let j = 0; ok && j < 64; j++)
        ok = game[2 * (c + j)] === R(i + j) && game[2 * (c + j) + 1] === Rr(i + j) && isInt(i + j);
      if (ok) { at = c; if (last >= 0 && Math.abs(c - last) < 4096) break; }
    }
  }
  if (at < 0) { kind[i] = 2; other++; i++; continue; }
  runs++;
  if (last >= 0 && at !== last) jumps++;
  while (i < nr && at < ng && rec[2 * i] * 32768 === game[2 * at] && rec[2 * i + 1] * 32768 === game[2 * at + 1]) {
    kind[i] = 1; offAt[i] = at - i; exact++; i++; at++;
  }
  last = at;
}
const pct = (x: number) => (x / nr * 100).toFixed(2);
console.log(`frames ${nr}: the game's exactly ${exact} (${pct(exact)}%), in ${runs} runs (${jumps} not where the run before ended); ` +
            `silent ${silent} (${pct(silent)}%), other ${other} (${pct(other)}%: interpolated or not found)`);

// The other frames, by windows of 64: the game's samples at a fractional
// offset (linear between frames), the offset followed from the exact run
// before (within 3 frames of the window before's, in tenths): the residual
// against the window's level (dB).  The rate correction (Catmull-Rom, up to
// 0.5% off) shows as a residual well below the sound; a jump or a gap
// doesn't.
const G = (x: number, c: number) => { const k = Math.floor(x), t = x - k; return k < 0 || k + 1 >= ng ? 0 : game[2 * k + c] * (1 - t) + game[2 * (k + 1) + c] * t; };
let off = NaN;
const snr: number[] = [];
for (let w = 0; w + 64 <= nr; w += 64) {
  let n2 = 0;
  for (let j = w; j < w + 64; j++) if (kind[j] === 1) off = offAt[j];
  for (let j = w; j < w + 64; j++) if (kind[j] === 2) n2++;
  if (n2 < 48 || isNaN(off)) continue;
  let best: { e: number; s: number; o: number } | null = null;
  for (let d = -30; d <= 30; d++) {
    const o = off + d / 10;
    let e = 0, s = 0;
    for (let j = w; j < w + 64; j++)
      for (let c = 0; c < 2; c++) {
        const v = rec[2 * j + c] * 32768, g = G(j + o, c);
        e += (v - g) * (v - g); s += g * g;
      }
    if (!best || e < best.e) best = { e, s, o };
  }
  if (!best) continue;      /* (none: the loop above always makes one) */
  off = best.o;
  if (best.s > 64 * 2 * 100 * 100)      /* (windows of sound: RMS over 100) */
    snr.push(10 * Math.log10(best.s / Math.max(best.e, 1e-9)));
}
snr.sort((a, b) => a - b);
const q = (p: number) => snr.length ? snr[Math.floor(p * (snr.length - 1))].toFixed(1) : '-';
console.log(`other frames' windows of sound followed from an exact run: ${snr.length}; the sound over the residual ` +
            `median ${q(0.5)} dB, 10th percentile ${q(0.1)}, 1st ${q(0.01)}, worst ${q(0)}`);
