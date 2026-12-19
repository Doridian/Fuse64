#!/usr/bin/env node
// A netplay match between the page and native peers (docs/NETPLAY.md, "The
// page's transport"; docs/PORT.md, "Netplay"): the page (a
// -DPORT_WASM_TARGET=web build) in headless Chromium, its WebRTC the
// browser's, and native fuse64 processes (libdatachannel), through
// port/tools/signal_server.py on this machine.  Each peer writes its state
// hash at every frame; they must all be the same, and with --ref the native
// loopback harness's for the same pads (what test.py's "webrtc" checks
// compare natively).
//
//   node port/tools/web_netplay.mts WEB_BUILD NATIVE_BUILD ROM [options]
//
//   --pages N         pages in the match (default 1), each in a browser context of its own
//   --natives N       native peers (default 1); players = pages + natives, 2 to 4
//   --frames N        the match's length (default 2000)
//   --delay N         the input delay (default 3)
//   --loss P          each peer drops P% of the packets it sends (default 10)
//   --pace 0|1        paced in real time (default 0: as fast as the pads come)
//   --rollback W|auto every peer's rollback window (default: none given, so auto: 8 where
//                     the build takes snapshots, the page's and the native's alike)
//   --lag MS          each peer holds its packets MS ms before sending them (latency)
//   --seed N          the made-up players' seed (default 1)
//   --page-first      the pages are players 1.. (default: the natives are)
//   --natives-first   the natives join the room first, so they offer to the pages
//                     (default: the pages join first and offer)
//   --ref             also run the native loopback harness for the same pads and
//                     compare every peer's hashes with its
//   --ui              the pages join through the page's own form, the lobby, as with
//                     --lobby (the first page makes the room and starts the match, the
//                     natives join it with room=CODE), but without the ?np= keys: the
//                     pages with their live pads, drawing and no end of their own (the
//                     CPU plays a native that has ended), so the run ends with the
//                     natives (one at least), each of which must end "ok" (its session
//                     compares every peer's hashes, the pages' too), and the pages
//                     must have begun the match and not failed
//   --lobby           the lobby (docs/NETPLAY.md, "The lobby"): the first page makes
//                     a room (New room) and hosts it through its form, the other
//                     pages join it there, the natives with room=CODE (no players=);
//                     every page ticks Ready, and the host's Start starts the match
//                     once every player is in; the pages' made-up pads and hashes
//                     through the address's ?np= keys, so compared as without it
//   --watchers N      (--lobby, --ui) native spectators too (watch=1): their hashes the same
//   --page-watchers N (--lobby, --ui) pages that join through the form's Watch: their hashes the same
//   --die F           (--lobby) the last native player leaves at frame F at once (die=F):
//                     the CPU plays it then; the others' hashes the same (not --ref's)
//   --draw 0|1        the pages draw (default 0; --ui: 1)
//   --gpu             Chromium's WebGL on the GPU (Vulkan), so the pages draw with gl-fast
//                     (default: SwiftShader's, so soft)
//   --timeout S       give up after S seconds (default 300)
//   --out PREFIX      PREFIX.page<k>.log gets each page's console (default web_netplay);
//                     --lobby, --ui: PREFIX.lobby.png the host page before its Start
//
// Environment: PLAYWRIGHT_CORE (a node_modules directory holding
// playwright-core, if node can't find it), CHROMIUM (default the one on
// PATH), PYTHON (default python3).  Chromium runs headless; nothing is shown.
import { createRequire } from 'module';
import http from 'http';
import type { AddressInfo } from 'net';
import fs from 'fs';
import os from 'os';
import path from 'path';
import { spawn, spawnSync, execSync } from 'child_process';
import type { ChildProcessByStdio } from 'child_process';
import type { Readable } from 'stream';
import type { Page } from 'playwright-core';
import { fileURLToPath } from 'url';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
const argv = process.argv.slice(2);
/* the options: their defaults, then as given (`--NAME VALUE`: a string; the flags true) */
type Num = number | string;
interface Opts {
  pages: Num; natives: Num; frames: Num; delay: Num; loss: Num; pace: Num; seed: Num; timeout: Num;
  out: string;
  draw: Num | null;
  watchers: Num;
  'page-watchers'?: string;
  rollback?: string;
  lag?: string;
  die?: string;
  ref?: boolean; ui?: boolean; 'page-first'?: boolean; gpu?: boolean; 'natives-first'?: boolean; lobby?: boolean;
}
const opt: Opts & { [name: string]: unknown } = { pages: 1, natives: 1, frames: 2000, delay: 3, loss: 10, pace: 0, seed: 1,
  timeout: 300, out: 'web_netplay', draw: null, watchers: 0 };
const pos: string[] = [];
for (let i = 0; i < argv.length; i++) {
  const a = argv[i];
  if (['--ref', '--ui', '--page-first', '--gpu', '--natives-first', '--lobby'].includes(a)) opt[a.slice(2)] = true;
  else if (a.startsWith('--')) opt[a.slice(2)] = argv[++i];
  else pos.push(a);
}
if (pos.length < 3) {
  console.error('usage: web_netplay.mts WEB_BUILD NATIVE_BUILD ROM [options] (see the top of this file)');
  process.exit(2);
}
const [webDir, natDir, rom] = pos.map((p) => path.resolve(p));
const nPages = +opt.pages, nNat = +opt.natives, players = nPages + nNat;
if (players < 2 || players > 4) { console.error('players (pages + natives): 2 to 4'); process.exit(2); }
/* (--lobby, --ui: through the page's form, the lobby) */
const form = !!(opt.lobby || opt.ui);
/* (--ui without --lobby: the pages have no end of their own, nor hashes to compare) */
const uiOnly = !!opt.ui && !opt.lobby;
if (uiOnly && nNat < 1) { console.error('--ui: the pages have no end of their own, so a native at least (--natives 1)'); process.exit(2); }
if (uiOnly && opt.ref) { console.error("--ui: the pages' live pads aren't the loopback harness's, so no --ref"); process.exit(2); }
if (form && opt['natives-first']) { console.error('--lobby, --ui: the page makes the room, so it is first'); process.exit(2); }
const draw = opt.draw !== null ? +opt.draw : opt.ui ? 1 : 0;
const require = createRequire(process.env.PLAYWRIGHT_CORE ? path.resolve(process.env.PLAYWRIGHT_CORE) + '/' : import.meta.url);
const pw: typeof import('playwright-core') = require('playwright-core');
const chromium = process.env.CHROMIUM || execSync('readlink -f "$(command -v chromium)"').toString().trim();
const python = process.env.PYTHON || 'python3';
const exe = path.join(natDir, 'fuse64');
const ver = (fs.readFileSync(path.join(natDir, 'CMakeCache.txt'), 'utf8').match(/^PORT_VERSION:STRING=(\w+)/m) || [])[1] || 'us';
const scriptFound = [path.join(ROOT, `port/tools/inputs/battle.${ver}.txt`), path.join(ROOT, `tools/inputs/battle.${ver}.txt`)]
  .find((f) => fs.existsSync(f));
if (!scriptFound) { console.error(`no port/tools/inputs/battle.${ver}.txt (nor tools/inputs/'s): the peers' pads`); process.exit(2); }
const script: string = scriptFound;
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'fuse64-webnet-'));
const t0 = Date.now();
const secs = () => ((Date.now() - t0) / 1000).toFixed(1);
let failed = false;
function fail(s: string): void { console.log('FAIL: ' + s); failed = true; }
const lines = (t: string) => t.split('\n').filter(Boolean);

// ---- the reference: the native loopback harness, the same pads ----
let ref: string[] | null = null;
if (opt.ref) {
  const f = path.join(tmp, 'ref.txt');
  fs.mkdirSync(path.join(tmp, 'save-ref'));
  const r = spawnSync(exe, ['--headless', '--save-dir', path.join(tmp, 'save-ref'), '--input', script, '--loopback',
    `players=${players},frames=${opt.frames},delay=${opt.delay},loss=0,seed=${opt.seed},hashes=${f}`, rom],
  { encoding: 'utf8', timeout: +opt.timeout * 1000 });
  if (r.status !== 0) { console.log(r.stderr.slice(-1500)); fail('the loopback harness: exit ' + r.status); process.exit(1); }
  ref = lines(fs.readFileSync(f, 'utf8'));
  console.log(`[${secs()}] the loopback harness: ${ref.length} hashes`);
}

// ---- the signaling server and the page's files ----
const sig = spawn(python, [path.join(ROOT, 'port/tools/signal_server.py'), '--port', '0'], { stdio: ['ignore', 'pipe', 'inherit'] });
const sigPort = await new Promise<number>((ok, no) => {
  sig.stdout.once('data', (d) => ok(+(String(d).trim().split(/\s+/).pop() ?? '')));
  sig.once('exit', () => no(new Error('the signaling server stopped')));
});
const server = `ws://127.0.0.1:${sigPort}`;
let room = 'webnet' + process.pid;   // (--lobby, --ui: the code the first page's New room makes)
const types: Record<string, string | undefined> = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm' };
const srv = http.createServer((q, r) => {
  const u = new URL(q.url || '/', 'http://x');
  const f = u.pathname === '/rom.z64' ? rom : path.join(webDir, path.normalize(u.pathname));
  fs.readFile(f, (e, d) => {
    if (e) { r.writeHead(404); r.end(); return; }
    r.writeHead(200, { 'Content-Type': types[path.extname(f)] || 'application/octet-stream', 'Cache-Control': 'no-store' });
    r.end(d);
  });
});
await new Promise<void>((ok) => srv.listen(0, '127.0.0.1', ok));
/* (the port it got: listening on TCP, srv.address() is an AddressInfo) */
const httpPort = (srv.address() as AddressInfo).port;

// each peer's player and SPEC (the same keys as test.py's matches)
const slot = (kind: 'page' | 'native', k: number) => (kind === 'page') === !!opt['page-first'] ? k + 1 : (kind === 'page' ? nNat : nPages) + k + 1;
const common = `players=${players},delay=${opt.delay},loss=${opt.loss},pace=${opt.pace},frames=${opt.frames},seed=${opt.seed},ice=none,wait=120,pads=gen` +
  (opt.rollback !== undefined ? `,rollback=${opt.rollback}` : '') + (opt.lag !== undefined ? `,lag=${opt.lag}` : '');

// ---- the native peers (in the room before the pages with --natives-first: then
// they make the offers to the pages, else the pages to them) ----
/* a native peer: its process, its stderr so far, its exit code once it has */
interface Native {
  k: number;
  hashes: string;
  err: string;
  proc: ChildProcessByStdio<null, null, Readable>;
  done?: Promise<void>;
  code?: number | null;
}
const nats: Native[] = [];
function startNatives() {
  for (let k = 0; k < nNat + (form ? +opt.watchers : 0); k++) {
    const save = path.join(tmp, 'save' + k);
    fs.mkdirSync(save);
    const hashes = path.join(tmp, `nat${k}.txt`);
    // (--lobby, --ui: the lobby gives the players, the host page the delay)
    const spec = form ? `room=${room},server=${server},ice=none,wait=120,frames=${opt.frames},pads=gen,pace=${opt.pace},` +
        `seed=${opt.seed},loss=${opt.loss},hashes=${hashes},name=native ${k + 1}` + (k >= nNat ? ',watch=1' : '') +
        (opt.die && k === nNat - 1 ? `,die=${opt.die}` : '')
      : `room=${room},server=${server},player=${slot('native', k)},hashes=${hashes},${common}`;
    const n: Native = { k, hashes, err: '', proc: spawn('nice', ['-n', '10', exe, '--headless', '--save-dir', save, '--input', script, '--netplay', spec, rom],
      { stdio: ['ignore', 'ignore', 'pipe'] }) };
    n.proc.stderr.on('data', (d) => { n.err += d; });
    n.done = new Promise<void>((ok) => n.proc.on('exit', (c) => { n.code = c; ok(); }));
    nats.push(n);
  }
}
if (opt['natives-first']) { startNatives(); await new Promise((ok) => setTimeout(ok, 1500)); }

// ---- the pages ----
const browser = await pw.chromium.launch({ executablePath: chromium, headless: true,
  args: (opt.gpu ? ['--use-angle=vulkan', '--enable-gpu', '--ignore-gpu-blocklist', '--enable-features=Vulkan']
    : ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader'])
    .concat(['--mute-audio', '--autoplay-policy=no-user-gesture-required']) });
/* a page: its console's log, its netplay lines, the one that ended it */
interface PagePeer {
  page: Page;
  k: number;
  player: number;
  log: fs.WriteStream;
  end: string | null;
  lines: string[];
}
const pages: PagePeer[] = [];
for (let k = 0; k < nPages + (form ? +(opt['page-watchers'] || 0) : 0); k++) {
  const ctx = await browser.newContext({ viewport: { width: 960, height: 760 } });
  const page = await ctx.newPage();
  const p: PagePeer = { page, k, player: slot('page', k), log: fs.createWriteStream(`${opt.out}.page${k}.log`), end: null, lines: [] };
  page.on('console', (m) => {
    const s = m.text();
    p.log.write(s + '\n');
    if (/^netplay:/.test(s)) {
      p.lines.push(s);
      if (/^netplay: (ok|FAIL|a player left|no match)/.test(s)) p.end = s;
    }
    if (/^(fuse64|netplay):/.test(s) && !/^netplay: (waiting|connected)/.test(s)) console.log(`[${secs()}] page ${k + 1}: ${s}`);
  });
  page.on('pageerror', (e) => { p.log.write('pageerror: ' + e.message + '\n'); console.log(`page ${k + 1}: ${e.message}`); });
  const args = opt.lobby ? '--input /in.txt' : opt.ui ? '' :
    `--input /in.txt --netplay room=${room},server=${server},player=${p.player},draw=${draw},hashes=/hashes.txt,${common}`;
  const np = opt.lobby ? `delay=${opt.delay},loss=${opt.loss},pace=${opt.pace},frames=${opt.frames},seed=${opt.seed},` +
    `ice=none,wait=120,pads=gen,draw=${draw},hashes=/hashes.txt` : '';
  await page.goto(`http://127.0.0.1:${httpPort}/fuse64.html?rom=/rom.z64` + (args ? '&args=' + encodeURIComponent(args) : '') +
    (np ? '&np=' + encodeURIComponent(np) : ''));
  await page.waitForSelector('#play:not([hidden])', { timeout: 60000 });
  await page.evaluate((t) => FS.writeFile('/in.txt', t), fs.readFileSync(script, 'utf8'));
  if (form) {
    await page.click('#online summary');
    if (k === 0) {
      await page.click('#np-new');
      room = await page.inputValue('#np-room');
      console.log(`[${secs()}] page 1 made room ${room}`);
    } else await page.fill('#np-room', room);
    await page.fill('#np-server', server);
    await page.fill('#np-name', `page ${k + 1}`);
    await page.click(k === 0 ? '#np-host' : k >= nPages ? '#np-watch' : '#np-join');
    await page.waitForSelector('#np-table tr', { timeout: 60000 });
    if (k < nPages) await page.check('#np-ready');
  } else await page.click('#play');
  pages.push(p);
}
if (form) {
  // (the natives join the room the page made; the host page starts once every player is in, ready)
  startNatives();
  const host = pages[0].page;
  const deadline0 = Date.now() + 60000;
  while (Date.now() < deadline0) {
    const n = await host.evaluate(() => [...document.querySelectorAll('#np-table tr')]
      .filter((tr) => /^Player/.test(tr.firstChild?.textContent ?? '') && /^ready/.test(tr.lastChild?.textContent ?? '')).length);
    if (n >= players && await host.isEnabled('#np-start')) break;
    await new Promise((ok) => setTimeout(ok, 100));
  }
  console.log(`[${secs()}] the lobby: ` + await host.evaluate(() => [...document.querySelectorAll('#np-table tr')]
    .map((tr) => [...tr.children].map((td) => td.textContent).join(' ')).join(' | ')));
  await host.screenshot({ path: `${opt.out}.lobby.png` });
  await host.click('#np-start');
}
if (!opt['natives-first'] && !form) startNatives();

// ---- the end: every peer's, or the time out ----
const deadline = Date.now() + +opt.timeout * 1000;
while (Date.now() < deadline && !(nats.every((n) => n.code !== undefined) && (uiOnly || pages.every((p) => p.end))))
  await new Promise((ok) => setTimeout(ok, 200));
const took = (Date.now() - t0) / 1000;
for (const n of nats) {
  if (n.code === undefined) { n.proc.kill(); fail(`native ${n.k + 1}: timed out`); }
  const ls = n.err.split('\n').filter((l) => l.startsWith('netplay:'));
  console.log(`native ${n.k + 1}: exit ${n.code}; ${ls.filter((l) => /frames in|rollback |^netplay: (ok|FAIL|a player|no match)/.test(l)).join(' | ')}`);
}
for (const p of pages) {
  if (uiOnly) {
    // (still playing, the CPU for the natives: begun, and nothing failed)
    if (!p.lines.some((l) => /the match begins/.test(l))) fail(`page ${p.k + 1}: the match didn't begin`);
    const bad = p.lines.find((l) => /FAIL|DESYNC|no match/.test(l));
    if (bad) fail(`page ${p.k + 1}: ${bad}`);
  } else if (!p.end) fail(`page ${p.k + 1}: no end (timed out)`);
  console.log(`page ${p.k + 1}: ${p.lines.filter((l) => /frames in|begins|rollback |the CPU's/.test(l)).join(' | ')} | ${p.end ?? '(still playing)'}`);
}

// ---- the hashes ----
const got: [string, string[]][] = [];
for (const n of nats.filter((n) => !(opt.die && n.k === nNat - 1))) got.push([`native ${n.k + 1}`, fs.existsSync(n.hashes) ? lines(fs.readFileSync(n.hashes, 'utf8')) : []]);
if (!uiOnly)
  for (const p of pages)
    got.push([`page ${p.k + 1}`, lines(await p.page.evaluate(() => { try { return FS.readFile('/hashes.txt', { encoding: 'utf8' }); } catch (e) { return ''; } }))]);
if (opt.die && ref) { console.log('--die: the hashes compared between the peers, not with --ref'); ref = null; }
if (opt.die) {
  const took = nats.filter((n) => n.k !== nNat - 1).map((n): [string, string] => [`native ${n.k + 1}`, n.err])
    .concat(pages.map((p): [string, string] => [`page ${p.k + 1}`, p.lines.join('\n')]));
  for (const [who, text] of took) {
    const l = text.split('\n').find((x) => /the CPU's from frame/.test(x));
    if (!/is the CPU's now/.test(text)) fail(`${who}: the player who left wasn't handed to the CPU`);
    else console.log(`${who}: ${l}`);
  }
}
const want = ref || got[0][1];
for (const [who, h] of got) {
  const n = Math.max(h.length, want.length);
  const bad = [...Array(n).keys()].find((i) => h[i] !== want[i]);
  if (bad !== undefined || !h.length) fail(`${who}: line ${bad} differs (${h[bad ?? -1]}, wanted ${want[bad ?? -1]}; ${h.length} lines, ${want.length} wanted)`);
  else console.log(`${who}: ${h.length} hashes, every one ${ref ? "the loopback harness's" : 'the same as ' + got[0][0] + "'s"}`);
}
if (nats.some((n) => n.code !== (opt.die && n.k === nNat - 1 ? 9 : 0)) || (!uiOnly && pages.some((p) => !/^netplay: ok/.test(p.end || '')))) fail('a peer did not end with "ok"');
console.log(`${failed ? 'FAIL' : 'ok'}: ${players} players (${nPages} page${nPages > 1 ? 's' : ''}, ${nNat} native), ${opt.frames} frames, ${took.toFixed(1)} s`);
await browser.close();
srv.close();
sig.kill();
for (const p of pages) p.log.end();
fs.rmSync(tmp, { recursive: true, force: true });
process.exit(failed ? 1 : 0);
