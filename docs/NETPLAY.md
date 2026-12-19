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
and native peers play in one match. Phase 4 is done
natively and on the page (WebAssembly's snapshots: Asyncify's fibers):
rollback, the pads that haven't come predicted and the frames
played again when they differ, in the loopback harness and in a match
(`rollback=W`, the default where snapshots work), with input delay 0
allowed and the peers' clocks steered to each other. Phase 5 is done,
natively and on the page: a lobby in a room whose code is its name (the
host gives the slots and starts the match; no `players=` up front; late
peers refused or watching), spectators that replay the confirmed frames
from the first one, and a player who leaves handed to the game's own CPU
at a frame every peer agrees on. "Where the port stands" has the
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
| 5 | save and restore | **met on Linux (ucontext threads), Windows and macOS (fiber_ctx.c's context switch, with the reset's sections on PE and Mach-O too), musl (x86-64, i386, aarch64) and WebAssembly (Asyncify's fibers; node and the page)**: "Snapshots" below; 5.7 MiB, 3.7 MiB on wasm32 and i386. Run here: Linux x86-64 (both switches), i386 and aarch64 (qemu), Windows i386 and x64 (wine; x64 under nixpkgs' WoW64 wine, "WebRTC on Windows"); macOS arm64 only by CI's `--ctx-check`. Not with host threads (`PORT_THREADS=pthread`; musl on ppc, mips, armhf) or the scattered layout: there `--loopback`/`--rollback-test` stop with a message. |
| 6 | a cross-host hash | **met**: "The state hash" below. Bomberman 64 has no bomb or fire grid: the bombs, the fire, the blocks and the items are entries of the object pools, which the hash covers field by field. |

## What is built

All of it in `port/` (the host side, `port/net/`, and state functions in
port/src), but for one call in 40040.c's main loop and one in 53D70.c's
controller read under `#ifdef TARGET_PC` (the hand-over to the CPU and
the menus' controller 1, "A player who leaves"), so the ROM build is
untouched.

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
- **On Windows and macOS** (port/host/fiber_ctx.c, coro.c): the threads
  and the tasks switch with a context switch of our own instead of the
  host's (Windows' fibers are blocks and stacks the system allocates, at
  addresses that change from run to run; macOS has deprecated ucontext,
  and its threads were host threads, the kernel's). A switch is
  a call: `port_ctx_swap(&from, &to)` pushes the callee-saved registers
  (x86-64 SysV's, Win64's with xmm6-15, i386's, aarch64's with d8-d15) on
  the running stack, stores the stack pointer in the pool's word and loads
  the other's, so a suspended context is its stack from that pointer up,
  registers included, and the word: taken as ucontext's are. Windows keeps
  a thread's stack bounds in its TIB, which its exception dispatch and
  unwinding check, and i386 the SEH chain's head: those switch with the
  registers, as SwitchToFiber's do. Both arguments are addresses (the
  pool's), not the other's stack pointer: i386 passes them on the stack,
  where a snapshot has them, and the loop's stack pointer differs between
  two games in the same state (the loopback harness's whole-state
  comparison found it under wine). It is the default where there is no
  ucontext (Windows, macOS, musl on x86-64, i386 and aarch64), and
  `PORT_THREADS=ctx` on Linux, where it gives ucontext's hashes. The
  soft reset's sections there: on PE (lld has no `__start_` names) the
  variables go to `.f64rd$m` and `.f64rb$m`, which lld sorts between
  reset.c's markers in `$a` and `$z`, and each overlay's to `.f64od$` and
  `.f64ob$` parts between gen/overlays.c's (which also puts Windows'
  overlays back on load, which nothing did); on Mach-O to `__DATA,f64rd`
  and `f64rb`, bounded by the linker's `section$start$` names. Checked:
  `test.py netplay` with `PORT_THREADS=ctx` on x86-64 (every check, the
  references' hashes), Windows i386 and x64 under wine (every check,
  WebRTC's too: "WebRTC on Windows"), i386 Linux and aarch64 musl
  (qemu) with the loopback and rollback runs; `fuse64 --ctx-check` (no
  ROM: a thread with ten doubles live across its switches and a task on
  another stack, restored from its stacks' saved pointers up with the
  rest scribbled over, the same steps again) on each, and CI runs it on
  every package: macOS arm64 runs nowhere else (no Mac).
- **On WebAssembly** (port/host/fiber_asyncify.c, coro.c): the threads
  and the tasks are emscripten's fibers, and a suspended one is all in
  linear memory: its `emscripten_fiber_t` (the C stack pointer
  `emscripten_fiber_swap` saved, the Asyncify buffer's fill pointer, and
  the id of the function its rewind starts from, a key of the JS
  runtime's map, which only grows, so an id stays good in the process),
  its Asyncify buffer from the start to the fill pointer (the wasm
  frames' locals and where each was in its function: Asyncify pushes them
  as it unwinds and pops them as it rewinds, so that is all a rewind
  reads), and its C stack from the saved pointer up, as natively. So the
  fibers and the tasks' buffers are pools in the image (the threads' 32
  of 512 KiB, the tasks' 128 of 64 KiB: bss, which costs only the pages
  touched), as fiber_ucontext.c's pool is, and the snapshot takes each
  suspended one's three parts; the stacks' dead bytes are cleared as
  natively. Nothing on the JS side changes from frame to frame at a
  boundary (no fiber runs, Asyncify is idle). 3.7 MiB (4-byte pointers:
  the audio heap needs no 8-byte copy).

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
carry its packets. For rollback (phase 4, "Rollback" below) it also
predicts a pad that hasn't come (`ns_predict`: the player's last one),
says which frames are confirmed (`ns_confirmed`: every player's pad in),
and each packet carries the sender's frame and its frame advantage over
the receiver (in the header's two spare fields; `ns_advantage`).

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
writes the pads played, for `--pads`. `rollback=W` plays each game
through rollback.c as a match does (with `delay=0`, say): its confirmed
frames' hashes are compared, and must be the lockstep runs' for the same
pads.

`--rollback-test depth=K,every=E,from=F,frames=N` (one game): every E
frames, save; play K frames; keep their hashes and the state; restore;
play them again: the hashes and the whole state must be the same.

`test.py netplay BUILD [BUILD...]` runs (us, 2026-12-04, x86-64 and
wasm32 under node; 8 seconds, and 30 more with the transport; the
loopback and rollback checks on the first build, which may be the node
one: 22 seconds there, every check passing with the hashes x86-64's
gives):

| check | what |
|---|---|
| loopback 2 | 2000 frames, delay 3, loss 10%, latency 2 + 0-2 frames |
| loopback 3 | 2000 frames, delay 2, loss 15%, latency 2 + 0-3 |
| loopback 4 | 2000 frames, delay 2, loss 20%, latency 3 + 0-4: 68,088 packets, 13,592 lost, peers waited 3,670 ticks each; the menus, the four-player arena from about frame 1230 |
| loopback fault | one pad bit changed on one peer at frame 1400: must be found (it is, at that frame) |
| loopback rollback 2 | loopback 2's link, delay 0, rollback 8: 72 rollbacks, 321 frames played again (7 at most), the worst 2.3 ms; every confirmed frame's hash loopback 2's |
| loopback rollback 4 | loopback 4's link, delay 0, rollback 8: per game about 165 rollbacks (5 a second of play), 850-920 frames played again (8 at most at once: the window), 1.8-2 ms a rollback, the worst 3.5-6 ms; every confirmed frame's hash loopback 4's |
| loopback rollback 3 | three players, delay 1, rollback 4, latency 4 + 0-6: the whole states the same at the end |
| loopback rollback fault | the fault check with rollback: found at that frame |
| loopback 4 short | 600 frames, the made-up players from retrace 300: the paced rollback match's reference |
| rollback | 2000 frames, 8 restored and played again every 7 (143 rollbacks), through the menus, the scene changes and the arena |
| replay BUILD | loopback 4's recorded pads with `--pads` on each build: every frame's hash the harness's (x86-64 and WebAssembly alike), and test_refs.json's `us/netplay` |

It fails (exit 1) on any difference. Found and fixed with it: the sbrk
arena (above) and, with rollback and three players, the stacks' dead
bytes (Snapshots, "Rollback"). Longer runs, all the same: four players for 3000 frames,
two rounds and the result screen; the rollback test for 5000 frames
from the arena (265 rollbacks); and with drawing (`draw=1`, soft: the
framebuffers come out the same after a rollback too).

### The match over WebRTC

`fuse64 --netplay SPEC` (docs/PORT.md, "Netplay", has the options).

- **Transport** (port/net/rtc.c): libdatachannel's C API. Each pair of
  peers has one data channel, unordered with no retransmits; the session's
  packets go over it as they are. libdatachannel calls back on its own
  threads, which only queue; the match's loop takes the queue's events
  (`nt_poll`) on the game's thread. At the end (`nt_close`) the data
  channels, the peer connections and the websocket are deleted (the C
  API calls no callback of a deleted object; one already under way only
  queues), then `rtcCleanup` waits for libdatachannel's threads, and
  only then is the queue freed.
- **A system libdatachannel built with libnice** (nixpkgs' is; the
  packages' `PORT_NETPLAY=FETCH` one has libjuice): its ICE transport's
  destructor, on a pool thread, detaches the receive callback with
  `nice_agent_attach_recv(..., NULL, NULL)` before it removes the stream
  on glib's loop thread. libnice 0.1.23 and later wrap the callback in a
  closure and, given NULL, install a closure with a NULL function and
  free the old one, so a datagram that comes in between (the other
  peer's DTLS close_notify, sent as both close at once, or its last
  packets) has the loop's thread call NULL, or a freed closure if it was
  being dispatched: 6 runs of `test.py netplay` in 10 had a peer crash
  in `component_io_cb` after "netplay: ok" (11 crashes in all), and none
  of 15 with the fix. port/net/nice_detach.c fixes it from the
  executable (Linux, the system's libdatachannel): its own
  `nice_agent_attach_recv`, exported so that libdatachannel's call
  binds to it, passes a callback through, and makes a detach a real one
  (`nice_agent_attach_recv_ex` with no function) run on the context's
  own thread, where no dispatch can be under way. Nothing in rtc.c's
  teardown order could avoid it: deleting a peer connection closes SCTP
  and DTLS on both sides together, so the other side's packets always
  race the destructor.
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
  16 ms), and frame f is played (`host_frame`, through rollback.c) when
  it is due (a frame every 1/60 s from the start, 1/50 in eu) and every
  pad for it is in, or, with rollback, it is within the window. Late
  pads past the window mean waiting; behind by more than four frames,
  the schedule starts again from now; a frame played to catch up isn't
  drawn. Each confirmed frame's hash goes into the session, and a desync
  ends the match (exit 1). At `frames=N` a peer lingers until every frame
  is confirmed and every other one has acknowledged all its inputs, so
  that none is left waiting.
- **On the page** ("The page's transport" below): the same netmatch.c
  and rtc.c, over the browser's WebRTC.
- **Not drawn, the same**: two peers with windows (SDL's dummy video,
  soft, 1800 frames, 20% loss) gave the headless run's hash at every frame,
  with half their frames not drawn (soft takes longer than a frame in
  the arena).

`test.py netplay` (with a build that has the transport, 5 more seconds):

| check | what |
|---|---|
| webrtc 2 | two processes, players 1 and 2, delay 3, lockstep (`rollback=0`), 10% of the packets dropped, 2000 frames unpaced: every peer's hash at every frame the loopback 2 check's (the same pads) |
| webrtc 4 | four processes, `player=auto`, delay 2, lockstep, 20% dropped, seed 2: the loopback 4 check's hashes |
| webrtc paced | two processes, 240 frames paced in real time (rollback by default, never needed: delay 2 hides 127.0.0.1): 4 s, no waits for a pad, the hashes the same |
| webrtc rollback 2 | two processes, delay 0, rollback 8, 20 ms of latency (`lag=20`), 10% dropped, unpaced (so always ahead, and waiting for the window): every confirmed frame's hash loopback 2's |
| webrtc rollback 4 paced | four processes, delay 0, rollback 8, 50 ms of latency, 600 frames paced (10 s): every confirmed frame's hash the loopback harness's; rollbacks a second and the worst one's time in the note |
| webrtc refused | two peers with different input delays: both refuse the match |
| lobby 3 | the host (`start=3`), a spectator 0.3 s later, two players 0.7 s apart, unpaced lockstep: 2000 frames, every player's and the spectator's hash loopback 3's; 2.3 s |
| lobby late | two players paced (600 frames, 10 s); a spectator 4 s in catches up from the first frame (244 frames undrawn), its hashes the players'; a player 5 s in is refused (exit 3) |
| lobby cpu | three players and a spectator, unpaced lockstep; player 3 killed at frame 1500 (`die=`): the CPU's from frame 1502, the other players' and the spectator's hashes the same, "the CPU's now" on each |
| lobby cpu rollback | the same with delay 0, rollback 8, 20 ms of latency: the frames played ahead from F played again; F 1492-1493 |
| lobby screen | a host in a window (SDL's dummy driver, soft) driven through the lobby screen by `PORT_LOBBY_KEYS` (a controller's d-pad right and the right key to "2", Enter; the d-pad down and A for Ready; down and Enter for Start) and a headless player: the host is player 2, 300 frames with the same hashes, 12 pictures of the screen written (`PORT_LOBBY_SHOT`); skipped without a window |
| lobby form | two peers in windows without `room=`: the form (`PORT_LOBBY_KEYS`' `text:` types): the host types the room's code and its name, Host; the other types the code and its name on the on-screen keyboard with a controller's buttons (A, the d-pad, B to delete, Start), Join; it Leaves the lobby, is back in the form and Joins again; the names in the roster, 300 frames with the same hashes, the choices in `--save-dir`'s `netplay.txt` |
| lobby cpu rounds | player 1 (the host's slot) killed at frame 1500, in the first round; 9000 frames: 4 rounds and 3 result screens after it, the other two players pressing through, every hash the same, the spectator's too |
| lobby cpu menus | player 1 killed at frame 650, in the mode menu; player 2 plays the menus' script (`script=1`) from controller 1's place: the first arena at 1230 as with player 1, then 2 rounds |
| lobby two leave | four players and a spectator, lockstep, 20% dropped: players 3 and 4 killed at frames 1500 and 1501, both the CPU's on every peer, the hashes the same |
| lobby two leave rollback | the same with delay 0, rollback 8, 20 ms of latency |
| lobby decider leaves | player 1, the decider, leaves once it has decided for player 4 (killed at 1500), its decision sent to player 3 alone (`diedecide=1`): player 2 takes it from player 3, the hashes the same |
| lobby host leaves | the host leaves the lobby 1.5 s in (`dielobby=1500`), before the start; the lowest id of the rest hosts it and starts it (its `start=2`): two players and a spectator, the hashes the same |

By hand, the same with SDL's `offscreen` driver (EGL: nothing shown):
gl-fast at 3x widescreen (a 1280x720 window, the screen pillarboxed),
the exact gl, and soft, each with the host's hashes the headless
peer's; `overlay=1` drawn over the title screen by soft and gl-fast
(`PORT_WINDOW_SHOT`); a guest whose host left (`wait=4`) kept the
refusal on the screen until `PORT_LOBBY_HOLD`.

On this machine (2026-12-04, us, x86-64, through 127.0.0.1): a match
connects in 0.1 s; unpaced, 2000 frames take 0.4 s with two players
(0.1 ms a frame undrawn), 1.1 s with four.

### WebRTC on Windows

zig's Windows builds (docs/PORT.md, "Windows") take the transport as
CI's do, `PORT_NETPLAY=FETCH` with a static OpenSSL, and play under a
64-bit wine against each other and against Linux:

```
port/tools/win_rtc.sh build      # OpenSSL (win_openssl.sh), build-port-win64, build-port-win32, build-port
port/tools/win_rtc.sh test       # test.py netplay build-port-win64 --rtc build-port-win64,build-port
WIN_RTC_PEERS=build-port-win32,build-port-win64,build-port-rtc port/tools/win_rtc.sh test
```

- **wine**: the system's is 32-bit only; win_rtc.sh runs test.py in
  `nix-shell -p wineWow64Packages.stable` (wine 11.0, WoW64: it runs the
  i386 build too), nothing installed, in a prefix of its own
  (`build-port-wine64`), no display.
- **OpenSSL**: `port/tools/win_openssl.sh x86_64|x86` builds OpenSSL
  3.5.4 (its tarball's sha256 checked) with zig cc for OpenSSL's
  `mingw64`/`mingw` targets, no assembly, static, into
  `~/.cache/fuse64/openssl-win64` or `-win32` (15 s); the port then takes
  `-DOPENSSL_ROOT_DIR=... -DOPENSSL_USE_STATIC_LIBS=TRUE`.
  libdatachannel and libjuice are C++ and C built by zig c++ and cc
  (cross-zig.cmake sets the C++ compiler too).
- **test.py netplay --rtc B1,B2,...**: the WebRTC and lobby matches'
  peer k is the k-th build round robin; the loopback checks and the
  references are the first BUILD's. With three builds a four-peer match
  is win32, win64, Linux, win32; a lobby's host win32, its spectator win64.

What it found, fixed (port-only):

- **zig's UBSan in libdatachannel**: zig cc and c++ turn on UBSan's traps
  where no `-O` is given, which libdatachannel's objects are compiled
  without; v0.24.1's `SctpTransport::sendReset` casts a misaligned
  buffer to `sctp_reset_streams`, which panicked at every match's end.
  cross-zig.cmake gives `-fno-sanitize=undefined` (the port's own objects
  have `-O2`, where zig adds no sanitizer).
- **MXCSR in the tasks' buffers** (Windows x64): MinGW's x64 `jmp_buf`
  keeps MXCSR, whose exception flags are sticky, and a snapshot restored
  doesn't put the thread's back: a task buffer saved after a rollback had
  the invalid-operation flag the first run's hadn't, and the rollback
  test's whole-state comparison failed (`coro.bufs`, one byte). The flags
  are cleared before each task's setjmp (port_task.h); nothing reads them.
- **The exit status** (wine): returned from main, a refused match's 3
  sometimes came out 0, one run in five: exit's ExitProcess raced with
  the transport's threads ending, and the last thread's 0 became the
  process's. A `--netplay` run on Windows now ends with
  `TerminateProcess` and its status, every file flushed
  (`host_netmatch_exit`, netmatch.c): 15 refused matches in a row exit 3.
- **The hash files** are written in text mode (CRLF on Windows); test.py
  reads them in Python's text mode, which takes both.

Run (2026-12-04, us, wine 11.0, through 127.0.0.1; `test.py netplay`'s
21 checks and the references' hashes, with the fixes above):

| peers (`--rtc`) | first BUILD | result |
|---|---|---|
| win64, Linux (FETCH: libjuice) | win64 | every check |
| win64, Linux (the system's libdatachannel 0.24.7: libnice) | win64 | every check (the first run: two Linux peers crashed at exit after "ok", libnice's crash, since fixed by port/net/nice_detach.c, and the refused match's exit status above) |
| win64 alone | win64 | every check |
| win32, win64, Linux (libjuice) | win32 | every check |

With wine, an unpaced 2000-frame match of two takes about 5 s (0.12-0.23
ms a frame under wine), the paced ones their 4 and 10 s; the whole of
`test.py netplay` 2.5 minutes. A Linux build with `PORT_NETPLAY=FETCH`
here needs OpenSSL's headers and library, which NixOS has in
`nix-shell -p openssl pkg-config`, and links the shared libstdc++ (there
is no static one: CMakeLists.txt checks the flag).

### The page's transport

The page (`-DPORT_WASM_TARGET=web`) builds rtc.c as natively, against
port/net/web/rtc/rtc.h: the part of libdatachannel's C API rtc.c uses,
its names, arguments and meanings, implemented over the browser's
`RTCPeerConnection`, `RTCDataChannel` and `WebSocket`
(port/net/web/rtc_web.ts, TypeScript the build compiles into an emcc
`--js-library`, and rtc_web.c, which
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
  room code, the signaling server (`wss://` from an https page: browsers
  refuse a plain `ws://` there but to localhost) and a name; Host, Join
  or Watch runs `--netplay room=CODE,server=URL,ready=0` (with `host=1`,
  `watch=1`, `name=`) with the keyboard or a gamepad as the pad, and
  shows the lobby ("The lobby": the players, Ready, the host's Start).
  "New room" makes a code, and the page shows its address with
  `?room=&server=` to give the others. A `?args=--netplay ...` still
  takes every key.

`port/tools/web_netplay.mts` plays a match between pages (headless
Chromium, each in a context of its own) and native peers through
port/tools/signal_server.py, every peer's hash compared at every frame,
with `--ref` against the native loopback harness's for the same pads.
On this machine (2026-12-04, us, Chromium 158, a native build with the
fetched libdatachannel):

| check | what |
|---|---|
| a page and a native | 2000 frames, delay 3, 10% dropped, unpaced: both the loopback harness's hashes; 10.5 s (the page about 5 ms a frame undrawn: its turns between frames) |
| rollback, a page and a native | delay 0, rollback auto (8 on both), `--lag 20`, 10% dropped, 2000 frames unpaced: every confirmed frame's hash the loopback harness's; the page 53 rollbacks, 8 frames at most, 3.6 ms a rollback, the worst 6.4 ms |
| rollback paced | delay 0, `--lag 120`, 10% dropped, 1800 frames paced (30 s): the same hashes; the page 44 rollbacks (8 frames at most), 2.8 ms a rollback, the worst 4.7 ms; drawn with gl-fast on the GPU, `--lag 80`, 900 frames: the worst 8.0 ms (5 frames), 2 frames not drawn |
| two pages and two natives | delay 2, 20% dropped, seed 2: every peer the loopback harness's; pages joining first (they offer) and natives first (they offer to the pages) |
| paced, drawn | 1800 frames with gl-fast on the GPU (Vulkan): 30.2 s, the page 1.7 ms a frame, 9 frames not drawn, the native waited 3 times (36 ms); with SwiftShader's WebGL (soft) 600 frames in 10.2 s, 102 of them not drawn |
| the form | a page joining through Online match (default STUN, live pads) with two natives: the match begins in 0.2 s, the natives' hashes the same |
| the lobby (`--lobby`) | a page makes a room (New room) and hosts it through the form; two natives join it by its code, a native spectator too; the page ticks Ready and starts it: every peer's hash, the spectator's too, the loopback harness's (2000 frames, 10% dropped, 8 s) |
| a player who leaves (`--die 1500`) | two pages and two natives and a native spectator: the last native killed at frame 1500, the CPU's from frame 1502 on every peer, every hash the same; a page watching through the form's Watch, the same |

The connections were on one machine (`ice=none`: host candidates only;
the form's page with the default STUN server). Not checked: Firefox and Safari, a page across
the internet (STUN, TURN), a hidden page in a match.

### The lobby

`--netplay room=CODE,...` without `players=` (port/host/netlobby.c, its
comment has the messages), before the boot: the number of players is
what the lobby decides, and the controllers plugged in at the boot are
that many.

- **Room codes**: a room is a matchbox room, so its code is its name on
  the server (the websocket's path). `room=new`, or the page's New room,
  makes one up: 5 of 32 letters and digits, none to mistake for another
  (no I, O, 0, 1), about 33 million; the page shows its address with
  `?room=&server=` to give the others.
- **The host** (`host=1`; `room=new` implies it, the page's Host) keeps
  the roster: each peer sends it a join every 250 ms (its wish: a slot,
  any or watching; ready or not; its name; its game, retrace rate, ROM's
  SHA-1 and whether its save is blank: a difference is refused with the
  reason), and it sends every peer the roster every 500 ms and when it
  changes. Slots: a wish for one is served first come first served, then
  the rest take the first free ones in the order they came; a fifth
  waits for a slot (and gets one if a player leaves the lobby).
  Two hosts in a room: the one with the smaller id keeps it.
- **The start**: the host's `start=N` (once N players are in and every
  one is ready), the page's Start, or `start` on the terminal. The
  players are numbered from 1 in their slots' order (a gap closed: player
  1 drives the menus), and the started roster goes to every peer, which
  boots with that many controllers and the host's input delay. From
  there it is the match as before: the hellos (now only to the roster's
  players), the session from the boot's first frame, which is the same
  frame on every peer.
- **Late peers**: a peer that comes after the start, or waited for a
  slot, hears the started roster from any player (each answers a join
  with it) and is refused (exit 3) or, with `late=watch` (or `watch=1`),
  watches. A roster player gone between the start and the match is
  handed to the CPU from its first frame.
- **The host leaving** before the start: every other peer works out the
  new host from the last roster it had, the same for all: the lowest
  id (the server's) of the others still connected to it, itself
  included. That peer takes the roster over (each player keeping its
  slot, its readiness and the roster's input delay; the joins go on
  from there) and the others take its rosters; were two to disagree
  over who is still connected, two hosts meet and the smaller id keeps
  the lobby, as for any two. Its own `start=N` (or Start, `start`)
  starts the match. With no one else in the roster the lobby ends
  (exit 3).
- **Natively** the lobby is the log (a line each time the roster
  changes) and the command line; on a terminal it takes words too
  (`ready`, `wait`, `slot N`, `slot any`, `watch`, `start`). **In a
  window** the lobby screen (port/host/netscreen.c; `screen=0`: none) is
  drawn instead of the game's picture until the start: the room's code
  large (C, or a controller's Back, copies it), the server, the roster
  (each one's player, name, host and "you", readiness; players in their
  slots' order, then spectators and those waiting), the choices (Play as
  any, 1-4 or Watch; Ready; the host's Start, dim until every player is
  ready; Copy the room's code; Leave) and a status line (joins, leaves,
  "not yet: a player isn't ready", refusals with their reason, the host
  gone: a refusal stays shown 10 s or until a key). Arrows, the d-pad or
  the left stick move, Enter, Space, X or A choose; R or Y toggle ready,
  S or Start start (Start, not the host: ready), 1-4, 0 and W choose a
  slot, any and watching, Escape leaves. Its choices go through the
  same `fuse64_lobby` as the page's and the terminal's words, which keep
  working beside it; headless runs have no screen. It is a picture of
  the port's own (640x480, a 5x7 font drawn for Fuse64: none of the
  game's pictures), shown by video.c at 4:3 whatever the renderer: SDL's
  renderer (soft, hle-sw, gl read back) or the window's OpenGL context
  (gl, gl-fast: gfx_gl.c's `gfx_gl_picture`, a blit of a texture of its
  own), scaled to the window, pillarboxed when it is wider. **Its
  form**: with no `room=` on the command line (`--netplay` without it,
  or `--online`), a window asks first, as the page's Online match form
  does: the room's code (New room makes one up; Host with none does
  too), the signaling server (the command line's `server=`, else the
  last one, else `wss://netplay.doridian.net/fuse64`, the page's too), a name, then Host, Join or
  Watch, checked as the page checks them (letters, digits, - and _; a
  `ws://` or `wss://` address). The keyboard types in the fields (Tab or
  the arrows move, Enter goes on, Backspace, Ctrl+V pastes); a
  controller opens an on-screen keyboard with A on a field (the d-pad
  moves, A types, B deletes, Start closes it), and Start anywhere else
  chooses Host, Join or Watch. The room, the server and the name are kept
  in `netplay.txt` beside the ROM's choice (the player's data directory,
  or `--save-dir`'s), as the page keeps them in `localStorage`. Ready
  starts off, as on the page. Leave in the lobby, or a refusal, comes
  back to the form; `wait=` running out ends the run. Like the rest, the
  form is the port's alone: nothing of it reaches the game, and the match
  starts from the same boot. **On the
  page**, the Online match form (room code, New room, the server, a name;
  Host, Join, Watch) and then the lobby under the picture: who is in,
  each one's player and readiness, "Play as" (any, 1-4, a spectator),
  Ready, and the host's Start once every player is ready
  (`Module.netplayLobby` gets the roster, `_fuse64_lobby` takes the
  choices).

### Spectators

`watch=1` (port/host/netwatch.c), in the lobby or with `players=N`: a
peer that boots as the players do and plays the match's **confirmed**
frames, each with the pads every player had in it, never an input of its
own and never a rollback. It pulls them from one player (the first to
answer; another if that one leaves): its pull says it has every frame
below `need`, and the player sends up to 6 messages of 64 frames from
there, each frame's four pads and the player's state hash for it, and
which players went to the CPU from which frame. The pulls repeat every
50 ms and at once when a batch is in, so a lost message costs time only.
Each frame's hash is compared with the player's (a difference: exit 1,
DESYNC), and `hashes=FILE` writes them as the players do.

It catches up **from the first frame**, as fast as it can and undrawn,
then follows the confirmed frames paced and drawn, the latency and the
input delay behind the players. The choice: a frame undrawn is 0.1-0.3
ms here, so ten minutes of a match (36,000 frames) is 4-10 s of catching
up; the inputs are 16 bytes a frame, and every player keeps them all
(netmatch.c's log of the confirmed frames). A snapshot instead would
save the catching up, but it is the process's own (native pointers: a
page and a native peer, or two builds, can't share one), megabytes to
send; the replay works between any two hosts
and checks itself frame by frame. Players with `frames=N` linger at the
end until every spectator has the frames.

### A player who leaves

Its data channel closes, or the server says it left (a killed process's
websocket closes at once). Every other peer then, instead of ending the
match (`leave=end` still does):

1. stops taking its pads, and tells the other players how far it has
   them (a report, with the last 128 of them, and which player it takes
   for the decider), every 100 ms until it hears the decision;
2. the lowest-numbered player still in (the decider), once every player
   still in has reported to it as the decider, takes the furthest, F,
   and tells them all (with its pads below F), every 100 ms until each
   acknowledges; a peer that hears of the leave from another's report or
   decision first does the same as one that saw it go, and one that has
   the decision answers a report with it;
3. each fills in its pads below F (`ns_fill`), drops it from F on
   (`ns_drop`: its pads from F blank and known, never waited for again)
   and has the CPU play it from frame F (`nm_cpu_from`); with rollback,
   the frames from F played already are played again (`rb_rewind`).

No peer played a frame past its own pads of that player (lockstep waits
for them; rollback predicts them, and plays again), so none played past
F without the hand-over, and every peer has the same pads below F: the
games stay the same.

**Several at once**, the decider among them: each leaver is decided on
by itself, and two rules keep every F one. A report's pads are kept
apart, and only the decider gives them to its session (the others get
the pads below F with the decision): a peer that took them as they came
could play past its own report with a leaver's pads, and a decider that
never had that report (its sender gone too) would decide an F below
them. And a report counts only toward the decider it names: a peer that
names a new decider (the old one gone, to it) takes no more word from
the old one, and one that has a decision sends that, not a report; so
a new decider decides only when no one still in has the old one's
decision, and otherwise gets it from them. (Found by thinking it
through, not by the tests: two leavers a frame apart and a decider gone
with its decision half sent gave one F on every peer before too, the
reports' frames all alike over one machine's links.) Spectators get the frames, and F, from the players.
A peer that the others took for gone (its own channels fine, theirs to
it not) hears so in their reports and leaves (exit 2).

The CPU is the game's own (port/src/netcpu.c, called by 40040.c's main
loop at the top of each frame under `TARGET_PC`): battle mode keeps each
player's setting in the battle's record, `D_802AC660.unk4[i]` (54E40.c:
0 none, 1 a person, "MAN", 2 the CPU, "COM"; the battle setup,
ovl_0B_03, cycles it and makes an absent controller's 2), and at a
round's start func_8023CA94 starts each CPU player's AI (func_80251804
in 6BBE0.c: its record in `D_800BCFE8[i]`, its task, and `unkB4[i]`'s
8). In a round, the player's entry `D_800AEDF0[i].unk24` (1 a person, 2
the CPU) says whose pad moves it (5E3F0.c: the controller's, or the AI's
`D_802ACF08[i]`). So from frame F: `unk4[i]` becomes 2 (the next rounds
and the battle setup make it a CPU player as if set up so), and in a
round, a player that is a person (`unk24` 1) gets `unk24` 2,
func_80251804 and the 8, as func_8023CA94 does, at the first frame no
scene change is pending (`D_802AC5D0`'s 1) and another player is left for
the AI to aim at (func_80251708 loops until it finds one). Each step is
taken only while the state says it isn't done, so a frame played again
does it again from the saved state. The digest shows it: the player who
left, holding the stick one way, turns at once and walks about (the AI)
from the frame after F.

**The menus**: battle mode's screens between rounds take every
controller plugged in (ovl_0B_07's results, `func_ovl0B_07_80043544`;
ovl_0B_03's set-up, 800432F0 and 800432A0; the arena's pause, 54E40.c's
`func_8023AEDC(1)`), so with player 1 gone the others press through
them, and its pad, blank from F, takes nothing away. The other menus
(the title, the mode menu ovl_0B_01, which the set-up's B goes back to,
the story's) read controller 1 alone: there, once player 1 is the CPU's,
53D70.c's controller read (under `TARGET_PC`) gives controller 1 the
lowest-numbered player's still in (netcpu.c's `port_netplay_menu_pad`),
outside a round only (`D_802AC5D0`'s 4: the arena, where controller 1 is
player 1's bomber until the hand-over). Every peer does so at the same
frames, F being agreed and the rest the game's state.

### Rollback

port/host/rollback.c (its comment has the model; rollback.h the calls),
on the session: the loopback harness's games and a match drive it the
same way. Each loop: the packets that came go to the session; `rb_sync`
compares each player's pads that came with the ones its frames were
played with, and at the first that differs restores the state from
before that frame and plays the frames since again, at once, with the
pads now known and the rest predicted, not drawn and not heard; then
every frame newly confirmed goes to the session; `rb_can_advance` /
`rb_advance` play the present frame when every pad for it is in or it is
fewer than `rollback` frames past the confirmed ones (predicting the
missing pads: each player's last one). Past the window it waits, as
lockstep does; `rollback=0` is lockstep.

- **Snapshots**: a ring of window + 1, one per frame, taken before a
  frame played with a prediction only (a rollback starts at the first
  mispredicted frame, so a frame whose pads are all real needs none: in
  lockstep, or with a delay above the latency, none is taken). 0.12-0.2
  ms each (the ring's buffers are colder than one snapshot saved every
  frame), 52 MiB for the window of 8.
- **Hashes**: each frame's is kept from when it was last played; once the
  frame is confirmed (every pad in and checked) that one is right, and it
  goes to the session and the peers. A predicted frame's hash is never
  sent, so a desync is never a misprediction.
- **The sound**: a frame's sound is heard when the frame is first played,
  with the pads predicted then; played again, its buffers go to the AI's
  queue (the game reads it: `osAiGetLength`, so the game's state can't
  do without it) but not to SDL, the page or `--wav` (`host_audio_mute`).
  Nothing is heard twice and the stream has no gaps; a misprediction costs
  a few frames of sound made with the predicted pads (a bomb's fuse a few
  frames late) and a step at the frame after the rollback, as in GGRS's
  games. Sound only for confirmed frames would be exact but late by the
  latency (up to the window, 133 ms at 8) all the time, which the
  picture isn't. Checked: two peers with `--wav`, unpaced with 80 ms of
  latency (50 rollbacks of up to 8 frames each): the WAV files exactly as
  long as a lockstep run's of the same pads (959,760 samples), 40 of
  1,797 buffers different from it.
- **The stacks' dead bytes**: below a suspended context's stack pointer
  is what deeper calls left, which follows the host's history (a frame
  played and then rolled back) rather than the game's, and a later
  frame's stack slots that are never written (padding, half of an 8-byte
  slot holding a float, a slot for a branch not taken) keep it in the
  live part: two games in the same state then differ in a few stack
  bytes (the loopback harness's three-player rollback run found it; the
  game never reads them). So with rollback, and in the loopback harness,
  16 KiB below every stack pointer are cleared at each frame's boundary
  and after each restore (state.c's `host_state_scrub`, 10 microseconds).
- **Clock steering** (`steer`, paced matches): each peer's frame
  advantage over another (its frame less the newest that peer said)
  includes the one-way latency, which cancels in the difference of the
  two sides' advantages: half of it, averaged over about 32 frames, is
  how far this peer is ahead. A frame or more ahead of any peer, it
  plays each frame an eighth of a frame later until it isn't, so the
  peer that started first doesn't keep predicting more than the others.
  In the runs below it acts on 0-8 frames of 1800; with asymmetric
  latency it moves the peer with the shorter way out ahead, which shares
  the predicting.
- **Drawing**: frames played again aren't drawn; the picture is the next
  frame's, drawn from the corrected state. Nor is a frame not drawn shown
  (video.c: the window keeps the last one drawn, without running the
  VI's filter again over a framebuffer that hasn't changed: on the page
  with soft's VI that cost 3 ms a frame, 25 ms an 8-frame rollback). A paced two-peer match drawn
  by soft (900 frames, 50 ms) gave the same hashes as undrawn.

Measured (us, x86-64, this machine, 2026-12-04; the made-up players
change the stick every 16 frames and press A or B now and then, so a
mispredicted pad comes every few frames from each):

| | |
|---|---|
| four processes paced, delay 0, rollback 8, 50 ms one way (`lag=50`), 1800 frames | 3.6-4.4 rollbacks a second each, 3 frames at most at once, 1.0-1.2 ms a rollback, the worst 1.8-3.0 ms; no wait for the window; every confirmed hash the lockstep run's |
| the same with 120 ms and 10% loss | 3.8-4.4 a second, 8 frames at most (the window: 10-14 waits for it), 3.1 ms a rollback, the worst 4.6-5.3 ms |
| loopback 4, delay 0, rollback 8, latency 3 + 0-4 frames, 20% loss | 5 a second of play, the worst 3.5-6.2 ms |
| a frame played the first time, with its hash and (predicting) a snapshot | 0.25-0.35 ms undrawn |

So the worst rollback, the window's 8 frames, takes about 5 ms on this
machine: with gl-fast drawing the frame in a window it fits in 16 ms.

On the page (Chromium 158, headless, wasm32; "The page's transport" has
the matches): a frame played again 0.24 ms undrawn (node: 0.125), a
snapshot saved in 0.10-0.14 ms and restored in 0.06-0.09 ms, so an
8-frame rollback 2.8-3.6 ms on average and 4.7-6.4 ms at worst undrawn,
8 ms with gl-fast drawing on the GPU (the frame after it drawn on top).
That fits in 16 ms with room to spare, so the page's `rollback=auto` is
8 as natively; a smaller window there isn't needed (a slow machine's
page could take `rollback=4`, which halves the worst case).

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
| wasm32 (node 24; Chromium 158) | snapshot 3.7 MiB in about 70 regions (106 on the page); save 0.08-0.09 ms (0.10-0.14), restore 0.05-0.09 ms (0.06-0.09); a frame not drawn 0.13-0.2 ms (0.24) |

So a rollback of 8 frames costs about a restore and 8 undrawn frames,
saves and hashes: 2-4 ms (measured, "Rollback": 3-6 ms). Depth is not limited by the snapshot; the
budget is the last frame's drawing (gl-fast in a window). Smaller
snapshots, if they are ever wanted: the framebuffers and Z buffer (450
KiB, only drawn), the sbrk arena to a high-water mark.

## What is left

- **Phase 3's rough edges**: a room is one
  match (matchbox's `?next=N` isn't used; the page is reloaded for the
  next); the macOS package's transport is built by CI only, not run;
  Windows' is run here from zig's builds under wine ("WebRTC on
  Windows"), not CI's MSYS2 package itself, nor on Windows.
- **Phase 5's rough edges**: a spectator can't watch from the middle
  without the replay (no snapshot), nor be drawn while it catches up;
  the lobby screen's form doesn't take the page's other keys (ICE
  servers, `players=`: the command line's still); no chat.
- **Phase 4's rough edges**: the macOS package's rollback is run by
  nobody yet (CI's `--ctx-check` runs its switch; Windows x64's runs
  under wine: "WebRTC on Windows");
  the prediction is the last pad repeated (a stick's direction held, a
  button's press not foreseen); a rollback's corrected picture waits for
  the next drawn frame; the window is each peer's own (not in the hello:
  it doesn't change the game, only when a peer waits). Not tried across
  a real network or with a person at the pad yet.
- **Snapshots elsewhere**: done on Windows, macOS and WebAssembly
  ("Snapshots"); the musl builds on ppc, mips and armhf keep host
  threads (fiber_ctx.c has no switch for them).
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
4. **Rollback** (native and the page: done). Each peer predicts the missing inputs (repeat the last
   one), simulates ahead, and on a misprediction restores the snapshot and
   re-simulates. It needs (2) and (5) to be cheap: the snapshot size
   decides how many frames of rollback fit in 16 ms, so it is measured
   early.
5. **Lobby** (done: native and the page). Room codes over the signaling server, peer slots mapped to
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
  by all four controllers too, so the session covers them: the lobby
  only decides who plays, and the match starts at the boot, its menus
  played in the session (player 1's pad drives them).
