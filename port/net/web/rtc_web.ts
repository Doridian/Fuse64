// libdatachannel's C API (port/net/web/rtc/rtc.h) over the browser's
// RTCPeerConnection, RTCDataChannel and WebSocket, for port/net/rtc.c on the
// page (docs/NETPLAY.md, "Transport"; emcc --js-library, compiled by tsc in
// the build: port/CMakeLists.txt).  After datachannel-wasm's binding (the
// same author's as libdatachannel's).
//
// Every peer connection, data channel and websocket is an id, as in
// libdatachannel.  The browser's events don't call into the program: each
// is kept as a closure and run by rtc_web_pump(), which rtc.c's nt_poll calls
// on the game's thread, so a callback never runs inside an Asyncify sleep.
// libdatachannel negotiates by itself (a data channel made makes the offer,
// an offer set makes the answer), and so does this.
//
// A library is a classic script (no import or export), and emcc copies each
// function's source into its output, so everything a function uses is a
// global of the runtime's (emscripten_library.d.ts) or RTCW's.  The C
// function pointers are called through the runtime's dynCall (the public
// form of emcc's makeDynCall macro, which tsc can't keep), each with the
// signature and arguments rtc.h gives it (wasm32: every argument an i32).
// (No triple braces anywhere in this file, comments too: emcc expands them
// as macros in the output.)

/* the events kept for the pump: [id, the callback's name, its arguments] */
type RtcwEvent =
  | [0, 'log', [number, string]]
  | [number, 'open' | 'closed', []]
  | [number, 'error', [string]]
  | [number, 'message', [string | ArrayBuffer]]
  | [number, 'desc' | 'cand', [string, string]]
  | [number, 'state' | 'dc', [number]];
type RtcwCallback = Exclude<RtcwEvent[1], 'log'>;

interface RtcwCommon {
  id: number;
  ptr: number;                                          // rtcSetUserPointer's
  cb: Partial<Record<RtcwCallback, number>>;            // the C callbacks (function pointers)
}
interface RtcwPc extends RtcwCommon {
  kind: 'pc';
  h: RTCPeerConnection;
  chain: Promise<void>;                                 // its descriptions and candidates, in order
  offering: boolean;
  describe(): void;
  fail(what: string): (e: unknown) => void;
}
interface RtcwDc extends RtcwCommon {
  kind: 'dc';
  h: RTCDataChannel;
  pc: number;
}
interface RtcwWs extends RtcwCommon {
  kind: 'ws';
  h: WebSocket;
}
type RtcwObj = RtcwPc | RtcwDc | RtcwWs;
/* (an object as made, before add() gives it its id, pointer and callbacks) */
type RtcwNew<T extends RtcwObj> = Omit<T, keyof RtcwCommon>;

interface Rtcw {
  objs: Record<number, RtcwObj | undefined>;
  next: number;
  queue: RtcwEvent[];
  level: number;
  logCb: number;
  add<T extends RtcwObj>(o: RtcwNew<T>): number;
  post(...ev: RtcwEvent): void;
  log(level: number, msg: string): void;
  msg(e: unknown): unknown;
  iceServers(text: string): RTCIceServer[];
  dc(pcId: number, ch: RTCDataChannel): number;
  close(o: RtcwObj): void;
}
declare const RTCW: Rtcw;

addToLibrary({
  $RTCW: {
    objs: {},
    next: 1,
    queue: [],
    level: 0,
    logCb: 0,
    add<T extends RtcwObj>(n: RtcwNew<T>) {
      const id = RTCW.next++;
      const o = Object.assign(n, { id, ptr: 0, cb: {} });
      RTCW.objs[id] = o as RtcwObj;   // (RtcwNew<T> & RtcwCommon is T, which tsc can't see through Omit)
      return id;
    },
    // a callback of the object's to call at the next pump, with these arguments
    // (strings and byte arrays are copied into the program's memory then)
    post(...ev: RtcwEvent) {
      RTCW.queue.push(ev);
    },
    log(level: number, msg: string) {
      if (level <= RTCW.level && RTCW.logCb) RTCW.queue.push([0, 'log', [level, msg]]);
    },
    // what an exception or a rejection says (`e && e.message`)
    msg(e: unknown) {
      return !e ? e : typeof e === 'object' && 'message' in e ? e.message : undefined;
    },
    iceServers(text: string) {
      // "stun:HOST:PORT", "turn:USER:PASS@HOST:PORT" (libdatachannel's) as the browser's
      return text.split('\n').filter(Boolean).map((s): RTCIceServer => {
        const m = /^(turns?):([^:@]*):([^@]*)@(.*)$/.exec(s);
        return m ? { urls: m[1] + ':' + m[4], username: decodeURIComponent(m[2]), credential: decodeURIComponent(m[3]) }
          : { urls: s };
      });
    },
    dc(pcId: number, ch: RTCDataChannel) {
      const id = RTCW.add<RtcwDc>({ kind: 'dc', h: ch, pc: pcId });
      ch.binaryType = 'arraybuffer';
      ch.onopen = () => RTCW.post(id, 'open', []);
      ch.onclose = () => RTCW.post(id, 'closed', []);
      ch.onerror = (e) => RTCW.post(id, 'error', [String((e && e.error && e.error.message) || 'error')]);
      ch.onmessage = (e: MessageEvent<string | ArrayBuffer>) => RTCW.post(id, 'message', [e.data]);
      return id;
    },
    close(o: RtcwObj) {
      try {
        if (o.kind === 'ws') { o.h.onopen = o.h.onclose = o.h.onerror = o.h.onmessage = null; o.h.close(); }
        else if (o.kind === 'dc') { o.h.onopen = o.h.onclose = o.h.onerror = o.h.onmessage = null; o.h.close(); }
        else { o.h.onicecandidate = o.h.onconnectionstatechange = o.h.ondatachannel = o.h.onnegotiationneeded = null; o.h.close(); }
      } catch (e) {}
      delete RTCW.objs[o.id];
    },
  } satisfies Rtcw,

  rtc_web_pump__deps: ['$RTCW', '$stringToNewUTF8', '$dynCall', 'malloc', 'free'],
  rtc_web_pump: function () {
    const q = RTCW.queue;
    RTCW.queue = [];
    for (const ev of q) {
      const id = ev[0];
      if (ev[1] === 'log') {
        const s = stringToNewUTF8(ev[2][1]);
        dynCall('vii', RTCW.logCb, [ev[2][0], s]);    // rtcLogCallbackFunc
        _free(s);
        continue;
      }
      const o = RTCW.objs[id];
      const cb = o && o.cb[ev[1]];
      if (!o || !cb) continue;
      const f = (sig: string, ...args: number[]) => dynCall(sig, cb, args);
      const tmp: number[] = [];
      const str = (s: string) => { const p = stringToNewUTF8(s); tmp.push(p); return p; };
      switch (ev[1]) {
        case 'open':
        case 'closed':
          f('vii', id, o.ptr);                         // rtcOpenCallbackFunc, rtcClosedCallbackFunc
          break;
        case 'error':
          f('viii', id, str(ev[2][0]), o.ptr);          // rtcErrorCallbackFunc
          break;
        case 'message': {
          const data = ev[2][0];
          if (typeof data === 'string') {
            f('viiii', id, str(data), -1, o.ptr);        // rtcMessageCallbackFunc
          } else {
            const b = new Uint8Array(data);
            const p = _malloc(b.length || 1);
            tmp.push(p);
            HEAPU8.set(b, p);
            f('viiii', id, p, b.length, o.ptr);
          }
          break;
        }
        case 'desc':                                    // rtcDescriptionCallbackFunc
          f('viiii', id, str(ev[2][0]), str(ev[2][1]), o.ptr);
          break;
        case 'cand':                                    // rtcCandidateCallbackFunc
          f('viiii', id, str(ev[2][0]), str(ev[2][1]), o.ptr);
          break;
        case 'state':                                   // rtcStateChangeCallbackFunc
          f('viii', id, ev[2][0], o.ptr);
          break;
        case 'dc':                                      // rtcDataChannelCallbackFunc
          if (RTCW.objs[ev[2][0]]) f('viii', id, ev[2][0], o.ptr);
          break;
      }
      tmp.forEach((p) => _free(p));
    }
  },

  rtcInitLogger__deps: ['$RTCW'],
  rtcInitLogger: function (level: number, cb: number) {
    RTCW.level = level;
    RTCW.logCb = cb;
  },

  rtcCleanup__deps: ['$RTCW'],
  rtcCleanup: function () {
    Object.values(RTCW.objs).forEach((o) => { if (o) RTCW.close(o); });
    RTCW.queue = [];
  },

  rtcSetUserPointer__deps: ['$RTCW'],
  rtcSetUserPointer: function (id: number, ptr: number) {
    const o = RTCW.objs[id];
    if (o) o.ptr = ptr;
  },

  rtcw_pc_new__deps: ['$RTCW', '$UTF8ToString'],
  rtcw_pc_new: function (ice: number) {
    if (typeof RTCPeerConnection === 'undefined') {
      RTCW.log(2, 'this browser has no WebRTC (RTCPeerConnection)');
      return -1;
    }
    let pc: RTCPeerConnection;
    try {
      pc = new RTCPeerConnection({ iceServers: RTCW.iceServers(UTF8ToString(ice)) });
    } catch (e) {
      RTCW.log(2, 'RTCPeerConnection: ' + RTCW.msg(e));
      return -1;
    }
    let id = 0;
    const fail = (what: string) => (e: unknown) => RTCW.log(2, 'peer connection ' + id + ': ' + what + ': ' + RTCW.msg(e));
    // the description made here, set, then told (libdatachannel's local description callback)
    const describe = () => {
      const d = pc.localDescription;
      if (d) RTCW.post(id, 'desc', [d.sdp, d.type]);
    };
    const o: RtcwNew<RtcwPc> = { kind: 'pc', h: pc, chain: Promise.resolve(), offering: false, describe, fail };
    id = RTCW.add<RtcwPc>(o);
    pc.onnegotiationneeded = () => {
      // (the offerer's: its data channel made)
      if (o.offering) return;
      o.offering = true;
      o.chain = o.chain.then(() => pc.setLocalDescription()).then(describe).catch(fail('the offer'));
    };
    pc.onicecandidate = (e) => {
      if (e.candidate && e.candidate.candidate)
        RTCW.post(id, 'cand', [e.candidate.candidate, e.candidate.sdpMid == null ? '0' : e.candidate.sdpMid]);
    };
    const states: Record<string, number | undefined> = { new: 0, connecting: 1, connected: 2, disconnected: 3, failed: 4, closed: 5 };
    const state = () => {
      const s = pc.connectionState !== undefined ? pc.connectionState : pc.iceConnectionState;
      const v = states[s];
      if (v !== undefined) RTCW.post(id, 'state', [v]);
    };
    // (Reflect.has, not `in`: the types say every RTCPeerConnection has a
    // connectionState, some older browsers' don't)
    if (Reflect.has(pc, 'connectionState')) pc.onconnectionstatechange = state;
    else pc.oniceconnectionstatechange = state;
    pc.ondatachannel = (e) => {
      const dc = RTCW.dc(id, e.channel);
      RTCW.post(id, 'dc', [dc]);
    };
    return id;
  },

  rtcDeletePeerConnection__deps: ['$RTCW'],
  rtcDeletePeerConnection: function (id: number) {
    const o = RTCW.objs[id];
    if (!o) return -1;
    // (its data channels go with it)
    Object.values(RTCW.objs).forEach((d) => { if (d && d.kind === 'dc' && d.pc === id) RTCW.close(d); });
    RTCW.close(o);
    return 0;
  },

  rtcSetLocalDescriptionCallback__deps: ['$RTCW'],
  rtcSetLocalDescriptionCallback: function (id: number, cb: number) { const o = RTCW.objs[id]; if (!o) return -1; o.cb.desc = cb; return 0; },
  rtcSetLocalCandidateCallback__deps: ['$RTCW'],
  rtcSetLocalCandidateCallback: function (id: number, cb: number) { const o = RTCW.objs[id]; if (!o) return -1; o.cb.cand = cb; return 0; },
  rtcSetStateChangeCallback__deps: ['$RTCW'],
  rtcSetStateChangeCallback: function (id: number, cb: number) { const o = RTCW.objs[id]; if (!o) return -1; o.cb.state = cb; return 0; },
  rtcSetDataChannelCallback__deps: ['$RTCW'],
  rtcSetDataChannelCallback: function (id: number, cb: number) { const o = RTCW.objs[id]; if (!o) return -1; o.cb.dc = cb; return 0; },
  rtcSetOpenCallback__deps: ['$RTCW'],
  rtcSetOpenCallback: function (id: number, cb: number) { const o = RTCW.objs[id]; if (!o) return -1; o.cb.open = cb; return 0; },
  rtcSetClosedCallback__deps: ['$RTCW'],
  rtcSetClosedCallback: function (id: number, cb: number) { const o = RTCW.objs[id]; if (!o) return -1; o.cb.closed = cb; return 0; },
  rtcSetErrorCallback__deps: ['$RTCW'],
  rtcSetErrorCallback: function (id: number, cb: number) { const o = RTCW.objs[id]; if (!o) return -1; o.cb.error = cb; return 0; },
  rtcSetMessageCallback__deps: ['$RTCW'],
  rtcSetMessageCallback: function (id: number, cb: number) { const o = RTCW.objs[id]; if (!o) return -1; o.cb.message = cb; return 0; },

  rtcSetRemoteDescription__deps: ['$RTCW', '$UTF8ToString'],
  rtcSetRemoteDescription: function (id: number, sdp: number, type: number) {
    const o = RTCW.objs[id];
    if (!o || o.kind !== 'pc') return -1;
    const pc = o.h;
    // (the type as the peer sent it: the browser rejects one that isn't an
    // RTCSdpType, and the rejection is reported as the chain's)
    const d: RTCSessionDescriptionInit = { type: UTF8ToString(type) as RTCSdpType, sdp: UTF8ToString(sdp) };
    o.chain = o.chain.then(() => pc.setRemoteDescription(d)).then(() => {
      // (an offer: the answer, as libdatachannel makes it)
      if (d.type === 'offer') return pc.setLocalDescription().then(o.describe);
      return undefined;
    }).catch(o.fail('the remote description'));
    return 0;
  },

  rtcAddRemoteCandidate__deps: ['$RTCW', '$UTF8ToString'],
  rtcAddRemoteCandidate: function (id: number, cand: number, mid: number) {
    const o = RTCW.objs[id];
    if (!o || o.kind !== 'pc') return -1;
    // (libdatachannel takes "a=candidate:..." too; the browser doesn't)
    const c: RTCIceCandidateInit = { candidate: UTF8ToString(cand).replace(/^a=/, ''), sdpMid: UTF8ToString(mid) };
    o.chain = o.chain.then(() => o.h.addIceCandidate(c)).catch(o.fail('a remote candidate'));
    return 0;
  },

  rtcw_dc_new__deps: ['$RTCW', '$UTF8ToString'],
  rtcw_dc_new: function (pc: number, label: number, ordered: number, maxRetransmits: number) {
    const o = RTCW.objs[pc];
    if (!o || o.kind !== 'pc') return -1;
    const init: RTCDataChannelInit = { ordered: !!ordered };
    if (maxRetransmits >= 0) init.maxRetransmits = maxRetransmits;
    try {
      return RTCW.dc(pc, o.h.createDataChannel(UTF8ToString(label), init));
    } catch (e) {
      RTCW.log(2, 'createDataChannel: ' + RTCW.msg(e));
      return -1;
    }
  },

  rtcDeleteDataChannel__deps: ['$RTCW'],
  rtcDeleteDataChannel: function (id: number) {
    const o = RTCW.objs[id];
    if (!o) return -1;
    RTCW.close(o);
    return 0;
  },

  rtcw_ws_new__deps: ['$RTCW', '$UTF8ToString'],
  rtcw_ws_new: function (url: number) {
    let ws: WebSocket;
    try {
      ws = new WebSocket(UTF8ToString(url));
    } catch (e) {
      RTCW.log(2, 'WebSocket: ' + RTCW.msg(e));
      return -1;
    }
    ws.binaryType = 'arraybuffer';
    const id = RTCW.add<RtcwWs>({ kind: 'ws', h: ws });
    ws.onopen = () => RTCW.post(id, 'open', []);
    ws.onclose = () => RTCW.post(id, 'closed', []);
    ws.onerror = () => RTCW.post(id, 'error', ['the websocket failed (' + ws.url + ')']);
    ws.onmessage = (e: MessageEvent<string | ArrayBuffer>) => RTCW.post(id, 'message', [e.data]);
    return id;
  },

  rtcDeleteWebSocket__deps: ['$RTCW'],
  rtcDeleteWebSocket: function (id: number) {
    const o = RTCW.objs[id];
    if (!o) return -1;
    RTCW.close(o);
    return 0;
  },

  rtcSendMessage__deps: ['$RTCW', '$UTF8ToString'],
  rtcSendMessage: function (id: number, data: number, size: number) {
    const o = RTCW.objs[id];
    if (!o || o.kind === 'pc') return -1;
    if (o.kind === 'ws' ? o.h.readyState !== 1 : o.h.readyState !== 'open') return -1;
    try {
      const m = size < 0 ? UTF8ToString(data) : HEAPU8.slice(data, data + size);
      // (the same send, the two kinds' types apart)
      if (o.kind === 'ws') o.h.send(m);
      else if (typeof m === 'string') o.h.send(m);
      else o.h.send(m);
    } catch (e) {
      return -1;
    }
    return 0;
  },

  rtcIsOpen__deps: ['$RTCW'],
  rtcIsOpen: function (id: number) {
    const o = RTCW.objs[id];
    if (!o) return 0;
    return o.kind === 'ws' ? o.h.readyState === 1 : o.kind === 'dc' ? o.h.readyState === 'open' : 0;
  },
});
