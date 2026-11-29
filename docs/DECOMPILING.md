# Decompiling

How a text object becomes C, and what has mattered for matching so far.
The loop and the tools are DozerEncore's (a PC port of Blast Corps,
`../DozerEncore`, its
docs/DECOMPILING.md), adapted to one code image with overlays.

## The pipeline

- **A C file per text object.** An object is C when `src/` has its file,
  named as the asm is: `src/40300.c` for main_code's `asm/40300.s`,
  `src/main_code_entry.c`, `src/overlays/ovl_09_01/ovl_09_01_entry.c`.
  `tools/layout.py` makes such an object a `c` subsegment (`c_source()`),
  so the config still comes only from the generator: regenerate it and
  `layout.py --check` after adding or removing a file.
- **GLOBAL_ASM.** A function not yet decompiled is a line
  `#pragma GLOBAL_ASM("asm/nonmatchings/<object>/<function>.s")`. On
  extract, splat writes those `.s` files for every function of a `c`
  object that the C file doesn't define. asm-processor
  (`tools/asm-processor/build.py`) compiles the C and assembles the
  GLOBAL_ASM functions in their places. A file with no GLOBAL_ASM left is
  compiled by IDO directly.
- **Compiler.** IDO 5.3 (`tools/ido/5.3/cc`, decompals' static
  recompilation), `-G 0 -Xfullwarn -Xcpluscomm -nostdinc -non_shared
  -Wab,-r4300_mul -mips1 -32` and `-O2` by default. Per-file levels are
  lists in the Makefile (`G_C_FILES`, `O3_C_FILES`), the same in every
  version. `include/common.h` is included by every file: the ultra64 types
  (`include/PR/ultratypes.h`), `uintptr_t`, `VERSION_US`/`VERSION_EU`/`VERSION_JP`.
  Declarations shared between files go in `include/functions.h` and
  `include/variables.h`; a name only one file uses is declared there.

To start an object:

```
tools/c_stub.py us 80420                 # src/80420.c, every function GLOBAL_ASM
tools/layout.py us && tools/layout.py eu && tools/layout.py jp # the object becomes `c`
rm -rf asm && make VERSION=us extract    # splat writes asm/nonmatchings/80420/
make VERSION=us                          # still sha1-matching
```

Then, per function:

```
tools/m2c.sh func_80265C9C                       # a first draft
# replace the GLOBAL_ASM line with the C, then
make VERSION=us; tools/fdiff.py func_80265C9C    # OK, or a diff
tools/permute.sh func_80265C20 draft.c           # when it's close
nice -n 10 .env/bin/python3 tools/decomp-permuter/permuter.py -j16 permuter/nonmatchings/func_80265C20
tools/progress.py                                # per module, overlays per bank (--overlays: each); +drafts counts nonmatching/ too
```

- `tools/fdiff.py <function>` diffs the function in `assets/code.bin`
  against `build/<v>/code.bin`. The original's range is where the name says
  the function was, so one that came out longer still diffs against
  itself; branch targets are shown relative to the function and `jal`
  targets masked. `tools/asm-differ/diff.py -mw <function>` works too
  (`diff_settings.py`).
- `tools/m2c.sh` and `tools/permute.sh` need the function's `.s` in
  `asm/nonmatchings/`, so it must still be GLOBAL_ASM when the tree was
  extracted. Splat writes no `.s` for a function the C defines; to get one
  back, put the GLOBAL_ASM line back and re-extract.
- A C object changes nothing in a shifted build: the `SHIFT=1` image of
  the tree with the C should be byte-identical to the one built from the
  asm alone (`cmp` the two `build/<v>-shift/code.bin`), which is quicker
  than `make shift-check` and catches what `find_abs.py` can't (the shift
  pad after a module's entry went missing when the entry became C, until
  `ld_fix.py` matched `.c.o` too).
- `make setup` applies `tools/decomp-permuter.patch` to the permuter
  submodule (once; it checks first). It changes no score: it makes
  difflib scoring exact but faster, caches objdump's parsed lines and the
  unchanged parts of the C, and copies the function with pickle (1.7x on
  a whole-file -O3 dir, 5.6x on a bigger one). It adds
  `--score-func-only` (or `score_func_only = true` in settings.toml),
  which scores only the target function: at -O3 an edit changes other
  functions too, so check a 0 found that way against the whole object.
  Run whole-file dirs with `--stack-diffs` when the target is a frame
  slot: by default stack offsets aren't scored.
  The patch also keeps base.c's line of every statement (`#line`):
  pycparser's output otherwise splits a one-line macro into one statement
  per line, and IDO allocates temporaries per line, so the permuter's
  "base" wasn't the draft's code. `--algorithm words` scores as
  `tools/fcmp.py` does (words differing at the same offset, plus the
  length difference), so its base score is the draft's count; the other
  algorithms' scores don't track it. `tools/mkperm.py` keeps a draft's own
  `#line`s and marks every other definition `inline`, whatever its name.
- The permuter's "fake" matches (`if (1) {}` and the like) are accepted
  with a comment saying so; prefer a natural spelling when one is found.

## Types

A structure is defined once, in a header under `include/` grouped by
what it belongs to (`include/structs.h` for the general ones, the others
by game object), and every file that uses it includes that header. A file
that knows fewer of its fields uses the shared definition anyway; one that
knows more adds them there, as long as every user still compiles to the
same code. Two names for one thing (the same pool or entity, the same
function's parameter) become one: the address-named one, or the one more
files use. A type only one file uses may stay in that file. Moving a
definition out of a file with `#line` fakes (9CAB0, AD5B0, some
overlays) shifts its lines: lower every `#line N` below by the lines
removed above it, or as1's order changes (the whole file must shift
alike). The same goes for lines added to a header such a file includes
before its `#line`: 0A_01, 0A_06, 0B_06 and 0F_01 include gfx.h, and 16
more lines there changed their code (41FD0's viewport went in 41FD0.h
instead), so a type for gfx.h is checked against the overlays' objects too.

A word the code also reads by halves (`lh` at its offset 2) is a union,
not a byte view: `WordHalves` (common.h: `w`, and `h.lo`/`h.hi` in the
host's order) where the port keeps the word whole, as the players' unk18
and unk1C; a pair of halves in memory order where the port's data
converts them as halves (model.h's `UnkChunk.unk4.pic`, a picture's
width and height). IDO's code is the same for either.

```
tools/structs.py             # the definitions, the duplicates
tools/structs.py --check     # non-zero on (a), (b), (d) or (e) not allowed, or (c)
tools/structs.py --json out.json -v   # everything, with each (b)'s and (e)'s files
```

It parses every C file of `src/` (not libultra's or libmalloc's) with
clang as the ROM build sees it (IDO's include path and defines, no
`TARGET_PC`), laid out for i386 with `-malign-double` (the N64's o32
layout), and takes the definitions in `src/` and `include/` from clang's
AST and their sizes and offsets from `-fdump-record-layouts-complete`. A
definition is one place, however many files include it. It reports (a) a
name defined in more than one place; (b) different names for the same
thing: a `D_` symbol's (pointee or element) type, or a `func_`'s
parameter or return type, named differently in different files, with
how their layouts compare; (c) one name defined with different layouts
(sizes, or fields' offsets and types); (d) different names with the same
layout (any structure of two fields or more), whatever uses them; (e)
one function declared with different types in different files (its
return, a parameter, how many parameters), a ZeroJump stub's
declarations counting as its target's (below).
`--check` fails on (a), (b), (c), (d) and (e). A (b) that is one symbol of
different types for a reason goes in `ALLOW_B` with the reason: so far
only `func_802391F0`'s return, the running task's argument (530C0.c),
which each task reads as its own. A (d) of different things that happen
to share a layout goes in `ALLOW_D` with the reason: 7D840's `RectF`
and `RectI` and the four-float and four-word types that share theirs,
gfx.h's `Gfx_80225840` and 85A10's `Acmd` (two words), and the generic
pairs, triples and quadruples of unrelated things (a model object and two
words, two or three words, two or four halfwords: a glyph's extent, a
cache page, a texture frame, a task's tile). `--version eu`/`jp` parses with that version's `#if`s. (b) misses
a view that comes through a cast (8A7A0's was `#define PLAYERS ((Player87 *)
D_800AEDF0)`) or a file's own type for a pointer field, so a merge is
worth a look at the files' other local types of the same object. The
overlays' ZeroJump stubs are the other way in: one id is one main_code
function (the port's `gen/zerojump.c` maps them: `/* 0x180E ->
func_80232B04 */`), so the types the overlays give one id's parameters
and return are views of one object. (e) finds them: it reads each stub's
id from `asm/*_zerojmp.s` (or `port/snapshot/us` without an extract),
and the module tables and their registration (`func_80297D30(0x2C,
D_802A1D70)`) from the C, so a stub without its id in a comment counts
too. A position where two or more structure types meet fails `--check`
unless it is in `ALLOW_E` with the reason: the task's argument and
7D840's `Gfx` for 426E0's `Gfx_80225840`. The other differences (an `s32` for a `u32` or a pointer, a `void *` for a
structure's pointer, a `void` return for an `s32`, fewer parameters:
254 in us, from about 400 before "Prototypes", below) are listed with `-v`,
and each is a line of `tools/structs_allow_e.txt` (function, role, a
reason class such as `narrow-int`, `void-read-v0`, `m2c-placeholder`,
`vec3f-f32` or `callback`, the versions it differs in). `--check` fails
on a difference the file doesn't have for the version, and on a line of
the version's that no longer differs (resolved: remove it).
`tools/structs.py --update-allow --version <v>` rewrites the file for one
version (run it for us, eu and jp): a new line gets a guessed class, and a
line keeps the class it has, which can be bettered by hand; several are what a match or the port needs (PORT_RET, a halfword
argument), and proto_check.py checks the ones that matter where pointers
are 8 bytes.

It also counts the byte offsets left in `src/` and `include/` (m2c's
`M2C_FIELD`, from a draft not yet typed, `#define`s and comment lines
aside; common.h's `PORT_FIELD`, `PORT_ELEM` and `PORT_AT`, the port's
way to the same offsets, went with the last of them), per file, every run; `--check` fails if the total is
above `OFFSET_BASELINE` in the script (0 on 2026-11-28, from 3163:
6BBE0's, ovl_13_02's, 54E40's, 48600's, 80580's, 8A7A0's, 5E3F0's and the
overlays' (0B_02, 0B_03, 13_01, 14_01, 14_02, 15_01, 15_02) are fields now), and says to lower it when it is below, so
that no file's count can rise. A file's offsets go by giving its
objects their struct types: the base's variable or parameter typed (an
`f32 *`, `u8 *` or `s32 *` that holds an object), each offset the field
at it (added to the one definition where it was a pad), a different
type at the same offset a cast on the value where that gives the same
code (`switch ((u32) p->unk14)`), and a register-family local that
holds several objects (m2c merges them, and the frame keeps one slot)
the majority's type, the others through casts. 6BBE0's typing changed
its code in a few places, each fixed in C: an `s32` field for unk94
(`= -1` shares its constant with a later compare; the `u32` switches are
`(u32)` casts), the operand order of two compares (typed, the
other operand was loaded first),
one local for func_8025DC60's two objects (a second moves the frame),
and an unsigned read of unk4 twice as `*(u32 *) &p->unk4` (a cast on an
`s32` read is merged with the others).

The pointer casts that stand in for a type are counted the same way:
`(u8 *)`, `(s8 *)`, `(s16 *)`, `(u16 *)`, `(s32 *)`, `(u32 *)`, `(f32 *)`
and `(void *)` with an operand after them (a prototype's `(void *)`
parameter doesn't count, nor a `sizeof(void *)]`), `#define` and comment
lines (and comments within a line) aside, per file;
`--check` fails above `CAST_BASELINE` (203 on 2026-11-28, from 435) and says to
lower it below. A cast
goes by typing what it stands for: the variable, parameter, static or
field that holds the object, a variant's fields as a union where one
kind holds a pointer and another a number there (model.h's `UnkChan`
and `UnkTrack`: a key list's arrays, or a curve's key set and its
`UnkCurve`), a function's position as a `Vec3f *` where
its callers' are `Vec3f`s (an `f32 x[3]` local as a `Vec3f`, `x[1]` as
`x.y`; 6BBE0's position helpers func_80251994, func_80251C48,
func_80251EE0, func_80251BDC, func_80252658, func_80252598,
func_802526A0 and func_80255224 take `Vec3f *`, with their callers'
`f32 [3]` locals and the tables D_802A0FC0 and D_802A1008 as `Vec3f`s:
some 150 casts), a `Vec3f` handed to an `f32 *` parameter as `&v.x`
(func_8022FF58, func_80233C80, func_8022F808), no cast where the
parameter is a `void *` (func_80238A10's task argument), a ZeroJump view of the type the callers pass (an overlay's own
declaration where its callers differ from the header's, as for 0x182C,
`f32 *` in the header and `Vec3f *` in 15_02, 15_01 and 14_02), and an
integer kept as an integer (15_02's 80046064 id, 14_01's 80048D48).
What's left is mostly genuine: an integer passed as a task's word
(ZeroJump 0x1900 takes a `void *`, which some tasks read as a pointer
and others as a number), a float's bits in an integer argument
(`/* fake: */` where only that matches), a library call's argument, an
address in a loaded file (`(u8 *) file + e->offset`, its chunk or
picture), a word stream read as ints and floats (45170), a `-1`
sentinel, and byte buffers (AD5B0's EEPROM blocks, func_8022616C's
reads: as a `void *` its copy moves the prologue). An
`f32 x[3]` local can't always become a `Vec3f`: uopt may order a sum's
operands differently (15_01's 80044C1C keeps its nine arrays, marked).

Casts from one struct pointer type to another are counted too, per file,
the same way: a cast to any capitalised type name's pointer (`(Ent88 *)
p`, `(struct X *) q`, `(Vec3f *) pos`) with an operand after it, but not
to the SDK's display-list and message types (`Gfx`, its word view
`Gfx_80225840`, `Acmd`, `Mtx`, `Vtx`, `OSMesg`: a display list built in
a buffer, a message's word), not a constant (`(T *) -1`), and not a
function pointer's parameter list (`(*f[])(T *) = {`); `--check` fails
above `STRUCT_CAST_BASELINE` (161 on 2026-11-28) and says to
lower it below. Such a cast mostly means a variable has the wrong type,
and goes the same ways: a function that returns the object returns its
type (func_802391F0, the task's argument, is `void *` in the files that
read it as an object: 6BBE0, 48300, 48600, 54E40, 8A7A0; those that
read a number convert it), a table its callers copy whole is defined as
that type (5E3F0's `Tbl4_5E3F0` id lists), a buffer of object pointers
is an array of them (6BBE0's func_80254DC8), a struct's three floats a
`Vec3f` where it is passed as one (86680's D_800BD778), and an extern
the type its owner defines (6BBE0's D_802AC760 and D_802AC820,
54E40's `s32 [2]` and `UnkStruct_80288040 *[2]`). 80580's sound files are libaudio.h's
`ALBankFile`, `ALBank`, `ALInstrument`, `ALSound` and `ALWaveTable`, the
'T2' relocation a `SND_PATCH` macro like the library's own (bnkf.c's
`PATCH`), and the port's reading of the records `SndSoundFile` and
`SndWaveFile`. What's left: a local the original keeps for several
objects (6BBE0's func_8025DC60, func_802553D4, func_802530A8, 10_13's
8004574C: each declaration says `/* fake: */`), the task's argument
dereferenced at the call, an end-of-array symbol compared against (the
N64's next name), an address in a loaded file, word tables a function
reads as halves (97610), the function pointers handed to func_8022A328
as its model, and fakes that match only so.

The overlays' shared structures are in `src/overlays/common/types.h`,
each under the name the first overlay that has it gave it (its address
there), with a comment saying which overlays use it: the handler's state
(`UnkStruct_ovl0C_01_8004A9C8`, 30 overlays), a model placed in the stage
(`UnkStruct_ovl0C_01_8004A54C`, 28), an object and its position, the 0C
bank's gates, switches, crumbling blocks, lifts and movers, the 0E and 0F
banks' movers, placed models, particles and doors, the 10 and 12 banks'
returns, and so on. An overlay with such a type includes the header after
common.h.

The merged objects so far, all in `include/structs.h` unless named:
`UnkStructA`, the object pool's object (D_800A3F00, 0x80, 48600's
whole layout); `UnkStructA_40`, its unk40, the model object (the pool
D_800A0D00, 0x50, 426E0's), with `UnkStructA_40_48` its animation slots
and `UnkStructA_40_48_4` one slot (0xC, indexed: `unk48->unk4[1].unk4`,
where the overlays had a 0x18 pair); player.h's `UnkStruct_800AEDF0`
(the players); model.h's `UnkInst`/`UnkNode`/`UnkJoint` (47A80's) and
`UnkTexOwner` (D_80098C18); grid.h's `UnkCell_800B15D8` (a row of
cells); `Step3C`, a path step (UnkStructA's unk3C, what the overlays pass
to func_80232B04, ZeroJump 0x180E); `UnkStruct_802B0260`, a sprite slot
(what func_80287DC0, ZeroJump 0x1A00, returns; it was also `UnkStructC`
and seven overlay views); `UnkStruct_802ACF08` (D_802ACF08's rows, also
6BBE0's `SeqOut`); `UnkStruct_802AC610` (D_802AC610, what
func_8023A840, ZeroJump 0x0F0B, returns: it was `UnkStruct_8023A840`, 12
overlays' views and 40 files' `s32 *`, `void *` or `void`, whose `*f()`,
`p[4]` and M2C_FIELD reads are its fields by name); `UnkStruct_802363BC` (a camera
move, ZeroJump 0x170B's argument; 0D_01's, 0D_03's, 0D_06's, 13_01's and
13_02's views); `PakDir`/`PakFile` (what ZeroJump 0x1C05 fills in);
`UnkStruct_802B03C0` (B11F0's pictures, ZeroJump 0x3106);
`UnkStruct_80090440` (97610's list nodes, ZeroJump 0x2302); model.h's
`UnkTexSlots`/`UnkTexSlot` (426E0's; UnkStructA_40's unk4C, ACA00's
views) and `UnkModel` (now tagged: UnkStructA_40's unk3C). Several views
were of `UnkStructA_40`: what func_8022A328 makes, and so what
func_8022A6C4, func_8026D4B0 (ZeroJump 0x1510), func_80297804 (0x3100)
and func_8027EFC8 (0x2407) return and func_8029279C (0x2C03) takes;
0F_01..04 and 17_09 had 0x1510's as an `UnkStructA` (the same code: they
only set its unkC). 0A_06's buffer for 0x1C05 was an array of 0x1C
records read 4 bytes off (a file's fields at unk4..unk10, its name's
last four in the next record); it is a PakDir in 0x1C0 bytes of its
0x1C4, so a sixteenth file's name ends in D_ovl0A_06_80047700 on the N64
(the port gives it a word more). No type has a second name (926A0's
`Obj926`/`Sub926`, 0A_01's `Entry`/`Entry2`, 0B_03's `Inner` are gone).
gfx.h's `Gfx_80225840` (47A80's Gfx; it stands for
gbi.h's `Gfx`, which 7D840 uses) and `Vtx_ovl0A_01` (gbi.h's `Vtx_t`).
The game's C keeps `Gfx_80225840` rather than gbi.h's `Gfx`: the SDK's
is a union with a `long long` (8-aligned, which would move the .data and
.bss that hold commands, and its words are `.words.w0`), and the overlays
don't include gbi.h; on the port both are two pointer-wide words
(port/include/sdk/PR/gbi.h), so 426E0's and 7D840's declarations of
func_8026437C agree there. Where a file had a field as an array and the
merged type has scalars, or the other way round, the code may need the
old form to keep its registers: 48600's func_80231434 reads the parent's
place as `(&...->unk10)[i]` (UnkStructA's unk4C and unk58, once read as
`(&o->unk4C)[i]`, are Vec3fs, whose `.x`/`.y`/`.z` keep them). Other
field triples used as one vector are Vec3fs as well: a player's
position (player.h's unk0), Rec926's position and scale (unk1C, unk28),
a bonus item's position (bonus.h's unk24), D_80090440's nodes' place
(unk1C), a camera move's four steps (UnkStruct_802363BC's unkC, unk18,
unk24, unk30) and 0A_01's `Entry`'s unkC; triples whose components go
their own ways stay three fields (UnkStructA_40's unk10-unk30, some
8500 component uses against a dozen `(&...)[i]` reads; UnkStructA's
unk68-unk70, Slot30's, Ent88's, the camera angles of
UnkStruct_802ACF08). A word two kinds of object use differently
keeps the majority's type, the others reach it through a cast
(ovl_12_01-04's floats in UnkStructA's unk18/unk1C, 8A7A0's halfword
of a player's unk1C). The overlays reach the pool object, the model
object and its slots through structs.h's types (their own views, `Obj`,
`Obj_0D02`, `Inner`, `Anim2` and the rest, are gone; a 0x18 slot pair's
second half is `unk4[1]`, a view's `f32 unk58[3]` is the Vec3f `o->unk58`).
Later merges: os.h's `OSMesgQueue` for the game's queues (412F0, 52270,
53D70, 80580, 85A10; what func_80001480, ZeroJump 0x0119, returns;
structs.h's `UnkStruct_802A5330` is left only for AD5B0's extern);
`UnkStruct_8022DBBC`, ZeroJump 0x183A's task argument (a model object, a
sound and its count; five overlays' views), with 48300's `Rect40` a
model object (`UnkStructA_40`); 0x1834's return and 0x1836's list are
pool objects (`UnkStructA`, 10_01..06's views gone); `UnkStruct_800BCFE8`,
a player's state (6BBE0's D_800BCFE8 entry, what func_8025E0DC, ZeroJump
0x2D03, returns; 0D_07's, 10_13's, 12_05's and 12_06's views; every
field typed from 6BBE0's offsets, its grid cells grid.h's
`Unk8026DCAC`, now structs.h's, and unk98 6BBE0's `Seq`); every
overlay's and 87730's, 9BFD0's and B11F0's copy of the display-list
command is `Gfx_80225840`, and the draw callbacks (func_8026D4B0, 0x1510,
and func_8022A328) take the model object 426E0's func_802289C0 calls
them with; `UnkStruct_8014B008` (404C0's cache page, what func_8022638C
fills in: 926A0's `Info926`); 6BBE0's `Unk6BBE0_8` is its `SeqB`; 0B_03's
and 0B_05's menu tables are 995C0's `UnkStruct_8027F0C4` (0B_01's and
0B_02's are still `u16` arrays). types.h has the overlays' fade/box
(0B_01, 0B_05, 0B_06), the 0D set-up table entry (`Trio_0D01`), 0F_02's
and 0F_04's switch state, 0F_01/02/04's route step, the 0E and 17 tasks'
tile argument, 0F_07's and 0F_10's task argument and 17_07's and 17_10's
model.

A name at a fixed address (undefined_syms_auto.txt: the work area, the
archive's buffers, the framebuffers) is declared by every file that uses
it, and one of them, main_code's file that owns it, declares it
`PORT_FIXED` (common.h) instead of `extern`: `extern` for IDO, the
variable's definition in the port's default layout (docs/PORT.md, "Their
C types"). That declaration has the object's whole type and size
(`PORT_SIZE(n)` where the C has `T x[]`); port/tools/gen_regions.py fails
the port's build if two files define one.

## Prototypes

A main_code or boot_code function that other files call is declared once,
in its object's header `include/<object>.h` (`include/48600.h` for
`src/48600.c`'s), with the definition's signature (its PORT_IP, PORT_RET
and parameter names as written there). The callers include the header in
place of their own `extern` prototypes, and the defining file includes it
too, so that the compiler checks the definition against it. A header
includes the topic headers its types need (`model.h`, `<ultralib/ultra64.h>`
for an `OS...` type: in `<>`, so that the port's `port/include/sdk` comes
first). A file's declarations of its own static functions, and of global
ones only it calls, stay in the file. `include/functions.h` (which common.h
includes everywhere) is left with the one declaration of 87190's
func_8026CE28/func_8026CCBC, 426E0's func_8022A1E8/func_8022A6C4 and
main_code's ZeroJump stubs (asm).

**48600 keeps its declarations.** IDO lays out 48600's function statics
(`static f32 *D_802A5560;` in a function) in `.bss` in an order that
follows the order the functions it calls are first declared in: one
prototype of a called function moved up a few lines moves them (an unused
prototype doesn't). So 48600 doesn't include the headers, and its
prototypes stay where they are; moving functions.h's four would move them
too (functions.h comes before 48600's own). No other file has shown it.

**What is left in the files.** A caller keeps its own declaration where
it can't take the definition's:
- an `s8`/`s16` parameter (func_80227BAC, func_80270C24) or a narrow return
  (func_8026DC74's `u8`) that the caller declares as an int: with the
  definition's the caller narrows the value itself, and the code changes;
- a `void` definition whose callers read its value (`$v0`: func_80239094,
  func_8022979C, 48600's func_80231274, ...);
- a definition whose parameter is m2c's placeholder (`u8 *`, `f32 *`)
  where callers pass a structure or hold the object in an integer, or the
  reverse: where every caller compiles the same, the definition takes the
  structure and the callers that hold the object in a `u8 *` or an `s32`
  cast it at the call (48600's object functions and func_80230CB4's and
  func_802311E8's returns, 8A7A0's func_802700EC, func_80270080 (a
  `Ctl87`), func_80270BA4, func_802733C8 and func_802703B4 (an `Ent88`),
  87D80's func_8026E6E4, func_8026E938 and func_8026EAF8, 5E3F0's
  func_802443F4). A vector is an `f32 *` (what most callers pass): a
  caller's `Vec3f` passes `&v.x`;
- a declaration in 54E40 or AA580 (a fakes pass works there) that differs
  from the definition: both files include most headers, so the header
  can't take the definition's type either, and the other callers keep a
  declaration of their own with the definition's types (func_80232D18,
  func_8022F550, func_802443F4, func_8026E938, func_8022A328: 54E40's
  `void *`; func_8023A834, defined in 54E40 as `s32 *`, which 5E3F0 and
  6BBE0 declare as returning `UnkStruct_8023A834 *`);
- a definition or a declaration under `#if` (func_802268F4's TARGET_PC
  parameter), and the fakes that need a declaration of their own (1050's
  `s64 func_80000698`, 7D840's func_8026437C with gbi.h's `Gfx`).

A function pointer parameter has a typedef where its users share it:
gfx.h's `UnkCb_8026D4B0` (a model object's draw callback, which its unk3C
holds in place of a model when unkC has 2: func_8026D4B0 takes one, and
func_8022A328's callers cast theirs to the `UnkModel *` it takes) and
AA580.h's `UnkCb_802909FC` (what func_802909FC calls with a tile's
attributes). structs.py reads such a typedef as the type it names, and
port/tools/gen_zerojump.py has them in its TYPEDEFS (a pointer).

`tools/structs.py -v` lists them ((e)'s "other" differences, with the
overlays' ZeroJump stubs, below, counted against their targets). The
headers were made by `scratch/protos/gen.py` (a plan from clang's AST:
each declaration of a function against its definition; the ones that
differ taken one group at a time, with the ROM's objects compared and the
port built at `-m32` and x86-64).

**The overlays' ZeroJump stubs.** Every overlay has the same table of
stubs at its own addresses (`func_ovl0C_01_80048F08` is 0C_01's 0x0F0B),
so one id is one main_code function, and `src/overlays/common/zerojump.h`
declares each id once, as `ZJ_<id>`, under `#ifdef ZJ_<id>`. In place of
its stubs' prototypes an overlay defines the name of its stub for each id
it calls (`#define ZJ_0F0B func_ovl0C_01_80048F08`) and includes the
header after them; the calls keep the stubs' names. The shared code in
`src/overlays/common/core.h`, `core_d.h` and `core_0c.h` calls its stubs
by these `ZJ_<id>` names, so an overlay that includes it defines them
(0x1704, 0x1708, 0x1709, 0x1904, 0x2B04) like any other. An id no code
calls isn't defined (no overlay calls 0x0000, the module registration;
its stub's `const char *` in five overlays was a first draft's misreading
of splat's one symbol over the first stubs as 0x0100's debug print). A declaration is the target's (from its `include/<obj>.h`
or its definition: its PORT_IP/PORT_RET and parameter names) where every
overlay compiles to the same code with it, ROM and port; otherwise it is
the overlays' view, and its comment says how it differs and why:
- an int where the definition has an s16 or a u8 (0x150D's halfwords,
  0x2800's), an s32 for a u32 (0x1904: a float argument converts
  differently), an int return for a u8/u16 one: the callers' code changes
  with the definition's (as above);
- a value the callers read where the definition is `void` (0x1003, 0x1500,
  0x1816's `UnkStructA *`, ...);
- the structure the overlays pass or read where the definition has m2c's
  placeholder or a `PORT_IP(s32)` (48600's `u8 *`/`f32 *` objects: 0x1807,
  0x180B..0x180E, 0x182B; 0x1012's and 0x101A's `UnkStructA *` return;
  87D80's 0x0D0E), the callback types the overlays register (0x0E02,
  0x0E03, 0x0F08 take a `void (*)(UnkStructA *)`), the `f32 *` or `void *`
  most overlays pass where the definition has a `Vec3f *` (0x1718,
  0x1722..0x1727, 0x2A0B, 0x2B05), 97610's file-local types (0x2300,
  0x2303's `u32 (*)[3]`).

An overlay whose view is still another keeps its own declaration, with
`/* 0x<id>, kept: <reason> */`, and doesn't define the id: its callers pass
a `Vec3f *` where the others pass an `f32 *` (0x1803, 0x1806, 0x2601,
...), it calls the stub without its argument (0x1A00 and 0x1E0A in the
0x10 bank, tasks.h), a narrower type changes its code (0D_01's u32 for
0x1812, 0F_02/0F_04's s16 for 0x2801), it passes a pointer through a
`PORT_IP(s32)` parameter (kept so that port/tools/proto_check.py sees it
at the stub; 0A_03's 0x1904, whose `ZJ_1904` it defines after the
header's include, for core.h), or jp's `#define`s make two of its stubs one (0B_05's 0x2503
and 0x250D). `scratch/protos2/gen.py` wrote the header and the overlays'
lines from their original declarations (`choice.txt` and `keep.txt` there
hold the decisions; each was checked by the ROM's objects in us, eu and
jp, `scratch/protos2/bisect.py` finding the id that changed one, and by
the x86-64 port's errors).

## NON_MATCHING drafts

An `-O3` object can't keep GLOBAL_ASM functions: IDO inlines, orders and
allocates across the whole file (below), so its functions come out right
only with all of them C, and it goes into `src/` only once every one
matches. A complete draft that comes
within a few instructions goes into `nonmatching/` instead, at the path
it will have in `src/` (`nonmatching/overlays/ovl_0E_12/1D6120.c`, plus
its `_entry.c` if drafted). Nothing builds it into the ROM: the object
stays asm, every sha1 is unchanged, and the C is there for the PC port and
for the next matching pass. It is outside `src/` because `tools/layout.py`
makes any `src/<seg>/<obj>.c` a C object. An `-O2` or `-g` object doesn't
go there: it is compiled function by function, so a near miss stays in
`src/`, beside its asm (below, "-O2 near misses").

Each draft starts with a comment giving its flags, the words that still
differ per version, and what differs, function by function:

```
/*
 * NON_MATCHING: ovl_0E_12's game object, complete; not in the ROM.
 * flags: -O3
 * differing words: us 5, jp 5
 *
 * - func_ovl0E_12_80043164 (3 words): ...
 */
```

`tools/nonmatching.py [draft.c ...]` compiles every draft (or the ones
named) with its flags and compares it with the extracted version's
original, function by function (`tools/fcmp.py`'s comparison, which it
imports): the functions that match, those that differ with their word
counts, and the total. A function already C in `src/` is found in the
linked build's map, so `make` first. `make nonmatching-check` runs it with
`--check`, which fails if a draft doesn't compile or differs in more words
than its header records for the version, so a change to a shared header
or a tool can't silently make a draft worse. When a draft gets better,
lower its number.

Once a draft matches in every version, it moves to `src/` as any C object
does: `git mv` it, drop the header's NON_MATCHING lines, add it to the
Makefile's `O3_C_FILES` (and `MIPS2_C_FILES` if `-mips2`), regenerate the
configs (`tools/layout.py`) and extract again, then give it its data
(below). Until then `data_split.txt` doesn't list it: its data stays in the
module's asm blocks, though the draft defines it. A 0-word draft can still
fail to link or to match a version's sha1. The comparison checks where
each relocated word points (`tools/fcmp.py` resolves every %hi/%lo/jal
target against the extracted asm, `R(wrong: ours vs orig)` with `-v`), but
a call through a ZeroJump stub a version lacks (jp has fewer) only shows
up when it is built. ovl_0A_06's jp calls 0x2501/0x2503
where us calls 0x250C/0x250D.

### -O2 near misses

In an `-O2` (or `-g`) object each function is compiled on its own, so one
that doesn't match yet keeps its asm in the ROM build and its C sits
beside it in the same `src/` file:

```
#ifdef NON_MATCHING
/* 15 differing words (us 15, eu 15, jp 15): the loop counter is kept
   where the original tests the source pointer against its end */
void func_8028A154(void) {
    ...
}
#else
#pragma GLOBAL_ASM("asm/nonmatchings/A4860/func_8028A154.s")
#endif
```

The ROM build doesn't define `NON_MATCHING`, so it takes the asm and the
sha1 is unchanged; the PC port builds with `-DNON_MATCHING` and gets the
C. The comment right after the `#ifdef` gives the words that still differ
per version (`tools/fcmp.py`'s count for that function) and what differs.

`tools/nonmatching.py` checks these too: with no paths it takes every
`src/` file with an `#ifdef NON_MATCHING` block besides `nonmatching/`,
compiles it with `-DNON_MATCHING` and the Makefile's flags for it, holds
each block's function to its comment's count for the extracted version,
and requires every other C function in the file to match. So `make
nonmatching-check` covers them, in each version extracted. When one
matches, drop the `#ifdef` and the asm.

## Compiler flags: the evidence

- **`-mips1`** for Hudson's game code: main_code's text up to its ZeroJump
  block and every overlay never read a loaded register in the next
  instruction (a nop or a scheduled instruction fills each load delay
  slot; the few hits a scan finds are loads in a branch's delay slot) and
  never use branch-likely. boot_code's libraries do both: they are
  `-mips2`, as libultra is. So are the objects after main_code's ZeroJump
  block (`beql`), libultra's gu code and the game's own after it (phase
  3), but not Hudson's allocator first there (`B3B70`, gmalloc.c: `-g
  -mips1`, docs/LIBMALLOC.md). Compiling 40300.c `-mips2` changes it. The game's own C there
  (`B6680`, render-mode and combiner strings, matrix rotations) is listed
  in the Makefile's `MIPS2_C_FILES`.
- **`-O2`**, not `-O3`, for 40300 and 80420: the same C at `-O3` gives the
  same function bodies but in the reverse order within the object (IDO 5.3
  `-O3` emits a file's functions last to first), and at `-O1` the code
  differs. The Bomberhackers/bm64 Makefile builds at `-O2` with a list of
  `-O3` files (10D0, 13F0, sched, 412F0, 41FD0, 52270, 530C0) and a note
  that "a majority of the gamecode" may be `-O3`. That is evidence, not
  proof: check each object, the function order is the quickest test.
- **`-O3` objects show it in their code**, so an object can be classed
  before any C is written (m2c on its asm: "saved_reg_*" or "unset
  register" in its output is the giveaway). IDO 5.3 `-O3` (umerge/uopt
  across the file):
  - inlines a file's small functions into their callers in that file, and
    still emits them (40FB0: func_80226860 holds func_80226818's and
    func_802267E0's bodies; 53D70's func_802395A8 holds four copies of
    func_8023957C);
  - allocates registers across calls within the file: a caller keeps a
    value in a caller-saved register across a call to a function of the
    file that doesn't touch it (9BFD0: func_80282034 keeps `a1` in `t2`
    across func_80281FA0), a callee reads its caller's `s` registers, and
    a `static` callee may take an argument in a non-argument register
    (ACA00: func_802922A4 passes func_80292200 its second argument in `t0`);
  - emits the functions in the order it processes them: last to first in
    the source, except that a function's callees from the same file come
    out just before it if they haven't yet. So the source order is the
    reverse of the object's (40FB0.c is written last function first).
    In detail (small test files): the callees come out in the reverse
    order of their last calls; a `static` is emitted only that way, when
    its first caller is (its stub too, if it was inlined everywhere); a
    global at its own turn, unless a caller processed before it pulled it
    out. A helper defined above its caller (processed after it) therefore
    sits just before the caller, one defined below at its own place:
    9A5F0's text-drawing helpers come out ahead of their caller in the
    object, so they are above it in the source. A global is inlined only
    if small (4E030's func_80233C30 isn't); a `static` of the same size
    is.
  - does all this per file only: `cc -O3 a.c b.c -c -o x.o` (uld links
    the files' ucode, usplit/umerge then treat them as one) makes one
    object, not two, and behaves as for the files concatenated, so a
    "unit" is just a file. The sign of a function inlined from a part of
    the asm that splits off by padding or order: it leaves no stub (an
    inlined static leaves its `jr ra` stub, an inlined global its body,
    and either adds its 8-byte frame area to the caller, so a macro
    doesn't stand in). 8A7A0 is such a case: its second half (from
    func_80273F30) inlines the first half's helpers without stubs, and
    as one file defined in three runs (src/8A7A0.c's header) it comes
    out in the asm's order with the asm's `.rodata`.
  - moves a float argument that arrives in an integer register straight
    to a float register (`mtc1 $a2, $f16`), where `-O2` stores it to its
    home slot and reloads it (`sw $a2, 8($sp)` ... `lwc1`). A function
    taking three floats shows it at once (4DE50's func_80234500, 4ED50's
    func_802346C8).
  Seen so far: boot_code's 10D0, 13F0 and 14B0 (the scheduler), 404C0, 40FB0, 412F0, 41FD0, 426E0, 46300, 47A80, 48600, 4DE50, 4E030 (4DE50's second half:
  its wrappers call 4DE50's compares with a `jal`, which -O3 would inline
  in one file), 4ED50, 52270 (jp's func_8023876C has no TV-type
  switch: `#if VERSION_JP`), 530C0, 53D70, 54E40, 5E3F0, 6BBE0, 78CA0, 78F60, 80580, 85A10, 86680,
  87D80, 8A7A0, 93850 and 949A0 (949A0 split off 93850 at 0x8027A1A0, text_objects.txt
  has why), 96540, 97610, 995C0, 9A5F0, 9BFD0, 9CAB0, A8DE0, ACA00, AD5B0,
  AFBF0, B11F0, B6680 (`-mips2`), ovl_0A_02-05's, ovl_0B_04's, ovl_0B_06's, ovl_0C_03's, ovl_0E_09's, ovl_12_02's, ovl_12_04's, ovl_17_01's, ovl_17_07's and ovl_17_10's objects are `-O3`; 5E090, 87190, 87730,
  99F40 and A4860 are `-O2` (no
  inlining between functions that call each other, no cross-call
  registers; A4860's func_8028A318 calls three small functions of its
  own file and inlines none); 54BE0 (one function) builds the same at
  both. B2410 (setjmp/longjmp) and B2500 (`mtc0` WatchLo) are handwritten
  asm. asm-processor can't do `-O3`, so an `-O3`
  object is C only once all of its functions are.
- **Arguments kept in `t` registers mean `-O3`.** A non-leaf function
  that copies an argument to a `t` register on entry (`move t0, a0`) and
  spills it to its home slot only around a call is `-O3`; IDO 5.3 `-O2`
  stores every such argument to its home slot in the prologue and reloads
  it (`sw a0, 32(sp)` ... `lw`), however the C is written. That puts the
  `-O2` list above in doubt: 404C0 was on it, but its func_80225FB8
  matches only at `-O3` (with an unused local ahead of its `entry` struct
  for the frame), and the whole of 404C0, written last function first,
  is `-O3` C. 85A10 (func_8026B72C's
  argument; func_8026B238 uses `s` registers it never saves; now all C
  at `-O3`), B11F0
  (func_80297564's `move t4, a1`; now all C at `-O3`) and A2840 (func_802884D4 reads `f16`
  unset) show it too. Their GLOBAL_ASM functions are the ones `-O2` can't
  give; 87190, 87730, 99F40 and A4860 match their remaining functions at
  `-O2` so far (A4860's func_8028A154 inlines func_8028A08C at `-O3`).
  97610 too (func_8027D398 keeps `arg0` in a `t` register; the whole
  file, last function first, is `-O3` C, once func_8028A7CC is declared
  `s32` there: with `void`, func_8027DFAC counts its first loop in `v0`
  instead of `v1`, so the original most likely called it undeclared).
  87730's func_8026CFF4 and 99F40's func_8027FC78 build the same at
  either level and give no evidence either way; they stay `-O2` and match
  there. A4860's func_8028A154 matches at `-O2` too, with fakes (its
  header).
  78CA0 (func_8025E5EC keeps `&D_802ACFE0` in `a3` across a `jal` to
  its own file's func_8025E4A0), 7D840 (func_802639E4 passes
  func_80263040 arguments in `t1`-`t4`) and 96540 (func_8027C5E0 keeps
  `a0` in `t3` across a `jal` to func_8027C560) are `-O3` too: a value
  left in a caller-saved register across a call into the same file
  shows it as surely.
- **Banks 0x0C-0x17's overlays are `-O3` too**: ovl_0C_03, 12_02 and
  12_04 written last function first and built `-O3` match with plain calls
  where their earlier `-O2` C needed `pad[]` locals and `if (1)`s, and
  their callbacks (an argument kept in `t0`) match. ovl_17_01 (17_06 and
  17_08 share its code) passes a static's argument in saved registers.
  The bss: at `-O3` IDO lays out only the bss variables the file
  references, so the unused 4-byte fillers would go to common and the
  variables after them move. Each object ends in a row of `jr ra; nop`
  stubs, the statics nothing calls, and IDO drops an unused static's body
  but still counts what it refers to; so the last of them refers to the
  fillers (ovl_17_01's func_ovl17_01_80043FE8, ovl_0C_03's
  func_ovl0C_03_80043F74), and they stay in `.bss` where the original has
  them. What else the template showed:
  - the empty `jr ra; nop` after 80043010, 80043040 and 800430B0 are empty
    statics called by the next function;
  - a function that registers the callbacks pulls them out ahead of itself
    when it is processed at its own turn (ovl_12_02's 80043608); defined
    above the handler, it is pulled out by its caller instead and the
    callbacks stay after the handler;
  - 12_02's and 12_04's `80043258`/`80043170` (the handler's case 5) keep
    the other overlays' `unk0 == 2` test with an empty body: without it
    they are small enough to be inlined into their callers.
  - ovl_12_03 (draft in nonmatching/) inlines one body into three
    functions with a single stub: a static (`8004316C`) called only by the
    small global after its stub (`80043174`), which is inlined in turn.
    Called directly from a second function the static isn't inlined
    anywhere. Its parameters' order fixed a caller's frame, and values
    the original converts or multiplies at run time (`z * 100.0f` with
    `z` an int) are its parameters. A loop over a table that keeps the
    counter in the lower `s` register indexes the table (`tbl[i].x`)
    rather than taking `p = &tbl[i]`.
  ovl_0C_08 is still `-O2` with two GLOBAL_ASM functions: at `-O3` all of
  it matches but func_ovl0C_08_80043654 (the object setup inlined, as a
  static taking the struct's address, with 8004361C called from it), whose
  epilogue restores `s2`, `s1`, `s0` where the original restores `s0`
  first (nonmatching/overlays/ovl_0C_08/18D110.c).
  Bank 0x0E's bigger overlays (ovl_0E_09, and the drafts of 0E_05 and
  0E_12 in nonmatching/) add:
  - the set-up function the handler calls (case 2) registers the two
    callbacks; at its own turn it pulls them out ahead of the movers' tasks
    defined between them. Defined above those tasks (0E_09's 80043968 just
    above 80043D50), it is pulled out by the handler and the callbacks stay
    at the end (`scratch/bank0E/place.py` tries a function at every place);
  - the movers' tasks (`while (TRUE)` loops) start their loop on the same
    line as their set-up: `for (doneZ = 0, doneX = 0, rec->unkE =
    rec->unkC;;)` where the same statements on lines of their own put the
    table's `addiu` after the zeroing; 80043094's `i = 0; do {` likewise;
  - a store whose value is also a call's argument can come out of the
    call (`rec->unk8 = func(...); obj = rec->unk8;`, not the reverse);
  - an argument nobody sets is a register the caller happened to hold:
    80043F8C's `func_ovl0E_09_80045508(obj)` gets `a1 = 2` from its
    compares (declared with two parameters, the 2 goes into `a2`);
  - the collision checks compare `s16` fields with `0xFFFF`, never true
    (`ori $s, $zero, 0xFFFF`), where the set-up compares with `-1`.
- **`-O3` and `static`.** The rest of what IDO does at `-O3` follows from
  it processing the file as a whole:
  - a `static` function may get its own calling convention: arguments in
    `t` or `s` registers (ACA00's func_80292200: `t0`; 995C0's
    func_8027F4B0: `s1`, using `s0` unsaved), an unused first argument
    passed in its home slot (9BFD0's func_80281FA0: the callers' `sw $a0,
    0($sp)`), and its callers keep values in the `t` registers it
    doesn't touch (9BFD0: arg1 in `t2`). A static has no symbol in the
    object;
  - a static inlined into every caller still leaves an empty `jr ra; nop`
    where it would have gone, just before its first caller: splat shows
    it as an empty function, or as a second `jr ra` at the end of the
    previous one (995C0's func_8027F0B4/func_8027F0BC, 53D70's
    func_8023A310, 4E030's 0x80234230-40). Each stub is a helper to
    write;
  - a function that calls itself last becomes a loop (tail recursion):
    AFBF0's func_8029608C ends in `func_8029608C(x, y)` for two of its
    cases. Written as a `while (1)` with the arguments reassigned, the
    same code comes out but its entry block is scheduled differently
    (the loop's first load goes before the hoisted constants, not after
    them); a loop whose only difference is the prologue's order may be
    one of these;
  - a function holding `while (1) {}` isn't inlined (`for (;;) {}` is):
    53D70's func_8023957C, four copies in func_802395A8;
  - small callees are inlined by size, and dead code counts (a function
    that isn't inlined in the original but is in the C was bigger);
  - each inlined call adds its parameters' stack slots to the caller's
    frame, and every local gets a slot in declaration order, from the top
    down, even when it lives in a register: the declaration order fixes
    the frame. The order of an inlined static's parameters sets its
    spill slots too (ACA00's func_80292410 takes `(blob, entry)`);
  - where an inlined static is defined matters even though the functions
    come out in the same order: 9A5F0's func_80281278 got its loop's
    constants after the pointers' set-up (as1 orders the preheader
    differently) until its static was defined above it rather than below;
  - a function-local static is reached with `lui`/`%lo` at every access,
    where a global (extern or defined) gets its address kept in a
    register: 86680's two counters and 4ED50's constants are their
    functions' statics. A local static table a function registers also
    keeps that function from being inlined (530C0's, 4ED50's
    func_80234550);
  - a callee's declaration moves the caller's registers: 4ED50's
    func_80236658 matched only with func_80239094 undeclared (an implicit
    `int` function; as `void`, a temporary leaves `v0` for `a0`), 86680's
    func_8026C77C only with func_8026A754 returning `s32`.
  - a small global is inlined too, its own copy still emitted: B6680's
    func_8029BF30 ends in `func_8029BE80(gfx, v | b)` (the word stores come
    out second word first), and a statement whose value is dead still
    takes a temporary register: its last `if (*p++ == '1') v |= 0;` (the
    render mode's TEX_EDGE, 0 since it stopped being 0x8000) keeps the
    final pointer increment and moves every later `t` register by one;
  - a spilled value lands in an array's slot when the array holds it:
    B6680's rotations pass the radians through `tmp[0]` (`t = angle *
    DEG; tmp[0] = t; s = sinf(tmp[0]);`), which is where the original
    spills them; the frame also counts named temporaries (func_8029C680's
    four products `a`-`d`).
  - a function whose address is taken (a task or a callback) counts as a
    callee for the order: it comes out before the function taking its
    address, unless some address-taken function of the file takes an
    address itself (ovl_17_01's 3034 → 365C → 398C, ovl_17_10's 3034 →
    3E14 → 412C); then they mostly come out at their own turn. In more
    detail (ovl_0F_03 and ovl_0F_10 bear this out): a function's
    address-taken functions come out after all its direct callees,
    together, at the earliest reference in the source; among them, the
    references made in its inlined statics (in the statics' definition
    order) and then its own come out as that list reversed; statics
    nothing uses come out at the very end, in file order
    (`scratch/ovl_0F_03/order.py` lists a draft's functions and stubs at
    their addresses). A function that is address-taken and itself takes
    addresses (ovl_0F_04's 80044084) emits, at its turn, every
    address-taken function not yet out, in the reverse of the order their
    first references appear in the source (statics and unused statics
    included), then itself; one whose own address nothing takes doesn't.
    That block can't give every order: ovl_0F_04's original has functions
    at their own turns that a block would emit reversed, and what stops the
    block there isn't known (its header; `scratch/ovl_0F_04/ord/` searches
    definition orders);
  - whether a static is inlined depends on its size and on its caller's:
    ovl_17_10's func_80044464 stays a call (with its `s`-register
    convention) only because its caller writes its x and z steps out
    itself; with those steps in statics it was inlined;
  - `if (a && a && a) {}` (a fake, with a comment) ends a block without
    code: ovl_17_10's handler needs it to keep a call from being
    scheduled into the stores before it; a chained assignment (`x =
    p->unk10 = rec->unk4;`) and a ternary repeating its operand (`a = a +
    5.0f >= 360.0f ? a + 5.0f - 360.0f : ...`) each fixed a register
    choice there. The fake must test a variable the function doesn't
    otherwise use: ovl_0D_05's func_80043210 (its first call's
    `lui`/`lw a0` not scheduled into the prologue, the delay slot a `nop`)
    matched with `if (!D_80046154 && ...) {}` at its top, where testing the
    call's own argument only moved that load into the fake's block;
  - a function pulls its static callees in the reverse order of their
    last calls, so a static last called after another static N comes out
    just before N: ovl_0D_05's stub before func_8004352C is a static that
    func_80043790 calls at its very end, after its last call of 8004352C;
  - an empty static with no parameters still adds a 4-byte slot to its
    caller's frame (8004352C's frame was 8 bytes too big while its stub
    was an empty static it called); called inside an `if`, the same
    static fixed ovl_0D_04's func_80044D98 frame; with parameters it adds
    their slots (ovl_0B_04's four page handlers had a `pad[3]` where each
    calls the empty stub 800468E0 with two), so an unidentified stub is
    the first suspect for a pad;
  - an overlay's empty global (80043010, which nothing calls) is the
    suspect that leaves no stub: each inlined call of it costs 8 bytes
    where the call sits, one area per call (a static calling it costs
    8 per inlining of the static). The 8-byte pads of ovl_0F_05's
    handler, ovl_0F_07's 8004338C and 80043094 and ovl_0F_08's and
    ovl_0F_09's setter statics went that way. A call from a static
    defined above its caller pulls the global's body ahead of the caller
    (ovl_0F_10's 80044FE8 from 8004405C, six calls giving 80044074's 48
    bytes, came out out of place); the 80043010s, defined last, stay put;
  - a small function the handler calls can stay a call only by being
    bigger: ovl_0D_04's func_80044840 calls its empty static twice (a
    fake), where once it was inlined into the handler;
  - a global empty function a static calls is inlined and still emitted;
    defined above the static's caller it comes out pulled, between the
    statics, defined below it comes out at its own turn (ovl_0D_04's
    func_80043F1C between 80043EA8 and 80043F24). The same holds for a
    non-empty global: ovl_0D_04's func_80043478 comes out after
    800433F0 (pulled by 800435AC) only when defined above 800435AC.
    ovl_10_13's handler cases 800460E0-800468BC are globals defined
    above the handler: they stay calls and come out between the
    cut-scene statics and the handler, as in the original (as statics
    they were inlined; defined below, they came out ahead of the
    statics). tools/fcmp.py compares statics with the function before
    them, and those emitted first (no symbol before them) from the
    object's start, under the name of the original's first static (the
    draft's own first, from its `.mdebug`, may be another, or one the asm
    doesn't label); `scratch/10_13/allf.py` counts every static on its own;
  - a big global that the original both inlines into a caller and emits
    whole is too big to inline as one global, and as a static it isn't
    emitted on its own: a global one-call wrapper around a static holding
    the code does both (ovl_0D_03's 80043770, inlined into its handler's
    case 3, 1025 to 791 words).
  Bank 0x0D's stage overlays (drafts of 0D_04 and 0D_05 in
  nonmatching/, not matching yet) add: ZeroJump 0xD08 (a position to its tile)
  fills 6 words, so its buffer is `s32 pos[6]` (that fixed two frames);
  0x1820 returns `s32` (only then does its caller keep its temporaries in
  `v1`); float products of constants propagated from locals are not
  folded (`x = 170.0f; e->unk14 = x; ... = x * 10.0f` gives a `mul.s`);
  an angle-to-direction `if` chain is a `static s32` helper.
  `tools/fcmp.py` and `tools/mkperm.py` compile `-mips1`; for a `-mips2`
  object (`MIPS2_C_FILES`), pass them `-mips2`. mkperm.py's `IMAGE_OFFSET`
  is the object's text start, not the function's: with the function's,
  every base score is meaningless.
  The decomp-permuter normally strips a file to the one function, which
  undoes all of this: keep the other definitions (mark them `inline` for
  the permuter and strip the keyword in its compile.sh) and score against
  the whole object.
- **IDO allocates expression temporaries per source line.** A function
  that builds display-list commands matched only with each command on
  one line, as gbi.h's macros expand (87730's func_8026D2C4); written one
  statement per line, the later commands' constants land in `t0`-`t5`
  instead of `t6`-`t9`. A macro of several commands (gSPSetLights2,
  gDPLoadTextureBlock) is one line too. Write gbi.h's `_SHIFTL` masks as
  the macro does: 9BFD0's colour matched only with its first component
  masked too (`(r & 0xFF) << 24`), 412F0's rectangles only with the
  `(u32)` casts.
- **`-g`** for main_code's entry (`main_code_entry.c`, func_80225800):
  every value goes through the stack and the return is branched to; `-O1`,
  `-O2` and `-O0` don't give it. bm64 builds its 40000.c `-g` too. Hudson's
  `gmalloc` is `-g` in bm64 as well, and here (`src/libmalloc/gmalloc.c`,
  docs/LIBMALLOC.md). All of
  ovl_16_01 is `-g` (its entry too: the return's `jr ra` is followed by
  the two that end every `-g` function, which makes the entry's file 0x20
  bytes, `tools/layout.py`'s first_function_end()); a `return;` at the end
  of a void function is one more branch to the epilogue.
- asm-processor can't do `-g` with `-mips1` and GLOBAL_ASM; a `-g` file has
  to be all C before it builds (the Makefile compiles a file without
  GLOBAL_ASM directly).
- Character signedness: IDO's default (unsigned `char`, `lbu`) matched
  40300's string functions, so no `-signed`.

## Hudson's C: patterns that have mattered

- **Array indexing, not pointer walking.** Loops are `for (i = 0; i < N;
  i++)` over `D_xxx[i].field`, written out each time (87190's
  func_8026CE28 matched only once its `entry` pointer became
  `D_800A7F30[i]` everywhere). IDO turns them into pointer loops itself
  and unrolls a constant-count loop by 4, the remainder iterations first
  (99F40's 6-map and 7-callback loops; 404C0's 8-file loops).
- **`break` loops aren't unrolled, `return` loops are.** A search loop
  that returns from inside is unrolled; one that `break`s isn't (87190's
  func_8026CBD4 vs func_8026CC34).
- **The index after the loop.** After `for (i = 0; i < 4; i++)` over
  `D[i]`, the code goes on with `D[i]` (the fifth entry), and IDO keeps
  the loop's pointer for it (B11F0's func_802972D0 and func_80297ADC);
  writing `D[4]` loads the address afresh.
- **Ternaries.** `return a > 0.0f ? 1 : a < 0.0f ? -1 : 0;` is how the
  sign functions are written (4DE50); as `if`s the -1 comes out on a
  different path.
- **Narrow parameters show.** A `u16`/`s16` parameter makes IDO store
  `$a0` to `0($sp)` in a leaf function and start its temporaries at `$t7`
  (4ED50's func_80236ACC).
- **One exit for a found case.** `if (...) { ... } else { ... } return i;`
  rather than two returns (404C0's func_80226460).
- **Constants of different types are kept apart.** Storing -1 into an
  `s32`, a pointer and a `u32` field takes three registers (87190's
  func_8026C990); that is how the fields' types show.
- **Comparison operands come out reversed**: `D != x` gives `beq x, D`,
  and `a + b` gives `addu` with the operands as IDO evaluated them, which
  is usually the source order reversed; flip one when only the operand
  order of a `beq`/`addu` differs.
- **Some loops do walk a pointer.** Where the asm keeps both a counter and
  a pointer stepped by the element size (52270's searches over its eight
  threads), the C has both: `p = D; for (i = 0; i < 8; i++, p++)`.
  Indexing `D[i]` gives a pointer compared against the end, or offsets
  from one base in the unrolled copies.
- **Unused-looking arguments are passed through.** A wrapper whose callee
  takes more arguments than it sets usually took them itself
  (5E090's func_80243BA8, 9BFD0's func_80281900: the `a` registers are
  left as they came in).
- **Busy-waits on a flag** are `while (flag) { func_80297DC0(); }`, and an
  "impossible" argument is trapped with `while (1) {}` (A4860).
- **Truth values are `int`.** `return a <= b && -b <= a;` matched as an
  `int` function (4DE50); as `s32` (`long`) IDO builds it in `v1` and
  moves it. `int` and `long` differ elsewhere too: `arg3 + c * size` adds
  its operands in the other order when `arg3` is a `long` parameter
  (9A5F0's func_80280274 matched only with `int arg3`).
- **A constant part of a local is set early.** 9A5F0's func_802807A8
  reloads its `u8` argument into `a3` only with `offset = 8;` before the
  file is opened and `offset += arg1 * 32;` after; any one expression
  for the offset puts it in `a1`.
- **Float literals keep their type.** `x * 2` multiplies by a 2.0
  constant where `x * 2.0f` becomes `add.s`; an angle wraps as
  `a >= 360.0f ? a - 360.0f : a < 0.0f ? a + 360.0f : a` (or the same as
  if/else with a temporary, ovl_09's handlers).
- **Function-local statics and aggregate initializers are `.data`.**
  53D70's func_80239D6C's local pattern, 530C0's exported function table,
  4ED50's constants: the object owns them, in its function's place (after
  the globals defined before that function in the source).
- **Re-read instead of a copy.** 86680's angle matched with the wrap
  applied to the expression itself (`*angle = WRAP(270.0f - a + b)`), not
  to a temporary; ACA00's palette fade with every use of the colour as
  `*src`, not a local copy.
- **Defining a variable can change the code.** 412F0's two stores into
  its own .bss share a `lui` only when the variables are defined in the
  file (as1 knows they're near), so it defines its .bss.
- **Callbacks** keep their argument: `D_802B01F8[arg1 - 1](arg0)`
  (99F40), where the array starts one entry after the symbol the asm
  indexes from.
- **Two float zeros.** Where the original keeps the zero it compares
  against and the zero it stores in two saved registers (an extra saved
  float pair in the prologue), the comparisons are written with an int
  `0` and the stores with `0.0f`: ovl_0C_09's 80045934, 282 words to 19.
  The same goes for other constants: `dz * 50` keeps the multiplier apart
  from a stored `50.0f` (ovl_0C_06's 800430A8). A `0.0f` argument can
  pin 0.0f in `$f20` for the whole function (a bigger frame, `$f20`
  saved). The original passed ints: `func(13, 0, 8, &pos, 0)` (ovl_10_07's
  800458C4, 58 words to 0). In an eased move (`t += 90.0f / n`) the loop
  test is `t < 90.0f` where the original keeps 90.0 in one saved register
  for the division and the test, and `t < 90` where the test reloads it
  each time (ovl_0C_01's 80043248 and 80044080).
- **Check the delay slot of every `jal`.** m2c gave
  `func_ovl0C_01_80049BA0(void)`, but its callers load `a0 = 0x15` in the
  delay slot; with `(s32)` and the argument, several functions matched.
- **A function far too big with nothing inlined: check the `.bss` types.**
  A generated `.bss` that split two `f32[10]` arrays into scalars and
  `s32[6]` pieces turned ovl_10_06's 80047D14 into a pointer walk (0x2CC
  bytes against 0xFC); with the arrays, `for (i = 0; i < 10; i++)`
  matched.
- **A callee's prototype can decide inlining.** ovl_10_06's 8004322C
  stayed a call only once `func_ovl10_06_8004A380` was declared taking
  its `s32` argument.
- **Arguments moved from float registers held across a branch** (`mfc1`
  after a `beqz`) were read into float locals before the `if`, not in its
  condition (ovl_10_06's 80044D00, 119 words to 0, with an
  `(f32, f32, f32)` prototype).
- **Rewrite a cut-scene as Hudson wrote loops** rather than tuning m2c's
  C: `for` loops, `obj->unk40->x` re-read at every use, no temporaries,
  and one variable where m2c split two values whose lives don't overlap
  (that also gives the original's saved register). ovl_12_05's 800434C8
  went from 866 words to 2 this way; the last big step was using `i`
  rather than `j` in one loop. Three `f32` locals m2c passes as
  `(Vec3f *)&spXX` are one `Vec3f`. `li v0,5000; bnez; nop; b; li
  v0,8000` is `s->unk10 == 0 ? 8000 : 5000`.
- **A callee's return type picks `v0` or `v1`.** After a call to a
  function that returns a value, used or not, the next temporary goes in
  `v1`. Declaring the ZeroJump stub 8004A148 `s32 (s32)` fixed ovl_10_13's
  80047418 and four loads in 80047A0C.
- **`slti` or `bne` in a counted loop follows the counter's life.** IDO
  turns `i < N` into `!= N` (with N in a saved register) only when the
  counter lives in that loop alone. m2c gives each loop its own counter;
  one `i` shared by the loops, as the original had, restores `slti`
  (ovl_10_13's 80048BBC, and 80043070 where the counter is also reused
  for a count).
- **The order of a call and an increment** is in the delay slots: `a0 =
  i + 44` in the `jal`'s and `i++` in the next branch's means the call
  comes first, whatever m2c wrote. An angle macro's step as an int
  (`ANGLE_SUB(p->unk1C, 5)`) moves the constant's reload to the loop's
  tail (80047A0C).
- **Get the statics' order right first.** tools/fcmp.py counts each run
  of statics with the named function before it, so statics out of order
  cost hundreds of words that aren't in their code. m2c's gotos can
  reorder them: rewriting ovl_0B_03's 8004386C cases 1 and 5 as
  `while (TRUE)` loops (an if/else chain over the buttons, the redraw at
  the end) put the statics it calls in the original's order (about 400
  words).
- **More from ovl_0B_03:** unused m2c locals still take frame slots at
  -O3 (30 of them made 8004386C's frame 120 bytes too big); a float loop
  whose entry test the original keeps is a `for` with float constants
  (m2c's `if (0.0f <= 20.0f) do {} while` is folded away); a loop's end
  pointer as `base + size` with `sltu` came from a static inlined at two
  call sites; `temp + 8` on a `Gfx *` steps 64 bytes, so write display
  lists one macro per command.
- **Name static stubs for where they're emitted.** A group of empty
  static stubs comes out in IDO's order (often reversed), and fcmp finds
  statics by their `.mdebug` names, so a stub named for another stub's
  address makes "not in the original" count the whole object against it.
  ovl_0A_01's stubs, renamed to the addresses they land at, took it from
  4920 words to 776 (`scratch/0A_01/procs.py` lists the draft's procedures
  next to the original's).
- **Check m2c's calls, globals and constants before tuning.** Diff every
  `jal` target, global and `lui` immediate against the asm first: two of
  ovl_12_05's functions had another function's body or a twin's
  constants, about 200 words between them.
- **Every declared scalar takes a frame slot in a big -O3 function,** even
  one kept in a register, laid out from the top of the frame down in
  declaration order. A frame too big means too many locals: merge ones
  whose lives don't overlap (ovl_12_05's 80044534), or move them into
  the pad slots below an array (800434C8). An extra parameter on a static
  inlined into it costs the caller 8 bytes the same way (ovl_0A_01).
- **Nops before an epilogue after an infinite loop are alignment.** IDO
  puts that unreachable epilogue on a 32-byte boundary in the object, so
  more nops than the original means the code before it has a different
  length; it fixes itself once that matches.
- **A count passed to a static** gives the original's `slt`/`bnez` where
  a constant limit gives `bne` (ovl_0A_01's 8004607C, called as
  `(1, LIGHTS)`).
- **Saved registers show which variables are one.** Where m2c gives a
  cut-scene a new counter per loop, the original's `s0`-`s2` use shows
  how few there were and which loops share each: ovl_10_13's 80043070
  has three (`i` for the first loops, the total and every length, `j` for
  the later loops, `n` for one count), and sharing them took it from 1660
  words to 936. Write each loop as a plain `for (i = 0; ...)`; resetting
  the counter by hand before a `for (; ...)` did much worse.
- **The frame gives the declaration order.** Earlier declarations get
  higher offsets and unused locals the lowest; matching the arrays' and
  vectors' sp offsets shows how many scalars sit between them
  (`scratch/10_13/p4/spoff.sh`; ovl_10_13's 80044E48 needed two of them
  and two pads there).
- **An empty stub is a static called once and inlined.** It leaves an
  8-byte body just before its caller, and a caller's stubs come out in
  reverse call order; a static nothing calls is cut to a stub at the
  object's end. Calling each stub from the function after it put all 23
  of ovl_0B_06's in place, but the original has 48: count every second
  `jr ra; nop` in a row as a stub before tuning sizes, since one static of
  the wrong size makes fcmp count the rest of its run as different. A
  stub may have a body after all (ovl_0B_06's 8004382C is 80043834's
  first loop, `f(p, 6)`).
- **Statics only .data points to come out last, in definition order.**
  They follow the object's unused stubs, not reversed (ovl_0B_02's four
  group tasks in its table at 8004A150, 3735 to about 3480 words).
  ZeroJump calls take their prototypes from the other drafts' `/* 0xNNN */`
  comments, since every overlay's table is laid out alike
  (`scratch/0B_02/protos.py`).
- **Statics take arguments in the caller's registers.** IDO passes an
  inlined-once static's arguments in whatever `$s`/`$t`/`$fp` register or
  stack slot the caller holds them in, which m2c can't follow; the setup
  before each call gives the parameters (`scratch/0B_06/sites.py`). m2c
  given a context (preprocessed `common.h` plus the draft's types,
  prototypes and externs, `scratch/0B_06/m2c.sh`) leaves far fewer
  unresolved fields.
- **Fix a static's size before its code.** fcmp counts a run of statics
  as one, so a static one word long or short shifts the rest of its run:
  a `u16` local that fixed 8004311C's length took ovl_0A_06's first run
  from 619 words to 30.
- **`sw a0,0(sp)` with no argument set up** at a call to an inlined
  static means the static has an unused first parameter the caller passes
  its own `arg0` to (ovl_0A_06's 800452B8, which fixed its ten callers).
- **A `move` per item in straight-line code can be an unrolled loop.**
  ovl_0A_06's four colour commands came out right only as `for (i = 0; i
  < 4; i++)` with `0xB2100000 | (i * 2)`.
- **`bne` against the end where ours has `sltu`:** write the test as
  `i != 4` (ovl_0A_06's 800436BC, 165 words to 12).
- **Source order picks the order of constant loads.** Setting a float
  after a call instead of before it changed which `lui at` came first
  (ovl_0A_01's 80044A2C, 156 words to 11).
- **A twin's C carries the twin's constants.** `scratch/tools/simil_all.py`
  compares mnemonics, so a function that scores 1.00 may pass other
  immediates (ovl_10_10's 800442B8 passes `0x28, 0x2E, 2, 0x10` where
  ovl_10_06's needs `0x28, 0x2C, 1, 0xF`) or call another function
  (ovl_10_13's 800477E8 against ovl_12_05's 80047DA4). Diff a copied
  function after compiling.
- **Strings come out in definition order.** An object's `.rodata` strings
  follow the order their functions are defined, not emitted: ovl_10_06's
  came out right only with 800430A8 defined above 80048FE8, and
  ovl_10_13's with 80046DD8 above 80046E50.
- **A handler defined last pulls its callees' stubs forward.** A stub
  that comes out before the function inlining it, where the original has
  it with the stubs at the object's start, means the caller was processed
  first: ovl_0D_07's handler 80043660 defined last in the source pulls
  80043030-8004342C (and their statics) out ahead of itself in the reverse
  order of their last calls, and the stub of the static its last case
  inlines comes out first (us 146 to 137, with 8004342C moved above its
  callback 80044754 to keep the callbacks in order).
- **An inlined static's arguments can each take a register for the whole
  caller.** Called with `(obj[0], obj[1])`, ovl_0D_07's angle static
  had both arguments in `t0`/`t1`, which every other block then skipped
  (event 4's `t0` came out `t2`); passing player 0 through the local the
  call's result was assigned to (`obj[0] = o = f(0)`) and player 1 as
  `obj[1]->unk40` left one, as in the original (98 to 70).
- **A product added last.** `(p->x - 80.0f) + rand() * 160.0`, not m2c's
  `rand() * 160.0 + (p->x - 80.0f)`: the operand order of the `add.d`
  and the whole schedule of the argument list follow it (ovl_0D_07's
  80043660, 53 words).
- **A fake after a static's stores.** ovl_0D_07's 800432F8 and 8004342C
  each inline a static that ends in stores to a global struct; IDO
  hoisted the next call's argument load above them and filled the
  call's delay slot. `if (!D && !D && !D) {}` right after the static's
  call (D a variable the function doesn't use) puts the stores first and
  leaves the slot empty, as in the original (22 words to 0; ovl_0D_05's
  80043018 has the same problem). A function a word short also shifts
  the next functions' `.align`-ed blocks: 80044AF0's extra `nop` before
  its epilogue went with 800432F8's size.
- **A ternary with equal arms keeps a constant out of a saved register.**
  An infinite loop's `0x01000000` was hoisted into `s3` (a bigger frame);
  `p->unk28 ? 0x01000000 : 0x01000000` leaves it a `lui` in a delay slot
  (ovl_0C_01's 80047A60, 136 words to 36).
- **`a = b = v` and two statements colour differently.** main_code's
  8024D8C4 needed a dead `if (!dx && !dx) {}` for its dx/dz float
  registers until its diagonal cases' `dx = dz = v` became `dx = v; dz =
  v;`. A fake's job is often a dead store's or a chain's: 80244FF8's
  `do {} while (0)` went with an unused `p = &D_800AEDF0[id]` store.
- **Re-read a global after each call** where m2c keeps it in a temporary
  and the original reloads it (ovl_0C_01's 80046224, 51 words to 0).
  `D = f(); D->x |= 0x80;` keeps `&D` in a register (`lui/addiu a1;
  sw v0, 0(a1)`), where a local copy gives `lui at; sw` (ovl_10_13's
  800468BC).
- **Declaration order picks the saved float registers.** Which value gets
  which `$f2x`, and which is spilled, follows the order the locals are
  declared and first assigned. A file of small functions compiles in
  about 0.1 s, so trying every order (with pads) is cheap:
  `scratch/0C_01b/perm.py` (ovl_0C_01's 80043C20 and the eased moves).
- **A float constant gets a saved register only if one is left over for
  its whole life.** Every use of the same literal is one value, live from
  its first use to its last; across calls IDO keeps it in a `$f2x` only
  when the variables leave one free (and saving it pays, usually because
  something else saves it anyway). Otherwise each use loads it again
  (`lui`/`mtc1`, `lui`/`ori` into `a2`, or `lwc1`). In a test,
  `g3(.., 1150.0f)` before and after a loop with a call was `lui/ori`
  both times; with six floats live in a later loop it came from a saved
  register (`mfc1 a2`); with four more floats live across its range,
  `lui/ori` again. Two levers: `3`, `3.0` and `3.0f` are different
  values (only mixed forms split; all ints act like all floats), so a
  far use written as an int ends the range. ovl_10_13's 80043070 keeps
  3.0f in `$f28` through two loops once the 0x2D5 block's stores are
  `= 3` (936 words to 721), and 10.0f in its loop once `a.x = ... + 10`
  (to 13). And more float locals: 8004574C's moves take the differences
  into locals first (`a = 2000.0f - x; ... dx = a / 300.0f`), which
  fills the registers and leaves 1150.0f and 1438.0f immediates (395 to
  42 with the divisions' order). The other way, an extra live range
  that m2c merged (one `x` for a sine and for a parabola) shows up as a
  constant losing its register.
- **Check m2c's local types.** Counters it gives as `s32` may be `s16`
  (an `sll`/`sra` pair after each change), and a volume it gives as `s8`
  may be `s32`, narrowed only by the callee's prototype (ovl_0C_06's
  80046CF0, 8004696C and 800458D8).
- **m2c can get behaviour wrong, not just style.** It wrote
  `var_s0 += 0x30` on a struct pointer (steps 0x30 records; `p++` is
  right and matched ovl_0C_02's 80043338), and `+= 1; if (>= 6)` where
  the `slti` sits before the increment in its delay slot
  (`if (wait++ >= 6)`, 80046924). IDO compiles a leftover `M2C_ERROR(...)`
  as an implicit call, so grep for it after a clean compile. Its
  `cfc1`/`& 0x78` blocks are a float-to-`u32` conversion: `(u32)f`.
- **A constant computed at run time was a variable.** Where the original
  multiplies `22.0f * 100.0f` at run time or converts an int 14 with
  `cvt`, the source had `tx = 22.0f; tz = 14; n = 5;` just before use. A
  variable loop limit also keeps `slt` rather than `bne` and stops the
  limit being hoisted into a saved register (ovl_0C_02's 80046DD0, 343
  words to 180).
- **A call after a loop that sits before the loop body** belongs inside
  it, as `if (...) { call; break; }` (80046DD0, 180 to 29).
- **A `beq` chain over consecutive values** is an `if (x != 7 && ... &&
  x != 12)` chain, not a switch, which would become a jump table.
  Branch order also follows the test's polarity: `== 0 || ...` and
  `!= 0 && ...` lay the blocks out differently (80045898).
- **Locals placed between pads.** Some frames need padding on both sides
  of a local: `s32 pad; s32 moved; s32 pad2;` (800477B0, 800475BC).
- **Walking the parameter.** A list kept in its own stack slot apart
  from the loop pointer means the loop advances the parameter itself, and
  a copy taken at the top is what's kept for later (ovl_0C_06's
  80043544, 97 words to 0).
- **Loops:** `while (TRUE) { if (cond) break; ... }` rather than
  `while (!cond)`; re-reading `D[i].x` after a call rather than keeping
  a pointer removed a duplicated register (ovl_0C_09's 80043AA4, 84 words
  to 0), while other loops walk a pointer (`for (i = 0, p = D; i < 6;
  i++, p++)`, its 80043244). A body repeated in callers whose frames
  leave no room for a callee's parameters is a macro (its 80044610 and
  80045060).
- **Source lines steer the scheduler.** Where two instruction orders are
  equally good, IDO's choice depends on which statements share a line.
  Joining statements onto one line, or into one macro (which expands to a
  single line), fixed ovl_0E_13's 80043444 (`UNK_MACRO_ovl0E_13_80043444`)
  and two words of ovl_0E_12's 80043164. Try it on a store/load order
  that no reordering of statements fixes.
- **Saved registers nothing uses come from dead code IDO removes late.**
  A callee-saved register the prologue saves and the body never touches
  was allocated before a branch was found dead. ovl_0E_02's 800447F8
  (and ovl_0E_03's 80044B78, ovl_0E_05's 800443B4) saves `$f26`-`$f29`
  for nothing: `flag = 0;` before its loop and
  `if (flag) { ...two float constants... }` inside it reproduces that.
  Constant propagation removes the branch only after the loop's
  invariants (the constants) were given registers. Dead code after an
  infinite loop, unused locals and `if (0)` don't do it, because they
  go too early. Such a flag takes a stack slot like any local. Where
  several loops share the saved floats, each loop needs its own dead
  `if (flag)` (ovl_0C_02's 80046B68: 152 words to 4 with all three
  loops, 10 with one).
  In -O3 objects the other source is a static callee: the caller saves
  what the callee uses unsaved (86680's func_8026C0A8). So a function
  that uses callee-saved registers without saving them is a static
  (`scratch/12_05/p2/sav.py` lists them); making ovl_12_05's 80043018
  static fixed its handler's prologue.
- **An empty `if` can keep a parameter in a register.** Bank 0x10's
  80043924 (ovl_10_09; 10_07, 10_08 and 10_12 have it) loads arg0 into
  `v1` at the end of both arms of an `if` and keeps it for the loops
  after them; without help IDO reloads it in each loop's preheader and
  lays the blocks out differently. `if (arg0) {}` where the arms meet
  reproduces it (95 words to 0 in each, found by the permuter): a use of
  the parameter that IDO removes only after register allocation.
  `arg0 * 0` in a loop's indices does much the same, less cleanly.
- **A big function: lengths first, then locals.** fcmp compares at the
  same offset, so a case one word short misaligns everything after it;
  `scratch/0B_03/p3/drift.py` pairs the k-th `jal` of both and prints
  where the offset difference changes. m2c's temporaries fold into the
  few locals the original's saved registers show (one counter in `$fp`
  that also holds spare values, one angle for every case); ovl_0B_03's
  8004386C went from 2758 to 1584 and its frame from 720 to 320 bytes
  that way. Check m2c's float constants against the data (its -10.0f
  there was a load of a model-table field), and inspect with `-mips1`:
  `-mips2` saves floats with `sdc1` and shifts every offset.
- **Indexed globals, not m2c's pointer arithmetic.** Hudson re-reads
  `D_X[i]->unk40->...` at every use and tests flags as
  `if (D_B3A0[i] & n)`; rewriting m2c's raw style that way matched 22 of
  ovl_10_06's functions at once (1687 to 187 words in all). There:
  - a function nothing references is a callee inlined into its caller,
    and its locals take slots in the caller's frame (what pad arrays
    stood in for; `scratch/10_06/p3/unref.py` lists them);
  - an `f32[4]` that is a Vec3f and a word must be a struct: IDO keeps a
    field in a register across a store to another field, not across one
    to another element;
  - an empty `if (a >= 0.0 && a < 22.5) {} else if (...) {}` leaves only
    the first test's compares (80047308);
  - switch on the global itself, not a `state` copy (80046D74), and write
    `&= ~2; |= 4` as two statements so the stores aren't merged.
- **The handler-first order can be steered with fake references.** With
  the handler defined last (compiled first), the functions it only takes
  the address of come out in the reverse order of their first references,
  the statics' (in definition order) before the handler's. An `if (0)`
  block of references at the top of the first-defined static, commented
  as a fake, puts them in any order (ovl_0F_02, 5736 to 3348 words;
  `scratch/0F_02/p3/mkfake.py`). What Hudson's source had is open.
  Score stubs in combination: the last run's count swings by about 65
  words with the object's length mod 16. A position kept as a Vec3f
  across calls takes float saved registers in every caller; the original
  used an `f32[3]` on the stack (80043858).
- **What pulls a static out, and when** (ovl_0B_04, small tests in
  `scratch/0B_04/p4/t/`; 4119 to 3294 words):
  - a call through a function pointer pulls out every function whose
    address the code takes, statics and globals alike;
  - dead calls count: a call in `if (0) {}`, or in a branch an inlined
    static folds away, decides the order and leaves no code, so a dead
    block at the end of a global listing a run in reverse gives any
    order (`scratch/0B_04/p4/pull.py`); the original's runs of statics
    ahead of callers that don't call them suggest inlined statics with
    dead branches;
  - a static called from two functions is not inlined, while one called
    several times from one function is; a dead second call also keeps
    it out of line.
- **When no order model fits, climb.** In ovl_13_01 no model of the
  emission order predicted the draft; `scratch/13_01/climb.py` moves one
  definition at a time and keeps what improves the emitted order (9232
  to 5895 words, under a second per compile). Also there: ZeroJump
  functions declared `()` widen float arguments to doubles, so give them
  prototypes (`scratch/13_01/protofix2.py`); a jump table needs its last
  empty `case`; and a dead `if (d > 10.0f || d < -10.0f) {}` can be in
  the original.
- **Before tuning, look for implicit declarations.** ovl_0F_04 called
  ten library functions undeclared, two of them with float returns or
  arguments (`scratch/0F_04/p3/undecl.py` lists them). Also there: a
  division the original does at run time (`div.s` of `-30.0f / 300.0f`)
  needs its operands in float locals, or IDO folds it; `return a <= b;`
  is inlined at every call site where `below = 0; if (...) below = 1;`
  isn't; and a `jal`'s delay slot can carry a constant argument (`li
  s1,6`), so read it before deciding a parameter is unset.
- **Unsolved: a block boundary with no branch.** Two misses come from
  how as1 schedules a block, not from ugen, so `cc -c -S` (ugen's
  `u.out.s`, before as1) shows them. In each, adding a single label to
  `u.out.s` reproduces the original:
  - The camera set-up (ovl_0C_09's 80043D08, and ovl_0E_04, 12_01 and
    12_03) needs a label after its hoisted invariants.
  - The object set-up's epilogue (ovl_0C_07's 80044178, ovl_0C_08,
    ovl_0C_04 and ovl_0E_13) needs a label before it, or as1 reverses
    the s0-s2 restores after a `lw`, `lw`, `sw` chain.
  Matched functions that restore s0 first reach their epilogue as a
  branch target. No C has been found that leaves the label without a
  branch. A flag that is always zero doesn't do it: ugen folds the test
  and its label together, and an empty `if (x) {}` on a parameter, local
  or global, at any statement, doesn't either (2200 variants,
  `scratch/emptyif/`). The scripts are in `scratch/0C_09/d08_block/` and
  `scratch/epi/`.

## The overlays' shared source

The overlays were built from shared source as well as their own: runs of
functions come out byte for byte the same (but for relocations) in many
of them, in the same order, at the same place relative to the rest.
`src/overlays/common/` holds that code once, and each overlay `#include`s
it where its copy was:

- `core.h`: four functions (CORE_FUNC_A..D) every overlay but ovl_16_01
  has, together at the end of its functions (IDO -O3 emits a file's
  functions last to first, so they were first in the source). One that
  is inlined comes out just before its first inliner. `core_d.h` is
  CORE_FUNC_D alone: ovl_15_01 includes it last (its copy comes out
  first), and the -O2 overlays (0E_06/07/08/10/14, 17_02..05), whose
  other three are in another order, include only it.
- `core_0c.h`: four functions ovl_0C_01..09 have right after core.h's.
- `flags.h`: two functions (0x400..0x404 passed to a stub, and its
  caller) in 25 of the 0x0C/0x0E banks' overlays; the 17 -O3 ones with
  the plain form include it.
- `angle.h`: a function 0E_xx and 12_01..05 share (20); the 15 -O3 ones
  include it.
- `tasks.h`: a run of twelve functions the 0x10 bank's overlays share;
  six include it, the other seven have the run spread between their own
  functions and keep their copies.

Names stay the overlay's address names: before an include, the overlay
`#define`s each name the header uses (`CORE_FUNC_A`, `ANGLE_80043A78`,
`TASK_D_80045E80`; a header's own names are one reference overlay's
addresses) as its own `func_ovlXX_YY_...`/`D_ovlXX_YY_...`, so the port,
which links all overlays together, sees no duplicate. A few switches
select variants (`CORE_D_LATE`, `TASK_OWN_800442A0`); the header's top
comment lists them. Copies that differ in form (a stub call more, a
frame 8 bytes bigger) or in emission order stay in their overlay.
`scratch/fakes-ovl/p5/` has the map (smap.py: every overlay function
hashed with relocations masked, grouped; seq.py: the order per overlay)
and unit.py, which writes a header from a reference overlay and applies
it to another (`unit.py apply NAME OVL`).

The overlays' `statics.h` files are the other half: statics (and in some
overlays runs of statements or definitions) the original had in another
file, included where they are. A `.file` switch ends an as1 scheduling
block, so a run of code from another file changes the schedule around
it; that is where most of the old `#line 1 "panels.c"` regions went. The
header's unnumbered part (`#ifndef STATICS_PART`) holds the statics
included before the functions; numbered parts are included in place with
`#define STATICS_PART n`. Those in-body parts are still marked fakes:
what the original's other file really held there is not known.
A `#line` that renumbers the start of an inlined static's body (so its
lines come before the binding's) is often the loop's pointer passed as
the parameter instead (`f(n, p, ...)`, not `p = panels;` inside): a
binding takes the call's line (ovl_0F_04's 80043578 and 80043398).
A `#line N "1E84A0.c"` "back" is not the main file: cfe names that by its
path (`src/overlays/.../1E84A0.c`), so it is a third file. Wrapping each
definition of such a region in its own `#line 1 "x.c"` and the main
file's real path, then unwrapping, finds what needs another file
(ovl_0F_02: four of the handler's statics, now statics.h's).

## Versions

eu and jp build from the same C. Each version's config comes from its own
ROM; the C files, the flags and the names are us's. So far every C
object matches all three unchanged (eu's and jp's differences lie
elsewhere: docs/LAYOUT.md, "EU" and "JP"), except `52270` and `85A10`,
whose jp `func_8023876C` and `func_8026B9CC` have no TV-type test
(`#if VERSION_JP`). A changed function keeps us's name, so while it is
GLOBAL_ASM one line serves every version.

- **Objects.** Outside us a text object is named for the us image offset
  of the same code (`tools/layout.py` through `vermap.<v>.txt`): `5E090`
  is jp's `0x5DDE0`, and `src/5E090.c` is that object in all three. An
  object only jp has would be `<jp offset>_jp`. Where jp's padding
  doesn't show a boundary us's does, us's is used; where jp's object
  starts elsewhere, text_objects.txt says so (`main_code 9A5F0 jp=9A340`,
  docs/LAYOUT.md, "Stage 2").
- **Names.** eu's and jp's asm carries us's names: `make extract` renames
  splat's address names through `vermap.<v>.txt` (`tools/vermap.py`,
  docs/LAYOUT.md, "The US to EU map", "The US to JP map"), so a C file's
  names mean the same things in every version. What us doesn't have is
  `func_<address>_jp` (`_eu`), at jp's own address. `tools/split.py`
  reads the C file's names as the version's when splat runs, so the
  GLOBAL_ASM `.s` files come out in eu and jp too, under us's names.
- **Code.** Where a version's code really differs, the C gets `#if
  VERSION_JP` (or `VERSION_EU`), with us's code as the default:
  `#if VERSION_JP ... #else <us> #endif`. Keep the other versions'
  bodies next to us's, not in other files.

What a decompiler has to do for jp (and eu):

1. Before starting an object, look at it in the map: `tools/vermap.py
   --functions <module> jp` lists every function as `identical`,
   `changed`, `us-only` or `jp-only` (with the us and jp addresses). An
   object whose functions are all identical needs nothing; most are.
   jp differs in main_code's `52270`, `54E40`, `5E3F0`, `6BBE0`, `85A10`,
   `96540`, `9A5F0`, `AD3D0`, boot_code's `2350`, and the overlays
   `ovl_0A_06`, `ovl_0B_01`-`ovl_0B_07`, `ovl_14_02`, `ovl_15_02`
   (docs/LAYOUT.md, "JP"). eu differs in `54E40` and `96540` only.
2. After the C matches us: `tools/layout.py <v>`, `make clean`, `make
   VERSION=<v> extract` and `make VERSION=<v>` for eu and jp (and
   `tools/data_split.py <v>` for an object in the data cut). A changed
   function shows as a sha1 mismatch: `tools/fdiff.py` works in jp's
   tree as in us's.
3. A changed function gets its jp body under `#if VERSION_JP`. A
   function only us has goes under `#if !VERSION_JP`; one only jp has is
   written under its `_jp` name under `#if VERSION_JP`, where jp's link
   order puts it.
4. A GLOBAL_ASM line under `#if` works. asm-processor runs before the
   preprocessor and reads every GLOBAL_ASM line, `#if`'d or not, so a
   `.s` the other version's extract never wrote would stop the build.
   The Makefile's C rule therefore runs a file with GLOBAL_ASM through
   `tools/version_ifs.py <VERSION_X> in.c -o build/.../x.c.vi.c` first
   (ported from DozerEncore). It decides every `#if`/`#ifdef`/`#ifndef`/
   `#elif`/`#else` whose condition names only `VERSION_*` macros, blanks
   the directives and the branches not taken (line numbers stay), and
   leaves every other line, other conditionals included, for the
   compiler; asm-processor compiles the `.vi.c`. A condition mixing
   `VERSION_*` with other macros is passed through (and then its
   GLOBAL_ASM lines are not hidden). Files without GLOBAL_ASM skip the
   step; `PERMUTER=1` compiles the file as is. The `.d` file still comes
   from the original source. A changed function keeps us's name in jp (the
   map), so it needs no `#if` while it is GLOBAL_ASM: each version's
   extract fills the same `.s` with its own code (`func_8026B9CC` did,
   before `src/85A10.c` was C). The `#if`s are for a `.s` only one version has (a
   `_jp` function), and for a function written as C in one version while
   the other stays GLOBAL_ASM.
5. Data: `data_split.txt` takes `@jp` placement lines like `@us`/`@eu`
   (the module's data start, an object's `.data`/`.rodata`/`.bss` start);
   `tools/vermap.py`'s map gives jp's addresses (boot_code's data is 0x20
   lower in jp, main_code's objects' `.data` starts at `0x8029EC50`). An
   object whose data differs in jp (strings: jp's text is in another
   encoding, docs/ASSETS.md) needs its definitions `#if`'d and jp's own
   sizes: `<module> @jp <object> sizes=<.data>,<.rodata>,<.bss>`
   (`tools/data_split.py jp --add <module> <object>` writes it), as
   AFBF0's (its strings make jp's `.data` 0xE60 against us's 0xE70) and
   9A5F0's (jp has no proportional font: `.data` 0x40, no `.bss`).
6. A draft's jp code (ovl_0A_06, jp 1444 words to 250): keep a us
   extract's `asm/overlays/<ovl>` and `asm/data/overlays/<ovl>` before
   extracting jp, list the changed functions with `--functions`, and diff
   each with its branch labels renumbered (`scratch/0A_06jp/fdiff.py`);
   relocations are masked, so only constants, calls and structure count.
   jp's `_jp` labels give its new strings and floats, and the pointer
   words in jp's data asm map its strings back to us's
   (`scratch/0A_06jp/datadump.py` writes the `#if VERSION_JP` arrays).
   Then check functions that should be the same as us: a change of
   register pressure can move a static's argument to another register in
   every caller (`s32 m = msg;` put ovl_0A_06's 80043E68 argument back in
   `s1`, for every version). `scratch/0A_06jp/flipjp.py` turns one `#if`
   back to us's code at a time to find the block that hurts.
   For a big function, diff only its calls, symbol references and
   constants between us and jp (`scratch/0B_03jp/skel.py`): a full
   instruction diff is mostly register noise. ovl_0B_03 (jp 3225 to 2683)
   showed what else jp changes: fixed-width text counted in the C instead
   of ZeroJump 0x250B, and ZeroJump 0x2501 for 0x250C.

## Data

A module's `.data`, `.rodata` and `.bss` are cut per object where the C
shows them, the way DozerEncore did it, except that the cut points come
from the compiler, not from a heuristic on the data (one that put the
boundary above every stored-to address and below every jump table and
float constant disagreed with the reference decomp in 26 of 95 overlays).

**How the cut works.** IDO pads each of a file's sections to 16, and the
link lays out every object's `.data` in text order, then every object's
`.rodata` (strings and other early constants, then `.late_rodata`: jump
tables, floats and doubles), then, in the bss section, every object's
`.bss`. So once an object's C defines all of its data, its section sizes
say where the next object's start. `data_split.txt` lists them: per
module, the C objects from its first on, with the sizes IDO builds them
to (`<module> <object> <.data> <.rodata> <.bss>`), and, per version,
where the objects' `.data` start if something else comes first
and where their `.rodata` start (the module's
.data/.rodata boundary), when the list doesn't cover the whole module.
`tools/layout.py` cuts the module's block from those: a `.data`,
`.rodata` and `.bss` subsegment for each listed object, and asm for the
rest, `data` up to the boundary (the link keeps it before the `.rodata`),
`rodata` after it and one `bss` block. The cut stops at the first object
not listed; everything after it stays asm, however much of it is C. The
game's handwritten objects (boot_code's entry and 2630, the ZeroJump
stub block) have no data and are skipped. Where every object of a
module is listed, the boundary is the compiler's and layout.py checks the
sizes add up to the block (and takes the module's bss size from them).

Cut so far (the same in us, eu and jp):

| module | objects | .data/.rodata boundary |
|---|---|---|
| ovl_09_01 | all: `ovl_09_01_entry`, `120010` (.data 0x30, .rodata 0x50: the handler's jump table, .bss 0x50) | 0x80044990 (the compiler's) |
| main_code | `main_code_entry` (.rodata 0x20: the build date), `40040` (.data 0x30: two tables), `40300` (.data 0x10: the bump pointer), `404C0` (.data 0x20, .bss 0x20), `40FB0` (.data 0x10, .bss 0x10), `412F0` (.data 0x200: the graphics tasks and display lists, .bss 0xA0), `41FD0` (.data 0x60, .bss 0x90), `426E0`, `45170`, `46300`, `479D0` (none), `47A80`, `48300` (.data 0xF0: a module table), `48600`, `4DE50`, `4E030`, `4ED50`, `52270` (.bss 0x57A0: threads), `530C0` (.bss 0x11E0: the task lists), `53D70` (.bss 0x1E0: the controllers), `54BE0` (.bss 0x10: the views), `54E40` (.bss 0x2B0; jp's .data 0xB20, eu's and jp's .rodata 0x110), `5E090`, `5E3F0` (.bss 0x720), `6BBE0`, `78CA0`, `78F60`, `7B2D0` (none), `7C4D0`, `7D840`, after the microcode's text at 0x8029D250-0x8029F570 (the end of `.text`: src/ucode/) | 0x802A2D00 (jp 0x802A1F40): the build date, after the libraries' .data |
| boot_code | all of the game's C from the first object after the entry: `1050` (.data 0x10, .bss 0x400), `10D0` (.bss 0x80), `13F0` (.data 0x10), `14B0` (the scheduler: .data 0x20, .rodata 0x130: its assert strings and a jump table, .bss 0x70), `2350` (.data 0x3A0, jp 0x390: the jp table is an entry shorter; .bss 0x8470); the entry and 2630 are hasm and skipped | 0x8001B640 (jp 0x8001B620): 14B0's strings, after the libraries' .data |

The sizes are the same in every version as long as the C is. Where a
version's C builds to other sizes (`#if VERSION_JP` data: jp's text), a
`<module> @<version> <object> sizes=<.data>,<.rodata>,<.bss>` line gives
that version's, in place of the size line's: `tools/layout.py` cuts or
places the object with them, and `tools/data_split.py <version>` checks
the version's build against them. `tools/data_split.py <version> --add
<module> <object>` on an object listed already writes the line if that
version's build differs. A sizes line alone doesn't place an object; its
placement lines do.

**Making an object own its data:**

1. Decompile the object's functions, and write its `.data` and `.bss`
   definitions: `tools/data_c.py <module> <start> <end> [--c src/<object>.c]`
   prints them from the extracted asm for a VRAM run of the data block or
   of the bss (types from the file's `extern`s, `u8` arrays otherwise),
   and `tools/inline_rodata.py src/<object>.c` turns `extern` strings,
   floats and doubles into literals. The run is the object's own: from
   where the previous object's ends to the next 16-byte boundary its
   references and padding show.
2. `make`, then `tools/data_split.py us --add <module> <object>` appends
   its built sizes. Check the line: its `.rodata` is only the C
   functions' share until the object owns it (step 3), so a file with
   GLOBAL_ASM functions that have jump tables or constants needs the size
   from the ROM. Give the module's `@us`/`@eu`/`@jp` `rodata=` start if the
   object has .rodata and isn't the module's last.
3. `tools/layout.py <v>` for us, eu and jp, `make clean`, extract and
   `make` for both versions. splat now writes the GLOBAL_ASM functions'
   jump tables and constants into their `.s` (`.late_rodata`), which
   asm-processor puts into the object, and the asm block shrinks by the
   object's share. `tools/data_split.py <v>` checks every listed object's
   sizes against its build.

What mattered:

- An object is listed only once its C defines all of its `.data` and
  `.bss` (GLOBAL_ASM can't bring those, only `.rodata`). A wrong size
  shifts every later cut, and the sha1 catches it.
- IDO lays `.data` out in definition order, `.bss` in the order it first
  sees each variable (defined or used; an extern doesn't count), so the
  `.bss` definitions go before the first function. That is the order of
  cfe's symbol numbers, which holds within 256 of them: past that, ugen
  emits the `.bss` by a 256-bucket hash on the number (function-local
  statics first in a bucket), so a big file's statics interleave with
  its globals (48600.c's header has the rules). Unreferenced bytes
  between variables are `u8 D_<address>[n]` arrays (120010.c has two),
  except where IDO aligns: it puts a 16-byte `.bss` array 8-aligned, so
  4E030's gap between an `s32` and its pointer array is its own doing.
  A table's trailing zeros may be its own or the section's padding to 16:
  the bytes are the same, so pick the one the code suggests and say so.
- A `switch` gets its jump table only when its cases are dense enough:
  120010.c's handler needs all of cases 1 to 17, most of them empty
  (DozerEncore: "Empty cases still count toward IDO's jump-table
  decision").
- Defining a variable in its own file didn't change the code that uses it
  (40300's bump pointer, 40040's tables), so the `extern` can simply
  become the definition.
- Local declaration order sets stack slots: 40040's `count` had to come
  first.
- A C object changes nothing in a shifted build: the `SHIFT=1` image with
  the cut is byte-identical to the one built from the asm alone, and
  `ld_fix.py`'s data pad still goes at the module's `_DATA_START`.

**Objects not in the cut** (any object after the first one not listed)
still can't produce data: no string literals, no float or double
constants IDO puts in `.rodata` (one with the low 16 bits zero is built
with `lui` and is fine: 80420's `32768.0f`), no `switch` that becomes a
jump table, no `static` or initialized globals. Check with
`mips-linux-gnu-objdump -h build/us/src/<object>.c.o`: `.data`, `.rodata`
and `.bss` must be empty. Their variables are `extern`, named
`D_<us address>`, and defined by the asm blocks.

The objects after main_code's cut, `80420` on, have their data in their
C too, placed on their own (below): nothing is left ("What's left of the
data").

**Objects placed on their own.** A library object after the game's code
can't join the cut, so data_split.txt can place its sections where the
ROM has them instead: a size line as above, plus per version
`<module> @<v> <object> data=<vram> rodata=<vram> bss=<vram>` for the
sections it has. `tools/data_split.py <v> --place <module> <object>
[--ref <object file>]` prints both lines, finding the addresses from the
object's `%hi`/`%lo` relocations against the ROM and checking the bytes.
`tools/layout.py` carves those subsegments out of the asm blocks (the asm
before a placed `.data` becomes `data`, since the link puts every .data
before every .rodata). libultra's objects use this where their code needs
the data in the same file (docs/LIBULTRA.md, "Data"), and so does GNU
malloc's `libmalloc/gmalloc` (.data and .bss; docs/LIBMALLOC.md). So do the game's
objects after main_code's cut that have jump tables, strings or
constants (8A7A0's .rodata), or whose `.data`/`.bss` is all their own
(AFBF0: all three sections, jp's .data its own size; 85A10, 86680; 87190,
87730: .data and .bss, their ZeroJump module tables; 87D80: all three,
its .data module 13's table and, with no 16-byte boundary after it,
D_802A14B4 and module 0x27's table, which only 8A7A0 uses; 8A7A0:
.rodata and .bss, the slots, the nodes and the IDs, its references to
D_802AFCF4/D_802AFCF8 inside the slots written as offsets from
D_802AFCE8 (postsplit only defines interior names the asm uses),
D_802AFCE8 a byte array as before (a `Slot30[5]` changed
func_80270770's registers) and the nodes a `Node3C[2]` (now `Ctl87[2]`); 9CAB0: .data
and .rodata, its .bss outside main_code; 949A0: all three, .data module
0x28's table and .bss all that it and 93850 use (93850 has neither: the
table is 949A0's functions, and 949A0 their main user); 97610: .data
(two record tables as the words the overlays pass too, module 0x23's
table) and .bss; 995C0: .data and .rodata; 99F40: .data and .bss;
9BFD0: .data and .bss; A4860: .data. A gap IDO's alignment leaves in a
.bss (4 bytes before an 8-aligned array of 8 bytes or more: 97610's
D_802B01B8, 949A0's D_802AFF60) needs no variable); everything else they
use stays `extern`. Objects the cut has since reached were placed so
first (426E0 and 46300 for their functions' `static`s, 48600 for its
interleaved .bss: its header has how IDO orders a .bss; 6BBE0, whose
unreferenced word after D_802ACFC8 is written as its second element,
since at `-O3` an unreferenced .bss global goes to common; 80420 and
80580, whose SDK objects are sized for the host in the port: the marker
`PORT_HOST`, the others by their types).
Build the object once (the link fails, the `.o` is there), run `--place`
for each version with `--ref build/us/src/<object>.c.o`, add the lines,
regenerate the configs and extract again. `--place` finds an object named
by its image offset (`995C0`) as well as a named one.
A symbol in the middle of a C object's data (80580 passes
`&D_802AD680.maxDMAs`, 85A10's, as `D_802AD684`) gets no definition from
splat, which leaves the section to the C: `tools/postsplit.py` defines it
as `D_802AD684 = D_802AD680 + 0x4;` in module_syms_auto.txt, unless the C
names it itself. The object's first variable must be named for the
section's start (us's address).

## What's left of the data

Nothing: every function is C, every module's data is in its objects
(boot_code's libultra data too: docs/LIBULTRA.md, "Data"), and
`asm/data` is empty. The last pieces that weren't the game's C are
objects of their own:

| object | what | how |
|---|---|---|
| `src/zerojump.s` | ZeroJump's code and its error strings (zerojump 0x80042000-0x80042130) | handwritten: a `hasm` subsegment the Makefile builds from src/ instead of splat's disassembly, the strings its `.rodata` (a `.rodata` subsegment of the same name). The code reads them at their TLB-mapped address, the string's less the page's (`%hi(str - 0x80042000)`, where splat had `D_A0`/`D_E2`); the first has no NUL, so an unset segment prints both messages |
| `src/ucode/rspboot.s` | the SDK's RSP boot microcode (`D_8029D250`, 0xD0) | `.text` after the last library object's (cosf) |
| `src/ucode/gspF3DEX_NoN_fifo.s` | F3DEX.NoN 1.21 (FIFO): its text (`D_8029D320`, 0x1430) and its data (`D_802A4840`, 0x800) | text after rspboot's, data in `.rodata` after the last library object's (libm_vals) |
| `src/ucode/aspMain.s` | aspMain: its text (`D_8029E750`, 0xE20) and its data (`D_802A5040`, 0x2C0) | text after F3DEX's, data after F3DEX's, main_code's last bytes |

The microcode objects are labels (us's names, in every version) and an
`.incbin` of each part, whose bytes extract writes from the ROM to
`assets/ucode/<object>.textbin.bin` / `.rodatabin.bin` (splat `textbin`
and `rodatabin` subsegments with `use_src_path`, placed by
tools/layout.py's `UCODE`: the parts' sizes, the same in every version,
the texts from the module's text end, the data at its end). The SDK's
microcode objects are linked last, which is where both parts are: the
text right after all of the code, the data after all of the `.rodata`.
`tools/split.py` marks each part's start symbol defined (splat leaves our
`.s` alone, and would otherwise list the C's references to them in
undefined_syms_auto.txt), and `tools/postsplit.py` resolves an address
inside a C object's data against that object's first variable (the
nearest asm label below was the microcode's, which a shifted build
moves with the text).

F3DEX's data used to be two pieces, `D_802A4840` and
`main_code_persist`'s `D_802A5000` (us 0x7C0 + 0x40, eu 0x7D0 + 0x30, jp
all of it): the boot thread reloads main_code up to segment byte 2's
0xFF pages of 2 KiB (0x7F800 bytes) and loads the rest once
(docs/LAYOUT.md, "Loaders"). That page boundary is the loader's, not an
object's: `tools/rom.py` writes both bytes from main_code's size (all of
it up to 0x7F800, the rest in byte 3), and the config no longer cuts it.
Only a shifted build still starts its once-loaded part on a page
(`tools/ld_fix.py`): the shift check's runs are that sensitive to the
DMAs' timing (`tools/shift_check.py`).

**The build date.** main_code's .rodata starts at 0x802A2D00 with
`"SAT SEP  6 14:57:59 JST 1997"` (eu `"MON SEP  8 12:04:49 JST 1997"`, jp
`"FRI AUG  8 17:45:39 JST 1997"`: each build stamps its own), 0x1D bytes
padded to 0x20, and nothing refers to it. It is the only such string in
the ROM (boot_code and the overlays have none). Being first in .rodata,
it belongs to an object linked no later than 426E0, the first with other
.rodata: the entry, 40040 ... 41FD0, or an object with no code among
them, which .text can't show. Nothing in the layout tells these apart
(each pads its .rodata to 16 alike, and Bomberhackers/bm64's splat.yaml
leaves 0xBD500 as one `data` block), so it goes to the most defensible
one: `main_code_entry.c`, as `const char D_802A2D00[]` under `#if
VERSION_EU`/`VERSION_JP`. The entry is the module's first object and
the only one before 426E0 with no data of its own; it is built apart
from the game's `-O2`/`-O3` sources (`-g`), and a date that changes with
every build suits a file the build treats specially, linked first. A
generated object with no code, linked first, would put the same bytes in
the same place; the entry stands for it. With an owner, the cut gives
main_code's .data/.rodata boundary (`rodata=` on its `@us`/`@eu`/`@jp`
line), and the objects after it joined it in order as their data went
into their C, up to 7D840.

**What the cut through 7D840 showed.** IDO puts a `.bss` array or struct
8-aligned, whatever its elements: every 4-byte hole in 54E40's and
5E3F0's .bss (before D_802AC610, D_802AC770, D_802AC7F8, D_802AC820,
D_802AC8D0, D_802ACE90, ...) is that padding, so the definitions are
the variables alone. A name the asm had inside another variable can be
that variable's field in the C (54E40's D_802AC624 and D_802AC628 as
`D_802AC610.unk14`/`.unk18`, D_802AC714 as `D_802AC660.unkB4`: the code
didn't change), except where the original reached it by its own
address: as `&D_802AC770[4]`, IDO folded func_8023CC54's offsets
differently, so D_802AC780 is an array of its own after D_802AC770[4]
(the port keeps one array of ten). A thread's stack top passed as the
next variable's address (52270's D_802AB1F0, as in 2350) is that
variable, with the stack in the thread's struct.
