# Online multiplayer (plan)

Bomberman 64's battle mode is up to four players on one console. The port
turns that into online play. Each player runs the game, only controller
inputs cross the network, and every peer simulates the same frames. The
transport is WebRTC data channels, from both the native build and the browser
build, so a browser player and a native player can be in the same match. The
model is what [matchbox](https://github.com/johanhelsing/matchbox) plus
[GGRS](https://github.com/gschup/ggrs) give a Rust game:

| layer              | Rust analogue      | here                                                         |
| ---                | ---                | ---                                                          |
| signaling server   | `matchbox_server`  | speak matchbox's websocket protocol, so its server works as is |
| peer transport     | `matchbox_socket`  | libdatachannel natively, the browser's `RTCPeerConnection` in wasm |
| session / rollback | GGRS               | a small C session layer in `port/net/`                      |
| game               | your `World`       | the decompiled game, stepped one frame at a time            |

Status (2026-12-04): phases 1 and 2 below are done, without a network:
the four controllers are set as one each frame, the console's whole state
can be saved and restored, a pointer-free state hash is the same on x86-64
and WebAssembly, and a loopback harness plays two or four games in one
process over a simulated lossy link with their hashes compared every frame
(`test.py netplay`). Phase 3 is done: `--netplay` plays a match
between processes, on one machine or across the network, over WebRTC
data channels found through a matchbox signaling server, delay-based
lockstep paced in real time, with a handshake that refuses a mismatched
peer; natively through libdatachannel (in the released packages too), on
the page through the browser's WebRTC behind the same C API, so pages
and native peers play in one match. "Where the port stands" has the
requirements check, "What is built" the parts and their measurements.

## Requirements the port has to meet first

Online play is only as good as the port's determinism. These are port
requirements from day one, tested by `--deterministic`/`--replay`, as in
DozerEncore (a PC port of Blast Corps):

1. **The game advances by inputs alone.** A frame of game logic is a pure
   function of (state, four controllers' inputs). The audio thread, the
   video interrupt, the wall clock and the host's frame rate can't reach
   game state. Where the game reads `osGetCount`, VI counters or the
   retrace count as a timer or RNG seed, the port feeds it a value derived
   from the frame number. One known case: main_code's init (0x80225980 in
   both versions) seeds the game's RNG with the low word of `osGetTime()`
   each time main_code is loaded, i.e. at every scene change;
   `tools/shift_check.py` pins it for the same reason.
2. **One logic step can be run on demand.** The host drives
   `port_step(inputs[4])` and gets one game frame back, with rendering
   optional. Rollback re-simulates several frames inside one host frame
   without drawing them.
3. **Lag frames are game frames too.** If the game's logic runs once per
   N retraces, or skips under load, the step's unit is whatever the logic
   loop uses, and the netplay layer counts in those units.
4. **Bit-identical floats across hosts.** x86-64, arm64 and wasm32 must
   produce the same bits: `-ffp-contract=off`, no x87 (SSE2 on 32-bit x86),
   no `-ffast-math`, and our own `sinf`/`cosf`/`sqrtf` where the game uses
   libultra's (those are C and get decompiled anyway). Never call the host's
   libm from game logic.
5. **The state can be saved and restored.** All mutable game state lives in
   regions the port knows: the game's `.data`/`.bss`, its heap (Hudson's
   allocator works out of fixed arenas), and the overlay that is loaded.
   A snapshot is a `memcpy` of those regions. Pointers are native, so a
   snapshot only means anything in the process that made it, which is all
   rollback needs.
6. **A state hash that crosses hosts.** Desync detection compares a hash
   across peers, and pointers differ between a 64-bit native peer and a
   wasm32 one. The hash therefore covers a pointer-free view: the player
   records, the bomb and fire grids, the RNG state and the timers, each
   chosen field by field once the structs are known (docs/TYPES.md when it
   exists). A replay test that runs two different hosts, such as native
   and node, must give identical hashes every frame.

## Where the port stands

The requirements above, checked against the port as of 2026-12-04:

| # | requirement | status |
|---|---|---|
| 1 | inputs alone | **met with the virtual clock** (`--deterministic`, implied by `--headless`, `--replay`, `--pads` and the harness). The game reads the clock only for the RNG's seed (40040.c, `osGetTime` at each main_code init; 14B0.c's scheduler times its frames with `osGetTime` too, but nothing reads those times: func_80001698 is a ZeroJump target no ROM code calls) and never the retrace count (52270.c's counter `D_802A8954`, func_80237F34, has no caller). With the virtual clock `osGetTime` is the run's own time, part of the snapshot, so the seed is the same on every peer given the same inputs. A window's ordinary run paces the retraces by the host's clock, and the seed comes from it; a match (`--netplay`) runs the virtual clock in a window too, and paces the frames itself ("The match over WebRTC"). The EEPROM is part of the state: a match starts every peer from a blank one by default, or from each peer's own whose SHA-1 the handshake compares. |
| 2 | one step on demand | **met inside the process**: main.c's loop is split at the frame's boundary (`run_to_retrace`, `do_retrace`), and `host_frame()` plays one frame from one boundary to the next with the pads set before it (`host_pads_set`). Drawing is optional (`host_gfx_no_draw`, `PORT_NO_DRAW`'s switch: the game's logic gives the same digest without it, docs/PORT.md "The TAS"). A match's loop (netmatch.c) is `host_frame` steps, in a window and on the page too; the page's and a window's ordinary run still run the loop by the clock. |
| 3 | lag frames | **met: a step is a retrace, and every retrace is a frame.** The port has no lag (docs/PORT.md, "Timing": the game's work takes no time on the virtual clock), so 412F0.c's frame counter `D_8029F600` goes up by one at each step; were a frame ever to span two retraces, it would do so the same way on every peer, since the clock is in the state. |
| 4 | bit-identical floats | **met where checked**: the game's C, port/src and the host side are built with `-ffp-contract=off`, x86 with `-msse2 -mfpmath=sse` (i386 too), no `-ffast-math`, and `-fno-builtin` for the N64 side; `sinf`, `cosf` and `sqrtf` are port/src/gu.c's (libultra's algorithms; `sqrtf` is IEEE's correctly rounded square root). The host's libm is never called from game logic. Checked: x86-64 and wasm32 (node) give the same state hash at each of 2000 frames of a four-player battle (`test.py netplay`). Not checked here: i386 (no 32-bit toolchain on this machine now; its digest was x86-64's before), aarch64. |
| 5 | save and restore | **met on Linux (ucontext threads, an ELF build with the reset's sections)**: "Snapshots" below; 5.7 MiB. Not on WebAssembly (Asyncify's fibers), Windows (the OS's fibers and stacks), macOS (host threads) or the scattered layout: there the contexts are the host's, and `--loopback`/`--rollback-test` stop with a message. |
| 6 | a cross-host hash | **met**: "The state hash" below. Bomberman 64 has no bomb or fire grid: the bombs, the fire, the blocks and the items are entries of the object pools, which the hash covers field by field. |

## What is built

All of it in `port/` (the host side, `port/net/`, and state functions in
port/src); nothing in `src/` changed, so the ROM build is untouched.

### Input

The four controllers are set as one, each frame, at the frame's boundary
(port/host/input.c): by a program (`host_pads_set`, the session's), or
from a file, `--pads FILE` (`retrace W1 W2 W3 W4` lines, each pad in the
input scripts' word, held from that retrace on: what the harness records).
`--players N` says how many are plugged in; the game asks at boot, and the
battle setup then makes those players human ("MAN"). Without either, the
old sources stay as they were (controller 1 from `--input`, `--replay`,
the monkey or the live pad; test.py's references are unchanged).

A frame here is the retrace that starts it: frame n's pads are set at the
boundary where `host_vi_count` is n - 1, and every read of the controllers
during that frame gets them.

### Snapshots

port/host/state.c (its comment has the list): at a boundary no game
thread runs, so a snapshot is a copy of regions each module names
(`host_*_state`, `port_n64_state`):

- the N64 side's C's variables, the soft reset's sections `fuse64rd` and
  `fuse64rb` (the game's C, port/src, libaudio, gmalloc), and the
  overlay in the slot's own sections, the slot and which overlay is in it
  (so an overlay swap mid-match, the result screen and the next arena, is
  inside the snapshot: the rollback test crosses several);
- the fixed-address names (the image), the sbrk arena whole (gmalloc's
  heap: past its bump pointer it keeps what was there before main_code's
  init set the pointer back, and gmalloc doesn't clear what it hands
  out: a snapshot up to the pointer let one game's bytes into another's,
  which the harness found), port_alloc's arena up to its high-water mark;
- the loop's clock and pending events (main.c), the threads (threads.c),
  their fibers' contexts (fiber_ucontext.c's, now a static pool instead of
  calloc), 530C0's tasks (coro.c), the AI's queue, the VI's registers, the
  audio microcode's DMEM, the EEPROM;
- of each stack in use, from the lowest stack pointer a context suspended
  on it had (the one swapcontext saved in the context) to its top, less
  fiber_enter's 64 KiB gap below a thread's first frame. Nothing below a
  saved stack pointer is live; it was taken with a 1 KiB margin at first,
  whose dead bytes (what deeper calls left, which follows the host's
  history: the first buffer of sound opening the outputs, say) made two
  games in the same state compare different at the end of a three-player
  run.

Not in it: the renderer's state and RDRAM's hidden bits (only drawn),
the sound played, the input sources, files. Pointers are the process's
own, so a snapshot is good only in the process that made it.

`PORT_STATE_SKIP=NAME,...` leaves regions out (a debugging aid). Leaving
out any of these was found by the harness, as a desync of the hashes or
of the final states, or a crash: the clock, the AI's queue, the VI's
registers, the audio DMEM, port_alloc's arena, the overlay slot, the
threads' sequence counter, the stacks, the tasks' buffers, `fuse64rd`.

### The state hash

`host_state_hash()` (port/host/digest.c): a 64-bit FNV-1a over the
gameplay digest's fields as values (docs/PORT.md, "The gameplay digest",
checked frame by frame against the emulator): the scene, its sub-mode and
flags, the frame counter, the RNG's index and all 56 words, the stage's
and the battle's records (clocks, lives, scores), the five entries (the
players) and their models' positions and angles, and every object pool
entry field by field, with each pointer hashed as the digest writes it
(the pool entry and N64 offset it points to, NULL, a small number, or
"another pointer"). 0.03 ms a frame. `--state-hash FILE` writes it at
every boundary (`retrace hash`).

### The session

port/net/session.c (transport-agnostic; its header has the model): a
mesh of 2 to 4 peers, one player each, delay-based lockstep (the first
`delay` frames blank, a peer plays frame f when every player's pad for f
has arrived). Each packet carries every input the receiver hasn't
acknowledged (up to 64), the newest frame the sender has of the
receiver's, and the sender's latest 8 state hashes, which the receiver
compares with its own as they meet. Unreliable and unordered is fine;
loss costs only time. This is the core of phase 3; WebRTC only has to
carry its packets.

### The loopback harness

`fuse64 --headless --input battle.us.txt --loopback players=4,...`
(port/host/netplay.c; its comment has the SPEC's keys). The game's
variables are the process's globals, so two games can't run side by side
in one process; instead they take turns: each has a snapshot of the
whole console, restored before its frame and saved after it (separate
processes would need the transport first). That makes the harness a
check of the snapshot too: anything it missed leaks from one game into
another, and since the peers drift apart by up to the input delay it
shows. Each game is a session peer; the link delays (`lat`, `jitter`:
which also reorders) and loses (`loss`, percent) packets. Player 1 plays
battle.us.txt (the menus into battle mode), the others are made up from
retrace 1300 on (the stick one way or another for 16 frames, A and B now
and then, from a hash of the seed, the player and the retrace). Every
game's hash is compared at every frame, the sessions compare theirs, and
at the end the games' whole snapshots are compared byte for byte. `record=`
writes the pads played, for `--pads`.

`--rollback-test depth=K,every=E,from=F,frames=N` (one game): every E
frames, save; play K frames; keep their hashes and the state; restore;
play them again: the hashes and the whole state must be the same.

`test.py netplay BUILD [BUILD...]` runs (us, 2026-12-04, x86-64 and
wasm32 under node; 5 seconds):

| check | what |
|---|---|
| loopback 2 | 2000 frames, delay 3, loss 10%, latency 2 + 0-2 frames |
| loopback 3 | 2000 frames, delay 2, loss 15%, latency 2 + 0-3 |
| loopback 4 | 2000 frames, delay 2, loss 20%, latency 3 + 0-4: 68,088 packets, 13,592 lost, peers waited 3,670 ticks each; the menus, the four-player arena from about frame 1230 |
| loopback fault | one pad bit changed on one peer at frame 1400: must be found (it is, at that frame) |
| rollback | 2000 frames, 8 restored and played again every 7 (143 rollbacks), through the menus, the scene changes and the arena |
| replay BUILD | loopback 4's recorded pads with `--pads` on each build: every frame's hash the harness's (x86-64 and WebAssembly alike), and test_refs.json's `us/netplay` |

It fails (exit 1) on any difference. Found and fixed with it: the sbrk
arena (above). Longer runs, all the same: four players for 3000 frames,
two rounds and the result screen; the rollback test for 5000 frames
from the arena (265 rollbacks); and with drawing (`draw=1`, soft: the
framebuffers come out the same after a rollback too).

### The match over WebRTC

`fuse64 --netplay SPEC` (docs/PORT.md, "Netplay", has the options).

- **Transport** (port/net/rtc.c): libdatachannel's C API. Each pair of
  peers has one data channel, unordered with no retransmits; the session's
  packets go over it as they are. libdatachannel calls back on its own
  threads, which only queue; the match's loop takes the queue's events
  (`nt_poll`) on the game's thread.
- **Signaling**: libdatachannel's websocket client, speaking matchbox's
  JSON (`IdAssigned`, `NewPeer`, `PeerLeft`, `Signal` with `Offer`,
  `Answer` and `IceCandidate`; `KeepAlive` every 10 s): as in
  matchbox_socket, the peer told of a new one offers, and holds its ICE
  candidates until the answer has come. Checked with matchbox_server
  0.15.0 (three peers) and port/tools/signal_server.py, a stand-in in
  Python's standard library that the tests use.
- **The handshake** (netmatch.c, the hello): the ROM's game code (us, eu
  and jp don't play alike) and SHA-1, the retrace rate, the save's SHA-1
  and whether it is blank, the players, the input delay, the player (or
  auto: by the server's ids, sorted), and the first frame's retrace. Sent
  every 100 ms until the peer's session packets come; a difference makes
  both peers refuse the match (exit 3), as does a peer that comes when the
  match has begun.
- **The loop**: every peer boots alike (the virtual clock, the controllers
  plugged in, the save) and waits at the first frame's boundary until
  every other player's hello is in. Then the session's frame f is
  retrace base + 1 + f, as in the harness: the local pad is given for
  f + delay before f is played (the live pad, or the harness's scripted
  players), a packet goes to each peer with every new input (else every
  16 ms), and frame f is played (`host_frame`) when it is due (a frame
  every 1/60 s from the start, 1/50 in eu) and `ns_ready`. Late pads mean
  waiting; behind by more than four frames, the schedule starts again
  from now; a frame played to catch up isn't drawn when the next is ready
  too. Each frame's hash goes into the session, and a desync ends the match
  (exit 1). At `frames=N` a peer lingers until every other one has
  acknowledged all its inputs, so that none is left waiting.
- **On the page** ("The page's transport" below): the same netmatch.c
  and rtc.c, over the browser's WebRTC.
- **Not drawn, the same**: two peers with windows (SDL's dummy video,
  soft, 1800 frames, 20% loss) gave the headless run's hash at every frame,
  with half their frames not drawn (soft takes longer than a frame in
  the arena).

`test.py netplay` (with a build that has the transport, 5 more seconds):

| check | what |
|---|---|
| webrtc 2 | two processes, players 1 and 2, delay 3, 10% of the packets dropped, 2000 frames unpaced: every peer's hash at every frame the loopback 2 check's (the same pads) |
| webrtc 4 | four processes, `player=auto`, delay 2, 20% dropped, seed 2: the loopback 4 check's hashes |
| webrtc paced | two processes, 240 frames paced in real time: 4 s, no waits for a pad, the hashes the same |
| webrtc refused | two peers with different input delays: both refuse the match |

On this machine (2026-12-04, us, x86-64, through 127.0.0.1): a match
connects in 0.1 s; unpaced, 2000 frames take 0.4 s with two players
(0.1 ms a frame undrawn), 1.1 s with four.

### The page's transport

The page (`-DPORT_WASM_TARGET=web`) builds rtc.c as natively, against
port/net/web/rtc/rtc.h: the part of libdatachannel's C API rtc.c uses,
its names, arguments and meanings, implemented over the browser's
`RTCPeerConnection`, `RTCDataChannel` and `WebSocket`
(port/net/web/rtc_web.js, an emcc `--js-library`, and rtc_web.c, which
unpacks the structs; datachannel-wasm, the same author's C++ binding,
was the reference). So the signaling, the handshake and the session are
one code path, and the wire is the same: matchbox's JSON over the
websocket, the session's packets as binary messages on an unordered data
channel with no retransmits (`ordered: false, maxRetransmits: 0`).

- **Negotiation as libdatachannel's**: a data channel made makes the
  offer (`negotiationneeded`, then `setLocalDescription()`), an offer
  set makes the answer, and each description and candidate goes to the
  callbacks as libdatachannel's would. The remote description and
  candidates are chained on one promise per connection, in the order
  rtc.c gives them; a candidate's `a=` prefix, which libdatachannel
  takes and the browser doesn't, is dropped. ICE servers are
  libdatachannel's strings (`turn:USER:PASS@HOST:PORT` becomes
  `{urls, username, credential}`).
- **No callback from an event handler**: the browser's events run only
  while the program waits (Asyncify's sleeps), so the binding keeps each
  as a closure and runs them when rtc.c's `nt_poll` asks
  (`rtc_web_pump`): on the game's thread, as libdatachannel's callbacks
  queue for it natively, never inside a sleep.
- **The loop**: netmatch.c's, paced on the page's clock as natively
  (a frame due every 1/60 s from the start; at most four frames' catching
  up, those not drawn but the last). Its waits are the page's turns
  (main.c's `host_page_wait`: a timer to the next frame's time, or a
  `MessageChannel` message when there is nothing to wait for or the
  page is hidden, whose timers the browser slows to one a second and
  which would hold up every other player); the browser shows the frame
  drawn before it. The 12 ms rule of the page's ordinary loop (a turn
  after a retrace when it hasn't had one) takes the same wait in a match,
  not the next animation frame.
- **The form**: "Online match" on the page (port/web/shell.html): a
  room, the signaling server (`wss://` from an https page: browsers
  refuse a plain `ws://` there but to localhost) and the players; Join
  runs `--netplay room=NAME,server=URL,players=N` with the keyboard or
  a gamepad as the pad. "New room" makes a name, and the page shows its
  address with `?room=&server=&players=` to give the others. A
  `?args=--netplay ...` still takes every key.

`port/tools/web_netplay.mjs` plays a match between pages (headless
Chromium, each in a context of its own) and native peers through
port/tools/signal_server.py, every peer's hash compared at every frame,
with `--ref` against the native loopback harness's for the same pads.
On this machine (2026-12-04, us, Chromium 158, a native build with the
fetched libdatachannel):

| check | what |
|---|---|
| a page and a native | 2000 frames, delay 3, 10% dropped, unpaced: both the loopback harness's hashes; 10.5 s (the page about 5 ms a frame undrawn: its turns between frames) |
| two pages and two natives | delay 2, 20% dropped, seed 2: every peer the loopback harness's; pages joining first (they offer) and natives first (they offer to the pages) |
| paced, drawn | 1800 frames with gl-fast on the GPU (Vulkan): 30.2 s, the page 1.7 ms a frame, 9 frames not drawn, the native waited 3 times (36 ms); with SwiftShader's WebGL (soft) 600 frames in 10.2 s, 102 of them not drawn |
| the form | a page joining through Online match (default STUN, live pads) with two natives: the match begins in 0.2 s, the natives' hashes the same |

The connections were on one machine (`ice=none`: host candidates only;
the form's page with the default STUN server). Not checked: Firefox and Safari, a page across
the internet (STUN, TURN), a hidden page in a match.

### Measurements

us, x86-64, this machine (release flags `-O2`):

| | |
|---|---|
| snapshot | 5.7 MiB in about 70 regions: `fuse64rb` 2.6 MiB (the framebuffers 300 KiB, the display lists 500 KiB, the work area), the image 2.2 MiB (the sbrk arena 2 MiB of it), the audio heap 600 KiB (8-byte pointers' copy), the overlay slot 128 KiB, port_alloc's arena 100 KiB, the stacks in use under 100 KiB |
| save | 0.08-0.1 ms warm (a game saved every frame), 0.4-0.9 ms cold |
| restore | 0.08-0.1 ms warm, 0.3-0.5 ms cold |
| a frame, not drawn | 0.06-0.3 ms (the menus to the arena) |
| a frame, drawn by soft | 18 ms (the RSP interpreter and the RDP in software) |
| the hash | 0.03 ms |

So a rollback of 8 frames costs about a restore and 8 undrawn frames,
saves and hashes: 2-4 ms. Depth is not limited by the snapshot; the
budget is the last frame's drawing (gl-fast in a window). Smaller
snapshots, if they are ever wanted: the framebuffers and Z buffer (450
KiB, only drawn), the sbrk arena to a high-water mark.

## What is left

- **Phase 3's rough edges**: the peers don't steer their clocks to each
  other (a peer that is ahead waits for the late pads, which with a
  delay above the latency it never does: a native with a page that
  joined a moment later waited a few ms at most frames); a player who
  leaves ends the match (phase 5 hands them to the CPU); a room is one
  match (matchbox's `?next=N` isn't used; the page is reloaded for the
  next); the Windows and macOS packages' transport is built by CI only,
  not run.
- The loopback harness with three players (delay 2, seed 2, 2000
  frames) ends with "DESYNC" in its whole-snapshot comparison (21 bytes
  of a stack), its hashes all the same; test.py checks two and four.
  Not looked into.
- **Phase 4 (rollback)**: prediction and re-simulation on the session's
  inputs (the snapshot and the harness are ready); undrawn re-simulated
  frames; the audio of re-simulated frames (played once, not again).
- **Snapshots elsewhere**: WebAssembly (Asyncify's fiber stacks are in
  linear memory, so it can be done), Windows (fibers on stacks of our
  own, or ucontext-like switching), macOS.
- **eu and jp**: not run here (this machine can't extract another
  version now: the ROM build's venv and IDO want the old system's
  `/usr/bin`); nothing in this is version-specific.

## Phases

1. **Input plumbing.** Four logical controllers fed from the host every
   step, from local devices, a replay file, or the network. Battle mode
   only, first.
2. **Loopback harness.** Two (or four) game instances in one process,
   exchanging inputs through a simulated lossy, delayed link with
   comparing hashes every frame. Any desync fails CI. This is where
   determinism bugs are found, without a network.
3. **Delay-based lockstep over WebRTC** (done: native, the page, the packages). Every peer waits until it has
   every player's input for frame *n*, with a fixed input delay of 2–3
   frames. It is simple and always correct, so it becomes the fallback.
4. **Rollback.** Each peer predicts the missing inputs (repeat the last
   one), simulates ahead, and on a misprediction restores the snapshot and
   re-simulates. It needs (2) and (5) to be cheap: the snapshot size
   decides how many frames of rollback fit in 16 ms, so it is measured
   early.
5. **Lobby.** Room codes over the signaling server, peer slots mapped to
   battle-mode player numbers, spectators (inputs only, no rollback), and
   a disconnected player handed to the game's own CPU AI.

## Transport

- **Native:** [libdatachannel](https://github.com/paullouisageneau/libdatachannel)
  (MPL-2.0, C API `rtc/rtc.h`): the system's, or fetched at a tag and
  built by the port's CMake (`PORT_NETPLAY=FETCH`, the packages'); nothing of it is in
  the repository. It brings its own ICE (libjuice), SCTP (usrsctp) and
  DTLS (OpenSSL or mbedTLS), and the websocket client the signaling uses.
- **Browser:** the same C API over the browser's WebRTC
  (port/net/web; [datachannel-wasm](https://github.com/paullouisageneau/datachannel-wasm)
  was the reference for the binding), so `port/net/` has one code path
  ("The page's transport").
- Data channels are **unreliable and unordered** (`maxRetransmits = 0`).
  Each packet carries the sender's last ~8 frames of input plus an ack
  of the newest frame it has seen from each peer, so a lost packet costs
  nothing. Ordering and reliability are the session layer's job, as in
  GGRS.
- **Signaling:** a websocket client for matchbox's protocol (JSON
  `IdAssigned`/`NewPeer`/`PeerLeft`/`Signal` messages carrying SDP and
  ICE). That lets a deployed `matchbox_server` serve as the lobby server,
  including the browser build's. STUN by default, TURN configurable.
- Native-to-browser and native-to-native matches use the same wire
  format. A version and ROM hash handshake refuses a mismatched peer:
  us and eu don't simulate alike, because EU is 50 Hz with PAL timings.

## Open questions

- ~~Is the battle-mode logic a fixed step per retrace, or does it scale by
  elapsed frames?~~ **A fixed step per frame.** 40040.c's main loop runs
  one frame per iteration and waits for one retrace message at its end
  (func_80226E84 → func_80237F44); nothing reads how many retraces passed
  (52270.c's retrace counter has no caller, osGetTime only seeds the RNG),
  and the game's clocks count frames. The emulator lags (0.78 frames a
  retrace in battle) and the port doesn't, yet their digests agree field
  by field at every frame (docs/PORT.md, "The gameplay digest"), which a
  game scaling by elapsed retraces wouldn't. So "a frame" is one
  iteration of the main loop, which in the port is one retrace.
- ~~Overlay swaps mid-match~~: inside the snapshot (the overlay's
  sections, the slot, which one is in it).
- Battle mode is one shared arena view, so every peer draws the same
  picture. Menus before the match (character and rule select) are driven
  by all four controllers too, so the session covers them, or the lobby
  replaces them and starts the match with agreed settings.
