# TAS movies as a validation run

TASVideos has three movies of this game, all on *Baku Bomberman* (jp,
`NBMJ`). Played headless, a movie is a long, input-driven run through
every system of the game, and two ROMs (the original and a rebuilt or
shifted one) can be compared along it. `tools/tas.py` plays them on the
system's mupen64plus 2.6.0, or on BizHawk 2.8's own core (`--bizhawk`),
with our two plugins. **The current any%, 4908M, syncs to its end on
BizHawk's core**: all of its 19 stages, the stage times its encode shows,
to the last boss's fight (below). On 2.6.0 it desyncs in its first stage.
The two `.m64` movies sync to their ends on BizHawk's core too, played
with their reset as a power cycle (not the reset button) and each boot's
seed as Mupen64 0.5's dynamic recompiler, the core they were made on,
gives it (`tas.py` sets it where the game seeds its generator): 2053M's
any% route to the last boss and its ending, 2350M's "100%" through
Rainbow Palace to the other ending (below, "The .m64 movies").

```
tools/tas.py fetch                       # download the movies into build/tas/movies/
tools/tas.py info 4908M                  # what the movie is and needs
tools/bizhawk_core.sh                    # BizHawk 2.8's own core, for --bizhawk (its header: what it needs, NixOS's shell)
tools/tas.py run 4908M baserom.jp.z64 --bizhawk build/tas/bizhawk/dist
tools/tas.py run 4908M baserom.jp.z64 --json build/tas/orig.json
tools/tas.py check 4908M build/jp/bm64.jp.z64 build/jp-shift/bm64.jp.z64
tools/tas.py compare a.json b.json
```

Run them under `nice -n 10`. A full run of 4908M takes about a minute on
2.6.0, two on BizHawk's core.

## The movies

The files aren't in the repository. `tas.py fetch` downloads each from its
publication's download handler (TASVideos asks not to link the files
directly) and checks the sha1s recorded in `tools/tas.py` (`MOVIES`).

| id | movie | emulator | length |
| --- | --- | --- | --- |
| [4908M](https://tasvideos.org/4908M) | any% by zvsp, 21:40.57 (current) | BizHawk 2.8, `.bk2` | 78,034 frames |
| [2053M](https://tasvideos.org/2053M) | any% by Nahoc, 23:38.55 (obsoleted) | mupen64-rr 8, `.m64` | 80,481 samples, 85,113 VIs |
| [2350M](https://tasvideos.org/2350M) | "100%" by zvsp, 1:01:36.02 | mupen64-rr, `.m64` | 206,947 samples, 221,761 VIs |

**4908M** (`Header.txt`, `SyncSettings.json`): core Mupen64Plus (BizHawk's
fork of the 2013 mupen64plus), `Core` 1 (mupen's cached interpreter),
`Rsp` 0 (HLE), `VideoPlugin` 4 (GLideN64, copying the colour and depth
buffers back to RDRAM), `DisableExpansionSlot` true, controller 1 plugged
in without a pak, 2-4 unplugged. Its log has one line per frame, and a
frame is a VI: BizHawk stops the core at every vertical interrupt, whether
or not the game read the controller (lag frames are in the log too, their
input unread). BizHawk runs two frames after power-on before the movie's
first. The movie soft-resets at frame 521 (the "game restart": the hard
mode file is saved, then the reset skips the opening). The stick is the
axes, or full tilt from the "A Up/Down/Left/Right" buttons.

**2053M, 2350M** (`.m64` version 3): one sample per read of controller 1
(Mupen64 0.5's PIF), 8 MiB, Glide64 and Jabo's audio. Sample 318 of both
is 0xC000, mupen64-rr's movie reset: the ROM closed and started again
(a power cycle, RDRAM cleared, the EEPROM file kept), not the reset
button. `tools/tas.py` plays it as BizHawk's core's hard reset
(`--m64-reset hard`, the default; `soft` is the reset button).

## How the core is set up

`tools/tas.py` (`play()`) matches what can be matched in 2.6.0 (with
`--bizhawk DIR`, BizHawk's own core, `BizHawkSession`, has its own frame
length, count per op, SI DMA time and zeroed EEPROM, and the rest below
is the same):

- **Frame length.** BizHawk's core times a frame as (V_SYNC + 1) lines of
  1500 counts, 789000 counts at NTSC's V_SYNC. 2.6.0 divides its VI clock
  by 60 and the lines, 811092 counts: 3% more CPU time a frame, so fewer
  lag frames. The clock isn't a setting, so at ROM open (m64p_vicount.c's
  `vicount_romopen()`) `tas.py` finds `struct vi_controller` in the core's
  memory (by the clock and the refresh rate) and sets the clock to
  1500 × 60 × 526. Frames are then 789000 counts, measured (`--vi core`
  leaves it).
- **Core parameters** (emu_ram.py's `Session`): `RandomizeInterrupt` off,
  `CountPerOp` 2 and `SiDmaDuration` 0x900 (BizHawk's core has both fixed),
  `R4300Emulator` from the movie, `DisableExtraMem` from the movie.
- **EEPROM:** BizHawk's blank one is zeros, 2.6.0's is 0xFF; the run starts
  from a zeroed file.
- **Controller:** BizHawk's input plugin (`mupen64plus-input-bkm`) answers
  the joybus itself for a controller without a pak: status `05 00 00`.
  2.6.0's own controller says `05 00 02`. m64p_inputscript.c does what bkm
  does (`--no-raw` for the core's).
- **Input:** a read during VI n gets movie frame n − 2 (`--offset`); the
  reset is issued at the start of its frame, as BizHawk does. `.m64`:
  sample k at the k-th read.
- **The RDP interrupt.** A real video plugin raises MI_INTR_DP when a
  display list has a full sync, and the core then delivers DP_INT.
  Without it this game submits one display list and never another (it
  waits for the RDP), which changes its timing completely. m64p_vicount.c
  now walks each display list for `G_RDPFULLSYNC` (`vicount_dp(1)`,
  `--dp`); every one of this game's has one. `shift-check` doesn't turn it
  on, so it runs as before.

Checkpoints, every VI: the overlay at 0x80043000 (identified against the
overlays of the ROM being run), the stage timer (`D_802AC610.unk30`, 0x802AB870
in jp, the clock shown in stages; it runs on through a lost life and
starts over with the next stage, so its value then is the stage's time, as
the clear screen shows), the resets, and the VIs where the game didn't
read the controller. For a build the timer's address comes from its ELF.

## How far 4908M syncs

**To its end, on BizHawk's core** (`tas.py run 4908M baserom.jp.z64
--bizhawk build/tas/bizhawk/dist`): power-on, the hard-mode file saved
and the reset at frame 521, the menus, then every stage of the any% route
(five worlds, from Blue Resort to Black Fortress), to the last fight (`ovl_10_13` from VI 75,901), with the clock at 4.99 when the
movie's input ends, as the encode's last frames show it. The stage times
(the timer when it starts over) are

```
1431 316 1911 2329 3554 423 2716 2521 5529 444 4296 2161 3568 381 4674 1641 5599 1338 7481
```

and the clear screens of the publication's encode (archive.org's
`bomberman64-tas-zvsp.mp4`, its frame n is about VI n − 120) show the same
fifteen (the four boss fights have no clear screen). `MOVIES` in
`tools/tas.py` has them, and `run` says whether a run matches.

The same run is BizHawk's own, VI for VI: BizHawk 2.8's Windows DLLs
(`mupen64plus.dll`, `mupen64plus-input-bkm.dll`, `mupen64plus-rsp-hle.dll`,
`mupen64plus-audio-bkm.dll`, out of its release) driven under wine by a
small harness as BizHawk drives them (frame advance, the debugger on, the
controller's pak type and connection set after attaching), with our
`m64p_vicount.c` built for Windows as the video plugin, give the same
controller reads, game frames, generator index and count register at
every one of the movie's 78,636 VIs as `BizHawkSession` on the Linux build
of the same source. (The harness isn't in the tree: it needs the release's
DLLs, and the Linux build gives the same.)

### What kept BizHawk's core from syncing

`m64p_inputscript.c`'s `InitiateControllers` filled the controllers as
mupen64plus 2.x declares them: `CONTROL` is four ints there (`Present`,
`RawData`, `Plugin`, `Type`). BizHawk's 2013 fork has no `Type`: three
ints. Written with the wrong stride, controller 1 came out right, but the
core saw controller 3 plugged in (another controller's `Plugin`, 1, landed
on its `Present`), answering with the core's own controller, and the
four words after the array were overwritten. The game polls every port,
so from its first read (VI 44) each frame ran a few instructions more,
the count register drifted by a few cycles, and the stage load drew from
the generator a different number of times (VI 1331): the enemies, the
crates and the first stage's outcome all changed. That was the "timing
question" this page used to blame on the video plugin. Besides, that core
asks the plugin about its controllers once, when it is attached (2.x does
at every start), so `BizHawkSession` now tells the plugin its controllers
and `CONTROL`'s size (`inputscript_control_ints(3)`) before attaching it.

How it was found: the run's per-VI log (controller reads, game frame, the
generator's index, the count register) against BizHawk's DLLs under wine
matched to VI 1330 in everything but the count, which differed from VI
44; the same harness on the Linux build with BizHawk's input plugin
(`mupen64plus-input-bkm` built for Linux) matched the DLLs exactly, with
ours it didn't.

Ruled out on the way (the run is the same with each): BizHawk's audio
plugin or none, its debugger on or off, `init_saveram()` or not,
and the MSVC build's `round`/`trunc` in `fpu.h` (`tools/bizhawk_core.sh`
builds with them, as BizHawk's DLL has them; 4908M plays the same without
them).

### The seed

The game seeds its generator from the cycle counter at boot (`osGetTime()`
in main_code's init, 78CA0.c's `func_8025E6A4`), and the movie depends on
it: the stage's enemies and crates come from it. On BizHawk's core the run
is exactly repeatable, so the clock's seed is too: 119,457,098 at power-on
and 55,693,450 after the reset (the second is the one that counts; the
menus don't draw from the generator), so a run with another (the shift
check's pinned 0x1997, or a shifted build's) plays the stages otherwise.

### On mupen64plus 2.6.0

Set up as above, the 2.6.0 run follows the encode through power-on, the
title, mode and file select, the hard-mode file saved and the reset at
frame 521, the title again, the file select, the world select and the
first stage's map and start (`ovl_0D_01` at VI 1301), and desyncs at the
stage's first move, around movie frame 1610: in the encode Bomberman
lifts his first bomb and throws it over the gate; here the bomb stays.
That core's timing isn't BizHawk's (its interrupts, its cycle counts, so
its seed and the moment each press lands), and nothing in its settings
makes it so; BizHawk's own core is the reference for this movie.

### The .m64 movies

On 2.6.0, Mupen64 0.5 read the controller at other moments during boot,
so the samples land elsewhere (the reset sample 318 comes at the title,
VI 464). On BizHawk's core (whose interpreter descends from Mupen64's)
the reset sample comes where the movie means it, on the hard-mode file's
save screen (`ovl_0B_06`, VI 553). Played as the reset button there, the
title isn't left in time and the game goes to its demos: mupen64-rr's
movie reset (v8, "reset v2") is a power cycle, not a soft reset
(Mupen64 0.5 closes the ROM and starts it again; no PRE-NMI, no wipe, the
EEPROM file kept). Played as BizHawk's hard reset (2026-12-04), both
movies sync through the second boot, the title, file select and world
select into the first stage (2053M's `ovl_0D_01` at VI 1275).

**The seed is what was left** (2026-12-10). The stage's enemies and
crates come from the generator, which the game seeds from the clock at
each boot (above, "The seed"), and Mupen64 0.5 times the boot a little
differently on its dynamic recompiler (its default core, `[CPU] Core=1`,
and the one these movies were made on) than on its interpreters, which time it as
BizHawk's core does:

| core | power-on | after the power cycle |
| --- | --- | --- |
| BizHawk 2.8's (its cached interpreter and its recompiler), Mupen64 0.5's interpreters | 119,457,098 | 55,725,016 |
| Mupen64 0.5's dynamic recompiler | 119,457,058 | 55,724,768 |

(Both movies' boots are the same, so are their seeds.) With the
recompiler's seeds the first stage is cleared in 1428 (2350M), the time
its encode's clear screen shows, and both movies go on through the
stages; with the clock's, BizHawk's core plays the same input into a
stage laid out otherwise, which isn't cleared, and the run goes back to
the world select (2053M at poll 4869, 2350M's frame 3969 after the
reset) and on into the attract loop. Nothing else of the recompiler's
timing matters to these runs: Mupen64 0.5's interpreter with the
recompiler's seeds set at the seeding gives the recompiler's run at
every one of 60,000 reads (the same game frame at each read, scene,
sub-mode, generator, stage timer; only the VI counts at some reads one
apart). So `tas.py` (and `emu_digest.py --movie`) sets each boot's seed
to the recompiler's (MOVIES' `seeds`, a breakpoint on the seeding,
78CA0.c's func_8025E6A4, setting a0; `--seeds clock` leaves the clock's).
Before the whole runs it was checked against that core itself: 2053M's
first 40,000 reads and 2350M's first 60,000 on Mupen64 0.5's recompiler
give BizHawk's core's stages; 2350M's 1428 (Blue Resort's first stage),
11669 (the same stage again, for its gold cards), 13619 and 3036 are
what its encode's clear screens show.

**The whole movies sync** (2026-12-10, `tas.py run 2053M baserom.jp.z64
--bizhawk build/tas/bizhawk/dist`, about five minutes; 2350M about
fourteen, the breakpoint turning the core's debugger on). 2053M's stage
times, all twenty:

```
1473 338 2161 3268 3859 448 4206 2559 7536 459 4136 2196 3858 434 5164 1881 6783 1384 8439 426
```

the any% route as 4908M's, through the last fight (`ovl_10_13` from VI
81,260; its timer starts over once in it, the 426), which is won: the
ending (scene 28:17) from VI 86,442, after the movie's last input. 2350M's
thirty-three:

```
1428 11669 1071 8539 5959 138 13949 3589 1068 13619 3036 3684 11218 7171 1068 8806 2578
14554 3616 1064 11411 4774 2319 14344 1386 20506 7574 408 1498 7856 2071 10121 206
```

every world's stages and bosses, some twice for their gold cards, the
last boss (`ovl_10_13` from VI 190,570, its timer starting over once,
the 408), then Rainbow Palace (`ovl_12_01` to `ovl_12_05`, the 100%
route's world), whose last fight is won: the other ending (scene 28:16)
from VI 224,490. Rainbow Palace opens only with every gold card, so the
whole route is the movie's. `MOVIES` has these as the movies'
`stage_times`.

How it was found: Mupen64 0.5 re-recording's own core (the 2013 import
of its source, mupen64-rr-lua's first commit, built for i386 Linux with
a headless front end playing the `.m64` by read and restarting the ROM
at 0xC000; no video, audio or RSP plugin: the core's own task timing)
matched BizHawk's core, seeds and all, on its interpreters, at every
one of 4603 reads into the desync. Its dynamic recompiler hadn't run on
a modern Linux (its code buffers come from malloc, which isn't
executable, and its calls into C leave the stack unaligned for SSE):
made executable and built with `-mstackrealign`, it gave the other
seeds and cleared the stage. Its count is 1332 behind the interpreter's
at the boot's first PI DMA (the same first VI), so its seed is too. The
plugins turned out not to matter (the run without them shows the
encode's times, and that core's plugins can't raise interrupts: its
`CheckInterrupts` is a no-op); ruled out on BizHawk's
core before that (the stage-1 run the same with each): mupen64-rr's
duplicate interrupt events kept, SP_STATUS 0x303 on the RSP's interrupt,
its audio interface without the DMA delay, osMemSize rewritten on every
early DMA, and an SP and a DP interrupt after every graphics task.
BizHawk's core's own recompiler (mupen64plus's x86-64 one, built without
`NO_ASM`) plays the same as its interpreter, the clock's seeds and all.
(The harness isn't in the tree: it builds Mupen64 0.5's source.)

## As a validation run

The run (on either core) is exactly repeatable, so it is a check: a
rebuilt ROM has to give the same checkpoints at the same VIs. The numbers
below are 2.6.0's run.
`build/jp/bm64.jp.z64` (byte for byte the original) does, all 80 of them.
The shifted build (`build/jp-shift/bm64.jp.z64`, unpinned) follows the
original through the first 14 checkpoints exactly (boot, reset, menus,
the stage, the game over and the opening at VI 7289), with one controller read fewer; then the attract loop's scenes come a few VIs earlier or
later (VI 8301 against 8306). That is the same timing effect as in
`shift-check` (the bigger DMAs change the cycle count and the RNG seed),
so `check --slack N` accepts a drift of N VIs. On BizHawk's core the
same drift changes the clock's seed, and with it the stages: a shifted
build doesn't follow 4908M past its first stage. There is no `make`
target: `make shift-check` is the check, and this is a longer smoke test.

## On the port

`port/tools/emu_digest.py jp OUT --movie 4908M` writes the gameplay
digest (docs/PORT.md, "The gameplay digest") along a movie's run, set up
as `run` is, and `port/tools/test.py tas BUILD` replays it on the port by
the game's frame, through the soft reset (docs/PORT.md, "The TAS").
4908M's is BizHawk's core's run (`--bizhawk`, which test.py passes for
it), the one that syncs, with the clock's seed: the digest has each boot's
(`# seed N`, from a breakpoint on the generator's seeding), and the
port's `--replay` seeds that boot with it. Since 2026-12-04 the `.m64`
movies' are BizHawk's core's too, with the power cycle (`# power VI` where
the ROM restarts, before the part's `# reset VI`); the port has no power
switch within a run, so test.py replays them a part per run
(PORT_REPLAY_PART, on the save the part before wrote), and both boots of
each are the same at every frame: 2053M's 317 and 84,562, 2350M's 317 and
221,182 (jp, x86-64). Until then they were 2.6.0's runs with the seed
pinned (0x1997, PORT_SEED). Since 2026-12-10 `emu_digest.py` sets the
`.m64` movies' seeds to their own core's ("The .m64 movies"), and the
digest's `# seed` lines are those. The whole runs so (2026-12-10, jp,
i386): **2053M's is the same at every frame**, 317 and 84,714 (the whole
any% route, the last fight and the ending), and test.py's `jp/tas-2053M`
is this run. **So is 2350M's**, 317 and 214,040 (the whole 100%
route, Rainbow Palace and the other ending), since a fix to the port
(2026-12-10, below); test.py's `jp/tas-2350M` is this run. Before it the
port hung at the second boot's frame 28,378, in scene 33:18 (leaving
Blue Resort's last boss, 137:16): `func_8022FDE8` (48600.c), which frees
every object, spun because its list still held an object while the
count `func_8022FC90` checks was 0. The boss's planks: each falling
plank's task (ovl_13_02's func_ovl13_02_8004A8E0) asks func_8026DCAC
for its cell with an `s32[3]`, and that function writes six words (the
cell and the position in it). On the N64 the other three land in unused
words of the frame; on i386 they overwrote the task's plank index, so
the task freed its plank but cleared another's pointer (0, which the
100% route's fight never drops), and the room's exit freed nine planks
a second time: the count fell nine short. The digest saw nothing until
the hang. The port gives the buffer six words (PORT_DCAC_LEN, as
54E40.c's and 5E3F0.c's callers had), and ovl_13_02's 8004A844 and
ovl_17_09's 80044198 (a single `s32`), the only other callers with too
little room (docs/PORT.md, "The TAS"). On x86-64 the extra words fell
somewhere harmless: the route below was the same there to frame 30,000
without the fix. 2350M's route from a warp to its first stage
(rooms.py's second `tas` target, `seg:56:16:537:206625:2350M`, as
4908M's) plays the same on the emulator as the movie, all 199 scene
runs at the same frames to the ending (jp), and since the fix the same
on the port at every frame, all 213,837 (i386 and x86-64, the two
ports' digests byte for byte).

On the port (2026-11-22, jp, i386 and x86-64): **4908M plays to its end
in sync**: the whole-game digest is the same at every frame, all 317
before the reset and all 73,577 after it (every stage of the route, to
the last boss and the movie's last input). It took two fixes to the
port's game code (docs/PORT.md, "The TAS"): a push in White Glacier's
first stage undone on little-endian hosts (an `s64` built from two
words), and a read through NULL in Black Fortress that crashed the port.
The `.m64` movies' 2.6.0 runs were the same at every frame (2053M's 84,941,
2350M's 221,427), and so are their BizHawk runs since (above).

`find_vi_clock()` looks only in the core's own mappings and the
anonymous one adjoining them (its .bss): a heap mapped after the core
sometimes held copies of the clock and the rate, and the clock was then
left as it was (about one run in five, a different run).
