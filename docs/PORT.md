# Fuse64

Fuse64, a port of Bomberman 64 (Hudson, 1997) built from this
decompilation (`port/`, phase 6 of docs/ROADMAP.md). It compiles the
game's C as it is in `src/` with the host's compiler, links it with a
host layer (libultra, libaudio, the RSP and RDP, a window, sound, the
controller, the save) and runs it as an ordinary program. The model and
much of the code are DozerEncore's (a PC port of Blast Corps,
`../DozerEncore/port`, the same author's, AGPL-3.0: NOTICES.md says which
files come from it).

## Status

As of 2026-11-21:

| host | builds | how far it runs |
|---|---|---|
| Linux i386 (`-m32`) | yes | the legal screen, title, file select, the opening, the world select, the first stage played; battle mode against three CPU players: `test.py`'s four scenarios, in us, eu and jp (the references are this build's); us's seven scenarios and 77 stage runs under ASan and UBSan too |
| Windows i386 (zig `x86-windows-gnu`, under wine) | yes | the four scenarios are Linux i386's, in us, eu and jp |
| WebAssembly (emscripten), node | yes | the seven scenarios and the 77 stage runs are Linux i386's (the digest's hashes too), in us, eu and jp; the three TAS movies every frame the emulator's |
| WebAssembly, a page (`PORT_WASM_TARGET=web`) | yes | plays in a browser (headless Chromium, us, eu and jp: the legal screen, the opening, the attract demos), the ROM or a resource pack from a file picker, `?rom=` or `?pack=`, the save in IndexedDB; gl-fast scaled on WebGL 2 (us through the attract demos, eu and jp their opening, at full speed), soft without a GPU's |
| big-endian MIPS and PowerPC, mipsel, armhf (zig, qemu-user) | yes | the four scenarios are Linux i386's, in us, eu and jp; big-endian MIPS: the seven in eu and jp too, and stage runs ("Every stage") |
| Linux x86-64 | yes | the four scenarios are Linux i386's, in us, eu and jp ("Where pointers are 8 bytes"); under ASan and UBSan too, with the arena and with the host's malloc, in us, eu and jp: the seven scenarios and the 77 stage runs |
| Windows x64 (zig `x86_64-windows-gnu`, under wine) | yes | the four scenarios are Linux i386's, in us, eu and jp; us's seven |
| aarch64 (zig, qemu-user) | yes | the four scenarios are Linux i386's, in us, eu and jp |
| macOS (zig `aarch64-macos`, `x86_64-macos`) | cross-built, headless | not run: there is no Mac here ("Packages"); CI's `macos` job builds the app on one |

`port/tools/matrix.py` runs the ten hosts with the three versions and the
four scenarios ("The matrix"). Its last runs: the seven 32-bit hosts on
2026-11-14 (after the vertex fix in "Byte order"), the references in all
84; the three 64-bit hosts on 2026-11-15, the references in all 36;
Linux i386, WebAssembly, big-endian MIPS and Linux x86-64 on 2026-11-21
(after the soft reset, with the digest's hashes), the references in all 48.

The ROM build is unchanged by all of it: every change to `src/` is under
`TARGET_PC`, a macro that gives IDO the same text, or a type that gives it
the same bytes ("Source changes").

## Building and running

```
make VERSION=us extract                 # the port's generators read asm/ and assets/code.bin
cmake -S port -B build-port -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_C_FLAGS=-m32
cmake --build build-port
build-port/fuse64 baserom.us.z64           # the user's own ROM
```

Without `-m32` it builds for the host's 8-byte pointers (x86-64), the
game's structures laid out by their host types ("Where pointers are 8
bytes").

It needs clang (the overlays' sections: "Overlays"), CMake, Ninja,
Python 3 and, for a window and sound, SDL2 (32-bit: `lib32-sdl2`). The
build directory isn't `build/`, which `make clean` removes.
`-DPORT_VERSION=eu` or `jp` builds another version, from that version's
extract (CMake checks `.version`). Other options: `-DPORT_SDL=OFF`
(headless only), `-DPORT_SANITIZE=address,undefined`,
`-DPORT_HOST_MALLOC=ON` (the game's malloc the host's, for ASan; `PORT_HOST_MALLOC_EXACT=1` at run time: blocks of the size asked),
`-DPORT_ROM_FREE=OFF` (the ROM's data left in the executable: "The
ROM's data"), `-DPORT_NETPLAY=AUTO|ON|FETCH|OFF` (the netplay transport,
libdatachannel: "Netplay").

`fuse64 --help` lists the options: `--headless` (no window and no sound;
a virtual clock), `--deterministic`, `--frames N`, `--screenshot PREFIX`
and `--every N` (BMP files), `--input FILE` (a scripted controller in the
shift check's format, `tools/inputs`), `--replay FILE` (controller 1
from a gameplay digest, by the game's frame: "The gameplay digest"),
`--pads FILE` (all four controllers by retrace), `--players N` (how
many are plugged in), `--state-hash FILE` (the pointer-free state hash at
every frame), `--loopback SPEC` and `--rollback-test SPEC` (the netplay
harness: docs/NETPLAY.md, "What is built"), `--netplay SPEC` (an
online match: "Netplay"),
`--save-dir DIR` (the EEPROM file
`fuse64.<v>.eep`), `--wav FILE`, `--hash` (each retrace's picture
hash), `--vi-raw` (the color image as it is, without the VI: "The VI"),
`--renderer soft` (the microcode), `hle-sw` (the HLE front
end: "Graphics"), `gl` (the HLE front end drawn by OpenGL, offscreen,
exactly) or `gl-fast` (OpenGL's approximate path: "The OpenGL
renderer"); without it, a window's run is gl-fast with an enhancement on
(the default) and gl with none, and a headless, deterministic or replayed
one soft ("Which renderer"), `--scale N` (gl-fast's images at N times
the N64's resolution, 1 to 8; 3 by default with a window: "The
approximate path"), `--widescreen` (the 3D world to the window's shape,
on by default with a window), `--aspect W:H|window`, `--no-widescreen`
and `--no-hud-sides` (the HUD left in the middle: "Widescreen"), `--interpolation` (in-between images for a display
faster than the game, on by default with a window), `--no-interpolation`
and `--display-hz N|auto` ("Interpolation"), `--pack PACK` (a resource
pack in place of the ROM, as is a pack given as the ROM) and
`--no-hd-textures` (its higher-resolution textures not drawn:
"Resource packs"), `--no-scale` and
`--no-enhancements`, `--audio hle` (the audio microcode in C, the
default) or `lle` (the game's audio microcode on the RSP interpreter,
also `PORT_AUDIO_LLE=1`: "Audio"), `-v`. With a window the
keyboard (arrows, Z, X, C, A, S, Enter) and SDL's game controllers are
the controller, and F9 is the console's reset button
(`PORT_RESET=N[,N...]` presses it at those retraces; "The reset
button").

### Cross builds

`port/tools/cross-<arch>.cmake` (ppc, mips, mipsel, armhf, aarch64)
cross-compile with zig cc into static musl executables that qemu-user
runs (`cross-macos.cmake`: a macOS Mach-O, which nothing here runs:
"Packages") (`cross-zig.cmake` has how to get zig without root):

```
cmake -S port -B build-port-mips -G Ninja -DCMAKE_TOOLCHAIN_FILE=port/tools/cross-mips.cmake
cmake --build build-port-mips
port/tools/test.py same build-port build-port-mips --scenario legal
```

musl has no ucontext, so the threads and tasks there are fiber_ctx.c's
contexts on aarch64 (x86-64 and i386 too), and host threads elsewhere,
one running at a time (fiber_pthread.c). aarch64 is 64-bit ("Where
pointers are 8 bytes"); its static image is below 4 GiB, so a game
pointer plus 0x80000000 is a 32-bit number there (port_addr, memory.c).
For the build's `decls.json` the zig commands are run as the host clang's
(`ZIG_GLOBAL_CACHE_DIR` in the build directory if zig's own cache
fails).

### Windows

```
cmake -S port -B build-port-win32 -G Ninja -DCMAKE_TOOLCHAIN_FILE=$PWD/port/tools/cross-win32.cmake
cmake --build build-port-win32
port/tools/test.py run build-port-win32 --scenario legal   # under wine
```

A static i386 `fuse64.exe` by zig cc (`x86-windows-gnu`, MinGW-w64's
runtime as zig carries it), headless so far (no SDL in the cross build).
The game's threads and 530C0's tasks are fiber_ctx.c's contexts (a
switch of our own that also switches the TIB's stack bounds and the SEH
chain's head, so that snapshots can take them: docs/NETPLAY.md,
"Snapshots"; Windows' own fibers before), the tasks' setjmp is the
compiler's own (MinGW's i386 longjmp unwinds the SEH chain, which a task
switch must not), the soft reset's and the overlays' sections are lld's
grouped `.f64rd$`, `.f64od$`... between markers (port_reset_section.h,
port_ovl_section.h), and
`port_addr` takes the PE image's bounds (memory.c). test.py runs a `.exe`
under the build's emulator (wine).

With the netplay transport (libdatachannel built in, a static OpenSSL
for the target, run under nixpkgs' 64-bit wine: docs/NETPLAY.md,
"WebRTC on Windows"):

```
port/tools/win_openssl.sh x86_64        # ~/.cache/fuse64/openssl-win64 (x86: -win32)
cmake -S port -B build-port-win64 -G Ninja -DCMAKE_TOOLCHAIN_FILE=$PWD/port/tools/cross-win64.cmake \
    -DPORT_NETPLAY=FETCH -DOPENSSL_ROOT_DIR=$HOME/.cache/fuse64/openssl-win64 -DOPENSSL_USE_STATIC_LIBS=TRUE
port/tools/win_rtc.sh test              # test.py netplay, Windows x64 against Linux
```

`cross-win64.cmake` is the same for x86-64 (`x86_64-windows-gnu`), with
8-byte pointers ("Where pointers are 8 bytes"; LLP64's 4-byte `long`
changes nothing, the game's types being fixed widths). There the tasks'
setjmp is the CRT's with no frame (`_setjmp(buf, NULL)`, MinGW's
`__USE_MINGW_SETJMP_NON_SEH` setjmp, whose longjmp restores the registers
without unwinding), not the compiler's: on Win64 clang's
`__builtin_longjmp` puts back the frame pointer less the offset the
prologue gave it (`rbp` is `rsp` plus the frame's size there), so the
function that set the buffer restored xmm6-xmm15 (callee-saved on Win64)
and its locals from the wrong place, and a float the game kept across a
task switch came back 0 (9BFD0.c's fades: jp's legal screen differed from
retrace 179).

### WebAssembly

```
npm ci                           # once: the TypeScript compiler (package.json)
emcmake cmake -S port -B build-port-wasm -G Ninja
cmake --build build-port-wasm
node build-port-wasm/fuse64.js --headless --frames 300 baserom.us.z64
```

It runs under node (`-sNODERAWFS`: the ROM and the save are files), the
threads and tasks on emscripten's fibers (Asyncify). The link is `-O2`
(without it emcc runs no wasm-opt and Asyncify's instrumentation is about
fifty times slower), with DozerEncore's limit on Binaryen's inlining of
one-caller functions and the renderer left out of Asyncify
(`port/web/asyncify_remove.txt`): with them the node build runs about as
fast as the native one. What differs from the ELF build:

- The program's data starts at 256 MiB (`-sGLOBAL_BASE`), so that no
  pointer of its own looks like an N64 physical or segment address
  (port/src/memory.c), as the ELF builds' image base above 8 MiB does.
  A function's address is its slot in the table, which starts at 64 Ki
  (`-sTABLE_BASE`), so that the digest's pools write it as `*`, not as
  a small number (mdl's draw callbacks).
- The runtime's exit doesn't flush what libc still buffers: main closes
  the digest's file and flushes the others before it returns.
- wasm-ld has no absolute symbols: the segment and physical addresses the
  C names (`D_1000000`, `D_200000`) are proxies, 16-byte objects that
  `port_addr` and the renderer turn back into their numbers
  (gen_regions.py).
- clang takes no `#pragma clang section` for WebAssembly, so each overlay
  file is compiled through a wrapper that includes it between `#pragma
  clang attribute push(section)` and its pop (all of its variables in
  `fuse64o_<overlay>`; `const` is defined away there, as a const variable
  can't share the section).
- An indirect or cross-file call whose declaration disagrees with the
  definition (void against a value, a float parameter) is a link error or
  a trap. Declarations take the definition's type under `TARGET_PC`
  (`PORT_RET`), and a `void` function whose callers use its value returns
  `port_v0` (67 functions; "Source changes").

### The page

```
npm ci                           # once: the TypeScript compiler (package.json)
emcmake cmake -S port -B build-port-web -G Ninja -DPORT_WASM_TARGET=web
cmake --build build-port-web     # fuse64.html, .js, .wasm: serve the three
```

The page's own JavaScript is TypeScript, compiled by tsc in the build
(`port/CMakeLists.txt`'s `fuse64_tsc`, into `BUILD/web-js`; strict,
`port/tsconfig.base.json`): the page's script, `port/web/shell.ts`, put
into `port/web/shell.html`'s `<script>` (`port/web/inline_script.cmake`:
the page stays one file); the host's calls into the page or node, emcc
`--js-library`s linked into every WebAssembly build, the page's and
node's (`port/host/web`: `audio_web.ts`, audio.c's AudioWorklet;
`host_web.ts`, main.c's waits for the page's turn and node's exit,
gfx.c's WebGL 2 probe, saves.c's IndexedDB sync, netlobby.c's form);
and the netplay transport's, `port/net/web/rtc_web.ts` (docs/NETPLAY.md,
"The page's transport"). The C has no JavaScript of its own (no `EM_JS`
or `EM_ASM`: CI fails on one): it declares each function `extern` and
the library defines it (`addToLibrary`, with `__deps` for the runtime's
functions it uses, `__async: 'auto'` for one the program sleeps in,
Asyncify; the runtime's globals are declared in `port/web/emscripten.d.ts`
and `port/net/web/emscripten_library.d.ts`). `npm run typecheck` checks
them and the headless checks (`port/tools/web_*.mts`, which node runs as
they are: node 22.18 or later strips the types). The tsc is `npm ci`'s,
in `node_modules` at the repository's root; every WebAssembly build
needs it (and node, which emcc needs anyway), a native build neither.

`port/web/shell.html` (after DozerEncore's): the ROM from a file picker, or
`?rom=URL` (your own copy on your own server), kept with the save in
IndexedDB (IDBFS at `/save`), or a resource pack the same ways (the
picker, `?pack=URL`; "Resource packs"); `?args=` adds options (`-v`), `?env=`
environment (`?env=PORT_NO_DRAW=1,PORT_AUDIO_SKEW=1.001`). SDL2's canvas,
keyboard and game controllers. The sound goes to an `AudioWorklet` of
the port's own (audio.c, DozerEncore's: "Audio", "The page's sound"): the
browser's audio thread plays the game's samples from a ring, at the DAC's
rate, steered against the drift between the page's clock and the device;
where the page has none (no secure context: plain HTTP from another host
than localhost) through SDL's WebAudio, a `ScriptProcessorNode` whose
callback runs on the page's thread between the loop's turns (1024-sample
buffers). The page resumes a suspended `AudioContext` on any key or
click. The loop gives the page its
turn after a retrace when it hasn't had one for 12 ms (the next animation
frame, or a timer on a hidden page: main.c's `wait_display`), so a game
that is behind doesn't hold the tab. Checked in headless Chromium
(scratch: a Playwright script) through the legal screen, the opening and
the attract demos at full speed. `port/tools/web_audio.mts` plays the
page in headless Chromium (Playwright's `playwright-core`, muted) and
prints the sound's underruns and queue every 5 s, and the game's speed
(the checks find `playwright-core` in `npm ci`'s `node_modules`, or where
`PLAYWRIGHT_CORE` says).

It draws with the GPU, as a window does: gl-fast scaled on the canvas's
WebGL 2 context (`-sMIN_WEBGL_VERSION=2`, the window's context through
SDL; "WebGL 2" in "Graphics"), so without `?args=` the page runs `gl-fast
--scale 3 --widescreen`. Where the browser has no WebGL 2, or its WebGL 2
is drawn by the CPU (SwiftShader, llvmpipe: gfx.c's `host_gfx_webgl` asks
a canvas of its own, "gfx: WebGL 2: ..." in the console), and for
`--renderer gl` or gl-fast at 1x, which ES 3.0 can't draw, the page's
renderer is soft. Interpolation is off: the browser doesn't tell SDL the
display's rate, so the page takes 60 Hz; `?args=--display-hz 120` (the
display's) turns it on. `Module._host_retraces()` gives the retraces so
far, for a script's speed.

Measured in headless Chromium 158 on the host above (2026-12-03, us, 6 s
of the opening at retrace 1200; the self time a CPU profile gives the
page's thread):

| the page | retraces/s | the page's thread busy |
|---|---|---|
| soft (before; and now with SwiftShader's WebGL) | 60.0 | 52-57%: rdp_tri 17-21%, rsp_run 7%, the rasterizer's row 6%, gfx_texel 4-5%, port_image_off 4%, the audio's sample 3% |
| gl-fast, 3x, 8 samples, widescreen (the GPU: ANGLE on Vulkan) | 60.0 | 11-13%: readPixels 2% (gl_texture_source's read-back, at once), the HLE front end and the audio the rest |
| the same with `--display-hz 120` (interpolation) | 60.0 | 21% |

So a machine at a fifth of this one's speed still keeps up on the GPU, and
soft's 85% in the RDP (the node build's profile) is gone. SwiftShader can't
run gl-fast at all: its GPU process stops (exit code 133) in the first
frames, even at 2x with 2 samples and 4:3 (and it isn't Chromium's
fallback for WebGL any more without `--enable-unsafe-swiftshader`), hence
the CPU's WebGL is soft's.

"Online match" under the ROM's buttons joins an online match ("Netplay"
below): a room code (New room makes one up), the signaling server and a
name, then Host, Join or Watch, or `?room=` and `?server=` in the
address (the form shows the address to give the others); the last ones
are kept in `localStorage`. The lobby then shows under the picture: who
is in, "Play as" (any, a player, a spectator), Ready, and the host's
Start. `?np=KEY=V,...` adds SPEC keys (for tests).

### Netplay

An online match (docs/NETPLAY.md, phases 3 to 5):
rollback, or delay-based lockstep, over WebRTC data channels, natively, in the packages
and on the page, all in one match. The page's transport is the browser's
(port/net/web: libdatachannel's C API over its `RTCPeerConnection` and
`WebSocket`; docs/NETPLAY.md, "The page's transport"), built in whenever
the target is the page (`PORT_NETPLAY` AUTO, ON or FETCH; OFF leaves it
out), its form "Online match" ("The page"). Natively it needs
[libdatachannel](https://github.com/paullouisageneau/libdatachannel)
(MPL-2.0, NOTICES.md), which CMake takes from the system
(`-DPORT_NETPLAY=AUTO`, the default: its `LibDataChannel` CMake package
if it finds one: nixpkgs' `libdatachannel`, say, with
`-DCMAKE_PREFIX_PATH` at its `-dev` output; `ON`: the system's or fail) or fetches at `PORT_LIBDATACHANNEL_TAG` (v0.24.1) and builds into
the executable (`-DPORT_NETPLAY=FETCH`: git and the network at the
configure, a C++ compiler, OpenSSL's headers; checked: a fetched build
and one with nixpkgs' library play a match together). Without it the build has
no transport (`--netplay` says so; the loopback harness needs none).
A fetched build links the C++ runtime statically on Linux
(`-static-libstdc++`), and CI's packages OpenSSL too
(`-DOPENSSL_USE_STATIC_LIBS=TRUE`): the executable then needs nothing
more of the system than before ("Packages"). The fetched sources'
licenses go to `BUILD/licenses`, which the packages carry.

The peers meet in a room of a signaling server that speaks
[matchbox](https://github.com/johanhelsing/matchbox)'s protocol. By default
that's `wss://netplay.doridian.net/fuse64` (FoxDen's, which also answers
STUN at `stun:netplay.doridian.net:3478`). `server=` names another:
`matchbox_server` as it is (checked with 0.15.0), or
`port/tools/signal_server.py`, a stand-in in Python's standard library
(`--host`, `--port`, default 127.0.0.1:3536). One player hosts a lobby
and the others join it by its code (docs/NETPLAY.md, "The lobby"):

```
fuse64 --netplay room=new,server=ws://HOST:3536 baserom.us.z64        # logs the room's code
fuse64 --netplay room=CODE,server=ws://HOST:3536 baserom.us.z64       # each other player
fuse64 --netplay room=CODE,server=ws://HOST:3536,watch=1 baserom.us.z64  # a spectator
fuse64 --online baserom.us.z64                                        # the window's form asks
```

In a window, without `room=` (`--online`, or `--netplay` with other keys
but no room), the lobby screen's form asks first, the page's Online match
form natively: the room's code (New room makes one up), the signaling
server (`server=`, else the last one, else `wss://netplay.doridian.net/fuse64`), a
name, then Host, Join or Watch. Keys type in it (Tab and the arrows
move, Enter goes on, Ctrl+V pastes), a controller's A on a field opens
an on-screen keyboard; Escape quits. The last room, server and name are
kept in `netplay.txt` in the player's data directory (where
`rom-path.<v>.txt` is: "Packages"), or `--save-dir`'s; Leave in the
lobby, or a refusal, comes back to the form. Headless, `room=` is still
needed.

The log shows the roster as it changes; on a terminal the lobby takes
`ready`, `wait`, `slot N`, `slot any`, `watch` and `start` (the host's,
once every player is ready). In a window the lobby screen
(port/host/netscreen.c; docs/NETPLAY.md, "The lobby") is drawn instead
of the game's picture until the start, the page's panel natively: the
room's code (C copies it to the clipboard), the roster, Play as, Ready,
the host's Start, Leave, the status and refusals; arrows, the d-pad or
the stick move, Enter or A choose, R/Y ready, S/Start start, Escape
leaves. It is a picture of the port's own with a 5x7 font of our own
(nothing of the ROM's: `rom_free_check.py` stays at 0), shown with every
renderer the window can have (soft and hle-sw through SDL's renderer,
gl and gl-fast through the window's context, scaled and widescreen:
pillarboxed at 4:3). In the match `overlay=1` (or F3) shows a box at
the picture's top left: the player, the frame, the input delay and
rollback window, the rollbacks and how many frames were predicted, each
other player's round trip (its two frame advantages added: in 60ths of
a second, so about 17 ms more than the network's on one machine) and
frame advantage, and the waits for a pad; off by default. The keys: `host=1` (host a room with a code
of one's own; `room=new` implies it), `start=N` (the host starts once N
players are in and ready), `slot=K|any|watch`, `ready=0` (not ready until
`ready` is typed), `name=`, `late=watch|refuse` (a peer coming after the
start watches or is refused, exit 3; refused by default), `leave=cpu|end`,
`screen=0` (no lobby screen in a window), `overlay=1`.
If the host leaves before the start, the lowest id of the rest hosts the
lobby (each player keeps its slot) and starts it by its own `start=N`,
Start or `start`. A player who leaves the match is handed to the game's
CPU; when it was player 1, the menus that read controller 1 alone (the
mode menu, say) take the lowest-numbered player's pad still in, while
battle's screens between rounds take every player's anyway.
For the tests, `PORT_LOBBY_KEYS="TOKEN ..."` pushes window events into
the lobby screen and its form, one script for both (keys `up`, `down`,
`left`, `right`, `ok`, `ready`, `start`, `copy`, `any`, `watch`, `1`-`4`,
`esc`, `tab`, `bksp`; a controller's `pad-a`, `pad-b`, `pad-y`,
`pad-start`, `pad-back`, `pad-up`... ; `text:ABC` types ABC, no spaces or
commas; `@N` waits for N in the roster, `+MS` for MS ms), `PORT_LOBBY_SHOT=PREFIX` writes the window as
presented each time the screen changes (`PREFIX_NN.bmp`),
`PORT_LOBBY_HOLD=MS` shortens a refusal's 10 s, and
`PORT_WINDOW_SHOT=N:FILE` writes the window at retrace N (the game's
picture with the overlay). With SDL's `dummy` video driver (soft) or
`offscreen` (EGL: gl and gl-fast too) nothing is shown; `test.py
netplay`'s "lobby screen" runs a host so, and its "lobby form" two peers
through the form.
With `players=N` there is no lobby: each player runs

```
fuse64 --netplay room=NAME,server=ws://HOST:3536,players=2 baserom.us.z64
```

with the same room, the same `players` and `delay`, and the same ROM. Each
peer connects to every other one directly (ICE: `stun:netplay.doridian.net:3478`
by default to find its public address, `ice=URL` for others, a TURN
server as `ice=turn:USER:PASS@HOST:PORT`; `ice=none` on one network).
Each sends the others a hello: the ROM's game code and SHA-1, the save's
SHA-1, the players, the input delay, its player, the first frame's
retrace; any difference and every peer refuses the match (exit 3). The
players are numbered by the server's ids (`player=auto`) or each says its
own (`player=K`, every peer then). Every peer plays from a blank save,
never written (`save=own`: each its own, which must then be the same),
with `players` controllers plugged in.

The match runs the virtual clock (`--deterministic`'s) one frame at a
time, `host_frame`, paced to the retrace rate in real time: a frame once
it is due. With rollback (`rollback=W`, the frames it may run ahead of
the pads; `auto`, the default, is 8 where the build can take snapshots,
every package's and the page's, and 0 elsewhere: host threads,
`PORT_THREADS=pthread`) the pads that haven't come are predicted (each
player's last, repeated) and, when they come and differ, the state from
before the first wrong frame is restored and the frames since played
again at once, not drawn and not heard (their sound was heard when they
were first played); W frames ahead it waits for the pads. With
`rollback=0` (delay-based lockstep) it waits for every player's pad. The
input delay (`delay=N`, 0 allowed) hides that much latency without a
rollback: with rollback a small one (0 to 2) is the usual choice, with
lockstep one above the latency. Behind, it catches up by at most four
frames, those not drawn but the last (the game's state is the same drawn
or not), and a peer ahead of the others by a frame or more slows by an
eighth of a frame a frame until it isn't (`steer=0`: not). With a window the local pad is the keyboard or the first game
controller (`pads=live`), the renderer and the enhancements are the
window's, without interpolation (whose display clock is the loop's), and
F9 (the reset button) is off: it would be one console's. Escape or closing
the window ends the match for that player; the others hand it to the
game's CPU at a frame they agree on and play on (`leave=end`: they stop,
exit 2; docs/NETPLAY.md, "A player who leaves"). A spectator (`watch=1`)
replays the confirmed frames from the first one, catching up undrawn,
and checks each frame's hash. Each confirmed frame's state hash (every player's pad for it
in) goes to the peers with the inputs, and a difference ends the match
(exit 1, "DESYNC"). At the end each peer logs its rollbacks: how many, a
second, the frames played again and the worst one's time.

The rest of SPEC's keys (port/host/netmatch.c's comment): `delay=N`
(frames, default 3), `frames=N` (end after N), `wait=S` (give up if the
match hasn't begun in S seconds), `hashes=FILE` (each confirmed frame's
state hash, as `--state-hash`), `pads=gen` (the loopback harness's scripted players:
player 1 `--input`'s script, the others made up; the default headless),
`seed=`, `from=`, `pace=0` (frames as fast as the pads come), `draw=0|1`,
`loss=P` (drop P% of the packets sent), `lag=MS` (hold them MS ms
first: latency, to try rollback on one machine), `log=N` (libdatachannel's log,
0 to 6), and the checks' `die=F` (exit at frame F, to test a player
leaving), `diedecide=1` (exit as the decider, a leaver's decision sent
to one player), `dielobby=MS` (leave the lobby MS ms in) and
`script=1` (play `--input`'s script whatever the player). The loopback harness takes `rollback=W` too (`--loopback`,
docs/NETPLAY.md). `test.py netplay` plays matches between processes over it
("Testing", docs/NETPLAY.md "The match over WebRTC"), and
`port/tools/web_netplay.mts WEB_BUILD NATIVE_BUILD ROM` matches between
pages in headless Chromium and native peers (its comment has the
options; docs/NETPLAY.md, "The page's transport"):

```
node port/tools/web_netplay.mts build-port-web build-port-rtc baserom.us.z64 --ref --pages 2 --natives 2
node port/tools/web_netplay.mts build-port-web build-port-rtc baserom.us.z64 --lobby --ref --natives 2 --watchers 1
node port/tools/web_netplay.mts build-port-web build-port-rtc baserom.us.z64 --lobby --pages 2 --natives 2 --die 1500
```

(`--lobby`: the first page hosts a new room through the form and starts
it; `--watchers`/`--page-watchers` add spectators; `--die F` kills the
last native at frame F, and every peer must hand it to the CPU.)

The page is served from https on GitHub Pages, where the browser takes
only a `wss://` signaling server (TLS in front of matchbox_server or
signal_server.py, a reverse proxy's, say); a page served from localhost
can use `ws://` on localhost.

### Packages

```
cmake -S port -B build-port-pkg -G Ninja -DCMAKE_C_COMPILER=clang   # x86-64, with SDL2
cmake --build build-port-pkg --target appimage                      # build-port-pkg/fuse64-us-x86_64.AppImage
```

`port/tools/appimage.py BUILD` (the `appimage` target), after
DozerEncore's package: linuxdeploy makes the AppDir from the executable,
`port/res/fuse64.desktop` and `fuse64.png` (the port's own icon), with
`LICENSE` and `NOTICES.md` in `usr/share/doc/fuse64`; SDL2 and libepoxy
and what they link go in, libGL and the system's base libraries stay the
host's (linuxdeploy's exclude list). Where SDL2 is sdl2-compat, which
loads SDL3 by name at run time, `libSDL3.so.0` is added by hand. The
script refuses a cross, headless, sanitized, scattered or `PORT_ROM_FREE=OFF`
build; it runs `rom_free_check.py --max 0` on the executable before
linuxdeploy and on the AppDir's copy after it (its patchelf and strip
rewrite the file), then the AppImage, extracted, with `--help` and, with
the version's ROM, 60 retraces headless. linuxdeploy is `--linuxdeploy`,
`$LINUXDEPLOY`, the PATH's, or its continuous release fetched once into
`~/.cache/fuse64`; it runs extracted (`APPIMAGE_EXTRACT_AND_RUN`), so
building needs no FUSE. The AppImage needs the glibc it was built
against or a newer one, so a package for others is built on an old
distribution (DozerEncore's on Ubuntu 22.04; CI's, "Releases"). Built
and tried here (us, 2026-11-27, x86-64): `rom_free_check.py` nothing
before and after linuxdeploy, `--help`, 60 retraces with the ROM; 4.2 MB,
with SDL2, SDL3 (the host's SDL2 is sdl2-compat) and libepoxy inside.
Without the ROM (CI) the script skips its `rom_free_check.py`: the build
from the snapshot has checked itself ("The snapshot"). Its check takes
the build's objects (`--objects BUILD/CMakeFiles`, as the build's own
gate), so that a library's bytes that are the ROM's by chance aren't
counted: static OpenSSL's hex digits (`Hex`, "0123456789ABCDEF" and
zeros) are libultra's `_Litob`'s.

**The netplay transport** ("Netplay"): CI's Linux, Windows and macOS
builds fetch libdatachannel (`PORT_NETPLAY=FETCH`) and link it with
OpenSSL statically (Ubuntu's `libssl-dev`, MSYS2's `openssl`,
Homebrew's `openssl@3`), so every package plays online; each checks that
the build has it (`PORT_HAVE_RTC`), and each carries the licenses of
libdatachannel, libjuice, usrsctp, plog and OpenSSL. Checked here
(2026-12-04): the Linux job in `port/tools/ci/linux.Containerfile`'s
image (Ubuntu 22.04, clang 18, now with `libssl-dev` and git), its
AppImage's executable needing no libssl and no libstdc++ (8.5 MB),
`rom_free_check.py` with the build's objects nothing; its AppDir's
fuse64, run in the container, played 2000 frames against a native
build here, the hashes the same. The macOS job's transport is CI's
alone (rtc.c and netmatch.c compile for `aarch64-macos` with zig against
libdatachannel's headers; nothing linked or run). Windows': zig's builds
take it the same way (`PORT_NETPLAY=FETCH`, OpenSSL cross-built by
`port/tools/win_openssl.sh`), and `port/tools/win_rtc.sh` plays them
under a 64-bit wine from nixpkgs against each other and against Linux,
every check of `test.py netplay` (docs/NETPLAY.md, "WebRTC on Windows"). This machine's binfmt_misc takes AppImages for its own
appimage-run, which the container doesn't have, so running an AppImage
there needs a copy with the magic bytes (`AI\x02` at byte 8) zeroed.

On Windows the executable is one file: `PORT_STATIC` (on by default
there) links SDL2's static library and libepoxy's (`EPOXY_PUBLIC` made
`extern` for it), and MinGW's runtime is static already. `--help` (every
build) names the release, `-DPORT_RELEASE=<tag>` ("Releases").

**macOS** (arm64; **not run on a Mac yet**): CI's `macos` job makes
`Fuse64.app` in a `.dmg`, as DozerEncore's: `port/res/Info.plist`
(`@VERSION@` the tag's, macOS 11 or later), the icon made from
`fuse64.png` by `sips` and `iconutil`, SDL2 built from source and linked
in (`PORT_STATIC`; Homebrew's `sdl2` is sdl2-compat, which loads SDL3 at
run time), Homebrew's libepoxy in `Contents/Frameworks` (dylibbundler),
the licenses in `Contents/Resources/licenses`, signed ad hoc, not
notarized (Gatekeeper asks the first time: right-click, Open). What macOS
changes in the build:

- **The overlays' sections** (port_ovl_section.h, gen_overlays.py): a
  Mach-O section's name is 16 bytes at most and in a segment, so there
  they are `__DATA,f64d_BB_EE` and `__DATA,f64b_BB_EE`, their bounds the
  linker's `section$start$`/`section$end$` names (`PORT_OVL_ID`, the
  overlay's `BB_EE`, from CMakeLists.txt). With every overlay's two the
  executable has about 206 sections; Mach-O's symbols number them in a
  byte (255 at most), so SDL2's own (Objective-C's) still fit.
- **The threads**: fiber_ctx.c's contexts (ucontext is deprecated there,
  and not looked for), so snapshots, rollback and the soft
  reset are there; the reset's sections are `__DATA,f64rd` and `f64rb`
  (port_reset_section.h), their bounds the linker's `section$start$`
  names. `--ctx-check` in CI's job is their only run on a Mac.
- **OpenGL** only in the window: macOS has no EGL, and libepoxy no
  `epoxy/egl.h` there (gfx_gl.c), so no headless `--renderer gl`; the
  window's context is 4.1 core, forward-compatible (video.c), and the
  renderer takes its fallbacks (no texture barrier: blits).
- **The ROM** (romfind.c): osascript's `choose file`, the kept path and
  the save in `~/Library/Application Support/Fuse64` (SDL's).
- libepoxy is the runner's Homebrew bottle, built for that macOS (26):
  macOS 11 is what our code and SDL2 are built for, not tried.
- **The link** is LLVM's `ld64.lld` (Homebrew's `lld`, which CMake
  insists on there): Apple's own (ld-prime) asserts "custom section index
  overflow" on the overlays' 190 sections (port_ovl_section.h).

Checked from Linux (2026-11-27), with zig 0.17 (`port/tools/cross-macos.cmake`:
zig carries macOS's libc headers and libSystem's stubs): the headless
build (`PORT_SDL=OFF`, no Apple frameworks here) links for
`aarch64-macos` and `x86_64-macos` (zig's linker; ld64.lld links the same
objects too), and `rom_free_check.py --max 0` finds nothing in either or
in the two as one universal file ("The ROM's data"); with SDL2
2.32.10's headers (its `SDL_config_macosx.h`) and libepoxy's, every object
compiles with `PORT_HAVE_SDL` and `PORT_HAVE_GL`, and linked with
ld64.lld against libSystem's stubs nothing is undefined but SDL's and
libepoxy's names. Not checked: Apple's clang (cdata.py runs its AST and,
as the i386 probe, an ELF compile with it), ld64, the app, its window,
sound and dialog.

The zig build's `decls.json` is the host clang's ("Cross builds"), so
it missed what CI's first macos run (2026-11-28) hit:
decls.py's 32-bit layouts were the compiler's `-m32`, which Apple's
clang on arm64 takes as armv4t, and which CMake's `-arch arm64` then
overrides, so the N64 sizes came out arm64's (gen_digest_pools.py:
"UnkObj is 104 bytes on the N64, the pool's stride 0x50"); and the
variables' sizes were `nm -S`'s, which a Mach-O object has none of. Now
the 32-bit layouts are i386's whatever the host (the command's target,
`-arch`, `-isysroot` and deployment flags left out; the system's
headers only on Linux, else freestanding), and the sizes are the
probe's records'. Checked by the Linux build's compile commands as
Apple's clang would run them (`-target arm64-apple-macos11 -arch arm64
-mmacosx-version-min=11.0`, zig's darwin headers as the SDK): before,
CI's error; after, `regions.c`, `asm_data*.c` and `digest_pools.c` are
the Linux build's byte for byte, and `decls.json` the same on Linux and
in the zig build as it was.

```
cmake -S port -B build-port-macos -G Ninja -DCMAKE_TOOLCHAIN_FILE=$PWD/port/tools/cross-macos.cmake
cmake --build build-port-macos            # (-DPORT_ZIG_TARGET=x86_64-macos.11.0 for Intel)
port/tools/rom_free_check.py build-port-macos/fuse64 --objects build-port-macos/CMakeFiles --max 0
```

**The ROM** (`port/host/romfind.c`, DozerEncore's): a package is
started from its icon, with no arguments and no telling what the working
directory is. With no ROM on the command line, none by the default's
name (`baserom.<v>.z64`) in the working directory, and a window to come,
the port takes the ROM it was given before (`rom-path.<v>.txt` in the
player's data directory, `SDL_GetPrefPath`: `~/.local/share/Fuse64`,
`%APPDATA%\Fuse64`, `~/Library/Application Support/Fuse64`), or asks
with the system's file dialog (Windows' open dialog, osascript's `choose
file` on macOS, zenity or kdialog on Linux), or, with none of those, a
window of its own that takes the ROM dropped on it (what it wants in its
title: there is no font in the port). A ROM is taken only if it is this
version's and gives the build its data (`host_rom_fill_check`: the asm
data's bytes, by their checksum, nothing written), or a resource pack
of this version ("Resource packs"); another is refused with a message
box and it asks again. The save then goes in the
data directory too, unless `--save-dir` says otherwise. A fatal error
while finding or loading the ROM is also shown in a message box. Headless
runs, and runs given a ROM, are as before. Checked with a scripted
zenity, SDL's offscreen video and a data directory of its own (us): the
eu ROM refused and asked again, a `.v64` taken and kept, the next run
taking it without a dialog, a cancelled dialog the fatal message, a ROM
on the command line no dialog and the save in the working directory.

### The snapshot

The port builds without the ROM, for us, from `port/snapshot/us`
(committed, 103 KB in 4 files, `cdata.json` 52 KB), as CI builds it. It holds what the build
otherwise reads of the extract (`asm/`, `assets/code.bin`, the N64 link's
map), and none of the ROM's bytes; nothing in it depends on the target or
the compiler:

- `asm_data.json`: asm2c.py's reading of main_code's microcode
  (src/ucode/: five labels of bytes), the labels, their places and sizes,
  with no datum (the format is the one from when `asm/data` was read). The
  microcode is zeros in the C in every build, and a table in
  `asm_data_fill.c` (`port_asmfill`: each run's place and where in the
  code image it comes from) fills it from the player's ROM ("The ROM's data"), checked by an
  FNV-1a checksum of the values for each pointer size (two 64-bit sums of
  about 25 KB each: they tell this ROM from another and say nothing of a
  value).
- `zerojump.json`: gen_zerojump.py's, the ZeroJump stubs and the asm
  data's tables of symbolic words (numbers in them are zeros there too).
- `undefined_syms.txt`: the extract's fixed addresses (gen_regions.py's).
- `cdata.json`: cdata.py's, for each of the game's C files with data,
  each variable's name, its place in the code image, how many values it
  has and which are left as they are, and each string literal's place
  and size. With the C (the AST and the i386 probe give each value's
  place in the variable and its width), it is the same tables as from
  the extract; the counts are checked, so a C file changed since fails
  its build rather than take the wrong bytes.

`port/tools/snapshot.py` makes it, with the ROM, after `make VERSION=us
extract` and `make VERSION=us` (cdata.py reads the map): it builds
linux-x86_64 and wasm32 (the two pointer sizes, for the checksums; and
any `--target`) from the extract into `build/snapshot-<target>`, checks
that their `cdata.json` are the same, writes the files, runs
`rom_free_check.py --all --max 0` on each file (the binaries have their
post-link check: "The check"), and with `--check` builds each
target again from the snapshot in the same directory and compares the two
binaries (a PE's link time aside):

```
EMSDK=~/emsdk python3 port/tools/snapshot.py --check [--target linux-aarch64 --target windows-x86_64]
```

Run it again whenever the extract's output or the game's C's data
changes (a build from a stale snapshot fails at a count, or at the fill's
checksum).

CMake uses the snapshot when there is no extract (`.version`), or when
asked (`-DPORT_SNAPSHOT=ON|OFF`). Checked (us, 2026-11-27): `snapshot.py --check`:
linux-x86_64's and wasm32's binaries from the snapshot are the same files
as from the extract, and their `cdata.json` the same; `rom_free_check.py
--all --max 0` finds nothing in the snapshot's files. From the snapshot,
CI's clang 18 x86-64 build (in the Containerfile's image) and a clang 23
i386 build: `rom_free_check.py --max 0` (no `--objects`) finds nothing,
and test.py's seven scenarios give the references.

The snapshot before this one had each target's "strip units", what a
post-link strip took out of that target's binary, with hashes to find
them again: those depended on the compiler's layout (CI's arm64 and
MSYS2 builds would have failed their strip), and a one-word unit's
64-bit hash could be inverted by trying the 2^32 words. Neither is so
now: the snapshot has places and counts, and the only hashes of the
ROM's data are the two aggregate checksums.

### Releases

`.github/workflows/build.yml`, on every push and pull request, builds from
the snapshot alone (no ROM, none in any artifact):

| job | runner | what |
|---|---|---|
| `linux` | `ubuntu-22.04`, `ubuntu-22.04-arm` | apt.llvm.org's clang 18 and lld (`port/tools/ci/linux.Containerfile` is the same), then `appimage.py`: `fuse64-x86_64.AppImage`, `fuse64-aarch64.AppImage` |
| `windows` | `windows-latest`, MSYS2 CLANG64 | `PORT_STATIC` (SDL2 and libepoxy linked in), checked to need no CLANG64 DLL and to start (`--help`): `fuse64-windows-x86_64.exe`, and `fuse64-licenses.zip` (LICENSE, NOTICES.md, SDL2's, libepoxy's and winpthreads' licenses) |
| `macos` | `macos-26` | DozerEncore's app in a dmg ("Packages"): SDL2 2.32.10 built from source and linked in, Homebrew's libepoxy in the bundle (dylibbundler), signed ad hoc, not notarized; checked to have SDL and OpenGL and to start (`--help`): `fuse64-macos-arm64.dmg` |
| `web` | `ubuntu-24.04`, emsdk `EMSDK_VERSION` | the page (`PORT_WASM_TARGET=web`): `fuse64-web.zip`, and on `main` the Pages artifact (`fuse64.html` as `index.html`, `.js`, `.wasm`) |
| `pages` | | on a push to `main`: deploys the page to GitHub Pages (the repository's Pages source must be GitHub Actions) |
| `release` | | on a `v*` tag, once the others pass: creates the tag's release if there is none (`gh release create --verify-tag --generate-notes`) and uploads every artifact to it (`--clobber`, so a re-run replaces them) |

A release is a tag: `git tag v0.1.0 && git push origin v0.1.0`. On a tag,
every build gets `-DPORT_RELEASE=<tag>` (CMake checks it is a tag's name),
which `--help` prints (`Fuse64 v0.1.0, a port of Bomberman 64`); other
builds say `(no release)`. A build from the snapshot carries none of the
ROM's data whatever its compiler ("The ROM's data"); the check needs the
ROM, so CI can't run it, and the AppImage script's skips it there. `ci.yml` (the
decompilation's tools, without a ROM) is unchanged.

Checked locally (2026-11-27): actionlint 1.7.12 with shellcheck (no
errors; SC2086 notes as in DozerEncore's), the linux job's build in
`port/tools/ci/linux.Containerfile` (x86-64) (build, `appimage.py` with linuxdeploy, on a tag), the web job's
with emsdk 6.0.10 (the page's three files). On GitHub every job passes
(2026-12-03, releases v0.2.0 and v0.2.1): the Windows, arm64 and macos
builds, the Pages deploy (the page played from there) and the release
upload.
The macos job's steps are DozerEncore's, which pass on `macos-26` there
(its run of 2026-11-16: the SDL2 build, `sips`/`iconutil`, dylibbundler,
`codesign`, `hdiutil`); what is Fuse64's own was checked from Linux as far
as that goes ("Packages", macOS): the Mach-O build (zig), its host code
against SDL2 2.32.10's macOS headers, `Info.plist` (plistlib). The job
now passes on GitHub (Apple's clang through cdata.py, ld64, the app
started with `--help`); not run: the app itself on a Mac.

## Testing

`port/tools/test.py run BUILD` runs the build headless and deterministic
from a blank save through scenarios and compares what it gives with
`port/tools/test_refs.json`: a digest of the picture at every retrace
(and checkpoints every 300, so that a difference says when it began), the
sound (`--wav`) and the EEPROM file.

| scenario | retraces | input |
|---|---|---|
| legal | 300 | none |
| menus | 3000 | tools/inputs/menus.txt |
| battle | 6000 | tools/inputs/battle.<v>.txt |
| story | 12000 | menus.txt (`--scenario story`: the first stage) |
| warp-stage | 5000 | port/tools/inputs/warp.<v>.txt from story.<v>.eep, `PORT_WARP=80` (Red Mountain's second stage) |
| warp-boss | 5000 | the same, `PORT_WARP=141` (Rainbow Palace's last boss) |
| warp-battle | 6000 | battle.<v>.txt, `PORT_WARP=151` (the eighth battle stage) |

`--save` records them. `test.py same A B` compares two builds' runs with
each other (a cross build under qemu, a sanitized build, the WebAssembly
build against x86). `test.py netplay BUILD [BUILD...]` runs the netplay
harness and replays its recorded pads on each build (docs/NETPLAY.md,
"The loopback harness"), and with the WebRTC transport plays matches
between processes of the first build through port/tools/signal_server.py
("Netplay"). `--renderer R` and `--audio A` pass the build's
own options (the references are `soft`'s and `hle`'s), `--keep DIR`
keeps each run's sound as `DIR/<v>-<scenario>.wav`. Recorded: legal, menus, battle and story in us, eu
and jp (on Linux i386; eu's and jp's story checked by screenshots
every 500 retraces: the opening, the world select and the first stage
played, as us's). The renderer's check ("Graphics", 2026-11-16) changed
every framebuffer digest of the seven scenarios in all three versions
(the sound and the EEPROM stayed); they were recorded again on i386, and
x86-64 gives the same; the microcode on the RSP interpreter (2026-11-20)
changed them again (all but us's and eu's legal), recorded the same way.
The audio's check ("Audio", 2026-11-21) changed every scenario's sound
(the AI's frame sizes, the envelope, the sound player) and nothing else;
the sound was recorded again, i386. The RDP's coverage in memory
("Graphics", 2026-11-21) changed the framebuffers of all 21 (not the
sound, the EEPROM or the gameplay digest); recorded again, i386 (us's
seven the same on x86-64). The VI ("Graphics", "The VI") changed what is
hashed, the picture the VI shows instead of the framebuffer: all 21
recorded again (i386), after `--vi-raw` (the framebuffer's hash, as
before) gave the old references in all 21, and the sound, the EEPROM and
the digest stayed (us's seven the same on x86-64). The noise as a
function of the pixel ("The OpenGL renderer", 2026-11-27) changed story's
pictures in all three versions (us's from retrace 4328 to 4602, eu's
checkpoint at 4500, jp's at 4200; the sound, the EEPROM and the digest the
same) and nothing else (us's other six with soft, eu's and jp's with gl,
which draws the same noise): story recorded again (i386).
aspmain.c written out from the microcode ("Audio", 2026-11-27) changed
the sound of 18 of the 21 (not the three legal's, which stayed: us's and
jp's are silent) and nothing else; recorded again (i386), us's seven the
same on x86-64, and the same with `--audio lle` (us's seven, eu's
battle and menus, jp's battle).
jp's battle input is the port's own timing of battle.jp.txt
(`port/tools/inputs/battle.jp.txt`, which test.py prefers to the shift
check's): the port loads without the N64's waits, so
jp's opening logo scene, which it plays by itself after the title, starts
150 retraces earlier than on the N64. The headless clock is virtual (it
moves from one event to the next when every thread waits), so a run is
the same on every host.

### When a scenario differs

The checkpoint says by when; `fuse64 --hash` prints every retrace's
digest, so two builds' runs (`--headless --deterministic` and the
scenario's `--input`) give the first retrace that differs, and
`--screenshot PREFIX --every N` what it looks like. Then:

```
PORT_DUMP_DL=4306:4306:a.txt build-a/fuse64 --headless --deterministic --frames 4307 ... baserom.us.z64
PORT_DUMP_DL=4306:4306:b.txt build-b/fuse64 ...
diff a.txt b.txt
```

`PORT_DUMP_DL=FROM:TO[:FILE]` (port/host/gfx.c) writes every command of
the graphics tasks of retraces FROM to TO (to stderr without FILE), one
line each, indented by its depth in the display list calls: the two
words, and what it loads: a matrix's 16 s15.16 elements, each vertex's
x, y, z, flag, s, t and colour (or normal), a movemem's bytes, TMEM's
checksum after each load. An address word that is one of the run's
pointers is written `ptr`, and every address as where it is (`@` and an
offset in `port_rdram`, or `@host`), so that two hosts' dumps compare
line for line where their layouts agree (the 32-bit hosts with each
other, the 64-bit hosts with each other). The vertex fix in "Byte order"
was found this way (with a temporary log then). For the game's memory
(the objects, the pools) `PORT_DUMP_RDRAM` ("Checks and debugging aids"),
or the objects under gdb on both builds; a write to one field is quickest
found with gdb's `watch -l` on the native build, a task's locals with
the Windows build's crash dump (winedbg, with
`HKCU\Software\Wine\WineDbg\ShowCrashDialog` 0 in the prefix, prints the
registers and the stack).

### The gameplay digest

The references above are the port's own output: they show that a change
changed nothing, not that the port plays the game the N64 plays. The
gameplay digest checks that against the original ROM in mupen64plus, as
DozerEncore's does (its docs/PORT.md, "The gameplay digest" and
"Replaying it on the port"):

```
make VERSION=us                                    # build/us/bm64.us.{z64,elf}, the plugins
port/tools/emu_digest.py us emu.txt --input tools/inputs/battle.us.txt --frames 8000
PORT_SEED=0x1997 PORT_DIGEST=port.txt build-port/fuse64 --headless --frames 6000 \
    --replay emu.txt baserom.us.z64
port/tools/digest_cmp.py emu.txt port.txt          # --all: every field's first difference
```

- **The digest** (`PORT_DIGEST=FILE`, port/host/digest.c): a line at every
  read of the controllers, `POLL VI SCENE SUB FRAME PAD` and the fields
  that changed since the line before (all of them at the first line of a
  scene, marked `*`). SCENE and SUB are 54E40.c's `D_802AC5D4` and
  `D_802AC5D8`, FRAME is `D_8029F600` (412F0.c's func_80226E84 counts
  every frame of the main loop from boot), PAD the buttons that read
  gave. The fields, every value its words' bits in hex: `fl` the scene's
  flags (`D_802AC5D0`), `rng` 78CA0.c's generator (the index
  `D_802ACFE0` and a hash of its table `D_802ACFE8`), `st` and `bt`
  54E40.c's `D_802AC610` and `D_802AC660` (the stage clock, the battle's
  clock, lives and score), `e0`-`e4` 5E3F0.c's `D_800AEDF0` entries (the
  players and the characters the scripts move: every word but their
  seven pointers) and `p0`-`p4` the position and angles of each one's
  model (`unk28->unk40`). It only reads, so test.py's hashes are the same
  with it.
- **The read** is osContStartReadData (port/src/ultra.c), where the PIF
  reads the pads on the N64 and in mupen64plus: 40040.c's main loop
  starts the read (func_8023A208) after the frame's tasks and before
  func_80226E84 counts the frame, and takes the result at the start of
  the next. So a line is the state the frame's tasks left and the pad the
  next frame plays with, on both sides at the same point of the game.
- **The emulator's side** (port/tools/emu_digest.py, which builds the
  two plugins if `make clean` removed them): tools/emu_ram.py's
  session (the system's mupen64plus 2.6 or `$M64P_DIR`, a blank EEPROM,
  no speed limit), the input script by retrace in
  tools/src/m64p_inputscript.c, which now calls back at every read of
  controller 1 (`inputscript_on_poll`); the Python callback reads the
  same fields from RDRAM, at the addresses of the ROM build's ELF, and
  writes the same lines. The RDP's interrupt is raised at each display
  list's full sync (m64p_vicount.c's `vicount_dp(1)`, as tools/tas.py
  does; the shift check leaves it out, `--no-dp`). A run of 16000
  retraces takes about 15 seconds.
- **The seed**: the game seeds its generator from `osGetTime()` (40040.c),
  which is the emulated clock on one side and the port's on the other.
  emu_digest.py patches the ROM as tools/shift_check.py does (the seed
  0x1997, `--seed`), and `PORT_SEED=N` gives the port's the same
  (`port_seed`, under `TARGET_PC` in 40040.c).
- **Input by frame** (`--replay FILE`, port/host/input.c, implies
  `--deterministic`): the N64 lags (battle runs at about 0.78 frames a
  retrace in mupen64plus, the port at one), so a script by retrace gives
  the two different pads at the same moment of the game. `--replay`
  reads a digest's PAD column, and each read of the port gets the pad of
  the digest's read at the same FRAME (the k-th read of a frame the k-th,
  or the last; none where the digest has none). With `PORT_REPLAY_LAG=1`
  each read also waits for the digest's retrace (the port lags as the
  emulator did: "Audio").
- **The compare** (port/tools/digest_cmp.py) takes each run's state at the
  last read of each frame, lists both runs' scenes with the frame and the
  retrace each began at, then goes frame by frame over the frames both
  have and prints the first field that differs (the word in a list), with
  both reads and retraces. The retrace and the pad aren't compared.
  `--scenes A` lists one digest's scenes.

What it found (us, 2026-11-20, the i386 build): **the port plays the same
game as the N64**, every field the same at every frame both have:

| scenario | emulator | port (`--replay`) | frames compared |
|---|---|---|---|
| battle (battle.us.txt) | 8000 retraces, 6207 frames | 6000 frames | 6000: the menus, two rounds against the three CPU players and the third begun (scenes 20, 27, 32, 35, 144, 34, 144, 34, 144) |
| story (menus.txt) | 16000 retraces, 15305 frames | 15300 frames | 15300: the menus, the file select, the opening's scenes (25 and 26 in turn), the world select and 5376 frames of Green Garden's first stage (scene 40) |

Every scene begins at the same frame on both (battle's arena at frame
1036, retrace 1231 in mupen64plus and 1036 on the port; the story's
first stage at frame 9924, retrace 10563 and 9924), the generator is the
same after thousands of draws (its state changes at 4226 of battle's
6000 frames), and the CPU players' positions and states are the same
bit for bit; in the story's stage the player's model moves at 1710 of
its 5376 frames, its entry changes at 311. test.py's legal, menus,
battle and story give their references with the digest in the build. So
the port's game logic, 530C0.c's tasks and the frame loop do what the
original's do, as far as these fields see (the bombs, the enemies and
the stage's objects only through what they do to the players and to the
generator); what differs is the timing by retrace, the port running a
frame every retrace where the N64 lags. That timing is why test.py's scenarios, driven by retrace, can't be
compared with the emulator directly: battle.us.txt played by retrace on
the port diverges from the emulator by the menus (sensitivity: below).

The check finds a difference where there is one. The port with another
seed (`PORT_SEED=0x1998`, the same replayed pads) differs at frame 0
(`rng`), and with `--ignore rng` at frame 1185, 149 frames into the arena
(the CPU players `e1` and `e3` act otherwise); its first round ends at
frame 2684, not 3679. The port played by retrace (`--input
battle.us.txt`, test.py's way) differs at frame 371, where the
emulator's game has taken the START of retrace 500 and left the title
(scene 27) and the port's, at retrace 371, hasn't.

eu and jp, battle only (each version's ROM build for its ELF, a port
built with `-DPORT_VERSION`, battle.<v>.txt, 8000 retraces in
mupen64plus): the same in every frame both have, 6000 in eu (7405 frames
in 8000 retraces at 50 Hz: eu lags less) and 5736 in jp, every scene at
the same frame (eu's arena at 1052, jp's at 858). The port's own timing
of jp's battle input (port/tools/inputs/battle.jp.txt) isn't needed with
`--replay`: the emulator's frames carry the pads.

#### The object pools

The fields above see the bombs, the enemies and the stage's objects
only through the players. The digest also reads the game's object
pools field by field, one key per entry (`obj12=...`), each a list of
the entry's fields in its spec's order (the `POOLS` table in
port/host/digest.c, which emu_digest.py reads out of that file, so the
two sides read the same fields by construction):

| key | pool | entries | what |
|---|---|---|---|
| `obj` | `D_800A3F00` | 128 × 0x80 | 48600.c's objects (each with a model: the bombs, the enemies, the blocks) |
| `mdl` | `D_800A0D00` | 160 × 0x50 | 426E0.c's models (position, scale, angles) |
| `rec` | `D_8008E658` | 48 × 0x48 | 926A0.c's records |
| `ent` | `D_8008F438` | 22 × 0x88 | 8A7A0.c's list entities |
| `pslot` | `D_802AFCE8` | 5 × 0x30 | 8A7A0.c's slot for each player |
| `item` | `D_800BB4A0` | 48 × 0x58 | 93850.c's bonus items |
| `tobj` | `D_800BA900` | 16 × 0xA4 | 9CAB0.c's enemies (the 0x90-byte state at 0x14) |
| `ttask` | `D_800BB340` | 16 × 0x14 | their tasks |
| `fx` | `D_800BC528` | 16 × 0x24 | A4CE0.c's effects |
| `mv` | `D_800BC770` | 16 × 0x28 | A8DE0.c's moving objects |
| `a1` | `D_802B0260` | 2 × 0x50 | A1EA0.c's two entries (the boss's state) |

A spec is `OFF:K` or `OFF-END:K` (N64 offsets), K the field's width
(`w`, `h`, `b`: read with the code's own width, so the host's byte order
doesn't matter; a field the code reads as a halfword but the spec as a
word shows as a false difference, item 0x54 did) or `p`, a pointer,
written as the entry it points into (`obj12`, `obj12+8`, `e0` for
`D_800AEDF0[0]`), `-` for NULL, the number when it is small (an index
kept in a pointer's place) and `*` otherwise. 9CAB0.c's two unions (the
state's 0x50 and 0x58, a float or bytes by the enemy's type) are left
out. An unchanged entry costs a memcmp.

Where pointers are 8 bytes the pools are the host's structures, not the
N64's bytes, and the digest still writes them in the N64's form:
`port/tools/gen_digest_pools.py` writes `gen/digest_pools.c` from the
types gen_regions.py and asm2c.py laid each array out by (their
`_objects.json`, decls.json's layouts): each pool's host stride, the
host offset of each N64 offset (`layouts.py`'s `host_off`), the N64
offset of each host offset, and where a pointer begins. A spec's field is
read at its host offset with its own width, a pointer as wide as the
host's (a `PORT_IP` word too), and a pointer into an entry is written at
the N64's offset (`obj12+44`); `e` (D_800AEDF0) has its map as well. A
spec field the host doesn't have (inside a pointer) stops the run. On
i386 the maps are absent and the output is what it was: so x86-64's
digest is the emulator's and i386's, byte for byte ("Every room").

#### The stages: the warp on the emulator

emu_digest.py reaches the scene PORT_WARP does the way the port does:
`--warp N[:S]` changes func_8023AE6C's request in RDRAM at the first
controller read after it is made (`D_802AC5D0` bit 0 set: the scene in
`D_802AC5D4`/`D_802AC5DC`, the sub-mode in `D_802AC5D8`/`D_802AC5E0`),
before the main loop takes it after the fade, by warp.c's rule (the
first story request, or every round's for a battle stage). `--eeprom
FILE` starts from a save (story.<v>.eep, padded to the 2 KB the core
keeps), `--dump FRAME:FILE` writes RDRAM (big-endian) at the frame's
last read, and the port's `PORT_DIGEST_DUMP=FRAME:FILE` writes
`port_rdram` at its read of that frame. port/tools/rdram_cmp.py compares
the two word by word (a word, two halfwords, four bytes or a doubleword
in the host's order count as the same; pointers on both sides are
skipped). It sees only what the port keeps at its N64 offset (the asm
data: the pools, the map): the C's globals and the overlays' variables
are the host's, elsewhere.

```
port/tools/emu_digest.py us emu.txt --warp 41:17 --eeprom port/tools/inputs/story.us.eep \
    --input port/tools/inputs/warp.us.txt --frames 5000
PORT_SEED=0x1997 PORT_WARP=41:17 PORT_DIGEST=port.txt build-port/fuse64 --headless \
    --save-dir DIR --frames 4810 --replay emu.txt baserom.us.z64   # DIR/fuse64.us.eep: the same save
port/tools/digest_cmp.py emu.txt port.txt --all
```

Every scene PORT_WARP reaches in us (2026-11-21, i386, story scenes 5000
retraces with warp.us.txt, battle stages 8000 with battle.us.txt; the
warp at frame 999, the scene's first frame at 1034; the port to the
emulator's last frame):

| result | scenes |
|---|---|
| the same in every frame (about 4800 story, 6200 battle) | 40-45 (41:17-44:17), 46:17-48:17, 49, 56-62, 72, 73:17-74:17, 76:17-79:17, 80, 81:17-85:17, 86, 88-98 (92:17, 97:17), 104-116, 120, 121:17, 123, 124:17, 126, 136-141, 144-153 |
| the same in every frame the emulator has (to 2585), then the port stops where the N64 hangs (below) | 75:17 |

All 77, and 75:18 (the room as the game enters it). Every boss and
every battle stage is the same.

eu and jp (2026-11-21, the same 77 and 75:18, each version's ROM build
and port, warp.<v>.txt and story.<v>.eep, battle.<v>.txt): all 78 the
same in every frame, 75:17 to the N64's last (eu 2606, jp 2408; the
same word and the same stop as us). Before the fix below, eu's 150
differed at frame 3642 (CPU player 3 throws player 0 a frame later on
the port) and jp's 149 and 148 for a frame each (1567, 4881: e3's
unk10 bit 0x200). Four things the sweeps found:

- **A stack byte**: 9CAB0.c's func_80283794 (an enemy's way towards its
  target) reads `range[1]`, which it sets only for the types 41-45;
  another type reads the stack's leftover (0 on the port,
  `-ftrivial-auto-var-init=zero`), so the enemy stops short on one side
  and walks on on the other. Measured per call with ROM patches (nops in
  the function made to store the byte, the word, sp and the return
  addresses into the enemy's padding at 0x7B/0x8A; scratch's rc2.sh and
  watch.py, the word watched at every frame), what is there depends on
  the way in. From the spawn (func_80286400, in the spawner's stack) it
  is the spawn's position pointer itself, `&D_800BA900[i].unk8`, saved
  by the model's creation: its second byte, 0x0B. From an update the
  stack is the enemy's own task's (530C0.c's tasks have 0x800 bytes
  each): the task's start (func_80285A9C) leaves there the pointer to
  the parameter file it reads (func_80226604(0xDD): one of 404C0.c's
  open files at `D_8014B808`, 0x8014B808 in every scene seen: 0x14),
  and the rest of every update then the last of: func_80291944's saved
  ra (0x28), func_802909FC's `save[1]` (the enemy's y, when it keeps
  the position: 0x48 for 200.0), a func_8022E884's saved f24 (called by
  func_8022F550: 0x48) or f22 (called by func_80232DB4: 0). The last is
  the usual one (0 everywhere the first measure looked), but while no
  other object's collision mask overlaps func_80232DB4 doesn't call it:
  in us 123:16 with the monkey's input the enemy then reads 0x48 at
  frame 3161 and keeps the way towards the player func_80283B04 picks,
  where the port, with 0, picked one at random. So the port keeps the byte per enemy (`sRange1`, under
  `TARGET_PC`): 0x0B in the spawn, the file's N64 address's second byte
  until the end of the enemy's first update (`port_n64_address`,
  port/src/memory.c: the offset in `port_rdram`, or the scattered
  layout's object's address), then those writes (9CAB0.c's comment has
  the addresses). With a constant 0 (the port before) 56-61 differ from
  frame 1034 and 48:17 (4655), 85:17 (2934) and 123 (2083) later; with
  a constant 11, 45 and sixteen of the rooms.
- **Two stack slots** (eu's 150, jp's 148 and 149): 5E3F0.c's
  func_8024E088, which one task (func_8024FFF0) calls for each player in
  turn, reads two locals unset. `spB4[0]`, the stick's angle:
  func_80239880 sets only the length when the stick is let go, and
  func_8024C334 keeps the angle in `D_802ACA30[]` anyway, which the
  holder's count to a throw (func_8024AF24) compares with. `sp74`,
  passed to func_8024C334 with its only store before the call in a
  branch: non-NULL, func_80247A54 makes it the entity picked up
  (func_80247928, `unk10` bit 0x200). On the N64 each slot holds what
  the call before left: the frame is 0x128 bytes, and between calls only
  the yield runs (func_80239094 to func_80238D98 and the task's
  setjmp/longjmp, about 0x50 bytes deep; the slots are 0x74 and 0xB4
  below the caller's sp). So both are `static` under `TARGET_PC`;
  `D_802ACA30[3]` in eu's 150 then takes exactly the N64's values at the
  N64's frames (watched on both).
- **A warp artefact** (not the port's): a room after a stage's first,
  warped to with the world select's sub-mode 16, reads its overlay's
  .bss before setting it (ovl_0C_05's `D_ovl0C_05_80045AA0`, the
  entrance's facing, is one): the N64 doesn't clear .bss past the
  inflated image, so it holds the world select's bytes, and the port's
  overlay loader zeroes it. The player then faces another way from the
  scene's first frame. Sub-mode 17 (a room entered from the one before)
  sets it, hence the `:17`s above; the game never enters those rooms
  with 16.
- **The credits' end outside the credits** (75:17, not the port's):
  ovl_0E_04 takes sub-mode 17 as 20, the credits' shot of the room (the
  game enters 75 with 18 from 74 and 19 from 76), whose end asks
  AFBF0.c's credits for the next scene (func_802964A0). Their scene
  lists are NULL outside the credits, so the N64 reads ZeroJump's page
  (`port_null_word`): scene and sub-mode 0x01004825 (16795685), its
  first instruction, at frame 2551. After the fade, func_8022691C
  indexes the scene table with it, far past RDRAM, and the N64 never
  reads the controllers again (frame 2585). The port reads the same
  word (`port_credits_next`) and stops there (`port_scene_unset`, a
  scene past the table's 0x800); it used to fault at the NULL.

#### The TAS

The three TAS movies (docs/TAS.md) as played on the emulator, replayed
on the port (jp), as DozerEncore's TAS is ("Replaying it on the port" in
its docs/PORT.md), through the digest's pads by frame. 4908M's emulator
run is BizHawk 2.8's own core's, which plays the movie to its end (every
stage, to the last boss), so the port follows the movie itself; the
`.m64` movies sync there too, past their reset (a power cycle) and to
their ends, with each boot's seed as their own core gave it (since
2026-12-10: docs/TAS.md, "The .m64 movies"), and the port follows 2053M's
run and 2350M's to their ends (a part per boot: docs/TAS.md, "On the
port").

```
make VERSION=jp                                    # the ELF, the plugins
port/tools/test.py tas build-port-jp [--movie 4908M --movie 2053M --movie 2350M]
port/tools/emu_digest.py jp emu.txt --movie 4908M  # what test.py does once (build/tas/4908M.digest.txt)
```

- **The emulator's side**: `emu_digest.py --movie` plays the movie as
  `tools/tas.py run` does (its core settings, BizHawk's frame length,
  the zeroed EEPROM, the input by VI or by read, the resets). All three
  play on BizHawk's core (`--bizhawk build/tas/bizhawk/dist`,
  tools/bizhawk_core.sh; test.py passes it; since 2026-12-04 the `.m64`
  movies too, which sync further there), 4908M in about seven minutes,
  with the seed the clock gives, which the movie needs: a breakpoint on the generator's seeding (78CA0.c's
  `func_8025E6A4`, the core's debugger) records each boot's as `# seed N`
  in its part (for the `.m64` movies it first sets the one their own
  core's clock gave, tas.py's MOVIES "seeds"), and `--replay` seeds that boot with it (input.c,
  digest.c's `port_seed`; PORT_SEED, if set, still wins, so test.py
  leaves it out for such a digest).
- **The power cycle.** A `.m64`'s reset (sample 0xC000) is mupen64-rr's
  restart of the ROM, RDRAM cleared and the EEPROM kept: BizHawk's hard
  reset, `# power VI` in the digest before its `# reset VI`. The port
  has no power switch within a run, so test.py replays such a digest a
  part per run (`PORT_REPLAY_PART=N`, with the save the part before
  wrote), and joins the parts' digests for the hashes.
- **The soft reset.** Every movie resets once (4908M at VI 523, after
  saving the hard-mode file). The button raises OS_EVENT_PRENMI, and the
  game (6BBE0.c's thread, func_8025E100) wipes the screen for 18 frames
  and spins until the NMI restarts it, its frame count from 0. The digest
  has `# prenmi VI` at the button and `# reset VI` before the new game's
  first read. The port plays the whole movie in one run: `--replay`
  presses its reset button ("The reset button") at the read of the last
  frame the emulator read before the button, and after the NMI gives the
  next part's pads to the new boot's frames; its digest has the same two
  lines. `PORT_REPLAY_PART=N` (port/host/input.c) starts at the N-th
  part from a power-on instead, with the save the part before wrote (how
  the parts were replayed before the port had a reset).
- **Without the pictures**: `PORT_NO_DRAW=1` (the RDP's tasks not run)
  gives the same digest and save (checked over all of 4908M) about 200
  times faster: 4908M's 78,636 retraces in 6 seconds instead of 23
  minutes. test.py's `tas` sets it (`--draw` doesn't).

What it found (2026-11-21, the i386, x86-64 and WebAssembly builds): **every frame of
every movie's run the same**, with no fix but the reset; since the reset
button, in one run each (4908M in 6 seconds, the three in 90 on i386),
the same with the threads as fibers or as host threads
(`PORT_THREADS=pthread`):

| movie | emulator | part 0 | part 1 |
|---|---|---|---|
| 4908M | 78,636 retraces | 366 frames: the menus, the hard file saved, the wipe | 74,308: the title, the file select, Blue Resort's first stage (scene 56) to game over, then the attract loop (the opening, the demos) |
| 2053M | 89,968 | 330 | 84,611: the attract loop |
| 2350M | 233,449 | 330 | 221,097: the attract loop |

Since 2026-12-04 the `.m64` movies' runs are BizHawk's core's with their
reset as the power cycle it is (docs/TAS.md, "The .m64 movies"): the menus,
the hard file saved, the second boot's title, file select and world
select and the first stage (scene 56), where they desync, then the
attract loop. Replayed a part per run (jp, x86-64), **every frame the
same**: 2053M's 317 and 84,562, 2350M's 317 and 221,182; the test's
references (`jp/tas-2053M`, `jp/tas-2350M`) are these runs. Since
2026-12-10 the emulator plays them with the seeds of their own core
(docs/TAS.md, "The .m64 movies"), and they no longer desync in the first
stage. Their whole runs so (jp, i386; docs/TAS.md, "On the port"):
**2053M the same at every frame**, 317 and 84,714, to the any% ending,
its reference (`jp/tas-2053M`) this run; **2350M the same at every
frame**, 317 and 214,040, to the 100% ending, its reference
(`jp/tas-2350M`) this run, after the third fix below (until it the port
hung at the second boot's frame 28,378, in scene 33:18).

That 4908M run was mupen64plus 2.6.0's, desynced in the first stage. Its
whole-game run on BizHawk's core (2026-11-22, i386 and x86-64) is **the
same at every frame**: part 0's 317 and part 1's 73,577, the title, the
file select, every stage and boss of the route (Blue Resort to Black
Fortress) and the last fight, to the movie's last input; the test's
reference (`jp/tas-4908M`) is this run. It still is on 2026-11-27
(439deff1: the pointer-wide conventions of the room sweep, the ROM's
data out of the executable, 332dcc77's calls), on i386 and x86-64
(non-ASan): both parts every frame the same, the digest's hashes and
the save test.py's; and on 2026-12-04 (175e77b0 with #31, BizHawk's core
built on NixOS: tools/bizhawk_core.sh), the same on i386 and x86-64. Two differences in the port's
game code were in the way (2350M's run a third, the last below), the two found by the digest's first differing
frame, a hardware watchpoint on the port (gdb) and breakpoints on
BizHawk's core (`tools/tas.py`'s `breaks`) on the function the
watchpoint named:

- **Frame 24,846, White Glacier's first stage (scene 90, ovl_0F_03).**
  Bomberman, launched up a slope, went higher and farther on the port.
  Both moved him the same (func_80291944, speed 8.5), then ovl_0F_03's
  callback for the pushed blocks (func_ovl0F_03_800434AC) pushed him
  back and asked func_ovl0F_03_80043494 whether the push hit something,
  to undo it. That function returns an `s64` built in a union of two
  words (a matching fake: the flag in `w[1]`, the object's `unkC` in
  `w[0]`), and the caller keeps its low word. On the N64 that is `w[1]`,
  the flag; on a little-endian host `w[0]`, `unkC`, set here, so the
  push was undone every time. Under `TARGET_PC` the function builds the
  N64's value from the two words, on every host.
- **Frame 59,587, Black Fortress's first stage (scene 108, ovl_10_05):
  the port crashed.** func_ovl10_05_80043E00 records the two followers'
  positions (`D_ovl10_05_80047208[i]->unk40`) before it checks whether
  they exist; until the player comes near they are NULL, and the N64
  reads ZeroJump's page (word 0x40, 0, then the words at 0x10 and 0x18
  as floats). Under `TARGET_PC` the port reads them with
  `port_null_word` ("Reads through NULL").
- **2350M, second boot's frame 28,378 (2026-12-10): the port hung in
  33:18**, leaving Blue Resort's last boss (137:16, ovl_13_02), with
  every frame before it the same. The exit's `func_8022FDE8` (48600.c)
  frees every object and spun: its list held objects while the count
  `func_8022FC90` checks (`D_802A56FC`) was 0, so each free returned -1.
  Counting each object's allocation and free (a flag per pool entry)
  showed the boss room's exit handler (func_ovl13_02_8004B3F0, message
  1) freeing nine planks of the bridge (`D_ovl13_02_8004DD68[1-9]`)
  already freed: the RDRAM of the emulator's run (`--dump`) had those
  pointers NULL and plank 0's set, the port the reverse. Each plank
  that falls has a task (func_ovl13_02_8004A8E0, its index the task's
  argument) that asks 0x0D08 (func_8026DCAC) for the plank's cell with
  an `s32 p[3]`, frees the plank and clears its pointer; func_8026DCAC
  writes six words (its `Unk8026DCAC`, the cell and the position in it).
  On the N64 the last three land in unused words of the 0x90-byte frame
  (p at 0x78); on i386 clang put the index after `p`, so every task
  cleared plank 0's pointer instead of its own (gdb: n was 0 at the
  free, 1 at the task's start).
  The port gives the buffer six words (`s32 p[PORT_DCAC_LEN]`, as
  54E40.c's and 5E3F0.c's callers had). A scan of every caller of
  func_8026DCAC and of the overlays' 0x0D08 found two more with too little
  room: ovl_13_02's func_ovl13_02_8004A844 (`s32 p[3]`) and ovl_17_09's
  func_ovl17_09_80044198 (one `s32`, which keeps its IDO slot: the port
  passes a six-word buffer and copies the first). 2053M's run, which
  fights the same boss, passed 33:18 in sync every time, and on x86-64 the extra words fell on
  nothing the task reads (2350M's route the same to frame 30,000
  without the fix). ASan would have reported the write; the route's
  ASan runs ("Off the route") were 4908M's.

Replays are exactly repeatable: three runs each on i386 and x86-64 give
the same digest and save, and the two hosts' digests agree on every
field both write. One replay that differed from frame 274 of part 0 (the
title's models) was a `--save-dir` with a save in it: `--replay` starts
from whatever EEPROM the directory has, and the movie from a blank one
(test.py uses a new directory each time). With a blank save it differs
nowhere, in or out of gdb, with or without address randomisation.

The check finds a difference where there is one: A held for ten frames
in 4908M's stage (the digest's pads changed) differs at the first of
them. test.py records the port's digest's hashes and the final save
(`jp/tas-<movie>`).

test.py records two hashes of each run's digest (`PORT_DIGEST`, always
on): `digest` over the fields every host writes and `digest_pools` over
the whole file (32-bit hosts only); `run` and `same` compare them when
both sides have them.

### The matrix

```
port/tools/matrix.py --tree eu=../tree-eu --tree jp=../tree-jp [--build] [--32 | --64] -j 16 --results matrix.json
```

runs every host with every version and scenario through test.py and
prints the tables below: the 32-bit ones (`--32`: Linux i386, Windows
i386 under wine, WebAssembly under node, mips, ppc, mipsel and armhf
under qemu-user) and the 64-bit ones (`--64`: Linux x86-64, Windows x64
under wine, aarch64 under qemu-user). `asm/` holds one version at a
time, so each version's builds are in a tree of its own with that
version extracted (`--tree V=DIR`; this checkout is its `.version`'s):
`build-port`, `build-port-win32`, `build-port-wasm`,
`build-port-<arch>`, `build-port-x86_64`, `build-port-win64`, which
`--build` configures and builds. wine runs in a prefix of its own (`--wineprefix`, by default
`build-port-wine`) with no display, and its wineserver is stopped at the
end. `--results` keeps each result as it comes and `--resume` skips those
it has. Nearly all of the time is qemu's story runs (12000 retraces).
The last run, `-j 16` on 32 cores shared with other builds, took two
hours and 25 minutes: a story run took about 2.5 minutes on Linux
i386, wine and node, 42 under qemu-arm, an hour under qemu-mips and
qemu-mipsel, and two hours 25 under qemu-ppc (its floating point is
the dear part), which is what the whole run waits for.

The last run, 2026-11-14 (this branch: the tip of main before the
pointer pass, with the vertex fix in "Byte order"), every build rebuilt
from that source in each version's tree:

| host | us | eu | jp |
|---|---|---|---|
| Linux i386 | legal menus battle story | legal menus battle story | legal menus battle story |
| Windows i386 (wine) | legal menus battle story | legal menus battle story | legal menus battle story |
| WebAssembly (node) | legal menus battle story | legal menus battle story | legal menus battle story |
| MIPS, big-endian (qemu) | legal menus battle story | legal menus battle story | legal menus battle story |
| PowerPC (qemu) | legal menus battle story | legal menus battle story | legal menus battle story |
| MIPS, little-endian (qemu) | legal menus battle story | legal menus battle story | legal menus battle story |
| armhf (qemu) | legal menus battle story | legal menus battle story | legal menus battle story |

Each scenario named gave the references (the framebuffer at every
retrace, the sound, the EEPROM): 84 of 84. The run before the fix gave
78: mips's story differed from the references in all three versions
(from retrace 4306 in us: the beam ovl_0A_01 draws, there and not on
the little-endian hosts), and ppc's story hadn't run. The story references are the fixed Linux i386 build's,
whose us story then matched mips's (the unfixed build's) hash for hash
through retrace 4500.

The 64-bit hosts' last run, 2026-11-15 (`--64 -j 12`, every build
rebuilt from this branch in each version's tree; 42 minutes, nearly all
of it qemu-aarch64's story, about 40 minutes a run, against under 3 on
Linux x86-64 and wine):

| host | us | eu | jp |
|---|---|---|---|
| Linux x86-64 | legal menus battle story | legal menus battle story | legal menus battle story |
| Windows x64 (wine) | legal menus battle story | legal menus battle story | legal menus battle story |
| aarch64 (qemu) | legal menus battle story | legal menus battle story | legal menus battle story |

36 of 36. The first run (before the fixes) gave 26: Windows x64 gave
only us's and eu's legal screens, the rest differing (the tasks' setjmp:
"Windows"), and battle crashed there once that was fixed (6BBE0.c's
buffer: "Where pointers are 8 bytes"); Linux x86-64 and aarch64 gave the
references already. The fixes leave the 32-bit hosts' layouts the N64's
(a buffer sized for 8-byte pointers is its N64 size where they are 4;
only 54E40.c's local is bigger on every host): after them Linux i386's
and big-endian MIPS's four us scenarios gave the references.

2026-11-21 (`--platform i386 --platform wasm --platform mips --platform
x86_64 -j 12`, after the soft reset): the references in all 48, the
digest's hashes with them (`digest_pools` on the 32-bit three). The
WebAssembly build's digest had differed (legal's from frame 20, the
TAS's from frame 20 of 4908M), not its game: a function's address written
as a small number and the file's last lines lost at the exit
("WebAssembly"). Its warp scenarios and three movies give the references
too, after one fix: jp's warp-boss trapped under node (a void function
called through an `s32` pointer, D_802AC768 in 54E40.c: WebAssembly
checks an indirect call's type). Then `stages.py run` (node as its
`--qemu`, `fuse64` a link to `fuse64.js`) gave Linux i386's hashes in
all 77 stage runs of each version.

### Every stage

The scenarios reach the menus, one battle stage and the story's first
room; `PORT_WARP` (port/host/warp.c) reaches the rest, as DozerEncore's
`PORT_LEVEL` does: the game's own code loads the stage, the port only
changes which one it asks for. The game changes scene through 54E40.c's
func_8023AE6C(scene, sub, flags); the main loop (func_8023DB0C) loads the
scene's overlay (40FB0.c, by the table at ROM 0x30800 and the bank's
index) and func_8023D0F8 sets the stage up from the number alone (the
world and the stage from `D_802A04C8`'s ranges, a battle stage from
0x90-0x99). With `PORT_WARP=N` (`N:S` gives the sub-mode too) the first
request for a story scene (0x28-0x8F) is changed to scene N, and with a
battle stage every round's request is. `PORT_SCENE_LOG=1` writes every
request to stderr. A story scene starts from a save past the opening
(`port/tools/inputs/story.<v>.eep`, the story scenario's EEPROM at
retrace 12000, the references' own) and `port/tools/inputs/warp.<v>.txt`
(START and A through the title, the file and the world select, whose
first stage becomes scene N at retrace 1022, 842 in jp; then a walk with
bombs), a battle stage from a blank save and battle.<v>.txt. The one
`TARGET_PC` change in the game's C is the call in func_8023AE6C.

The scenes, us's numbers (the same in eu and jp), by overlay:

| scenes | overlays | what |
|---|---|---|
| 40-49 | ovl_0C_01-10 | Green Garden: stage 1 (40-44), stage 2 (45-48), the first boss (49) |
| 56-62 | ovl_0D_01-07 | Blue Resort: 56-59, 60-61, boss 62 |
| 72-86 | ovl_0E_01-15 | Red Mountain: 72-79, 80-85, boss 86 |
| 88-98 | ovl_0F_01-10, ovl_12_06 | White Glacier: 88-93, 94-97, boss 98 |
| 104-116 | ovl_10_01-13 | Black Fortress: 104-109, 110-115, boss 116 |
| 120-126 | ovl_12_01-05 | Rainbow Palace: 120-121, 123-124, boss 126 (122 and 125 have no overlay) |
| 136-141 | ovl_13_01-02, 14_01-02, 15_01-02 | each world's last boss (Green Garden to Rainbow Palace) |
| 144-153 | ovl_17_01-10 | the ten battle stages |
| 155 | ovl_16_01 | the ending |
| 20-38 | ovl_09, 0A, 0B | the logos, the opening, the title and the menus (21-23, 28, 29, 36-38 too reach by warp) |

A stage's first room (40, 45, 56, 60, ...) is entered as the world select
enters it (sub-mode 16); a later room is reached through its first in
play, and sub-mode 16 can be another entry of it: 92 and 97 with 16 are
the credits' (AFBF0.c's scene list, NULL outside the credits: a read
through NULL), 46 with 16 has no player yet (entry -1); `46:17`,
`92:17` and `97:17` play them. The ending (155) needs the last boss's
bank (warped from the world select it opens a file of the wrong one, NULL).

The runs (`port/tools/stages.py run BUILD OUT`): every scene of the table but 20-38 and
155 for 5000 retraces (6000 for a battle stage), on Linux i386 and x86-64,
x86-64 with ASan and UBSan (with the arena and with the host's malloc),
the hashes of every retrace compared between i386 and x86-64.
In us (2026-11-15) all 77 run to the end on i386 and on x86-64 and give
the same hashes on both, every retrace; under ASan and UBSan, with the
arena and with the host's malloc, no report but the ones since fixed ("The scattered layout": 412F0.c's
address, 87D80.c's index 23, with the host's malloc the legal screen's
TLUT); on i386 under ASan and UBSan (the arena) i386's hashes and no
report but 426E0.c's pointer overflow, since fixed ("Checks and
debugging aids"). Under qemu on Linux mips (big-endian) all 77 give
i386's hashes (fifteen in an earlier pass, the other 62 since).
In eu and jp (the same scene numbers) the 77 also run to the end
on both and give the same hashes on both; under ASan and UBSan on
x86-64, with the arena and with the host's malloc, all 77 give x86-64's
hashes and no report but in jp's 141 (Rainbow Palace's last boss):
ovl_15_02's table read through a static ("Checks and debugging aids"),
fixed, after which the four runs of 141 give the fixed build's hashes.
Under qemu on mips, fifteen in each (49, 57, 62, 80, 86, 98, 116, 126,
136-141, 151) give x86-64's hashes, and test.py's seven scenarios the
references.

What the runs found, each fixed under `TARGET_PC` (the ROM is the same):

- read past an object or through one into the next, in an overlay or in
  6BBE0.c: "One variable through its neighbour" ("Checks and debugging
  aids"); ovl_14_01 and ovl_14_02 had never written their stage's third
  coordinate on any host;
- func_8022FF58 (ZeroJump 0x1803) writes three floats through its third
  argument, which callers in six overlays and 5E3F0.c give one `f32` (on the
  N64 the frame's next words): a `Vec3f` or `f32[3]` there (5E3F0.c's
  func_8024D5D0 reads the third back);
- 426E0.c's func_80229BF4 freeing scroll -1 (ovl_0D_01) clears the N64's
  word, D_80098C18[3].unk8;
- gen_regions.py gave a name inside a declared object without pointers
  (A2840.c's D_800BA8EA in D_800BA8E8[0], the inner names of a Vec3f) the
  host layout's offset, which is the N64's there: 57 and 88 differed on
  x86-64; and 6BBE0.c's func_8025DC60 cleared 54E40.c's
  `D_802AC610.unk2C` through a view where pointers are 8 bytes, the stage
  timer's residue on x86-64 (the five bosses differed);
- a float to `u32` below 2^31 (IDO converts it as a signed word) is
  `PORT_F2U` (0 on arm hosts otherwise), and aspmain.c's envmixer
  multiplies a negative volume instead of shifting it (UBSan);
- the player views' pointer slots, `PORT_HALVES` for the task id's halves
  ("Where pointers are 8 bytes"), and port_null_word for reads through
  NULL ("Reads through NULL").

What the monkey's runs found (below; us, 2026-11-20), each fixed under
`TARGET_PC`:

- leaving an attract demo early with a button: the exit of each demo's
  stage (ovl_0C_02, ovl_0D_01, ovl_0E_09, ovl_0F_01) sets bit 0 of the
  demo picture's `unkC` (B11F0.c's `D_802B03C0[i]`) before the picture
  exists, through NULL ("Reads through NULL"); the port crashed;
- 5E3F0.c's func_8024E088 hands func_802712C4 entity -1 when
  func_80274F64 has none: on the N64 its flags are the halfword at
  0x8008F414, between `D_8008F410` and `D_8008F418`, which nothing writes
  (the work area is cleared at boot), so bit 4 is clear and nothing
  happens; where pointers are 8 bytes, and in the scattered layout,
  other bytes were tested and written (UBSan's pointer overflow, six
  scatter reports). The port skips -1;
- 9CAB0.c's func_80283FCC reads `*(UnkStructA **) obj->unk20`, which
  with IDO's `u8 unk20[8]` is the field's word (the asm: `lw v0,
  0x20(t9)`), but with the port's `intptr_t unk20` a read through it;
  battle stage 153 (monkey seed 1) crashed at retrace 3882 with unk20
  NULL. `PORT_HOST` gives the field's value.

The known warp artefacts (46, 92 and 97 with sub-mode 16, the ending) are
described above. test.py's `warp-stage` (80), `warp-boss` (141) and
`warp-battle` (151) run three of them, not by default.

#### The monkey

A fixed walk in a room's start runs about half of each stage overlay.
`PORT_MONKEY=SEED[:FROM[:START]]` (port/host/input.c) plays controller 1
at random from retrace FROM (before it the `--input` script, if any): the
stick held in one of 16 directions (or half tilt, or let go) for 8 to 90
retraces, A tapped about every 40 retraces and held (30-90) about every
300, B about every 50, and one of Z, R, L and the C buttons about every
120; START only with START 1 (the pause menu can leave the stage). The
generator (xorshift64* from splitmix64 of the seed) is drawn four times
every retrace, in integers only, so a seed gives the same run on every
host (i386 and x86-64: the same hashes, every retrace of a 6000-retrace
stage run). `stages.py run --monkey 1,2,3` runs every target once per
seed with the monkey from the stage's start (retrace 1100, jp's 920; a
battle stage's 1300) for 8000 retraces, and `--extra` adds two runs from
the boot: the attract demos (no input, 30000 retraces) and the menus
(the monkey from retrace 0 with START, 20000). The monkey's player dies
in about 1300 retraces, so a story run plays its room three times (each
life starts it again; about 3700 retraces in all) and then the game over
and the title; some reach the next room (45 to 46). The menus' monkey
leaves the attract demos early (that found the demo exits' NULL below). The later rooms are
already reached directly, each scene number of the table being a
target.

With `--replay` too, the replay owns controller 1 for as long as it has
frames: each read whose frame the digest reaches gets the digest's pad
(or none), whatever the monkey says. Once a read's frame is past the
digest's last, the replay has ended for good, and the monkey takes the
pad from then on (from its FROM retrace, if that is later). The monkey's
generator is drawn every retrace from FROM either way, so the same seed
gives the same sequence whether a replay came first or not, only
starting to be used later. Neither drives controllers 2 to 4. The
digest's PAD column is the pad controller 1 gets, the monkey's too (in
mupen64plus's layout), so a monkey run's digest given to `--replay`
plays that run again (the same digest, frame for frame).

#### Every room

"Every stage" checks each stage from its first room. The digest's sweep
(`port/tools/rooms.py`, 2026-11-22) compares each **room and entry**
with mupen64plus by the gameplay digest: the emulator plays the original
ROM with the warp in RDRAM (`emu_digest.py --warp`), the port replays
its digest by frame (`--replay`, `PORT_WARP` the same), and
digest_cmp.py compares the two.

```
port/tools/rooms.py census                       # each room's entries
port/tools/rooms.py run BUILD OUT -v V [-j N] [--set census,monkey,battle,extra,tas,ovl]
```

- **The census.** A room is entered with a sub-mode, the message its
  handler (the function the overlay's entry returns) switches on: its
  cases 0x10-0x2F are the room's entries, from the other rooms' doors,
  the bosses' phases, the credits' shots and the attract's demos.
  `rooms.py census` reads them from the C, adds every entry 4908M's run
  makes, and gives 295 (scene, sub-mode) pairs (the battle stages with
  16). Each is warped to (`PORT_WARP=N:S`, the game's own numbers) and
  played for 5000 retraces with warp.<v>.txt's walk. `monkey` plays
  each with random input from the stage's start (8000 retraces).
  `battle` plays the ten battle stages with random input from the
  battle setup's first screen (the players, the rules, the teams; two
  seeds).
- **Off the warp: 4908M's route** (`tas`). The warp reaches a room's
  entry, not the state its earlier rooms leave. The route is played
  from a warp, as DozerEncore plays its TAS from a level:
  `emu_digest.py --segment` warps to 56:16 (Blue Resort, the movie's
  first stage), sets the generator (from the part's `# seed`, refilled
  until its hash is the movie's) and the stage's words (D_802AC610: the
  hard-mode flag) to 4908M's at that frame, and from the scene's first
  read gives the movie's pads by the frame relative to it. It writes
  `# set rng=... st=...` there, which the port's `--replay` applies at
  the same read (input.c, digest.c's `port_digest_set`). The movie then
  plays in **us and eu as well as jp**: every stage and boss of its
  route, the last fight, the ending (28:17) and its credits (150,000
  retraces). `--request DELTA:SCENE:SUB` makes the game's own request
  (func_8023AE6C's writes; `# set req=...` on the port) for a room a
  warp can't reach.
- **`extra`**: the scenes outside the stages, from the world select:
  both endings and their credits (28:16 and 28:17, 70,000 retraces),
  the attract's demos (29), the menus 21-23, and the boot with no input
  (the attract loop, 30,000 retraces).
- **`ovl`**: the overlays no other set loads (below, "The
  overlays off the stages"): 20:16 warped to; the title's Options and
  Custom from the power-on by the menus (`menu:options`, `menu:custom`,
  the pads rooms.py's `routes(v)` gives, by the emulator's retraces: eu
  at us's, jp 180 sooner), alone and with
  random input after them (@m1, @m2); 37:16 and 38:16 warped to, with
  the walk and @m1; and the boot with START held (`menu:pak`).

The results (i386, the seed pinned):

| | census (295 pairs) | monkey @m1 | battle setup | 4908M's route from 56:16 |
|---|---|---|---|---|
| us | 282 the same (23 as far as the N64 goes; 116:28 and 126:30 since the heap, 126:18 and 126:19 since the .bss residue's model, below), 13 where both stop | all 257 the same (with the stack byte's last writer, 2026-11-27) | 20 the same (B released until 2500: each plays its stage) | the same, 144,601 frames |
| eu | 282 the same (116:18, 126:18 and 126:19 with them), the rest as us's (the battle stages rerun: eu's input was right) | 248 of 286 the same to the end, 23 credits' shots as far as the N64 goes, 13 where both stop, 126:18 and 126:19 (the same since the .bss residue's model) | 20 the same, every stage entered | the same, 146,210 frames |
| jp | 282 the same (116:19, 126:18 and 126:19 with them), 116:18 where both stop, the rest as us's (the battle stages rerun with the emulator's input below) | 248 of 286 the same to the end, 23 credits' shots as far as the N64 goes, 13 where both stop, 126:18 and 126:19 (the same since the .bss residue's model) | 20 the same, every stage entered | the same, 144,660 frames |

**On 168daf40** (2026-11-28, i386, the emulator's digests of the runs
above reused): `--set census,ovl` gives, in each of us, eu and jp, 298
`same` lines: us and eu 262 to the end (250 census pairs and the 12
`ovl` targets), the 23 credits' shots and the 9 warp artefacts "where
both stop" (below) as far as the N64 goes, and 41:23-26, which loop on
both; jp 261 to the end, with 116:18 a fifth loop. eu's and jp's
`monkey` and `battle` (306 each) are all `same`: 270 to the end (250
rooms and the 20 setups; jp's 116:18@m1 plays to the end), the same 23
and 9 as far as the N64 goes, and the four loops. us's `monkey`,
`battle` and `extra` (315) are all `same` too: the 38 rooms @m1 that had
no emulator digest (the stops above, 126:18 and 126:19) were played on
the emulator, and the extras are as listed below. No difference was
found, so no fix: the census's nine "first differences" in each version
were the line the port's crash cut (now dropped: "Where both stop").

**On x86-64** (2026-11-27; the pools by field at the host's offsets:
"The object pools"): every set run is i386's, result for result and
every port digest byte for byte but the loops' (41:23-26 everywhere and
jp's 116:18, cut by the timeout): us's census (282 the same, the 13
where both stop at i386's frame with i386's first difference; again
after the host arenas, c44b7cbb), monkey (257), battle setup (20) and
extras (9), and eu's and jp's census (eu as us's, 282 and 13; jp 283
`same` lines, 116:18 the one that loops on both). Port side only, against the
emulator digests of the i386 runs, non-ASan builds, both hosts run at
the same commit. eu's and jp's monkey (286 each), battle setup (20
each) and extras (9 each) followed on 439deff1 (after 332dcc77's
calls), against the i386 results of the tables above: every result
line and every port digest i386's, byte for byte, the loops (41:23-26)
too; the only lines that moved are i386's own since those runs (126:18
and 126:19 the same since the .bss residue's model, and 155:16, below),
so no fix was needed. The `ovl` set (us, eu and jp, 2026-11-27, against
the i386 runs' emulator digests) is i386's, every result and port digest,
after one fix: jp's name entry read two arrays as one (f5b0ad9f, "The
overlays off the stages"). Before, the 64-bit runs differed in five ways,
none of them on i386:

- two words that keep a pointer the game only writes were 32-bit, so
  the digest saw a cut pointer (the game didn't read it): 9CAB0.c's
  `unk14.unk8C`, an enemy's task (`tobj` 0xA0, 190 rooms), and the
  copy of an Ent88's object into its 0x30 by 8A7A0.c's func_80270EF0
  through `(s32)` (`ent` 0x30, 19 rooms). Both are pointer-wide now
  (`PORT_IP`);
- 5E3F0.c's func_8024BF04 tested an Ent88's flags at
  `func_802703B4(...) + 0x64`, the N64's offset added to the pointer
  the call returns (no `M2C_FIELD`, so the tools never saw it): on
  the host that is another field, so a CPU player's `0x400` state
  (D_800AEDF0's 0x68) and `0x20` (0x10) weren't cleared, and the
  entities' 0x5C followed (40:24, 40:25, 120:20, from frames 1381, 1315
  and 1362). It reads the Ent88's field by name now;
- the credits' shots 116:28 and 126:30 crashed at frames 1714 and 1839:
  gmalloc's 1 MiB arena, the N64's, held the host's bigger blocks and
  records, and AFBF0.c's func_802957C0 got NULL for its 0x25818 bytes.
  Where pointers are 8 bytes the arena is 2 MiB (`PORT_SBRK_SIZE`);
- us's battle setup 146:16, 148:16 and 149:16 (seed 1) crashed at frames
  3710, 5122 and 1540: 8A7A0.c declares 9CAB0.c's func_802870A8
  without a prototype and passes it the target's pointer, which its
  `s32` parameter cut; func_80284B20 then gave the cut pointer (its
  0x68) to func_802727D8. The parameter is `PORT_IP` now, as its
  siblings func_8027A1F4's and func_80244F34's are (a call through an
  unprototyped declaration is one ptrcast_scan.py can't see;
  proto_check.py does now: "Where pointers are 8 bytes").

us's extras: 21, 22 and 23 the same; 24 and 155 stop on both; 28:17
(the ending and its credits) the same to its end (frame 68,659), the
demos (29) to 18,154 and the attract to 28,607; 28:16 (the other
ending and its credits) the same to the emulator's end (frame 57,160,
into the attract after it). eu's and jp's extras (2026-11-27, on
758adf84) are as us's: 21, 22 and 23 the same; 24 and 155 stop on
both (eu at frame 1054, jp at 856); 28:16 the same to the emulator's
end (eu 66,844, jp 57,085, into the attract after it); 28:17 to its
end (eu 69,041, jp 68,555); the demos (29) to 19,159 and 18,098; and
the attract to 28,926 and 28,607 (its digest has no retrace column
without a warp, so `rooms.py`'s "N64 stops" there is the harness's).
Since f85a5ce0 (87D80.c's cells past the layers) 155:16 no longer
stops on the port, on any host: the same as the emulator to where the
N64 stops (us 1033, eu 1054, jp 856), then the port plays on. The warp
artefact's room has func_8026D620 write 35 cells into layers 52-55 of a
map with six (0x27000-0x2A000 bytes past D_800B15D8, past D_800B5F20
too), which the N64 does and then hangs; the port used to write them
into `port_rdram` as well and crash there (exit -11), and now leaves out
what lands past D_800B5F20. 24:16 still stops on both.
The Rainbow Palace boss's 126:18 and 126:19 differed in all three
versions until the port modelled the .bss residue (below): now the same.

**The overlays off the stages** (us, 2026-11-27; eu and jp below). The scene table at
ROM 0x30800 gives each scene its bank and the bank's index its overlay
(40FB0.c's func_8022691C): bank 0x09 has 20-23 (ovl_09_01-04; 24 has
no entry), 0x0A 25, 26, 28, 29, 27, 36 (ovl_0A_01-06 in that order),
0x0B 32, 33, 35, 37, 38, 31, 34 (ovl_0B_01-07), 0x16 155 (ovl_16_01;
156-164 have no entry). A scene is asked for by func_8023AE6C (ZeroJump
0x0F00 in the overlays) and the tables of AFBF0.c (the credits), B11F0.c
(the attract) and ovl_0B_02 (the world select). The overlays the
coverage's runs never loaded:

- **ovl_09_01-04** (20-23): an empty room each (a model, a camera, no
  object): nothing asks for them. 20 is D_802AC5D4's value from the
  boot to the first request (54E40.c's func_8023DB0C: the digest's
  first scene), but the boot loads 32 or 36 itself (54BE0.c). 21-23 are
  `extra`'s, 20:16 `ovl`'s: the same (to frame 5,714).
- **ovl_0A_03** (28, the ending) and **ovl_0A_04** (29, after the
  credits: AFBF0.c's lists end with 28 and 29) run in `extra`'s 28:16,
  28:17 and 29:16 and 4908M's route: the same.
- **ovl_0A_06** (36, the Controller Pak menu): 54BE0.c's func_8023A3E0
  loads it in place of the title when controller 1 holds START at the
  boot's first read (40040.c's func_8023A22C). With no pak (the port's
  pfs.c has none, nor has the emulator's input plugin) it keeps the
  legal screen, polls the pak and asks for the title (32:16) at frame
  360. `menu:pak`: the same to the emulator's end (2,638, through the
  attract). The menu itself needs a pak on both.
- **ovl_0B_05** (38, Options) and **ovl_0B_04** (37, Custom: the
  bomber's name and parts) are the title menu's fourth and third
  entries (ovl_0B_01's 80044C00 calls), Custom through the file select
  (31:17, ovl_0B_06's 0x25 request). `menu:options` and `menu:custom`
  play them from the power-on. Options is the same (alone and @m1, @m2,
  and 38:16 warped; its sound test and ending entries stay locked with
  story.us.eep). Custom differed from the first character pressed
  (frame 1,403): its cursor's box at (61685, 44277) where the N64 has
  (230, 162). The character pages' Nav table, &D_ovl0B_04_80048DCC[0],
  goes on into D_ovl0B_04_80048DDC, 48 Navs that are bytes in the C, and
  a little-endian host read their s16s swapped; under `TARGET_PC` the
  two are one `Nav[50]` (2937e38c). Then all five Custom targets are
  the same to the end.
- **ovl_16_01** (155): the other overlays' template built `-g`, its debug
  messages kept; nothing asks for 155 (no request, no table holds it,
  4908M's whole game never loads it). Warped to or requested from the
  last bosses' rooms (`--request`, 136, 140, 141) it runs 35 frames and
  reads its file through NULL (404C0.c's func_8022616C), on the N64 as
  on the port (`extra`'s 155:16, where both stop).

eu's and jp's `ovl` (2026-11-27). On the emulator eu's boot and title
come at us's retraces (27:16 from 421, 32:17 from 541, 38:16 and 31:17
from 963, 37:16 from 1317), so eu plays us's pads; jp's title comes 180
retraces sooner (27:16 from 224, 32:17 from 361), and its routes are
us's with the title's taps ending at 480 and the rest 180 sooner (38:16
and 31:17 from 783, 37:16 from 1137). START held at the boot takes
both to ovl_0A_06 (32:16 at 412; with no input the boot goes to 27:16).
All twelve targets are the same on i386 in both: 20:16 to frame 5,785
(jp 5,719), `menu:pak` to the emulator's end (2,724, jp 2,633, through
the attract), Options and Custom alone, @m1 and @m2, and 37:16 and 38:16
warped, alone and @m1, to their ends (2937e38c's table holds eu's and
jp's pages too). The routes' targets used to rewrite one route file at
once, and eu's `menu:options@m1` once read it cut and played the
attract; each writes it whole now. On x86-64 jp's name entry crashed
(37:16 warped at frame 874, `menu:custom` at 1194, in 9A5F0.c's
func_80280A74 on a NULL string): jp writes the page's texts with one
func_ovl0B_04_80043A24 of six from D_ovl0B_04_800493A8, its one Item and
the first five of D_ovl0B_04_800493BC, adjacent in the ROM; i386 happened
to place the two arrays together, x86-64 (an Item 0x18 bytes) didn't.
Under `TARGET_PC` they are one `Item[14]` (f5b0ad9f), and every target
is then the same on both hosts, in us, eu and jp, every port digest
i386's byte for byte.

**The heap's 1 MiB** (us, 2026-11-27): while the asset cache's blocks
were PORT_ASSET_PAD (0x200) bytes longer in gmalloc's arena too, the
port's game heap (40300.c's sbrk arena, 1 MiB as on the N64) ran out
where the N64's doesn't, and a malloc gave NULL: in 28:16 at frame
48,957 (AFBF0.c's func_802957C0, the credits' last picture, 0x25818
bytes), and in the credits' shots 116:28 (1742) and 126:30 (1839)
warped to (9A5F0.c's func_80280814, 6408 bytes). With the block the
N64's size in the arena (the pad only with `PORT_HOST_MALLOC`: "Past a
host-malloc block") all three are the same: 28:16 to the emulator's end,
116:28 and 126:30 as far as the N64 goes (2363 and 2478, the credits'
next scene).

Where pointers are 8 bytes (x86-64) the same three ran out of the
arena for another reason, gmalloc's table and the game's blocks with
pointers being longer: the arena is 2 MiB there ("The scattered
layout", "Every room").

jp's monkey and battle setup (2026-11-27): the monkey's differences
are the census's artefacts and the residue. Two credits' shots, 116:28
and 126:30, ran out of gmalloc's arena with the monkey's input where
the N64 didn't (malloc gave NULL at frames 1563 and 1663): the asset
cache's blocks were `PORT_ASSET_PAD` longer ("Past a host-malloc
block"); with the N64's size both go as far as the N64. The battle sets
had played `port/tools/inputs/battle.jp.txt`, moved to the port's boot,
on the emulator, which then never left the attract (the census's
144-153:16 too): `rooms.py` gives the emulator `tools/inputs`', and the
ten stages and the twenty setups are the same.

eu's monkey and battle setup (2026-11-27, after the heap's fix and the
battle input's): as jp's. The monkey's 286 give 248 the same to the
end, the 23 credits' shots as far as the N64 goes, the 13 artefacts
below (the port crashes on the NULL a few frames before the emulator
hits a reserved opcode or stops) and the residue; the twenty setups
are the same and enter every stage. eu never had a port copy of its
battle input, so its census's 144-153:16 played the stages before
too (rerun: the same).

**Where both stop.** A warp can enter a room in a state play never
gives it; then the N64 itself dies or hangs, and the port stops reading
the controllers there too: it crashes (a read through NULL, exit -11;
the credits' next scene, exit 1) or, for a hang, `rooms.py`'s timeout
(`the port loops`). A crash can cut the port digest's last line, which
`rooms.py` drops (2026-11-28; before, the cut line was the "first
difference" of nine targets, and of eight in jp, whose 46:19 happened to
be cut in the frame number). These are the warp's, not the port's:

- the credits' shots (the AFBF0.c lists, 23 of the census's pairs, as
  92:16 and 97:16 above): the room plays its shot, then asks the
  credits' next scene, NULL outside the credits (scene 16795685 in the
  digest); the port gives the N64's (`port_credits_next`);
- the attract's demo entries out of the attract (41:29, 80:17, 80:22):
  B11F0.c's func_80296D4C is given no demo (NULL) and writes its header
  through it;
- rooms whose objects the earlier room makes (45:22, ovl_0C_06's mover,
  and 46:19, ovl_0C_07's lift, `obj->unk40` with `obj` NULL; 48:19,
  ovl_0C_09's object, read by 48600.c's func_80232AC8 through NULL);
- 116:32, 126:32, 126:33, 24:16 and 155:16: the scene's file is in
  another bank (NULL), the N64 stops at the load;
- 41:23-26: the room hands over to 40:21-22 or 41:27-28, which loop
  forever in func_8022FDE8 waiting for an object the warp didn't make.

In 48:19, 116:32, 126:32 and 126:33 the port's last read is the N64's
(the port crashes within the frame after it). In the other five the N64
reads the controllers a few frames longer (eu and jp: 13 for the demo
entries, 7 and 8 for 45:22 and 46:19; us 11 to 13, 5 and 7): ZeroJump's page at
virtual 0 is mapped writable ("Reads through NULL"), so the NULL
pointer's fields are its words (0x40 is 0 there, so `obj->unk40` is
NULL again) and the writes land in ZeroJump's own code: the mover and
the lift write their x, z and angle into the page's words 0x10-0x20
each frame, and the demo its header and pictures from word 0. The N64
goes on until something calls through the code it overwrote; the port,
which has no such page to write, stops at the first access. What the
N64 does in those frames is the overwritten code's, which no port can
follow; the digest is the same in every frame both have.

**Overlay .bss residue.** The N64 doesn't clear an overlay's .bss when
it loads one: 40FB0's func_8022691C inflates the image (text, .data,
.rodata) into the slot at 0x80043000 and calls it, so past the image
the slot keeps what was there. That is IPL3's copy of the ROM's first
MiB (ROM 0x1000 on at 0x80000400, again at each NMI) as the overlays
loaded since left it: their images, and their .bss and .data as they
were when the next one was loaded. A scene's overlay is loaded only
when the scene changes (a room's phases, 126:16 to 126:19, are one
scene), so in play a room's own words stay. Rainbow Palace's boss
(ovl_12_05) entered warped with 126:18 or 126:19 (the second and third
phases) reads D_ovl12_05_8004AC74 first, which the phase before sets as
it ends (func_ovl12_05_80044534) and the warp skips. After the world
select's overlays (0B_01, 0A_05, 0B_01, 0B_06, 0B_02: none reaches
0x8004AC74) the N64 has the ROM's word there, 0x00401825 (main_code's
text at ROM 0x4B874; the emulator's RDRAM before and after the load is
the ROM's over the whole .bss), and the boss differed from frame 1034
(eu 1055, jp 857). The port models it (port/src/overlay.c,
`TARGET_PC`'s 40FB0): `port_ovl_slot` is the N64's slot, the ROM's
bytes at the boot and each NMI with every image inflated into it, and a
table of .bss words takes those read before they're written from it
when their overlay loads (D_ovl12_05_8004AC74, 0x84 past the image in
us, eu and jp) and puts back those that reach them when theirs leaves:
12_05's own, and 10_06's, 10_07's, 10_09's and 10_13's s32 arrays
(the other overlays reaching 0x8004AC74, 13_01 to 15_02, have text
there). Only that word is read: with it the N64's, both rooms are the
same to the end in us, eu and jp; the rest of 12_05's .bss can stay 0.
Something else writes the slot too (0x8004B424-0x8004B66C hold return
addresses in the world select; no overlay's image or .bss), which the
model leaves out: it doesn't reach 12_05's .bss. The same mechanism
would give ovl_0C_05's entrance facing (a warp artefact above) its
world select bytes, if a warp with sub-mode 16 ever needs it.

**Black Fortress's boss** (116:18 in eu, 116:19 in jp) read through
NULL on the port: 6BBE0.c's func_802553D4 tests the flags of the Ent88
func_802703B4 gives a CPU player before testing it for NULL, and with
none the N64 reads ZeroJump's page. The port reads the same
halfword with `port_null_word` (`TARGET_PC`); both rooms are then the
same to the end. jp's 116:18 is one **where both stop**: the CPU
player is put back near player 0 while player 0 falls into a pit, and
every cell within 80 of it is one func_80251AC8 refuses (0x10 and
0x8010), so the loop that picks a cell (no yield) never ends, on the N64
(mupen64plus: the PC, sampled from retrace 3300 to 4000, in
func_8022F550 and what the loop calls; player 0 at the port's x, y, z) as on the port. The N64's
other threads still read the controllers for two more frames (to 3026,
the rows showing the loop's random positions), the port's stop at the
loop (3023).

Found by a scan, not by a run, and fixed under `TARGET_PC` as
ovl_10_05's was ("The TAS"): the three other Black Fortress rooms with
**followers** read
their positions before the followers exist (until the player comes near,
the pointer is NULL and the N64 reads ZeroJump's page): ovl_10_01
(D_ovl10_01_80047618), ovl_10_03
(D_ovl10_03_800472D8) and ovl_10_06 (D_ovl10_06_8004B9A4). The port
reads them with `port_null_word`. The patterns 4908M showed were looked
for everywhere: no other `s64` built from two words in a union (426E0.c's
halves are native.c's `U_HALVES`, 949A0.c's already fixed), and reads
through a pointer before its NULL check (a scan of every function) found
only these; the others are guarded by an invariant (the fades of
ovl_10_07-09 and 10_12 run only after their object is made).

#### Off the route

A warp enters a room as nothing before it has left it: no switch
pressed, no door open, a boss in its first phase. 4908M's route
(rooms.py's `tas`: the movie's pads from a warp to 56:16, in us, eu and
jp) plays every stage and boss of the any% route, so it reaches those
states. Since 2026-12-10 the set has 2350M's "100%" route the same way
(`seg:56:16:537:206625:2350M`, from build/tas/2350M.digest.txt, test.py
tas's): every world's stages again for their gold cards, then Rainbow
Palace and the other ending. In jp the emulator's run from the warp
follows the movie's, every one of its 199 scene runs at the same frame
to the ending (28:16); the port follows it, the same at every frame,
all 213,837 (since the plank fix of "The TAS"; docs/TAS.md, "On the
port"). Its coverage and branches are below. `port/tools/route.py` (port only, no emulator)
plays the route to a **branch point** and gives controller 1 to the
monkey there:

```
port/tools/route.py points ROUTE [--every N]                  # the branch points
port/tools/route.py run BUILD OUT ROUTE [--seeds 1,2,3] [--every N] [--flee 1] [--after N] [-j N]
```

- ROUTE is the route's digest: rooms.py's `OUT/56_16_seg541.emu.txt`
  (the emulator's, from `--set tas`; 2350M's `56_16_seg537_2350M.emu.txt`), or the port's own digest of that
  replay (the same pads). The run replays it (`--replay`, `PORT_WARP=56:16`,
  story.<v>.eep, PORT_SEED 0x1997, PORT_NO_DRAW) with
  `PORT_REPLAY_END=FRAME` (input.c: the last part ends before that
  frame, so the replay is over at the first read of it) and
  `PORT_MONKEY=SEED:0`, which then has the pad, for `--after` retraces
  (4000).
- The points are the route's room entries (each read where the scene
  or sub-mode changes to a stage's room, 40-153), and with `--every N`
  every N frames inside a room too (a boss's later phases); `--only`
  takes their names (`86:16+1000`) or a scene (`86:`). The first run is
  the route alone (OUT/route.port.txt, which gives each point's retrace).
- `--flee 1` is `PORT_MONKEY=SEED:0:0:1`: after each bomb it drops (an A
  tap) the monkey runs from it at full tilt in one of the 16 directions
  for 60 to 123 retraces and drops no other until then; it draws the
  generator as the plain monkey does, so FLEE 0 is the same run as
  before.
- Each run leaves OUT/<point>_<s|f><seed>.res (one line: the exit, the
  branch's retrace, the last scenes asked for, the sanitizers' reports,
  the scattered check's), .err, a coverage build's OUT/prof and a check
  build's OUT/<run>.scat, as stages.py's.

us has 59 room entries on the route (81 points with `--every 1000`:
the boss fights); replayed with PORT_NO_DRAW the 59 runs take 30
seconds on x86-64. The monkey loses its lives in the room it is given
(about 600-2000 retraces each, with FLEE about the same: the rooms'
enemies kill it as often as its bombs), and the game over takes it to
the title.

**What it reaches** (us, x86-64, 2026-12-04, the coverage build of
"Coverage"): `rooms` is the census, monkey @m1 and battle setup sets of
"Every room" (572 runs, the emulator's digests replayed), `+ route` adds
the route alone, `+ branches` the 81 points with seeds 1, 2 and 3, with
and without FLEE (486 runs), lines run of 144,306:

| | rooms | + route | + branches |
|---|---|---|---|
| total | 62.5% | 67.6% | 68.4% |
| main code (src/*.c) | 77.3% | 79.4% | 79.7% |
| ovl_0C (Green Garden) | 58.2% | 72.4% | 72.6% |
| ovl_0D (Blue Resort) | 59.1% | 61.9% | 62.2% |
| ovl_0E (Red Mountain) | 57.8% | 63.1% | 63.1% |
| ovl_0F (White Glacier) | 74.9% | 78.9% | 81.9% |
| ovl_10 (Black Fortress) | 60.6% | 65.1% | 65.3% |
| ovl_12 (Rainbow Palace, off the route) | 73.2% | 76.2% | 76.2% |
| ovl_13-15 (the last bosses) | 60.7% | 69.2% | 72.4% |

So the route's own states are most of it (+7,437 lines: ovl_0C_09 30% to
66%, 0C_06 55% to 81%, 0E_02 41% to 72%, ovl_13_02 44% to 63%,
ovl_12_06 68% to 93%), and the random play from them a little more
(+1,176: ovl_14_02 71% to 81%, ovl_0F_04 68% to 84%, ovl_15_01 88% to
92%, ovl_13_02 to 65%; FLEE gives most of 0F_04's). What is still not
run in a stage overlay is what neither the any% route nor random input
does: the rooms the route skips (Rainbow Palace, 10_06's 18%), the
switches and paths a TAS doesn't take, and the bosses' phases it skips.

**Under the layout checks** (us, x86-64, `--timeout 600`): ASan and
UBSan (the arena, `PORT_SANITIZE_RECOVER`) on the 59 room entries
(seed 1) found two reports, both in the route itself, both fixed under
`TARGET_PC` (below); after them the route and the 243 runs of the 81
points with seeds 1-3 report nothing, and so do the route and the
scattered check build (seed 1) over the same 243, and the first 30 of
the FLEE runs under ASan (the rest of FLEE's, under either check, were
cut for time: about two hours a set of 243 at 15 at a time). The two:

- ovl_13_02's func_ovl13_02_800461E0 (Blue Resort's last boss,
  137:16) gives 0x182B (func_8022F808) one `f32` for the three floats it
  writes, and 0x1D11 (func_80233C80) reads them back: on the N64 the
  frame's next two words, unused; a `Vec3f` on the host, as the 0x1803
  callers in "Every stage" (no other caller of 0x182B passes one float);
- ovl_0B_02's func_ovl0B_02_800454F0 (scene 33, after Green Garden's
  last boss) walks
  its 4x4 table's 16 words as `tbl[0][i]`: flat on the host, as the
  same file's 800431C4 does.

The route's digest is the emulator's after both, every frame.

**2350M's route** (jp, x86-64, 2026-12-10, a coverage build of jp):
the route alone (230,000 retraces) and random play from its 254 points
with `--every 1000` (its room entries, each visit its own point since
`N:S#2`, and the boss fights every 1000 frames), seeds 1, 2 and 3, 762
runs (about an hour at 12 at a time); all exited 0. Lines run of
151,451:

| | route | + branches |
|---|---|---|
| total | 56.3% | 61.6% |
| main code (src/*.c) | 68.3% | 72.1% |
| ovl_0C (Green Garden) | 63.4% | 66.7% |
| ovl_0D (Blue Resort) | 70.2% | 75.8% |
| ovl_0E (Red Mountain) | 65.2% | 69.2% |
| ovl_0F (White Glacier) | 72.6% | 81.1% |
| ovl_10 (Black Fortress) | 56.6% | 59.9% |
| ovl_12 (Rainbow Palace) | 77.4% | 79.8% |
| ovl_13-15 (the last bosses) | 62.6% | 81.2% |

Rainbow Palace, which 4908M's route skips, is run by the route itself
(ovl_12_05 86%, 12_06 79%, 12_01 66%), and the branches add most in the
last bosses (ovl_15_02 46% to 69%, 15_01 60% to 86%, 14_02 61% to 80%,
14_01 65% to 82%, 13_01 68% to 87%) and in ovl_0A_02 (39% to 71%)
and ovl_0B_02 (78% to 96%). Not yet run with FLEE, and not set
against 4908M's (us's) table, which counts the room sets too. The route
alone under ASan and UBSan (jp, x86-64, the arena,
`PORT_SANITIZE_RECOVER`; its digest still the emulator's at every
frame) gave one kind of report, in ovl_0D_03's func_ovl0D_03_800457F8
(and ovl_0D_02's func_ovl0D_02_80045274 has the same code): the debris spawned at a random
one of 11 corners, `&tbl[idx][0][r]` over a `Vec3f [3][4]`, flat on the
N64 and on the host too, but out of the row's bounds; under `TARGET_PC`
they index `[r / 4][r % 4]`, as ovl_0B_02's table, and the route then
reports nothing (and is the emulator's at every frame). (The plank fix above
came first: before it ASan would have reported its stack write.)

#### Coverage

`port/tools/coverage.py` measures it with clang's source coverage:

```
cmake -S port -B build-port-cov -G Ninja -DCMAKE_C_COMPILER=clang -DPORT_SDL=OFF \
      "-DCMAKE_C_FLAGS=-fprofile-instr-generate -fcoverage-mapping"
port/tools/coverage.py run build-port-cov OUT --wide -j 20     # about 45 minutes
port/tools/coverage.py report build-port-cov OUT/base.profdata OUT/wide.profdata [--by overlay|file] [--md]
```

`run` takes test.py's legal, menus, battle and story scenarios and the 77
stage runs (`base`), and with `--wide` the monkey's 233 runs (seeds 1, 2
and 3 and the two of `--extra`) too (`wide`). `report` gives the
functions and lines run by group (the main code, the libraries, the host,
each overlay bank), by overlay or by file, from `llvm-cov export
-summary-only`. us, x86-64, 2026-11-20 (lines run; "gen" is mostly
ZeroJump's stubs, one per overlay entry):

| group | lines | base | wide | gained |
|---|---|---|---|---|
| main code (src/*.c) | 37029 | 69.0% | 74.0% | +1851 |
| ovl_09 (never run) | 365 | 0% | 0% | |
| ovl_0A (logos, opening, attract) | 5886 | 34.7% | 52.4% | +1043 |
| ovl_0B (title, menus) | 7061 | 33.3% | 41.1% | +553 |
| ovl_0C (Green Garden) | 7912 | 29.0% | 33.8% | +377 |
| ovl_0D (Blue Resort) | 5468 | 48.3% | 51.3% | +166 |
| ovl_0E (Red Mountain) | 6575 | 41.1% | 42.1% | +68 |
| ovl_0F (White Glacier) | 6449 | 48.0% | 49.5% | +98 |
| ovl_10 (Black Fortress) | 12408 | 29.0% | 30.9% | +237 |
| ovl_12 (Rainbow Palace) | 3308 | 31.6% | 37.3% | +189 |
| ovl_13-15 (the last bosses) | 17779 | 54.9% | 62.3% | +1309 |
| ovl_16 (the ending, never run) | 194 | 0% | 0% | |
| ovl_17 (battle stages) | 3070 | 52.1% | 58.4% | +194 |
| gen | 17608 | 53.6% | 58.2% | +802 |
| port, libmalloc, include/ | 7363 | 71.8% | 72.8% | +74 |
| total | 138475 | 51.6% | 56.6% | +6961 |

(The four scenarios alone ran 22.5% of the lines.) The biggest gains per
overlay: ovl_0A_05 10% to 90% (the attract and menus runs), ovl_17_01 23% to
85%, ovl_10_11 23% to 56%, ovl_0B_02 51% to 74%, ovl_0B_07 33% to 63%,
ovl_0C_06 29% to 43%; most stage overlays gain little or nothing: what
they don't run is what the room's progress unlocks (switches, doors,
the bosses' later phases, the rooms past the first's exit), which random
input in one life doesn't reach. Never run in these: ovl_09, ovl_0A_03,
0A_04, 0A_06, ovl_0B_04, 0B_05, ovl_16. `rooms.py`'s `extra` and `ovl`
load them ("The overlays off the stages"); on the coverage build
(2026-11-27, `LLVM_PROFILE_FILE` around `rooms.py run`, the runs that
stop as the N64 does written out under gdb at the fault), lines run,
base, then base with `extra`, then with `ovl` too:

| overlay | lines | base | + extra | + ovl |
|---|---|---|---|---|
| ovl_09_01 | 84 | 0% | 0% | 50.0% |
| ovl_09_02-04 | 281 | 0% | 54.4% | 54.4% |
| ovl_0A_03 (the ending) | 1070 | 0% | 96.0% | 96.0% |
| ovl_0A_04 (after the credits) | 534 | 0% | 46.4% | 46.4% |
| ovl_0A_06 (Controller Pak menu) | 876 | 0% | 0% | 15.6% |
| ovl_0B_04 (Custom) | 1305 | 0% | 0% | 69.8% |
| ovl_0B_05 (Options) | 614 | 0% | 0% | 49.5% |
| ovl_16_01 | 194 | 0% | 8.2% | 8.2% |

(The coverage build is x86-64. Built before d05997b9, its 28:16 ran
out of the 1 MiB heap at the credits' last picture, AFBF0.c's
func_802957C0, since the 8-byte pointers' structures are larger;
gmalloc's arena is 2 MiB on 64-bit hosts since, "Where pointers are 8
bytes".)

**Every room's entry** (us, 2026-11-27): `rooms.py run` gives the port
a profile too (`OUT/prof`), so the census's 286 entries ("Every room",
the emulator's digests reused) ran on a coverage build of fa07226b
with test.py's four and stages.py's runs (`base` and `wide`, as above:
56.3% of 142,553 lines). The census adds 13,045 lines: **65.5%**. By
group, wide then with the census: the main code 74.9% to 78.7%, ovl_0C
33.8% to 56.9%, ovl_0D 51.3% to 59.7%, ovl_0E 42.1% to 58.3%, ovl_0F
49.5% to 72.8%, ovl_10 30.8% to 58.4%, ovl_12 37.3% to 59.2%, ovl_14
59.7% to 63.0%, gen (ZeroJump's stubs) 58.7% to 71.5%; ovl_0A, 0B,
13, 15 and 17 gain nothing (the census enters the stages' rooms). The
census alone runs 58.0%. (stages.py's attract run went past its 600 s
there, at 23,131 retraces.)

## How it works

### The build

`port/CMakeLists.txt` compiles every C file of `src/` but libultra (the
host has its own; but `io/vitbl.c`, the VI modes the scheduler picks from,
data only, with ultralib's `viint.h` after the port's headers) with `-DTARGET_PC -D<VERSION>`, `-std=gnu89
-fsigned-char -fno-strict-aliasing -fwrapv -ftrivial-auto-var-init=zero
-ffp-contract=off` (and on x86 `-msse2 -mfpmath=sse -malign-double`:
SSE's rounding, o32's alignment), errors only for what a host can't take,
the port's SDK headers (`port/include/sdk`: DozerEncore's, with
F3DEX's macros added) and `-include port_game.h`; gmalloc as the Makefile
does; and four generated files:

- `asm_data.c` (port/tools/asm2c.py): main_code's microcode, the only
  data that isn't C, each of its five labels an array of bytes ("The data
  still asm").
- `zerojump.c` (gen_zerojump.py): every ZeroJump stub as a C function that
  calls its target ("ZeroJump").
- `regions.c` (gen_regions.py): the fixed addresses the game's C doesn't
  define itself, each an object of its own, and the table of all of them
  ("Memory", "The default layout").
- `overlays.c` (gen_overlays.py): the overlays' table.

The game's C is compiled through `tools/cdata.py`, which takes the ROM's
data out of it ("The ROM's data").

### The ROM's data

A published executable can't carry the ROM's bytes (docs/ROADMAP.md,
phase 6, "Hosts and packages"). The code is ours (the game's C compiled
by the host's compiler, no asm text: ZeroJump and boot.c are C), so what
the ROM gives a build is its initialized data: the game's C initializers
(`tools/data_c.py`'s, in `src/`, and libultra's VI modes), `asm_data.c`
(asm2c.py's, main_code's data that is still asm), and the overlays' `.data`
and `.rodata`. The archives (the pictures, the models, the sound) were
never in it: the game reads them from the ROM at run time.

**The check.** `port/tools/rom_free_check.py BINARY` (an ELF, a `.exe`,
a Mach-O, universal too, or the `.wasm`) scans the binary's initialized
data (an ELF's allocated PROGBITS sections that aren't code, a PE's
initialized data sections, a Mach-O's sections that are in the file and
aren't code, every slice's, a `.wasm`'s memory as its data segments make
it) for the ROM's code image
(tools/layout.py's: the ROM below 0x120000, every overlay inflated;
`--assets` adds the asset archive's members). A run is a stretch of 4-byte
chunks each equal to the ROM's chunk at the same distance in one of the
orders a host gives a word's fields (as it is, the word reversed, its
halves reversed, one half reversed), so a table of floats, halfwords or
mixed structures in the host's order counts as well as a string; it is
at least 32 bytes and has a 32-byte stretch of 6 or more distinct byte
values (zeros or 0xFF alone don't count; a run's own zeros do). It says
how many bytes, by section, by the ROM's module and by symbol; `--json`
lists every run with its symbol and the ROM's address and subsegment.

Before (us, 2026-11-27, every byte of a run counted, zeros in it too):

| build | bytes | where |
|---|---|---|
| Linux i386 | 75,096 in 2,126 runs | `fuse64rd` 24,268 (main_code's and boot_code's data: the RSP microcode's data `D_8029D320`/`D_8029E750` 8.8 K, the VI modes `port_asm_1AFB0_data` 3.4 K, the tables), the overlays' `fuse64d_*` 46.8 K, `.rodata` 4.0 K (the game's strings) |
| Linux x86-64 | 67,219 in 1,890 runs | the same, shorter where a structure holds pointers |
| WebAssembly (node) | 108,267 in 2,404 runs | the same; the zeros between the data segments count where a run spans them |
| Linux i386, jp | 72,960 in 2,124 runs | as us's |

By the ROM's module (i386): main_code 21.8 K, boot_code 3.4 K, the
overlays the rest (ovl_0B_04 3.9 K the most).

**The game's C's data.** The game's C is compiled from copies of its
files whose initializers have zeros where the ROM's values were, with
a table of where each value comes from in the code image
(`port/tools/cdata.py`, CMake's compiler launcher of the game's C, on by
`PORT_ROM_FREE`). Nothing in it depends on the compiler that builds the
port: the copy is made from the C and the table from where the ROM has
each variable, so every target and every clang gets the same.

- The AST (the build's own compiler, `-Xclang -ast-dump=json`) gives each
  variable with an initializer at file scope, each function's `static`
  variables with one, each automatic aggregate a function initializes
  with constants (an array of floats, a structure: IDO copies a template
  of it from `.data`), and each string literal that becomes a pointer.
  The files it rewrites are the game's under `src/` (not libultra's or
  libmalloc's), the headers there too (ovl_0F_10's `statics.h`).
- A probe (the file, with the function's variables at file scope, then
  each value's offset) compiled for i386 with `-malign-double`, which
  lays a structure out as the N64 does (4-byte pointers and longs,
  doubles 8-aligned), gives each value's place and width on the N64, and
  the C's bytes.
- Where the ROM has each variable: from the extract, the N64 link's map
  (`build/<v>/bm64.<v>.map`, so `make VERSION=<v>` first) by the
  variable's name, or, for a static, found by its bytes among its
  object's sections; each value is checked against the code image
  (`assets/code.bin`), a value the port changed is left as it is, and a
  halfword the port writes in its bytes' order (`PORT_U16_BYTES`) is
  taken byte by byte. A string literal is found by its bytes in its
  object's `.rodata` first. From the snapshot, from its `cdata.json`
  ("The snapshot"), with a check that the C still has the values it
  counted (a stale snapshot fails the build).
- The copy (`gen/cdata/<file>/c/`, `#line` naming the original, so the
  lines and `__FILE__` stay): each such initializer has only what isn't
  the ROM's (pointers to the game's names, the replaced strings), in a
  designated or positional form that keeps the variable's size; a
  `const` one loses its const (the compiler would fold the zeros); a
  function's static is declared before the function instead, and an
  automatic aggregate is copied (`__builtin_memcpy`) where it was
  declared from a zeroed static before the function; each string literal
  is a zeroed `static char` array of its size. The file's table,
  `port_cfill_<file>`, is at its end, and `gen/cdata_list.c` lists the
  tables. An entry is {where, image offset, width, n1, n2, host stride,
  N64 stride}: n2 runs of n1 values of 1, 2, 4 or 8 bytes (big-endian in
  the image), the runs a stride apart (an array of structures' field).

Two of the game's habits needed the source to say otherwise for the port
(both `#ifdef TARGET_PC` or the port's flags): 14B0.c's `SC_ASSERT`
stringizes its expression, a literal that isn't in the file (the port
passes `""`: the stub ignores it), and clang turns a `switch` over
constants into a table of them (func_8024A824's angles are 5E3F0's
`D_802A0DE8`), which `-fno-jump-tables` stops. us: 116 files, 1,082
variables (65 of them a function's automatic aggregates), 22,615 values
and 160 strings, all found in the code image, none left as it is (6
halfwords taken byte by byte).

**The fill.** `host_rom_fill` (romfill.c) runs in `load_rom`, before
anything reads the game's data: it builds the code image from the
player's ROM as tools/layout.py does (the ROM below the first archive,
then each overlay archive's members but the index, inflated by an LZSS
decoder of its own), checks the asm data's bytes against their checksum
(another ROM, or one whose data differs, stops with a message naming the
ROM it wants), and puts every value of both tables in place in the
host's order. A variable whose initializer is all zeros now is in `.bss`,
which the soft reset and an overlay's loading clear: `host_rom_refill`
puts the values in that range back from the code image, which it keeps
(boot_code's VI modes, asm data, had been in the reset's `.bss` and were
cleared by a reset before this). The reset's copy of the data and the
overlays' copies (port_reset_init, port_overlay_init) are taken after
the fill. A build with `PORT_ROM_FREE=OFF` compiles the C as it is and
has empty C tables.

**The microcode's fill.** `asm_data.c` has none of the microcode's bytes
(the asm data's, when main_code's data was still asm): asm2c.py makes
them zeros and writes `asm_data_fill.c`, a table (`port_asmfill`) of where
each run of bytes goes and where in the code image it comes from (romfill.c
also takes big-endian halfwords or words, or a word in a pointer's slot,
which the asm data had), with the image's size and an FNV-1a checksum of
the bytes (about 12 KB of them: it tells this version's ROM from any
other, and says nothing of any one value). `host_rom_fill_check` (the ROM
finder) checks that checksum alone, writing nothing.

**The check.** After every link of a build from the extract,
`rom_free_check.py --max 0 --objects` fails the build if anything of the
ROM's is in the executable; a build from the snapshot has no ROM to
check with (the snapshot's own check, below, and a build from it is the
extract's file).

Checked (us, 2026-11-27; clang 23 unless said): from the extract, the
post-link check finds nothing in Linux x86-64 and i386, aarch64 and
Windows x64 by zig (cross-aarch64.cmake, cross-win64.cmake), and the
`.wasm` (node and the page; emscripten 6.0.12); the AppImage's
executable (before and after linuxdeploy) and the AppImage nothing
either (`--all` finds the same library's counting tables as the `.wasm`
has, below). test.py's seven scenarios give the references on i386 and
x86-64, from the extract and from the snapshot ("The snapshot"), and
`legal` on the `.wasm` under node, zig's aarch64 under qemu, zig's
Windows x64 under wine (headless: wine's first start hung on its prefix
setup with a display) and jp's i386. Three things were the compilers': the
switch tables (above), zig's `cc -fsyntax-only` failing after it printed
the AST (it wants an object; cdata.py takes the AST), and gfx.c's
comparison with the F3DEX microcode's 32-byte name, a string in the
host's code that zig's builds kept whole (two halves now).

Not counted, and so left:

- **Shorter runs.** At 16 bytes the check finds 7.7 K more on i386, most
  of it zeros with a `1.0f` or two that match another overlay's data by
  chance, and a few short strings of the game's (`"WM1 WG1 WAP WSH "`,
  `"Layer Unit\n"`). A threshold that low would take out the port's own
  data too, which is harmless (the fill gives back the same bytes) but
  would put the bytes main reads before the fill (its own strings) at
  risk.
- **Doubles and 64-bit integers**: a host's order reverses all eight
  bytes, so each 4-byte chunk is the ROM's neighbour; the game's data has
  few, and none in a run long enough to show.
- **What the code holds as constants**: a compiler may build a small
  initializer in the code (an immediate), and the text isn't scanned
  (`--all` scans the whole file, debug information included; not run on
  these builds). A table it makes of a `switch`'s constants is data, and
  `-fno-jump-tables` keeps those out.
- **Coincidences with the assets**: `--assets` finds one 32-byte run, a
  texture load's commands (`E8000000 ... F0000000 073FC000`, the gbi
  macros' bytes) that every model in bank 0x18 has too.
- **macOS**: checked on zig's cross builds ("Packages"), arm64 and
  x86-64 and the two as one universal file: nothing, with `--objects`
  (the build's Mach-O objects) and `--all`; the same build with
  `PORT_ROM_FREE=OFF` shows 53,654 bytes, by section and symbol, as an
  ELF does. Apple's own clang and ld64 (CI's) are not checked: CI has no
  ROM, and builds from the snapshot.
- **Windows** ran under wine only, not on Windows itself.
- **A library's tables**: `--objects` lists apart what isn't the build's
  objects' data; the `.wasm`'s memory has a library's 01 02 03 ... 30
  twice, which matches 36 bytes of ovl_0B_04's data (four runs of 32 to
  36 bytes, each place), and nothing is done to it. They are SDL2's,
  which the `.wasm` links in (emscripten's `libSDL2.a`; the native builds
  take the system's shared library): yuv_rgb_std.c's `clampU8.lut`
  (0x10017C10, its second half 0x80 ... 0xFF) and SDL_pixels.c's
  `lookup_0` (0x1001A6C0, 0 ... 0xFF), against the name entry's 01 ... 24,
  63 ... 82 and B3 ... D2 (0x80048FBC, 0x8004900C, 0x80049160,
  0x80049194). So `--all` on the `.wasm` without `--objects` counts
  200 bytes in 8 runs (and has since the page was first built: main
  d186c001's the same), and with `--objects BUILD/CMakeFiles` 0. The
  objects are CMakeFiles' (the post-link check's): the build directory
  also has cdata.py's probes (`gen/cdata/*.probe.o`), the game's C with
  its data, which is the ROM's.

### Resource packs

The port can take a resource pack instead of the ROM: a zip of the ROM's
assets as editable files (docs/ASSETS.md, "The pack"), which the player
makes from their own ROM and may edit, as DozerEncore's (its docs/PORT.md,
"Resource packs"). Pictures, models, stage maps, the stored tables, the
sound and the text fonts can be changed without the Python tooling, and a
texture can have a picture of a higher resolution for the OpenGL renderer.

```
port/make_pack.py baserom.us.z64             # fuse64-us-pack.zip (20 s, 12.5 MB, 3,755 files)
port/make_pack.py baserom.us.z64 --dir mypack    # the tree, unzipped
build-port/fuse64 fuse64-us-pack.zip         # or --pack FILE; its directory works too
```

A file is a pack when it starts with a zip's signature or is a directory
with a `pack.yaml`; anything else is taken as a ROM, as before. The ROM
finder ("Packages", `host/romfind.c`) takes a pack too, as DozerEncore's
does: picked in the file dialog (its filter has `*.zip`) or dropped on
its window (a pack's directory too), it is kept as a ROM is, and taken
when its `pack.yaml` is this build's version's, format 1 (`pack_is_ours`,
nothing built: the image is checked as a ROM's when it is loaded).
make_pack.py needs PyYAML and pypng (`.env`'s, which it runs itself again
under) and builds `build/tools/libhudson_lzss.so` if it isn't there (the
check that the archive rebuilds compresses every entry).

**The page** (`port/web/shell.html`, DozerEncore's) takes a pack by the
same file picker as the ROM (a zip by its `PK`), or from `?pack=URL`,
and keeps it in IndexedDB beside the ROM (`/save/pack.zip`). With a pack
there, Play runs it (the game needs no ROM then); with both, a box
("play the resource pack", ticked when a pack is given) says which, and
"Forget the pack" drops it.

**At startup** (`host/pack.c`, in `load_rom`, before anything reads the
ROM) the port makes the ROM's image from the pack, all in C, and then
treats it as it treats a ROM (`host_rom_ours`'s checks, the fill of the
game's data, the PI's DMAs): `host/pack_zip.c` reads the zip (stored and
deflated members, through stb_image's zlib decoder, CRCs checked),
`host/pack_yaml.c` the YAML (both DozerEncore's, as they are), the
picture and model builders are bm64image.py's and bm64model.py's `load`
and `pack` in C (an indexed PNG's indices and palette by a reader of its
own, any other PNG through stb_image), the stage map, stored table and
sound builders bm64stage.py's, bm64table.py's and bm64sound.py's (a
WAV's own VADPCM from its `bm64` chunk while its sha1 is the samples',
an edited WAV encoded again with the wave's book: `vadpcm_encode` is
bm64sound.py's `encode` in integers, the same predictor, scale and
nibbles for every frame, Python's round-half-to-even included), the
font builder bm64font.py's (the glyph sheet's CI4 indices by the same
indexed-PNG reader, its rows stored bottom up, the palettes PNG through
stb_image as pypng's `asRGBA8`, the glyphs' offset made from the palette
count, `head` and `tail` kept), S2's sequences from their MIDI files as
bm64sound.py's `midi_to_cseq` (the compact sequence from the `bm64`
chunk while its sha1 is the file's before it, an edited file's events
written as an uncompressed compact sequence, `cseq_write`, byte for
byte), T2's voice scripts from their text as its `scripts_pack`; every
LZSS entry is compressed by
Hudson's encoder (`host/pack_lzss.c` compiles tools/src/hudson_lzss.c
itself, the encoder `make lzss-check` checks), and the archive is laid
out as tools/assets.py's `pack_bank`. `rom/`'s pieces go where
`pack.yaml` puts them. From an unmodified ROM's pack the image is the ROM
byte for byte (its sha1 against `pack.yaml`'s; `-v` says so,
`PORT_PACK_DUMP=FILE` writes it). It takes about 1 s from the zip
natively (x86-64, us), most of it the YAML of the 652 models and the
sound's WAVs (6.7 MB of samples, inflated and sha1'd).

**Edits** need no special path: Hudson's compression is lossless and the
encoder exact, so an edited picture or model is packed and compressed like
the others, and the game inflates the edited entry where the archive's
table now says it is (the tables and the sound are stored, as in the ROM;
an edited wave is encoded to VADPCM at startup, about 0.25 µs a sample natively). An edited picture can change size (the "64"
container's records are made from it), an edited model's blocks can grow
(the labels are resolved after the layout); the archive must fit its slot
(an error says by how much it doesn't). The port says which entries
aren't the ROM's (by `pack.yaml`'s CRCs) and that the image isn't the
ROM's. The game's state doesn't depend on what a picture looks like, so a
painted texture changes the pictures and nothing else (checked below).

**Higher resolutions** (`NAME.hd.png` beside a picture's or a texture's
PNG, any PNG k = 2 to 16 times as wide and high; the enhancement,
`--no-hd-textures` turns it off, as `--no-enhancements` does). The game
never sees it: its texels are the PNG's, as above. The pack keeps each
hd picture with a hash of the texture's texels as the RDP decodes them
(gfx_texel's RGBA: a CI texture through its PNG's palette as RGBA16),
and gl-fast, scaled only (the exact `gl`, soft and gl-fast at 1x never
use it), looks a newly decoded tile up by its texels (`tile_texture`:
the tile's texels are the texture's, or a clamped tile's with one more
each way): found, the unit gets the hd picture and `u_st[S_HD]` its k.
`sample_tile` then takes the tile's coordinate (a texel and its five
fraction bits, after the tile's clamp) to the hd picture's
(`texel * k + (fraction * k >> 5)`, the rest of the fraction the
filter's), wraps and mirrors each hd texel by the tile's own texel under
it (`hd_wrap`: the k under a mirrored texel mirrored with it), and
filters between hd texels as the tile's filter does (the three-point
filter too). A tile that holds part of a texture (a background loaded in
strips) keeps the N64's texels.
Checked by eye: a pack with every one of us's 2,467 PNGs at 4x with a
dark line along each texel's top and left (`--renderer gl-fast --scale 4`,
menus.txt to the first stage): the grass, walls, pots, fences and the
HUD's digits drawn with the lines, aligned with the texels, nothing
garbled (every picture from retrace 900 on differs); with
`--no-hd-textures` every picture is the ROM's gl-fast's, and the exact
`--renderer gl` from that pack gives the ROM's pictures (to retrace 1500).

**Checked:**

- make_pack.py on us's, eu's and jp's ROMs; from each pack the image is
  the ROM byte for byte (pack.c's builder, linked alone with the eu and
  jp builds' version, and the eu and jp port builds' own, x86-64:
  `PORT_PACK_DUMP` against the ROM).
- Edits that move things (model 830 one vertex longer and another
  changed, picture 37 cropped to 150x18, a texture of 830 with other
  texels and colours): pack.c's archive is tools/assets.py's
  `build_bank`'s of the same files, byte for byte.
- `port/tools/pack_check.py PACK [--rom ROM]` (pack.c and
  `port/tools/pack_build.c` compiled alone for the pack's version, no
  port build needed), on us's, eu's and jp's packs: the image is the
  ROM's, and from a copy with picture 37's palette painted, stage map 544
  three cells changed to a new legend character and its first layer a
  block row longer, map 307 a cell, table 221 two fields, 220 an item and
  an empty `mode1` more and a row changed, 267 a record less and a
  position, S2's smallest looped wave a sine, T2's smallest wave a longer
  sine, a looped one re-encoded from its own samples (no `bm64` chunk)
  and another made `raw16` and half as long, all 47 of S2's sequences'
  MIDI files without their `bm64` chunk (each written from its events)
  and one of them transposed, T2's scripts' text an instruction longer
  at script 1 (every script after it moves) and a volume changed, the archive is
  `build_bank`'s byte for byte, every edited entry changed and no other.
  And every one of us's 345 waves (3.3 million samples) re-encoded from
  their samples: pack.c's 032 and 033 are bm64sound.py's (1.7 s against
  49 s).
- `test.py run BUILD --pack us.zip` (x86-64, us, eu and jp): legal, menus
  and battle give the ROM's references in every hash (the pictures, the
  sound, the save, the gameplay digest).
- `test.py pack BUILD --pack <v>.zip` (x86-64, us, eu and jp): the same, then from a copy with
  two palettes painted magenta (`PACK_EDIT`: the title's PUSH START banner,
  entry 37, and a texture of model 830, which the menus draw), whose
  sound, save and gameplay digest must be the references' and whose
  pictures must not, then from a copy with S2's wave 2 (instrument 2,
  program 0, which the menus' music plays) a sine (`PACK_SOUND_EDIT`, a
  plain WAV the port encodes), whose pictures, save and digest must be
  the references' and whose sound must not.
- `--wav` from a pack's directory (x86-64, us, menus.txt, 3,000
  retraces): with every sequence's MIDI file without its `bm64` chunk
  (written from its events by pack.c) the sound is the ROM's sample for
  sample; with sequence 1's MIDI (the menus' music) transposed, or the
  first 100 voice scripts a `pitch_add` longer, it differs (docs/ASSETS.md,
  "Sequences as MIDI" and "The voice scripts as text").
- The `.wasm` under node (emscripten, `-sNODERAWFS`): the image from
  the zip the ROM's (1.06 s), `test.py run --pack` legal the reference.
- The page (`port/tools/web_pack.mts BUILD_DIR PACK ROM`, headless
  Chromium through playwright-core, eu's page and pack): `?pack=` fetched
  and kept, Play runs it (`-v`: the image the ROM's); the page again with
  nothing in the address still has it and runs it; forgotten, then picked
  in the file picker, it runs; with `?rom=` beside it the box unticked
  runs the ROM, ticked the pack.
- The ROM finder (jp, SDL's offscreen video, a scripted zenity, a data
  directory of its own): eu's pack picked is refused and the dialog asks
  again, jp's is taken, run (the image the ROM's) and kept, the next run
  taking it with no dialog; a pack's directory picked is taken too.
- `rom_free_check.py --max 0` (the x86-64 executable with `--assets`
  too, the `.wasm` with `--objects`): none of the ROM's bytes (the pack
  code holds the formats' layouts only).

### Memory

The fixed-address names (`undefined_syms_auto.txt`: the work area from
0x80063000, the framebuffers, the archive's buffers, the audio heap, the
sbrk arena at 0x80300000) are each a global of its own, of its declared
size ("The default layout"); with `-DPORT_LAYOUT=n64` they are aliases into one 8 MiB buffer
laid out as RDRAM (`port_rdram`), as they were until 2026-11-27.
`port_addr()` (port/src/memory.c) turns what the game hands the hardware
(a KSEG0/1 address, a physical one, a segment address, a host pointer)
into a host pointer. Where pointers are 4 bytes the game's structures have
their N64 layout (`tools/host_check.py layout`); where they are 8 each
name that holds pointers takes its host type's size and the names after
it move up ("Where pointers are 8 bytes").

#### The host's blocks the game keeps

What the port allocates and the game keeps a pointer to is never the
host's heap, whose addresses depend on everything else the host
allocated before (the renderer, the GL driver, from its own threads as
well), so that the game's memory (RDRAM, the save state) is the same
whatever the renderer and however the host's heap went:

- **The threads' stacks** (runtime.c, `host_thread_stack`): 16 of 1 MiB,
  a static array (the game's message queues and display lists in locals).
- **530C0's tasks' coroutines and stacks** (coro.c): 128 of 256 KiB,
  static, taken in order and a killed task's used again; the NMI takes
  them from the first again, as at power-on. A task's buffer keeps its
  stack pointer.
- **port_alloc** (port/src/memory.c; 80580.c's sounds laid out as the host
  has them): a 1 MiB arena in the image, first fit in address order, the
  blocks' records apart from it and 16 bytes after each block; the NMI
  empties it. With ASan (`PORT_SANITIZE=address`, which defines
  `PORT_ASAN`) everything in it but the blocks' bytes is poisoned, so an
  overrun or a use after `port_free` is reported as the host's calloc's
  would be; `-v -v` logs its high-water mark.

All three are bss: only the pages used cost memory. Their addresses are
the image's, as the game's variables are (the same each run without
address randomization: `setarch -R`, as gl_cmp.py runs). The game's own
heap is gmalloc's arena, the sbrk arena's `D_80300000` (with `PORT_HOST_MALLOC`, a
checking build, the host's, which isn't deterministic). What else the
port allocates (the overlays' and the reset's copies, the renderers'
buffers, the input script, the digest's) the game never sees.

### The default layout

DozerEncore's default build is an ordinary C program, its fixed buffers
arrays of their own. Until 2026-11-27 Fuse64's kept the N64's RDRAM: the
fixed-address names as aliases into the 8 MiB `port_rdram` at their RDRAM
offsets, and each asm data file one packed struct with its labels inside;
only the scattered check build ("The scattered layout") made them objects
of their own. That is now `-DPORT_LAYOUT=n64` (`PORT_LAYOUT_N64`), and the
default (`PORT_LAYOUT=objects`) has no `port_rdram`.

**What needed the N64's RDRAM** (the inventory, us, 2026-11-27, before the
change):

| what | where | how it used RDRAM |
|---|---|---|
| the fixed-address names (313 in `undefined_syms_auto.txt`) | gen_regions.py, `regions.c` | aliases into `port_rdram`: the work area 0x80063000-0x800BEA60 (cleared as one range: `port_clear_work_area`), the framebuffers (`D_80100000`, 0x4B000), the depth buffer (`D_200000`, physical), the archive's buffers, the audio heap, the sbrk arena (`D_80300000`, gmalloc's heap) |
| the asm data (main_code's data still asm, boot_code's VI modes) | asm2c.py, `asm_data.c` | one packed struct per file, the labels aliases at their N64 offsets; the ROM's fill (`port_asmfill`) by the struct's offsets |
| numbers the game hands the hardware | memory.c `port_addr` | a physical, KSEG0 or KSEG1 address as `port_rdram` + offset |
| N64 addresses of names | memory.c `port_n64_address`, `port_n64_host` | `port_rdram`'s offset: 9CAB0.c's stack byte, the VI's origin (ultra.c), the VI's fetch (vi.c, gfx_gl.c) |
| the RDP's hidden bits | gfx_soft.c | an array over `port_rdram`, by offset; the z image only inside `port_rdram` |
| the OpenGL renderer's images | gfx_gl.c | a color or z image is the GPU's only inside `port_rdram`; the VI's halfwords |
| the VI | vi.c | the fetch from `port_rdram` + offset, the GPU sync of a range of it |
| the soft reset | reset.c | `port_rdram` below 0x80100400 zeroed (what IPL3 writes) |
| the RSP's DRAM addresses | asp_lle.c, aspmain.c | an address in `port_rdram` is its offset (RESAMPLE's state in DMEM, the DMAs), cxd4's reference image a copy of it |
| the dumps and references | digest.c (`PORT_DIGEST_DUMP`, rdram_cmp.py), main.c (`PORT_DUMP_RDRAM`, gl_cmp.py), gfx.c (`PORT_GFX_REF`, `PORT_DUMP_DL`, `PORT_GFX_CENSUS`), vi.c (`PORT_VI_REF`), fbwatch.c, widthcheck.c | `port_rdram` written as it is, a pointer named by its offset in it |

Not on the list: the digest (it reads the game's names; its pools'
layouts are decls.py's types, not addresses), rooms.py (the digest
against the emulator's), the segment table and the display lists (host
pointers), the boot's DMAs and the overlays (linked in, an overlay slot of
its own: "Overlays"), save states (the port has none; the EEPROM is a
file). The scattered layout already ran without `port_rdram`: everything
on the list had a second path for it (`PORT_SCATTER_LAYOUT`).

**The design.** Nothing of the game's memory is RDRAM-shaped any more; what
keeps N64 offsets is a numbering, used where something outside the game
names memory by number (the RSP and the RDP of the references, the audio
microcode's DRAM, the dumps):

- Each fixed-address name the C declares, and that isn't inside another
  (a typed name's members and elements, or inside the one before by that
  one's declared size), is a global of its own (gen_regions.py), defined
  once in `regions.c` under its own name and declared by the game's C
  with its type, so that the compiler sees an ordinary global
  (2026-11-28, below). Its size is its declared size (decls.py's, which
  the build makes where pointers are 4 bytes too: `--sizes`; gen_regions'
  TYPES where the declarations disagree), or where no declaration has one
  or one is `T x[]` its room up to the next such name (the scattered
  layout's rule), SIZES's (the exception vectors, the depth buffer), the
  sbrk arena `PORT_SBRK_SIZE`. A name the C doesn't declare (the asm
  data's words or nothing name it) is an alias inside the one before, and
  an end (`D_800A8570`, `&D_800A7F30[100]`; `D_800BEA60`, the work area's)
  an alias one past the end of the one before. 109 objects (us; on x86-64
  one of them, `D_8014C8D0`, grown past what follows it, outside the
  image).
- Each asm data label is a struct of its own, `port_o_LABEL`, from its
  place in its file's struct to the next one's (asm2c.py: the N64's
  room, as the fixed-address names had until 2026-11-28; 325 in us then); the fill writes into it (`port_asmfill`'s runs split
  at the labels, the same bytes in the same order, so the checksum and the
  snapshot are unchanged).
- One table of the objects (`port_region_objs`, `port_asm_objs`: place,
  size, N64 address, offset in the N64 layout's `port_rdram`) is the map
  (memory.c, sorted indexes built at the first use): `port_obj_of`,
  `port_n64_address`, `port_n64_host`, and the **image**: `port_image_off`
  (a pointer's offset in the N64 layout's RDRAM), `port_image_host`,
  `port_image_room`, `port_image_each`, `port_image_copy` (the 8 MiB as
  the N64 layout had them, zeros where no object is) and
  `port_image_zero`. In the N64 layout these are `port_rdram` itself; the
  scattered layout's gen_scatter.py writes the same table for its arena,
  so the host has one path for both.
- The list's users take the image: the hidden bits are indexed by image
  offset, the z and color images are the GPU's when they lie in one
  object, the VI fetches by N64 address and syncs each object's part of
  its range, the reset zeroes each object's part below 0x80100400, the
  RSP's DRAM address is the image offset, the dumps and the references
  write `port_image_copy`'s image and name pointers by image offset. So
  every file they write is the same file as before.
- `port_addr` of a number resolves it through the table; a number no
  object has reads a page of zeroes (logged once per address with `-v`:
  `port_addr: the N64's address ... is in no fixed-address name`). The
  native builds reach none; the WebAssembly build reaches 0x80010000
  once, before the first frame (412F0.c's `func_80227678` makes 0x10000
  a segment base), which the N64 layout read as RDRAM's zeroes too.

**Checked** (us, 2026-11-27): the N64 layout's build
(`-DPORT_LAYOUT=n64`, x86-64) writes the same RDRAM dumps as the
commit before, byte for byte (`PORT_DUMP_RDRAM` at retraces 300,
1500 and 2999 of menus), and the default build the same but the host
pointers the game keeps (8-byte words of the image's 0x5555... and
the host heap's). test.py's seven scenarios give the references
on i386 and x86-64. `rooms.py census` (286 targets, i386) against
the commit before's: the same result lines and the same digests,
file for file. jp's 4908M (`test.py tas`, i386, the soft reset's
`port_image_zero` with it): part 0's 317 and part 1's 73,577 frames
the same as the emulator's, the digest's hashes and the save the
reference's. `snapshot.py --check` (linux-x86_64, windows-x86_64,
wasm32): the same binaries, the snapshot unchanged, `rom_free_check.py`
0 in each; the Windows build's `legal` under wine and the WebAssembly
build's under node give the references. The scattered check build
(seed 1) gives the references for `legal`, `menus` and `battle` with an
empty `PORT_SCATTER_OUT` (it was configured with `-DPORT_ROM_FREE=OFF`:
its post-link check finds 72 bytes in its shuffled `.rodata`, a table
that happens to sit next to strings as in the ROM). (One thing went wrong on the way: the table's
index was first allocated with the game's malloc, pc_names.h's, which
moved every block of gmalloc's heap by three 4 KB blocks; the dumps
showed it, the scenarios' hashes didn't. It is the host's malloc now.)

**Ordinary globals, declared sizes** (us, 2026-11-28). Until then each
fixed-address name was a byte array `port_o_NAME` from its place to the
next declared name's, padded so that it kept its N64 offset modulo 16
(4 KB), the name an alias at that offset, and the game's C reached every
name through gen_inner.py's pointer. Now each object is the name itself,
a global `regions.c` defines once (`uint8_t NAME[size]`, 16-aligned, 4 KB
for 4 KB or more) and the game's C declares with its type, used directly:
gen_inner.py's macros are left for the names inside another object (110
fewer: 146 in us, i386), the asm data's labels and the other layouts.
The definition was bytes then ("Their C types", below): most of the types are a `.c`
file's own (530C0.c's `UnkStruct_802AB200`, 87190.c's
`UnkStruct_800A7F30`), which no
other unit can name; what the type gives a definition, its size and
alignment, decls.py gives, and the compiler of each unit sees its own
declaration. And each object is its declared size: on i386 27 had more
room (`D_80090440`'s 2,000 bytes had 0x87D8, `D_800A7F30`'s 1,600 0x6C8C,
`D_801E56C0`'s yield buffer 0x1A940 for 0x10000, `D_8014B8A8` 0x1028 for
0x400, 5E3F0.c's per-entry tables 0x400 for 0x3FC, a dozen words with the
next name 8 bytes on...) and five were ends, not objects (`D_800AEBBC`,
`D_800AED4C`, `D_800BD488`, the thread's stack top `D_800BEA58`, and
`D_800BEA60`, the work area's end, which had the 0x415A0 bytes up to the
framebuffers); x86-64 the same, 37 by its sizes. So an ordinary ASan
build has a redzone after each, as the scattered
check build has padding. Two things showed on the way:

- x86-64's ABI aligns a global array of 16 bytes or more to 16, and clang
  takes it for granted in the unit that only declares one: with each
  object at its N64 alignment (8 for `D_800BA8E8`, 6 entries of 4 bytes),
  func_80286F04's loop became one `movdqa` that faulted. The objects are
  16-aligned, and so no longer keep the N64's offset modulo 16 (nothing
  needed it: the image keeps the offsets).
- Nothing reads past a declared size in the runs below, as the
  scattered check had said (the scattered layout's sizes are the same
  rule's).

Checked: test.py's seven scenarios give the references on i386 and
x86-64; `rooms.py census` (286 targets, i386) against the emulator's
digests: 277 the same, and the 9 that differed before (41:29, 45:22,
46:19, 48:19, 80:17, 80:22, 116:32, 126:32, 126:33, where the N64 stops)
the same lines and the same port digests as the commit before's; an
ASan and UBSan build (x86-64, `PORT_SANITIZE=address,undefined`; its
post-link check finds gfx.c's two halves of the F3DEX name side by side
in `.rodata`, ASan's redzones zeros between them: the strings' place,
not this change)
gives the references for legal, menus, battle, warp-boss and
warp-stage with no report; gfx_ref.py's 20 screens
(i386) print the same table as the commit before's, every image and the
VI the reference's; gl_cmp.py (x86-64, legal and menus) every picture,
the digest and RDRAM with the images the same as soft's; `PORT_DUMP_RDRAM` (menus at 300, 1500, 2999, no
address randomization) the same images but the host pointers the game
keeps (each moved by one of a few distances: the objects' new places),
the hidden bits byte for byte; `-DPORT_LAYOUT=n64` gives the references
for legal and menus, and the scattered check build (seed 1, x86-64) for
legal, menus and battle with an empty `PORT_SCATTER_OUT`.
`snapshot.py --check` (linux-x86_64, wasm32, windows-x86_64): the same
binaries from the snapshot, the snapshot unchanged, `rom_free_check.py`
0 in each; the Windows build's `legal` under wine and the WebAssembly
(node) build's give the references. jp (i386): `legal` and `battle` give
the references, and 4908M (`test.py tas`) part 0's 317 and part 1's
73,577 frames are the emulator's, the digest's hashes and the save the
reference's.

**Their C types** (us, 2026-11-28). The definitions were bytes; now each
fixed-address object is defined with its C type, in the file that owns it,
by the declaration that IDO's C has there: `PORT_FIXED` (include/common.h)
is `extern` for IDO and in the N64 and scattered layouts, and the
definition (16-aligned, as the byte arrays were) in the default layout, so
the ROM is the same and so are the lines. 100 of the 109 (us) are the game
C's now, e.g. 87190.c's `PORT_FIXED UnkStruct_800A7F30 D_800A7F30[100];`,
412F0.c's framebuffers `u16 D_80100000[2][320 * 240]`, 86680.c's audio
heap; each was the declaration whose type has the object's size on both
hosts (a structure's before bytes), three of them sized where the C had
`T x[]` (48600.c's `D_800A3F00[PORT_SIZE(128)]`, 5E090.c's
`D_800AED78[PORT_SIZE(10)]`, 87D80.c's `D_800B15D8[PORT_SIZE(6)]`).
gen_regions.py takes decls.py's `def` for them: `regions.c` declares them
(the table of objects, the work area's clear by their sizes) and defines
only the rest, typed where a header has the type (`DEFS`): ent.h's
`Rec926 D_8008E658[48]` and `Ent88 D_8008F438[22]`, structs.h's
`UnkStruct_800BCFE8 D_800BCFE8[4]`, 6BBE0.c's thread, its message queue and
its message (`OSThread`, `OSMesgQueue`, `OSMesg[1]`: the C declares them as
bytes, as the ones before), the depth buffer `u16 D_200000[240][320]`; and
as bytes the exception vectors' 0x400 (`D_80000000`) and the sbrk arena
(`D_80300000`, gmalloc's heap: `PORT_SBRK_SIZE`), which are bytes. A
`_Static_assert` checks each typed one's size. Three objects are smaller
than they were: `D_8008F3D8` is 4ED50.c's `Vec3f` (12 bytes; 6BBE0.c's
`u8[]` had made it its room, 16), `D_800B15D8` six rows of cells (0x4938;
its room is 0x4948), `D_800A7F28` a pointer (decls.py had no size for a
`void *`). The names inside another object (144 in us) are no symbols any
more: an alias can't name a place in another unit's object, and the
game's C, compiled, used one alone, 6BBE0.c's thread's stack top
`D_800BEA58`, which the port's `osCreateThread` doesn't take (a host
thread has its own stack: `PORT_HOST(D_800BEA58, NULL)`); 108 of them no
C declares (the original's asm named them), and the C that declares the
rest reaches each as its object's member or element (`#ifdef TARGET_PC`,
e.g. 6BBE0.c's `D_800AEF94` is `D_800AEDF0[2].unk14`). `regions.c` lists
them (`/* inner: NAME OBJECT OFFSET */`), gen_inner.py makes no pointer in
this layout, and a use of one would fail to link. The objects from 0x80100400 on
that the game's C defines are in the soft reset's sections, which the
reset puts back as at startup; the N64 keeps that memory over the NMI, so
reset.c saves them before and puts them back after (`keep_save`,
`keep_restore`).

Checked: the ROM's sha1 (us, eu, jp); test.py's legal, menus, battle,
story, warp-stage and warp-boss give the references on i386 and x86-64;
an ASan and UBSan build (x86-64) legal and battle with no report, and its
post-link check passes; `-DPORT_LAYOUT=n64` legal; menus with
`PORT_RESET=1500` gives the N64 layout's pictures retrace for retrace
(the reset at 1504); the scattered check builds (seeds 1-3) legal and
battle with an empty `PORT_SCATTER_OUT`; proto_check.py, host_check.py
(compile, layout, decls, link, zerojump) and structs.py as before.

### The scattered layout

The N64 layout (`-DPORT_LAYOUT=n64`, the default until 2026-11-27) keeps
the N64's neighbours: the fixed-address names in `port_rdram` at their
RDRAM offsets, each asm data file one struct with its labels inside, the
overlays' variables in their files' order. So a read
past an object's end, before its start, or from one name into the next
reaches what the N64 has there, and nothing shows it. The default layout
("The default layout") separates the fixed-address names, each of its
declared size since 2026-11-28 (before that, the N64's room up to the
next one the C declares), so an ordinary ASan build sees a read past
one of them; it keeps the asm data's labels' rooms and the C globals'
order. The goal, as in
DozerEncore, is a port that doesn't depend on that. The scattered builds
check it (64-bit Linux, clang and lld, off by default):

- `-DPORT_SCATTER=SEED` (`port/tools/gen_scatter.py`): every
  fixed-address name (and, while main_code's data was asm, every asm data
  label) is an object of its own in `port_scatter_arena`, in an order the seed shuffles. Before each object
  goes padding of 16 to 2048 bytes, plus the size of the object before it
  up to 16 KB, so an index the N64 had room for lands in padding. Each
  object keeps its offset modulo 16 (4 KB for objects of 4 KB or more).
  - An object's size is its declared size (decls.py's types). Where no
    declaration gives one, it runs to the next name the C uses. Where the
    C declares `T x[]`, `PORT_SIZE(n)` gives the size the code shows
    (5E3F0.c's per-entry tables are `[PORT_SIZE(5)]`, D_800AEDF0's five
    entries). Names that only mark an end (a table's or a stack's
    top, m2c's base of entry -1) get no room (gen_regions.py's and
    asm2c.py's `ENDS`). Every object has a size: the last,
    80420.c's first 0x24 bytes of bss (`D_802AD0E0`), which no
    instruction of any module reaches and which are 0 in the emulator's
    RDRAM, is its room (asm2c.py's `SIZES`).
  - A name inside an object (a member's or an element's own name, a
    label inside a typed table) stays an alias inside it.
  - At startup a constructor fills the padding, and all of `port_rdram`
    (which nothing should reach any more), with 0xA5. (While there was asm
    data, each `.data` label's bytes were copied from its file's struct
    after the ROM's fill: `port_scatter_copy`, gone with the asm data.)
  - The C globals (the game's, the overlays', the host's) are shuffled
    by lld (`-fdata-sections`, `--shuffle-sections` with the same seed;
    an overlay's variables within its own section). Each overlay `.bss`
    name is a variable of its own but for 19 groups of two or three that
    the code reaches one from another ("Checks and debugging aids").
  - The work area 40040.c clears from one name to another is cleared
    object by object (`port_clear_work_area()`, generated in either
    layout).
- `-DPORT_SCATTER_CHECK=ON` (with a seed; `port/host/scatter_check.c`)
  compiles everything but that file with AddressSanitizer's
  instrumentation as calls and without its runtime. The file supplies the
  calls: a bit map over the image, the padding, `port_rdram` and each
  global's redzone marked bad. Each access there is reported once per
  place and object reached (`scatter: R|W n at ... (past NAME [size] by d;
  before NAME by e) pc ...`), to `$PORT_SCATTER_OUT` or stderr, and the
  run goes on. (ASan's own runtime stops after 25 distinct places, even
  with `halt_on_error=0`.)
- `port/tools/scatter_list.py --run LABEL BUILD REPORT...` makes the list
  from the runs' reports. It symbolizes each place, groups the reports by
  place and object, and gives how far each reaches and what the N64 has
  there (the ROM build's symbols). It also gives the static report
  (`gen/scatter_report.txt`): the names the N64 has inside other objects
  that the compiled C still uses, and the objects of unknown size.

The runs (2026-11-15) were test.py's seven scenarios and the 77 stage
runs ("Every stage"), on check builds of us with seeds 1, 2 and 3, and
of eu and jp with seed 1; then the seven scenarios on eu and jp with
seeds 2 and 3, and us with seed 1 again (scenarios and stages) once 59 of
the 77 names below had a size. With the fixes below, nothing is reported. The
hashes are those of the default build in every run: the scenarios'
references, and the earlier x86-64 runs' for every stage. The plain
scattered builds (seeds 1-3, no check) give the references too. On this
machine a check build is about 6 times slower than a plain one, and
all 77 stages take about an hour with 16 at a time.

What the runs found, each fixed under `TARGET_PC` (the ROM is the same):

- **Names inside other variables** (27 used by the C: the players'
  fields, `D_800BCFE8[i]`'s pointers, the entity list's head, three asm
  structs' words): each is now its variable's field or element, e.g.
  54E40.c's `D_800AEE14` is `PLAYERS[0].unk24` and 93850.c's `D_800BB4A8`
  is `D_800BB4A0[0].unk8`. None is left.
- **Arrays declared as one element**: 54E40.c's `D_800BE818`
  (`(&D_800BE818)[i]`, the loops going to 5; the N64 names [3]
  `D_800BE824`) is `[5]`, and `D_802AC858` (one per player, asm bss) is
  `[4]`.
- **Entry -1**: below the floor func_8026DCAC gives layer -1, and
  func_8026DC74 reads `D_800B15D8[-1].unk10` (5E3F0.c's func_8024E088;
  in warp-stage, warp-boss, warp-battle). On the N64 that byte is the
  high byte of `D_800B05D8[0xF7]`, and the port now reads that.
- **A layer's cells**: 87D80.c's layers have as many cells as the stage
  gives (`unk4 * unk8`), more than the 23 the record has room for. On the
  N64 they go on into the next layer, all inside `D_800B15D8`. They are
  reached through the layer's address (`CELL(n, i)`), so no index goes
  past `[23]` (UBSan's report).
- **A walk to the next name**: 426E0.c's func_8022A850 clears the object
  pool until `D_800A3F00`, 48600.c's table and the next name on the N64.
  With seeds 2 and 3 that cleared everything placed between the two, and
  seed 3 crashed at boot. It now stops after the pool's 0xA0 objects.
  (Seed 1 put `D_800A3F00` first, so the loop ran once, and the check
  had nothing to see: hence more than one seed.)
- **Through NULL**: 412F0.c's func_80227678 before the first frame gives
  the N64's number (`0x10000 + n * 0x5000`, unused) without arithmetic on
  NULL.
- **The boot loads**: segment 3 and the segments' code are linked in, so
  their DMAs no longer copy to the N64's addresses (`osPiStartDma` to
  NULL takes its time and copies nothing). The overlays are inflated
  into a slot of their own (40FB0.c), and the work area is cleared as
  above. The depth buffer `D_200000` is a buffer, not a number
  (gen_regions.py's PHYS). The save image `D_80063000` has its type (AD5B0.h), and
  its header's second word is `&D_80063000.unk4` (AD5B0.c). The scrolls'
  walk ends at `&D_80098C68[6]`, not at the next name (426E0.c).
- **Past a host-malloc block**: with `PORT_HOST_MALLOC`, a block is
  the size gmalloc gives it: a power-of-two fragment up to 2 KB, whole
  4 KB blocks above. The rest is zero, where the N64 has whatever the heap
  held, and ASan sees an overflow only past what the N64 block has. With
  `PORT_HOST_MALLOC_EXACT=1` a block is the size asked, so that ASan also
  reports a read past the request, which gmalloc's rounding hides. That
  found one: **the TLUT past the picture**. A picture ends with its
  palette, and the TLUT load reads 16 entries for a CI4 picture and 256
  for a CI8 whatever the palette's count: 94 of us's and eu's pictures
  (88 of jp's) read up to 0x1FE bytes past their file, into the rest of
  the block and the next. In gmalloc's arena the asset cache's block
  (87190.c) is the N64's size, at the N64's address, and the bytes past
  it are the heap's own, as on the N64 (0x368's are the emulator's
  `0F0F 0F0F 0F00 0000`, eu checked; the only other bytes that differ
  are gmalloc's links in the free fragments after it, host pointers,
  which no texel reads). A longer block there used the arena up sooner:
  jp's 116:28 and 126:30 with random input ran out of it, 24 KB short,
  where the N64 didn't ("Every room"). With the host's malloc the
  block is `PORT_ASSET_PAD` (0x200) bytes longer, and `port_asset_tail`
  (port/src/native.c) gives them the N64's bytes: zeros (the legal
  screen's picture is the heap's first file, zeros after it in the
  emulator), and for 0x368, the title's TM (19x11 CI4, 5 colours, the one
  picture whose texels use entries past its count: 7 and 8), the LZSS
  window of the file decoded just before it, 0x367, whose freed page its
  256-byte fragment reuses on the N64 (`0F0F 0F0F 0F00 0000` in the
  emulator, us and eu, both times the title loads it; AD3D0.c keeps a
  copy). test.py's seven scenarios under it, us, eu and jp: no report.
  (87190.c and AD3D0.c are the game's C, `game_c`, which CMake gives
  `PORT_HOST_MALLOC` too: without it the pad is gone there, and
  `PORT_HOST_MALLOC_EXACT=1` reports the legal screen's 38450 bytes
  again; us's legal checked both ways, 2026-11-27.)

The 2026-11-21 runs: us, eu and jp, ASan and UBSan (x86-64, the arena)
and the check build (seed 1), each with test.py's seven scenarios, the
78 stage runs (the 77 and 75:18) and the monkey's 238 (seeds 1, 2 and 3,
`--extra`), and jp's TAS under ASan. With the fixes below, every run goes
to the end with no report, and the scenarios and the TAS give the
references. They found:

- **The images in the arena**: the RDP's hidden bits (coverage, dz) and
  the depth buffer were only kept inside `port_rdram`, and the VI read
  its image there; the color images are in the arena now (every frame
  differed from retrace 23). gfx_soft.c keeps the arena's hidden bits too, and
  the VI reads through `port_n64_host` (the object at an N64 address).
- **80580.c's ALCSeqMarker** (`D_802AD250`): asm2c.py gave it the N64's
  0xF0 bytes, where pointers are 8 the host's is 0x170, and
  `alCSeqGetLoc` wrote the rest over `D_802AD340`. It has the host's type
  (decls.py now resolves the SDK's unnamed records' typedefs).
- **F3DEX's data head** (412F0.c's `D_802A4840`): us's 0x7C0 in every
  version; eu's is 0x7D0 and jp's 0x800, which each reads in full. (Now
  one object of 0x800 bytes in every version, src/ucode/gspF3DEX_NoN_fifo.s:
  the page boundary main_code_persist was cut at is the boot thread's
  load, not an object's end, and 412F0.c's copy of the two parts went.)
- **aspmain.c's envmixer**: the step to the target overflowed `s32`
  (UBSan); it wraps as the RSP's 32-bit arithmetic.
- **Sizes**: of the 17 unsized names, 16 have one or are end markers (the
  two threads, the heap's 1 MB, the exception vectors' 0x400 bytes,
  libm's NaN, a 0x1D string). 5E3F0.c's entry -1 (`D_800AEBBC`, m2c's
  base) read the N64's word 0x800AED3C, which nothing names and which
  is 0: the port gives 0.

The 2026-11-22 runs (after the overlays' .bss split, PORT_ASSET_PAD and
`D_802AD0E0`'s size), cut short when the machine was needed; nothing
they ran reported anything, and nothing needed a fix:

| build | test.py's 7 | 78 stage runs | monkey (of 238) |
|---|---|---|---|
| us, i386, ASan and UBSan | 7 | 78 | 238 |
| eu, i386, ASan and UBSan | 7 | 78 | 79 |
| us, check build, seed 1 | 7 | 78 | 109 |
| us, check build, seed 2 | 7 | 78 | 163 |
| us, check build, seed 3 | 7 | 78 | 99 |
| eu, check build, seeds 2 and 3 | 7 | 78 | 96 each |

The attract run (30000 retraces) went past `stages.py`'s 7200 s in each
check build under the machine's load (about 25000 retraces, no report);
the others ran to the end. jp after the split (the check build and i386
ASan) and eu's seed 1 didn't run. i386 against x86-64
(`stages.py cmp`): the same hashes, every retrace, in the stage runs the
x86-64 build finished (us 24 whole and 13 in part, eu 10 and 6).

The 2026-12-10 runs (on 60d45925, `--renderer hle-sw`, x86-64 check
builds and i386 ASan and UBSan with the arena, `PORT_GL=OFF`) took up
what those left. Every run went to its end with no report and no
scatter line, and nothing needed a fix:

| build | test.py's 7 | 78 stage runs | monkey (of 238) |
|---|---|---|---|
| jp, check build, seed 1 | 7 | 78 | |
| jp, i386, ASan and UBSan | 7 | | 238 |
| us, check build, seed 1 | | | attract, and 43 of the 129 past the first 109 |
| us, check build, seed 2 | | | attract, and 25 of the 75 past the first 163 |
| us, check build, seed 3 | | | attract, and 47 of the 139 past the first 99 |
| eu, i386, ASan and UBSan | | | 80 of the 159 past the first 79 |

The scenarios gave the references. "Past the first N" is stages.py's
order for the 78 targets, seeds 1-3 and `--extra` (the attract run, the
menus' three, then each target's three seeds; the earlier sweep ran
them in that order), and a sample is every second (eu) or third (us)
run of it, to keep each set within about two hours
(`scratch/sweep-20261210/slice.py` in the main checkout, not committed). The
attract run, given `--timeout 14400`, took about 95 minutes in each
check build beside about 35 other runs, all 30000 retraces, with the
same hashes in the three seeds. Left: the rest of those samples (us
seed 1 86 runs, seed 2 50, seed 3 92; eu i386 79), eu's check build
seed 1, and eu's seeds 2 and 3 past their 96.

**Every room** (us, 2026-11-27, check build seed 1): `rooms.py run` gives
the port `PORT_SCATTER_OUT` (`OUT/<tag>.scat`), so the check build
replays the census's 286 entries, the extras and the room monkey's 248
(the emulator's digests reused; on x86-64 the digest's pools differ from
the emulator's by layout, "What's left", so only the reports and where
each run stops count). A check build plays a census entry in about ten
seconds; all 286 took ten minutes at six to eight at a time. They found
three things, each fixed under `TARGET_PC`:

- **A cell past the layers** (58:19, Blue Resort): the room's script
  fills a box on layer 6 of a map with six (func_8026DA2C, func_8026D620:
  W 2, 708 and 1194 bytes past `D_800B15D8`'s 0x4948). On the N64 the
  cells land in what follows, 99F40.c's `D_800B5F20` (its blocks of
  cells); 87D80.c's `port_cell_past` writes the same field there by its
  N64 offset (a word's halves big-endian; the block's pointer at 0x4 is
  left alone). 58:19 on i386 is the same as the emulator, as before.
- **The heap where pointers are 8 bytes**: 116:28 and 126:30 (the
  credits' shots) crashed in the check build and in the plain x86-64
  build alike, where i386 goes as far as the N64: malloc gave NULL for the
  credits' last picture (AFBF0.c's func_802957C0, 0x25818 bytes), and so
  did 28:16's credits (frame 38,244). gmalloc's table is 24 KB there, not
  12, and every block that holds a pointer is longer: at that request
  the sbrk arena's top was 0xDD000, i386's 0xD0000. 40300.c's arena is
  `PORT_SBRK_SIZE`, 2 MiB where pointers are 8 bytes; all three then go
  as far as the N64.
- **ovl_0A_04's six objects** (28:16, into the attract after the
  credits; ovl_0A_04 had never run): func_ovl0A_04_80043B68 writes six
  pointers to `D_ovl0A_04_80046708`, the overlay's last `.bss` name,
  declared `[2]`; nothing reads them. On the N64 the last four go past
  the overlay's `.bss` into its slot; the port's went over the next
  variable (ovl_0A_05's `D_ovl0A_05_80049968`). It is `[6]` under
  `TARGET_PC`.

With them the census, the extras and the monkey's 248 report nothing,
and each run stops where it did on i386 (the crashes of "Where both
stop" lose the digest's buffered lines, so they stop earlier in the
digest), but for one warp artefact: **155:16** (the ending's room,
whose file is in another bank) stops at the load on the N64 and on
i386, and in the check build plays on to the end over a map read
through NULL, ovl_16_01 driving 87D80.c's loader (func_8026FC08,
func_8026D7D8, func_8026DC74) far past `D_800B15D8` and into most of the
work area (325 places). It is the warp's, not the game's.

Then (us, 2026-11-27, check builds of seeds 1, 2 and 3): `extra` and
`ovl` on each seed, and the census on seeds 2 and 3 (the emulator's
digests reused). One finding, fixed under `TARGET_PC`:

- **Entry -1's object** (20:16, ovl_09_01's empty room, seed 1): its
  handler calls func_802512C0 with no entry current (D_802AC894 -1), so
  5E3F0.c's func_802511EC reads `D_800AEDF0[-1].unk28` (R 8, 192 bytes
  before `D_800AEDF0`), the N64's word 0x800AED50 in the bytes after
  `D_800A7F30[100]` that nothing names: 0, on i386 too. The padding's
  0xA5 made it an object and the run crashed at frame 1033.
  func_802443F4 gives 0 for entry -1, and func_802511EC leaves out its
  write of the position to entry -1's unk0-unk8 (unnamed words; only
  func_802512F8 reads entry -1's, through the NULL object). 20:16 is the
  same as the emulator to frame 5,714 on i386 and in the check build.

With it the three seeds' `extra` and `ovl` and the census on seeds 2
and 3 report nothing but 155:16 (on seeds 2 and 3 it stops at the load
with the N64, frame 1,033; its reports are the same loader's), and each
run stops where it does on i386: the 36 census entries that aren't the
same to their end are the 23 credits' shots and the 13 where both stop.

Then (us, 2026-11-28, after "Their C types", check builds of seeds 2
and 3): the room monkey (`monkey`, 286 targets, the emulator's digests
reused): 277 the same as the emulator and the 9 where the N64 stops
first (41:29 45:22 46:19 48:19 80:17 80:22 116:32 126:32 126:33, as on
the default layout) on both seeds. One finding, fixed under
`TARGET_PC`:

- **The layers' tail** (40:18@m1, Red Mountain, seed 2): `D_800B15D8` is
  six layers now (0x4938 bytes; it had been its room, 0x4948, up to
  `D_800B5F20`), and a slot of a cell past the last layer's lands in the
  16 bytes after them, which no variable has on the N64 (W 2 and R 2 at
  +0, R 2 at +4: func_8026D620 writes one, func_8026D7D8 reads it back).
  87D80.c's `port_cell_slot` gives those slots a place of their own,
  `port_layers_tail` (0 at boot, as the N64's work area), and the layers'
  own slots as before; port_cell_past's writes from 0x4948 on are as
  they were, and a read there (no stage makes one) is 0. 40:18@m1 is the
  same as the emulator, as before.

eu and jp (2026-11-28, x86-64 check builds, the census on seed 2 and the
monkey on seed 3, 286 targets each): nothing reported. eu's are 277
the same and the same 9 where the N64 stops first, jp's 278 and 8
(46:19 is the same to its end in jp).

eu and jp (2026-11-27, x86-64 check builds of seed 1, built with
`PORT_ROM_FREE=OFF` from a tree before 6ff4eeb6, the scattered copy
after the ROM's fill): the census and `extra` report nothing but
155:16. Every census entry stops where it does on i386 (eu: 250 the
same to the end, 23 credits' shots, 13 where both stop; jp: 249, 24
and the 13 with 116:18's loop), and the extras are the same as the
emulator to their ends.

### Where pointers are 8 bytes

DozerEncore's pointer pass ("Where pointers are 8 bytes" in its PORT.md),
done here the same way: every pointer the game's C keeps is a host
pointer, in a structure the host compiler lays out, and the code that
reached a field by its N64 offset reaches it by name. On Linux x86-64,
Windows x64 and aarch64 the scenarios of `test.py` give i386's digests,
sound and EEPROM (`test.py run` against the same references; `test.py
same build-port32 build-port64`; "The matrix").

- **The game's structures.** A field that holds a pointer is a pointer or
  `PORT_IP(s32)`/`PORT_UP(u32)` (include/common.h: s32 for IDO, intptr_t
  for a host), where a function's matched C keeps an integer. A file's own
  view of another's structure (a `u8 pad[n]` where the other has a
  pointer) has the pointer slots under `TARGET_PC` (`PORT_RET(u8 unk0[4];,
  void *unk0;)` on one line where a file has `#line`), or is the
  canonical type (926A0's objects are structs.h's `UnkStructA`).
  The views behind a ZeroJump stub aren't linked by a call (views.py
  doesn't see them); the stage runs ("Every stage") found: 4ED50.c's
  camera moves (UnkStruct_802363BC, links at 0x3C and 0x40) kept as
  `u32[17]` or with `s32` links in ovl_0A_05, 0D_01, 0D_03, 0D_06, 0F_02,
  10_08, 10_12, 13_01, 15_01, 15_02 (the camera task followed a garbage
  link into its `while (1) {}`); 6BBE0.c's player (UnkStruct_800BCFE8,
  pointers at 0x18, 0x1C, 0x98, 0x9C) in ovl_0D_07, 10_13, 12_05, 12_06,
  whose task id at 0xA0 they read as the u16 at 0xA2 (`PORT_HALVES`: on
  a little-endian host, i386 too, that was the id's high half, 0, and
  the boss's intro suspended task 0, the camera's, instead of the
  player's); 6BBE0.c's `PORT_FIELD` of an Ent88 (func_802703B4's) as an
  UnkStructA; 8A7A0.c's func_80273E2C adding to a bomb's unk5C (now unk58.y) as
  `p[0x2E]` of an `s16 *`; ovl_15_01's func_8022F698 list (eight object
  pointers in 32 bytes); and stubs declared without a prototype that
  pass a pointer (gen_zerojump.py makes their parameters `int`:
  ovl_10_06, 13_02, 15_01, 15_02; ovl_0B_02's `s32 (*f(s32))[4]`, which
  host_check.py read as returning an int). gen_zerojump.py's
  `zerojump_narrow.txt` lists what is left (97 in us; those looked at
  are numbers in pointer-wide parameters, sound and task ids: not all
  are read yet).
- **m2c's field accesses.** Every `M2C_FIELD(expr, type, offset)` the
  drafts had is its struct's field by name now (docs/DECOMPILING.md,
  "Types"; `tools/structs.py` counts 0), so the host lays them out like
  any other field. On the way there an access after a pointer was
  `PORT_FIELD(expr, type, offset, S, field)` (IDO's offset, S's field on
  a host; `PORT_ELEM`, `PORT_AT`), written by m2c_port.py from
  `m2c_kinds.txt`, with gen_port_types.py's `port_types.h` for the
  objects no file had a type for; those went with the last offset.
- **Declarations that aren't the definition's.** A file declares another's
  function itself, often without a prototype (IDO's C), and a call
  through such a declaration passes what it is given: a pointer to an
  `s32` parameter is cut (9CAB0.c's func_802870A8, us's battle 146:16).
  `proto_check.py` (the checks, below) compares every call with the
  definition; what it found besides: 530C0.c's func_802390F0 took the
  message queue and the message slot as `s32` (`PORT_IP` now, as its
  call of osRecvMesg's stub); ovl_0F_01 took func_8022F77C's object as an
  `s32` (only tested against 0; `PORT_IP`); the game's `void
  *malloc(u32)` (or `s32`) against gmalloc's size_t, where a 64-bit callee
  may read the register's high half, which the caller needn't have set:
  under `TARGET_PC` the game's malloc and realloc are
  `bm64_malloc32`/`bm64_realloc32` (port/src/malloc32.c, pc_names.h),
  which widen the size; and four stubs that pass a float's bits in an
  integer (80420.c's func_80265C20, ovl_0D_02's and 0D_03's tile
  position, ovl_15_02's `*(s32 *) &pos.y`), which gen_zerojump.py
  converted as numbers: past the first argument that isn't a float the
  N64 has both in `$a1`-`$a3`, so the stub passes the bits
  (`port_zj_f32`).
- **Memory.** gen_regions.py lays out the fixed-address names by their
  host types (a name with pointers takes its host size, the ones after it
  move up, never less than the N64's room to the next name), asm2c.py the
  asm data likewise (`TYPES` where the C declares bytes: the SDK's
  objects, 8A7A0's slots); a name past the work area that grows is an
  object of its own (`D_8014C8D0`'s frames). A size the C allocates by an
  N64 literal is `PORT_HOST(n, sizeof(T))` (the libaudio players), a
  stride `PORT_HOST(0xC8, sizeof(UnkStruct_800AEDF0))`, a display list's
  area as commands (412F0's areas the models' lists are built in,
  `Gfx_80225840 [0x5000 / 8]`: the host's commands are 16 bytes;
  `PORT_GFX_BYTES(n)` for one kept as bytes), the audio heap twice its size
  (`port_audio_heap`), gmalloc's sbrk arena too (40300.c's limit
  `PORT_SBRK_SIZE`, 2 MiB from 0x80300000 in `port_rdram`: with the
  N64's 1 MiB the credits' shots 116:28 and 126:30 ran out of it, where
  the N64 has room, "Every room"), an SDK object kept as bytes the host's size
  (`PORT_SIZEOF_OSIOMESG`, the OSScClient on 412F0's stack).
- **What the ROM keeps narrow.** The models' display lists stay the
  ROM's 8-byte commands (port/src/native.c, `port_narrow_dl`); the one
  place the game's C walks one (426E0's func_80229C10, the scrolls'
  vertices) walks it at 8 under `TARGET_PC`. The sounds' 16-byte records
  are copied to the host's (80580), the sequence file's offsets are ROM
  addresses (u32), the scripts' table an offset.

**The checks** (on a build without `-m32`):

- `port/tools/ptrcast_scan.py BUILD --version all`: clang's pointer and
  integer conversions, `-Wshorten-64-to-32` included, per class and file
  against `port/tools/ptrcast_allow.txt` (90 in us, each read: numbers in
  pointer fields, task arguments that are numbers, differences of
  addresses; the file's header says which);
- `port/tools/proto_check.py BUILD --version V` (a build of V: its
  ZeroJump stubs): what those conversions don't see, a call whose
  in-scope declaration isn't the definition's. From clang's AST, each
  call's arguments as they are passed (after the declaration's
  conversions, or none where it has no prototype) and the type its value
  is taken as, against the definition's parameters and value (a ZeroJump
  stub's call against its target's): a pointer to a narrower integer
  (8A7A0.c's calls of func_802870A8, us's battle 146:16), a 32-bit integer
  to a pointer or an intptr_t, an intptr_t to an `s32`, a float to an
  integer; a function converted to a function pointer type, or passed to
  where it is called as one (a parameter of that type, the `void *` ones
  in its SINKS, and the parameters passed on to those), that differs from
  its definition so; and each call through a pointer that passes one
  (what it reaches is read by hand). Against `port/tools/proto_allow.txt`
  (58, the same in us, eu and jp; each read: task arguments that are
  numbers, sizes, draw functions whose unused first parameter is an
  `s32`, calls through typed tables);
- `port/tools/views.py BUILD --check`: the views of a structure linked by
  a call have its pointer slots;
- `test.py same build-port32 build-port64` and the hashes per retrace
  (`--hash`), with the objects and the pools dumped from both under gdb,
  found the rest: a scenario that differs says where.
- What none of those see: a buffer the game sized by the N64's pointers
  that a callee fills with the host's. On Linux x86-64 such an overflow
  hit nothing that mattered; the Windows x64 build (another frame layout)
  and ASan ("Checks and debugging aids") found them. 6BBE0.c's
  func_80254DC8 gave func_8022F698 0x28 bytes on its stack for ten
  object pointers (on Windows it wrote 40 bytes of NULLs over the CPU
  players' task frames, and battle crashed at retrace 1438); 412F0.c's
  `D_802A5398` receives a message (a pointer); 85A10.c's `D_802AD698` is
  an OSScClient (two pointers); 52270.c's thread slots hold an OSThread
  (0x1C0 bytes here, 8-aligned). Each is `PORT_HOST(n, ...)`, `PORT_IP`
  or a `TARGET_PC` type. One wasn't the pointers': 54E40.c's
  func_8023FAA0 gives func_8026DCAC three ints of room, and it writes three
  floats after them (on the N64 the frame had the room). And gen_regions.py
  moves a name by a multiple of 16, so that it keeps its N64 alignment
  (4ED50.c's Vec3f at `D_8008E648` was at an odd address).

### Byte order

The data is in the host's order where the C reads it. What arrives from
the ROM is converted by type where it arrives (port/src/native.c, the
`#ifdef TARGET_PC` calls in 404C0, 87190, 80580): the asset cache's "64"
files (pictures' records, models' display lists, vertices, nodes, poses,
animations), the sound banks, sound tables, scripts and sequences. What
only the RDP or the RSP's audio reads as bytes (texels, palettes, samples,
framebuffers) stays big-endian, and the renderer reads it so. A few
values the game keeps in the N64's order on purpose are read and written
as such (the EEPROM header and default slot in AD5B0, a palette fade in
ACA00: `PORT_BE32_GET` and the like). On a big-endian host all of it is
the identity, which the qemu builds check: a difference between mips and
x86 that mipsel doesn't share is a byte-order bug on one side. Two were
found so. native.c took the word after an asset container's last record
for a record type: in a container whose type 4 record's texels follow the
table there, it swapped the first four texels on little-endian hosts (a
texture in the opening's fade). And the C's own data must have the types
the RSP reads it with: ovl_0A_01's four vertices (the opening's hologram
beam) were u32 words, so on a little-endian host x and y were swapped and
the colour's bytes reversed, and the beam was out of view; they are a
`Vtx` struct now (the same bytes for IDO), as are ovl_0A_06's and 0B_07's.
That one was found by comparing the two hosts' display lists, with the
vertices and matrices they load, for the first retrace that differed
(4306 of us's story; a temporary log in gfx.c's `run`). And a matching
fake that builds an `s64` from two words in a union (ovl_0F_03's
func_ovl0F_03_80043494) gave its caller, which keeps the low word, the
wrong one on a little-endian host: it returns the N64's value under
`TARGET_PC` (4908M, "The TAS").

### Threads and tasks

The game's libultra threads are fibers (DozerEncore's threads.c and
fiber_*.c: ucontext, a context switch of our own (fiber_ctx.c: Windows,
macOS, musl), Asyncify, or host threads one at a time) run by
libultra's priority rules on one OS thread; main.c's loop runs when no
thread can and raises what the hardware would (the VI at 60 Hz, 50 in eu;
timers; SP and DP done). 530C0's cooperative tasks
(func_80297C10/func_80297C7C, setjmp and longjmp on the N64) are
coroutines too (port/include/port_task.h, port/host/coro.c). The two
busy-waits on the audio thread call `port_spin_wait()`.

### Timing

DozerEncore's policy ("Timing", "Lag frames" in its docs/PORT.md): the
game's work takes no time and no frame lags; the port may differ only
where a player couldn't tell, and prefers smoother play to the N64's lag.
Fuse64 follows it without a change of its own:

- **Retraces.** The VI is raised at 60 Hz (50 in eu). Hudson's scheduler
  (14B0.c, `osCreateScheduler(..., numFields 1)`) gets a message every
  retrace, and the game's frame (40040.c's loop) waits for one
  (func_80237F44), so the game runs at most a frame a retrace.
- **The swap** is at the gfx task's RDP done (`osViSwapBuffer`), latched
  at the next retrace; the scheduler starts the next gfx task only once
  the frame before it shows (func_800008B0).
- **No time for the game's work.** The clock (virtual headless and with
  `--deterministic`, real otherwise) moves only in main.c's loop, from
  one retrace, PI DMA or NMI to the next. The RDP is instant; PI DMA
  takes a count tick per 8 bytes; loading main_code and the overlays
  takes none of the N64's DMA and inflate time (battle.jp.txt's 130
  retraces). The game sets no timers, and reads `osGetTime` only for
  the seed. Busy-waits are `port_spin_wait`.
- **So no lag frames**: one frame a retrace everywhere, loads included
  (4908M: the retrace minus the frame the same at each of its 80,000
  frames, 0 before the reset and 377 after). The emulator runs 0.84
  frames a retrace in the movie's menus and 0.95 in its stage and attract
  loop, and takes 132 retraces before the first frame. The game's clocks
  count frames, not retraces, so a frame does the same in both (the
  digest's `st`/`bt` by frame), only sooner on the port.
- **In real time** (a window, `--realtime`) the loop doesn't catch up
  when the host falls more than four retraces behind; then the game
  slows. Only the host's renderer does that (about 14 ms a retrace in
  battle, on a busy machine); headless and `PORT_NO_DRAW` it keeps up.
  DozerEncore's page paces virtual time within a retrace
  (`PORT_PACED`); Fuse64's uses the real clock.

### ZeroJump

The 5781 stubs (`jr $zero; li $t0, id`) are generated C functions that
call the function the id's table names, resolved when the port is built
from `tools/host_check.py`'s reading of the tables. A stub's prototype is
its target's; where the caller declares it another way (a value from a
`void` function, a pointer for an int), the stub converts, and a `void`
target whose caller uses a value gives it `port_v0`: the last value a
`PORT_V0(...)` in the game's C saved, which is what `$v0` held on the N64.
A stub is known by its label in the asm (eu's and jp's carry us's
names, `tools/vermap.py`) or, where nothing in the ROM calls it, by its
address, which in eu and jp goes through vermap as a label's does (us's
name of that stub, or `..._jp` where us has none): taken as it is, a jp
address could be us's name of another stub (jp has no 0x1208 or
0x250B-0x250D, so its ovl_0A_06 stub at 800469A0 is 0x2A07, us's
0x250D there), and the declaration of us's stub, under an `#if
!VERSION_JP` call, got jp's 0x2A07 (in jp 13 such stubs of us's
missing ids and 19 bound to another id than us's, every one only
declared there: no jp object calls them; eu had none).
boot.c has the handwritten asm's replacements (ROADMAP's list:
func_80042000, WatchLo, the long long helpers).

### Overlays

Every overlay is linked in (their names carry the bank and entry). Each
overlay file's variables go to sections of their own
(port_ovl_section.h: fuse64d_/fuse64b_ on ELF, `__DATA,f64d_`/`f64b_`
on Mach-O, `.f64od$`/`.f64ob$` parts on PE, fuse64o_ in WebAssembly), and loading an overlay
(40FB0.c's loader, port/src/overlay.c) puts them back as they were at
startup, then calls its entry. Inflating it gave that .data on the N64,
but not that .bss: the slot keeps what was there past the image, and
`port_ovl_slot`, the N64's slot (the ROM's bytes at the boot and each
NMI, every image inflated into it), gives the words a room reads before
writing ("Every room", the .bss residue).

### The reset button

F9, the page's Reset button (`host_reset_button()`),
`PORT_RESET=N,...` or the replay's reset points raise OS_EVENT_PRENMI;
the game wipes the screen for 18 frames and spins (`port_nmi_wait`), and
0.5 s of the clock later main.c's `soft_reset()` restarts the console as
an NMI does: a power-on boot, but `osResetType` 1 and `osAppNMIBuffer`'s
64 bytes kept (the game reads neither), and RDRAM not cleared except
what IPL3 and the loaders overwrite.

- **The game's variables.** Every file of the N64 side (the game's C,
  libultra, libaudio, libmalloc, port/src) puts its variables in two
  sections of their own (`port_reset_section.h`, force-included: fuse64rd
  and fuse64rb on ELF, `__DATA,f64rd` and `f64rb` on Mach-O, lld's
  `.f64rd$m` and `.f64rb$m` on PE between reset.c's markers; on wasm a
  wrapper file per source with `#pragma clang attribute`, section
  fuse64r). port/src/reset.c copies the data
  section at startup and puts it back at the reset, and zeroes the bss:
  each global as the boot found it, the overlays' (their own sections)
  too, as their loader does. Files with no variables, and the port's
  bookkeeping (overlay.c, reset.c, regions.c's tables), stay out.
- **RDRAM** below 0x80100400 (IPL3's copy of the ROM's first MiB) is
  zeroed, as the port's power-on has it; the rest is kept, and the boot
  clears main_code's and the work area's variables as on the N64.
- **The host**: the threads' fibers freed, 530C0's coroutines and their
  stacks dropped (taken from the first again), port_alloc's arena emptied, and the renderer, VI, AI and audio microcode state put
  back as at startup (`host_*_reset`); then `port_boot()` again (the
  same with `PORT_THREADS=pthread`). Where the coroutines are host
  threads (musl on ppc, mips and armhf) they can't be dropped mid-run, and the
  scattered layout has no sections, so there the run ends at the NMI as
  before.
- **Checked**: after the reset, every picture (`--vi-raw`) and the digest
  are the same as a power-on with the save the first part wrote, for
  4908M's 1,990 retraces after it; and the three movies replay in one
  run ("The TAS").

### Graphics

The port's renderer is a software F3DEX 1.x and RDP renderer that draws into
the game's own color and depth images in `port_rdram`, as the RDP would:
the game reads back what it drew (its screen captures, the fades). What
the VI makes of the color image (port/host/vi.c, "The VI" below) is
shown with SDL or hashed. It does the combiner and blender
by their formulas in one and two cycles, TMEM with its loads, the texel
formats, fill and copy modes, texture rectangles, the coverage the RDP
keeps in memory, fog and the z-buffer. Headless on one core it plays the
battle scenario's 6000 retraces in 76 s (i386, on a busy machine; the
float renderer before the microcode took 150 s there, about 140
retraces a second on an idle one; the coverage adds about a seventh).

Its parts (port/host/gfx.h has the interface between them):

| file | what |
|---|---|
| gfx.c | the graphics task: the display list's flow, the game's microcode on rsp.c (or the HLE front end), the RDP commands it sends (to gfx_rdp.c's state, or drawn by the back end); `PORT_DUMP_DL`, `PORT_GFX_REF`, the census, `PORT_HLE_CHECK` |
| gfx_hle.c | the HLE front end (`--renderer hle-sw`): the microcode's commands in C, its arithmetic exactly ("The HLE front end") |
| gfx_rdp.c | the RDP's state and its decoding, what a back end draws with: the state commands, tiles, TMEM and its loads, the texel formats, the combiner's selectors |
| gfx_soft.c | the software back end (`--renderer soft` and `hle-sw`): the RDP's rasterizer, exact (triangles, rectangles, the pixel pipeline, coverage and the hidden bits, the z-buffer) |
| gfx_gl.c | the OpenGL back end (`--renderer gl`): the same pixel pipeline in a fragment shader, exact ("The OpenGL renderer") |
| gfx_glfast.c | the OpenGL back end's approximate path (`--renderer gl-fast`): the GPU's rasterizer; at 1x each pixel's fragments kept and replayed through the exact shader's memory stage, scaled multisampled; with gfx_gl.c's images, textures and VI ("The approximate path") |
| vi.c | the VI ("The VI") |

**The RSP's side is the game's microcode.** port/host/rsp.c interprets
the RSP: its scalar unit, and its vector unit with the 48-bit
accumulators and their clamps, the carry, compare and clip flags, the
divide unit with its reciprocal and square root ROM, and the loads and
stores across a register's bytes (the arithmetic after cxd4's
interpreter, CC0; NOTICES.md). It was checked instruction by instruction
against cxd4 running the same task (the registers, vectors, accumulators
and flags before each of the first stage's 677,837 instructions, and the
2,225 RDP commands it sends). gfx.c runs F3DEX.NoN 1.21 on it, for every
command that is the RSP's arithmetic: the matrices (MTX, POPMTX and the
stack in the task's RDRAM), the vertices (VTX, MODIFYVTX: the transform
in s15.16, lighting, texture generation, fog, the viewport, the clip
flags), the triangles (TRI1, TRI2: near-plane clipping, culling, and the
setup of the RDP's edge, shade, texture and depth coefficients, 1/w by
the RSP's reciprocal), and the state they read (the geometry mode,
TEXTURE, SETOTHERMODE, MOVEWORD and MOVEMEM). Each task starts the
microcode as the N64 does (the boot loads its text and data from the
task, which initializes and stops at its display list loop); each such
command goes into its command buffer (DMEM 0x9A0) with what it loads
(0xAE0, in the N64's byte order: the game's C wrote it in the host's) and
runs from its dispatch until it is back for the next. The RDP commands
it leaves in its output buffer, or sends to its FIFO when the buffer
fills, go to the port's RDP in order. The display list's flow (DL,
ENDDL, BRANCH_Z and CULLDL, which read the microcode's vertices in
DMEM), texture rectangles and the commands the RDP takes as they are stay
in C. A display list costs the microcode's instructions (the first
stage's task about 680,000; the interpreter runs them in a few
milliseconds).

**The HLE front end.** `--renderer hle-sw` does the microcode's part in
C instead of running it (port/host/gfx_hle.c, after DozerEncore's front
end and the microcode's own code, read from its disassembly), and draws
with the same software back end: the first half of the OpenGL
renderer's plan, an HLE front end whose vertices and triangles a GPU back
end will take. It is not a float approximation but the microcode's
arithmetic, a step at a time: each vector instruction's lanes as
integers, the products through the 48-bit accumulator and its clamps
(VMUDL to VMADH, VMULF, the saturating adds with their carries, VCH and
VCL for the clip flags), the divide unit's reciprocal and inverse square
root from rsp.c's ROM (`rsp_div`), and its state in a DMEM laid out as
the microcode keeps it, from the microcode's data at each task's start:
the modes, the segments, the lights, the viewport and fog, the three
matrices, the 32 vertices' 40-byte records, the matrix stack at the
task's address. So the RDP gets the same commands, word for word, and
CULLDL and BRANCH_Z (gfx.c's, for both) read the same records. It does
MTX (load or multiply, the push, the combined matrix), POPMTX, MOVEMEM,
MOVEWORD (at the microcode's bases, whatever it writes), TEXTURE,
SETOTHERMODE_H/L (and the RDP command they send),
SET/CLEARGEOMETRYMODE, MODIFYVTX; VTX (the transform, the lights'
directions into the model's space after a matrix, as the microcode
transposes the modelview, lighting, texture generation and its linear
form, the texture scale, fog, 1/w, the viewport and the guard band's
clamp, the clip flags with the microcode's own: the second vertex of a
pair carries the first's w sign); TRI1 and TRI2 (the trivial reject,
the clipper: against w, the far plane and the guard band, in the
microcode's order, its new vertices made as it makes them, the polygon
drawn as its fan; culling; and the setup of the edges, shade, texture,
with its scale to fit the RDP's range, and depth). Not LINE3D (never
sent: "The GBI census") or LOAD_UCODE (neither front end).

`PORT_HLE_CHECK=1` (with the soft renderer) runs each command on both:
the microcode first, which draws, then the HLE from the same state, and
compares the RDP commands each sent and the state each left in DMEM (all
of the above but the output's pointers and a word of the clipper's), and
each CULLDL's decision; a difference is logged and the HLE takes the
microcode's state again; the counts are logged at the exit. With
`--renderer`, test.py, stages.py and gfx_ref.py run the build with
another renderer (soft's references and runs).

Measured 2026-11-22, all exact:

| | us | eu | jp |
|---|---|---|---|
| `PORT_HLE_CHECK=1`, stages.py's 77 runs (5000 retraces each): tasks | 394,923 | 394,923 | 394,923 |
| commands compared | 345,794,860 | 345,031,008 | 360,647,146 |
| triangle commands among them | 77,741,877 | 77,782,813 | 81,042,015 |
| CULLDLs | 18,435,878 | 18,385,437 | 19,263,792 |
| with other RDP commands, other state, CULLDL decided otherwise | 0 | 0 | 0 |
| stages.py `cmp`, hle-sw against soft (every retrace's hash) | 77 of 77 the same | 77 of 77 | 77 of 77 |
| gfx_ref.py, hle-sw against angrylion's references | 20 of 20 tasks 0/0/0 | 20 of 20 | 20 of 20 |
| test.py legal, menus, battle (hle-sw against soft's references) | ok | ok | ok |

Wherever it was measured, the HLE front end sends the microcode's RDP
commands, word for word, which the OpenGL back end takes:

**The OpenGL renderer.** `--renderer gl` draws the HLE front end's RDP
commands with the GPU, at the N64's resolution (port/host/gfx_gl.c,
after DozerEncore's gfx_gl.c: its GL state cache, texture cache, batches
and the image's upload and read-back, AGPL-3.0-or-later; NOTICES.md). Its
context is OpenGL 3.3 core, through libepoxy: headless, EGL's without a
surface (Mesa's surfaceless platform); with a window, the window's (SDL's,
video.c), which shows the VI's picture the GPU made (below). Where SDL
can't give the window such a context, the renderer's is EGL's as headless
and the picture is read back for SDL's software renderer. It
is built where libepoxy is found (`-DPORT_GL=OFF` leaves it out), and in
the page on WebGL 2, the approximate path scaled only ("WebGL 2" below).
`--renderer soft` stays the default, and the one for deterministic runs
and replays.

It isn't an approximation of the RDP but gfx_soft.c's pixel in GLSL
integers:

- The game's 320-wide RGBA16 color images are textures (RGBA8: each
  channel's five bits << 3, the coverage in alpha), and its z image another
  (R32UI: the halfword << 2 and its two hidden bits); the z image's clear
  (fill mode with it the color image) is drawn into its texture too. Other
  images would go to gfx_soft.c ("The GBI census": the game has none).
- The images stay the GPU's. RDRAM is made what was drawn (its bytes and
  the hidden bits, read back) only where something reads it outside the
  RDP's commands, `host_gfx_sync`: the screen captures (412F0.c's
  func_80226E4C, which the three capture sites read the shown image
  through: "The framebuffer's other users"), RDRAM's dumps
  (`PORT_DUMP_RDRAM`, `PORT_GFX_REF`, `PORT_VI_REF`, `PORT_FB_WATCH`), the
  NMI (before IPL3's writes: RDRAM keeps what was drawn), the VI's picture
  where vi.c makes it (below); and in the tasks before a texture load from
  one (the after-image) and before gfx_soft.c draws. An image no task has
  drawn to for 30 retraces is read back too: fbwatch's census found
  nothing else touching the images' pages within 60 retraces of a task
  drawing there, so a reader the census missed would have to come later,
  and finds RDRAM as soft leaves it. A battle reads back nothing, headless
  or with `--hash` or a window.
- The VI's picture ("The VI") is the GPU's too, vi.c's filters in two
  fragment shaders (`gfx_gl_vi_make`): one over the columns and lines the
  picture reads makes each pixel's fetch from the color image's texture
  (its 5-bit channels and coverage, as RDRAM would have them after a
  read-back: the antialiasing filter of a partly covered pixel, the dither
  filter's restore of a fully covered one), the other the picture, 640 by
  240 or 288 (the divot filter, the scale, the gamma or its dither), in
  vi.c's integer arithmetic. With a window it is shown as it is (a blit
  to the window at 4:3); for `--hash` and screenshots only the picture is
  read back. Where the last retrace's picture was asked for, the next is
  made when the VI's registers are set, a retrace ahead, its read-back
  started then and taken at the retrace if no task has drawn to the image
  and the CPU hasn't written to it since (else made again). Where the
  picture would read RDRAM outside one of the GPU's color images (none of
  the game's modes does: the lines and columns its shown pixels need are
  the image's), or with `--vi-raw`, vi.c makes it as before, from RDRAM
  read back. `PORT_VI_GPU=0` leaves the picture to vi.c; `PORT_VI_CHECK=1`
  makes each of the GPU's pictures with vi.c too (RDRAM read back) and
  logs those that differ.
- Each image keeps a copy of RDRAM (bytes and hidden bits) as they last
  agreed. When a task first draws to it, RDRAM is compared with the copy,
  and what the CPU wrote since is uploaded (over what the GPU drew before
  it); at a read-back, a pixel that the CPU changed since the last task
  drew keeps the CPU's value. (None did in any run: the counts, `-v`.)
- A primitive (a triangle command, a rectangle as the triangle soft makes
  of it, a fill or copy rectangle) is one instance of a quad over its
  bounding box, carrying its command decoded: the edges and the eight
  attributes' coefficients. The fragment shader walks the edges at the
  pixel's four subscanlines as the RDP does (x in eighths, the scissor),
  takes eight coverage samples, steps the attributes from the major edge
  with the centroid correction, divides s and t by w with the RDP's
  reciprocal table, samples the tile (texelFetch from its texels, which
  gfx_texel decodes from TMEM, cached by TMEM's contents) with its
  clamp, mask, mirror and three-point filter, and runs the combiner,
  alpha compare, the z test (the RDP's: the 18-bit depth squeezed, dz and
  the slopes, the four z modes, interpenetration's coverage), coverage
  times alpha, the blender with its divider, the dither, CVG_DST.
- The noise (the combiner's NOISE, the dither's noise, the alpha compare's
  random threshold) is a function of the pixel and the task, in both back
  ends (gfx.h's `gfx_noise_start`): each pixel's generator (xorshift32)
  starts from a hash of its x, y and the tasks drawn since the power-on,
  and each use takes its next value in the RDP's order. The N64's sequence
  is unknown; soft's was one generator stepped by every use in its drawing
  order, which the GPU, drawing the pixels in any order, couldn't follow,
  and GL's a hash of its own: us's story differed from soft's references
  from retrace 4328 to 4602 (the scene with the sparkling sphere
  in the beam), eu's and jp's too, the picture only (the sound, the save,
  the digest and RDRAM the same), since the first step (abab626c). soft's
  story pictures were recorded again (test.py, "Testing").
- What the RDP reads from memory, the color image's pixel and coverage
  (IMAGE_READ) and the z image's (a z compare), is read in the shader: the
  framebuffer fetched (EXT_shader_framebuffer_fetch, coherent, where the
  driver has it: Mesa's llvmpipe here, `LIBGL_ALWAYS_SOFTWARE=1`), else the
  images themselves after a texture barrier (ARB_texture_barrier:
  radeonsi), else a copy of them. With barriers or copies, the primitives
  between two flushes (a task, mostly) are drawn in layers: each one's layer
  is one more than the highest of the primitives before it that may touch
  its pixels (their boxes, in cells of 8×8 pixels), so a layer's primitives
  touch no pixel in common and come after everything they read or
  overwrite. A layer is drawn after a barrier (or with its box copied), its
  primitives grouped by draw state, a draw each. Every pixel sees the
  primitives before it in the RDP's order, as soft's does. With the fetch
  the draws keep the commands' order (a draw is a draw state's run).
  `PORT_GL_MEM=fetch|barrier|copy` picks a weaker one than the driver's
  best, to check them. GL's blend and depth test aren't used.

`port/tools/gl_cmp.py BUILD` runs test.py's scenarios (by default legal,
menus, battle, story, warp-stage and warp-boss, and its own:
`attract`, 3000 retraces without input, through the first attract demo's
screen captures; `reset`, menus with the reset button at 1500) with soft
and gl side by side (headless, `setarch -R`), compares the VI's pictures
every N retraces (the mean channel difference of 255, the share of pixels
more than 24 off: the bars are under 3 and under 0.1%), the gameplay
digest, and RDRAM every 1000 retraces (`--rdram-every`) and at the last,
outside the images and with them, and writes the worst pair as PNGs
(`--out`). With the images on the GPU, RDRAM is compared where it is read:
a dump syncs the images, as every reader does, and between the readers
the images in RDRAM are stale by design (nothing reads them there).
Measured 2026-11-27 (us every 50 retraces, story's 240 with RDRAM at 12
points after the noise, warp-boss and warp-stage every 100, attract and reset every 1000 with RDRAM every 250, eu and jp's
battle every 100):

| | pictures the same | mean, >24 | digest | RDRAM, all of it |
|---|---|---|---|---|
| us legal | 6 of 6 | 0, 0% | the same | the same (1 point) |
| us menus | 60 of 60 | 0, 0% | the same | the same (3 of 3) |
| us battle | 120 of 120 | 0, 0% | the same | the same (6 of 6) |
| us story (the noise) | 240 of 240 | 0, 0% | the same | the same (12 of 12) |
| us attract (the captures) | 3 of 3 | 0, 0% | the same | the same (12 of 12) |
| us reset | 3 of 3 | 0, 0% | the same | the same (12 of 12) |
| us warp-boss (the after-image) | 50 of 50 | 0, 0% | the same | the same (5 of 5) |
| us warp-stage | 50 of 50 | 0, 0% | the same | the same (5 of 5) |
| eu battle | 60 of 60 | 0, 0% | the same | the same (6 of 6) |
| jp battle | 60 of 60 | 0, 0% | the same | the same (6 of 6) |

test.py's legal, menus and battle with `--renderer gl` give soft's
references (every retrace's picture, the sound, the save, the digest),
in us with each of the three ways of reading the memory (barriers on
radeonsi, copies with `PORT_GL_MEM=copy`, the fetch on llvmpipe), and on
x86-64; eu's and jp's battle with barriers. After the noise, all seven
scenarios in us, eu and jp with barriers, and us's story with copies and on
llvmpipe too. RDRAM outside the images once differed in host pointers the game's structures keep (the
tasks' saved stack pointers, 80580.c's sound records), which depended on
the host's heap the GL driver shares; they are in arenas of their own
("The host's blocks the game keeps").

Headless (i386, a Radeon RX 7900 XTX with Mesa's radeonsi, a busy
machine, 2026-11-27), before this (every image read back at every task's
end, a copy per batch) and now:

| | soft | hle-sw | gl before | gl now | the VI on the GPU |
|---|---|---|---|---|---|
| battle, 6000 retraces | 78 s | 58 s | 27-31 s | 4.0-4.1 s | 4.1-4.4 s |
| battle with `--hash` (the picture every retrace) | | | 42-43 s | 20.7-20.9 s | 5.6-6.3 s |
| menus, 3000 retraces | | | 15.8-15.9 s | 2.7 s | 2.7-2.9 s |
| menus with `--hash` | | | 23.9-24.2 s | 11.9-12.2 s | 3.5-3.9 s |

Almost every primitive reads the memory (the game's antialiasing reads
the coverage), and neighbouring triangles share their edges' pixels, so
batches in the commands' order were 1.2 primitives (1.25 million, each
with its copy, for battle's 1.52 million primitives). In layers, battle
has 413,000 (2.7 primitives each; 4×4 cells gave 387,000, no faster), with
408,000 barriers and 1.01 million draws. The GPU's share is now small:
with the GL calls left out battle took as long (4.1 s), with the triangles left out (the HLE
front end alone) 2.9 s. With `--hash` the rest was vi.c's filters (about
14 s of the 21) and waiting for the GPU before each picture; with the
picture the GPU's, made in step with the drawing a retrace ahead and read
back asynchronously, it is 1.5 s more than without pictures (made when
asked for and read back at once, battle took 11.9 s: the wait for the GPU,
6.3 s of it). `-v` logs the counts; `PORT_GL_CHECK=1` checks GL's errors
after each flush.

The VI on the GPU (2026-11-27): with `PORT_VI_CHECK=1` every picture of
us's menus (600 retraces, radeonsi and llvmpipe), battle (6000, i386 and
x86-64) and eu's battle (6000: PAL's 288 lines) is vi.c's, pixel for
pixel, none made by vi.c instead; test.py's legal, menus and battle with
`--renderer gl` give soft's references in us (barriers, copies, x86-64;
legal and menus on llvmpipe) and eu, story, warp-stage, warp-boss and
warp-battle as before (story's pictures differed from retrace 4500 at the
latest before it too, and with `PORT_VI_GPU=0`: the noise, above); gl_cmp.py's us table
above is the same again; `gfx_ref.py run --renderer gl`'s 20 screens are
angrylion's VI's pictures exactly. With a window, SDL's offscreen video
driver (EGL) gave the renderer the window's context, and the picture shown
was the one hashed (read from the window's back buffer, scaled to it with
the nearest pixel); SDL's dummy driver has no OpenGL, and the picture went
to SDL's software renderer as before. A window on a display (GLX or EGL
on X11, Wayland, Windows, macOS) and its vsync are untried.

What it doesn't do yet: scaling (gl-fast's, below) or anything but 1x;
the enhancements but interpolation ("Interpolation", "The exact path's"); WebGL 2 (its
texture barriers, the z image's write mask `glColorMaski`, which ES 3.0
lacks: the page's exact path is soft).

**The approximate path.** `--renderer gl-fast` (port/host/gfx_glfast.c)
is OpenGL's second path, DozerEncore's way: the triangles go to the GPU's
own rasterizer, the combiner in a shader, and no emulation of the RDP's
memory as it draws (no layers, no barriers, nothing read back between
primitives: the memory's part is replayed per pixel once a flush, below).
It is the base for the enhancements (scaling, widescreen, interpolation),
which the exact shader, walking the RDP's edges at 1x, can't carry.

**Which renderer.** Without `--renderer` (main.c, `host_gfx_policy`):
with a window, gl-fast when any enhancement is on and the exact `gl`
when they are all off; headless, `--deterministic` and `--replay` runs
stay `soft`, 4:3, 1x, no interpolation. The enhancements are on by
default, each with a `--no-` option; `--no-enhancements` turns them all
off. Of them the scale, widescreen and interpolation exist now:
`--scale 3` by default with a window, `--no-scale` (or `--scale 1`) for
the N64's resolution, `--widescreen` (the window's shape, below),
`--no-widescreen` for 4:3, and `--interpolation` (in-between images on a
display faster than the game, "Interpolation" below),
`--no-interpolation`, so a window run is `gl-fast --scale 3 --widescreen
--interpolation` and `--no-scale` makes it the exact `gl` with
interpolation (widescreen rides on the scaled path, so it is off then;
interpolation is the exact path's too, and gl-fast's at 1x with the
fragment lists, which the policy never picks, "Interpolation");
`--no-enhancements` is all three, the exact `gl` without interpolation. Headless, deterministic and replayed
runs take widescreen and interpolation only when asked (`--renderer
gl-fast --scale 3 --widescreen --interpolation`).

**The window follows the scale.** Its first size is the picture's at the
scale: N times 240 lines (at 1x, the exact `gl` and soft, twice: 640x480),
as wide as the picture's shape, so 960x720 at 3x and 4:3, 1280x720 at 3x
with widescreen's 16:9 (`--aspect W:H` its own width; video.c,
`window_size`). It is resizable: the picture is drawn as large as fits,
at its own shape, and the rest of the window is black, bars above and
below (letterbox) or beside it (pillarbox) (gfx_gl.c's
`gfx_gl_vi_present`; without the window's OpenGL context SDL's renderer
does the same at 4:3, `SDL_RenderSetLogicalSize`). With `--aspect window`
(widescreen's default) a resized window changes the picture's shape
instead, from 4:3 to 32:9, so it fills the window but for bars beyond
those; the internal resolution stays the scale's (N times 240 lines), not
the window's. Where there is no
OpenGL (no context from the window or EGL, or a build without it) the
window's renderer is soft (`host_gfx_init`; "gfx: no OpenGL"). An explicit
`--renderer` is always taken as it is (`--scale` then 1 unless given).
The window itself is untried here (the runs are headless): the chosen
renderer and scale are logged ("gfx: the gl-fast renderer, scaled").

**WebGL 2.** The page (`PORT_WASM_TARGET=web`, "The page") builds the
OpenGL back end against emscripten's OpenGL ES 3.0 (`PORT_GLES`,
gfx_gl_int.h; `-sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2`), on the
SDL window's context (an ES 3.0 one, video.c), as DozerEncore's page. The
shaders are the same text: gl_compile's prologue is `#version 300 es`
with high precision and `noperspective` defined away (`#version 330
core` natively). ES 3.0 has no multisampled textures, storage buffers,
image load/store or texture barriers, so only the approximate path scaled
runs there (gfx.c's `host_gfx_webgl`: else soft, "The page"), and with
these differences from the native one:

- The multisampled images are renderbuffers (color RGBA8 and depth
  `DEPTH_COMPONENT32F`, `GL_MS_RB`), without the primitives' ids and the
  writes' counts the native resolve reads (their attachments and the
  shaders' outputs left out under `MS_RB`). The resolve is a blit, the
  samples' average, and the coverage then full (alpha 1); the native
  resolve gives each pixel the coverage the RDP leaves ("Coverage"). An
  image's upload into its multisampled copy is the same draw, to one
  attachment. 2 samples at least (`PORT_GL_MSAA`), `GL_MAX_SAMPLES` at
  most (8 on the GPU here, against 4 SwiftShader has), and the samples at
  the driver's places (no `ARB_sample_locations`).
- What reads an image back (`img_sync`) reads it at once with
  `glReadPixels`, not through a fence and a mapped buffer started
  earlier; the depth texture, which ES can't read, is drawn first into an
  R32UI texture as its floats' bits (`es_read`). The VI's picture is read
  and uploaded as RGBA, ES having no BGRA.
- The depth clamp is `EXT_depth_clamp`'s where the browser has it (else
  none: near geometry may be cut). `glColorMaski`, `glEnablei` and
  `glGetBooleani_v` act on the color attachment alone, which is all the
  renderbuffers have.
- SDL's swap doesn't `emscripten_sleep(0)` (`SDL_HINT_EMSCRIPTEN_ASYNCIFY`
  off with the GL context; soft's SDL renderer keeps it) and there is no
  swap interval: main.c's loop gives the browser its turn. The GL
  renderer's functions that the link keeps are left out of Asyncify
  (`port/web/asyncify_remove_gl.txt`, appended to asyncify_remove.txt for
  the page with GL; emcc's `-sASYNCIFY_ADVISE` shows them all "in the
  remove-list", and no warnings).

The native builds compile the same files as before: with them their
pictures were unchanged (2026-12-03, x86-64 on radeonsi, us, 1500
retraces' `--hash` from a deterministic headless run, before and after,
the same for `--renderer gl`, `gl-fast`, `gl-fast --scale 3 --widescreen`
and `gl-fast --scale 2 --interpolation`; and 4200 retraces, through the
first attract demo and its captures, for `gl-fast --scale 3
--widescreen`).

At 1x with OpenGL 4.3 (the default there; `PORT_GL_LIST=0` the
multisampled replay below instead) the replay's input is each pixel's
whole history, the **fragment lists** (`gl_list`): each primitive is drawn
over the box of pixels the exact path draws it over (gfx_gl.c's gl_tri:
its edges' extremes in its rows, within the scissor; a polygon of its
corners, grown, missed pixels where the edges cross, as the RDP still
draws them), with depth clamping (the box's corners carry the depth's
plane far past the primitive, and GL's near and far planes clipped them).
The shader is gfx_gl.c's exact one with `LIST` (the RDP's edges and
coverage, attributes, texels, combiner, dither and alpha compare: nothing
the memory changes), and instead of reading the memory it keeps what the
RDP's memory stage takes of the pixel (the color, alpha, shade alpha,
coverage, z, dz and the dither's threshold; a fill or copy rectangle's
color and coverage; the z image's fill) as a record of 32 bytes, linked
into a list for each pixel (a head image, R32UI, and a buffer of 4M
records, a flush made early where its primitives' boxes could pass it). At
the flush's end one pass sorts each pixel's records by their primitives'
numbers (64 in registers, more a smallest at a time) and replays them in
the commands' order through gfx_gl.c's `rdp_mem` (the exact shader's memory
stage, a function both share: the z test, the blender with its divider,
the coverage, the masks of what each draw state writes) over the images
as image load/store: the color image's texture and the z image's, which
with the lists is the exact path's R32UI (the halfword and hidden bits:
dz kept between flushes) instead of a depth texture. So each pixel is the
RDP's, whatever order the GPU drew in, with no layers or barriers, and
the readers, the VI and the read-backs are the exact path's.
`PORT_GLF_PROBE=X,Y[,FROM]` logs that pixel's records at each flush.

Scaled (and without OpenGL 4.3) it is the multisampled path, the rest of
this section, which shares gfx_gl.c's images (textures, read back where
RDRAM is read, as above), texture cache, draw state and the VI's
shaders:

- A triangle command is the polygon its edges bound (a triangle, or a
  rectangle's quad), its corners where the edges cross the top, middle
  and bottom lines, with the attributes' planes (shade, s t w, z)
  evaluated there, which the GPU interpolates linearly in the screen.
  At 1x the shader takes them as the RDP has them at the pixel instead
  (each vertex carries the eight attributes' coefficients, `FVtx.a`,
  and the shader steps them from the major edge as the exact shader
  does, with the centroid correction): interpolated, a texture's line
  came a fraction of a pixel off where it changes fast. Scaled, the
  interpolated values (truncated a hair, 0.002, up, as a rectangle's
  texels and a flat shade are exact integers that interpolation leaves
  just under). Fill and copy rectangles are quads over their whole
  pixels.
- The images are drawn with 8 samples a pixel (`PORT_GL_MSAA=N`, 0 for
  none). At 1x the samples a triangle writes are the RDP's: the shader
  walks the RDP's edges at the pixel (the exact shader's walk: x in
  eighths, the four subscanlines, the scissor), takes its coverage, and
  writes the GL samples the RDP's covered ones stand for
  (`gl_SampleMask`, GL 4.0 or ARB_sample_shading; the RDP's eight mapped
  to the driver's nearest at startup, at most 0.36 pixels apart on
  radeonsi); the polygon is drawn larger by that distance and a quarter
  pixel (`grow_poly`: each edge moved out, the corners kept within the
  grown box), so GL draws every pixel the RDP's coverage touches. So
  neighbouring primitives share a pixel's samples as they share the
  RDP's, and a sample's owner is the last primitive the RDP would have
  given it. (GL's own sample mask wasn't it: a rectangle's two
  triangles each cover part of the pixels along its diagonal.)
- Besides the color, each sample keeps its primitive (a number), its
  flags (the coverage the RDP gives the pixel, after CVG_X_ALPHA;
  antialiasing, CVG_DEST, COLOR_ON_CVG, the z mode, compare and update,
  the blender's memory terms and alpha, dz's exponent, whether GL
  blended it) and the RDP's z at the pixel (`o_id`, RGBA32UI), and how
  many primitives wrote it since the image was last resolved (`o_cnt`,
  RG16F, added up by GL's blend) with, apart, the coverage CVG_DEST's
  wrap adds (a primitive that keeps the coverage, wrap or save, doesn't
  take the sample's ownership: the shadows' and the translucent panels'
  coverage tricks).
- At each flush's end the image is resolved into its texture as the
  RDP would have left it, a pixel at a time (`glf_resolve`): the
  primitives its samples show, in the order drawn, replayed as the RDP's
  pixel pipeline takes them over its memory, each with its coverage
  (the RDP's, whatever covers its samples since). The memory starts as
  the image uploaded (its color and coverage) or, under the first
  primitive, full; the writes the samples don't show (counted) come
  first, as one layer of opaque coverage for each. A primitive is
  depth-tested at the pixel as the RDP tests (in front, or within the
  slopes when the coverages don't reach 8; GL's test at each sample let
  the samples of one behind through beside a nearer one's), blends where
  antialiasing, the two coverages under 8 and not in front by more than
  the slopes (the blender's memory term weighed by the memory's
  coverage, with the dz shifts), else is drawn over the memory, and
  leaves the coverage CVG_DEST gives; wrap's added coverage comes last.
  So two triangles meeting inside a surface give their blend and full
  coverage, and a silhouette's pixel the front primitive's color and its
  coverage less one, which the VI's filter then blends with its fully
  covered neighbours as it does the RDP's. Then the samples are made the
  resolved pixel again (an upload), so the next flush starts from the
  memory as the RDP keeps it. The depth is blitted.
- The shader is the exact one's pixel without the memory (the
  perspective divide, the tile's clamp, mask, mirror and three-point
  filter, the combiner, the dither, alpha compare, coverage times
  alpha, the noise, in integers), the memory's coverage taken as full
  (7) where the resolve doesn't decide.
- The blender's cycle that reads the memory, where GL must do it (a
  FORCE_BL primitive: the translucent ones), is GL's blend (ONE,
  SRC_ALPHA): the shader gives the other terms premultiplied, with the
  dither's rounding less half a unit (the image keeps the sum rounded,
  the RDP truncates it), and the memory's weight as the color's alpha;
  one that weighs the memory by its coverage takes it from the color's
  alpha (DST_ALPHA), where the samples keep the coverage they were
  written with. A FORCE_BL triangle blends a pixel whatever its
  coverage, so at 1x it is drawn over its pixels' box, the shader taking
  the coverage from the RDP's edges and writing every sample of the
  pixels it touches.
- The z image is a depth texture (DEPTH_COMPONENT32F, the 18-bit depth
  over 0x3FFFF), cleared by its fill rectangle; Z_CMP is the depth test
  (LEQUAL; LESS for ZMODE_XLU; ZMODE_DEC against the depth less the
  slope's top bit, written by the shader), Z_UPD the depth mask, with
  depth clamping. Read back, it is squeezed as the RDP keeps it, the
  slope bits 0.

`PORT_GLF_PROBE=X,Y[,FROM]` logs a pixel's samples (primitive, flags,
writes, z, color) at each resolve from retrace FROM (with the fragment
lists, its records): with
`PORT_GFX_TRACE=X,Y` on soft, what a pixel that differs started from.

Against soft (gl_cmp.py's `--approx`, the default for `--gl gl-fast`:
the thresholds on each scenario's averages, the digest, RDRAM outside
the images; radeonsi, us at gl_cmp's default intervals, eu and jp's
battle every 100 retraces): before the replay (09ab2745, built again on
2026-11-28 for reset), the multisampled replay (2026-11-28, now
`PORT_GL_LIST=0`) and the fragment lists (2026-11-28):

| | mean (worst), before | >24 (worst), before | mean (worst), replay | >24 (worst), replay | the fragment lists | digest |
|---|---|---|---|---|---|---|
| us legal | 0.11 (0.11) | 0.17% (0.17%) | 0.00 (0.00) | 0.000% (0.000%) | 6 of 6 pictures soft's | the same |
| us menus | 1.10 (3.63) | 0.50% (2.29%) | 0.93 (3.40) | 0.300% (1.223%) | 60 of 60 | the same |
| us battle | 0.62 (4.28) | 0.60% (1.53%) | 0.28 (3.96) | 0.155% (0.714%) | 120 of 120 | the same |
| us story | 1.34 (4.43) | 0.86% (3.83%) | 1.08 (4.48) | 0.454% (1.525%) | 240 of 240 | the same |
| us warp-stage | 0.64 (3.38) | 0.76% (2.43%) | 0.52 (3.38) | 0.583% (1.493%) | 100 of 100 | the same |
| us warp-boss | 0.84 (3.38) | 0.81% (3.20%) | 0.59 (3.38) | 0.389% (2.198%) | 100 of 100 | the same |
| us attract | 0.91 (21.39) | 0.92% (27.4%) | 0.59 (21.08) | 0.684% (27.3%) | 60 of 60 | the same |
| us reset | 0.80 (5.21) | 0.367% (2.301%) | 0.69 (5.17) | 0.218% (1.544%) | 60 of 60 | the same |
| eu battle | | | 0.18 (2.41) | 0.114% (0.508%) | 60 of 60 | the same |
| jp battle | | | 0.33 (4.55) | 0.171% (0.604%) | 60 of 60 | the same |

With the fragment lists every picture is soft's (mean 0, none over 24),
and RDRAM too, the images with it, at every point compared (attract's
demos' pictures, which the CPU copies from the shown image, included).
The table's earlier "before" row for reset (0.38, 0.15%) wasn't
reproducible: 09ab2745 built whole again gives 0.80 and 0.367% at the
same intervals (0.364% every 100 retraces, as its gfx_gl*.c on today's
tree), so the replay improved reset as it did the rest; there was no
regression. Two faults on the way to them, for the record: the
grown polygon (each pixel whose centre is within a pixel of the edges'
corners) missed pixels the RDP draws (where the edges cross), and the
boxes were clipped by GL's near and far planes where the depth's plane
leaves 0 to 1 at their corners (warp-boss's decals; depth clamping). Speed,
headless: battle 6000 retraces 7 s against soft's 82 s, story 12000 19 s
against 232 s (gl_cmp's runs, with the captures). test.py's legal,
menus, battle and story with `--renderer gl-fast` give soft's references
(every retrace's picture, the sound, the save, the digest), and battle's
digest at `--scale 3` is still soft's.

The multisampled replay's notes (scaled, or without the lists): what is
left over 24 (scratch/gl-approx's fbcmp.py and trace.sh, with the
probe) is the menus' translucent bubbles' highlights (FORCE_BL layers
over each other, one streak brighter than soft's), and scattered
silhouette pixels whose coverage differs by a sample or two (the GPU's
sample positions are not the RDP's, and a sample's owner is decided by
GL's depth test at the sample, not the RDP's at the pixel): the samples
keep only the last primitive each, which the lists don't lose. The game's
state never depended on the pictures: the digest is the same in every
scenario and version, either way.

**Scaling.** `--scale N` (1 to 8; gl-fast only, multisampled) draws the
images at N times the N64's resolution: the multisampled images and the
viewport N times as large (the vertices stay in the N64's pixels), no
color dither and the color whole (below), the noise by the scaled pixel,
the attributes interpolated by
the GPU, the samples GL's own (no edge walk, no sample mask, no box),
and the resolve the samples' average, full (DozerEncore's), into the
image's scaled texture (`Img.hi`); the image the readers and the VI
read (RDRAM's syncs, the screen captures, `--hash`, screenshots) is its
reduction to 320x240 (a sample a pixel, dithered and cut to 5 bits as
the RDP's: below), and the z image's likewise (nearest). With
a window the scaled image is what is shown, at 4:3 (widescreen: its own shape), without the VI's
filters (the VI's picture is the 1x image's).

**No dither when scaled.** The RDP dithers each pixel's color before it
cuts it to 5 bits a channel (the game's modes: the magic square, a 4x4
pattern of thresholds), and the VI's dither filter takes the pattern
back out of what the TV shows ("The VI"). The scaled images used to keep
both, at the N64's pixel, and the window shows them without the VI: a
checkerboard of 3x3 blocks over every gradient (the battle's results
sky, the HUD's black, the walls). DozerEncore's GL renderer has no dither
at all. Now (2026-11-28) gl-fast's scaled shader (gfx_glfast.c's
`fs_main`, `#if SCALE > 1`) applies no color dither (RGB_DITHER_SEL's
magic square, Bayer or noise) and writes the color whole (8 bits a
channel, the RGBA8 images' precision), the GL blend's sum likewise
(rounded, not the RDP's truncation emulated); the resolve averages them
as before. The rest stays the RDP's: the alpha dither (the game's modes
have none) still adds to alpha, the shade's alpha and the alpha compare
as the RDP does, by its pattern, but by the scaled pixel's position, as
is the noise (the combiner's NOISE, the dither's and the alpha compare's
random threshold: story's sparkling sphere), so what the game meant as
noise stays noise, as fine as the picture rather than in 3x3 blocks.
What the readers see doesn't change: the 1x image is reduced from the
scaled one by `glf_reduce` (instead of a linear blit: the same sample,
the middle of each pixel's NxN, two by two averaged at an even scale)
and then dithered by the magic square at the N64's pixel and cut to 5
bits, as the RDP leaves its color image, so RDRAM's syncs, the screen
captures, `--hash` and `--screenshot` show the RDP's kind of picture, and
the VI's filter at 1x has its pattern to take out. The 1x paths (`gl`,
gl-fast's fragment lists, the multisampled replay at 1x, soft) are
untouched: they dither as the RDP. The window's picture at `--no-scale`
is the VI's, its dither filter on as the game sets it, so it shows no
pattern either. The widescreen sides, the HUD, the backdrops' mirrors and
wraps and the interpolation's twins are drawn by the same shader, so are
undithered alike; the after-image takes the previous frame's scaled
picture whole (`aft_wide`, "Widescreen"). What is still the 1x image's,
magnified: whatever the game copies from a color image through RDRAM
(the attract's shrinking capture), the screen captures the CPU makes
from the framebuffer, and any image the CPU wrote, uploaded. Battle's digest at
3x widescreen with interpolation is still soft's, and the in-between
images at t = 1 still the frame's pixel for pixel (scratch/dither in
the main checkout: before and after pictures, crops 4x). `PORT_GL_HI_DUMP=N[,N...]:FILE`
writes the scaled image at retrace N as a PPM (headless: what the window
would show). Battle's digest at 3x is soft's (6000 retraces, i386); a
3x picture of it: scratch/gl-approx/hi3-battle-2950.png in the main
checkout. Not yet: the scale following the window's size, and the VI's
filters at the scale.

**Widescreen.** `--widescreen` (on by default with a window,
`--no-widescreen` off, `--no-enhancements` too) draws the 3D world wider
than 4:3, to the window's shape (`--aspect window`, the default: 16:9
until the window is resized) or `--aspect W:H` (from 4:3, which is off,
to 32:9), with the 2D where the game puts it in the middle but for the
HUD, which moves out to the sides (DozerEncore's "Widescreen" and "The
HUD at the sides" are the model). It is gl-fast's, scaled
(`--scale` 2 or more): the exact `gl`, soft and 1x stay 4:3, pixel for
pixel as before, and so do headless, deterministic and replayed runs
unless they ask (`--renderer gl-fast --scale 3 --widescreen`, the
window's shape then 16:9). The game doesn't know: it draws its 320x240
frame with its own projection, its display lists, RDRAM and its logic
untouched (the gameplay digest is soft's, below). All of it is in the
renderer:

- **The images** (gfx_gl.c, `gl_off`): the scaled multisampled images,
  their resolves (`Img.hi`) and the depth's are `off` columns wider each
  side, `off` = (240 * aspect - 320) / 2 rounded (53 at 16:9: a 426x240
  frame, 1278x720 at 3x), with the game's 320 in the middle. The vertex
  shader puts the N64's x at x + `off`, the fragment shader takes the
  N64's pixel as the column less `off` (the fill's halfwords as before;
  the noise and the alpha dither's pattern by the scaled pixel, and no
  color dither: "No dither when scaled"), and the image the readers and the VI read
  (`tex`, RDRAM's syncs, the screen captures, `--hash`, `--screenshot`)
  is the reduction of the middle 320 columns: the 4:3 picture. The window
  shows the whole wide image. An image uploaded from RDRAM (what the CPU
  wrote) has black sides. With `--aspect window` a new shape is taken at
  the next retrace, between the tasks (`wide_set`: the images made again
  at the new width, their middles from their textures).
- **The clip flags** (gfx_hle.c, `gfx_hle_wide`): the front end tests x
  against the planes as x * 160 / (160 + `off`), so the trivial reject,
  the guard band's clipping (the plane the clipper cuts at) and gfx.c's
  CULLDL (which tests the vertices' flags) are the wide frustum's, and
  the world past the 4:3 edges is sent instead of culled. The screen
  positions are the vertices' own, so a triangle there lands in the
  sides. (The guard band's clamp, 1022 pixels, is far outside even 32:9's
  586.)
- **The scissor and the fills** (gfx_glfast.c): the game draws its frame
  inside a scissor of 8 to 311 (its picture's black border; the fill
  that clears the color image is 8 to 310). A scissor over all 320
  columns but up to 16 each side is the frame's and covers the wide image
  (top and bottom as the game's); a fill over the frame likewise (the
  clear, the z image's clear, the fades and the colored flashes, in
  fill mode or one cycle). A narrower scissor or fill stays where it is.
- **2D**: a triangle with the same w at its three vertices (an
  orthographic projection's, `gfx_hle_tri_flat_w`) that spans the
  frame's scissor, to within a pixel, is widened to the wide image's
  edges, its attributes continuing as their planes have them (the
  corners' are evaluated where they are moved to). Other 2D, text and
  every texture rectangle but the HUD's (below) stay where the game puts
  them: the menus, the dialogue boxes, the banners ("STAGE n START",
  "READY", "Game Over"), the continue screen and the world map's labels
  are in the middle, at their 4:3 places.
- **The HUD at the sides** (gfx_glfast.c, `hud_shift`; on with
  widescreen, `--no-hud-sides` off): the battle's clock and four scores,
  the story's score, gem counter and hearts move out towards the side
  they are on, keeping their distance from the picture's edges as on a
  4:3 screen. The game draws its HUD as small texture rectangles
  (16x16 icons, 10x18 digits) after the world, and then sets the color
  image again (the same image) before what it draws over everything: the
  dialogue boxes, the banners, the continue screen, the pause screen,
  the last bosses' after-image (`PORT_DUMP_DL` of 40, 45, 136, 140, the
  world map and battle). So a texture rectangle is the HUD's when the
  frame has drawn the world (`gfx_hle_vtx_persp`), no SetColorImage has
  come since the world's first vertices (gfx_rdp.c's
  `gfx_rdp_cimg_sets`), the scissor is the frame's, it isn't flipped, it
  is at most 32 pixels each way and its bottom is above row 120. Those
  last two keep the rest of what comes in that stretch where it is: the
  world map's "Stage Select" label (90x40) and its arrows (at the
  bottom), and the banner's icon beside its "02" (row 151). An element
  moves as a group: the rectangles of this frame and the one before that
  touch it in its rows, 6 pixels apart or less (an icon and its digits;
  the frame before's, so that a digit drawn before its icon goes the same
  way); the group moves by `off` times its middle's distance from x = 160
  over 80, at most `off`. So the clock and the score (their middles at 58
  and 78) go left by `off`, the gems and the hearts (271, 291) right by
  `off`, and the battle's four scores (129, 177, 225, 273) by -0.39, 0.21,
  0.81 and 1 times `off`: spread out between the clock and the edge,
  each icon with its digit. The in-between pass (interpolation) moves the
  same rectangles (its own count of the world and SetColorImage).
- **Backdrops**: the stages' skies and panoramas (the bosses' clouds,
  White Glacier's mountains, Black Fortress's stars, Rainbow Palace's
  clouds and space, the battle stages' intro skies) are texture
  rectangles drawn before the world, often two pieces side by side
  where the panorama scrolls with the camera. A texture rectangle with
  the frame's scissor in a frame that hasn't drawn the world yet, from a
  texture image that the frame before drew such rectangles from before
  it drew the world, is taken as one (gfx_glfast.c, `wb_backdrop`; a
  frame drew the world when the front end loaded vertices through a
  perspective projection, a w not 1, whether or not any of their
  triangles is on the screen: gfx_hle.c's `gfx_hle_vtx_persp`). (It used
  to be any such rectangle after a frame that drew the world, so the
  first frame of a full-screen picture right after a stage, the title
  after 45's game over say, was mirrored for one frame; the picture's
  strips come from images of their own, so it is pillarboxed from its
  first frame now.) A panorama that wraps is continued into the sides by
  wrapping: the game's own two pieces, one ending at its tile's last
  texel and the next, beside it in the same rows, starting at the
  first, are the evidence (`wrap_see`; the tiles are clamped, mask 0,
  so the RDP's own modes don't say), and from then on that image's tile
  (its address and columns, `wrap_known`) is drawn past the frame's edge
  it reaches a turn of the tile after another, as the game would show
  it when the camera turns. Seen wrapping (160 texels each): 49's and
  136's clouds, 98's mountains, 104's stars, 120's cloud sea; until
  the evidence comes (the panorama not split yet) and for the others
  (94's mountains, 126's space, the other last bosses' and the battle
  intros' skies, single rectangles over the frame), what it
  draws in the frame's outer columns, as wide as a side, is mirrored
  into the side beyond them: drawn again with its s running back from
  the edge (the pixel left of the edge takes the texel right of it, as
  the RDP steps s at the pixels' corners; copy mode the same by whole
  pixels). So the sky continues without a seam, from texels the
  rectangle itself loaded (TMEM holds only its own strip, so continuing
  the panorama past its loaded columns isn't possible without reading
  the image from RDRAM). Each piece is mirrored where it reaches an edge
  band, so a panorama split near an edge (Rainbow Palace's clouds: 0 to
  300 and 300 to 320) mirrors both pieces. Flipped rectangles aren't
  mirrored.
- **Full-screen pictures**: a texture rectangle over the frame in a
  frame without the world (the strips of the legal screen, the title,
  the story's pictures) blacks out the sides beside it in its rows (two
  fill quads drawn before it), so those screens are pillarboxed instead
  of framed by what the sides held (the legal screen's white clear,
  widened). One over the frame after the world is neither: the last
  bosses (136 to 141) draw their after-image as the frame before
  blended over this one, in two-row texture rectangles over the whole
  frame, which blacked out the sides of every frame there; the sides
  keep the world.
- **The after-image** (136 to 141): each of its rectangles loads two
  rows of the frame before's color image into TMEM, which holds only
  their 320 columns, so it is taken from that image's wide
  picture instead (gfx_gl.c's `gl_image_hi`, gfx_glfast.c's
  `aft_wide`): reduced to the N64's pixels (a sample a pixel, as the
  middle's 4:3 reduction, but with the scaled image's whole, undithered
  colors, not RDRAM's dithered five bits: "No dither when scaled") into a
  texture as wide as the wide image, which the whole rectangle, drawn
  from the wide image's left edge to its right, samples as its tile,
  through the same combiner and blender (texel color, 75% prim alpha
  over the memory). The blur now covers the whole picture, the sides'
  trail as the middle's. (Only a rectangle over the frame after the
  world, 1:1, from a color image the GPU drew, at the tile's first
  texel; scaled at 4:3 too, where it is the middle alone.) Before
  2026-11-28 the middle was TMEM's, RDRAM's texels: the 1x image's
  dither, each texel 3x3 pixels, through the blend.
- **The sides at a frame's start**: a retrace's first task to draw to a
  color image makes its multisampled sides black (gfx_gl.c's `target`,
  gfx_glfast.c's `glf_ms_black_sides`), so that where nothing draws in
  them this frame they don't show what the buffer held three frames
  ago. Before, a world drawn into the sides without covering them (a
  room's walls against nothing, Rainbow Palace's first stage) left the
  older frame around it, which the resolve showed as grey checks. And a
  color image whose sides nothing drew in a retrace (no wide fill, no
  widened 2D, no mirrored backdrop, no triangle past the scissor's
  edges) has them made black at the task's end, as before.

The sweep (2026-11-28, us, radeonsi, headless; scratch/ws-sweep/ in the
main checkout: `sweep.py` and `sheets/`, each world's sheet before and
after, a few `PORT_GL_HI_DUMP` pictures a room): each world's two
stages' first rooms, its boss and its last boss warped to (40, 45, 49,
136; 56, 60, 62, 137; 72, 80, 86, 138; 88, 94, 98, 139; 104, 110, 116,
140; 120, 123, 126, 141), six pictures each from retrace 1100 to 4400
with warp.us.txt's walk (the stage intro, play, the continue screen and
the title after a game over); the ten battle stages (144-153, six each
from 2400, their intros too); menus' and story's scenarios; the endings
and credits (28:16, 28:17), the attract scene (29) and the boot's
attract loop (ten each up to retrace 40,000); and seven of them at 32:9.
What it found, by world:

- **Green Garden**: the stages continue into the sides (the castle, the
  grass, the water). The boss's intro sky (49) and the last boss's (136,
  the cloud sky behind the whole fight) were black at the sides, now
  mirrored. The title after 45's game over is pillarboxed (its left
  side showed an older frame's grey before).
- **Blue Resort**: the sea and the docks continue; 62's and 137's dark
  rooms are fine; nothing was missing.
- **Red Mountain**: the lava and the cave continue; the boss's flame
  backdrop (86) and the last boss's arena (138) fill the sides. The
  world's stage select (a picture with the volcano) is pillarboxed.
- **White Glacier**: the mountains behind 94, 98 and their sky were
  black, now mirrored (94's camera looking at the sky alone included:
  a frame whose world is off the screen still counts, by its vertices).
  139's ice room ends at the right at 16:9 in some views: its walls end
  there (the world's edge).
- **Black Fortress**: the stars (104) and the towers (110, 116)
  continue; the last boss (140) had black sides throughout (the
  after-image), now the room.
- **Rainbow Palace**: the cloud sea (120: two pieces, split at 300) was
  black on one side and grey checks on the other, now mirrored; 123's
  castle and 126's space continue; the last boss (141) had black sides
  (the after-image), now its room.
- **Battle stages**: all ten show their arenas and the ground or sea
  around them out to where the stage's mesh ends (144's grass is a
  finite quad, 153's sea likewise), and the intros' sky (145, 147, 151)
  is mirrored.
- **Menus, opening, endings, credits, attract**: the town, the world
  map and the cutscenes' 3D continue; the title, the legal screen and
  the logos are pillarboxed; the credits' small pictures are in the
  middle as on the N64.

No object was seen to pop in at a side: in every stage the enemies,
jars and bombs near the edges were drawn there as in the middle, and no
frustum test on the CPU was found that would hide them (the C has no
guMtxXFM; the rooms' pieces are culled by CULLDL, the wide frustum's
now; the last bosses' rooms, where the sides were empty, were the
after-image's bands, above, their triangles reaching x = -245). What is left at the sides: the black
beyond the edge of a stage's mesh (the world's own edge: 139's walls,
the battle stages' ground at 32:9, 40's sea at 32:9 showing the clear
color), and a mirrored backdrop's symmetry where a backdrop isn't seen
to wrap (a feature near an edge appears twice: the battle intros' skies,
94's mountains). A picture screen right after a stage with a sky drawn
from the same image as the picture would still mirror for a frame
(none seen).

The HUD and the rest (2026-11-28, us, radeonsi, headless; scratch/ws-hud/
in the main checkout: `sheets/` before and after, each target's pictures
from the build before these changes over the build after): battle
(144, 145, 147, 150 from 2400 to 5900), stages of every world (40, 49,
56, 72, 86, 94, 104, 120, 123) and the six last bosses (136 to 141) at
1400, 2000 and 2800, four of them at 32:9 (`aspect32x9.png`), 144 and
40 with `--no-hud-sides` (`nohud.jpg`), and 45's last frames into the
title (`transition45_2894-2897_before_after.png`). In every stage and
boss the score and its icon sit at the left edge, the gems and hearts at
the right; Pommy's dialogue, the STAGE n START banners (with their icon),
READY, Game Over and the continue screen stay in the middle; the battle
row's clock goes left and its scores spread out (at 32:9 widely: the
middle two at a third of the way in). 136's after-image (1400) now blurs
the sides too, with no seam at the 4:3 edges; 136's, 120's and 104's
panoramas continue without the mirror's repeat. 45's first title frame
(2895) is pillarboxed, as the frames after it.

Checked (2026-11-28, us, radeonsi, headless): battle's 6000 retraces with
`--renderer gl-fast --scale 3 --widescreen` give soft's gameplay digest
(digest and digest_pools) and save, as do menus' and story's; test.py's
legal, battle and story (soft) and legal and battle with `--renderer
gl-fast` give their references, and gl_cmp.py's legal and battle at 1x
(widescreen off) are soft's pictures as before. After the backdrops,
the after-image and the sides' clear (the same day): test.py's legal,
battle and story (soft) and legal and battle (gl-fast) give their
references, gl_cmp.py's legal and battle with `--gl gl-fast --exact`
(1x) are soft's pictures (126 of 126 the same, the digest and RDRAM
the same), and battle's, story's and menus' runs with `--renderer
gl-fast --scale 3 --widescreen --interpolation --display-hz 144` give
soft's digest, digest_pools, sound and save. After the HUD at the
sides, the after-image's sides, the backdrops' new rule and the wrap
(the same day): test.py's legal, battle and story (soft) and legal and
battle with `--renderer gl-fast` and with `--renderer gl` give their
references, gl_cmp.py's legal and battle with `--gl gl-fast --exact`
(1x) are soft's pictures (126 of 126 the same, the digest and RDRAM the
same), and battle's and story's runs with `--renderer gl-fast --scale 3
--widescreen --interpolation --display-hz 144` give soft's digest,
digest_pools, sound and save (only the pictures differ).

**Interpolation.** `--interpolation` (on by default with a window,
`--no-interpolation` off, `--no-enhancements` too; gl-fast scaled and the
exact `gl`, "The exact path's" below, and gl-fast at 1x with the fragment
lists, "gl-fast at 1x" below) shows more images than the game draws, on a display faster
than it: the game's logic and its frames are as ever, and the renderer
makes the images between two frames, blended (DozerEncore's
`--interpolate` is the model; gfx.c, "interpolation"; gfx_gl.c, the
twin). Bomberman 64 draws a frame every retrace on the port ("Timing":
no lag frames), so on a 60 Hz display there is nothing to add; it is for
120 Hz, 144 Hz and faster displays (and eu's 50 frames a second on a
60 Hz one). `--display-hz N|auto` is the rate: with a window, auto, the
display's (SDL's display mode); headless 120. Where the display isn't
faster than the retraces it is off (the log says so).

- **The display clock** (main.c): a present every 1/N second, on its own
  clock (the host's; the virtual one with `--deterministic`, so a run
  with it stays the same run), and with interpolation on every present
  is the clock's: the retraces then take the events and the screenshots
  and present nothing themselves (video.c). A present at phase t of the
  way from the last retrace to the next shows the in-between image at t
  between the frame the VI shows and the next one, which the game has
  drawn by then (its frame takes no time: it drew it right after the
  retrace, and the VI takes it at the next). So the next frame is shown
  a little before its retrace, never later than without interpolation:
  no latency is added. The presents are only made when every thread
  waits, and the swaps don't wait for the display (swap interval 0, the
  clock is the loop's), so a present can tear, as DozerEncore's.
- **Recording** (gfx.c, the real pass): each frame's tasks (the display
  list, and the RDP's state, TMEM, the segments and the microcode's
  pointers as each began) and every VTX's vertices, as the HLE front end
  makes their clip coordinates (`gfx_hle_vtx_clip`, before the rest of
  the vertex is made from them), with where they were loaded from, and
  the bytes every matrix, movemem and VTX command loaded (`i_in_keep`)
  and every TMEM load (LOADBLOCK, LOADTILE, LOADTLUT) read from the
  texture image SETTIMG gave it (`i_tex_keep`: gfx_rdp.c's loads read
  their bytes through `gfx_tex_bytes`, a run for a LOADBLOCK or LOADTLUT,
  one for each line of a LOADTILE, so only the bytes read are kept).
  A frame is the tasks drawn since the VI last moved to a new framebuffer
  (`port_vi_swaps`, port/src/ultra.c).
- **Pairing** a frame's loads with the frame before's, once a frame: a
  load pairs with one from the same address and of as many vertices, the
  nearest (its vertices' squared distances in clip space, summed), each
  used once, nearest pairs first. The game draws most models from one
  vertex list many times (the stage's blocks: the same six lists twelve
  times each in the first battle stage), so the order of the loads would
  pair a block with the next one whenever one is destroyed; the nearest
  pairs each with itself. A pair one of whose vertices moved by more than
  a quarter of its distance from the eye (w), or crossed it, isn't one
  (DozerEncore's test: an object that appeared or was moved, a camera
  cut); a load whose vertices all have w = 1 (an orthographic
  projection, 2D) is never moved; and a frame where more of the loads
  that had a candidate were refused than paired is a cut, and isn't
  blended at all (the frame before is shown until the retrace).
- **The in-between pass** (`host_gfx_between`): the next frame's tasks
  run again from their recorded state, through the same front end and
  back end, each paired vertex's clip coordinates at prev + (this - prev)
  * t before the front end makes the rest of it, so the clip flags, the
  screen position, 1/w, fog, the clipping, culling, CULLDL and the
  triangles' setup are the moved vertex's (as moving the matrices would
  give, for model data that stays put, and it follows vertices the CPU
  writes too). Its loads (matrices, lights, viewports, vertices) are the
  recorded bytes, not RDRAM's (`i_in_load`), and so are its TMEM loads'
  (`i_tex_begin`): by the time a pass runs the game has usually built its
  next frame, and it changes some model data in place, the walls that
  fade between the camera and the player among it (their vertices'
  alpha), and some textures (below). A load is found in the recording as
  the same command (a TMEM load: also from the same texture image, of the
  same size and width; a VTX: also its first vertex's clip coordinates as
  the frame made them, so a list drawn many times finds the same
  instance's), in order, at most 256 on from the last one found, each
  used once (`ISeq`): the pass's moved vertices may take another branch
  at a CULLDL or a BRANCH_Z than the frame did and skip lists the frame
  drew or draw ones it culled. A load the recording hasn't reads RDRAM, a
  VTX it hasn't isn't moved, and the loads after it are found again
  (before, every load after the first that differed read RDRAM and no
  vertex after it moved). It draws into the twin (gfx_gl.c): an image of its own as
  large as the scaled images (multisampled color, primitives and depth,
  resolved at the scale), started from the next frame's picture (which
  its clear covers where it clears) and a far depth; the primitives to
  any other image are dropped. Nothing of the game's is read back or
  written: no RDRAM, no read-back for a texture load (what it read in
  the frame, after the frame's read-back, is the recording's), the images the game
  knows as the frame left them, and the RDP's state, TMEM, the segments
  and the noise's task put back after. The twin is shown in the window
  as the scaled image is.
- **What isn't moved**: texture rectangles (the HUD, the text, the
  menus' and dialogues' pictures) and anything else that isn't a VTX are
  drawn where the next frame has them, and so are texture coordinates,
  colors, texture animations and scrolls (the water), which change at
  the game's rate. The cost is the frame drawn again for each
  in-between image (about 1.1 ms of host time each at 3x widescreen,
  radeonsi: battle's 6000 retraces headless at 144 Hz take 21.9 s against
  5.8 s without).

What doesn't interpolate well: an object whose vertex list is written to
a new address every frame (a double-buffered list) has no candidate and
moves at the game's rate (0.3% of the loads in battle had no candidate,
these among them); objects that appear or vanish show where the next
frame has them for the whole retrace (they pop in at its start instead
of its end); the HUD and text step at 60 a second while the world glides
(the dialogue's text scrolls in steps); a cut the test misses (a camera
moved by less than a quarter of the distance, in a frame that isn't a
cut by the count) is blended; two instances of a model close together
that swap places in a frame (pairing by distance) pair crossed. A
display not faster than 60 Hz gets nothing (the game already shows a
frame every retrace), and the rate is the display's at the start (a
window moved to another display keeps it).

Measured (2026-11-28, us, i386 build, radeonsi, headless):

- **The game sees none of it**: battle's 6000 retraces (`--renderer
  gl-fast --scale 3 --interpolation`, 120 Hz: 5998 in-between images),
  menus' 3000 and story's 12000 (with `--widescreen --display-hz 144`:
  4197 and 16792 images; and story's at 120 Hz) give soft's gameplay
  digest, digest_pools, save and sound (test_refs.json's).
- **Pairing**: of battle's 926,335 vertex loads 99.2% were moved, 0.5%
  refused as too far, 0.3% had no candidate; story's 2,728,760: 99.7%
  moved, 3 frames cuts (its scene changes). Nothing drawn is 2D by its
  vertices: the HUD is texture rectangles.
- **Exactness**: the in-between image at t = 1 is the next frame, pixel
  for pixel (battle at retrace 3000; story at 3000, 4400, 6000, 8000,
  9000, 10500, 11100, 11300, 11400 and 11550, with widescreen at 144 Hz).
  Before the recorded loads (above), story's 10500 differed in 1,044
  pixels of the scaled image behind the HUD's clock: a fading wall's
  top, whose vertices' alpha the game had changed for its next frame
  when the pass reread them from RDRAM (the twin drew the wall
  translucent over the water where the frame hadn't drawn it); and
  11100 to 11550 by a few hundred in the widescreen sides beside the
  stage, which the frame left as the buffer's older frame had them,
  until the sides were made black at a frame's start ("Widescreen"). At t = 0 it is the frame
  shown but for what isn't moved (in the stage, where the camera scrolls:
  0.09% of the pixels against 10% between the two frames).
- **The recorded TMEM loads** (2026-11-28, us, i386, radeonsi): story at
  retraces 1899, 3999 and 4099 (the opening's cage around the captive, a
  texture the game rewrites every frame, and the menus' around 1800 to
  1900) gave an image at t = 1 that differed from the next frame in 317,
  2959 and 2022 pixels of the VI's 640x240 (`--renderer gl`), the pass
  having loaded the texture as the game had rewritten it for the frame
  after; with the recorded loads 0. Comparing the recorded bytes with
  RDRAM's in the passes, story's 12000 retraces had 2231 runs that
  differed (retraces 1799-1916, 1968 and 3996-4125), battle's first 3000
  49 (at 1908), menus' 49. The last bosses' after-image (136 to 141: 120
  LOADBLOCKs of the frame before's color image a frame) reads an image
  nothing redraws before the pass, and was already the next frame at t =
  1; it is with the recording too (each room at retraces 1499, 2499 and
  3499, both renderers). The cost: about 120 to 180 TMEM loads a frame,
  65 to 125 KiB of bytes a frame (205 at most in battle, 282 in 137), the
  two records' buffers 0.4 to 0.9 MiB; host time within the noise
  (battle's 6000 retraces at 144 Hz, `gl`: 19.3 s against 19.45 without
  the recording; `gl-fast --scale 3 --widescreen`: 22.7 against 22.4).
  The pass found 2,455,691 of battle's 2,455,695 TMEM loads in the
  recording (`gl`, 144 Hz) and 5,110,995 of story's 5,112,040; of its VTX
  commands all but 2 (battle) and 708 (story; before the search, after
  the first load that differed nothing moved, and story's passes read
  16,510 matrix, movemem and VTX loads from RDRAM, now 675). The log's
  last lines (`interpolation: TMEM loads kept`, `in the passes`) give
  these.
- **Pacing** (`--realtime`, battle at 144 Hz, retraces 2700 to 3300,
  `PORT_INTERP_LOG` and `port/tools/interp_pacing.py`): 144.1 presents
  a second, every one an in-between image, 6.94 ms apart (sd 0.58 ms, at
  most 9.3); the game time shown against the host's off a straight line
  by 0.014 retraces rms (0.23 ms), 0.069 at most. The same presents
  without the in-between images (each the frame) would be off by 0.28
  rms and 0.52 at most, and 58% of them would show what the one before
  did (the judder of 60 frames on 144 Hz). The same with a window
  (`SDL_VIDEODRIVER=offscreen`, the policy's gl-fast, 3x, widescreen):
  143.9 a second, off by 0.013 rms.
- **eu on a 60 Hz display** (`--display-hz 60`, 50 retraces a second):
  battle's 6000 retraces give soft's digest, digest_pools, save and sound
  (7198 in-between images); in real time (retraces 2700 to 3300) 60.1
  presents a second, 16.66 ms apart (sd 1.02), off a straight line by
  0.014 retraces rms, where without them every sixth present would repeat
  the one before (off by 0.27 rms, 0.44 at most).
- **jp** (2026-11-28, its own extract and i386 build): battle's 6000
  retraces with `--renderer gl-fast --scale 3 --widescreen
  --interpolation --display-hz 144` (14,411 in-between images; of
  1,091,905 vertex loads 1,084,808 moved, 3790 too far, 3307 without a
  candidate, no cuts) give soft's digest, digest_pools, sound and save,
  and the image at t = 1 is the next frame, pixel for pixel, at retraces
  2000, 3000 and 4500 (t = 0 is the frame shown but for 0.06% to 0.11%
  of the pixels).

**The exact path's** (`--renderer gl`, and a window's run with
`--no-scale`; gfx_gl.c's twin, `twin_begin_exact`): the same recording,
pairing and pass, drawn by the exact shader instead of the GPU's
rasterizer. The blend is where gl-fast's is: `--renderer gl` is the HLE
front end's commands drawn by OpenGL, and the HLE front end is the
microcode's arithmetic step for step ("The HLE front end"), so moving a
vertex's clip coordinates as VTX makes them (`gfx_hle_vtx_clip`) is
moving them in the microcode's DMEM right after its transform, before
the clip flags, the viewport, 1/w and fog are made from them; no hook in
rsp.c is needed. (The microcode on rsp.c, soft's front end, has no
interpolation: soft is the headless and deterministic renderer, never a
window's with interpolation.) What differs is the twin:

- **Two images as the exact path keeps them**: a 320x240 color image
  (RGBA8, the coverage in alpha) and a z image (R32UI, the halfword and
  its hidden bits), drawn by the same shader, layers, barriers (or copies,
  or the fetch) and memory reads as the frame's.
- **Started from the images as the frame found them**: while a frame is
  recorded (gfx.c's `gl_rec`), the first time each image is drawn to in
  it, after `img_use` has made it RDRAM's (what the CPU wrote included),
  its texture is copied (`snap_keep`, a blit; a color image and a z image
  a frame, two textures each for the two records). The pass copies the
  next frame's back into the twins, so the frame's own clear, its
  coverage reads and blending see what they saw: at t = 1 the pass is
  the frame, pixel for pixel. Without a copy (none was made) the twin
  starts black and the depth 0.
- **The VI's picture**: the twin's picture is made by the VI's two
  shaders (`gfx_gl_vi_twin`, vi.c's `host_vi_twin`), from the shown
  frame's registers with their origin in the twin (the next frame is a
  320x240 image of the same mode), into a picture of its own (the
  frame's, which `--hash`, screenshots and the window take, is left as
  it was), the gamma dither's noise that of the retrace that will show
  the frame. It is shown at 4:3 as the frame's is. Where the GPU can't
  make it (the VI reading RDRAM outside one of its images, `--vi-raw`,
  `PORT_VI_GPU=0`) there is no in-between image and the frame is shown.
- **Each task of the pass** starts its draw state again
  (`gl_twin_task`: the noise's task is in it but not in the cached raw
  state), for gl-fast's pass too; the primitives to another image, which
  the frame would draw with gfx_soft.c into RDRAM, are dropped.

Measured (2026-11-28, us, i386 build, radeonsi, headless): battle's 6000
retraces (`--renderer gl --interpolation --display-hz 144`, 14,411
in-between images, of 926,335 vertex loads 919,048 moved), menus' 3000
(7196) and story's 12000 (28,830; 3 cuts) give soft's digest,
digest_pools, sound and save; the in-between image at t = 1 is the next
retrace's picture (its screenshot, the VI's 640x240), pixel for pixel, in
battle at retraces 3000, 3500 and 4500 and in story at 3000, 4500 (the
sparkling sphere: the noise), 6000, 8000, 9000, 10500, 11000 and 11500.
The cost: battle headless in 19.2 s at 144 Hz, 16.8 s at 120 Hz, against
5.0 s without (about 1.0 ms of host time an in-between image). Pacing
(`--realtime`, battle at 144 Hz, retraces 2700 to 3300): 144.1 presents a
second, 6.94 ms apart (sd 0.55, at most 8.96), the game time shown off a
straight line by 0.017 retraces rms (0.055 at most), against 0.280 rms
(0.507) and 58% repeated presents without the in-between images; with a
window (`SDL_VIDEODRIVER=offscreen`, no `--renderer`, `--no-scale
--display-hz 144`: the policy's exact `gl` with interpolation) 144.1 a
second, off by 0.020 rms. With interpolation off nothing changes: test.py's
legal, battle and story (soft) and legal and battle (`gl`, `gl-fast`) give
their references, gl_cmp.py's legal and battle are soft's pictures (126
of 126, the digest and RDRAM the same), and gl-fast's pass at t = 1 is
still its next frame exactly (battle at 2999, 3x widescreen). A real
display is untried.

**eu and jp** (2026-11-28, each its own extract and i386 build, the
recorded TMEM loads in): with `--renderer gl --interpolation` and
`--renderer gl-fast --scale 3 --widescreen --interpolation`, eu's battle
(6000 retraces) and story (12000) at `--display-hz 144` and 60, and jp's
battle at 144, give soft's digest, digest_pools, sound and save (eu at
144 Hz: battle 17,275 in-between images, story 34,547; at 60 Hz 7198 and
14,395; jp 14,396). The image at t = 1 is the next frame's, pixel for
pixel, on both paths: eu's battle at 1499, 2999 and 4499 (and 2999 at
60 Hz), eu's story at 3999, 8999 and 10999, jp's battle at 1999, 2999 and
4499. Pacing (`--realtime`, eu's battle at 60 Hz, 50 retraces a second,
retraces 2700 to 3300): `gl` 60.1 presents a second, 16.66 ms apart (sd
0.83, at most 19.0), the game time shown off a straight line by 0.013
retraces rms (0.045 at most); `gl-fast --scale 3 --widescreen` 60.1 a
second (sd 1.00 ms), 0.016 rms (0.075); without the in-between images
both 0.27 rms, every sixth present the one before (16.7%).

**The twin's sides** (gl-fast widescreen): the twin starts from the
frame's scaled picture, and its sides are now made black first, as a
frame's are at its start (`target`): jp's title at retrace 1999 (in
battle's script) was at t = 1 the frame but for the sides, 188,856
pixels of 920,160 lighter (a full-screen picture's translucent bars
drawn again over the frame's own bars, not over black), now 0. What is
left: where a primitive covers a pixel only in part, the twin blends it
over the frame's own picture, not the image as the frame found it (us's
title at retrace 599: 218 pixels, a column at the picture's right edge,
by 4 at most; the exact path's twins start from the images as the frame
found them).

**gl-fast at 1x** (`--renderer gl-fast --interpolation`, the fragment
lists: OpenGL 4.3): its images are the exact path's (the color image
RGBA8 with the coverage, the z image R32UI) and the fragment lists'
replay writes into whichever are attached, so the exact path's twin
serves as it is: the snapshots of the images as the frame found them,
the twins, the VI's picture of the twin (gfx_gl.c's `TWIN_EXACT`).
Battle and story at 144 Hz give soft's digest, digest_pools, sound and
save (14,396 and 28,790 in-between images; battle 23.2 s headless), and the image at t = 1 is
the next frame's in battle at 2999, 3499 and 4499 and story at 3999,
10499 and 11499. The window's policy never takes it (`--no-scale` is the
exact `gl`). Without the fragment lists (OpenGL before 4.3,
`PORT_GL_LIST=0`) gl-fast at 1x is multisampled at 1x and has no
interpolation: its twin would be the scaled one at a scale of 1,
untried. Review strips (scratch/interp-exact/ in the main checkout, the
VI's pictures at t = 0, 1/4, 1/2, 3/4, 1): battle_2999_strip.png,
battle_3499_strip.png, story_4499_strip.png (the camera panning across
the sphere room), story_10999_strip.png, story_11499_strip.png.

Review pictures (scratch/interp/ in the main checkout): `PORT_INTERP_SHOT=N[,N...]:PREFIX`
writes, at retrace N, the in-between images at t = 0, 1/4, 1/2, 3/4 and
1 as PPMs (scaled, as `PORT_GL_HI_DUMP`; on the exact path the VI's
pictures, which the screenshot at retrace N + 1 is at t = 1): the stage's camera scrolling
(story11550_strip.png, story11550_crop.png: the frame, the three
in-between images, the next frame), battle's players and fire
(battle3000_strip.png).

The RDP's side is in integers, as the RDP computes it. A triangle is
drawn from its command as the RDP walks it (`rdp_tri` in gfx_soft.c, after
parallel-rdp, MIT; NOTICES.md): the span of each scanline from the three
edges at its four subscanlines (x in eighths of a pixel, the scissor
there), eight coverage samples a pixel, the attributes at the major
edge's start stepped down the edge and across the span, the partly
covered pixel's centroid correction, z with the RDP's dz, and the
perspective divide with the RDP's reciprocal table. Then texture
coordinates in s10.5 through the tile's shift, clamp (from the shifted
coordinate's 10.2 against the tile's end), mask and mirror, the
three-point filter, the combiner's `((a - b) * c + (d << 8) + 0x80) >> 8`
with its 9-bit clamp, the blender, the dither (magic square or Bayer, the
color's and the alpha's), and the z-buffer as the RDP keeps it in the z
image (18-bit depths squeezed into 14 bits with an exponent, the slope dz
in the low two bits and the hidden bits). Rectangles in one and two
cycles are the edge walker's too (a triangle command with upright edges,
as the RDP draws them), so that one at a quarter pixel gets its edges'
coverage; fill and copy modes write whole pixels.

**Coverage.** The RDP keeps a pixel's coverage in memory: three bits, a
16-bit color's low bit and two of RDRAM's hidden bits (its bytes are 9
bits on the N64, and only the RDP sees the ninth; the z image keeps two
bits of dz there). The port has them for its 8 MiB (`hidden` in gfx_soft.c, a
byte a halfword; those the RDP never wrote follow the halfword's low bit,
as in angrylion). A pixel's coverage is how many of its eight samples
the primitive covers (without AA_EN it is drawn only if the first is
in), CVG_X_ALPHA multiplies it by alpha, ALPHA_CVG_SEL makes it the
alpha. The depth test (`z_test`, after parallel-rdp) takes it with the
memory's: a pixel blends (antialiasing, the memory's coverage the
blender's second alpha, through its shifts by the two slopes and its
divider) only if the two add up to less than 8 and it isn't in front of
what is there by more than the slopes; an opaque surface's pixel up to
the slopes behind passes only then too, and interpenetrating ones lose
coverage by depth. CVG_DST writes the clamped sum, or the pixel's own
less one when it didn't blend (clamp), the sum's low three bits (wrap),
full (zap) or the memory's (save); COLOR_ON_CVG keeps the memory's color
until the sum reaches 8. So edges blend with what is behind them by how
much of each was drawn, and the shadows (color on coverage, wrapping)
and the title's PRESS START (a rectangle at a half pixel) draw as on the
N64.

**Against a reference.** `port/tools/gfx_ref.py` compares the port's
pictures with an accurate renderer's: angrylion-rdp-plus (the RDP) and
cxd4's RSP interpreter running the game's own microcode (F3DEX.NoN 1.21
from the task). Neither is part of the port or of this repository
(angrylion is under the MAME licence); `port/tools/gfx_ref/build.sh DIR`
fetches both at pinned commits and builds `DIR/gfxref`
(`port/tools/gfx_ref/gfxref.c` and `rsp_glue.c`: the task through the RSP
until it breaks, the RDP's commands as it sends them). To keep the
comparison free of timing, it is per task: with `PORT_GFX_REF=FROM:TO:DIR`
the port writes each graphics task of those retraces as the N64 would
have it in RDRAM (the low 8 MiB `port_rdram` as the task finds it, the
high 8 MiB the display lists, vertices, matrices and viewports in the
N64's order with segments resolved, the textures it loads from host
memory, and the microcode), the RDP's state at the task's start as a list
of RDP commands, and what the port drew, each memory followed by RDRAM's
hidden bits (the coverage, which carries from task to task; build.sh
gives angrylion's copy two functions for them); gfxref runs the same task
from the same memory, and gfx_ref.py compares the images the task drew.
A difference is that task's alone, whatever the frames before it did.

```
port/tools/gfx_ref/build.sh scratch/port-gfx/ref   # once (curl, cc)
GFXREF=scratch/port-gfx/ref/gfxref port/tools/gfx_ref.py run build-port [--screen NAME ...] [--out DIR]
port/tools/gfx_ref.py list                          # the screens
```

`run` plays each screen's scenario (test.py's input, warp and save) to
the screen's retrace and prints, per task, first its RDP commands: the
port writes those its RDP took (`TASK.cmd`, the microcode's and the
display list's own, one line each) and gfxref those the microcode sent
on cxd4 (`GFXREF_CMDS`), and gfx_ref.py gives how many differ (the
images' addresses aside) and the first that does. Then, per image, the
pixels that differ, those by more than one step of a 5-bit channel, the
largest channel difference (of 255) and the pixels whose coverage differs
(`cvg`: a 16-bit image's low bit and hidden bits); for the z image the
depths that differ, by more than one step, and the largest difference
(of 16384). It writes the
port's, the reference's and the difference's PNGs in `--out`
(`scratch/port-gfx/out` by default). A jp build gives jp's screens.

us, 2026-11-16, the framebuffer each screen's task drew (pixels that
differ of 76800 / by more than a 5-bit step / largest difference) and its
z image (depths that differ / largest), the renderer before this check
and after, and (2026-11-20) with the microcode on the RSP interpreter,
when every task's RDP commands, all 20 screens', are the reference's
word for word:

| screen | before | after | microcode | z before | z after | z microcode |
|---|---|---|---|---|---|---|
| legal | 3341 / 3128 / 255 | 21 / 0 / 9 | 21 / 0 / 9 | 0 / 0 | 0 / 0 | 0 / 0 |
| fade-legal | 3228 / 2865 / 165 | 18 / 0 / 9 | 18 / 0 / 9 | 0 / 0 | 0 / 0 | 0 / 0 |
| hudson | 41328 / 32336 / 206 | 18169 / 3366 / 206 | 1 / 1 / 83 | 39734 / 12358 | 32116 / 12358 | 0 / 0 |
| fade-white | 40340 / 17595 / 123 | 13715 / 684 / 115 | 0 / 0 / 0 | 39784 / 12358 | 32010 / 12358 | 0 / 0 |
| title | 52422 / 19876 / 255 | 973 / 938 / 214 | 973 / 938 / 214 | 0 / 0 | 0 / 0 | 0 / 0 |
| fade-title | 55920 / 20725 / 49 | 0 / 0 / 0 | 0 / 0 / 0 | 0 / 0 | 0 / 0 | 0 / 0 |
| fade-files | 62096 / 38213 / 132 | 0 / 0 / 0 | 0 / 0 / 0 | 0 / 0 | 0 / 0 | 0 / 0 |
| fade-opening | 61078 / 30623 / 157 | 25453 / 2623 / 157 | 1917 / 1428 / 123 | 68567 / 10590 | 22547 / 1569 | 1508 / 1392 |
| files | 62434 / 40143 / 181 | 26204 / 3402 / 181 | 2011 / 1481 / 165 | 68567 / 10590 | 23120 / 1569 | 1774 / 1392 |
| modes | 61029 / 47914 / 255 | 26522 / 6063 / 255 | 1173 / 846 / 247 | 68781 / 11140 | 39320 / 581 | 1265 / 151 |
| opening | 62974 / 30994 / 107 | 19606 / 1615 / 107 | 2066 / 1342 / 83 | 68567 / 10590 | 22498 / 1569 | 1589 / 1392 |
| worlds | 60877 / 47734 / 255 | 26274 / 6155 / 255 | 1282 / 958 / 247 | 68781 / 11140 | 39322 / 739 | 1352 / 195 |
| stage1 | 44814 / 36284 / 255 | 17250 / 5060 / 255 | 1357 / 870 / 255 | 32965 / 10596 | 18303 / 10596 | 927 / 10048 |
| stage1b | 42998 / 32960 / 255 | 15494 / 4695 / 255 | 1658 / 1079 / 255 | 33534 / 10596 | 18752 / 10596 | 1069 / 10048 |
| battle-menu | 56828 / 23287 / 255 | 18264 / 1815 / 255 | 2512 / 1462 / 255 | 68781 / 8661 | 31943 / 458 | 3075 / 300 |
| battle | 57446 / 24778 / 255 | 18398 / 1924 / 255 | 2398 / 1405 / 255 | 68781 / 8661 | 31385 / 458 | 3004 / 300 |
| battle-late | 56478 / 21886 / 255 | 17654 / 1478 / 239 | 2090 / 1306 / 239 | 68781 / 8661 | 31674 / 458 | 2753 / 300 |
| red-mountain | 58860 / 17720 / 49 | 23155 / 113 / 49 | 0 / 0 / 0 | 68781 / 9774 | 61128 / 9 | 0 / 0 |
| boss | 42890 / 17280 / 247 | 17023 / 1617 / 239 | 1215 / 789 / 190 | 55110 / 10144 | 17521 / 10140 | 930 / 22 |
| battle8 | 55855 / 31635 / 255 | 20070 / 3159 / 255 | 2169 / 1511 / 255 | 64514 / 10246 | 28460 / 10247 | 2251 / 10232 |

jp (its own timing: the same retraces are other screens; 550 is the
file select, in jp's text; with the microcode, every task's RDP commands the
reference's too):

| retrace (screen name) | before | after | microcode |
|---|---|---|---|
| 200 (legal: the Hudson logo) | 51737 / 2320 / 50 | 0 / 0 / 0 | 0 / 0 / 0 |
| 420 (hudson: the title) | 54486 / 21629 / 255 | 0 / 0 / 0 | 0 / 0 / 0 |
| 550 (title: the file select) | 59205 / 30135 / 255 | 42 / 42 / 239 | 7 / 7 / 222 |
| 1400 (files) | 61680 / 36972 / 132 | 20470 / 2328 / 132 | 1873 / 1276 / 99 |
| 1700 (modes) | 58550 / 38769 / 132 | 17296 / 1685 / 140 | 1107 / 649 / 124 |
| 2600 (opening) | 61035 / 9460 / 24 | 5583 / 143 / 24 | 1107 / 47 / 16 |
| 4000 (worlds) | 59878 / 46119 / 255 | 26268 / 6141 / 255 | 1488 / 1184 / 247 |
| 6000 (stage1) | 44961 / 36458 / 255 | 17523 / 5237 / 255 | 1543 / 1047 / 255 |
| battle-menu | 57013 / 23561 / 255 | 17989 / 1653 / 255 | 2233 / 1322 / 255 |
| battle | 56803 / 23067 / 255 | 17746 / 1478 / 255 | 2064 / 1264 / 255 |
| boss | 47512 / 17627 / 132 | 11509 / 846 / 140 | 813 / 405 / 107 |

With the microcode the RDP got the same commands as on the N64, and
what was left was the coverage the RDP keeps in memory: run with a
reference that marks every pixel it drew partly covered (a trace build of
gfxref), the differences were all at such pixels but 0 to 10 a screen
(blends over the coverage in memory): edges, the shadows and clouds
(their alpha as their coverage) and the title's PRESS START. Before the
microcode, the port's float vertices and setup left most 3D pixels a step
off and edges a quarter pixel off; and two RDP rules found on the way
(the texture clamp from the shifted coordinate against the tile's end,
the coverage times alpha with the combiner's rounding) took the remaining
non-edge differences out. No screen draws into another color image (the
screen captures read the framebuffer back on the CPU), and the fades are
blended rectangles, matched above.

With the coverage (2026-11-21, "Coverage" above; and the rectangles
through the edge walker, the blender's divider and shifts, the alpha
dither, Bayer's matrix as the RDP has it), every image of every task of
gfx_ref.py's 20 screens is the reference's, in us, eu and jp (at their
own timing; jp's are the 11 above and 9 more): no pixel's color, depth
or coverage differs (`0 / 0 / 0`, z `0 / 0`, cvg 0). Before it, us's
differed as in the microcode columns, and jp's by up to 2939 pixels and
2969 depths a screen. It costs a seventh more: us's battle, 6000
retraces, 97 s against 85 s before (i386, a busy machine).

**The VI.** What is shown is the VI's picture, made as the VI makes it
(port/host/vi.c, after parallel-rdp's VI, MIT) from its registers as
libultra sets them (port/src/ultra.c: the mode, osViSetSpecialFeatures'
bits, the origin, osViBlack). The game picks NTSC's LAN1 (PAL's in eu)
and turns the gamma off, the gamma dither, the divot and the dither
filter on, which takes the antialiasing to its mode 0 (VI_CONTROL
0x13016). Per pixel it fetches, the VI reads its coverage (the RDP's
hidden bits): a partly covered one is moved towards the second lowest
and second highest of each channel among its fully covered neighbours
(those diagonal to it, and two pixels away on its line), by what wasn't
covered; a fully covered one gets back the low bits the RDP's dither
took (each channel's 5 bits << 3, plus one for each of its eight
neighbours with more, less one for each with less). The divot filter
takes the median of three pixels on a line where one of them is partly
covered. Then the scale (x 0.5: each pixel and the half way to the
next), 8 pixels blanked on the left and 7 on the right, and the gamma
dither (one step of noise; a hash of the pixel and the retrace, the
N64's own sequence being unknown). The picture is a field's scanout:
640 by 240 lines (NTSC: the image from line 1, 237 lines) or 288 (PAL:
the same image from line 25, as eu shows it on a PAL set), shown at 4:3
(screenshots: each line twice). `--vi-raw` shows the color image as it
is, as before (and hashes it so: the old references).

`gfx_ref.py run` compares it too: with `PORT_VI_REF=FROM:TO:DIR` the
port writes, at the screen's retrace, the VI's registers, RDRAM and its
hidden bits, and its picture; `gfxref --vi` gives angrylion's VI's
picture from the same (its whole scanout, uncropped). The gamma dither
is off in both (each one's noise is its own). Every screen of the 20, in
us, eu and jp, is the reference's picture exactly (0 pixels differ).
Before it, the color image as it was shown (each channel's 5 bits to 8
by repeating its top bits, no filters), placed where the VI places it,
differed from the reference's picture (us) in about 9,900 pixels of the
legal screen's 153,600 (3,700 to 4,100 by more than a 5-bit step) and
105,000 to 140,000 of every other screen's (9,500 to 67,000 by more than
a step: the half-way pixels of the scale, the edges); the rest of the
difference is the low bits (the VI's channels are 5 bits << 3 and the
dither filter's restore, not the top bits repeated). The picture is
made only when it is shown, hashed or written; with `--hash` (test.py)
that is every retrace: us's battle, 6000 retraces, 153 s against 139 s
with `--vi-raw` (i386, the two at once on a very busy machine), about
2.5 ms a picture there. With `--renderer gl` the GPU makes the same
picture ("The OpenGL renderer"), and `PORT_VI_REF` writes the GPU's: with
it, too, every screen of the 20 in us is the reference's picture exactly
(2026-11-27).

**The GBI census.** What a renderer other than the microcode's (a GPU's,
from the display lists) must do, counted over the runs:
`port/tools/gbi_census.py run BUILD OUT` plays test.py's seven
scenarios, the 77 `PORT_WARP` stages and 75:18, and monkey runs (the
attract demos, the menus' monkey, the eleven bosses, battle stages 144
and 151; seed 1), each with `PORT_GFX_CENSUS=FILE` (port/host/gfxcensus.c:
gfx.c names each command, each primitive's kind, cycle type, combiner
and other modes, each tile it samples, each TMEM load and where it reads,
each image, and counts them) and `PORT_FB_WATCH` (below); `report OUT`
gives the tables (`--md` as Markdown), `fbwatch OUT --build BUILD` the
framebuffer's other users. us, 2026-11-21: 101 runs, 598,875 graphics
tasks (jp the same 101: 598,839 tasks, the same answers below but for
three keys, a tile size and two combiner/mode pairs; eu's 23 scenario and
monkey runs nothing us lacks):

| what | found |
|---|---|
| microcode | F3DEX.NoN 1.21 in every task; LOAD_UCODE never (no S2DEX, no line microcode; the ROM has no other graphics microcode) |
| RSP commands | MTX, MOVEMEM (VIEWPORT, L0-L2 once a task), VTX (3 to 32 vertices), DL (calls only), TRI1, TRI2, CULLDL (42% culled), ENDDL, POPMTX, MOVEWORD (SEGMENT, LIGHTCOL every object, FOG, NUMLIGHT, CLIP, PERSPNORM), TEXTURE, SETOTHERMODE_H/L, SET/CLEARGEOMETRYMODE; MODIFYVTX (RGBA only) in the opening (scene 26) alone, 8,960 times. Never: BRANCH_Z, LINE3D/LineW3D, LookAt, a DL branch, RDPHALF outside texture rectangles |
| geometry modes | ZBUFFER, SHADE, SHADING_SMOOTH and LIGHTING always; CULL_BACK but on the attract title's pictures (0.03% of the triangles); FOG on 14% of the vertices (64 fog ranges, some stages moving theirs every frame); TEXTURE_GEN (not linear) on 2.8%, with the microcode's default LookAt (the lists never set one); no LOD |
| cycle types | 1-cycle for every triangle and texture rectangle; fill for the clears (every frame the z image, and the color image); 1-cycle fill rectangles (the fades, PRIMITIVE through the blender). Never 2-cycle, never copy mode |
| combiners | 13: MODULATEIDECALA, DECALRGBA, SHADE (as `0*0+SHADE / 1`), HILITERGBA (with texgen), MODULATEIA, PRIMITIVE, DECALRGB, and TEXEL0 with ENV, PRIM or SHADE alpha |
| render modes | 31 (other modes and blender): AA_ZB_TEX_EDGE (65% of the 117 million primitives), AA_TEX_EDGE (texture rectangles), fog (FOG\*A_SHADE + IN\*1MA, 1-cycle), the shadows' and clouds' IN\*A_FOG + MEM\*1MA with CVG_X_ALPHA, ALPHA_CVG_SEL, COLOR_ON_CVG and wrap, AA_ZB_XLU_SURF/DECAL, CLD_SURF (the after-image), alpha compare on some; texture filter bilinear (some rectangles point), TLUT RGBA16, perspective, RGB dither magic square, no alpha dither |
| textures | CI4 and CI8 (LOADBLOCK as 16b, LOADTILE as 8b) with RGBA16 palettes (LOADTLUT), IA8, RGBA32, RGBA16; one tile (0), one level; wrap, mirror and clamp on each axis, masks to 128 texels, no shifts. Texture rectangles 1:1 or scaled (never flipped) |
| images | the color images at 0x100000 and 0x125800 (RGBA16 320, double-buffered) and the z image at 0x200000; nothing drawn anywhere else. Scissor the screen, (8,6)-(311,233) and the attract pictures' shrinking rectangles |
| from a framebuffer | the after-image: LOADBLOCKs of the other color image (below), in the last bosses (136-141) and the attract demos; nothing else loads from a color or z image |

So against the design: one microcode, F3DEX 1.x's command set less
BRANCH_Z, LINE3D and LOAD_UCODE (never sent), nothing 2-cycle, no copy
mode, no LOD; CULLDL and fog are the culling and the blending a GPU
front end needs; the one render-to-texture is the after-image's read of
the previous frame.

**The framebuffer's other users.** With `PORT_FB_WATCH=FILE`
(port/host/fbwatch.c, Linux x86) the pages of the color and z images the
RDP drew to in the last 60 retraces are inaccessible between graphics
tasks; each access faults, is recorded (the instruction, the call chain,
the offset) and stepped with the page open. Over the same runs (us and
jp; eu's scenarios and monkey) the only CPU accesses are reads, by one
pair of functions; nothing between tasks writes a color image or touches
the z image. With the sources, the uses a GPU renderer has to serve:

| where | what | when | hook |
|---|---|---|---|
| B11F0.c func_80296D4C (from func_80297114, ZeroJump 0x3103 func_8029750C) | the end of an attract demo: copies the shown color image, 320x240 halfwords \| 1, into the full-screen picture (a "64" RGBA16 image, D_802B03C0[4]), which then shrinks 40 frames as a texture | the attract demos' four stages (56, 80, 88, 41; `m_attract`, `m_menus`) | readback |
| B11F0.c func_80296C10 | then copies the 148x111 at (86,72) of the shown image, where the shrunk picture was drawn (the RDP's filtering of it), into the demo's picture D_802B03C0[i], shown on the title afterwards | the same | readback |
| AFBF0.c func_802957C0 (func_8029670C, func_80295B80; ZeroJump 0x3000, 0x3003) | the credits: each room's shot copied as above into a 320x240 picture the names scroll over | the credits after the last boss (not reached by the runs: scenes 92 and 97 with sub-mode 16 are warp artefacts) | readback |
| 412F0.c func_80226E4C(1) | the accessor all three read through: `D_80100000[D_802A5388 ^ 1]`, the image last shown; they first stop the task submission with func_80226E40(0) (412F0.c's frame end then submits no graphics task) and wait 8-10 retraces | | the readback point: the shown image into port_rdram |
| 412F0.c func_80226E84 with D_8029F5F8 (func_802276D4(1), ZeroJump 0x2202; alpha func_802276C8, 0x2203) | the after-image: the frame's list ends with 120 LOADBLOCKs of the previous color image (`D_80100000[cur ^ 1]`, two lines each, RGBA16) and texture rectangles of it over the new one, `TEXEL0 / PRIM` alpha (0x40 in the attract's, 0xBF in 136's), CLD_SURF | the last bosses' overlays (ovl_13_01 to ovl_15_02: 136-141), the attract capture's shrink (B11F0.c), ovl_0A_05's func_ovl0A_05_800446AC, ovl_0B_04's (never run) | texture from the previous framebuffer (SETTIMG into a color image) |
| port/host/vi.c | the VI: the shown image and its coverage (hidden bits) | every retrace | the output stage |

func_80280814 (9A5F0.c) writes a "64" image too, but from the font (a
text slot), not from a framebuffer. The fades are fill rectangles in
1-cycle mode, the shadows and PRESS START coverage blends in the
RDP's own memory, both inside the tasks.

### Audio

libaudio is DozerEncore's port of Blast Corps' library (port/libaudio),
with the calls this game makes that Blast Corps doesn't (extra.c: the
compressed-sequence player's channel calls, the synthesizer's) and the
sound player (sndplayer.c). The RSP's audio microcode is aspmain.c, the
game's own aspMain written out in C and the same to the bit ("The
microcode, in C" below), or with `--audio lle` the microcode itself on
the RSP interpreter (asp_lle.c, "The microcode, low level" below): the
two give the same sound, byte for byte. The AI's buffers go to SDL or
`--wav`.

This game's libaudio is 2.0I's (docs/LIBULTRA.md), Blast Corps' older.
Their C (src/libultra/audio against DozerEncore's
blastcorps/src/libultra/audio) is the same, but for formatting, in the
sequence players, the compact sequences, the loaders, the resampler, the
buses, the events and the heap, which DozerEncore's oracle found the
port's exact against. What differs, and the port now does as 2.0I:
- **The envelope** is exponential (env.c's `_getRate`: the factor the
  volume is multiplied by every 8 samples, (target / volume)^(8 / n),
  16.16, by rww's table-and-squaring approximation; `_getVol` where a ramp
  got to), and so is 2.0I's aspMain's envelope mixer: a volume a sample,
  the first block's eight from the volume to the volume times the rate in
  eighths, each block after it the last block's times the rate, each
  clamped at the target ("The microcode, in C"). Blast Corps' were
  linear: the music was 0.7 to 1.3 dB too loud.
- **The sound player** (sndplayer.c, which Blast Corps has none of) as
  2.0I's: a sound's volume is the game's (at first its `sampleVolume`
  out of 127, times 0x7FFF) times the envelope's attack or decay volume
  out of 127, and the synthesizer squares it (the port's squared it
  twice: the logos' effects were 13.5 dB too quiet); the voice starts
  silent and ramps to it; the decay and release times are divided by the
  pitch; the end drops the sound's pending events.
- **Hudson's `alSynStartVoiceParams`**: every voice centred while bit 0
  of `D_8001C4B0` is set (the options' mono); `paramSamples` aligned to
  16 after the clients ran; the chorus rate's formula (unused: this
  game's reverb has no chorus).

- **The AI** (port/host/audio.c): `osAiSetFrequency(32000)` gives the
  divider libultra would (1521: 32006 Hz; eu 1552: 31995 Hz), and the
  two-deep DMA queue drains at that rate on the same clock as the
  retraces and timers (DozerEncore's), so `osAiGetLength`, which 85A10.c's
  audio thread sizes each frame by, reads what it would on the hardware:
  528 or 544 samples a retrace, 533.4 on average (640 in eu, at 50 Hz).
  It read 0 before, and every frame was the most, 640 (20% too much
  sound: in real time SDL's queue cap dropped buffers).
- **The page's sound** (audio.c, DozerEncore's `AudioWorklet`, 2026-12-03).
  It went through SDL's WebAudio, a `ScriptProcessorNode` whose callback
  runs on the page's thread (it waits while the loop holds the thread)
  and which SDL fed at 48 kHz, resampled there; and the game makes sound
  on the page's clock (`performance.now`), the device plays on its own,
  so a queue drifts dry or full. Now each buffer the game queues is
  posted, as s16, to a worklet on the browser's audio thread, which plays
  it from a ring of its own (floats; 1 s), in an `AudioContext` at the
  DAC's rate, 32006 Hz (eu 31995), which Chromium allows (the browser
  resamples; otherwise the worklet would). It steers the queue's low
  points (the lowest level in each 128 ms, averaged over about a second)
  to 30 ms: while they are more than 5 ms off, up to 0.5% faster or
  slower (Catmull-Rom), otherwise the samples as they are (after a
  correction it creeps a ten-thousandth fast to the next whole sample).
  Run dry, it is silent until 40 ms are queued; over 250 ms (a hidden
  page) it drops all but 40. Without a secure context (plain HTTP from
  another host than localhost) there is no `AudioWorklet` and the sound
  goes through SDL as before (1024-sample buffers now, 512 before), as
  with `PORT_AUDIO_SDL=1`. `PORT_AUDIO_SKEW=X` plays X times as fast as
  the game makes sound and `PORT_AUDIO_TARGET=MS` moves the target (tests,
  through `?env=`). The native and node builds, `--wav` and the headless
  runs are as they were (us's 1,500 frames' `--wav` the same file,
  native x86-64 and node, before and after).

  Measured with `port/tools/web_audio.mts` in headless Chromium 158 on
  Linux (muted; SwiftShader), us, 60 s from the legal screen through the
  opening and the attract demos, counted from 15 s on:
  - Headless Chromium's device takes the worklet's output 42 ms at a
    time (10 quanta at once; `outputLatency` 112 ms), and takes 0.2-0.3%
    more than the page's clock gives (the correction settles at ×0.997).
    With DozerEncore's 20 ms target the lowest level touched 0 a few
    times a minute (11 underruns, 158 ms silent, in 45 s): the low points
    swing by about a buffer with the beat between the game's buffers (a
    retrace apart, in bursts at the page's turns) and the device's
    pulls. With 25 ms: 0 to 8 underruns a run (up to 56 ms silent); with
    30 ms: none in three runs, the lowest level 6-24 ms, 45-56 ms queued
    on average.
  - These with `PORT_NO_DRAW=1`: the game at full speed, the page's
    thread its logic and its sound. With the device 0.1% fast or slow
    (`PORT_AUDIO_SKEW=1.001`, `0.999`; the 25 ms target) 0 underruns and
    1 (2 ms); with the page's CPU throttled 2x (CDP) 0 in 30 s. eu (50
    Hz, 640-sample buffers, the context at 31995 Hz): 2 underruns of 1-4
    ms in 45 s, the rest as us. On a loaded machine (load average 8-12:
    other builds) the page itself stalls for 100-1000 ms now and then,
    and those are silent whatever the queue (2 and 12 underruns, 5 and
    485 ms, with the skews at 30 ms).
  - Recorded beside the destination (a second worklet) and compared with
    the same run's `--wav` (`port/tools/web_audio_cmp.mts`): where no
    correction runs the output is the game's samples exactly (19% of us's
    30 s, 49% of eu's 60 s; 22-37% is the game's own silence), and the
    corrected stretches follow them continuously (the sound 33 dB over
    the residual against the samples interpolated at the best offset,
    the worst window 17 dB; a jump or a gap would be near 0).
  - Through SDL, at full speed the `ScriptProcessorNode` ran late 0-2
    times every 5 s, with no gap in what it played: headless Chromium's
    112 ms of output latency hides it.
  - **With the soft renderers the game itself is slow in the page**
    (`--renderer soft` and `hle-sw`: 80-90% of real time on the legal
    screen, 30-55% from the opening on), and then the game makes less
    sound than real time: 528 samples every other retrace (the AI's
    queue empty at each, `-v -v -v`), so any output runs dry, about half
    the time silent, through the worklet or SDL alike. The page's
    retraces and its pictures still come 60 a second; the thread was 68%
    idle in a profile of `hle-sw` (the rest the RDP: `rdp_tri`, the span
    rows, the texels), and a longer turn for the loop (12 ms to 40)
    changed nothing. That is the renderer's (gl-fast on WebGL 2), not
    the sound's.
- **The microcode, in C** (port/host/aspmain.c, the default, `--audio
  hle`): each command is the microcode's routine (its text `D_8029E750`,
  read from its disassembly) written out: the same vector operations, in
  the same order, on the same 32 registers of eight lanes, the 48-bit
  accumulators and the flags (rsp.c's arithmetic, which is cxd4's: the
  products, the clamps, VSAR, the saturating adds with their carries, VGE
  and VCL), the same loads and stores in a 4 KiB DMEM of big-endian bytes
  (the microcode's data at its start at each task, as rspboot loads it;
  the SETBUFF and SETVOL values at 0x360, the codebook at 0x4C0, the state
  scratch at 0xF90), the same DMAs (8-byte units, wrapping) for the state
  blocks it keeps in RDRAM, in its own layout. Only the scalar unit's
  bookkeeping is the host's: the command list isn't copied into DMEM, and
  the segment table and the loop address are host pointers. The registers
  and flags carry from command to command and start each task at zero,
  DMEM as the last audio task left it, as on the interpreter. What the
  microcode does that rsp-hle's arithmetic (aspmain.c's before,
  2026-11-27) didn't:
  - MIXER: VMULF the destination by 0x7FFF, VMACF the source by the gain:
    (2·d·0x7FFF + 2·s·g + 0x8000) >> 16, saturated (rsp-hle d + (s·g >>
    15), truncated), 16 samples at a time;
  - RESAMPLE: each lane's position and phase from the pitch in 16.16
    (VMUDM, VMADN on the lane offsets), each of the four taps' products
    rounded (VMULF), added in pairs with saturation (VADD), the state (the
    phase, the next four samples, and for A_LOOP the 16 aligned bytes
    around them) where it leaves off;
  - POLEF: the response to an input sample times the gain (VMUDM: table
    times gain·4 >> 16), written back over the codebook's second half in
    DMEM; the input times the gain in the same 48-bit sum as the history
    and the earlier samples, shifted left 2 before its high half is
    taken;
  - ENVMIXER: the ramp above (16.16 volumes, VMUDL/VMADM/VMADN/VMADH by
    the rate), VGE going down and VCL going up for the target, the gains
    the volume times the dry and wet amounts (VMULF, rounded), the mix as
    MIXER's; without A_AUX the wet sends go to the scratch at DMEM 0xFE0;
  - ADPCM, as before but for a header's scale above 12, which is 12's
    (the nibbles are shifted only by up to 12: none in the scenarios);
  - CLEARBUFF, DMEMMOVE and INTERLEAVE in 16-byte units (DMEMMOVE
    overlapping as it reads 16 and writes 16), LOADADPCM's count to 0x4C0
    as it is.

  0.21 ms a task on i386 (0.15 x86-64; us's battle, under the same load
  as the interpreter's 0.87 and 0.76 ms; rsp-hle's arithmetic was about
  0.03 ms).
- **Checked against mupen64plus** with its LLE RSP plugin,
  mupen64plus-rsp-cxd4 (at the commit gfx_ref takes, built as a plugin
  from its projects/unix Makefile and given to `emu_digest.py --m64p DIR`
  as DIR's `mupen64plus-rsp-hle.so`, beside the system's core: its audio
  lists run on cxd4's interpreter, since the plugin sends none to the
  audio plugin): `port/tools/emu_digest.py V OUT --m64p DIR --wav W`
  records what the game gives the AI (tools/src/m64p_audiodump.c, an
  audio plugin; `W.log` has each buffer's retrace and length), the port
  replays the digest (`PORT_SEED=0x1997 --replay OUT --wav`) with
  `PORT_REPLAY_LAG=1`, and `port/tools/wav_cmp.py W PORT.wav` compares:
  RMS a second, correlation a half-second window at the best lag
  (followed through the run), the windows' spectra; and sample by sample,
  equal and within 1 by quarter-second windows at the best lag (the
  audio-lle scratch's lagexact.py). `PORT_REPLAY_LAG=1` makes the game's
  thread wait (spinning) at each read of the pads until the retrace the
  digest's read was at, so the port lags as mupen64plus's run did and its
  audio frames fall on the same game frames; without it the game is the
  same (the digest is) but the sound per frame isn't. us's menus (4000
  retraces, 2026-11-27): the RMS a second 0.06 dB apart, window
  correlation median 1.0000 (min 0.9786), the residual median -78.5 dB,
  the spectra median 1.0000 (min 0.9995); sample by sample 57.8% equal and
  87.6% within 1 (`--audio hle` and `lle` the same file). Against
  mupen64plus's HLE plugin, rsp-hle, whose rounding aspmain.c had before
  (its own run of the same retraces): 0.8% equal, 1.7% within 1, the
  residual -45.2 dB; with that aspmain.c it was 29.0% equal, 72.7% within
  1, -74.7 dB, and 0.8%, 1.7%, -45.1 dB against cxd4's run. What is left
  against the emulator is the frames' timing: the sound effects start up
  to three retraces off from the music, against mupen64plus (where in a
  lagging frame the game asks for them: its work takes no time in the
  port), so windows with both correlate 0.3 to 0.99 (us's battle median
  0.76). The two emulator runs aren't comparable sample by sample with
  each other: the LLE RSP takes longer and the game's frames fall
  otherwise (3,514 reads of the pads against 3,509).

  Before, against rsp-hle (2026-11-21, i386, with rsp-hle's rounding,
  found by output: which operation rounds moved the silence's level, -10
  with the reverb's feedback, from -15 to +2):

  | scenario | RMS a second, mean difference | window correlation | spectra |
  |---|---|---|---|
  | us menus (4000 retraces) | 0.06 dB | median 1.0000, min 0.9993 | 1.0000 |
  | us story (16000) | 0.17 dB | median 0.9963 | median 1.0000 |
  | us battle (8000) | 0.15 dB | median 0.76 | median 0.9997 |
  | eu battle (8000) | 0.30 dB (0.99 before the oracle) | median 0.74 | median 0.9991 |
  | jp menus (4000) | 0.38 dB | median 1.0000 | 1.0000 |

  Before that (HEAD 8cddbb5d): 640 samples a retrace, the music 0.7 to
  1.3 dB loud and correlating 0.99 at best, the logos' effects 13.5 dB
  quiet.
- **The microcode, low level** (`--audio lle`, `PORT_AUDIO_LLE=1`;
  port/host/asp_lle.c): each audio task runs the game's own aspMain
  (text `D_8029E750`, data `D_802A5040`, booted by rspboot `D_8029D250`
  from the task as osSpTaskLoad leaves it at DMEM 0xFC0) on rsp.c, the
  interpreter the graphics microcode runs on, to its BREAK. Its DMAs see
  a 16 MiB DRAM: the low 8 MiB are `port_rdram` as it is (the audio
  heap, the AI's buffers, the reverb's delay lines, the samples, the
  microcode's state between frames, all bytes only the RSP reads or in
  the N64's order already), and above it a window each task maps: the
  microcode's 0xF80 bytes of text and 0x800 of data as rspboot loads them
  (zeros after the arrays, where the N64 has main_code's .data and .bss:
  filling them otherwise doesn't change the sound), the command list
  rewritten as the N64's (libaudio's `Acmd` words are pointer-wide on a
  host; the addresses in it into this DRAM), the ADPCM codebooks and loop
  states (in the host's order since native.c: copied with their
  halfwords swapped on a little-endian host), and what else is outside
  `port_rdram` (one 320-byte buffer on x86-64, none on i386) mapped where
  it is. DMEM is the audio's own from task to task (zero at the
  power-on), whatever the renderer. About 71,000 to 85,000 RSP
  instructions a task where there is sound (us's battle 78,452 on
  average; 23,000 in silence), 0.77 ms a task on
  the i386 build (one a retrace; the whole battle run 81.7 s against
  75.8 s, 7.7% more).
  - **Against cxd4** (`-DPORT_ASP_REF=DIR/aspref.o`,
    `port/tools/asp_ref/build.sh DIR -m32`: cxd4's interpreter linked in;
    each task runs on both from the same memory, and every byte of DRAM
    and DMEM after it is compared): us's seven scenarios (37,286 tasks)
    and eu's menus and battle, every task the same. rsp.c had only been
    checked on the graphics microcode before; the audio one uses the
    packed loads and stores, VSAR, the saturating adds and VMRG more.
  - **Against aspmain.c, a command at a time** (`-DPORT_ASP_DIAG` in
    `CMAKE_C_FLAGS`, with `--audio lle`: the microcode stops at its
    dispatch, 0x0E4, before each command, and aspmain.c runs the command
    from the same DMEM, vector registers, accumulators and flags and a
    copy of the state block as they were there; then DMEM (but the
    command list at 0x380-0x4BF, which the microcode refills after a
    chunk's last command), the registers, the accumulators, the flags and
    the state block are compared with the microcode's after it; the table
    at the exit; SEGMENT and SETLOOP, whose addresses the microcode keeps
    in DMEM and aspmain.c as pointers, aren't compared): us's seven
    scenarios (17,555,179 commands), eu's battle (2,990,906) and jp's
    battle (2,961,043), none differs (2026-11-27). Before, with rsp-hle's
    arithmetic (us's menus, the samples a command wrote): MIXER differed
    in 112,776 commands of 143,904 (50% of the samples, by 1), RESAMPLE
    31,722 of 32,145 (54%, 1 or 2), POLEF 28,734 of 35,976 (53%, 1 to 5),
    ENVMIXER 31,582 of 32,145 (59%, mostly 1, 0.14% more than 64, up to
    2,699: the ramp); ADPCM, LOADBUFF, CLEARBUFF, DMEMMOVE and INTERLEAVE
    were the same.
  - **The sound** (test.py's scenarios, `--keep`): `--audio hle` and
    `lle` give the same file in us's seven, eu's and jp's battle
    (2026-11-27), i386 and x86-64. Against rsp-hle's arithmetic (frames,
    EEPROM and gameplay digest the same, as the audio doesn't reach the
    game) it differs from the first note (us's menus at 10.0 s) in 80% to
    94% of the samples, mostly by 6 to 12 (the reverb's feedback carries
    the low bits), up to 2,710 (menus), 7,641 (battle), 5,247 (story),
    2,659 (warp-stage), 26,379 (warp-boss: a ramp), 9,280 (warp-battle);
    the same level (RMS a second within 0.01 dB), window correlation
    0.9992 or more, the difference 45 to 53 dB under the sound.
  - **What the microcode reads that a task didn't write**
    (`-DPORT_RSP_WATCH`: rsp.c marks the DMEM bytes written since the
    task began, the DMAs in too, and asp_lle.c lists the bytes read
    before, with the first instruction that did): the mixer's and the
    resampler's loads past their buffers' ends (their results unused),
    and POLEF with A_INIT, which loads two samples of history from DMEM
    0xF94-0xF97 it doesn't clear: the state scratch at 0xF90 that the
    last RESAMPLE, ENVMIXER or POLEF left, in this task or an earlier one
    (aspmain.c the same, from its DMEM: before, it started from 0).
    `PORT_AUDIO_LLE_FILL=N[:LO-HI[:T]]` (that build) fills DMEM from LO
    to HI with byte N at each of the first T tasks: 0xF00-0xFBF and
    0xF94-0xF97 at the first task alone change menus' sound (21% of the
    samples, mostly by 2: the reverb carries it), every other range
    nothing. In menus the three POLEF inits are each where no command of
    the task used the scratch yet. On the N64 DMEM is the graphics
    task's too, and rspboot loads only the microcode's data (0x000-0x7FF),
    so 0xF94 holds what the last audio task left unless a graphics task
    in between wrote it: `PORT_AUDIO_LLE_GFXDMEM=1` (that build) logs it
    before each audio task, and whether a graphics task (F3DEX.NoN on
    rsp.c, the soft renderer) wrote any of 0xF90-0xF97 since the last
    audio task: none did in us's menus (2,998 tasks), so the port's
    history is the N64's, as far as the graphics microcode's paths the
    port runs go (a yielded graphics task, which the port never has,
    saves its DMEM rather than writing it).
- **The libaudio oracle** (`port/tools/audio_oracle`, DozerEncore's "The
  libaudio oracle"): port/libaudio is the original's exactly in every
  scenario recorded (test.py's seven, in us, eu and jp): every audio
  frame's command list (by hash), every result the game gets, what the
  library gives back through the game's structures and callbacks, and
  the memory they share after every call.
  - **Recording**: `-DPORT_LIBAUDIO_ORIGINAL=ON` (i386 only: the
    structures' N64 layouts) builds the port with src/libultra/audio
    (lib_objects' list, with ultralib's headers; port/libaudio/orig:
    what the asm data had, K0_TO_PHYS the identity) instead of
    port/libaudio; the frames, EEPROM and digest are test_refs.json's.
    `-DPORT_AUDIO_RECORD=ON` adds the recorder: the game's 46 ZeroJump
    stubs into libaudio go through port/src/audio_record.c, and
    `PORT_AUDIO_LOG=FILE` writes each call, the structures handed over and
    back, the command list's hash, the library's calls back into the game
    (the DMA routine, the sequence player's oscillators: 80580.c's
    tremolo and vibrato, from the story on), and what the game, the PI
    and the RSP changed in the shared memory (the audio heap, 80580.c's
    sounds' blocks) since the library last had it (format:
    port/include/audio_log.h). What only the RSP or the PI writes and the
    library never reads (the reverb's delay lines, the AI's and the DMA's
    buffers) is left out. The recorder is linked at 0x10000000, non-PIE,
    re-execs itself without ASLR and keeps the threads' stacks static,
    so its addresses are the same every run; the replay maps them.
  - **Replaying**: `make -C port/tools/audio_oracle check VERSION=V`
    (`oracle.py replay --version V --lib port orig`; the Makefile builds
    `replay` and both libraries for i386) plays the game's side of every
    log into port.so and orig.so (orig.so's unshared memory poisoned,
    which shows the logs are complete) and compares, then compares the
    two libraries' shared-memory hashes after every call. port/libaudio
    builds its own bank objects, so the replay translates the file's
    objects to them (`alog_bank_map`).
  - **The logs** (1 to 26 MB each, 21 of them: not in the repository)
    are in the main checkout's `scratch/audio-oracle/refs`
    (`V-<scenario>.alog`, and `V.json`, the original library's wav
    hashes), which the replay reads from a worktree too (`REFS=DIR` or
    `--refs` for others). To remake them: `make VERSION=V extract`, then
    `oracle.py record --version V [--scenarios ...]`, which builds the
    recorder (build/oracle-rec-V), plays test.py's scenarios with it and
    checks their frames, EEPROM and digest against test_refs.json (about
    20 minutes a version). A change to a scenario's run (its frames or
    digest) needs its log remade, and so does one to aspmain.c's output
    (`V.json`'s sound, and the RSP's writes the logs carry: the state
    blocks): all 21 were recorded again with the exact aspmain.c
    (2026-11-27; each version's `V.json` is test_refs.json's sound, and
    the replay passes in all 21).
  - **Found**: at a voice's stop, the samples mixed before it didn't
    move its envelope's ramp (voice.c; env.c's `_pullSubFrame` moves a
    playing voice's by every sample), so the voice's next note started
    from another volume (first in menus' frame 631). eu's reverb
    low-pass gain was cut to 8 bits (reverb.c, from Blast Corps' eu:
    this game's eu has all 16, 0x2001 against 0x01). And the original
    library on a host: `_bnkfPatchBank` patched an empty instrument
    slot, which offset 0 makes the file's header, as an instrument
    (bnkf.c, TARGET_PC: on the N64 the header's flags byte, bankCount's
    low byte, isn't 0 and it is left alone). port/libaudio's empty slot
    is NULL instead of the header: no recorded run selects one.
    Since, port/libaudio's sound is the original's to the sample (the
    port's wav hashes, i386 and x86-64, are the recorder's). Against
    mupen64plus's rsp-hle then (above) us and jp were as before (us menus
    0.06 dB, median 1.0000, its min 0.9773 from 0.9993; story 0.17 dB,
    0.9964; battle 0.15 dB, 0.76; jp menus 0.37 dB, 1.0000), and eu's
    battle went from 0.99 dB to 0.30 dB (median 0.73 to 0.74).

### Checks and debugging aids

- **The width check** (`-DPORT_WIDTHCHECK=ON`, host/widthcheck.c,
  `port/tools/widthcheck.py`): every load of the game's C is checked
  against the store that wrote the memory, and a load of another width
  than the store (a u32 read as its s16 half, a u16 table read as bytes)
  is reported with both places. On a big-endian N64 such a read gets the
  high half, on a little-endian host the low one: each report is a place
  where the port's data must be in the N64's order or the read must
  change (a `WordHalves` field, `PORT_U16_BYTES`...). `widthcheck.py data`
  seeds it with the initialized variables' types from the build's DWARF,
  so a table defined as u16s and read as bytes is reported too;
  `widthcheck.py report` symbolizes the runs' reports.
- **Names inside another name's object** (`port/tools/gen_inner.py`): a
  fixed-address name inside another one's object (a member's or an
  element's own name, an end) would be a separate symbol to a host
  compiler, which takes two symbols for two objects and may keep one's
  value in a register across a store through the other. On the N64 they
  are one memory (`D_800AEE14` is `D_800AEDF0[0].unk24`). In the default
  layout such a name is no symbol: the game's C reaches it as its object's
  member or element (`#ifdef TARGET_PC`), and a use of the name itself
  fails to link. In the N64 and scattered layouts every fixed-address name
  is an alias into their arenas, and in the game's C `(*port_p_NAME)`, a
  pointer the compiler can't see through (but those whose address a
  static initializer takes).
- **`port/tools/v0check.py VERSION BUILD`** lists every function defined
  `void` whose value a caller uses (directly or through a ZeroJump stub),
  follows `$v0` through the function's code in the ROM build
  (build/<v>/bm64.<v>.elf) to its returns, and checks that each call whose
  value reaches a return is in a `PORT_V0(...)` ("ZeroJump"). us: 7 such
  functions, all covered (func_8023085C's was missing).
- **Sanitizers**: `-DPORT_SANITIZE=...` (any `-fsanitize=` list), with
  `-DPORT_SANITIZE_RECOVER=ON` (and `ASAN_OPTIONS=halt_on_error=0`) to
  survey every report instead of stopping at the first.
  `-DPORT_HOST_MALLOC=ON` makes the game's allocator the host's
  (host/hostmalloc.c), so that ASan sees each block the game allocates;
  it records the blocks, as port_addr must know them for game memory (a
  segment base is a block's address plus 0x80000000: 47A80.c; before
  that the renderer read a vertex at the sum, and the menus crashed at
  retrace 324). On x86-64, `address,undefined` with
  `ASAN_OPTIONS=detect_leaks=0:detect_stack_use_after_return=0`, with
  and without host malloc, over test.py's four scenarios in us, eu and jp
  (2026-11-15, 24 runs): each gives the references (framebuffer, sound,
  EEPROM). With the arena no AddressSanitizer report, since the fixes in
  "Where pointers are 8 bytes" (four were real overflows there, and an
  OSThread at an unaligned offset). With host malloc there was one more, the
  renderer's, in every scenario of every version (the legal screen's): a
  TLUT load reads past the end of the legal
  screen's picture (us and eu: asset 0x366, a 38450-byte block from
  87190.c's func_8026CE28; jp: a 12356-byte block); on the N64 that is
  whatever gmalloc's block holds past the file, and no texel uses the
  entry (with 0xA5 bytes past every block, legal and menus give the same
  digests in all three). UBSan had two more.
  Since "The scattered layout" fixed all three, the us scenarios give no
  report (2026-11-15), with or without host malloc. The two UBSan
  reports:
  412F0.c's func_80227678 indexes through `D_802A538C` while it is still
  NULL (an address computed, not read: the caller doesn't use it then),
  in every version; 87D80.c's stage map indexes a layer's cells past the
  decompilation's `[23]` into the next layer (the layers have no
  pointers and their region keeps the N64's layout, so the same bytes on
  every host), us's menus, battle and story, eu's menus, battle and
  story, all of jp's. 5E3F0.c's index -1 is no longer one: below.
  Later (2026-11-15): test.py's seven scenarios on x86-64 in eu and jp,
  with and without host malloc (28 runs), and the 77 stage runs (308),
  give the references (and x86-64's stage hashes) with no report, but
  jp's warp-boss and stage 141: ovl_15_02's func_800468A0 reads rows 1-4
  of its table through the first row, a function-scope static (a
  matching trick), which on the N64 are the next words,
  `D_ovl15_02_8005104C`; on a host the static is an object of its own
  (clang had it in .rodata, every host alike, so they agreed), and the
  port now reads 8005104C. That changed what jp's boss does from
  retrace 3688, so jp's warp-boss reference is the fixed build's (us and
  eu don't reach the function in 5000 retraces). On i386 (`-m32`), us's
  seven scenarios and 77 stage runs, with the arena: UBSan's
  pointer-overflow in 412F0.c (a framebuffer's address less 0x80000000)
  and 426E0.c (a model's address plus a negative offset), the N64's
  wrapping arithmetic, now on the integer; and battle differed in 19
  frames (838-1256, a few pixels): i386 libm's sqrtf returns the x87's
  unrounded result, which gu.c's guLookAt widened to double in the
  instrumented build (stored as a float in the plain one), so the
  camera matrix's 1.0 came out 0.99998. The port's sqrtf is the
  compiler's (port/src/gu.c), IEEE's on every host. After these, every
  run gives i386's hashes and no report.
  The i386 sanitized build needs i386's sanitizer runtimes
  (`libclang_rt.asan-i386.a` and the others) in clang's resource
  directory. On NixOS the host's `clang_multi` has only x86-64's, and a
  `-resource-dir` of one's own loses to the wrapper's, so a shell with a
  clang_multi whose resource directory has both (nothing is compiled:
  the runtimes come from the cache), from the repository's top:

  ```
  nix-shell -E 'with import <nixpkgs> {}; let rt64 = llvmPackages_21.compiler-rt; rt32 = pkgsi686Linux.llvmPackages_21.compiler-rt; cc = wrapClangMulti (llvmPackages_21.clang.override { extraBuildCommands = "rsrc=$out/resource-root; mkdir -p $rsrc/lib/linux; echo -resource-dir=$rsrc >> $out/nix-support/cc-cflags; ln -s ${lib.getLib llvmPackages_21.clang-unwrapped}/lib/clang/21/include $rsrc; ln -s ${rt64}/share $rsrc; ln -s ${rt64}/lib/linux/* ${rt32}/lib/linux/* $rsrc/lib/linux"; }); in mkShell { packages = [ cc ]; }' \
      --run 'cmake -S port -B build-port-i386-asan -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_C_FLAGS=-m32 -DPORT_SDL=OFF -DPORT_NETPLAY=OFF -DPORT_SANITIZE=address,undefined && cmake --build build-port-i386-asan'
  port/tools/test.py run build-port-i386-asan --scenario legal --scenario menus --scenario battle
  ```

  (the executable runs outside the shell; pkgsi686Linux's own clang
  builds it too, but decls.py's 64-bit pass needs the multilib
  headers). On 2026-12-04 (175e77b0 with #31), us: legal, menus and battle give
  the references, with no report, in six minutes.
- **5E3F0.c's entry -1**: `D_802AC894` is -1 when no entry is current,
  and func_80243DEC (func_80243D90: clear bit 0x8000 of unk68, in us's
  menus, battle and story) and the scripts' func_80243D2C (read unk14,
  297 times in us's battle) index `D_800AEDF0` with it all the same, the
  game's own bug. On the N64 entry -1's unk68 is `D_800AED78[2].unk0` (a
  pointer, NULL then) and its unk14 the word at `D_800AEBBC + 0x180` (0
  then); where pointers are 8 bytes the entries and `D_800AED78`'s
  elements are bigger and the same index reached other words. Under
  `TARGET_PC` the two functions reach the N64's words for -1 (the
  pointer's low half for the flag), so every host does what the N64
  does.
- **Reads through NULL**: boot_code maps ZeroJump's page at virtual
  address 0 (1050.c), so on the N64 a read through NULL gets that page's
  words (its code, its strings, then zeros) where a host faults.
  `port_null_word(off)` (port/host/runtime.c) gives that word, from the
  ROM. 426E0.c's func_802284F0 uses it for a texture slot an overlay
  never filled (ovl_15_02 gives its 80051420 four and fills two: Rainbow
  Palace's last boss crashed at once), AFBF0.c for the credits' scene
  lists read outside the credits (75:17), ovl_10_05's
  func_ovl10_05_80043E00 for the two followers' positions, recorded
  before they exist (Black Fortress's first stage: 4908M crashed there,
  "The TAS"). A store through NULL changes that
  page (it is mapped writable): the four attract demos' stages, left
  early, set bit 0 of `NULL->unkC`, the word 0x312900FF at 0xC whose bit
  0 is set already, so the store changes nothing, and the port skips it.
- **One variable through its neighbour, in an overlay**: the overlays'
  .bss are tentative definitions, which clang emits in the order of their
  first use, not the source's, so `M2C_FIELD(&D_x, f32 *, 4)` (the next
  word on the N64) reached whatever the host put after `D_x`. Where the
  code does that (ovl_13_02: 121 places; ovl_14_01, ovl_14_02, ovl_15_01,
  ovl_15_02) the names it reaches one from another are one struct under
  `TARGET_PC`, in the N64's order with its alignment gaps (`port_gap_*`):
  19 groups of two or three names (a Vec3f named x by x, the three words
  func_802438BC writes, a fake's `(&D_x)[1]` or `[-1]`), each found from
  the source (every `M2C_FIELD(&D_x, ...)` and `(&D_x)[i]`, and every
  call given a `.bss` name's address, by what the callee reaches), every
  other name a variable of its own. (Until 2026-11-22 each file's whole
  .bss was one struct, which the scattered check saw as one object.) `.data` (explicit
  definitions, emitted in order) where a record is split over several
  names, or `PORT_HOST(...)` naming the next object where a matching
  fake reaches it (`(&D_x)[1]`). ASan sees the overlays' data and .bss
  as any other (a global-buffer-overflow at the neighbour's redzone), and
  an array indexed past its end into the next name (ovl_13_01's ring of
  ten Vec3f in a 16-byte variable, ovl_0D_04's CCC[2], 6BBE0.c's
  D_802A1044 walked as ten records) is one object of the right size. In
  ovl_14_01 and ovl_14_02 that was a port bug on every host:
  func_802438BC fills three words from the first, and the third (the
  stage's z) was never written.
- `PORT_GFX_TRACE=X,Y` logs every write to that pixel of a color image
  (the color, the othermode, the tile, the texture image and its offset in
  RDRAM, the sample's s and t; with `-v -v` TMEM and the palette), and
  `PORT_DUMP_RDRAM=N[,N...]:FILE` writes the RDRAM buffer at retrace N
  (FILE.N each with several): together they found the big-endian hosts'
  difference ("Byte order").
- `PORT_DUMP_DL=FROM:TO[:FILE]` writes the display lists of retraces FROM
  to TO as text ("Testing").

## Source changes

All of them keep IDO's output the same in every version. Where a file has
no `#line` they are `#ifdef TARGET_PC` blocks. In the 45 files with
`#line` (IDO's matching tricks), a block would move the lines that
follow, so the changes are macros on the same line, from
include/common.h: `PORT_V0(x)`, `PORT_RET(ido, pc)`, `PORT_ONLY(x)`,
`PORT_PAD(n)`/`PORT_MORE(n)` (room a host write needs past an N64
array), `PORT_SPAN2`, `PORT_WORD_BYTE0`, `PORT_BE32_GET`/`SET`,
`PORT_BE16_GET`/`SET`, `PORT_DCAC_LEN`, `PORT_ORDER()`. Besides: a task switch's
macros (530C0), the overlay loader's call (40FB0), the byte-order calls
where data arrives, declarations a host needs, and data given the type
the hardware reads it with (ovl_0A_01's and 0A_06's vertices: "Byte
order"), buffers the host's size where a callee fills them with
pointers or more than the caller gave room for ("Where pointers are 8
bytes"), and an index out of bounds whose words depend on the host's
layout taken to the N64's (5E3F0.c's entry -1: "Checks and debugging
aids"), an overlay's .bss in one struct where the code reaches a name
through its neighbour, a read through NULL given ZeroJump's word
(`port_null_word`), `PORT_HALVES` (a word's halves in the host's order),
`PORT_F2U` (a float to `u32` as IDO converts it), PORT_WARP's call in
54E40.c ("Every stage"), PORT_SEED's in 40040.c ("The gameplay
digest") and the wait for the NMI in 6BBE0.c ("The reset button").

## What's left

- **64-bit, the rest**: macOS (cross-built, never run: "Packages").
  PORT_WARP's runs ("Every
  stage") reach every stage, boss and battle stage, but a stage's later
  rooms only as their first, five thousand retraces each with a fixed
  walk, so about half of each overlay is still unreached (the coverage
  there). eu and jp ran the 77 under ASan and UBSan (x86-64) and a
  handful under qemu (mips); us all 77 on i386 under the sanitizers and
  under qemu (mips).
  The room sweep ("Every room") on x86-64 is i386's in every set of
  us, eu and jp (`ovl` after f5b0ad9f) but `tas` (4908M's route from 56:16,
  in no version: its emulator digest wasn't kept); 4908M's whole movie
  on jp (test.py's `tas`) is the same there ("The TAS").
  `proto_check.py` sees the calls through a declaration that isn't the
  definition's (func_802870A8's); left to it: a call through a pointer
  is read by hand (23 sites), and a `void *` that keeps a function to
  call is known only where SINKS names it. jp's ovl_0A_06 "calling
  0x250D as `(s32, u8 *, s32)`, func_802872E0 `(s32, f32, f32, f32)`"
  was a name: jp has no 0x250D (its C calls 0x2503 there, as the ROM),
  and host_check.py gave us's name of 0x250D to jp's 0x2A07, at that
  address in jp ("ZeroJump"); with vermap's names jp's narrow list lost
  it and six more of the kind (97 left, as in us and eu).
  `ptrcast_scan.py`'s allow-list, `proto_check.py`'s
  and gen_zerojump.py's narrow list are the static side ("Where pointers
  are 8 bytes"); a run that crashes or differs from i386 the dynamic one.
  The sanitizers have run on x86-64 (us, eu, jp) and i386 (us only;
  not with the host's malloc there), not on Windows or the cross hosts.
  Windows x64 has run the seven scenarios in us only, big-endian MIPS
  in eu and jp only (us there: the stage runs), the other cross hosts
  the four.
- **Resource packs, the rest** ("Resource packs"; DozerEncore has them;
  every entry of bank 0x18 is already a converted file, none an
  `NNN.bin`/`NNN.raw`, and the page and the ROM finder take packs): a
  pack without the code (DozerEncore's `--no-code`: here `rom/` is the code and the overlay
  archives as the ROM has them, and the port fills the game's data from
  the ROM's code image, so it needs the data kept apart, as DozerEncore's
  `data/`, filled from there, and stand-ins for the overlays the game
  inflates: not small). Not run from a pack: i386 and the other hosts
  (x86-64 natively in us, eu and jp, the `.wasm` under node and eu's page
  in headless Chromium were).
- **The gameplay digest against the emulator** (docs/ROADMAP.md, phase
  6, ticked 2026-11-28): every set of "Every room" (census, monkey @m1,
  battle setup, extras, `ovl`, 4908M's route) is the same in us, eu and
  jp, or the same as far as the N64 goes where the warp leaves it a
  state it dies or hangs in ("Where both stop"; census, `ovl`, monkey
  and battle again on 168daf40, us's monkey, battle and extras too). Left: the room monkey with other seeds
  against the emulator (@m2, @m3: none has an emulator digest yet), a
  room's later states (what its progress unlocks, which the warp doesn't
  give), and the nine artefacts' last frames, which are ZeroJump's
  overwritten code's on the N64.
- **The monkey's sweep** (us, 2026-11-20, "Every stage"): the coverage
  build ran all 233 monkey runs (with the fixes above not yet in: the
  demo exits crashed in menus seeds 2 and 3, 153 seed 1 at 3882). With
  the first two fixes, ASan and UBSan (x86-64, the arena) ran 142 of
  the 233 and the scattered check (seed 1) 76, every one to the end
  with no report. On 2026-11-21 both ran all of them (238 with
  `--extra`) in us, eu and jp, with no report ("The scattered layout").
  On i386 under ASan and UBSan (2026-11-22) us ran all 238 and eu 79,
  with no report; on 2026-12-10 jp ran all 238 and eu 80 more (every
  second of the rest), with no report ("The scattered layout").
  Coverage went from 51.6% to 56.6% of the lines; the stage overlays
  gained little, since what they don't run is behind the room's
  progress. Both a monkey that keeps away from its own bombs and one
  that follows 4908M's route and then plays at random are `route.py`'s
  ("Off the route", 2026-12-04): the route itself reaches most of it. The overlays the coverage's runs never loaded
  (ovl_09, ovl_0A_03, 0A_04, 0A_06, ovl_0B_04, 0B_05 and ovl_16) are
  `rooms.py`'s `extra` and `ovl` now, all the same as the emulator or
  where both stop ("Every room", "The overlays off the stages"); left
  there: ovl_0A_06's menu with a Controller Pak (the port has none),
  ovl_0B_05's locked entries (a save with them open). The `ovl` set
  runs in us, eu and jp (jp's routes 180 retraces sooner), all the same
  on i386 and x86-64.
- **The N64's layout** (docs/ROADMAP.md, phase 6, unticked): the
  scattered check builds ("The scattered layout") report nothing in
  test.py's scenarios, the 78 stage runs or the monkey's runs: us with
  seeds 1, 2 and 3 and eu and jp with seed 1 (2026-11-21, all 238);
  after the overlays' .bss split (2026-11-22) us with seeds 1, 2 and 3
  and eu with 2 and 3, the monkey's in part (99 to 163 of 238). Every
  name has a size now (`D_802AD0E0` its room). jp after the split
  (2026-12-10: the check build, seed 1, test.py's 7 and the 78 stage
  runs; i386 ASan and UBSan, the 7 and the monkey's 238) reports
  nothing, and so do us's check builds' attract runs (seeds 1-3, with a
  longer `--timeout`) and a third of the monkey runs the 2026-11-22
  sweep didn't reach (115 of 343). Left:
  - The rest of the unreached monkey runs (us's check builds 228, eu's
    seeds 2 and 3 142 each, eu's seed 1 all; the table in "The
    scattered layout").
  - The overlays' .bss: 19 groups of two or three names the code reaches
    one from another keep the N64's order.
  - A walk that ends at a name placed before it runs once and shows
    nothing (hence several seeds).
  - Every room's entry (`rooms.py`'s census, extras and room monkey,
    us, seed 1, 2026-11-27) reports nothing after the three fixes there;
    with the census the runs cover 65.5% of the lines (from 56.3%:
    "Coverage"). The census on seeds 2 and 3 and `extra` and `ovl` on
    seeds 1-3 report nothing after one more fix (20:16's entry -1).
    eu's and jp's census and `extra` (seed 1) report nothing either.
    us's room monkey on seeds 2 and 3, eu's and jp's census (seed 2)
    and monkey (seed 3) report nothing after one more fix (40:18's
    layers' tail, 2026-11-28). The rooms' later states (us, x86-64,
    2026-12-04): 4908M's route and random play from 81 points along it
    (`route.py`, "Off the route"), 62.5% to 68.4% of the lines over the
    room sets; ASan and UBSan found two reports in the route, fixed.
    Left: what neither the any% route nor random play reaches (Rainbow
    Palace's later rooms, the switches, paths and boss phases a TAS
    skips: a goal-directed run, or 2350M's "100%" route, which since
    2026-12-10 syncs to its end on BizHawk's core, its reset a power
    cycle and each boot's seed its own core's, and is rooms.py's second
    `tas` route, the port the same on it at every frame since the
    plank fix ("The TAS"), its branches run in jp: "Off the route";
    FLEE on it and its branches under ASan are left); eu and jp off the
    route (their routes are
    rooms.py's `tas`, digests not kept); i386 and Windows.
  - The default build itself ("The default layout", 2026-11-27): each
    fixed-address name is an object of its own and there is no
    `port_rdram` (the N64's layout is `-DPORT_LAYOUT=n64`); since
    2026-11-28 each one is an ordinary global of its C type, defined by
    the game's C file that owns it (`PORT_FIXED`) or by `regions.c` with a
    header's type, used directly by the game's C, so an ASan build has a
    redzone after each ("Ordinary globals, declared sizes", "Their C
    types"), and the only data that isn't C, main_code's microcode, is
    five arrays of bytes ("The data still asm"). Left before it is
    DozerEncore's ordinary C program:
    - (The names inside another object, an element's or a member's own
      name, an end, are no symbols in it since 2026-11-28: the C reaches
      each as its object's member or element.)
    - The image (the N64 layout's offsets) stays as the numbering of what
      the references, the audio microcode's DRAM and the dumps name by
      number; the default build was checked on Linux i386 and x86-64,
      the snapshot's x86-64, Windows x64 (zig) and WebAssembly builds
      (`snapshot.py --check`, `legal`), and jp's 4908M on i386, and
      gfx_ref.py's and gl_cmp.py's comparisons (2026-11-28: gfx_ref's 20
      screens on i386, gl_cmp's legal and menus on x86-64); eu and macOS
      not yet.
    - (The scattered check build's post-link `rom_free_check.py` found
      72 bytes of the ROM in its shuffled `.rodata`, and the ASan build's
      56: gfx.c's F3DEX name in two strings, side by side there. gfx.c
      compares the name's FNV-1a now, and both builds pass the check with
      `PORT_ROM_FREE` on, 2026-11-28.)
- **Packages** (an AppImage, the `.exe` with SDL, a macOS app; Blast
  Corps' "Packages") and a hosted page: after 64-bit, with SDL in the
  Windows cross build. Their first step is done: the executable and the
  `.wasm` carry none of the code image's runs of 32 bytes or more, and
  fill them from the player's ROM ("The ROM's data"); the AppImage is
  built and tried, the ROM finder is in ("Packages"), the port builds
  from the snapshot without the ROM ("The snapshot") and CI builds and
  releases the packages ("Releases"), macOS's app too (cross-built and
  checked from Linux, "Packages"). The workflow passes on GitHub, every
  job (releases v0.2.0 and v0.2.1, the page on GitHub Pages). Left
  there: the app on a Mac (the window, sound and ROM dialog, the
  scenarios against the references); notarizing it; the shorter runs.
- **Renderer**: checked task by task against angrylion and the game's
  microcode ("Graphics": `gfx_ref.py`); the microcode runs on the port's
  RSP interpreter, so every task's RDP commands are the N64's, and with
  the coverage in memory every image of gfx_ref.py's 20 screens, in us,
  eu and jp, is the reference's, colors, depths and coverage, and so is
  the VI's picture of it ("The VI"). Left: the VI's 32-bit images,
  interlace, a vertical scale below 1 (its fetch bug) and the
  replicating mode, which the game doesn't use; the gamma dither's
  noise (the N64's sequence); TMEM isn't carried from the previous task
  into the reference (each task loads its own so far); rules no screen reaches aren't
  checked (8-bit color images' hidden bits, two cycles' pipelining: the
  alpha compare of the next pixel's first cycle and the memory's color
  of the pixel before, which angrylion has; noise isn't the RDP's).
- **The gameplay digest** ("The gameplay digest"): checked against
  mupen64plus in us's battle and story, eu's and jp's battle, and the
  77 PORT_WARP scenes in us, eu and jp, with the object pools, on
  i386: all the same (75:17 as far as the N64 goes: "The stages: the
  warp on the emulator"), and jp's whole game along 4908M on BizHawk's
  core, every frame to the movie's end ("The TAS"); every room's entry
  and 4908M's route from a warp in us, eu and jp, and the scenes
  outside the stages (`extra`: the menus, both endings and their
  credits, the attract) in all three ("Every room"), the overlay .bss
  residue modelled (126:18, 126:19 warped); on x86-64 us's census, the
  pools by field at the host's offsets, as i386 ("Every room": three
  64-bit fixes), and every other set of the sweep in all three but `ovl`
  and `tas`, and 4908M's whole movie on jp. Left: x86-64's `ovl` and
  4908M's route from 56:16; 155:16 played on past the N64's hang since
  the port leaves out the cells past D_800B5F20 ("Every room");
  9CAB0.c's two unions (left out of the pools on every host: they
  didn't show up).
- **Audio** ("Audio"): aspmain.c, the default, is the game's microcode
  written out in C, the same as `--audio lle` (the microcode on the RSP
  interpreter, itself cxd4's in every task) in every command of us's
  seven scenarios and eu's and jp's battle, and the sound against
  mupen64plus with cxd4 as before with `lle` (us's menus 57.8% of the
  samples equal, the residual -78.5 dB). Left: the sound effects' start
  within a lagging frame (only in a lagged replay); POLEF's A_INIT
  history from DMEM 0xF94 is the last audio task's, the N64's as long as
  no graphics task writes there (none of the port's runs of F3DEX.NoN
  does); the WebAssembly build's time for aspmain.c not measured.
- Phase 7 and 8 (docs/ROADMAP.md, docs/NETPLAY.md): the input and the RNG
  seed through the network.

## What the decompilation gave the port

As of 2026-11-13, before the port began. All the game's code is C: boot_code, main_code and every
overlay in `src/`, ovl_0B_04's in `nonmatching/` (a complete draft a port
can use as it is). `tools/host_check.py` checks what follows; the counts
are us's, and eu and jp's are the same unless a line says otherwise.

### The C on a host compiler

`host_check.py compile` compiles every game C file (src/ but libultra, and
nonmatching/: 256 files) with `-DTARGET_PC -fsyntax-only` and the errors
for C a host can't take (`-Werror=implicit-function-declaration`,
`-Werror=int-conversion`, `-Werror=incompatible-pointer-types`), with clang
and gcc, `-m32` and `-m64`. **0 errors**, in us, eu and jp.

- `-std=gnu89` to `-std=gnu17` all work. C23 (gcc 15's default) doesn't:
  13 files have K&R declarations, `f()`, whose calls pass arguments.
- gmalloc is compiled as the Makefile does (`-DSTDC_HEADERS
  -DPAGESIZE=0x1000 -Dsbrk=func_80225B00 ...`) plus `-DHAVE_UNISTD_H`
  (sbrk's prototype, `src/libmalloc/include/unistd.h`) and `-include
  src/libmalloc/pc_names.h`, which the game's files that call the
  allocator also need (`malloc` → `bm64_malloc`...).
- The only header the check replaces is gbi.h, with a display list's
  words as wide as a pointer (the port's own SDK headers, as in Blast
  Corps' `port/include/sdk`).
- No `GLOBAL_ASM` or other asm-processor pragma is left. IDO's matching
  tricks stay: `#line` in 45 files (a host takes them, but its diagnostics
  and debug information then name other lines), K&R definitions, `if (1)
  {}` and the like.

What it took (commit "src: the game's C compiles on a host"; IDO's
output is unchanged in every version):

| class | sites | change |
|---|---|---|
| int/pointer and incompatible pointer conversions (calls, assignments, returns; 16 `const char[]` strings) | 229 in 25 files | explicit casts |
| static function declared non-static first | 20 (9CAB0) | `static` declarations |
| implicit declarations | func_80239094 (4ED50); gmalloc's sbrk | a `void` declaration under `TARGET_PC` (IDO's code needs the implicit `int`); the unistd.h stub |
| an argument IDO passes by leaving it in `$a0` | 5 | passed under `TARGET_PC`: func_8029547C's strlen of its text (AFBF0), func_8027EDC8's func_80239F70 (995C0), func_80250DC8's func_8024A0DC (5E3F0: ZeroJump 0x100F's flag, from its callers), ovl_10_01's and ovl_10_05's ZeroJump 0x1A00 (func_80287DC0, 0x1FD) |
| pointers in 32-bit initializers (64-bit only) | 47A80's Gfx, AFBF0's 146 text entries, 80580's audio configs | `uintptr_t` words; `TextArg` (a pointer in the port); the configs as structures (ALSynConfig, ALSeqpConfig, amConfig) under `TARGET_PC` |
| gmalloc's `size_t`/`ptrdiff_t` stubs, 32 bits | 1 | the host's under `TARGET_PC` |

### 32-bit hosts and 64-bit hosts

`host_check.py layout` lays out every struct whose fields carry their N64
offsets in comments (669) as clang does for the host:

- **-m32 -malign-double: all 669 match** (without `-malign-double` one
  doesn't: 85A10's audio manager, whose thread is an array of `u64`). The
  game's C needs nothing more on a host whose pointers are 4 bytes:
  i386, armhf, wasm32 (phase 7).
- **-m64: 305 differ.** A 64-bit build needs DozerEncore's pointer pass
  ("Where pointers are 8 bytes") first. What it has to go through:
  617 casts between pointers and integers in 64 files (5E3F0 143,
  6BBE0 95, 8A7A0 60, 54E40 45; `-Wpointer-to-int-cast` and the like),
  2273 `M2C_FIELD` accesses at N64 offsets in 15 files (6BBE0 1437,
  ovl_13_02 254, 54E40 121, 48600 101, 80580 72, 8A7A0 58), and the
  declarations below that disagree on pointer or integer.

So the first port build was 32-bit (`-m32 -malign-double`, as Blast
Corps' i386 build), then wasm32; native 64-bit came with the pointer pass
("Where pointers are 8 bytes"). The counts above are from before it.

### Declarations across files

`host_check.py decls` reads clang's AST of every file. No call passes
fewer arguments than its callee's definition takes (the 5 above were the
direct ones). Declarations of another shape than the definition: 131
parameters integer for pointer or the reverse, 42 returns likewise, 144
returns `void` on one side (76 declared with a value but defined `void`:
a caller that uses it reads whatever `$v0` held), 15 parameter counts
(unused or variadic). None mixes float and integer, and no call through a
declaration without a prototype passes a float.

### Handwritten code

What is still asm, and what replaces it in the port:

| asm | what it is | in the port |
|---|---|---|
| `entry` (0x80000400) | clears boot_code's bss, sets `$sp`, jumps to func_800019A0 | the host's `main`, which calls func_800019A0 |
| `2630` func_80001A30 | `D_8001BFC0[id] = table` (IDO's code for it is 5 instructions, not these 6) | C under `TARGET_PC` in src/1050.c |
| `zerojump` func_80042000 | the ZeroJump dispatcher at virtual 0 | "ZeroJump", below |
| `*_zerojmp` | each module's 711 stubs (`jr $zero; li $t0, id`) | "ZeroJump", below |
| `B2410` func_80297C10, func_80297C7C | setjmp and longjmp, for the cooperative tasks (530C0) | not the host's alone: func_80238A10 makes a task by writing its entry and a stack top (0x800 bytes in the task, or the caller's) into the buffer as `ra` and `sp`, and func_80239208 reads `sp` back (the stack check). The port needs a coroutine per task with a host-sized stack (ucontext, fibers, threads run one at a time: DozerEncore's "Threads without ucontext"), and 530C0's switches under `TARGET_PC` |
| `B2500` func_80297D00, func_80297D20 | WatchLo set and clear (4E030, 40040) | no-ops |
| `4150` func_80003550 (eu `3DE0_eu`, jp `138D0_jp`) | no code: the 0x60 bytes of zeros between two libultra objects (docs/LIBULTRA.md, "Sources"; nothing refers to it) | nothing |
| libultra's `.s` | exceptions, cache, TLB, `bcopy`/`bzero`, sqrtf | the host libultra |

### ZeroJump

The C calls 5781 ZeroJump stubs (jp 5771), each by its module's name
(`func_80297D38`, `func_ovl0A_02_80047220`). `host_check.py zerojump`
resolves each id: the high byte is a table registered with
func_80001A30 (boot_code: libultra's and its own) or main_code's stub 0
(func_80297D30), 47 tables, each id by one table only, and
every table is C or asm data. So a port can bind every stub to its
function when it builds (or keep `D_8001BFC0` and dispatch through it).
Only 0x1F03 (ovl_13_01's func_ovl13_01_8004BA40) has no table: the N64
would stop in the ZeroJump error there.

The stubs' declarations against the functions they reach: 235 expect a
value from a `void` function, 153 a return of another class, 142 pass an
integer for a pointer or the reverse, 15 are declared without a prototype,
19 pass fewer arguments (the ovl_10 overlays' 0x1A00 and 0x1E0A calls in
functions nothing calls; the two live ones are fixed), 95 reach libultra. A generator
binding the stubs needs one prototype per stub: 3 of main_code's are
declared in two ways (func_80297D50, func_80297D90, func_80297D98).

### The data still asm

All the overlays' data is C but ovl_0B_04's, whose C is still in
nonmatching/. What is left (`asm/data`, us):

| module | section | labels the game's C uses | bytes | pointer words | the rest |
|---|---|---|---|---|---|
| boot_code | .data | 1 (`D_8001A3B0`, the VI modes) | 3360 | 1 | 10 labels, 304 bytes, libultra's (thread queues, VI modes) |
| boot_code | .bss | 0 | | | 15 labels, 5492 bytes, libultra's |
| main_code | .data/.rodata | 117 | 16055 | 257 | 10 labels (322 bytes) nothing names; 16 bytes libm's |
| main_code | .bss | 272 | 31846 | | 41 labels (746 bytes) nothing names |
| ovl_0B_04 | .rodata | 49 | 5215 | 137 | 44 labels (1087 bytes, 65 words to code labels): IDO's jump tables and floats, which the C has of its own |
| ovl_0B_04 | .bss | 19 | 448 | | 15 labels (96 bytes) |
| zerojump | .rodata | | 136 | | its error strings |

Since 2026-11-28 none is left: all of the game's data is C, zerojump's
strings are in its source (src/zerojump.s), and main_code's microcode is
objects of its own (src/ucode/: rspboot, F3DEX.NoN's text and 0x800 bytes
of data, aspMain's text and data, the bytes in assets/ucode/). asm2c.py
reads those five labels alone (`ucode_parts()`: their places from
bm64.<v>.yaml) and, since the same day, is that alone: each label an
ordinary global, `uint8_t D_8029D250[0xD0]`, which the fill gives the
ROM's bytes, and their table (`port_asm_objs`); the asm data's typed
structs, aliases, pointer words, `TYPES`, `ENDS` and `SIZES` are gone, and
so are the scattered layout's copy of the asm `.data` (`port_scatter_copy`)
and gen_inner.py's pointers for the labels. The snapshot's
`asm_data.json` and the fill's checksum are what they were.

A generator like DozerEncore's `port/tools/asm2c.py` (the extracted asm as
typed C at build time) covers it if it types each label from the C's
declaration, which most have: 199 scalars, 114 scalar arrays, 60 structs,
40 pointers or pointer arrays. It needs more for:

- **Words declared as bytes.** 51 labels (16 KB) are `u8[]` in the C but
  words in the asm: main_code's RSP microcode (`D_8029D250`, `D_8029D320`,
  `D_8029E750`, 9 KB: nothing reads it on a host), the ZeroJump module
  tables (15, e.g. `D_8029FD40`: functions), 3 display lists in main_code's
  .data (`D_8029F6D8`, `D_8029F718`, `D_8029F7A0`, 240 bytes; a `Gfx` with
  pointer-wide words in the port, and 412F0 writes `D_8029F7A0`'s address
  into a list as `u32`), and tables of words and floats (`D_802A0658`).
  These need a type of their own (DozerEncore's inventory).
- **Two declarations.** 5 labels are declared differently in two files
  (`D_802A5300`, `D_802A5418`, `D_802AC760`, `D_802ACF08`, `D_802AFE84`).
- **Labels inside a variable.** `D_802ABA9C` and `D_802AC33C` are the task
  list heads' `unk89C` (530C0), ovl_0B_04's `D_ovl0B_04_8004A1A0` and
  `_8004A1E4` the like: aliases at an offset.
- **Pointer words in integers.** `D_802A0654` and `D_802A0B40` are `int` in
  the C and hold addresses.

### Addresses outside every section

133 names the C uses are fixed RAM addresses that no section has
(`undefined_syms_auto.txt`): the work area `D_80063000`-`D_800BEA60`
(120 names: most of the game's state), `D_80100000`, the archive's page
cache and files `D_8014B000`-`D_8014C8D0`, `D_8019A8D0`-`D_8019C2E0` (the
archive index at `0x8019C0D0`; the audio heap, 86680's func_8026A754
call), `D_801E56C0`, `D_802B36D0` and the 1 MiB sbrk arena `D_80300000`.
The port makes them regions (DozerEncore's `port_regions.h`), sized from
the address map and typed from the C. Besides: `D_1000000` and `D_200000`
are segment addresses (DozerEncore's proxies), and `zerojump_ROM_START`/`END`
the linker's.

### Overlays

`host_check.py link` compiles all 256 files to 64-bit objects and links
them as one: **no global is defined twice** among 8919 (8909 in jp), all 95
overlays included: their names carry the bank and entry. Loading an
overlay in the port is restoring its variables, which are all C (but
ovl_0B_04's), so a DozerEncore-style table of them can come from the
objects.

### What the host supplies

From the link (us): libultra's 224 names (jp 223), 94 `os*`, 113 `al*`,
6 `gu*`, `sinf`, `fcos`, `sqrtf`, `sprintf`, `memcpy` and the `long long`
helpers (libaudio's C can be ultralib's, as DozerEncore's `port/libaudio`);
the asm and ZeroJump above; the asm data (378 labels); the regions (135).
The host's compiler adds `memset` (a struct cleared), and the allocator's
names are gmalloc's through pc_names.h, not the host libc's.

The host layer has to meet, from the C:

- **Busy-waits** on what another thread changes: 80580's two (sound player
  flags `D_802AD238` and `D_802AD660`, in func_8026A5BC) and 85A10's
  func_8026B7A8, which waits for the audio thread to count `D_802AF95C` up
  to a number of frames. With the threads run one at a time each
  needs the other thread's turn (DozerEncore's `port_spin_wait()`).
- **The cooperative tasks** (above): every `func_80239094` is a task
  switch.
- **The RNG seed** from `osGetTime` (docs/NETPLAY.md, "Requirements").
