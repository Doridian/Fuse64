// The page's script (port/web/shell.html, after DozerEncore's: NOTICES.md;
// docs/PORT.md, "The page"):
// compiled by tsc and put into the page in the build (port/CMakeLists.txt,
// port/web/inline_script.cmake), before the runtime's script tag.  It is a
// classic script, not a module, and its top level stays `var` and
// `function`: the runtime's script, after it, takes up the global Module it
// defines (`var Module = typeof Module != 'undefined' ? Module : {}`), and a
// global `let` of the same name as one of its `var`s would stop it.
//
// emcc minifies the page, the script's lines joined into one, so a `//`
// comment would swallow the code after it: tsc leaves the comments out of
// the page's copy (removeComments, web/tsconfig.json).  And no triple
// braces here, comments too: emcc's are the page's placeholders.

/* an element of shell.html, which must be there, of the kind it is */
function byId<T extends HTMLElement>(id: string, kind: { new (): T; prototype: T }): T {
  var e = document.getElementById(id);
  if (!(e instanceof kind)) throw new Error('fuse64: no ' + kind.name + ' #' + id + ' in the page');
  return e;
}
function el(id: string): HTMLElement {
  return byId(id, HTMLElement);
}

var statusEl = el('status');
/* (not "status": that is window.status, the browser's, which a global function of
   that name replaced) */
function showStatus(s: string): void { statusEl.textContent = s; }
var ROM = '/save/rom.z64', PACK = '/save/pack.zip';
var ready = false, started = false, syncTimer = 0;
/* (the runtime fills in the rest of this object: FuseModule's other fields) */
var Module = {
  canvas: byId('canvas', HTMLCanvasElement),
  print: function (s: string) { console.log(s); },
  printErr: function (s: string) {
    console.warn(s);
    if (/^netplay: lobby /.test(s)) return;
    if (/^(fuse64|netplay):/.test(s)) showStatus(s);
    if (/^netplay: (the match is starting|the match has begun|the lobby's host left|no match)/.test(s))
      el('np-lobby').hidden = true;
  },
  /* the lobby's roster (port/host/netlobby.c): who is in, each one's slot, ready, the host */
  netplayLobby: function (r: LobbyRoster) { npLobby(r); },
  setStatus: function (s: string) { if (!started && s) showStatus(s); },
  /* the environment from the address too (read at startup): ?env=A=1,B=2 */
  preRun: [function () {
    var e = new URLSearchParams(location.search).get('env');
    if (e) e.split(',').forEach(function (kv) {
      var i = kv.indexOf('=');
      if (i > 0) Module.ENV[kv.slice(0, i)] = kv.slice(i + 1);
    });
  }],
  onRuntimeInitialized: function () {
    FS.mkdir('/save');
    FS.mount(Module.IDBFS || IDBFS, {}, '/save');
    FS.syncfs(true, function (err) {
      if (err) console.warn('IndexedDB:', err);
      ready = true;
      /* ?rom=URL or ?pack=URL: the ROM or a resource pack from there (your
         own copy, on your own server) */
      var q = new URLSearchParams(location.search);
      var url = q.get('pack') || q.get('rom');
      if (url) {
        showStatus('Fetching ' + url + '...');
        fetch(url).then(function (r) {
          if (!r.ok) throw new Error(r.status + ' ' + r.statusText);
          return r.arrayBuffer();
        }).then(function (buf) {
          keep(new Uint8Array(buf));
          FS.syncfs(false, function () { haveRom(); });
        }).catch(function (e: unknown) { showStatus('Fetching ' + url + ': ' + errorMessage(e)); });
        return;
      }
      haveRom();
    });
  },
  /* the game wrote its EEPROM (port/host/saves.c): to IndexedDB, once the burst is over */
  syncSave: function () {
    clearTimeout(syncTimer);
    syncTimer = setTimeout(function () {
      FS.syncfs(false, function (err) { if (err) console.warn('saving:', err); });
    }, 500);
  },
} satisfies FusePage as FuseModule;
/* (what a rejection or a throw says: an Error's message, else itself) */
function errorMessage(e: unknown): string {
  return e instanceof Error ? e.message : String(e);
}
function exists(p: string): boolean {
  try { return FS.stat(p).size > 0; } catch (e) { return false; }
}
/* a file the player gave: a pack (a zip: "PK") or the ROM */
function keep(bytes: Uint8Array): void {
  var zip = bytes.length > 4 && bytes[0] === 0x50 && bytes[1] === 0x4B;
  FS.writeFile(zip ? PACK : ROM, bytes);
  if (zip) byId('usepack', HTMLInputElement).checked = true;
}
function haveRom(): void {
  var rom = exists(ROM), pack = exists(PACK);
  el('play').hidden = !(rom || pack);
  el('forget').hidden = !rom;
  el('packrow').hidden = !pack;
  el('online').hidden = !(rom || pack);
  showStatus(pack ? (rom ? 'The ROM and a resource pack are ready.' : 'The resource pack is ready.')
         : rom ? 'The ROM is ready.'
         : 'Choose your Bomberman 64 ROM, or a resource pack made from it (it stays in this browser).');
}
el('forget').onclick = function () {
  try { FS.unlink(ROM); } catch (e) {}
  FS.syncfs(false, function () { haveRom(); });
};
el('forgetpack').onclick = function () {
  try { FS.unlink(PACK); } catch (e) {}
  FS.syncfs(false, function () { haveRom(); });
};
function start(extra?: string[]): void {
  if (started || !ready) return;
  started = true;
  el('start').hidden = true;
  var args = ['--save-dir', '/save'].concat(extra || []);
  /* more from the address: ?args=-v */
  var more = new URLSearchParams(location.search).get('args');
  if (more) args = args.concat(more.split(' ').filter(Boolean));
  var pack = exists(PACK) && (byId('usepack', HTMLInputElement).checked || !exists(ROM));
  args.push(pack ? PACK : ROM);
  showStatus('Running' + (pack ? ' the resource pack' : '') + '. Click the picture for the keyboard.');
  el('full').hidden = !document.fullscreenEnabled;
  el('reset').hidden = false;
  Module.canvas.focus();
  Module.callMain(args);
}
el('play').onclick = function () { start(); };
/* the online match (port/host/netmatch.c, netlobby.c): --netplay room=CODE,server=URL and
   host=1 (Host: it starts the match), watch=1 (Watch), the lobby then; the fields from the
   address (?room=&server=: a link to give the others) or as they were last time */
var np = { room: byId('np-room', HTMLInputElement), server: byId('np-server', HTMLInputElement),
           name: byId('np-name', HTMLInputElement), link: el('np-link') };
/* (what the form keeps in localStorage) */
interface NpKept { room?: string; server?: string; name?: string }
(function () {
  var q = new URLSearchParams(location.search), kept: NpKept = {};
  try { kept = JSON.parse(localStorage.getItem('fuse64-netplay') || '{}'); } catch (e) {}
  np.room.value = q.get('room') || kept.room || '';
  np.server.value = q.get('server') || kept.server || 'wss://netplay.doridian.net/fuse64';
  np.name.value = kept.name || '';
  if (q.get('room')) byId('online', HTMLDetailsElement).open = true;
})();
function npLink(): void {
  var u = new URL(location.href);
  (['room', 'server'] as const).forEach(function (k) { u.searchParams.set(k, np[k].value.trim()); });
  u.searchParams.delete('players');
  np.link.textContent = np.room.value.trim() ? 'The others open: ' + u.href : '';
}
['input', 'change'].forEach(function (e) {
  np.room.addEventListener(e, npLink); np.server.addEventListener(e, npLink);
});
/* a room's code: 5 of 32 letters and digits, none to mistake for another (as room=new's) */
el('np-new').onclick = function () {
  var a = new Uint8Array(5);
  crypto.getRandomValues(a);
  np.room.value = Array.from(a, function (b) { return 'ABCDEFGHJKLMNPQRSTUVWXYZ23456789'[b % 32]; }).join('');
  npLink();
};
type NpRole = 'host' | 'join' | 'watch';
function npGo(role: NpRole): void {
  var room = np.room.value.trim(), server = np.server.value.trim();
  if (!/^[A-Za-z0-9_-]{1,64}$/.test(room)) return showStatus('The room code: letters, digits, - and _ (New room makes one).');
  if (!/^wss?:\/\/[^\s,]+$/.test(server)) return showStatus('The signaling server: a ws:// or wss:// address.');
  if (location.protocol === 'https:' && /^ws:/.test(server) && !/^ws:\/\/(localhost|127\.0\.0\.1)[:/]/.test(server))
    return showStatus('This page is https: the signaling server must be wss://.');
  /* (the name: letters, digits, space, - _ and ., as netlobby.c shows them) */
  var name = np.name.value.replace(/[^A-Za-z0-9 _.-]/g, '').trim().slice(0, 16);
  np.room.value = room;
  np.name.value = name;
  try { localStorage.setItem('fuse64-netplay', JSON.stringify({ room: room, server: server, name: name } satisfies NpKept)); } catch (e) {}
  showStatus('Room ' + room + ': ' + (role === 'host' ? 'hosting' : role === 'watch' ? 'joining to watch' : 'joining') + '...');
  el('np-code').textContent = room;
  byId('np-slot', HTMLSelectElement).value = role === 'watch' ? '253' : '255';
  el('np-lobby').hidden = false;
  /* (?np=KEY=V,...: more of the SPEC's keys, a check's: hashes=, pads=gen, frames=) */
  var more = new URLSearchParams(location.search).get('np');
  start(['--netplay', 'room=' + room + ',server=' + server + ',ready=0' +
         (role === 'host' ? ',host=1' : role === 'watch' ? ',watch=1' : '') + (name ? ',name=' + name : '') +
         (more ? ',' + more : '')]);
}
el('np-host').onclick = function () { npGo('host'); };
el('np-join').onclick = function () { npGo('join'); };
el('np-watch').onclick = function () { npGo('watch'); };
byId('np-slot', HTMLSelectElement).onchange = function () { Module._fuse64_lobby(0, +byId('np-slot', HTMLSelectElement).value); };
byId('np-ready', HTMLInputElement).onchange = function () { Module._fuse64_lobby(1, byId('np-ready', HTMLInputElement).checked ? 1 : 0); };
el('np-start').onclick = function () { Module._fuse64_lobby(2, 0); };
function npLobby(r: LobbyRoster): void {
  var t = byId('np-table', HTMLTableElement);
  t.textContent = '';
  r.entries.forEach(function (e) {
    var tr = document.createElement('tr');
    if (e.self) tr.className = 'you';
    [e.slot ? 'Player ' + e.slot : e.watch ? 'Watching' : 'Waiting for a slot',
     (e.name || e.id) + (e.self ? ' (you)' : '') + (e.host ? ' (host)' : ''),
     e.slot ? (e.ready ? 'ready' : 'not ready') : ''].forEach(function (c) {
      var td = document.createElement('td');
      td.textContent = c;
      tr.appendChild(td);
    });
    t.appendChild(tr);
  });
  var players = r.entries.filter(function (e) { return e.slot; }).length;
  el('np-who').textContent = players + ' player' + (players === 1 ? '' : 's') +
    (r.host ? ', you are the host' : '') + (r.host && !r.canStart ? ' (Start once every player is ready)' : '');
  var b = byId('np-start', HTMLButtonElement);
  b.hidden = !r.host;
  b.disabled = !r.canStart;
}
byId('rom', HTMLInputElement).onchange = function () {
  var files = byId('rom', HTMLInputElement).files;
  var f = files && files[0];
  if (!f || !ready) return;
  showStatus('Reading ' + f.name + '...');
  f.arrayBuffer().then(function (buf) {
    keep(new Uint8Array(buf));
    FS.syncfs(false, function () { start(); });
  });
};
Module.canvas.addEventListener('click', function () { Module.canvas.focus(); });
/* the browser may start the sound suspended, or suspend it later: any
   input is a chance to resume it (port/host/audio.c's AudioWorklet's, or SDL's) */
function resumeAudio(): void {
  var ac = Module.audioContext || (Module.SDL2 && Module.SDL2.audioContext);
  if (ac && ac.state !== 'running' && ac.state !== 'closed') ac.resume();
}
['keydown', 'pointerdown', 'touchstart'].forEach(function (e) { addEventListener(e, resumeAudio, true); });
/* the console's reset button (port/host/main.c, docs/PORT.md "The reset button") */
el('reset').onclick = function () {
  Module._host_reset_button();
  Module.canvas.focus();
};
el('full').onclick = function () {
  el('stage').requestFullscreen().then(function () {
    Module.canvas.focus();
  }).catch(function (e: unknown) { showStatus('Full screen: ' + errorMessage(e)); });
};
