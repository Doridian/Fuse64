// The host's other calls into the page or node (port/host: gfx.c, main.c,
// netlobby.c, saves.c call these, and say what for).  An emcc --js-library,
// compiled by tsc in the build (port/CMakeLists.txt) and linked into every
// WebAssembly build: emcc takes only the functions the C calls, so the
// page's never reach node's build and node's never reach the page.  A
// classic script (no import or export), and emcc copies each function's
// source into its output, so everything a function uses is a global of the
// runtime's (../../net/web/emscripten_library.d.ts, ./host_web.d.ts).  (No
// triple braces anywhere in this file, comments too: emcc expands them as
// macros in the output.)

addToLibrary({
  // (gfx.c's host_gfx_webgl) what draws the page's WebGL 2, asked of a
  // canvas of its own: 0 no WebGL 2, 1 the CPU, 2 a GPU
  host_webgl_kind: function () {
    const g = document.createElement('canvas').getContext('webgl2');
    if (!g)
      return 0;
    const e = g.getExtension('WEBGL_debug_renderer_info');
    const r = String(g.getParameter(e ? e.UNMASKED_RENDERER_WEBGL : g.RENDERER));
    const l = g.getExtension('WEBGL_lose_context');
    if (l)
      l.loseContext();
    console.log('gfx: WebGL 2: ' + r);
    return /swiftshader|llvmpipe|softpipe|software/i.test(r) ? 1 : 2;
  },

  // (main.c) the next animation frame, or a timer if none comes (a hidden
  // page has none); asynchronous: the program sleeps (Asyncify) until then
  wait_display__async: 'auto',
  wait_display: async function () {
    return new Promise<void>(function (resolve) {
      let done = false;
      function fin() { if (!done) { done = true; resolve(); } }
      requestAnimationFrame(fin);
      setTimeout(fin, 50);
    });
  },

  // (main.c) the page's turn for a match: a timer for MS, or with none to
  // wait, or on a hidden page, the next task (a MessageChannel's message);
  // asynchronous, as wait_display
  page_wait__async: 'auto',
  page_wait: async function (ms: number) {
    return new Promise<void>(function (resolve) {
      if (ms >= 1 && !document.hidden) {
        setTimeout(resolve, ms);
        return;
      }
      const c = new MessageChannel();
      c.port1.onmessage = function () { resolve(); };
      c.port2.postMessage(0);
    });
  },

  // (main.c, node's build) the process ended with STATUS, now
  host_node_exit: function (status: number) {
    process.exit(status);
  },

  // (netlobby.c) the lobby's roster, as JSON, to the page's form
  lobby_page__deps: ['$UTF8ToString'],
  lobby_page: function (json: number) {
    if (Module.netplayLobby)
      Module.netplayLobby(JSON.parse(UTF8ToString(json)) as LobbyRoster);
  },

  // (saves.c) the save written: the page keeps it in IndexedDB
  host_page_save: function () {
    if (Module.syncSave) Module.syncSave();
  },
});
