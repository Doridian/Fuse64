#!/usr/bin/env node
// The page's resource pack in headless Chromium (docs/PORT.md, "Resource
// packs"): port/web/shell.html's picker, ?pack=URL and the pack kept in
// IndexedDB.  After port/tools/web_audio.mts.
//
//   node port/tools/web_pack.mts BUILD_DIR PACK ROM
//
// Serves BUILD_DIR (a -DPORT_WASM_TARGET=web build), PACK (make_pack.py's,
// of the build's version) and ROM on a free local port, and in one browser
// profile (one IndexedDB):
//   1. ?pack=URL: the pack fetched and kept, Play runs it (-v: the image the
//      ROM's, byte for byte), the game reaches its retraces;
//   2. the page again, nothing in the address: the pack still there, Play
//      runs it;
//   3. Forget the pack, then the file picker given the pack: it runs it;
//   4. ?rom=URL beside the kept pack: both there; with "play the resource
//      pack" unticked Play runs the ROM, ticked the pack.
// Each run is the game's own: its log has the pack's line (or not) and the
// game's first retraces.  Exit 0 if every step passed.
//
// Environment: PLAYWRIGHT_CORE (a node_modules directory holding
// playwright-core, if node can't find it), CHROMIUM (default the one on PATH).
import { createRequire } from 'module';
import http from 'http';
import type { AddressInfo } from 'net';
import fs from 'fs';
import path from 'path';
import os from 'os';
import { execSync } from 'child_process';
import type { Page } from 'playwright-core';

const [dir, packFile, romFile] = process.argv.slice(2);
if (!romFile) {
  console.error('usage: web_pack.mts BUILD_DIR PACK ROM (see the top of this file)');
  process.exit(2);
}
const require = createRequire(process.env.PLAYWRIGHT_CORE ? path.resolve(process.env.PLAYWRIGHT_CORE) + '/' : import.meta.url);
const pw: typeof import('playwright-core') = require('playwright-core');
const chromium = process.env.CHROMIUM || execSync('readlink -f "$(command -v chromium)"').toString().trim();

const types: Record<string, string | undefined> = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm' };
const srv = http.createServer((q, r) => {
  const u = new URL(q.url || '/', 'http://x');
  const f = u.pathname === '/pack.zip' ? packFile : u.pathname === '/rom.z64' ? romFile
    : path.join(dir, path.normalize(u.pathname));
  fs.readFile(f, (e, d) => {
    if (e) { r.writeHead(404); r.end(); return; }
    r.writeHead(200, { 'Content-Type': types[path.extname(f)] || 'application/octet-stream', 'Cache-Control': 'no-store' });
    r.end(d);
  });
});
await new Promise<void>((ok) => srv.listen(0, '127.0.0.1', ok));
/* (the port it got: listening on TCP, srv.address() is an AddressInfo) */
const srvPort = (srv.address() as AddressInfo).port;
const base = 'http://127.0.0.1:' + srvPort + '/fuse64.html';

// one profile for every step: the IndexedDB the page keeps the pack in
const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'web_pack-'));
const ctx = await pw.chromium.launchPersistentContext(profile, {
  executablePath: chromium, headless: true, args: ['--mute-audio'], viewport: { width: 960, height: 760 } });

let failed = 0;
function check(ok: boolean, what: string): void {
  console.log((ok ? 'ok: ' : 'FAILED: ') + what);
  if (!ok) failed++;
}

async function open(query: string): Promise<{ page: Page; log: string[] }> {
  const page = await ctx.newPage();
  const log: string[] = [];
  page.on('console', m => log.push(m.text()));
  page.on('pageerror', e => log.push('pageerror: ' + e.message));
  await page.goto(base + query);
  return { page, log };
}
const status = (page: Page) => page.$eval('#status', e => e.textContent);
async function waitStatus(page: Page, re: RegExp, ms = 60000): Promise<void> {
  await page.waitForFunction(s => new RegExp(s).test(document.getElementById('status')?.textContent ?? ''),
                             re.source, { timeout: ms });
}
// the game running: -v's retraces in its log (host_log's "N retraces" at
// the overlay loads; the first overlay is loaded at retrace 0)
async function waitRun(log: string[], ms = 60000): Promise<boolean> {
  const t = Date.now();
  while (Date.now() - t < ms) {
    if (log.some(s => /^fatal|pageerror/.test(s))) return false;
    if (log.some(s => /overlay ovl_/.test(s))) return true;
    await new Promise(ok => setTimeout(ok, 200));
  }
  return false;
}
const packLine = (log: string[]) => log.find(s => /^pack \/save\/pack\.zip: the image is the ROM's, byte for byte/.test(s));
const hidden = (page: Page, id: string) => page.$eval('#' + id, (e: HTMLElement) => e.hidden !== false);   // (true, or "until-found")

try {
  // 1. ?pack=URL
  let { page, log } = await open('?pack=/pack.zip&args=-v');
  await waitStatus(page, /resource pack is ready/);
  check(!(await hidden(page, 'play')) && !(await hidden(page, 'packrow')) && await hidden(page, 'forget'),
        '?pack=: Play and the pack\'s row shown, no ROM to forget: ' + await status(page));
  await page.click('#play');
  check(await waitRun(log) && !!packLine(log), '?pack=: the game runs from the pack: ' + (packLine(log) || log.slice(-3).join(' | ')));
  await page.close();

  // 2. kept in IndexedDB
  ({ page, log } = await open('?args=-v'));
  await waitStatus(page, /resource pack is ready/);
  check(true, 'again: the pack kept: ' + await status(page));
  await page.click('#play');
  check(await waitRun(log) && !!packLine(log), 'again: the game runs from the kept pack');
  await page.close();

  // 3. Forget the pack; the file picker
  ({ page, log } = await open('?args=-v'));
  await waitStatus(page, /resource pack is ready/);
  await page.click('#forgetpack');
  await waitStatus(page, /^Choose your/);
  check(await hidden(page, 'play') && await hidden(page, 'packrow'), 'forgotten: nothing to play: ' + await status(page));
  await page.setInputFiles('#rom', packFile);
  check(await waitRun(log) && !!packLine(log), 'the picker: the game runs from the pack picked');
  await page.close();

  // 4. a ROM beside the pack
  ({ page, log } = await open('?rom=/rom.z64&args=-v'));
  await waitStatus(page, /ROM and a resource pack are ready/);
  check(!(await hidden(page, 'forget')) && !(await hidden(page, 'packrow')), 'both: ' + await status(page));
  await page.uncheck('#usepack');
  await page.click('#play');
  check(await waitRun(log) && !packLine(log) && !log.some(s => /^pack /.test(s)), 'both, the box unticked: the ROM runs');
  await page.close();
  ({ page, log } = await open('?args=-v'));
  await waitStatus(page, /ROM and a resource pack are ready/);
  await page.click('#play');
  check(await waitRun(log) && !!packLine(log), 'both, ticked: the pack runs');
  await page.close();
} catch (e) {
  console.log('FAILED: ' + (e instanceof Error ? e.message : e));
  failed++;
}
await ctx.close();
srv.close();
fs.rmSync(profile, { recursive: true, force: true });
console.log(failed ? failed + ' failed' : 'all passed');
process.exit(failed ? 1 : 0);
