/*
 * main_code's 6BBE0 (-O3): 80 functions (us 0x802513E0-0x8025E1D4), one
 * object.
 *
 * A first draft: every function not called from outside is static, in
 * the reverse of the ROM's order, with a dead call list fixing IPA's
 * emission order; m2c's bodies with the -O3 fixes (byte arithmetic on
 * typed pointers, flag words as s32, address-taken vectors as arrays,
 * the register-passed float arguments of the statics restored), some
 * by hand. 70 of 80 match apart from relocations in every version.
 *
 * Pass 4 fixed draft errors in func_802553D4: the D_800AEDF0 player
 * records read as s32 fields (m2c read them as u8 at D_800AEExx +
 * X * 0xC8), func_802268F4's lost argument, func_8028A81C's result kept
 * for func_8028A4E0, the flags double stores, the switch's shared tail
 * as one func_802530A8 call after it, and spE4 as a struct copy of
 * D_802A0FA0 indexed by a separate idx (m2c reused a register-family
 * variable, which uopt then rematerialised before every no-exit loop).
 *
 * Almost all of what differs is func_802553D4 (about 7300 words). m2c
 * gave each register family (loop counters, float temps) many names,
 * and uopt hoisted all their constant initialisations together, so they
 * took every callee-saved register before the object pointer; merging
 * the families gives the pointer fp. Its size is -14 words in us, and
 * the drift moves along it (from -24 to +3 words): the original
 * keeps 360.0f in f30 for the whole function and puts the W360 inner
 * ?: results in stack temporaries (spA0, spAC, spC4: m2c's names are
 * those slots), where ours gives the ?: results f30. Its count is
 * positional, so a local fix there can move it by hundreds of words
 * either way. The three "turn" blocks share their `F7C = 60.0f` tail
 * in the original; the second one has the goto now, and giving the
 * other two theirs raises us (by 1000 for the first). Before the
 * func_8026E8B8 call, the object should be loaded after the call (jp
 * -19, us +1014). These need the f30 question solved first.
 *
 * Pass 6 gave func_802553D4 the original's frame (352, the front end's
 * part 208 bytes, the uopt spill words at 0x88/0x8C). The front end
 * puts the declared locals top-down in declaration order, then its own
 * temporaries: one per kind live at once (int and pointer share, float,
 * double), reused from statement to statement. A call inside another
 * call's arguments needs one, a ?: value needs one, and W360 inside an
 * argument needs two floats; the original has a double and two words.
 * So the register-only locals were merged (same code, sp offsets aside)
 * down to 48 words, and the declarations are ordered so sp150, sp148,
 * sp134, sp12C, sp118, sp10C, sp108 and spE4 land on their slots. In
 * jp the original keeps var_s5 in memory at 0x140: jp's source has no
 * `var_s5 = 0;` before the 0x237 sound, so it is read uninitialised
 * there (`#if !VERSION_JP` around the store).
 *
 * func_802530A8 (about 1500) has its exact size (0x1BE8) and frame
 * (136): its 24 declared words in the original's slot order, the
 * func_8022FA88 wrappers taking the distance pointer (&sp6C) as a
 * second argument, and an else/goto shape that keeps umerge from
 * inlining the small static wrappers (a `break` shape is small enough
 * that it inlines them; check the jal list). Of its own words 26 still
 * differ: dir and the arguments of two calls ($5 set before $4 in the
 * original), one float temp in f22 for f0 and a store scheduled
 * differently.
 *
 * The other procedures that differed last: func_80251EE0 (one word,
 * passes 13-17) and func_8025CEA0 (one add.s operand order, pass 16).
 *
 * What moved the count: exact sizes first (one block per original
 * global, so a short static misaligns everything after it; for
 * func_80251EE0, `if (ret == 1)` was the size). In func_802530A8, the
 * (flags & 3) switch with its bodies in source order (case 3, case 0,
 * default); `flags &= ~3; flags |= K;` for a double store (K may be
 * 0); and m2c's shared-tail gotos written as inline stores in each
 * branch. Also chained global stores (`A = B = 0`), f32 `k = 2.0f` to
 * keep a mul.s, `x = c ? 1 : 0` for `b; li v0,1`, K&R prototypes for
 * callees given arguments, and m2c's goto loops as for(;;) with an
 * else-if chain and break to the return block.
 *
 * Pass 5: commutative operands in the original's order (`x + d[0]`),
 * pointer assignments in the order that gives the original's
 * registers, a single `ret` for a float return with if/else, declaration
 * order and real or pad locals for the frame slots, nested ifs for
 * comma conditions, `f8 = f4; f4 = K;` for the state swaps (m2c's
 * temp_tN made a variable), loads into locals before the stores when
 * the original loads both first, `x = off; x += pos[4];` for the
 * operand order of an add, u16 fields for 0x8000 stores (ori, not
 * addiu), index loops for m2c's pointer walks to an end address (IDO
 * strength-reduces them, and unrolls a constant count by 4), lw for an
 * s32 table m2c read as u8, and one access path for repeated loads
 * through arg0->0x98.
 *
 * Pass 9 (us 4714 to 202): m2c's pointer temporaries written as the
 * expressions they hold (temp_a0_3 gone everywhere at once: one site
 * alone is worse), sp148[fp->C + 5] for the per-player word (index
 * then base) and the side index in var_s3, the D_802A1008 loop
 * indexing the global, m2c's goto shapes as `||`/`&&` conditions,
 * `--fp->90 == 0`, temp_fs4 as its own variable (it took f24), and
 * var_s2's 0 just before its loop. Left: the W360 inner temporaries
 * (the original's spA0/spAC/spC4 slots, 160/172/196, ours
 * 144/156/168; the front end shares slot 196 with the
 * `spC4 = W360(fp->74 + 180)` statement, so the original's frame has
 * fewer temporaries above it), a t-register rotation at the
 * D_802A0F3C read (index computed before the base), sp12C's 1.0f
 * countdown that wants its result in f16 (every form tried moves
 * sp12C's colour to f14), and two store orders.
 *
 * Pass 10 (202 to 123): spC4 gone (its uses written as the expressions,
 * the statement now `fp->74 = fp->18->40->20 = W360(fp->74 + 180)`),
 * the six +1/60 stores as one assignment chain in the original's store
 * order; in func_802530A8 the turn block's stores in the original's
 * order, the f22 value through `limit`, and a real draft error: after
 * func_8025156C the 0x7C store of D_802ACFB4 belongs to the whole else,
 * not to the `== 0` branch only. Left in func_802553D4: the W360
 * temporaries' slots. With temp_v0_2 merged into var_s4 and the five
 * rand() values through a declared f64 (code otherwise unchanged) the
 * slots are right relative to fp, but the frame is 16 bytes short: the
 * original's front end had 16 bytes of temporaries below A's that no
 * instruction touches (sp 144..159). Their source (dead code? a
 * statement with more simultaneous temps?) isn't found; inlined
 * statics are ruled out (IDO inlines nothing into a caller this big).
 * Also left: the countdown's f16 (sp12C as one variable across the
 * loop shifts f16/f14 for the whole function), 0x4D30's f14, the
 * case-2 store order at 0x6750 and `li a0,2` at 0x6CE4; in
 * func_802530A8, func_80251EE0's result register and func_80252174's
 * s1/v1 and div.s registers.
 *
 * Pass 11 (123 to 82): func_802515D8 re-reads the history index after
 * the wrap (no idx local); func_80251994's out vector is f32[3];
 * func_80251B08 indexes D_802A0EF0 directly; func_8025C590 reads
 * temp_v0->unk28 without m2c's copies. In func_802553D4: case 2's
 * stores in the order 7C, 68, 70, |= 0x100, 8 = 4, 4 = 0, 94++ (as1
 * then schedules the loads like the original); 90.0f (not int 90) in
 * the first W360 term; `sp12C -= 1.0f` at all three countdowns once the
 * two `->28 = ->2C = ->30` copies are assignment chains (temp_fv0 then
 * keeps the original's priority, so f2); W360(sp12C - 90.0f) is the
 * same code as m2c's W360M90. func_8025216C, the 8-byte stub before
 * func_80252174, is a static inlined into it: it computes the dead
 * `n` (that is why the original keeps n in $3 with nothing reading it),
 * and its area takes 8 of the frame (pad[8] -> pad[6], sp34 after the
 * two pointers). Left: func_802553D4's W360 slots (16 bytes, as
 * above), `li a0,2` at 0x6CE4 (ugen emits $4 before $5 there; swapping
 * the two in the .s gives the original, no source form found), one
 * float temp (f10 for f8) in func_80252174, func_80251EE0's ret, and
 * func_8025CEA0's add.s operand order.
 *
 * Pass 13 (82 to 42): func_80251EE0's false path returns no value
 * (`if (ret == 0) return;`, then `return f() != 0;`). With no R2 store
 * on that path ret stays a ugen temporary (t6) and the size and every
 * register are the original's; only the delay slot differs (nop for
 * `move v0,t6`). That move is an R2 store before the branch, which only
 * an inlined static's `return f() != 0` gives (`if (g(arg0)) {...}`
 * matches exactly), but g's stub then lands just before func_80251EE0,
 * where the original has none.
 *
 * Pass 13 (42 to 40): func_80252174's 60.0f in f8 came from ugen's FP
 * temporary queue (f4..f10, least recently freed first): it needs three
 * more allocate/free turns after the trunc.w.s. func_8025216C returns a
 * float, `return n * 0.5f;` (mtc1, cvt.s.w, li.s, mul.s into f0), which
 * the caller ignores; as1 deletes the dead code but the turns stay.
 * `return n;` as f32 is one turn, `n * 2.0f` becomes an add.s. And the
 * three `+ 0.3` doubles (m2c's 0.3000000117579475) are the literal 0.3:
 * the .rodata now matches in every version.
 *
 * Pass 13, func_802553D4's W360 slots (36 of the 38 words): the
 * original's front-end frame is 208 like ours, but it has 16 bytes less
 * above the first func_80255064 W360 statement and 16 more after it.
 * Merging temp_v0_2 into var_s4, temp_s2 into var_s2 and temp_v0_6 into
 * temp_v0_41 (with the two fp->94 decrements written on the field, or
 * var_s4 takes v0's place there) gives the first half; any 16 bytes of
 * front-end temporaries created after that statement give the rest: a
 * dead call with five nested calls as arguments (five int temporaries,
 * the pool has one) leaves only `li a0,2` (us/eu/jp 40 to 4). No real
 * statement after it needs more than one int, one double or twelve
 * floats, so the source of those 16 bytes is still unknown (dead debug
 * code would fit); scratch/6BBE0/p13/NOTES.txt has what was ruled out.
 *
 * Pass 14 (40 to 4): the pass 13 model committed. temp_v0_2, temp_s2
 * and temp_v0_6 are merged into var_s4, var_s2 and temp_v0_41 (the two
 * fp->94 decrements written on the field), and a flagged fake in the
 * dead call list, a call with five nested calls as arguments, adds the
 * 16 bytes of front-end temporaries after the W360 statements. No
 * visible statement after them needs more than the pools hold (one int,
 * one double, twelve floats; nothing after them needs an int or double
 * temporary at all), so whatever the original had there left no code.
 * The `li a0,2` after `addiu a1,sp,268` at 0x6CE4 is func_80254DC8's
 * parameter order: (pointer, kind, radius). IPA still gives the
 * parameters a0/a1 by the body's first use, but callers set up the
 * arguments in source order (4 to 2).
 *
 * Pass 16 (2 to 1): func_8025CEA0's `add.s $f10,$f0,$f8`. The front end
 * always puts pos[4]'s load first in `off + pos[4]`, but uopt enters a
 * commutative expression once per procedure and emits every later copy
 * (either operand order) with the first one's order. A dead `x = off;
 * x += pos[4];` (x is set again before its use) before the call enters
 * it as (off, load): flagged as a fake. Left: func_80251EE0's `move
 * v0,t6` in the first `beqz` delay slot, an R2 store that only an
 * inlined static's return gives, with no slot for its stub. Other flag
 * sets and file splits were tried for both (scratch/6BBE0/p16/NOTES.txt);
 * the object is one -O3 file.
 *
 * Pass 17 (1 to 0): func_80251EE0 is `return A && B;` returning int.
 * In a return, the front end evaluates `&&` in $v0 itself (store A to
 * R2, branch on it, store B to R2) only when the function returns int,
 * the type of `&&` (s32 is long, and a long or short return goes
 * through a temporary); that R2 store before the branch is the `move
 * v0,t6` in the delay slot. No fake. .rodata (its 30 jump-table
 * words too) is the original's word for word in us, eu and jp.
 *
 * Data: the file defines its .data (0x2C0, D_802A0EF0-D_802A11A0) and
 * .bss (0x30, D_802ACFB0-D_802ACFD4), both only its own (5E3F0's .data
 * ends where it starts, and its .bss, up to D_802ACF68, holds D_802ACF08,
 * which this file reads). Typed definitions in
 * place of the draft's u8 externs; the byte arithmetic on them casts to
 * u8 * and the .text is the same.
 *
 * jp lacks one height test in func_802553D4 (VERSION_JP); eu is us.
 */
#include "common.h"
#include "m2c.h"
#include "player.h"
#include "426E0.h"
#include "48600.h"
#include "4DE50.h"
#include "4E030.h"
#include "4ED50.h"
#include "530C0.h"
#include "54E40.h"
#include "5E3F0.h"
#include "6BBE0.h"
#include "86680.h"
#include "87190.h"
#include "87D80.h"
#include "A4CE0.h"
#include "ACA00.h"
#include "78CA0.h"
#include "8A7A0.h"
#include "949A0.h"
#include "AA580.h"

typedef struct { s32 n; f32 f4; s32 unk8; f32 fC; } SeqA; /* 0x10 */
typedef struct { s32 n; u16 v; } SeqB; /* 0x8 */
typedef struct Seq { s32 len[3]; s32 idx[3]; s32 cnt[3]; SeqA *a; SeqB *b; SeqB *c; } Seq;

#define FDIFF(a, b) ((a) < (b) ? -((a) - (b)) : ((a) - (b)))
#define W360(a) ((a) >= 360.0f ? (a) - 360.0f : ((a) < 0.0f ? (a) + 360.0f : (a)))
#define M2C_BITWISE(type, expr) ((type)(expr))

extern UnkStruct_800AEDF0 D_800AEDF0[5];
extern UnkStruct_802ACF08 D_802ACF08[PORT_SIZE(5)];

/* func_8025D544's task argument: a player and a direction (func_802553D4's
 * sp134) */
typedef struct {
    /* 0x00 */ UnkStruct_800BCFE8 *unk0;
    /* 0x04 */ s32 unk4;
} UnkStruct_8025D544;

void free(void *);
void func_802268F4(s32);
PORT_RET(s32, void) func_8022979C(PORT_RET(s32, void *), s32, s32);
PORT_RET(s32, void) func_8022984C(void *, s32);
s32 func_80229C90(PORT_RET(s32, void *), s32, s32, s32, s32, s32);
PORT_RET(s32, void) func_80229F74(void *, s32);
UnkStructA *func_8022F550(UnkStructA *arg0, s32 arg1);
void *func_8022FA88();
PORT_RET(void, s32) func_8022FC90(void *);
void * func_80231274(s32, s32, s32, void *);
s32 func_80232D18(UnkStructA *arg0, s32 arg1);
s32 func_80238A10(void *, void *, PORT_RET(s32, void *), s32, s32);
PORT_RET(void, s32) func_8023903C(s32);
void func_80239094(void);
s32 *func_802391F0(void);
UnkStruct_8023A834 *func_8023A834(void);
UnkStructA *func_802443F4(s32 arg0);
f32 func_8026E938(UnkStructA_40 *arg0);
PORT_IP(s32) func_80270770(s16, s16);
PORT_RET(s32, void) func_80271F74(PORT_RET(s32, void *));
PORT_RET(f32, void) func_80277484(void);
void func_8027F820();
void func_8027F858(PORT_IP(s32), s32);
s32 func_8028A81C(s32, f32, f32, f32, PORT_IP(s32));
void func_80291944(void *, s32, f32);
void func_80297D30(s32, void *);
void func_80297D80(void *, void *, s32);
void func_80297D88(s32, void *, PORT_IP(s32));
s32 func_80297D90(void *, void *, s32);
void func_80297DA8(void *, s32, void *, void *, void *, s32);
void func_80297DB0(void *);
void func_80297FA0(s32);
void * malloc(s32);
f32 sqrtf(f32);

extern u8 D_1000000[];
extern Rec926 D_8008E658[48];
extern u8 D_8008F3D8[];
extern u8 D_800AEE04[];
extern u8 D_800AEE14[];
extern u8 D_800AEE1C[];
extern u8 D_800AEE3C[];
extern u8 D_800AEE58[];
extern u8 D_800AEE94[];
extern s32 D_800AEF94;
extern UnkStruct_800BCFE8 D_800BCFE8[4];
extern PORT_IP(s32) D_800BD080;
extern PORT_IP(s32) D_800BD1A8;
extern u8 D_800BD238[];
extern PORT_IP(s32) D_800BD2D0;
extern PORT_IP(s32) D_800BD3F8;
#ifdef TARGET_PC
/* fields the N64 names on their own (docs/PORT.md, "The scattered layout") */
#undef D_800AEF94
#undef D_800BD080
#undef D_800BD1A8
#undef D_800BD2D0
#undef D_800BD3F8
#define D_800AEF94 (D_800AEDF0[2].unk14)
#define PORT_BCFE8_98(i) (*(PORT_IP(s32) *) &D_800BCFE8[i].unk98)
#define D_800BD080 PORT_BCFE8_98(0)
#define D_800BD1A8 PORT_BCFE8_98(1)
#define D_800BD2D0 PORT_BCFE8_98(2)
#define D_800BD3F8 PORT_BCFE8_98(3)
/* 54E40.c and port/tools/gen_regions.py see D_800BCFE8 as port_types.h's
   Port_800BCFE8: the same layout */
_Static_assert(sizeof(UnkStruct_800BCFE8) == sizeof(Port_800BCFE8), "Port_800BCFE8's size");
_Static_assert(offsetof(UnkStruct_800BCFE8, unk18) == offsetof(Port_800BCFE8, unk18), "Port_800BCFE8.unk18");
_Static_assert(offsetof(UnkStruct_800BCFE8, unk98) == offsetof(Port_800BCFE8, unk98), "Port_800BCFE8.unk98");
_Static_assert(offsetof(UnkStruct_800BCFE8, unk9C) == offsetof(Port_800BCFE8, unk9C), "Port_800BCFE8.unk9C");
#endif
extern u8 D_800BD488[];
extern u8 D_800BE848[];
extern u8 D_800BE860[];
extern u8 D_800BE868[PORT_SIZE(PORT_SIZEOF_OSTHREAD)]; /* an OSThread (its stack after it, up to D_800BEA58, is the host thread's own) */
extern u8 D_800BEA58[];
typedef struct { f32 x, z; } Pt2;
typedef struct { Pt2 p[4]; } Pt2x4;
extern s32 D_802AC5D0;
extern s32 D_802AC758;
extern u8 D_802AC760[];
extern PORT_RET(u8, u8 *) D_802AC820[]; /* (two objects: pointers) */

static void func_80251424(UnkStruct_800BCFE8 *arg0);
static s32 func_8025156C(UnkStructA *arg0);
static void func_802515D8(UnkStruct_800BCFE8 *arg0);
static s32 func_80251708(s32 arg0);
static void *func_80251974(UnkStructA *arg0, f32 *arg1);
static f32 func_80251994(f32 *arg0, f32 *arg1);
static s32 func_802519B4(f32 arg0);
static PORT_IP(s32) func_80251A24(s32 arg0, f32 *arg1, f32 arg2);
static s32 func_80251AC8(s32 arg0);
static void *func_80251B08(s32 arg2, s32 *arg0, s32 arg1);
static s32 func_80251BDC(f32 *arg1, f32 *arg0);
static f32 func_80251C48(f32 *arg1, f32 *arg0);
static void *func_80251C88(PORT_IP(s32) arg0);
static void *func_80251D10(UnkStructA *arg0, f32 *arg1);
s32 func_80251D30(UnkStruct_800BCFE8 *arg0, s32 arg1, s32 arg2, s32 arg3);
static void func_80251E5C(UnkStruct_800BCFE8 *arg0);
static int func_80251EE0(f32 *arg0);
static void func_80252048(UnkStruct_800BCFE8 *arg0);
static f32 func_8025216C(f32 d);
void func_80254FA0(void);
static void func_80252174(UnkStruct_800BCFE8 *arg0);
static s32 func_80252330(s32 *arg0, f32 arg1);
static f32 func_80252380(UnkStruct_800BCFE8 *arg0, f32 arg1);
static f32 func_802523E0(UnkStruct_800BCFE8 *arg0);
static f32 func_80252490(UnkStruct_800BCFE8 *arg0);
static f32 func_80252598(f32 *arg0, f32 *arg1);
static s32 func_80252658(f32 *arg1, f32 *arg0);
static f32 func_802526A0(UnkStruct_800BCFE8 *arg1, f32 *arg0);
static s32 func_80252724(UnkStruct_800BCFE8 *arg0);
static s32 func_80252918(s32 *arg1, s32 arg0, s32 arg2);
static s32 func_802529A4(UnkStructA *arg0, s32 arg1, s32 arg2, f32 arg3);
static s32 func_80252AF8(s32 arg0, s32 *arg1, s32 arg2);
static s32 func_80252BF8(s32 arg0, s32 *arg1);
static void *func_80252CB4(UnkStructA *arg0, f32 *arg1);
static f32 func_80252CD4(UnkStruct_800BCFE8 *arg0, f32 arg1);
static void func_80252D14(UnkStruct_800BCFE8 *arg0);
static s32 func_80252EA4(UnkStruct_800BCFE8 *arg0);
static void func_802530A8(UnkStruct_800BCFE8 *arg0);
static void func_80254C90(UnkStruct_800BCFE8 *arg0);
static PORT_IP(s32) func_80254DC8(void *arg0, s32 arg1, f32 arg2);
static void *func_80254E00(UnkStructA *arg0, f32 *arg1);
static s32 func_80254E20(UnkStruct_800BCFE8 *arg0, s32 arg2, s32 arg1);
static void func_80254EC4(UnkStruct_800BCFE8 *arg0);
static void func_80254F20(UnkStruct_800BCFE8 *arg0);
static void func_80254FA8(UnkStruct_800BCFE8 *arg0);
static s32 func_8025500C(s32 arg0, UnkStructA *arg1);
static void func_80255040(UnkStructA_40 *arg0, UnkStructA_40 *arg1);
static void func_80255064(UnkStructA_40 *arg0, UnkStructA_40 *arg1, f32 arg2, f32 arg3, f32 arg4);
static s32 func_80255098(UnkStruct_800BCFE8 *arg0);
static void func_80255110(UnkStruct_800BCFE8 *arg0);
static void func_80255174(UnkStruct_800BCFE8 *arg0);
static void func_802551B4(UnkStruct_800BCFE8 *arg0);
s32 func_80255224(f32 *arg0, f32 *arg1, s32 arg2);
static s32 func_802552B8(UnkStruct_800BCFE8 *arg0);
static void func_80255350(UnkStruct_800BCFE8 *arg0);
static void func_802553D4(void);
void func_8025C628(void);
void func_8025C840();
void func_8025CB60(void);
void func_8025CC5C(void);
void func_8025CDAC(void);
void func_8025CEA0(void);
void func_8025D008(UnkStructA *arg0);
void func_8025D1AC(UnkStructA *arg0);
void func_8025D35C(void);
s32 func_8025D504(s32 arg0);
void func_8025D544(void);
void func_8025D858(void);
void func_8025DAB0(void);
void func_8025DC18(void);
void func_8025DC60(s32 arg0, s32 arg1, s32 arg2, s32 arg3, s32 arg4);
void func_8025E0C4(s32 arg0, s32 arg1, s32 arg2);
void func_8025E0D4(s32 arg0);
UnkStruct_800BCFE8 *func_8025E0DC(s32 arg0);
void func_8025E100(s32 arg0);
void func_8025E1D4(u8 **arg0);

/* .data (0x2C0, us 0x802A0EF0-0x802A11B0: from 5E3F0's function table to
 * 7D840's .data; only this file uses it, 5E3F0's header names
 * D_802A0EF0 as its end). Defined in address order. */

/* the eight directions as (x, z) grid steps, indexed by dir & 7 */
s32 D_802A0EF0[8][2] = {
    { 0, 1 }, { 1, 1 }, { 1, 0 }, { 1, -1 }, { 0, -1 }, { -1, -1 }, { -1, 0 }, { -1, 1 },
};
/* three words nothing references */
s32 D_802A0F30[3] = { 1, 6, 13 };
/* the same eight directions as unit vectors (diagonals 0.7) */
f32 D_802A0F3C[8][2] = {
    { 0.0f, 1.0f }, { 0.7f, 0.7f }, { 1.0f, 0.0f }, { 0.7f, -0.7f },
    { 0.0f, -1.0f }, { -0.7f, -0.7f }, { -1.0f, 0.0f }, { -0.7f, 0.7f },
};
s32 D_802A0F7C[8] = { 0x80, 0x60, 0x40, 0x20, 0x00, 0xE0, 0xC0, 0xA0 };
s32 D_802A0F9C = 0;
Pt2x4 D_802A0FA0 = { {
    { 2035.0f, 1220.0f }, { 2750.0f, 1220.0f }, { 2035.0f, 1900.0f }, { 2750.0f, 1900.0f },
} };
f32 D_802A0FC0[6][3] = {
    { 1700.0f, 0.0f, 1400.0f }, { 1700.0f, 0.0f, 2000.0f }, { 2200.0f, 0.0f, 2200.0f },
    { 2600.0f, 0.0f, 2200.0f }, { 3000.0f, 0.0f, 1800.0f }, { 3000.0f, 0.0f, 1400.0f },
};
f32 D_802A1008[4][3] = {
    { 1900.0f, 0.0f, 1200.0f }, { 2700.0f, 0.0f, 1200.0f },
    { 1900.0f, 0.0f, 1800.0f }, { 1800.0f, 0.0f, 2700.0f },
};
s32 D_802A1038[3] = { 3, 2, 1 };

/* func_8025DC60's table, indexed by its arg1 (0-9) as one array of 0x20-byte
 * records; it compares the record with D_802A10C4, D_802A10E4, D_802A1104
 * and D_802A1144, so they are separate symbols here, as in the ROM's
 * references */
typedef struct {
    /* 0x00 */ s32 unk0;
    /* 0x04 */ s32 unk4;
    /* 0x08 */ s32 unk8;
    /* 0x0C */ s32 unkC;
    /* 0x10 */ f32 unk10;
    /* 0x14 */ f32 unk14;
    /* 0x18 */ f32 unk18;
    /* 0x1C */ s32 unk1C;
} UnkStruct_802A1044; /* size 0x20 */

#ifdef TARGET_PC
/* func_8025DC60 indexes D_802A1044 with its kind (0-9) across the four
   names after it: one array on the host */
UnkStruct_802A1044 D_802A1044[10] = {
    { 3, 3, 2, 1, 35.0f, 35.0f, 600.0f, 0x323 },
    { 3, 5, 3, 1, 60.0f, 60.0f, 100.0f, 0x320 },
    { 3, 3, 3, 1, 60.0f, 60.0f, 200.0f, 0x321 },
    { 3, 5, 3, 1, 35.0f, 60.0f, 200.0f, 0x322 },
    { 4, 4, 3, 1, 60.0f, 60.0f, 200.0f, 0x324 },
    { 4, 3, 3, 1, 60.0f, 60.0f, 200.0f, 0x327 },
    { 5, 7, 3, 3, 60.0f, 60.0f, 200.0f, 0x325 },
    { -1, 4, 3, 1, 60.0f, 60.0f, 200.0f, 0x328 },
    { 5, 8, 5, 1, 60.0f, 60.0f, 200.0f, 0x328 },
    { 8, 5, 3, 1, 60.0f, 60.0f, 200.0f, 0x322 },
};
#define D_802A10C4 (D_802A1044 + 4)
#define D_802A10E4 (D_802A1044 + 5)
#define D_802A1104 (D_802A1044 + 6)
#define D_802A1144 (D_802A1044 + 8)
#else
UnkStruct_802A1044 D_802A1044[4] = {
    { 3, 3, 2, 1, 35.0f, 35.0f, 600.0f, 0x323 },
    { 3, 5, 3, 1, 60.0f, 60.0f, 100.0f, 0x320 },
    { 3, 3, 3, 1, 60.0f, 60.0f, 200.0f, 0x321 },
    { 3, 5, 3, 1, 35.0f, 60.0f, 200.0f, 0x322 },
};
UnkStruct_802A1044 D_802A10C4[1] = {
    { 4, 4, 3, 1, 60.0f, 60.0f, 200.0f, 0x324 },
};
UnkStruct_802A1044 D_802A10E4[1] = {
    { 4, 3, 3, 1, 60.0f, 60.0f, 200.0f, 0x327 },
};
UnkStruct_802A1044 D_802A1104[2] = {
    { 5, 7, 3, 3, 60.0f, 60.0f, 200.0f, 0x325 },
    { -1, 4, 3, 1, 60.0f, 60.0f, 200.0f, 0x328 },
};
UnkStruct_802A1044 D_802A1144[2] = {
    { 5, 8, 5, 1, 60.0f, 60.0f, 200.0f, 0x328 },
    { 8, 5, 3, 1, 60.0f, 60.0f, 200.0f, 0x322 },
};
#endif
/* handed to func_80297D30 by func_802513E0 */
void *D_802A1184[] = {
    func_8025DC60, func_8025E0C4, func_8025E0D4, func_8025E0DC,
    func_80251534, func_80251804, func_80251D30,
};
/* func_8025E1D4's colours, indexed by D_802ACFD0 (1-2) and the one before;
 * the word after them is the section's padding */
s32 D_802A11A0[3] = { 0x00, 0x7F, 0xFF };

/* .bss (0x30, us 0x802ACFB0-0x802ACFE0: from 5E3F0's D_802ACF68 to 78CA0's
 * .bss). In address order; IDO -O3 puts only referenced .bss variables in
 * the section, and the unreferenced word at 0x802ACFCC is D_802ACFC8's
 * second element. */
f32 D_802ACFB0;
f32 D_802ACFB4;
f32 D_802ACFB8;
s32 D_802ACFBC;
f32 D_802ACFC0;
s32 D_802ACFC4;
s32 D_802ACFC8[2];
s32 D_802ACFD0;
s32 D_802ACFD4;

void func_8025E1D4(u8 **arg0) {
    PORT_UP(s32) *g;
    s32 i;

    if (D_802ACFD0 != 0) {
        if (D_802ACFD4 >= 9) {
            D_802ACFD4 = 0;
            D_802ACFD0++;
        }
        if (D_802ACFD0 >= 3) {
            func_80297FA0(1);
            D_802ACFD0 = 0;
#ifdef TARGET_PC
            /* the reset's wipe done: the N64 spins until the NMI */
            for (;;) port_nmi_wait();
#else
            for (;;) {}
#endif
        }
        g = (PORT_UP(s32) *) *arg0;
        { PORT_UP(s32) *_g = g; g += 2; _g[0] = 0xB900031D; _g[1] = 0x5041C8; }
        { PORT_UP(s32) *_g = g; g += 2; _g[0] = 0xFCFFFFFF; _g[1] = 0xFFFDF6FB; }
        { PORT_UP(s32) *_g = g; g += 2; _g[0] = 0xFF10013F; _g[1] = (PORT_UP(s32)) D_1000000; }
        { PORT_UP(s32) *_g = g; g += 2; _g[0] = 0xF7000000; _g[1] = 0x10001; }
        { PORT_UP(s32) *_g = g; g += 2; _g[0] = 0xFA000000; _g[1] = ((s32 *) D_802A11A0)[D_802ACFD0] & 0xFF; }
        for (i = 0; i < 0xF0; i += 8) {
            { PORT_UP(s32) *_g = g; g += 2; _g[0] = (((i + D_802ACFD4) & 0x3FF) << 2) | 0xF64FC000; _g[1] = (i & 0x3FF) << 2; }
        }
        { PORT_UP(s32) *_g = g; g += 2; _g[0] = 0xFA000000; _g[1] = ((s32 *) D_802A11A0)[D_802ACFD0 - 1] & 0xFF; }
        for (i = 0; i < 0xF0; i += 8) {
            { PORT_UP(s32) *_g = g; g += 2; _g[0] = (((i + 8) & 0x3FF) << 2) | 0xF64FC000; _g[1] = ((i + D_802ACFD4) & 0x3FF) << 2; }
        }
        D_802ACFD4++;
        *arg0 = (u8 *) g;
    }
}

void func_8025E16C() {
    D_802ACFD0 = D_802ACFD4 = 0;
    func_80297DA8(D_800BE868, 2, func_8025E100, NULL, D_800BEA58, 0x7F);
    func_80297DB0(D_800BE868);
}

void func_8025E100(s32 arg0) {
    func_80297D80(D_800BE848, D_800BE860, 1);
    func_80297D88(0xE, D_800BE848, 0);
    func_80297D90(D_800BE848, NULL, 1);
    func_8026C8E8();
    D_802ACFD0 = 1;
}

UnkStruct_800BCFE8 *func_8025E0DC(s32 arg0) {
    return &D_800BCFE8[arg0];
}

void func_8025E0D4(s32 arg0) {

}

void func_8025E0C4(s32 arg0, s32 arg1, s32 arg2) {

}

void func_8025DC60(s32 arg0, s32 arg1, s32 arg2, s32 arg3, s32 arg4) {
    UnkStruct_800AEDF0 *ent;
    UnkStruct_802A1044 *def;
    UnkStructA *obj;
    UnkStruct_800BCFE8 *p;
    s32 i;
    s32 k;

    ent = &D_800AEDF0[arg0];
    D_802AC758++;
    def = &D_802A1044[arg1];
    ent->unk24 = 2;
    ent->unk18 = 0x200;
    ent->unk14 = def->unk0;
    ent->unk1C = def->unk4;
    ent->unk20 = def->unk8;
    func_8024585C(arg0);
    func_802459BC(arg0);
    obj = func_802443F4(arg0);
    if (arg1 == 7) {
        obj->unkC = 0;
    } else {
        obj->unkC &= ~0xA0;
    }
    if (arg1 != 5) {
        func_8026CBD4(obj->unk40->unk3C);
        func_8022A1E8(obj->unk40);
        if (arg1 == 7 || arg1 == 8) {
            obj->unk28 = def->unk1C;
        } else {
            obj->unk28 = 0x320;
        }
        obj->unk40 = func_8022A6C4(func_8026CE28(obj->unk28), 0x40);
        func_80229F74(obj->unk40, 2);
        func_80229E38(obj->unk40, 0, 0);
        func_80229E38(obj->unk40, -1, 1);
        obj->unk40->unkC |= 0x4000;
        func_8022984C(obj->unk40, 12);
        for (i = 0; i < 12; i++) {
            func_802297B8(PORT_PTR(obj->unk40), 0x4B, i, i);
        }
        if (arg1 != 7 && arg1 != 8) {
            k = func_802280F4(PORT_PTR(obj->unk40), 0x10);
            for (i = 0; i < 16; i++) {
                func_80228008(k, i, def->unk1C);
                if (arg1 == 0) {
                    func_80227FE8(k, i, i + 0x22);
                } else {
                    func_80227FE8(k, i, i);
                }
            }
        }
    }
    func_802512C0(arg2, arg3, arg4);
    func_8024585C(0);
    p = &D_800BCFE8[arg0];
    p->unk9C = &D_802ACF08[arg0];
    p->unk0 = 1;
    p->unk98 = 0;
    p->unkC = arg0;
    if (arg1 == 9) {
        p->unk10 = 1;
    } else {
        p->unk10 = 0;
    }
    p->unk18 = func_802443F4(arg0);
    p->unk1C = func_802443F4(p->unk10);
    p->unk4 = 3;
    func_802515D8(p);
    p->unk84 = 0;
    p->unk88 = 0;
    p->unk8C = 0;
    p->unk90 = 0;
    p->unk11C = 0;
    p->unk120 = 0;
    p->unk14 = arg1;
    p->unk94 = -1;
    p->unk124 = 0;
    p->unk7C = 0.0f;
    p->unk78 = 0.0f;
    /* (one local for both objects: a second one moves the frame) */
    obj = (UnkStructA *) func_8023A840();
    ((UnkStruct_802AC610 *) obj)->unk2C = 0;
    D_802ACFC4 = def->unkC;
    if (((UnkStruct_802AC610 *) obj)->unk10 == 1) {
        if (ent->unk14 != -1) {
            ent->unk14++;
        }
    }
    func_80255110(p);
    if (def == D_802A10E4) {
        func_80238A10(func_8025CB60, (void *) p, 0, 0, 0x130);
    }
    D_802ACFB0 = def->unk18;
    D_802ACFB4 = def->unk10;
    D_802ACFB8 = def->unk14;
    D_802ACFBC = 0;
    p->unkA0.w = func_80238A10(func_802553D4, (void *) p, 0, 0, 0x130);
    func_80238A10(func_8025C840, (void *) p, 0, 0, 0x130);
    if ((def >= D_802A1044 && def < D_802A10C4) || def == D_802A1104 || def == D_802A1144) {
        func_80238A10(func_8025C628, (void *) p, 0, 0, 0x130);
    }
}

void func_8025DC58(void) {
}

void func_8025DC50(void) {
}

void func_8025DC48(void) {
}

void func_8025DC40(void) {
}

void func_8025DC38(void) {
}

void func_8025DC30(void) {
}

void func_8025DC28(void) {
}

void func_8025DC20(void) {
}

void func_8025DC18() {

}

void func_8025DAB0() {
    UnkStructA *player;
    UnkStructA *obj;
    UnkStructA_40 *src;
    UnkStructA_40 *dst;
    s32 i;
    f32 f;
    f32 s;

    player = (UnkStructA *) func_802391F0();
    obj = func_80231274(0xA, 0x03080000, 0xD0, NULL);
    dst = obj->unk40;
    src = player->unk40;
    dst->unk10 = src->unk10;
    dst->unk14 = src->unk14 + 50.0f;
    dst->unk18 = src->unk18;
    obj->unk40->unk36 = 0xFF;
    for (i = 0; i < 20; i++) {
        f = i;
        s = ((2.0f * f) / 20.0f) + 1.0f;
        obj->unk40->unk30 = s;
        obj->unk40->unk2C = s;
        obj->unk40->unk28 = s;
        obj->unk40->unk36 = 255.0f - ((f * 255.0f) / 20.0f);
        func_80239094();
    }
    func_8022FC90(obj);
    func_80239430();
}

void func_8025D858() {
    f32 f;
    f64 r1;
    f64 r2;
    UnkStructA *p;
    UnkStructA *obj;
    UnkStructA_40 *o;
    UnkStructA_40 *s;
    s32 i;
    s32 j;

    p = (UnkStructA *) func_802391F0();
    obj = func_80231274(0x32B, 0x03080080, 0x40, NULL);
    r1 = func_8025E63C();
    r2 = func_8025E63C();
    o = obj->unk40;
    s = p->unk40;
    o->unk10 = s->unk10 + (f32) (r1 * 50.0 + -25.0);
    o->unk14 = s->unk14;
    o->unk18 = s->unk18 + (f32) (r2 * 50.0 + -25.0);
    obj->unk40->unk36 = 0xFF;
    func_8022984C(obj->unk40, 2);
    for (i = 0, j = 0; i < 20; i++) {
        f = ((f32) i * 0.5f) / 20.0f + 1.0f;
        obj->unk40->unk30 = f;
        obj->unk40->unk2C = f;
        obj->unk40->unk28 = f;
        obj->unk40->unk36 = 255.0f - ((f32) i * 255.0f) / 20.0f;
        obj->unk40->unk14 += 6.0f;
        if (j < 10) {
            if (!(j & 1)) {
                func_802297B8((PORT_RET(s32, void *)) obj->unk40, 0x32C, 0, j);
                func_802297B8((PORT_RET(s32, void *)) obj->unk40, 0x32C, 1, j + 1);
            }
            j += 2;
        }
        func_80232DB4(obj);
        func_80239094();
    }
    func_8022FC90(obj);
    func_80239430();
}

void func_8025D544() {
    UnkStruct_800BCFE8 *src;
    s32 dir;
    UnkStructA *obj;
    UnkStructA_40 *o;
    UnkStructA_40 *s;
    f32 *t;
    s32 dist;
    f32 y;
    f32 dy;
    f32 ady;
    f32 x;
    f32 z;
    s32 i;

    src = ((UnkStruct_8025D544 *) func_802391F0())->unk0;
    dir = ((UnkStruct_8025D544 *) func_802391F0())->unk4;
    obj = func_80231274(0x32A, 0x03000000, 0xD0, NULL);
    o = obj->unk40;
    s = src->unk18->unk40;
    o->unk10 = s->unk10;
    o->unk14 = s->unk14;
    o->unk18 = s->unk18;
    obj->unk40->unk20 = (dir * 45.0f >= 360.0f) ? dir * 45.0f - 360.0f : ((dir * 45.0f < 0.0f) ? dir * 45.0f + 360.0f : dir * 45.0f);
    obj->unk40->unk1C = 45.0f;
    obj->unk40->unkC |= 0x10000;
    obj->unk6C = 0.0f;
    obj->unk70 = 0.0f;
    obj->unk68 = 0.0f;
    func_802311E8(obj);
    dist = func_80251C48((f32 *) &src->unk20, (f32 *) &src->unk2C);
    i = dist;
    dy = obj->unk40->unk14 / dist;
    ady = (dy < 0) ? -dy : dy;
    if (dist > 0) {
        t = ((f32 (*)[2]) D_802A0F3C)[dir];
        do {
            obj->unk40->unk10 += t[0] * 20.0f;
            obj->unk40->unk14 -= ady * 20.0f;
            if (obj->unk40->unk14 < 0.0f) {
                obj->unk40->unk14 = 0.0f;
            }
            obj->unk40->unk18 += t[1] * 20.0f;
            func_80239094();
            i -= 20;
        } while (i > 0);
    }
    x = obj->unk40->unk10;
    y = obj->unk40->unk14;
    z = obj->unk40->unk18;
    func_80231408(obj, 0x01000000);
    func_8026C51C(0x219, x, y, z);
    func_80238A10(func_8025DAB0, (void *) obj, 0, 0, 0x130);
    for (i = 0; i < 8; i++) {
        func_80238A10(func_8025D858, (void *) obj, 0, 0, 0x130);
        func_8023903C(4);
    }
    func_80239094();
    func_8022FC90(obj);
    func_80239430();
}

s32 func_8025D504(s32 arg0) {
    if (((arg0 & 0xF) == 0xF) || (arg0 & 0x60) || (arg0 == 0x2010) || (arg0 == 0x10) || (arg0 & 0x8000)) {
        return 0;
    }
    return 1;
}

void func_8025D35C() {
    UnkStructA *obj;
    void *res;
    s32 dir;
    s32 i;
    UnkStructA_40 *p;
    f32 *t;
    UnkStructA_40 *o;
    f32 x;
    f32 z;

    func_8026C660(0x239);
    obj = (UnkStructA *) func_802391F0();
    res = func_8026CE28(0x32E);
    dir = func_802519B4(obj->unk40->unk20);
    p = func_8022A6C4(res, 0);
    p->unkC |= 0x80;
    p->unk36 = 0xFA;
    o = obj->unk40;
    t = ((f32 (*)[2]) D_802A0F3C)[dir];
    x = o->unk10 + t[0] * 50.0f;
    z = o->unk18 + t[1] * 50.0f;
    p->unk10 = x;
    p->unk18 = z;
    p->unk14 = 80.0f;
    p->unk20 = obj->unk40->unk20;
    p->unk24 = func_8025E63C() * 60.0 + -30.0;
    for (i = 0; i < 8; i++) {
        p->unk36 = p->unk36 - 31.25f;
        if (p->unk36 < 0) {
            p->unk36 = 0;
        }
        func_80239094();
    }
    func_8022A1E8(p);
    func_8026CCBC(0x32E);
    func_80239430();
}

void func_8025D1AC(UnkStructA *arg0) {
    s32 hit;
    f32 k = 2.0f;

    func_8026C660(0x1E);
    func_8022979C(PORT_PTR(arg0->unk40), 4, 0xC);
    func_8022979C(PORT_PTR(arg0->unk40), 5, 0xD);
    func_802313DC(arg0, 0x08000000);
    arg0->unk40->unkC &= ~0x4000;
    func_80229E38(arg0->unk40, 0x14, 0);
    func_80229E38(arg0->unk40, -1, 1);
    arg0->unk68 = 13.0f;
    arg0->unk6C = 0.0f;
    arg0->unk70 = 0.40833336f;
    while (arg0->unk68 != 0.0f) {
        arg0->unk40->unk10 += ((f32 (*)[2]) D_802A0F3C)[D_802ACFC8[0]][0] * k;
        arg0->unk40->unk18 += ((f32 (*)[2]) D_802A0F3C)[D_802ACFC8[0]][1] * k;
        func_80230914(arg0);
        hit = arg0->unk40->unk14 <= func_8026E8B8() ? 1 : 0;
        if (hit) {
            func_8027F820(arg0);
            return;
        }
        func_80239094();
    }
}

void func_8025D008(UnkStructA *arg0) {
    s32 i;

    func_8022979C(PORT_PTR(arg0->unk40), 4, 0xC);
    func_8022979C(PORT_PTR(arg0->unk40), 5, 0xD);
    func_80229E38(arg0->unk40, 1, 0);
    func_80229E38(arg0->unk40, 2, 1);
    func_802313DC(arg0, 0x0C000000);
    arg0->unk40->unkC &= ~0x4000;
    for (i = 0; i < 0x3C; i++) {
        if (i == 0x1E) {
            func_8026C660(0x1E);
        }
        func_8029279C(arg0->unk40, 0x1F, 0, 4, (f32) i / 140.0f);
        func_80239094();
    }
    func_80231408(arg0, 0x80000);
    arg0->unk40->unkC |= 0x1000;
    arg0->unk40->unk36 = 0xFF;
    for (i = 0x3C; i != 0; i--) {
        arg0->unk40->unk36 = (s16) (((f32) i / 60.0f) * 255.0f);
        func_80239094();
    }
    func_802313DC(arg0, 0x01000000);
}

void func_8025CEA0() {
    UnkStruct_800BCFE8 *player;
    UnkStructA *obj;
    f32 sign;
    f32 off;
    UnkStructA_40 *pos;
    UnkStructA_40 *dst;
    f32 x;
    f32 z;

    player = (UnkStruct_800BCFE8 *) func_802391F0();
    if (player->unk74 == 90.0f) {
        sign = -1.0f;
    } else {
        sign = 1.0f;
    }
    if (sign < 0.0f) {
        off = 400.0f;
    } else {
        off = -400.0f;
    }
    pos = player->unk18->unk40;
    /* fake: a dead `x += pos->unk10` enters uopt's off + pos->unk10 first with off on the left */
    x = off;
    x += pos->unk10;
    func_8028A81C(8, off + pos->unk10, 150.0f, pos->unk18, 0);
    obj = func_80231274(-1, 0x03000040, 0x20, NULL);
    if (sign < 0.0f) {
        off = 400.0f;
    } else {
        off = -400.0f;
    }
    dst = obj->unk40;
    pos = player->unk18->unk40;
    x = off;
    x += pos->unk10;
    z = pos->unk18;
    dst->unk18 = z;
    dst->unk10 = x;
    dst->unk14 = 100.0f;
    obj->unk6C = 0.0f;
    obj->unk70 = 0.0f;
    obj->unk68 = 0.0f;
    obj->unk30 = 1;
    obj->unk34 = 100.0f;
    func_80232DB4(obj);
    func_8023903C(0x1E);
    func_8022FC90(obj);
    func_80239430();
}

void func_8025CDAC() {
    UnkStruct_800BCFE8 *temp_s1;
    s32 var_s0;

    D_802A0F9C = 1;
    temp_s1 = (UnkStruct_800BCFE8 *) func_802391F0();
    func_8026C660(0x2B0);
    func_8029279C(temp_s1->unk18->unk40, 0, 0, 0x1F, 0.7f);
    func_8023903C(0x14);
    var_s0 = 0x3C;
    do {
        func_8029279C(temp_s1->unk18->unk40, 0, 0, 0x1F, ((f32) var_s0 / 60.0f) * 0.7f);
        func_80239094();
        var_s0 -= 1;
    } while (var_s0 != 0);
    func_802923CC();
    func_8023903C(2);
    D_802A0F9C = 0;
    func_80239430();
}

void func_8025CC5C() {
    UnkStruct_800BCFE8 *sp2C;
    s32 var_s0;
    UnkStructA_40 *temp_a0;
    UnkStructA *temp_v0;
    UnkStructA_40 *temp_v1;

    sp2C = (UnkStruct_800BCFE8 *) func_802391F0();
    temp_v0 = func_80231274(0x329, 0x03080000, 0xD0, NULL);
    temp_v1 = temp_v0->unk40;
    temp_a0 = sp2C->unk18->unk40;
    temp_v1->unk10 = (f32) temp_a0->unk10;
    temp_v1->unk14 = (f32) temp_a0->unk14;
    var_s0 = 0x14;
    temp_v1->unk18 = (f32) temp_a0->unk18;
    temp_v0->unk40->unk1C = (f32) sp2C->unk18->unk40->unk1C;
    temp_v0->unk40->unk20 = (f32) sp2C->unk18->unk40->unk20;
    temp_v0->unk40->unk24 = (f32) sp2C->unk18->unk40->unk24;
    temp_v0->unk40->unk36 = 0xFF;
    temp_v0->unk6C = 0.0f;
    temp_v0->unk70 = 0.0f;
    temp_v0->unk68 = 0.0f;
    do {
        temp_v0->unk40->unk36 = (s16) (s32) ((f32) var_s0 * 12.75f);
        func_80239094();
        var_s0 -= 1;
    } while (var_s0 != 0);
    func_8022FC90(temp_v0);
    func_80239430();
}

void func_8025CB60() {
    UnkStructA_40 *temp_s0;
    UnkStructA *temp_s2;
    UnkStructA *temp_v0;
    UnkStructA_40 *temp_v0_2;

    temp_s2 = ((UnkStruct_800BCFE8 *) func_802391F0())->unk18;
    temp_s0 = temp_s2->unk40;
    temp_v0 = func_80231274(0x327, 0x03000000, 0xD0, NULL);
    temp_v0->unk6C = 0.0f;
    temp_v0->unk70 = 0.0f;
    temp_v0->unk68 = 0.0f;
loop_1:
    temp_v0_2 = temp_v0->unk40;
    temp_v0_2->unk10 = (f32) temp_s0->unk10;
    temp_v0_2->unk14 = (f32) temp_s0->unk14;
    temp_v0_2->unk18 = (f32) temp_s0->unk18;
    temp_v0->unk40->unk1C = (f32) temp_s0->unk1C;
    temp_v0->unk40->unk20 = (f32) temp_s0->unk20;
    temp_v0->unk40->unk24 = (f32) temp_s0->unk24;
    func_802313DC(temp_s2, 0x01000000);
    temp_s0->unkC = (s32) (temp_s0->unkC | 1);
    func_80239094();
    goto loop_1;
}

void func_8025C840() {

    s32 t1;
    f32 spA0[3];
    f32 sp94[3];
    UnkStruct_800BCFE8 *temp_s0;
    UnkStruct_800BCFE8 *var_s1;
    s32 i;
    f32 temp_fs0;
    f32 temp_fs1;
    f32 temp_fv0;
    f32 var_fv0;

    func_802362B8(0xF);
    func_802350F8(1);
    func_80234F6C(1);
    for (;;) {
    if (D_802ACFBC == 0) {
        D_802ACFC0 = 0.0f;
        for (i = 0; i < 2; i++) {
            var_s1 = &D_800BCFE8[i];
            temp_s0 = var_s1 + 1;
            if (D_800AEDF0[var_s1[1].unkC].unk24 == 2) {
                temp_fs0 = func_8026E938(temp_s0->unk18->unk40);
                temp_fs1 = func_8026E938(temp_s0->unk1C->unk40);
                t1 = func_80244BA4(temp_s0->unkC, 0x02000000);
                if (((t1 == 0) && ((func_8026E8B8() == temp_fs0) || (temp_fs0 == 20000.0f))) || (func_8026E8B8() == temp_fs1) || (temp_fs1 == 20000.0f)) {
                    func_802362B8(0x10);
                }
                spA0[0] = temp_s0->unk18->unk40->unk10;
                spA0[1] = temp_s0->unk18->unk40->unk14;
                spA0[2] = temp_s0->unk18->unk40->unk18;
                sp94[0] = temp_s0->unk1C->unk40->unk10;
                sp94[1] = temp_s0->unk1C->unk40->unk14;
                sp94[2] = temp_s0->unk1C->unk40->unk18;
                temp_fv0 = func_80251C48(spA0, sp94);
                if (D_802ACFC0 < temp_fv0) {
                    D_802ACFC0 = temp_fv0;
                }
            }
        }
        var_fv0 = (D_802ACFC0 * 1.2f) + 1500.0f;
        if (var_fv0 > 2500.0f) {
            var_fv0 = 2500.0f;
        }
        func_80234778(0.0f, 45.0f, var_fv0);
    }
    func_80239094();
    }
}

void func_8025C628() {
    UnkStruct_800BCFE8 *temp_s0;
    s32 temp_v1;
    s32 temp_v1_2;
    UnkStruct_802AC610 *temp_s1;
    UnkStructA *temp_v0;
    UnkStructA *temp_v0_2;

    temp_s0 = (UnkStruct_800BCFE8 *) func_802391F0();
    temp_s1 = func_8023A840();
loop_1:
    if (!(temp_s0->unk124 & 2) && (func_80244BA4(temp_s0->unkC, 0x1000) != 0)) {
        temp_v0 = temp_s0->unk18->unk20;
        if (temp_v0 != NULL) {
            temp_v1 = temp_v0->unk8;
            if ((temp_v1 & 0x2000) && (temp_v1 & 0x20000)) {
                func_80233C80((f32 *) &temp_s0->unk20);
                temp_s1->unk2C = (s32) (temp_s1->unk2C + 1);
                temp_s0->unk124 = (s32) (temp_s0->unk124 | 2);
            }
        }
    }
    if (!(temp_s0->unk124 & 4) && ((func_80244BA4(temp_s0->unkC, 0x20000) != 0) || (func_80243D2C(temp_s0->unkC) <= 0))) {
        temp_v0_2 = temp_s0->unk18->unk20;
        if (temp_v0_2 != NULL) {
            temp_v1_2 = temp_v0_2->unk8;
            if ((temp_v1_2 & 0x2000) && (temp_v1_2 & 0x40)) {
                func_80233C80((f32 *) &temp_s0->unk20);
                temp_s1->unk2C = (s32) (temp_s1->unk2C + 1);
                temp_s0->unk124 = (s32) (temp_s0->unk124 | 4);
            }
        }
    }
    if ((temp_s1->unk4 != 5) && !(temp_s0->unk124 & 1) && (func_80243D2C(temp_s0->unkC) <= 0)) {
        func_80239094();
        if (func_8023AA60(temp_s0->unkC) == 1) {
            func_80233C80((f32 *) &temp_s0->unk20);
            temp_s1->unk2C = (s32) (temp_s1->unk2C + 1);
            temp_s0->unk124 = (s32) (temp_s0->unk124 | 1);
        }
    }
    func_80239094();
    goto loop_1;
}

void func_8025C590(s32 arg0) {
    UnkStruct_800AEDF0 *temp_v0;

    temp_v0 = &D_800AEDF0[arg0];
    if (temp_v0->unk24 != 0) {
        if (temp_v0->unk28 != NULL) {
            if (temp_v0->unk28->unk8 & 0x20000) {
                func_80271F74(PORT_PTR(temp_v0->unk40));
            }
            func_8022FC90(temp_v0->unk28);
            temp_v0->unk28 = NULL;
            temp_v0->unkC = 0.0f;
        }
    }
}

s32 func_80255224(f32 *arg0, f32 *arg1, s32 arg2) {
    s32 pad; /* fake: frame-tuned; p9: for-loop forms (with p, &arg1[i * 3], a count) change the code */
    s32 best;
    f32 *p;
    f32 d;
    f32 min;
    s32 i;

    min = 10000.0f;
    i = 0;
    if (arg2 > 0) {
        p = arg1;
        do {
            d = func_80251C48(arg0, p);
            if (d <= min) {
                min = d;
                best = i;
            }
            i++;
            p += 3;
        } while (i != arg2);
    }
    return best;
}

static f32 func_8025216C(f32 d) {
    s32 n;

    if (d <= 500.0f) {
        d /= 100.0f;
        n = (s32) d - 3;
        if (n < 0) {
            n = 0;
        }
    } else {
        n = 5;
    }
    return n * 0.5f;
}

void func_80254FA0(void) {
}

s32 func_80251D30(UnkStruct_800BCFE8 *arg0, s32 arg1, s32 arg2, s32 arg3) {
    Seq *p;

    if (arg0->unk98 != NULL) {
        return 1;
    }
    p = malloc(sizeof(Seq));
    if (arg1 != 0) {
        p->a = malloc(arg1 * 0x10);
    } else {
        p->a = NULL;
    }
    p->len[0] = arg1;
    p->idx[0] = 0;
    p->cnt[0] = 0;
    if (arg2 != 0) {
        p->b = malloc(arg2 * 8);
    } else {
        p->b = NULL;
    }
    p->len[1] = arg2;
    p->idx[1] = 0;
    p->cnt[1] = 0;
    if (arg3 != 0) {
        p->c = malloc(arg3 * 8);
    } else {
        p->c = NULL;
    }
    p->len[2] = arg3;
    p->idx[2] = 0;
    p->cnt[2] = 0;
    arg0->unk0 &= ~3;
    arg0->unk98 = p;
    arg0->unk0 |= 3;
    return 0;
}

static void func_802553D4() {
    f32 temp_fs4;
    f32 spC4;
    UnkStructA_40 *var_s0;
    s32 sp150;
    UnkStruct_800BCFE8 *var_fp;
    UnkStruct_8023A834 *sp148;
    UnkStructA_40 *temp_v0_41;
    UnkStructA *var_s5;
    f32 temp_fs1_3;
    UnkStruct_8025D544 sp134;
    f32 temp_fs2;
    f32 sp12C;
    s32 var_s2;
    f32 temp_fs3;
    s32 var_s3;
    f32 temp_fv0;
    s32 sp118;
    f32 sp10C[3];
    UnkStruct_802AC610 *sp108;
    s32 var_s4;
    Pt2x4 spE4;
    s32 temp_v1;
    UnkStructA *temp_s1;

    sp108 = func_8023A840();
    sp148 = func_8023A834();
    var_fp = (UnkStruct_800BCFE8 *) func_802391F0();
    sp118 = var_fp->unkC;
    func_802515D8(var_fp);
    func_80255174(var_fp);
    var_fp->unk74 = func_80252598((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C);
    for (;;) {
    if ((D_802AC5D0 & 4) && (func_80243D2C(var_fp->unkC) <= 0)) {
        var_fp->unk0 = 0;
        var_fp->unk4 = 0xF3;
        var_fp->unk7C = 0.0f;
        var_fp->unk9C->unk8 = 0.0f;
        var_fp->unk88 = 0x3C;
        var_fp->unk90 = 0;
        var_fp->unk11C = 0;
        var_fp->unk120 = 0;
        var_fp->unk94 = 0U;
        if (var_fp->unk98 != 0) {
            func_80251424(var_fp);
        }
    } else if ((func_80243D2C(var_fp->unk10) <= 0) || (var_fp->unk10 == -1)) {
        if (D_802AC5D0 & 4) {
            var_fp->unk10 = func_80251708(sp118);
            if (var_fp->unk10 != -1) {
                var_fp->unk1C = func_802443F4(var_fp->unk10);
            }
            func_802515D8(var_fp);
            var_fp->unk4 = 4;
            var_fp->unk7C = 60.0f;
            func_802530A8(var_fp);
        } else {
            break;
        }
    } else if (!(D_802AC5D0 & 0x10) && !(var_fp->unk0 & 4)) {
        func_802515D8(var_fp);
        func_80255174(var_fp);
        switch ((u32) var_fp->unk14) {                          /* switch 1 */
        case 0:                                     /* switch 1 */
            if (D_800AEDF0[var_fp->unk10].unk24 == 3) {
                var_fp->unk0 &= ~3;
                var_fp->unk0 |= 0;
                var_fp->unk88 = -1;
                var_fp->unk7C = 0.0f;
                break;
            }
            if (!(var_fp->unk124 & 8) && (sp108->unk30 < 0x7D1)) {
                if (D_800AEDF0[var_fp->unkC].unk24 != 3) {
                    var_s4 = func_80243D2C(var_fp->unkC);
                    if (var_s4 < (sp108->unk10 == 0 ? 3 : 4)) {
                        func_80233C80((f32 *) &var_fp->unk20);
                        var_fp->unk124 = (s32) (var_fp->unk124 | 8);
                        sp108->unk2C = (s32) (sp108->unk2C + 1);
                    }
                }
            }
            func_80254F20(var_fp);
            if (func_80243D2C(var_fp->unkC) <= 0) {
loop_25:
                func_80239094();
                goto loop_25;
            }
            if ((var_fp->unk0 & 3) == 1) {
                if (func_80244BA4(var_fp->unkC, 0x8000) != 0) {
                    if (func_80234248(0x64) >= 0x33) {
                        func_80254C90(var_fp);
                    } else {
                        func_80252174(var_fp);
                    }
                } else if ((func_80254E20(var_fp, 2, 1) == 0) && (func_80244BA4(var_fp->unkC, 0x20) == 0) && (func_80244BA4(var_fp->unkC, 0x1000) == 0)) {
                    if (func_80251BDC((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C) != -1) {
                        temp_fv0 = func_80251994((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C);
                        sp12C = temp_fv0;
                        var_s2 = func_802519B4(temp_fv0);
                        if (func_80251B08(1, var_fp->unk38.i, var_s2) != NULL) {
                            var_fp->unk74 = sp12C;
                            func_80252048(var_fp);
                        } else {
                            goto block_38;
                        }
                    } else {
block_38:
                        sp12C = func_80251C48((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C);
                        var_s4 = func_80252330(var_fp->unk38.i, sp12C);
                        var_s4 = func_80251AC8(var_s4);
                        if (sp12C < (D_802ACFB0 - 300.0f)) {
#if VERSION_JP
                            if (var_s4 == 0) {
#else
                            if ((var_fp->unk1C->unk40->unk14 < 50.0f) && (var_s4 == 0)) {
#endif
                                func_80252048(var_fp);
                            } else {
                                goto block_46;
                            }
                        } else if ((sp12C < (D_802ACFB0 - 150.0f)) && (var_s4 == 0)) {
                            func_80255350(var_fp);
                        } else {
block_46:
                            var_fp->unk4 = 8;
                        }
                    }
                }
            }
            break;
        case 1:                                     /* switch 1 */
            if (D_800AEDF0[var_fp->unk10].unk24 == 3) {
                var_fp->unk0 &= ~3;
                var_fp->unk0 |= 0;
                var_fp->unk88 = -1;
                var_fp->unk7C = 0.0f;
            } else {
                func_80254F20(var_fp);
                if (func_80243D2C(var_fp->unkC) > 0) {
                    if (!((u32) var_fp->unk0 & 3)) {
                        if ((func_80243D2C(var_fp->unkC) <= 0) || (func_80245408(var_fp->unkC) != 0)) {
                            var_fp->unk0 &= ~3;
                            var_fp->unk0 |= 1;
                            var_fp->unk88 = 0;
                        } else {
                            func_802313DC(var_fp->unk18, 0x08000000);
                            func_80229E38(var_fp->unk18->unk40, 0x16, 0);
                            func_80229E38(var_fp->unk18->unk40, -1, 1);
                            var_fp->unk18->unk40->unk48->unk4->unk8 = (s32) (var_fp->unk18->unk40->unk48->unk4->unk8 | 0x20);
                            func_8023903C(7);
                            if ((func_80243D2C(var_fp->unkC) <= 0) || (func_80245408(var_fp->unkC) != 0)) {
                                var_fp->unk0 &= ~3;
                                var_fp->unk0 |= 1;
                                var_fp->unk88 = 0;
                            } else {
                                var_fp->unk18->unk68 = 8.0f;
                                var_fp->unk18->unk70 = 0.0f;
                                for (var_s3 = 0; var_s3 < 0x14; var_s3++) {
                                    if (func_802552B8(var_fp) != 0) {
                                        func_802551B4(var_fp);
                                        break;
                                    }
                                    func_80239094();
                                }
                                var_fp->unk18->unk68 = (f32) var_fp->unk18->unk6C;
                                sp134.unk0 = var_fp;
                                sp134.unk4 = (func_802519B4(var_fp->unk74) - 1) & 7;
                                func_80229E38(var_fp->unk18->unk40, 0x17, 0);
                                func_80229E38(var_fp->unk18->unk40, -1, 1);
                                if (func_80234248(0x12C) < 0x65) {
                                    if (func_80234248(0xC8) < 0x65) {
                                        func_8026C660(0x1B2);
                                    } else {
                                        func_8026C660(0x1B3);
                                    }
                                }
                                for (var_s3 = 0; var_s3 < 8; var_s3++) {
                                    if (func_802552B8(var_fp) != 0) {
                                        func_802551B4(var_fp);
                                        break;
                                    }
                                    func_80239094();
                                }
                                for (var_s3 = 0; var_s3 < 3; var_s3++) {
                                    if ((func_80243D2C(var_fp->unkC) <= 0) || (func_80245408(var_fp->unkC) != 0)) {
                                        func_802551B4(var_fp);
                                        break;
                                    }
                                    func_8025500C(0x218, var_fp->unk18);
                                    func_80238A10(func_8025D544, &sp134, 0, 0, 0x130);
                                    for (var_s2 = 0; var_s2 < 10; var_s2++) {
                                        if (func_802552B8(var_fp) != 0) {
                                            func_802551B4(var_fp);
                                            break;
                                        }
                                        func_80239094();
                                    }
                                    sp134.unk4 = (sp134.unk4 + 1) & 7;
                                }
                                for (var_s3 = 0; var_s3 < 10; var_s3++) {
                                    if (func_802552B8(var_fp) != 0) {
                                        func_802551B4(var_fp);
                                        break;
                                    }
                                    func_80239094();
                                }
                                if (func_802552B8(var_fp) != 0) {
                                    func_802551B4(var_fp);
                                } else {
                                    func_80229E38(var_fp->unk18->unk40, -1, 0);
                                    for (var_s3 = 0; var_s3 < 50; var_s3++) {
                                        if (func_802552B8(var_fp) != 0) {
                                            func_802551B4(var_fp);
                                            break;
                                        }
                                        func_80239094();
                                    }
                                    var_fp->unk18->unk70 = 1.6333334f;
                                    var_fp->unk18->unk6C = 16.333334f;
                                    var_fp->unk18->unk68 = 0.0f;
                                    var_fp->unk88 = 0;
                                    var_fp->unk0 &= ~3;
                                    var_fp->unk0 |= 1;
                                }
                            }
                        }
                    } else {
                        var_s0 = var_fp->unk18->unk40;
                        if ((FDIFF(var_s0->unk10, var_fp->unk1C->unk40->unk10) <= 100.0f) && (FDIFF(var_s0->unk18, var_fp->unk1C->unk40->unk18) <= 100.0f) && (func_80245408(var_fp->unkC) == 0)) {
                                temp_fv0 = (f32) ((s32) func_80251994((f32 *) &var_fp->unk2C, (f32 *) &var_fp->unk20) / 45) * 45.0f;
                                var_fp->unk18->unk40->unk20 = temp_fv0;
                                temp_v1 = var_fp->unk0;
                                var_fp->unk74 = temp_fv0;
                                if (temp_v1 & 0x100) {
                                    var_fp->unk4 = (s32) var_fp->unk8;
                                    var_fp->unk0 = temp_v1 & ~0x100;
                                }
                        } else {
block_101:
                            if (!(var_fp->unk0 & 0x100)) {
                                var_fp->unk90 = (s32) (var_fp->unk90 + 1);
                            }
                            spE4 = D_802A0FA0;
                            temp_v1 = var_fp->unk0;
                            if (!(temp_v1 & 0x100)) {
                                if (((s32) var_fp->unk90 % 300) == 0) {
                                    var_s3 = (var_fp->unk1C->unk40->unk10 > 2350.0f) ? 0 : 1;
                                    if (var_fp->unk1C->unk40->unk18 < 1550.0f) {
                                        var_s3 |= 2;
                                    }
                                    var_fp->unk0 = temp_v1 | 0x100;
                                    var_fp->unk68.x = spE4.p[var_s3].x;
                                    var_fp->unk68.z = spE4.p[var_s3].z;
                                    var_fp->unk8 = var_fp->unk4;
                                    var_fp->unk4 = 0;
                                } else {
                                    goto block_119;
                                }
                            } else {
                                var_s0 = var_fp->unk18->unk40;
                                if ((FDIFF(var_s0->unk10, var_fp->unk68.x) < 100.0f) && (FDIFF(var_s0->unk18, var_fp->unk68.z) < 100.0f)) {
                                        var_fp->unk4 = (s32) var_fp->unk8;
                                        var_fp->unk0 = temp_v1 & ~0x100;
                                }
block_119:
                                if ((var_fp->unk4 == 1) || (func_80254E20(var_fp, 1, 1) == 0)) {
                                    if ((func_80251C48((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C) < 150.0f) && (var_fp->unk4 != 5) && (func_80245408(var_fp->unkC) == 0) && (var_fp->unk94 == 0)) {
                                        func_80251E5C(var_fp);
                                        var_fp->unk94 = 0x1EU;
                                        temp_fv0 = func_80251994((f32 *) &var_fp->unk2C, (f32 *) &var_fp->unk20);
                                        var_fp->unk74 = temp_fv0;
                                        var_fp->unk18->unk40->unk20 = temp_fv0;
                                        var_fp->unk8 = var_fp->unk4;
                                        var_fp->unk4 = 5;
                                        var_fp->unk7C = 0.0f;
                                    } else {
                                        if (var_fp->unk94 != 0) {
                                            var_fp->unk94 = (u32) (var_fp->unk94 - 1);
                                        }
                                        if ((func_80234248(0x64) >= 0x60) && (var_fp->unk18->unk68 == 0) && (var_fp->unk18->unk6C == 0) && (func_80245408(var_fp->unkC) == 0) && (func_80251C48((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C) > 500.0f)) {
                                            temp_fv0 = (f32) (s32) (func_80251994((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C) / 45.0f) * 45.0f;
                                            var_fp->unk74 = temp_fv0;
                                            var_fp->unk18->unk40->unk20 = temp_fv0;
                                            var_fp->unk0 &= ~3;
                                            var_fp->unk7C = 0.0f;
                                            var_fp->unk0 |= 0;
                                            var_fp->unk88 = -1;
                                        } else {
                                            var_fp->unk4 = 0x24;
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
            break;
        case 2:                                     /* switch 1 */
            if (D_800AEDF0[var_fp->unk10].unk24 == 3) {
                var_fp->unk0 &= ~3;
                var_fp->unk0 |= 0;
                var_fp->unk88 = -1;
                var_fp->unk7C = 0.0f;
            } else {
                func_80254F20(var_fp);
                if (func_80243D2C(var_fp->unkC) <= 0) {
                    func_802452E8(0);
                    func_80251534(0);
                } else if (!(var_fp->unk0 & 3)) {
                    if (func_802552B8(var_fp) == 0) {
                        var_fp->unk18->unk68 = 20.0f;
                        var_fp->unk18->unk70 = 1.6333334f;
                        var_fp->unk18->unk6C = 16.333334f;
                        func_802313DC(var_fp->unk18, 0x08000000);
                        var_s4 = 0;
                        var_s3 = 0;
                        func_80229E38(var_fp->unk18->unk40, 0x18, 0);
                        func_80229E38(var_fp->unk18->unk40, -1, 1);
                        var_fp->unk18->unk40->unk48->unk4->unk8 = (s32) (var_fp->unk18->unk40->unk48->unk4->unk8 | 0x20);
loop_143:
                        if (func_802552B8(var_fp) == 0) {
                            func_80239094();
                            var_s3 += 1;
                            if (var_s3 != 0x14) {
                                goto loop_143;
                            }
                        }
loop_145:
                        if ((func_802552B8(var_fp) == 0) && (var_fp->unk18->unk68 != 0.0f)) {
                            func_80239094();
                            goto loop_145;
                        }
loop_148:
                        if (func_802552B8(var_fp) == 0) {
                            func_80239094();
                            var_s4 += 1;
                            if (var_s4 != 8) {
                                goto loop_148;
                            }
                        }
                        if (func_802552B8(var_fp) == 0) {
                            var_s3 = 0;
                            func_8024585C(1);
                            func_80245280(1);
                            func_8024585C(0);
                            func_8026C660(0x1B6);
                            func_8025500C(0x229, var_fp->unk18);
                            temp_s1 = func_80231274(0x32D, 0x03080200, 0x60, NULL);
                            func_80255040(temp_s1->unk40, var_fp->unk18->unk40);
                            temp_s1->unk40->unk36 = 0x80;
                            temp_s1->unk6C = 0.0f;
                            temp_s1->unk70 = 0.0f;
                            temp_s1->unk68 = 0.0f;
                            temp_s1->unk30 = 1;
                            temp_s1->unk38 = 0.0f;
                            temp_s1->unk34 = 40.0f;
                            func_80229C90((PORT_RET(s32, void *)) temp_s1->unk40, 0, 0, 0, -0x60, -0x400);
                            do {
                                if (func_80243D2C(var_fp->unkC) <= 0) {
                                    var_fp->unk0 &= ~3;
                                    var_fp->unk0 |= 1;
                                    var_fp->unk88 = 0;
                                    break;
                                }
                                temp_s1->unk40->unk28 = (f32) ((f64) temp_s1->unk40->unk28 + 0.3);
                                temp_s1->unk40->unk2C = (f32) ((f64) temp_s1->unk40->unk2C + 0.3);
                                temp_s1->unk40->unk30 = (f32) ((f64) temp_s1->unk40->unk30 + 0.3);
                                func_80232DB4(temp_s1);
                                if (func_80244BA4(var_fp->unk10, 0x1000) != 0) {
                                    temp_s1->unk8 = (s32) (temp_s1->unk8 & ~0x200);
                                }
                                if (!(var_fp->unk124 & 8) && (func_8022F550(temp_s1, 1) == var_fp->unk1C)) {
                                    func_80233C80((f32 *) &var_fp->unk2C);
                                    var_fp->unk124 = (s32) (var_fp->unk124 | 8);
                                    sp108->unk2C = (s32) (sp108->unk2C + 1);
                                }
                                func_80239094();
                                var_s3 += 1;
                            } while (var_s3 < 0x1E);
                            var_s3 = 0;
                            do {
                                if (!(var_fp->unk124 & 8) && (func_8022F550(temp_s1, 1) == var_fp->unk1C)) {
                                    func_80233C80((f32 *) &var_fp->unk2C);
                                    var_fp->unk124 = (s32) (var_fp->unk124 | 8);
                                    sp108->unk2C = (s32) (sp108->unk2C + 1);
                                }
                                func_80239094();
                                var_s3 += 1;
                            } while (var_s3 != 0xA);
                            func_8022FC90(temp_s1);
                            func_80239094();
                            func_8024585C(1);
                            func_802452E8(0);
                            func_8024585C(0);
                            var_fp->unk18->unk70 = 1.6333334f;
                            var_fp->unk88 = 0;
                            var_fp->unk0 &= ~3;
                            var_fp->unk0 |= 1;
                            var_fp->unk94 = 0U;
                            var_fp->unk90 = 0x14;
                        }
                    }
                } else {
                    switch ((u32) var_fp->unk94) {               /* switch 2 */
                    case 0:                         /* switch 2 */
                        if (--var_fp->unk90 == 0) {
                            var_fp->unk94 = (u32) (var_fp->unk94 + 1);
                        }
                        break;
                    case 1:                         /* switch 2 */
                        if (func_80244BA4(var_fp->unk10, 0x1000) != 0) {
                            var_fp->unk7C = 60.0f;
                            if (func_80251C48((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C) <= 300.0f) {
                                var_fp->unk0 |= 0x100;
                                var_fp->unk68.x = (f32) var_fp->unk2C.x;
                                var_fp->unk68.z = (f32) var_fp->unk2C.z;
                                var_fp->unk8 = var_fp->unk4;
                                var_fp->unk4 = 0;
                                var_fp->unk94 = (u32) (var_fp->unk94 + 1);
                            }
                        } else {
                            var_fp->unk94 = -1U;
                            var_fp->unk0 &= ~0x100;
                        }
                        break;
                    case 2:                         /* switch 2 */
                        if (func_80244BA4(var_fp->unk10, 0x1000) != 0) {
                            if (func_80251C48((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C) <= 100.0f) {
                                var_fp->unk80 = (f32) var_fp->unk74;
                                temp_fv0 = func_80251994((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C);
                                var_fp->unk74 = temp_fv0;
                                var_fp->unk18->unk40->unk20 = temp_fv0;
                                func_80254EC4(var_fp);
                                var_fp->unk0 &= ~0x100;
                                var_fp->unk94 = (u32) (var_fp->unk94 + 1);
                                var_fp->unk90 = 0x28;
                                var_fp->unk74 = (f32) var_fp->unk80;
                            }
                            var_fp->unk68.x = (f32) var_fp->unk2C.x;
                            var_fp->unk68.z = (f32) var_fp->unk2C.z;
                            break;
                        } else {
                            var_fp->unk94 = -1U;
                            var_fp->unk0 &= ~0x100;
                        }
                        break;
                    case 3:                         /* switch 2 */
                        if (--var_fp->unk90 == 0) {
                            var_fp->unk94 = (u32) (var_fp->unk94 + 1);
                        }
                        break;
                    case 4:                         /* switch 2 */
                        if (func_80244BA4(var_fp->unkC, 0x8000) != 0) {
                            var_fp->unk0 |= 0x100;
                            /* (temp_v0_41 also holds a point of D_802A0FC0 and a Rec926: one
                               register-family local, as the frame has it) */
                            temp_v0_41 = (UnkStructA_40 *) D_802A0FC0[func_80255224((f32 *) &var_fp->unk20, (f32 *) D_802A0FC0, 6)];
                            var_fp->unk68.x = (f32) ((f32 *) temp_v0_41)[0];
                            var_fp->unk68.z = (f32) ((f32 *) temp_v0_41)[2];
                            var_fp->unk94 = (u32) (var_fp->unk94 + 1);
                            var_fp->unk78 = (f32) var_fp->unk74;
                        } else {
                            var_fp->unk94 = -1U;
                        }
                        break;
                    case 5:                         /* switch 2 */
                        if (func_80244BA4(var_fp->unkC, 0x8000) != 0) {
                            var_s4 = func_80252330(var_fp->unk38.i, var_fp->unk74);
                            if ((var_s4 & 0x10) && !(var_s4 & 0xF)) {
                                func_80254EC4(var_fp);
                                var_fp->unk0 &= ~0x100;
                                var_fp->unk94 = -1U;
                            }
                        } else {
                            var_fp->unk0 &= ~0x100;
                            var_fp->unk94 = -1U;
                        }
                        break;
                    }
                    if (var_fp->unk94 == -1U) {
                        temp_v1 = var_fp->unk90;
                        if (temp_v1 != 0) {
                            var_fp->unk90 = (s32) (temp_v1 - 1);
                        }
                        if (!(var_fp->unk0 & 0x100) && (func_80254E20(var_fp, 1, 0x21) == 0)) {
                            temp_fv0 = func_80251C48((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C);
                            sp12C = temp_fv0;
                            if ((temp_fv0 > 250.0f) && (temp_fv0 <= 350.0f) && (func_80245408(var_fp->unkC) == 0) && (func_80234248(0x64) >= 0x47) && (var_fp->unk18->unk68 == 0) && (var_fp->unk18->unk6C == 0)) {
                                temp_fv0 = func_80251994((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C);
                                var_fp->unk74 = temp_fv0;
                                var_fp->unk18->unk40->unk20 = temp_fv0;
                                var_fp->unk0 &= ~3;
                                var_fp->unk7C = 0.0f;
                                var_fp->unk0 |= 0;
                                var_fp->unk88 = -1;
                            } else if (func_80252724(var_fp) != 0) {
                                var_fp->unk4 = 4;
                            } else {
                                var_fp->unk4 = 0x28;
                            }
                        }
                    }
                }
            }
            break;
        case 3:                                     /* switch 1 */
            if (D_800AEDF0[var_fp->unk10].unk24 == 3) {
                var_fp->unk0 &= ~3;
                var_fp->unk0 |= 0;
                var_fp->unk88 = -1;
                var_fp->unk7C = 0.0f;
            } else {
                func_80254F20(var_fp);
                if (func_80243D2C(var_fp->unkC) <= 0) {
                    func_80251534(0);
                } else if (func_80255098(var_fp) == 0) {
                    temp_v1 = var_fp->unk90;
                    if (temp_v1 != 0) {
                        var_fp->unk90 = (s32) (temp_v1 - 1);
                    }
                    if (!(var_fp->unk0 & 3)) {
#if !VERSION_JP
                        var_s5 = 0;
#endif
                        var_s4 = 0;
                        func_8025500C(0x237, var_fp->unk18);
                        var_s3 = func_802519B4(func_80251994((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C));
                        D_802ACFC8[0] = var_s3;
                        var_s0 = var_fp->unk18->unk40;
                        var_s2 = func_8028A81C(0x15, var_s0->unk10, var_s0->unk14 + 50.0f, var_s0->unk18, 0);
                        for (var_s4 = 0; var_s4 < 18; var_s4++) {
                            if (func_80255098(var_fp) != 0) {
                                func_802551B4(var_fp);
                                break;
                            }
                            func_80239094();
                        }
                        func_80229E38(var_fp->unk18->unk40, 0x19, 0);
                        func_80229E38(var_fp->unk18->unk40, -1, 1);
                        var_fp->unk18->unk40->unk48->unk4->unk8 |= 0x20;
                        for (var_s4 = 0; var_s4 < 12; var_s4++) {
                            if (func_80255098(var_fp) != 0) {
                                func_802551B4(var_fp);
                                break;
                            }
                            func_80239094();
                        }
                        func_8028A4E0(var_s2);
                        func_80254FA8(var_fp);
                        for (sp12C = func_80251C48((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C) * 2; sp12C > 50.0f; sp12C -= 25.0f) {
                            func_802515D8(var_fp);
                            if (func_80255098(var_fp) != 0) {
                                func_802551B4(var_fp);
                                break;
                            }
                            func_80291944(var_fp->unk18, D_802A0F7C[var_s3], 20.0f);
                            func_80230914(var_fp->unk18);
                            func_802909FC(var_fp->unk18, func_8025D504);
                            if ((func_8026E8B8() >= var_fp->unk18->unk40->unk14) ? 1 : 0) {
                                func_8024585C(1);
                                func_802452E8(0);
                                func_8024585C(0);
                                break;
                            }
                            var_s5 = func_8022F4AC(var_fp->unk18, 0x10, PORT_PTR(D_800AEDF0[var_fp->unkC].unk4C));
                            if (var_s5 != 0) {
                                func_80232BA0(&var_fp->unk18->unk58, var_fp->unk18);
                                break;
                            }
                            func_80239094();
                        }
                        if ((var_s5 != var_fp->unk1C) && (func_80255098(var_fp) != 0)) {
                            func_802551B4(var_fp);
                        } else {
                            if (var_s5 == var_fp->unk1C) {
                                func_8024585C(1);
                                func_802452E8(1);
                                func_8024585C(0);
                                func_80247C50(0);
                                func_802452E8(1);
                            }
                            for (var_s3 = 0xB; var_s3 > 0; var_s3--) {
                                if ((var_s5 != var_fp->unk1C) && (func_80255098(var_fp) != 0)) {
                                    func_802551B4(var_fp);
                                    break;
                                }
                                var_fp->unk18->unk40->unk48->unk4->unk4 = (f32) var_s3;
                                func_80239094();
                            }
                            if ((var_s5 != var_fp->unk1C) && (func_80255098(var_fp) != 0)) {
                                func_802551B4(var_fp);
                            } else {
                                if (var_s5 == var_fp->unk1C) {
                                    func_802452E8(1);
                                    func_8024585C(1);
                                    func_802452E8(1);
                                    func_8024585C(0);
                                    var_fp->unk1C->unk40->unk20 = W360(var_fp->unk18->unk40->unk20 + 180.0f);
                                    D_802ACFBC = 1;
                                    func_80237290();
                                    func_802346C8(var_fp->unk1C->unk40->unk10, var_fp->unk1C->unk40->unk14 + 50.0f, var_fp->unk1C->unk40->unk18);
                                    func_80234778(32768.0f, 20.0f, 800.0f);
                                    var_s3 = 0;
                                    sp12C = 0;
                                    do {
                                        (var_s0 = var_fp->unk18->unk40)->unk10 -= ((f32 (*)[2]) D_802A0F3C)[D_802ACFC8[0]][0];
                                        (var_s0 = var_fp->unk18->unk40)->unk18 -= D_802A0F3C[D_802ACFC8[0]][1];
                                        var_fp->unk18->unk40->unk14 = (f32) (func_80234434(sp12C) * 20.0f);
                                        sp12C += 6.0f;
                                        func_80239094();
                                        var_s3 += 1;
                                    } while (var_s3 != 0x1E);
                                    func_80229E38(var_fp->unk18->unk40, 0x1A, 0);
                                    func_80229E38(var_fp->unk18->unk40, -1, 1);
                                    func_80229E38(var_fp->unk1C->unk40, 0, 0);
                                    func_80229E38(var_fp->unk1C->unk40, -1, 1);
                                    var_fp->unk18->unk40->unk48->unk4->unk8 = (s32) (var_fp->unk18->unk40->unk48->unk4->unk8 | 0x20);
                                    func_8022979C((PORT_RET(s32, void *)) var_fp->unk1C->unk40, 4, 0xC);
                                    func_8022979C((PORT_RET(s32, void *)) var_fp->unk1C->unk40, 5, 0xD);
                                    func_8023903C(0xE);
                                    var_fp->unk1C->unk40->unk48->unk4->unk4 = (f32) (func_8025E63C() * (f64) (func_80229D3C(var_fp->unk1C->unk40, 0) - 0.01f));
                                    func_80238A10(func_8025D35C, (void *) var_fp->unk18, 0, 0, 0x130);
                                    func_8023903C(0xF);
                                    var_fp->unk1C->unk40->unk48->unk4->unk4 = (f32) (func_8025E63C() * (f64) (func_80229D3C(var_fp->unk1C->unk40, 0) - 0.01f));
                                    func_80238A10(func_8025D35C, (void *) var_fp->unk18, 0, 0, 0x130);
                                    func_8023903C(0x10);
                                    var_fp->unk1C->unk40->unk48->unk4->unk4 = (f32) (func_8025E63C() * (f64) (func_80229D3C(var_fp->unk1C->unk40, 0) - 0.01f));
                                    func_80238A10(func_8025D35C, (void *) var_fp->unk18, 0, 0, 0x130);
                                    func_8023903C(0xD);
                                    var_fp->unk1C->unk40->unk48->unk4->unk4 = (f32) (func_8025E63C() * (f64) (func_80229D3C(var_fp->unk1C->unk40, 0) - 0.01f));
                                    func_80238A10(func_8025D35C, (void *) var_fp->unk18, 0, 0, 0x130);
                                    func_8023903C(0x14);
                                    var_fp->unk1C->unk40->unk48->unk4->unk4 = (f32) (func_8025E63C() * (f64) (func_80229D3C(var_fp->unk1C->unk40, 0) - 0.01f));
                                    func_80238A10(func_8025D35C, (void *) var_fp->unk18, 0, 0, 0x130);
                                    func_8022979C((PORT_RET(s32, void *)) var_fp->unk1C->unk40, 4, 4);
                                    func_8022979C((PORT_RET(s32, void *)) var_fp->unk1C->unk40, 5, 5);
                                    D_802ACFBC = 0;
                                    func_802371C8();
                                    func_80229E38(var_fp->unk18->unk40, 0, 0);
                                    func_80229E38(var_fp->unk18->unk40, -1, 1);
                                    func_8024368C((PORT_RET(s32, void *)) func_8025D1AC);
                                    temp_s1 = func_80231274(-1, 0x03000020, 0x30, NULL);
                                    func_80255040(temp_s1->unk40, var_fp->unk1C->unk40);
                                    temp_s1->unk6C = 0.0f;
                                    temp_s1->unk70 = 0.0f;
                                    temp_s1->unk68 = 0.0f;
                                    temp_s1->unk30 = 1;
                                    temp_s1->unk34 = 50.0f;
                                    func_80232DB4(temp_s1);
                                    func_80245280(0);
                                    func_80239094();
                                    func_8022FC90(temp_s1);
                                    func_80239094();
                                    func_8024585C(1);
                                    func_802452E8(0);
                                    func_8024585C(0);
                                }
                                var_fp->unk0 &= ~3;
                                var_fp->unk0 |= 1;
                                var_fp->unk88 = 0;
                            }
                        }
                    } else if (func_80244BA4(var_fp->unkC, 0x20) == 0) {
                        if (func_80244BA4(var_fp->unkC, 0x1000) == 0) {
                            if (func_80254E20(var_fp, 2, 0x21) == 0) {
                                if (func_80251C48((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C) >= 400.0f) {
                                    if (func_80251BDC((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C) == -1) {
                                        var_s4 = func_80252658((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C);
                                        temp_v1 = var_s4 & 1;
                                        temp_fs3 = FDIFF(var_fp->unk20.x, var_fp->unk2C.x);
                                        temp_fs2 = FDIFF(var_fp->unk20.z, var_fp->unk2C.z);
                                        if (temp_fs2 < temp_fs3) {
                                            temp_v1 = var_s4 & 2;
                                            if (((temp_v1 != 0) && (var_fp->unk1C->unk40->unk20 == 180.0f)) || ((temp_v1 == 0) && (var_fp->unk1C->unk40->unk20 == 0.0f))) {
                                                if ((var_s4 & 1) != 0) {
                                                    var_fp->unk74 = 0.0f;
                                                } else {
                                                    var_fp->unk74 = 180.0f;
                                                }
                                                func_80252048(var_fp);
                                            } else {
                                                var_fp->unk74 = (temp_v1 != 0) ? 0.0f : 180.0f;
                                                goto block_t0;
                                            }
                                        } else if (((temp_v1 != 0) && (var_fp->unk1C->unk40->unk20 == 270.0f)) || ((temp_v1 == 0) && (var_fp->unk1C->unk40->unk20 == 90.0f))) {
                                            if ((var_s4 & 2) != 0) {
                                                var_fp->unk74 = 90.0f;
                                            } else {
                                                var_fp->unk74 = 270.0f;
                                            }
                                            func_80252048(var_fp);
                                        } else {
                                                var_fp->unk74 = (temp_v1 != 0) ? 90.0f : 270.0f;
block_t0:
                                                var_fp->unk7C = 60.0f;
                                        }
                                    } else {
                                        goto block_305;
                                    }
                                } else if ((func_80251C48((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C) < 150.0f) && (var_fp->unk4 != 5)) {
                                    func_80251E5C(var_fp);
                                    var_fp->unk74 = W360(var_fp->unk74 + 180.0f);
                                    var_fp->unk18->unk40->unk20 = (f32) var_fp->unk74;
                                    var_fp->unk8 = var_fp->unk4;
                                    var_fp->unk4 = 5;
                                    var_fp->unk7C = 0.0f;
                                } else {
block_305:
                                    if ((func_80251BDC((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C) != -1) && (var_fp->unk18->unk68 == 0.0f) && (var_fp->unk18->unk6C == 0.0f) && (func_80245408(var_fp->unkC) == 0) && (var_fp->unk90 == 0)) {
                                        if ((func_80234248(0x64) >= 0xB) && (temp_fv0 = func_80251994((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C), var_fp->unk74 = temp_fv0, (func_80251B08(2, var_fp->unk38.i, func_802519B4(temp_fv0)) == NULL))) {
                                            var_fp->unk18->unk40->unk20 = (f32) var_fp->unk74;
                                            var_fp->unk0 &= ~3;
                                            var_fp->unk7C = 0.0f;
                                            var_fp->unk0 |= 0;
                                            var_fp->unk88 = -1;
                                            var_fp->unk90 = 0xB4;
                                        } else {
                                            goto block_316;
                                        }
                                    } else if (func_80234248(0x32) == 2) {
                                        func_80252048(var_fp);
                                    } else {
block_316:
                                        var_fp->unk4 = 0x28;
                                    }
                                }
                            }
                        }
                    }
                }
            }
            break;
        case 4:                                     /* switch 1 */
            if (D_800AEDF0[var_fp->unk10].unk24 == 3) {
                var_fp->unk0 &= ~3;
                var_fp->unk0 |= 0;
                var_fp->unk88 = -1;
                var_fp->unk7C = 0.0f;
                break;
            }
            if ((D_800AEDF0[var_fp->unkC].unk14 == 1) || (D_802AC758 == 1)) {
                D_802AC5D0 |= 0x10;
                func_80247C50(0);
                func_80270770(0, 1);
                func_802313DC(func_802443F4(0), 0x40000);
                func_802268F4(0x20);
loop_322:
                func_80239094();
                goto loop_322;
            }
            func_80254F20(var_fp);
            if (func_80251974(var_fp->unk18, &sp12C) != NULL) {
                if (((var_fp->unk4) & 0xF) != 6) {
                    if (sp12C <= 490.0f) {
                        var_fp->unk8 = (var_fp->unk4);
                        var_fp->unk4 = 6;
                        var_fp->unk7C = 60.0f;
                    } else {
                        goto block_329;
                    }
                } else if (sp12C <= 490.0f) {
                    var_fp->unk7C = 60.0f;
                } else {
                    goto block_329;
                }
            } else {
block_329:
                if (func_80254E20(var_fp, 1, 0x21) == 0) {
                    var_fp->unk4 = 0x28;
                }
            }
            break;
        case 5:                                     /* switch 1 */
            if (D_800AEDF0[var_fp->unk10].unk24 == 3) {
                var_fp->unk0 &= ~3;
                var_fp->unk0 |= 0;
                var_fp->unk88 = -1;
                var_fp->unk7C = 0.0f;
                break;
            }
            if ((D_800AEDF0[var_fp->unkC].unk14 == 1) || (D_802AC758 == 1)) {
                D_802AC5D0 |= 0x10;
                func_80247C50(0);
                func_80270770(0, 1);
                func_802313DC(func_802443F4(0), 0x40000);
                func_802268F4(0x20);
loop_336:
                func_80239094();
                goto loop_336;
            }
            if (func_80244BA4(var_fp->unkC, 0x100) != 0) {
                var_fp->unk18->unk40->unk48->unk4->unk4 = 11.0f;
                var_fp->unk18->unk40->unk48->unk4->unk8 = (s32) (var_fp->unk18->unk40->unk48->unk4->unk8 | 0x40);
            }
            func_80254F20(var_fp);
            if (func_80255098(var_fp) == 0) {
                if (!(var_fp->unk0 & 3)) {
                    func_8025500C(0x247, var_fp->unk18);
                    var_s3 = 0;
                    var_s0 = var_fp->unk18->unk40;
                    var_s2 = func_8028A81C(0x15, var_s0->unk10, var_s0->unk14 + 50.0f, var_s0->unk18, 0);
loop_342:
                    if (func_80255098(var_fp) == 0) {
                        func_80239094();
                        var_s3 += 1;
                        if (var_s3 < 0x1E) {
                            goto loop_342;
                        }
                    }
                    func_8028A4E0(var_s2);
                    if (!(var_fp->unk0 & 1)) {
                        var_s3 = 0;
                        func_8024368C((PORT_RET(s32, void *)) func_8025D008);
                        temp_s1 = func_80231274(0x2CF, 0x03080020, 0x30, NULL);
                        func_80255064(temp_s1->unk40, var_fp->unk18->unk40, 0.0f, 80.0f, 0.0f);
                        temp_s1->unk40->unk2C = 0.0f;
                        temp_s1->unk40->unk1C = 90.0f;
                        temp_s1->unk40->unk20 = (f32) var_fp->unk18->unk40->unk20;
                        temp_s1->unk40->unk36 = 0x80;
                        temp_s1->unk6C = 0.0f;
                        temp_s1->unk70 = 0.0f;
                        temp_s1->unk68 = 0.0f;
                        temp_s1->unk30 = 2;
                        temp_s1->unk34 = 30.0f;
                        temp_s1->unk38 = 100.0f;
                        var_s2 = func_8025500C(0x249, var_fp->unk18);
loop_346:
                        if (func_80255098(var_fp) == 0) {
                            temp_s1->unk40->unk2C = (f32) (temp_s1->unk40->unk2C + 0.2857143f);
                            func_80232DB4(temp_s1);
                            func_80239094();
                            var_s3 += 1;
                            if (var_s3 != 0xAF) {
                                goto loop_346;
                            }
                        }
                        if (var_s3 < 0xAA) {
                            func_8026BE80(var_s2);
                        }
                        func_8022FC90(temp_s1);
                        var_fp->unk0 &= ~3;
                        var_fp->unk0 |= 1;
                        var_fp->unk88 = 0;
                    }
                } else if (func_80254E20(var_fp, 1, 0x21) == 0) {
                    var_s3 = func_80234248(0x64);
                    temp_fv0 = func_80251C48((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C);
                    sp12C = temp_fv0;
                    if (var_s3 >= 0x51) {
                        if ((temp_fv0 > 400.0f) && (temp_fv0 < 500.0f) && (func_80245408(var_fp->unkC) == 0)) {
                            temp_fv0 = func_80251994((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C);
                            var_fp->unk74 = temp_fv0;
                            var_fp->unk18->unk40->unk20 = temp_fv0;
                            var_fp->unk0 &= ~3;
                            var_fp->unk7C = 0.0f;
                            var_fp->unk0 |= 0;
                            var_fp->unk88 = -1;
                        } else {
                            goto block_358;
                        }
                    } else {
block_358:
                        var_fp->unk4 = 0x24;
                    }
                }
            }
            break;
        case 6:                                     /* switch 1 */
            if ((D_800AEDF0[var_fp->unk10].unk24 == 3) || (func_80243D2C(var_fp->unkC) <= 0)) {
                var_fp->unk0 &= ~3;
                var_fp->unk0 |= 0;
                var_fp->unk88 = -1;
                var_fp->unk7C = 0.0f;
            } else {
                func_80254F20(var_fp);
                if (func_8026E938(var_fp->unk18->unk40) == 20000.0f) {
                    func_802362B8(0x1F);
                    func_80251534(0);
                    if (D_800AEDF0[var_fp->unkC].unk24 != 3) {
                        do {
                            func_80239094();
                        } while (D_800AEDF0[var_fp->unkC].unk24 != 3);
                    }
                    func_802346C8(2350.0f, 100.0f, 1720.0f);
                    func_80234778(0.0f, 45.0f, 2000.0f);
                } else if ((func_80243D2C(var_fp->unkC) <= 0) || (D_800AEDF0[var_fp->unkC].unk24 == 3)) {
                    func_80251534(0);
                } else {
                    if ((var_fp->unk0 & 3) != 3) {
                        var_fp->unk7C = 60.0f;
                    }
                    if ((var_fp->unk4 == 0x21) && (func_80252724(var_fp) != 0)) {
                        var_fp->unk4 = 0x24;
                    } else if (func_80244BA4(var_fp->unkC, 0x8000) != 0) {
                        var_s4 = func_80252330(var_fp->unk38.i, var_fp->unk74);
                        if (((var_s4 & 0x10) && !(var_s4 & 0xF)) || (var_fp->unk18->unk40->unk18 >= 2050.0f)) {
                            var_fp->unk18->unk40->unk20 = 0.0f;
                            func_80254EC4(var_fp);
                            var_fp->unk0 &= ~0x100;
                        }
                    } else {
                        if (var_fp->unk94 == 0) {
                            var_fp->unk0 &= ~0x100;
                        } else {
                            var_fp->unk94 = (u32) (var_fp->unk94 - 1);
                        }
                        if (!(var_fp->unk0 & 3)) {
                            func_80229E38(var_fp->unk18->unk40, 0x1E, 0);
                            func_80229E38(var_fp->unk18->unk40, -1, 1);
                            var_fp->unk18->unk40->unk48->unk4->unk8 = (s32) (var_fp->unk18->unk40->unk48->unk4->unk8 | 0x20);
                            func_8023903C(0x14);
                            temp_s1 = func_80231274(0x32F, 0x03080400, 0x60, NULL);
                            var_s4 = func_802519B4(func_80251994((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C));
                            var_s3 = var_s4;
                            func_80255064(temp_s1->unk40, var_fp->unk18->unk40, D_802A0F3C[var_s4][0] * 80.0f, 80.0f, D_802A0F3C[var_s4][1] * 80.0f);
                            temp_s1->unk40->unk36 = 0x80;
                            temp_s1->unk34 = 50.0f;
                            temp_s1->unk38 = 200.0f;
                            temp_s1->unk6C = 0.0f;
                            temp_s1->unk70 = 0.0f;
                            temp_s1->unk68 = 0.0f;
                            temp_s1->unk30 = 2;
                            temp_s1->unk40->unk20 = (f32) ((f32) var_s3 * 45.0f);
                            func_8025500C(0x253, var_fp->unk18);
                            temp_fv0 = func_80251C48((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C) * 2;
                            sp12C = temp_fv0;
                            if (temp_fv0 > 50.0f) {
                                var_s0 = (UnkStructA_40 *) D_802A0F3C[var_s3];
                                do {
                                    temp_s1->unk40->unk10 += ((f32 *) var_s0)[0] * 30.0f;
                                    temp_s1->unk40->unk18 += ((f32 *) var_s0)[1] * 30.0f;
                                    func_80232DB4(temp_s1);
                                    func_80239094();
                                    sp12C -= 25.0f;
                                } while (sp12C > 50.0f);
                            }
                            func_8022FC90(temp_s1);
                            func_8023903C(2);
                            if ((func_80244BA4(var_fp->unkC, 0x1000) == 0) && (func_80244BA4(var_fp->unk10, 0x1000) != 0) && (func_8025E63C() < 0.25) && (func_80243D2C(var_fp->unkC) > 0)) {
                                func_8025500C(0x275, var_fp->unk18);
                                func_80231408(var_fp->unk18, 0x80000);
                                func_80254FA8(var_fp);
                                func_802313DC(var_fp->unk18, 0x11);
                                var_s3 = 0x1E;
                                var_fp->unk18->unk40->unk36 = 0xFF;
                                var_s0 = var_fp->unk18->unk40;
                                var_s0->unkC = (s32) (var_s0->unkC | 0x1000);
                                do {
                                    var_fp->unk18->unk40->unk36 = (s16) (s32) (((f32) var_s3 / 30.0f) * 255.0f);
                                    func_80239094();
                                    var_s3 -= 1;
                                } while (var_s3 != 0);
                                func_802313DC(var_fp->unk18, 0x01040000);
                                do {
                                    var_fp->unk18->unk40->unk10 = (f32) (((f64) var_fp->unk1C->unk40->unk10 + (func_8025E63C() * 160.0)) - 80.0);
                                    var_fp->unk18->unk40->unk18 = (f32) (((f64) var_fp->unk1C->unk40->unk18 + (func_8025E63C() * 160.0)) - 80.0);
                                    func_802515D8(var_fp);
                                } while ((func_8022F550(var_fp->unk18, 0x10) != NULL) || (func_80251AC8(func_8026D7D8(var_fp->unk38.i[0], var_fp->unk38.i[1], var_fp->unk38.i[2])) != 0));
                                func_8025500C(0x275, var_fp->unk18);
                                func_80231408(var_fp->unk18, 0x01000000);
                                func_80231408(var_fp->unk18, 0x11);
                                func_80255110(var_fp);
                                var_s3 = 0;
                                var_fp->unk18->unk40->unk36 = 0;
                                do {
                                    var_fp->unk18->unk40->unk36 = (s16) (s32) (((f32) var_s3 / 30.0f) * 255.0f);
                                    func_80239094();
                                    var_s3 += 1;
                                } while (var_s3 != 0x1E);
                                var_fp->unk18->unk40->unk36 = -1;
                                var_s0 = var_fp->unk18->unk40;
                                var_s0->unkC = (s32) (var_s0->unkC & ~0x1000);
                                func_802313DC(var_fp->unk18, 0x80000);
                                func_8024585C(1);
                                func_802452E8(0);
                                func_8024585C(0);
                                func_80255174(var_fp);
                                if (func_80251C48((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C) <= 100.0f) {
                                    if (func_80244BA4(var_fp->unk10, 0x1000) != 0) {
                                        var_fp->unk80 = (f32) var_fp->unk74;
                                        temp_fv0 = func_80251994((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C);
                                        var_fp->unk74 = temp_fv0;
                                        var_fp->unk18->unk40->unk20 = temp_fv0;
                                        func_80254EC4(var_fp);
                                        var_fp->unk0 |= 0x100;
                                        var_fp->unk68.x = 2350.0f;
                                        var_fp->unk68.z = 2100.0f;
                                        var_fp->unk78 = (f32) var_fp->unk74;
                                        var_fp->unk8 = var_fp->unk4;
                                        var_fp->unk4 = 0;
                                        var_fp->unk94 = 0x28U;
                                    } else {
                                        var_fp->unk0 &= ~0x100;
                                        goto block_401;
                                    }
                                } else {
                                    goto block_401;
                                }
                            } else {
block_401:
                                func_8024585C(1);
                                func_802452E8(0);
                                func_8024585C(0);
                                var_fp->unk0 &= ~3;
                                var_fp->unk0 |= 1;
                                var_fp->unk88 = 0;
                            }
                        } else {
                            temp_s1 = func_80252CB4(var_fp->unk18, &sp12C);
                            if (temp_s1 != NULL) {
                                if ((func_80245408(var_fp->unkC) == 0) && (func_80243D2C(var_fp->unkC) > 0)) {
                                    var_s0 = (UnkStructA_40 *) func_802703B4(temp_s1);
                                    if (var_s0 == 0) {
                                        var_s3 = 3;
                                    } else {
                                        var_s3 = ((s16) ((Ent88 *) var_s0)->unk66 /* (an Ent88: func_802703B4) */ >> 1) + 2;
                                    }
                                    if (sp12C <= ((f32) var_s3 * 100.0f)) {
#ifdef TARGET_PC
                                        /* the flags are read before the NULL test: with no
                                           Ent88 (func_802703B4's NULL) the N64 reads
                                           ZeroJump's page, mapped at 0 (port_null_word) */
                                        if (((var_s0 != NULL ? ((Ent88 *) var_s0)->unk10 : (s16) (port_null_word(0x10) >> 16)) & 0x100) || (func_80254DC8(&var_fp->unk20, 2, 300.0f) >= 3) || (var_s0 == 0)) {
#else
                                        if ((((Ent88 *) var_s0)->unk10 & 0x100) || (func_80254DC8(&var_fp->unk20, 2, 300.0f) >= 3) || (var_s0 == 0)) {
#endif
                                            func_8024585C(1);
                                            func_802452E8(1);
                                            func_8024585C(0);
                                            func_8025500C(0x275, var_fp->unk18);
                                            func_80231408(var_fp->unk18, 0x80000);
                                            func_802313DC(var_fp->unk18, 0x11);
                                            func_80254FA8(var_fp);
                                            var_s3 = 0x1E;
                                            var_fp->unk18->unk40->unk36 = 0xFF;
                                            var_s0 = var_fp->unk18->unk40;
                                            var_s0->unkC = (s32) (var_s0->unkC | 0x1000);
                                            do {
                                                var_fp->unk18->unk40->unk36 = (s16) (s32) (((f32) var_s3 / 30.0f) * 255.0f);
                                                func_80239094();
                                                var_s3 -= 1;
                                            } while (var_s3 != 0);
                                            func_802313DC(var_fp->unk18, 0x01040000);
                                            func_8023903C(0x78);
                                            do {
                                                var_fp->unk18->unk40->unk10 = (f32) ((func_8025E63C() * 1100.0) + 1800.0);
                                                var_fp->unk18->unk40->unk18 = (f32) ((func_8025E63C() * 1100.0) + 800.0);
                                            } while (func_8022F550(var_fp->unk18, 0x10) != NULL);
                                            func_8025500C(0x275, var_fp->unk18);
                                            func_80231408(var_fp->unk18, 0x01000000);
                                            func_80231408(var_fp->unk18, 0x11);
                                            func_80255110(var_fp);
                                            var_s3 = 0;
                                            var_fp->unk18->unk40->unk36 = 0;
                                            do {
                                                var_fp->unk18->unk40->unk36 = (s16) (s32) (((f32) var_s3 / 30.0f) * 255.0f);
                                                func_80239094();
                                                var_s3 += 1;
                                            } while (var_s3 != 0x1E);
                                            var_fp->unk18->unk40->unk36 = -1;
                                            var_s0 = var_fp->unk18->unk40;
                                            var_s0->unkC = (s32) (var_s0->unkC & ~0x1000);
                                            func_802313DC(var_fp->unk18, 0x80000);
                                            func_8024585C(1);
                                            func_802452E8(0);
                                            func_8024585C(0);
                                        } else {
                                            var_fp->unk8 = var_fp->unk4;
                                            var_fp->unk4 = 0x21;
                                        }
                                    } else {
                                        goto block_421;
                                    }
                                } else {
                                    goto block_421;
                                }
                            } else {
block_421:
                                if (func_80251C48((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C) >= 400.0f) {
                                    if (func_80251BDC((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C) == -1) {
                                        var_s4 = func_80252658((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C);
                                        temp_v1 = var_s4 & 1;
                                        temp_fs3 = FDIFF(var_fp->unk20.x, var_fp->unk2C.x);
                                        temp_fs2 = FDIFF(var_fp->unk20.z, var_fp->unk2C.z);
                                        if (temp_fs2 < temp_fs3) {
                                            temp_v1 = var_s4 & 2;
                                            if (((temp_v1 != 0) && (var_fp->unk1C->unk40->unk20 == 180.0f)) || ((temp_v1 == 0) && (var_fp->unk1C->unk40->unk20 == 0.0f))) {
                                                if ((var_s4 & 1) != 0) {
                                                    var_fp->unk74 = 0.0f;
                                                } else {
                                                    var_fp->unk74 = 180.0f;
                                                }
                                                func_80252048(var_fp);
                                            } else {
                                                var_fp->unk74 = (temp_v1 != 0) ? 0.0f : 180.0f;
                                                goto block_7c1;
                                            }
                                        } else if (((temp_v1 != 0) && (var_fp->unk1C->unk40->unk20 == 270.0f)) || ((temp_v1 == 0) && (var_fp->unk1C->unk40->unk20 == 90.0f))) {
                                            if ((var_s4 & 2) != 0) {
                                                var_fp->unk74 = 90.0f;
                                            } else {
                                                var_fp->unk74 = 270.0f;
                                            }
                                            func_80252048(var_fp);
                                        } else {
                                            var_fp->unk74 = (temp_v1 != 0) ? 90.0f : 270.0f;
block_7c1:
                                            var_fp->unk7C = 60.0f;
                                        }
                                    } else {
                                        goto block_458;
                                    }
                                } else if ((func_80251C48((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C) < 150.0f) && (func_80245408(var_fp->unkC) == 0) && (var_fp->unk4 != 5)) {
                                    func_80251E5C(var_fp);
                                    var_fp->unk8 = var_fp->unk4;
                                    var_fp->unk4 = 5;
                                    var_fp->unk7C = 0.0f;
                                } else {
block_458:
                                    var_s3 = func_80234248(0x64);
                                    temp_fv0 = func_80251C48((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C);
                                    sp12C = temp_fv0;
                                    if ((var_s3 >= 0x51) && (temp_fv0 > 400.0f) && (temp_fv0 < 500.0f) && (func_80245408(var_fp->unkC) == 0) && (var_fp->unk90 == 0) && (func_80243D2C(var_fp->unkC) > 0)) {
                                        temp_fv0 = func_80251994((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C);
                                        var_fp->unk74 = temp_fv0;
                                        var_fp->unk18->unk40->unk20 = temp_fv0;
                                        var_fp->unk0 &= ~3;
                                        var_fp->unk7C = 0.0f;
                                        var_fp->unk0 |= 0;
                                        var_fp->unk88 = -1;
                                        if (func_8025E63C() < 0.5) {
                                            var_fp->unk90 = 0xB4;
                                        } else {
                                            var_fp->unk90 = 0;
                                        }
                                    } else {
                                        temp_v1 = var_fp->unk90;
                                        if (temp_v1 != 0) {
                                            var_fp->unk90 = (s32) (temp_v1 - 1);
                                        }
                                        if (func_80254DC8((&var_fp->unk2C), 2, 200.0f) > 0) {
                                            var_fp->unk4 = 4;
                                        } else {
                                            var_s0 = var_fp->unk18->unk40;
                                            if ((FDIFF(var_s0->unk10, var_fp->unk1C->unk40->unk10) <= 50.0f) || (FDIFF(var_s0->unk18, var_fp->unk1C->unk40->unk18) <= 50.0f)) {
                                                if (func_80245408(var_fp->unkC) == 0) {
                                                    temp_fv0 = func_80251994((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C);
                                                    var_fp->unk18->unk40->unk20 = temp_fv0;
                                                    var_fp->unk74 = temp_fv0;
                                                }
                                            }
                                            var_fp->unk4 = 0x28;
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
            break;
        case 7:                                     /* switch 1 */
            if (D_800AEDF0[var_fp->unk10].unk24 == 3) {
                func_8024585C(1);
                func_802452E8(1);
                func_8024585C(0);
loop_484:
                func_80239094();
                goto loop_484;
            }
            func_80254F20(var_fp);
            if (!(var_fp->unk0 & 3) && (var_fp->unk18->unk40->unk14 >= 0.0f)) {
                if ((func_80245408(var_fp->unkC) != 0) || (D_800AEDF0[var_fp->unkC].unk24 == 3)) {
                    var_fp->unk0 &= ~3;
                    var_fp->unk0 |= 1;
                    var_fp->unk88 = 0;
                } else {
                    var_s3 = 0;
                    func_8024585C(1);
                    func_802452E8(1);
                    func_8024585C(0);
                    var_fp->unk18->unk68 = 0.0f;
                    var_fp->unk18->unk70 = 0.0f;
                    do {
                        var_s0 = var_fp->unk18->unk40;
                        var_s0->unk14 = (f32) (var_s0->unk14 + 10.0f);
                        func_80239094();
                        var_s3 += 1;
                    } while (var_s3 != 0x1E);
                    var_fp->unk18->unk68 = (f32) var_fp->unk18->unk6C;
                    func_8025500C(0x2E7, var_fp->unk18);
                    func_802313DC(var_fp->unk18, 0x08000000);
                    func_80229E38(var_fp->unk18->unk40, 0x16, 0);
                    func_80229E38(var_fp->unk18->unk40, -1, 1);
                    var_fp->unk18->unk40->unk48->unk4->unk8 = (s32) (var_fp->unk18->unk40->unk48->unk4->unk8 | 0x20);
                    if (!(var_fp->unk18->unk40->unk48->unk4->unk8 & 0x40)) {
                        do {
                            func_80239094();
                        } while (!(var_fp->unk18->unk40->unk48->unk4->unk8 & 0x40));
                    }
                    temp_fs3 = func_80234434(var_fp->unk74);
                    temp_fs2 = func_80234408(var_fp->unk74);
                    var_s2 = func_8025500C(0x2E9, var_fp->unk18);
                    var_s3 = 0;
                    do {
                        var_s0 = var_fp->unk18->unk40;
                        var_s0->unk10 = (f32) (var_s0->unk10 + (temp_fs3 * 22.5f));
                        var_s0 = var_fp->unk18->unk40;
                        var_s0->unk18 = (f32) (var_s0->unk18 + (temp_fs2 * 22.5f));
                        if (var_s3 < 0x64) {
                            var_s0 = var_fp->unk18->unk40;
                            func_8026C454(var_s2, var_s0->unk10, var_s0->unk14, var_s0->unk18);
                        }
                        func_80239094();
                        var_s3 += 1;
                    } while (var_s3 < 0x78);
                    if (temp_fs3 < 0.0f) {
                        sp10C[0] = 0.0f;
                    } else {
                        sp10C[0] = 4700.0f;
                    }
                    sp10C[1] = var_fp->unk18->unk40->unk14;
                    sp10C[2] = (f32) ((func_8025E63C() * 1100.0) + 500.0);
                    func_8022F808(var_fp->unk18, (f32 *) &var_fp->unk20);
                    temp_fv0 = func_80251994((f32 *) &var_fp->unk20, sp10C);
                    sp12C = temp_fv0;
                    var_fp->unk18->unk40->unk20 = temp_fv0;
                    var_fp->unk74 = (f32) var_fp->unk18->unk40->unk20;
                    temp_fs3 = func_80234434(sp12C);
                    temp_fs2 = func_80234408(sp12C);
                    sp12C = func_80251C48((f32 *) &var_fp->unk20, sp10C);
                    var_s3 = 0;
                    do {
                        var_s0 = var_fp->unk18->unk40;
                        var_s0->unk10 = (f32) (var_s0->unk10 + (temp_fs3 * (sp12C / 120.0f)));
                        var_s0 = var_fp->unk18->unk40;
                        var_s0->unk18 = (f32) (var_s0->unk18 + (temp_fs2 * (sp12C / 120.0f)));
                        func_80239094();
                        var_s3 += 1;
                    } while (var_s3 < 0x78);
                    var_s0 = var_fp->unk18->unk40;
                    if (var_s0->unk10 > 2350.0f) {
                        var_s0->unk20 = 270.0f;
                        var_fp->unk74 = (f32) var_fp->unk18->unk40->unk20;
                    } else {
                        var_s0->unk20 = 90.0f;
                        var_fp->unk74 = (f32) var_fp->unk18->unk40->unk20;
                    }
                    temp_s1 = func_80231274(0x2CF, 0x03080000, 0xD0, NULL);
                    temp_s1->unk40->unkC = (s32) (temp_s1->unk40->unkC | 0x1000);
                    func_80255040(temp_s1->unk40, var_fp->unk18->unk40);
                    temp_s1->unk40->unk1C = 120.0f;
                    temp_s1->unk40->unk20 = (f32) var_fp->unk74;
                    temp_s1->unk40->unk2C = 20.0f;
                    temp_s1->unk40->unk36 = 0x80;
                    temp_s1->unk6C = 0.0f;
                    temp_s1->unk70 = 0.0f;
                    temp_s1->unk68 = 0.0f;
                    var_s2 = func_8025500C(0x28E, var_fp->unk18);
                    var_s4 = (s32) func_8025500C(0x28F, var_fp->unk18);
                    var_s3 = 0;
                    do {
                        if (var_fp->unk74 == 90.0f) {
                            var_s0 = var_fp->unk18->unk40;
                            var_s0->unk10 = (f32) (var_s0->unk10 + 39.166668f);
                            temp_s1->unk40->unk10 += 39.166668f;
                        } else {
                            var_s0 = var_fp->unk18->unk40;
                            var_s0->unk10 = (f32) (var_s0->unk10 - 39.166668f);
                            temp_s1->unk40->unk10 -= 39.166668f;
                        }
                        if (!(var_s3 % 4)) {
                            func_80238A10(func_8025CEA0, (void *) var_fp, 0, 0, 0x130);
                        }
                        var_s0 = var_fp->unk18->unk40;
                        func_8026C454(var_s2, var_s0->unk10, var_s0->unk14, var_s0->unk18);
                        var_s0 = var_fp->unk18->unk40;
                        func_8026C454(var_s4, var_s0->unk10, var_s0->unk14, var_s0->unk18);
                        func_80239094();
                        var_s3 += 1;
                    } while (var_s3 < 0x78);
                    func_8022FC90(temp_s1);
                    sp10C[0] = (f32) ((func_8025E63C() * 1100.0) + 1800.0);
                    sp10C[1] = var_fp->unk18->unk40->unk14;
                    sp10C[2] = -200.0f;
                    func_8022F808(var_fp->unk18, (f32 *) &var_fp->unk20);
                    temp_fv0 = func_80251994((f32 *) &var_fp->unk20, sp10C);
                    sp12C = temp_fv0;
                    var_fp->unk18->unk40->unk20 = temp_fv0;
                    var_fp->unk74 = (f32) var_fp->unk18->unk40->unk20;
                    temp_fs3 = func_80234434(sp12C);
                    temp_fs2 = func_80234408(sp12C);
                    sp12C = func_80251C48((f32 *) &var_fp->unk20, sp10C);
                    var_s3 = 0;
                    do {
                        var_s0 = var_fp->unk18->unk40;
                        var_s0->unk10 = (f32) (var_s0->unk10 + (temp_fs3 * (sp12C / 120.0f)));
                        var_s0 = var_fp->unk18->unk40;
                        var_s0->unk18 = (f32) (var_s0->unk18 + (temp_fs2 * (sp12C / 120.0f)));
                        func_80239094();
                        var_s3 += 1;
                    } while (var_s3 < 0x78);
                    var_s3 = 0;
                    var_fp->unk18->unk40->unk20 = 0.0f;
                    var_fp->unk74 = (f32) var_fp->unk18->unk40->unk20;
                    do {
                        var_s0 = var_fp->unk18->unk40;
                        var_s0->unk18 = (f32) (var_s0->unk18 + 10.416667f);
                        if (var_s3 == 0x50) {
                            var_s2 = func_8025500C(0x2EA, var_fp->unk18);
                        }
                        if (var_s3 >= 0x51) {
                            var_s0 = var_fp->unk18->unk40;
                            func_8026C454(var_s2, var_s0->unk10, var_s0->unk14, var_s0->unk18);
                        }
                        func_80239094();
                        var_s3 += 1;
                    } while (var_s3 != 0x78);
                    func_8025500C(0x2E7, var_fp->unk18);
                    temp_fv0 = func_80229D3C(var_fp->unk18->unk40, 0) - 0.1f;
                    sp12C = temp_fv0;
                    if (temp_fv0 >= 1.0f) {
                        do {
                            var_fp->unk18->unk40->unk48->unk4->unk4 = sp12C;
                            func_80239094();
                            sp12C -= 1.0f;
                        } while (sp12C >= 1.0f);
                    }
                    var_fp->unk18->unk70 = 1.6333334f;
                    var_fp->unk88 = 0;
                    var_fp->unk0 &= ~3;
                    var_fp->unk0 |= 1;
                    func_8024585C(1);
                    func_802452E8(0);
                    func_8024585C(0);
                }
            } else if (func_80243D2C(var_fp->unk10) > 0) {
                if (((func_80232D18(var_fp->unk18, 0x40) != 0) && (D_802A0F9C == 0)) || (D_800AEDF0[var_fp->unkC].unk24 == 3) || (var_fp->unk18->unk40->unk14 < 0.0f)) {
                    if (var_fp->unk18->unk40->unk14 < 0.0f) {
                        func_8024585C(1);
                        func_802452E8(1);
                        func_8024585C(0);
                        D_800AEDF0[var_fp->unkC].unk24 = 3;
                        var_fp->unk18->unk70 = 0.0f;
                        var_fp->unk18->unk6C = 0.0f;
                    }
                    if (D_802A0F9C == 0) {
                        func_80238A10(func_8025CDAC, (void *) var_fp, 0, 0, 0x130);
                        func_802268F4(0x21);
                    }
                    if ((D_800AEDF0[var_fp->unkC].unk14 == -1) && (var_fp->unk18->unk40->unk14 >= 0.0f)) {
                        func_80247C50(var_fp->unkC);
                        func_802313DC(var_fp->unk18, 0x40000);
                        D_802ACFBC = 1;
                        func_80237290();
                        func_802362B8(0x10);
                        var_s0 = var_fp->unk18->unk40;
                        func_802346C8(var_s0->unk10, var_s0->unk14 + 50.0f, var_s0->unk18);
                        func_80245280(1);
                        func_8024585C(1);
                        func_802452E8(1);
                        func_8024585C(0);
                        func_80277484();
                        func_8023903C(0x1E);
                        func_8026C660(0x1C6);
                        func_8023903C(0x5A);
                        func_8026C660(0x1C8);
                        func_8023903C(0x1E);
                        func_802362D4(0x10);
                        func_802371C8();
                        D_802ACFBC = 0;
                        func_80245280(0);
                        func_8024585C(1);
                        func_802452E8(0);
                        func_8024585C(0);
                    } else if ((D_800AEDF0[var_fp->unkC].unk24 == 3) || (((sp108->unk10 == 0) ? 0 : -2) == (D_800AEDF0[var_fp->unkC].unk14 + 7)) || (var_fp->unk18->unk40->unk14 < 0.0f)) {
                        D_802AC5D0 |= 0x10;
                        func_80247C50(0);
                        func_80270770(0, 1);
                        func_802313DC(func_802443F4(0), 0x40000);
                        func_80247C50(var_fp->unkC);
                        func_802313DC(var_fp->unk18, 0x40000);
                        if (D_800AEDF0[var_fp->unk10].unk24 == 3) {
                            break;
                        }
                        func_802268F4(0x20);
                    } else {
                        if (((sp108->unk10 == 0) ? 0 : -2) == (D_800AEDF0[var_fp->unkC].unk14 + 6)) {
                            func_8026C660(0x1C8);
                        }
                        func_8023903C(0x3C);
                    }
                    D_800AEDF0[var_fp->unkC].unk14 -= 1;
                }
                    if (func_80254E20(var_fp, 1, 0x21) == 0) {
                        var_s3 = func_80234248(0x64);
                        temp_fv0 = func_80251C48((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C);
                        sp12C = temp_fv0;
                        if ((var_s3 >= 0x5B) && (temp_fv0 > 400.0f) && (temp_fv0 < 500.0f) && (var_fp->unk18->unk68 == 0.0f) && (var_fp->unk18->unk6C == 0.0f) && (func_80245408(var_fp->unkC) == 0)) {
                                temp_fv0 = func_80251994((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C);
                                var_fp->unk74 = temp_fv0;
                                var_fp->unk18->unk40->unk20 = temp_fv0;
                                var_fp->unk0 &= ~3;
                                var_fp->unk7C = 0.0f;
                                var_fp->unk0 |= 0;
                                var_fp->unk88 = -1;
                        } else {
                            var_fp->unk4 = 0x28;
                        }
                    }
            }
            break;
        case 8:                                     /* switch 1 */
            if (D_800AEDF0[var_fp->unk10].unk24 == 3) {
                func_8024585C(1);
                func_802452E8(1);
                func_8024585C(0);
loop_561:
                func_80239094();
                goto loop_561;
            }
            if ((D_800AEDF0[var_fp->unkC].unk24 == 3) && (D_800AEF94 > 0)) {
                func_8024585C(2);
                func_802452E8(1);
                func_8024585C(0);
                func_802452E8(1);
                func_8023E8AC();
loop_565:
                func_80239094();
                goto loop_565;
            }
            func_80254F20(var_fp);
            if (func_80255098(var_fp) == 0) {
                if (!(var_fp->unk0 & 3)) {
                    if (func_80245408(var_fp->unkC) == 0) {
                        var_s3 = 0;
                        func_8024585C(1);
                        func_802452E8(1);
                        func_8024585C(0);
                        sp12C = (f32) func_802519B4(func_80251994((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C)) * 45.0f;
                        var_fp->unk18->unk40->unk20 = sp12C;
                        var_fp->unk74 = (f32) var_fp->unk18->unk40->unk20;
                        func_8025500C(0x2AA, var_fp->unk18);
                        func_80229E38(var_fp->unk18->unk40, 0x17, 0);
                        func_80229E38(var_fp->unk18->unk40, -1, 1);
                        var_fp->unk18->unk40->unk48->unk4->unk8 = (s32) (var_fp->unk18->unk40->unk48->unk4->unk8 | 0x20);
                        if (!(var_fp->unk18->unk40->unk48->unk4->unk8 & 0x40)) {
                            do {
                                func_80239094();
                            } while (!(var_fp->unk18->unk40->unk48->unk4->unk8 & 0x40));
                        }
                        temp_s1 = func_80231274(0x2C7, 0x010C0000, 0xD0, NULL);
                        var_s0 = func_80231274(0x2C7, 0x010C0000, 0xD0, NULL);
                        var_fp->unk18->unk40->unk20 = sp12C;
                        var_fp->unk74 = (f32) var_fp->unk18->unk40->unk20;
                        func_80255064(temp_s1->unk40, var_fp->unk18->unk40, (func_80234434(W360(sp12C + 90.0f)) * 55.0f) + (func_80234434(W360(sp12C)) * 10.0f), 50.0f, (func_80234408(W360(sp12C + 90.0f)) * 55.0f) + (func_80234408(W360(sp12C)) * 10.0f));
                        temp_s1->unk40->unk30 = 1.0f;
                        temp_s1->unk40->unk28 = temp_s1->unk40->unk2C = temp_s1->unk40->unk30;
                        func_80255064(((UnkStructA *) var_s0)->unk40, var_fp->unk18->unk40, (func_80234434(W360(sp12C - 90.0f)) * 55.0f) + (func_80234434(W360(sp12C)) * 10.0f), 50.0f, (func_80234408(W360(sp12C - 90.0f)) * 55.0f) + (func_80234408(W360(sp12C)) * 10.0f));
                        ((UnkStructA *) var_s0)->unk40->unk30 = 1.0f;
                        ((UnkStructA *) var_s0)->unk40->unk28 = ((UnkStructA *) var_s0)->unk40->unk2C = ((UnkStructA *) var_s0)->unk40->unk30;
                        temp_s1->unk40->unk36 = 0xC8;
                        ((UnkStructA *) var_s0)->unk40->unk36 = 0xC8;
                        func_8025500C(0x2AC, var_fp->unk18);
                        do {
                            temp_s1->unk40->unk28 = temp_s1->unk40->unk2C = temp_s1->unk40->unk30 = ((UnkStructA *) var_s0)->unk40->unk28 = ((UnkStructA *) var_s0)->unk40->unk2C = ((UnkStructA *) var_s0)->unk40->unk30 = temp_s1->unk40->unk28 + 0.016666668f;
                            func_80239094();
                            var_s3 += 1;
                        } while (var_s3 < 0x3C);
                        func_8022FC90(temp_s1);
                        func_8022FC90(var_s0);
                        func_8025500C(0x2A8, var_fp->unk18);
                        var_s5 = func_80231274(0x2D5, 0x01080000, 0xD0, NULL);
                        var_s5->unk40->unk36 = 0x80;
                        temp_v0_41 = var_s5->unk40;
                        temp_v0_41->unkC = (s32) (temp_v0_41->unkC | 0x10000);
                        func_80255064(var_s5->unk40, var_fp->unk18->unk40, func_80234434(sp12C) * 40.0f, 40.0f, func_80234408(sp12C) * 40.0f);
                        var_s5->unk40->unk1C = W360(sp12C + 90.0f);
                        var_s5->unk40->unk24 = 90.0f;
                        var_s5->unk40->unk2C = 70.0f;
                        var_s5->unk40->unk30 = 3.0f;
                        temp_v0_41 = var_s5->unk40;
                        temp_v0_41->unk28 = (f32) temp_v0_41->unk30;
                        temp_s1 = func_80231274(-1, 0x01000040, 0x20, NULL);
                        func_80255040(temp_s1->unk40, var_s5->unk40);
                        temp_s1->unk40->unk20 = sp12C;
                        temp_s1->unk40->unk1C = 90.0f;
                        temp_s1->unk40->unk2C = 70.0f;
                        temp_s1->unk40->unk30 = 3.0f;
                        temp_s1->unk40->unk28 = (f32) temp_s1->unk40->unk30;
                        temp_s1->unk30 = 2;
                        var_s3 = 0;
                        temp_s1->unk34 = 60.0f;
                        temp_s1->unk38 = 200.0f;
                        do {
                            temp_v0_41 = var_s5->unk40;
                            temp_v0_41->unk20 = W360(temp_v0_41->unk20 + 10.0f);
                            func_80232DB4(temp_s1);
                            func_80239094();
                            var_s3 += 1;
                        } while (var_s3 < 0x78);
                        var_s3 = 0;
                        do {
                            temp_v0_41 = var_s5->unk40;
                            temp_v0_41->unk20 = W360(temp_v0_41->unk20 + 10.0f);
                            temp_v0_41 = var_s5->unk40;
                            temp_v0_41->unk28 = (f32) (temp_v0_41->unk28 - 0.025f);
                            temp_v0_41 = var_s5->unk40;
                            temp_v0_41->unk30 = (f32) (temp_v0_41->unk30 - 0.025f);
                            temp_s1->unk40->unk28 = (f32) (temp_s1->unk40->unk28 - 0.025f);
                            temp_s1->unk40->unk30 = (f32) (temp_s1->unk40->unk30 - 0.025f);
                            func_80232DB4(temp_s1);
                            func_80239094();
                            var_s3 += 1;
                        } while (var_s3 != 0x78);
                        func_8022FC90(var_s5);
                        func_8022FC90(temp_s1);
                        func_8025500C(0x2AA, var_fp->unk18);
                        temp_fv0 = func_80229D3C(var_fp->unk18->unk40, 0) - 0.1f;
                        sp12C = temp_fv0;
                        if (temp_fv0 >= 1.0f) {
                            do {
                                var_fp->unk18->unk40->unk48->unk4->unk4 = sp12C;
                                func_80239094();
                                sp12C -= 1.0f;
                            } while (sp12C >= 1.0f);
                        }
                        func_8023903C(2);
                        func_8024585C(1);
                        func_802452E8(0);
                        func_8024585C(0);
                        var_fp->unk0 &= ~3;
                        var_fp->unk0 |= 1;
                        var_fp->unk88 = 0;
                    } else {
                        goto block_650;
                    }
                } else {
block_650:
                    if (func_80254E20(var_fp, 1, 0x21) == 0) {
                        temp_fv0 = func_80251C48((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C);
                        sp12C = temp_fv0;
                        if ((temp_fv0 > 600.0f) && (func_80251BDC((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C) != -1) && (func_80245408(var_fp->unkC) == 0)) {
                            var_s3 = func_802519B4(func_80251994((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C));
                            temp_fv0 = (f32) var_s3 * 45.0f;
                            var_fp->unk74 = temp_fv0;
                            var_fp->unk18->unk40->unk20 = temp_fv0;
                            func_8024585C(1);
                            func_802452E8(1);
                            func_8024585C(0);
                            func_802313DC(var_fp->unk18, 0x08000000);
                            func_80229E38(var_fp->unk18->unk40, 0x16, 0);
                            func_80229E38(var_fp->unk18->unk40, -1, 1);
                            var_fp->unk18->unk40->unk48->unk4->unk8 = (s32) (var_fp->unk18->unk40->unk48->unk4->unk8 | 0x20);
                            if (!(var_fp->unk18->unk40->unk48->unk4->unk8 & 0x40)) {
                                do {
                                    func_80239094();
                                } while (!(var_fp->unk18->unk40->unk48->unk4->unk8 & 0x40));
                            }
                            func_802313DC(var_fp->unk18, 0x10);
                            var_s0 = var_fp->unk18->unk40;
                            temp_fs3 = var_s0->unk10;
                            temp_fs2 = var_s0->unk18;
                            func_8025500C(0x280, var_fp->unk18);
                            func_80254FA8(var_fp);
                            var_s2 = 0;
loop_658:
                            func_802515D8(var_fp);
                            if (func_80251AC8(func_80252330(var_fp->unk38.i, var_fp->unk74)) == 0) {
                                func_80291944(var_fp->unk18, D_802A0F7C[var_s3], 50.0f);
                                func_80230914(var_fp->unk18);
                                func_802909FC(var_fp->unk18, func_8025D504);
                                if ((var_s5 = func_8022F550(var_fp->unk18, 0x10)) != 0) {
                                    func_80232BA0(&var_fp->unk18->unk58, var_fp->unk18);
                                } else {
                                    if (!(var_s2 & 3)) {
                                        func_80238A10(func_8025CC5C, (void *) var_fp, 0, 0, 0x130);
                                    }
                                    var_s2 += 1;
                                    func_80239094();
                                    goto loop_658;
                                }
                            }
                            func_80231408(var_fp->unk18, 0x10);
                            temp_fv0 = func_80229D3C(var_fp->unk18->unk40, 0) - 0.1f;
                            sp12C = temp_fv0;
                            if (temp_fv0 >= 1.0f) {
                                do {
                                    var_fp->unk18->unk40->unk48->unk4->unk4 = sp12C;
                                    func_80239094();
                                    sp12C -= 1.0f;
                                } while (sp12C >= 1.0f);
                            }
                            var_fp->unk74 = var_fp->unk18->unk40->unk20 = W360(var_fp->unk74 + 180.0f);
                            func_80239094();
                            func_8024368C((PORT_RET(s32, void *)) func_8025D008);
                            temp_s1 = func_80231274(-1, 0x40, 0x20, NULL);
                            temp_fv0 = var_fp->unk18->unk40->unk14 + 80.0f;
                            temp_v0_41 = temp_s1->unk40;
                            temp_v0_41->unk14 = temp_fv0;
                            temp_v0_41->unk10 = temp_fs3;
                            temp_v0_41->unk18 = temp_fs2;
                            temp_s1->unk40->unk2C = (f32) (((f32) var_s2 * 50.0f) / 160.0f);
                            temp_s1->unk40->unk1C = 90.0f;
                            temp_s1->unk40->unk20 = W360(var_fp->unk18->unk40->unk20 + 180.0f);
                            temp_s1->unk6C = 0.0f;
                            temp_s1->unk70 = 0.0f;
                            temp_s1->unk68 = 0.0f;
                            temp_s1->unk30 = 2;
                            temp_s1->unk34 = 30.0f;
                            temp_s1->unk38 = 160.0f;
                            var_fp->unk18->unkC = (s32) (var_fp->unk18->unkC & ~0x40);
                            func_80232DB4(temp_s1);
                            func_80239094();
                            func_8022FC90(temp_s1);
                            var_fp->unk18->unkC = (s32) (var_fp->unk18->unkC | 0x40);
                            func_8024585C(1);
                            func_802452E8(0);
                            func_8024585C(0);
                            var_fp->unk0 &= ~3;
                            var_fp->unk7C = 0.0f;
                            var_fp->unk0 |= 0;
                            var_fp->unk88 = -1;
                        } else if ((func_80234248(0x64) >= 0x5B) && (sp12C > 400.0f) && (sp12C < 500.0f) && (var_fp->unk18->unk68 == 0.0f) && (var_fp->unk18->unk6C == 0.0f) && (func_80245408(var_fp->unkC) == 0) && (var_fp->unk90 == 0)) {
                            temp_fv0 = (f32) func_802519B4(func_80251994((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C)) * 45.0f;
                            var_fp->unk74 = temp_fv0;
                            var_fp->unk18->unk40->unk20 = temp_fv0;
                            var_fp->unk0 &= ~3;
                            var_fp->unk7C = 0.0f;
                            var_fp->unk0 |= 0;
                            var_fp->unk88 = -1;
                            var_fp->unk90 = 0xB4;
                        } else {
                            temp_v1 = var_fp->unk90;
                            if (temp_v1 != 0) {
                                var_fp->unk90 = (s32) (temp_v1 - 1);
                            }
                            var_fp->unk4 = 0x28;
                        }
                    }
                }
            }
            break;
        case 9:                                     /* switch 1 */
            func_80254F20(var_fp);
            if (func_80251974(var_fp->unk18, &sp12C) != NULL) {
                if (((var_fp->unk4) & 0xF) != 6) {
                    if (sp12C <= 490.0f) {
                        var_fp->unk8 = (var_fp->unk4);
                        var_fp->unk4 = 6;
                        var_fp->unk7C = 60.0f;
                    } else {
                        goto block_697;
                    }
                } else if (sp12C <= 490.0f) {
                    var_fp->unk7C = 60.0f;
                } else {
                    goto block_697;
                }
            } else {
block_697:
                if (*(u32 *) &var_fp->unk4 == 0x21) { /* (unk4 read unsigned: an s32 read here is merged with the others) */
                    if (func_80252724(var_fp) != 0) {
                        var_fp->unk4 = 0x24;
                    }
                }
                if (func_80254E20(var_fp, 2, 0x21) == 0) {
                    if (func_80251C48((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C) >= 300.0f) {
                        if (func_80251BDC((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C) == -1) {
                            var_s4 = func_80252658((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C);
                            temp_v1 = var_s4 & 1;
                            temp_fs3 = FDIFF(var_fp->unk20.x, var_fp->unk2C.x);
                            temp_fs2 = FDIFF(var_fp->unk20.z, var_fp->unk2C.z);
                            if (temp_fs2 < temp_fs3) {
                                temp_v1 = var_s4 & 2;
                                if (((temp_v1 != 0) && (var_fp->unk1C->unk40->unk20 == 180.0f)) || ((temp_v1 == 0) && (var_fp->unk1C->unk40->unk20 == 0.0f))) {
                                    if ((var_s4 & 1) != 0) {
                                        var_fp->unk74 = 0.0f;
                                    } else {
                                        var_fp->unk74 = 180.0f;
                                    }
                                    func_80252048(var_fp);
                                } else {
                                    var_fp->unk74 = (temp_v1 != 0) ? 0.0f : 180.0f;
                                    goto block_tb;
                                }
                            } else if (((temp_v1 != 0) && (var_fp->unk1C->unk40->unk20 == 270.0f)) || ((temp_v1 == 0) && (var_fp->unk1C->unk40->unk20 == 90.0f))) {
                                if ((var_s4 & 2) != 0) {
                                    var_fp->unk74 = 90.0f;
                                } else {
                                    var_fp->unk74 = 270.0f;
                                }
                                func_80252048(var_fp);
                            } else {
                                    var_fp->unk74 = (temp_v1 != 0) ? 90.0f : 270.0f;
block_tb:
                                    var_fp->unk7C = 60.0f;
                            }
                        } else {
                            goto block_740;
                        }
                    } else if ((func_80251C48((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C) < 150.0f) && (func_80245408(var_fp->unkC) == 0) && (var_fp->unk4 != 5)) {
                        func_80251E5C(var_fp);
                        var_fp->unk8 = var_fp->unk4;
                        var_fp->unk4 = 5;
                        var_fp->unk7C = 0.0f;
                    } else {
block_740:
                        var_fp->unk4 = 0x28;
                    }
                }
            }
            break;
        default:                                    /* switch 1 */
            if (var_fp->unk18->unk6C == 0.0f) {
                temp_fs4 = func_80251C48((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C);
                temp_fs1_3 = func_80251994((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C);
                if (func_80243EB4(var_fp->unkC, 0x2000) != 0) {
                    func_80252D14(var_fp);
                } else {
                    if ((var_fp->unk94 == 0) && (var_fp->unk90 != 0)) {
                        if (--var_fp->unk90 == 0) {
                            var_fp->unk4 = 0xF3;
                        }
                    } else if ((var_fp->unk94 == 0) && (var_fp->unk90 == 0) && (func_80252724(var_fp) != 0)) {
                        var_fp->unk4 = 4;
                        var_fp->unk7C = 60.0f;
                        var_fp->unk90 = 0x32;
                        var_fp->unk120 = 0;
                        for (var_s3 = 0; var_s3 < 5; var_s3++) {
                            var_fp->unkA4[var_s3].i[0] = (f32) var_s3;
                        }
                    } else {
                        if (D_800AEDF0[var_fp->unkC].unk68 & 0xAC) {
                            var_fp->unk8 = (s32) var_fp->unk4;
                            var_fp->unk4 = 3;
                            temp_fv0 = (f32) ((s32) temp_fs1_3 / 45) * 45.0f;
                            var_fp->unk18->unk40->unk20 = temp_fv0;
                            var_fp->unk74 = temp_fv0;
                            var_fp->unk7C = 60.0f;
                        } else if (func_80243EF0(var_fp->unkC) != 0) {
                            if (var_fp->unk18->unk44 != 0) {
                                if (func_80244BA4(D_800AEDF0[var_fp->unkC].unkA4, 0x1000) != 0) {
                                    func_80252D14(var_fp);
                                } else if ((sp148->unk14[var_fp->unkC] == 2) || (sp148->unk30 < 0x1E)) {
                                    temp_s1 = func_80254E00(var_fp->unk18, &sp12C);
                                    if ((temp_s1 != NULL) && (temp_s1->unk44 == 0)) {
                                        func_8022F808(temp_s1, sp10C);
                                        temp_fv0 = func_80251994((f32 *) &var_fp->unk20, sp10C);
                                        var_fp->unk74 = temp_fv0;
                                        temp_s1->unk40->unk20 = temp_fv0;
                                        var_fp->unk4 = (s32) var_fp->unk8;
                                        var_fp->unk7C = 60.0f;
                                    } else {
                                        goto block_768;
                                    }
                                } else {
                                    var_fp->unk4 = 4;
                                    break;
                                }
                            } else if ((func_80251BDC((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C) != -1) && (temp_fs4 < 150.0f)) {
                                temp_fv0 = (f32) ((s32) (temp_fs1_3 / 45.0f) * 0x2D);
                                var_fp->unk18->unk40->unk20 = temp_fv0;
                                var_fp->unk74 = temp_fv0;
                            } else {
                                var_fp->unk4 = 3;
                                goto block_768;
                            }
                        } else {
block_768:
                            temp_s1 = func_80251D10(var_fp->unk18, &sp12C);
                            if ((temp_s1 != NULL) && (temp_v0_41 = func_80251C88((PORT_IP(s32)) temp_s1), (temp_v0_41 != NULL)) && (sp12C < 400.0f)) {
                                sp10C[0] = ((Rec926 *) temp_v0_41)->unk1C;
                                sp10C[1] = ((Rec926 *) temp_v0_41)->unk20;
                                sp10C[2] = ((Rec926 *) temp_v0_41)->unk24;
                                var_fp->unk74 = func_80251994(sp10C, (f32 *) &var_fp->unk20);
                                var_fp->unk7C = 60.0f;
                                if (func_80252724(var_fp) != 0) {
                                    var_fp->unk74 = (f32) ((f32) func_80252BF8((s32) (var_fp->unk74 / 45.0f) ^ 4, var_fp->unk38.i) * 45.0f);
                                }
                            } else {
                                var_s4 = 0;
                                if ((sp148->unk0 == 1) && (func_80234248(0x3E8) < 0x1F4) && (temp_s1 = func_8022FA88(var_fp->unk18, 4, &sp12C), (temp_s1 != NULL)) && (var_s3 = 1 - sp148->unk90[var_fp->unkC], (((s32 *)D_802AC760)[var_s3] != 0)) && (temp_s1 == (UnkStructA *) *((void ***)D_802AC820)[var_s3]) && (sp12C < 800.0f)) {
                                    if ((sp12C < 500.0f) && (var_fp->unk4 != 5) && (var_fp->unk94 == 0)) {
                                        func_8022F808(temp_s1, (f32 *) &var_fp->unk2C);
                                        temp_fv0 = (f32) func_802519B4(func_80251994((f32 *) &var_fp->unk20, (f32 *) &var_fp->unk2C)) * 45.0f;
                                        var_fp->unk18->unk40->unk20 = temp_fv0;
                                        var_fp->unk74 = temp_fv0;
                                        if (func_80234248(0x64) < 0x32) {
                                            func_80251E5C(var_fp);
                                        } else {
                                            func_80252174(var_fp);
                                        }
                                        var_fp->unk8 = var_fp->unk4;
                                        var_fp->unk4 = 5;
                                        var_fp->unk7C = 60.0f;
                                    } else {
                                        func_8022F808(temp_s1, (f32 *) &var_fp->unk2C);
                                        var_s4 = 1;
                                        goto block_788;
                                    }
                                } else {
block_788:
                                    if ((var_fp->unk0 & 3) != 3) {
                                        var_fp->unk7C = 60.0f;
                                    }
                                    if ((func_8022FA88(var_fp->unk18, 1, &sp12C) != NULL) && (sp12C <= 70.0f) && (sp12C <= 70.0f) && (func_80252724(var_fp) != 0)) {
                                        var_fp->unk74 = W360(var_fp->unk74 + 180.0f);
                                        var_fp->unk4 = 4;
                                        break;
                                    }
                                    switch ((u32) var_fp->unk94) { /* switch 3 */
                                    case 1:         /* switch 3 */
                                        if (--var_fp->unk90 == 0) {
                                            var_fp->unk94 = (u32) (var_fp->unk94 + 1);
                                        }
                                        break;
                                    case 2:         /* switch 3 */
                                        if ((((sp148->unk0 == 0) && (func_80244BA4(var_fp->unk10, 0x1000) != 0)) || ((sp148->unk0 == 1) && (var_s4 != 0))) && (temp_fs4 <= 300.0f)) {
                                            var_fp->unk7C = 60.0f;
                                            var_fp->unk68.x = (f32) var_fp->unk2C.x;
                                            var_fp->unk68.z = (f32) var_fp->unk2C.z;
                                            var_fp->unk0 |= 0x100;
                                            var_fp->unk8 = var_fp->unk4;
                                            var_fp->unk4 = 0;
                                            var_fp->unk94 = (u32) (var_fp->unk94 + 1);
                                        } else {
                                            var_fp->unk94 = 0U;
                                            var_fp->unk0 &= ~0x100;
                                        }
                                        break;
                                    case 3:         /* switch 3 */
                                        if ((((sp148->unk0 == 0) && (func_80244BA4(var_fp->unk10, 0x1000) != 0)) || ((sp148->unk0 == 1) && (var_s4 != 0))) && (temp_fs4 <= 400.0f)) {
                                            if (temp_fs4 <= 100.0f) {
                                                var_fp->unk80 = var_fp->unk74;
                                                var_fp->unk74 = temp_fs1_3;
                                                var_fp->unk18->unk40->unk20 = temp_fs1_3;
                                                func_80254EC4(var_fp);
                                                var_fp->unk0 &= ~0x100;
                                                var_fp->unk94 = (u32) (var_fp->unk94 + 1);
                                                var_fp->unk90 = 0x28;
                                                var_fp->unk74 = (f32) var_fp->unk80;
                                            }
                                            var_fp->unk68.x = (f32) var_fp->unk2C.x;
                                            var_fp->unk68.z = (f32) var_fp->unk2C.z;
                                            break;
                                        } else {
                                            var_fp->unk94 = 0U;
                                            var_fp->unk0 &= ~0x100;
                                        }
                                        break;
                                    case 4:         /* switch 3 */
                                        if (--var_fp->unk90 == 0) {
                                            var_fp->unk94 = (u32) (var_fp->unk94 + 1);
                                        }
                                        break;
                                    case 5:         /* switch 3 */
                                        temp_s1 = func_80252CB4(var_fp->unk18, &sp12C);
                                        if ((func_80244BA4(var_fp->unkC, 0x8000) != 0) && (temp_s1 != NULL) && (sp12C < 800.0f)) {
                                            var_fp->unk0 |= 0x100;
                                            var_fp->unk68.x = (f32) temp_s1->unk40->unk10;
                                            var_fp->unk68.z = (f32) temp_s1->unk40->unk18;
                                            var_fp->unk94 = (u32) (var_fp->unk94 + 1);
                                            var_fp->unk78 = (f32) var_fp->unk74;
                                        } else {
                                            var_fp->unk94 = 0U;
                                        }
                                        break;
                                    case 6:         /* switch 3 */
                                        if (func_80244BA4(var_fp->unkC, 0x8000) != 0) {
                                            temp_s1 = func_80252CB4(var_fp->unk18, &sp12C);
                                            if ((temp_s1 != NULL) && (sp12C < 400.0f)) {
                                                func_8022F808(temp_s1, sp10C);
                                                var_fp->unk18->unk40->unk20 = func_80251994((f32 *) &var_fp->unk20, sp10C);
                                                func_80254EC4(var_fp);
                                                var_fp->unk0 &= ~0x100;
                                                var_fp->unk94 = 0U;
                                            }
                                        } else {
                                            var_fp->unk94 = 0U;
                                            var_fp->unk0 &= ~0x100;
                                        }
                                        break;
                                    }
                                    if (var_fp->unk94 != 0) {
                                        if (var_fp->unk0 & 0x100) {
                                            if (func_80252724(var_fp) != 0) {
                                                var_fp->unk80 = var_fp->unk74;
                                                var_fp->unk74 = temp_fs1_3;
                                                var_fp->unk18->unk40->unk20 = temp_fs1_3;
                                                func_80254EC4(var_fp);
                                                var_fp->unk0 &= ~0x100;
                                                var_fp->unk94 = 5U;
                                                var_fp->unk90 = 0x28;
                                                var_fp->unk74 = (f32) var_fp->unk80;
                                            }
                                        }
                                    } else {
                                        if ((sp148->unk14[var_fp->unkC] > 0) && (func_80234248(0x64) >= 0x33)) {
                                            if ((((sp148->unk0 == 0) && (func_80244BA4(var_fp->unk10, 0x1000) != 0)) || ((sp148->unk0 == 1) && (var_s4 != 0))) && (temp_fs4 <= 300.0f)) {
                                                var_fp->unk94 = 1U;
                                                var_fp->unk90 = 0x14;
                                            } else {
                                                var_fp->unk94 = 0U;
                                            }
                                        }
                                        if ((temp_fs4 < 120.0f) && (var_fp->unk4 != 5)) {
                                            var_fp->unk18->unk40->unk20 = temp_fs1_3;
                                            var_fp->unk74 = (f32) var_fp->unk18->unk40->unk20;
                                            func_80251E5C(var_fp);
                                            var_fp->unk8 = var_fp->unk4;
                                            var_fp->unk4 = 5;
                                        } else {
                                            if ((var_fp->unk4 == 5) && (func_80252724(var_fp) != 0)) {
                                                var_fp->unk4 = 4;
                                                break;
                                            }
                                            if ((var_fp->unk4 == 0xF3) && (func_80252724(var_fp) != 0)) {
                                                var_fp->unk10 = func_80251708(sp118);
                                                if (var_fp->unk10 != -1) {
                                                    var_fp->unk1C = func_802443F4(var_fp->unk10);
                                                }
                                            }
                                            if (var_fp->unk4 == var_fp->unk8) {
                                                var_fp->unk4 = 0xF3;
                                            }
                                            temp_s1 = func_80254E00(var_fp->unk18, &sp12C);
                                            if (var_fp->unk4 == 1) {
                                                if (func_80252724(var_fp) != 0) {
                                                    if (temp_s1 != NULL) {
                                                        if (sp12C < 110.0f) {
                                                            func_8022F808(temp_s1, sp10C);
                                                            temp_fv0 = func_80251994((f32 *) &var_fp->unk20, sp10C);
                                                            var_fp->unk74 = temp_fv0;
                                                            temp_s1->unk40->unk20 = temp_fv0;
                                                            var_fp->unk4 = (s32) var_fp->unk8;
                                                            var_fp->unk7C = 60.0f;
                                                        } else {
                                                            goto block_873;
                                                        }
                                                    } else {
                                                        goto block_872;
                                                    }
                                                } else {
                                                    goto block_873;
                                                }
                                            } else {
block_872:
block_873:
                                                if (func_80254E20(var_fp, 3, 1) == 0) {
                                                    if ((var_fp->unk4 == 1) && (func_80254DC8(&var_fp->unk20, 2, 300.0f) >= 3)) {
                                                        var_s3 = 0xA;
                                                        var_s2 = 0;
                                                        do {
                                                            sp10C[1] = 0.0f;
                                                            sp10C[0] = ((f32 *)D_802A1008)[var_s2 * 3];
                                                            sp10C[2] = ((f32 *)D_802A1008)[var_s2 * 3 + 2];
                                                            var_s4 = func_80254DC8(sp10C, 2, 300.0f);
                                                            if (var_s4 < var_s3) {
                                                                var_s3 = var_s4;
                                                                sp150 = var_s2;
                                                            }
                                                            var_s2 += 1;
                                                        } while (var_s2 != 4);
                                                        var_fp->unk74 = func_80251994((f32 *) &var_fp->unk20, D_802A1008[sp150]);
                                                    }
                                                    if ((sp148->unk0 == 0) && (sp148->unkA0 == 8)) {
                                                        temp_s1 = func_80231274(-1, 0, 0xD0, NULL);
                                                        temp_s1->unk40->unk10 = 2400.0f;
                                                        temp_s1->unk40->unk14 = 0.0f;
                                                        temp_s1->unk40->unk18 = 1600.0f;
                                                        func_8027F858((PORT_IP(s32)) temp_s1, 5);
                                                        if ((FDIFF(temp_s1->unk40->unk10, 2400.0f) >= 6.0f) || (FDIFF(temp_s1->unk40->unk18, 1600.0f) >= 6.0f)) {
                                                            if (temp_s1->unk40->unk10 != 2400.0f) {
                                                                if (temp_s1->unk40->unk10 > 2400.0f) {
                                                                    var_s3 = 6;
                                                                } else {
                                                                    var_s3 = 2;
                                                                }
                                                            } else {
                                                                var_s3 = 0;
                                                            }
                                                            if (temp_s1->unk40->unk18 != 1600.0f) {
                                                                if (temp_s1->unk40->unk18 > 1600.0f) {
                                                                    if (var_s3 == 0) {
                                                                        var_s3 = 4;
                                                                    } else {
                                                                        if (var_s3 == 2) {
                                                                            var_s3 += 1;
                                                                        } else {
                                                                            var_s3 -= 1;
                                                                        }
                                                                    }
                                                                } else if (var_s3 == 0) {
                                                                    var_s3 = 0;
                                                                } else if (var_s3 == 2) {
                                                                    var_s3 -= 1;
                                                                } else {
                                                                    var_s3 += 1;
                                                                }
                                                                }
                                                            temp_fv0 = var_s3 * 45;
                                                            var_fp->unk18->unk40->unk20 = temp_fv0;
                                                            var_fp->unk74 = temp_fv0;
                                                        }
                                                        func_8022FC90(temp_s1);
                                                        if ((sp148->unk38 != 0) && (sp148->unk2C <= 0)) {
                                                            var_s0 = var_fp->unk18->unk40;
                                                            if (var_s0->unk10 > 2700.0f) {
                                                                var_s0->unk20 = 270.0f;
                                                                var_fp->unk74 = (f32) var_fp->unk18->unk40->unk20;
                                                            } else if (var_s0->unk10 < 1900.0f) {
                                                                var_s0->unk20 = 90.0f;
                                                                var_fp->unk74 = (f32) var_fp->unk18->unk40->unk20;
                                                            }
                                                        }
                                                    }
                                                    if ((sp148->unk14[var_fp->unkC] > 0) && (func_8025E63C() > 0.949999988079071) && (func_80244BA4(var_fp->unkC, 0x8000) != 0) && (func_802703B4(PORT_PTR(D_800AEDF0[var_fp->unkC].unk2C)) != 0)) {
                                                        func_80254C90(var_fp);
                                                    }
                                                    if (var_fp->unk4 == 0) {
                                                        var_fp->unk4 = 4;
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
            break;
        }
        func_802530A8(var_fp);
    }
    func_80239094();
    }
    func_8024585C(var_fp->unkC);
    func_802452E8(1);
    func_8024585C(0);
    var_fp->unk0 &= ~3;
    var_fp->unk7C = 0.0f;
    var_fp->unk0 |= 0;
    var_fp->unk88 = -1;
    var_fp->unk9C->unk8 = 0.0f;
    var_fp->unk9C->unk0 = (f32) var_fp->unk74;
    func_80239430();
    if (0) {  /* fake: emission order. Fakes p9: without the list (the first line kept) all but three things come out in place: 80254FA0 (an empty global, emitted here only if this task calls it: a call after func_80254FA8's and before func_80254F20's last does), 80254E00/80254E20 swapped (E20's last call at the end of case 0xF3 follows E00's), and 80252380 inlined into 802523E0 (not kept out by a ret local, else, separate tests or an unused static); a short list at the end reorders the rest */
        /* fake: five nested calls = 16 bytes of front-end int temporaries after the W360 statements, putting the W360 ?: temps on the original's slots (sp 0xA0/0xAC/0xC4) */
        func_80229C90(PORT_PTR(func_8023AA60(0)), func_8023AA60(0), func_8023AA60(0), func_8023AA60(0), func_8023AA60(0), 0);
        func_80255350(0);
        func_802552B8(0);
        func_80255224(0, 0, 0);
        func_802551B4(0);
        func_80255174(0);
        func_80255110(0);
        func_80255098(0);
        func_80255064(0, 0, 0, 0, 0);
        func_80255040(0, 0);
        func_8025500C(0, 0);
        func_80254FA8(0);
        func_80254FA0();
        func_80254F20(0);
        func_80254EC4(0);
        func_80254E20(0, 0, 0);
        func_80254E00(0, 0);
        func_80254DC8(0, 0, 0);
        func_80254C90(0);
        func_802530A8(0);
        func_80252EA4(0);
        func_80252D14(0);
        func_80252CD4(0, 0);
        func_80252CB4(0, 0);
        func_80252BF8(0, 0);
        func_80252AF8(0, 0, 0);
        func_802529A4(0, 0, 0, 0);
        func_80252918(0, 0, 0);
        func_80252724(0);
        func_802526A0(0, 0);
        func_80252658(0, 0);
        func_80252598(0, 0);
        func_80252490(0);
        func_802523E0(0);
        func_80252380(0, 0);
        func_80252330(0, 0);
        func_80252174(0);
        func_80252048(0);
        func_80251EE0(0);
        func_80251E5C(0);
        func_80251D30(0, 0, 0, 0);
        func_80251D10(0, 0);
        func_80251C88(0);
        func_80251C48(0, 0);
        func_80251BDC(0, 0);
        func_80251B08(0, 0, 0);
        func_80251AC8(0);
        func_80251A24(0, 0, 0);
        func_802519B4(0);
        func_80251994(0, 0);
        func_80251974(0, 0);
    }
}

static void func_80255350(UnkStruct_800BCFE8 *arg0) {
    if (func_80251D30(arg0, 0, 1, 1) == 0) {
        arg0->unk98->b[0].n = 1;
        arg0->unk98->b[0].v = 0x4000;
        arg0->unk98->c[0].n = 1;
        arg0->unk98->c[0].v = 0x8000;
    }
}

static s32 func_802552B8(UnkStruct_800BCFE8 *arg0) {
    if ((func_80243D2C(arg0->unkC) <= 0) || ((func_80245408(arg0->unkC) & ~0x200) != 0)) {
        arg0->unk18->unk70 = 1.6333334f;
        arg0->unk18->unk6C = 16.333334f;
        arg0->unk18->unk68 = 0.0f;
        arg0->unk88 = 0;
        arg0->unk0 &= ~3;
        arg0->unk0 |= 1;
        return 1;
    }
    return 0;
}

static void func_802551B4(UnkStruct_800BCFE8 *arg0) {
    UnkStruct_802AC610 *temp_s1;

    temp_s1 = func_8023A840();
    if (!(arg0->unk124 & 8) && (func_80244BA4(arg0->unkC, 0x1000) != 0)) {
        func_80233C80((f32 *) &arg0->unk20);
        arg0->unk124 = (s32) (arg0->unk124 | 8);
        temp_s1->unk2C = (s32) (temp_s1->unk2C + 1);
    }
}

static void func_80255174(UnkStruct_800BCFE8 *arg0) {
    func_80250338(arg0->unk10, &arg0->unk2C);
    func_8026DCAC(arg0->unk2C.x, arg0->unk2C.y, arg0->unk2C.z, &arg0->unk50, 2);
}

static void func_80255110(UnkStruct_800BCFE8 *arg0) {
    UnkStructA *temp_v0;
    UnkStructA *temp_v0_2;

    if (func_8023A840()->unk10 == 0) {
        temp_v0 = arg0->unk18;
        temp_v0->unk8 = (s32) (temp_v0->unk8 | 0x1000);
        return;
    }
    temp_v0_2 = arg0->unk18;
    temp_v0_2->unk8 = (s32) (temp_v0_2->unk8 | 0x800);
}

static s32 func_80255098(UnkStruct_800BCFE8 *arg0) {
    if ((func_80243D2C(arg0->unkC) <= 0) || ((func_80245408(arg0->unkC) & ~0x200) != 0)) {
        if ((arg0->unk0 & 3) != 3) {
            arg0->unk0 &= ~3;
            arg0->unk0 |= 1;
            arg0->unk88 = 0;
        }
        return 1;
    }
    return 0;
}

static void func_80255064(UnkStructA_40 *arg0, UnkStructA_40 *arg1, f32 arg2, f32 arg3, f32 arg4) {
    arg0->unk10 = arg1->unk10 + arg2;
    arg0->unk14 = arg1->unk14 + arg3;
    arg0->unk18 = arg1->unk18 + arg4;
}

static void func_80255040(UnkStructA_40 *arg0, UnkStructA_40 *arg1) {
    arg0->unk10 = (f32) arg1->unk10;
    arg0->unk14 = (f32) arg1->unk14;
    arg0->unk18 = (f32) arg1->unk18;
}

static s32 func_8025500C(s32 arg0, UnkStructA *arg1) {
    UnkStructA_40 *m = arg1->unk40;

    return func_8026C51C(arg0, m->unk10, m->unk14, m->unk18);
}

static void func_80254FA8(UnkStruct_800BCFE8 *arg0) {
    UnkStructA *temp_v0;
    UnkStructA *temp_v0_2;

    if (func_8023A840()->unk10 == 0) {
        temp_v0 = arg0->unk18;
        temp_v0->unk8 = (s32) (temp_v0->unk8 & ~0x1000);
        return;
    }
    temp_v0_2 = arg0->unk18;
    temp_v0_2->unk8 = (s32) (temp_v0_2->unk8 & ~0x800);
}

static void func_80254F20(UnkStruct_800BCFE8 *arg0) {
    s32 var_s0;
    UnkStructA *temp_v0;

    var_s0 = (func_8023A840()->unk10 == 0) ? 0x1000 : 0x800;
    if (func_80244BA4(arg0->unkC, 0x1000) != 0) {
        temp_v0 = arg0->unk18;
        temp_v0->unk8 = (s32) (temp_v0->unk8 & ~var_s0);
    } else {
        temp_v0 = arg0->unk18;
        temp_v0->unk8 = (s32) (temp_v0->unk8 | var_s0);
    }
}

static void func_80254EC4(UnkStruct_800BCFE8 *arg0) {
    if (func_80251D30(arg0, 0, 0, 1) == 0) {
        arg0->unk98->c[0].n = 1;
        arg0->unk98->c[0].v = 0x4000;
    }
}

static s32 func_80254E20(UnkStruct_800BCFE8 *arg0, s32 arg2, s32 arg1) {
    s32 t1;
    PORT_IP(s32) t2;
    f32 sp24;
    s32 n;
    UnkStructA *temp_v0;

    if (arg1 != arg0->unk4) {
        t1 = func_80244BA4(arg0->unkC, 0x8000);
        if (t1 == 0) {
            temp_v0 = func_8022FA88(arg0->unk18, 2, &sp24);
            if (temp_v0 != NULL) {
                t2 = PORT_INT(func_802703B4((PORT_RET(s32, void *)) temp_v0));
                n = ((s16) ((Ent88 *) t2)->unk66 >> 1) + arg2;
                if (sp24 <= n * 100.0f) {
                    arg0->unk8 = arg0->unk4;
                    arg0->unk4 = arg1;
                    return 1;
                }
            }
        }
    }
    return 0;
}

static void *func_80254E00(UnkStructA *arg0, f32 *arg1) {
    return func_8022FA88(arg0, 2, arg1);
}

static PORT_IP(s32) func_80254DC8(void *arg0, s32 arg1, f32 arg2) {
    f32 size[3];
    u8 buf[PORT_HOST(0x28, 10 * sizeof(void *))]; /* ten object pointers */

    size[2] = arg2;
    size[1] = arg2;
    size[0] = arg2;
    return func_8022F698(arg1, (f32 *) arg0, size, (UnkStructA **) buf, 10);
}

static void func_80254C90(UnkStruct_800BCFE8 *arg0) {
    s32 i;

    if (func_80251D30(arg0, 0, 0, 0x11) == 0) {
        for (i = 0; i < 16; i++) {
            arg0->unk98->c[i].n = 1;
            arg0->unk98->c[i].v = 0x8000;
        }
        arg0->unk98->c[i].n = 1;
        arg0->unk98->c[i].v = 0x4000;
    }
}

static void func_802530A8(UnkStruct_800BCFE8 *arg0) {
    s32 i;
    s32 dir;
    PORT_IP(s32) v;
    s32 range;
    s32 tile;
    s32 side;
    f32 dist;
    f32 angle;
    f32 limit;
    f32 dx;
    f32 pos[3];
    f32 dz;
    UnkStructA *target;
    void *entry;
    s32 grid[3];
    s32 dirX;
    s32 dirZ;
    s32 tile2;
    f32 wrap;

    switch (arg0->unk0 & 3) {
    case 3:
        if (func_80252EA4(arg0) != 0) {
            func_80251424(arg0);
            arg0->unk0 = ((arg0->unk0 | 1));
        }
        return;
    case 0:
        if (arg0->unk88 != -1) {
            if (--arg0->unk88 == 0) {
                arg0->unk0 &= ~3;
                arg0->unk0 |= 1;
            }
        }
        break;
    default:
        arg0->unk9C->unkC = 0;
        arg0->unk9C->unkE = 0;
        if (func_80244BA4(arg0->unkC, 0x1000) != 0) {
            if (arg0->unk98 != 0) {
                func_80251424(arg0);
            }
            func_80252D14(arg0);
            break;
        }
        tile = func_80252330(arg0->unk38.i, arg0->unk74);
        tile2 = func_80252330(arg0->unk38.i, arg0->unk80);
        if (arg0->unk0 & 0x100) {
            dist = arg0->unk74;
            i = func_80252658((f32 *) &arg0->unk20, (f32 *) &arg0->unk68);
            if (arg0->unk20.x < arg0->unk68.x) {
                wrap = -(arg0->unk20.x - arg0->unk68.x);
            } else {
                wrap = arg0->unk20.x - arg0->unk68.x;
            }
            if (wrap > 50.0f) {
                if ((i & 1) && func_80252CD4(arg0, 90.0f)) {
                    arg0->unk74 = 90.0f;
                } else if (!(i & 1) && func_80252CD4(arg0, 270.0f)) {
                    arg0->unk74 = 270.0f;
                } else if (i & 2) {
                    if (func_80252CD4(arg0, 0.0f)) {
                        arg0->unk74 = 0.0f;
                    } else {
                        arg0->unk74 = 180.0f;
                    }
                } else {
                    if (func_80252CD4(arg0, 180.0f)) {
                        arg0->unk74 = 180.0f;
                    } else {
                        arg0->unk74 = 0.0f;
                    }
                }
            } else if ((i & 2) && func_80252CD4(arg0, 0.0f)) {
                arg0->unk74 = 0.0f;
            } else if (!(i & 2) && func_80252CD4(arg0, 180.0f)) {
                arg0->unk74 = 180.0f;
            } else if (i & 1) {
                if (func_80252CD4(arg0, 90.0f)) {
                    arg0->unk74 = 90.0f;
                } else {
                    arg0->unk74 = 270.0f;
                }
            } else {
                if (func_80252CD4(arg0, 270.0f)) {
                    arg0->unk74 = 270.0f;
                } else {
                    arg0->unk74 = 90.0f;
                }
            }
        }
        switch (arg0->unk4 & 0xF) {
        case 3:
            if (func_80251EE0((f32 *) &arg0->unk20) != 0) {
                if (D_802ACFB0 < func_80251C48((f32 *) &arg0->unk20, (f32 *) &arg0->unk2C)) {
                    if (arg0->unk0 & 0x40) {
                        if (func_80251AC8(tile2) == 0) {
                            arg0->unk0 = ((arg0->unk0 & ~0x40));
                            arg0->unk74 = (f32) arg0->unk80;
                        } else if (func_8025156C(arg0->unk18) == 0) {
                            angle = arg0->unk80 + 90.0f;
                            if (angle >= 360.0f) {
                                arg0->unk80 = (f32) (angle - 360.0f);
                            } else {
                                if (angle < 0.0f) {
                                    wrap = angle + 360.0f;
                                } else {
                                    wrap = angle;
                                }
                                arg0->unk80 = wrap;
                            }
                            angle = arg0->unk74 + 90.0f;
                            if (angle >= 360.0f) {
                                arg0->unk74 = (f32) (angle - 360.0f);
                            } else {
                                if (angle < 0.0f) {
                                    wrap = angle + 360.0f;
                                } else {
                                    wrap = angle;
                                }
                                arg0->unk74 = wrap;
                            }
                        }
                    } else {
                        if (func_8025156C(arg0->unk18) == 0) {
                            arg0->unk0 = ((arg0->unk0 | 0x40));
                            arg0->unk80 = (f32) arg0->unk74;
                            angle = func_802526A0(arg0, (f32 *) &arg0->unk2C);
                        } else {
                            angle = func_80252598((f32 *) &arg0->unk20, (f32 *) &arg0->unk2C);
                        }
                        arg0->unk74 = angle;
                    }
                    arg0->unk7C = (f32) D_802ACFB4;
                } else {
                    arg0->unk7C = 0.0f;
                }
            } else {
                if (func_8025156C(arg0->unk18) == 0) {
                    if (func_80251A24(0x3FFFF, (f32 *) &arg0->unk20, arg0->unk74) != 0) {
                        angle = arg0->unk74 + 180.0f;
                        if (angle >= 360.0f) {
                            arg0->unk74 = angle - 360.0f;
                        } else {
                            if (angle < 0.0f) {
                                wrap = angle + 360.0f;
                            } else {
                                wrap = angle;
                            }
                            arg0->unk74 = wrap;
                        }
                    } else {
                        angle = arg0->unk74 + 90.0f;
                        if (angle >= 360.0f) {
                            arg0->unk74 = angle - 360.0f;
                        } else {
                            if (angle < 0.0f) {
                                wrap = angle + 360.0f;
                            } else {
                                wrap = angle;
                            }
                            arg0->unk74 = wrap;
                        }
                    }
                }
                arg0->unk7C = (f32) D_802ACFB4;
            }
            break;
        case 5:
            if (func_80251EE0((f32 *) &arg0->unk20) != 0) {
                arg0->unk7C = (f32) D_802ACFB8;
                target = func_80252CB4(arg0->unk18, &dist);
                if (target != NULL) {
                entry = (void *)(func_802703B4((PORT_RET(s32, void *)) target));
                if (entry == NULL) {
                    range = 3;
                } else {
                    range = ((s16) ((Ent88 *) entry)->unk66 >> 1) + 1;
                }
                limit = (f32) range * 110.0f;
                if (dist <= limit) {
                    wrap = dist * 0.01f;
                    if (wrap >= 0) {
                        wrap = wrap + 0.5f;
                    } else {
                        wrap = wrap - 0.5f;
                    }
                    range = (range - (s32) wrap) + 1;
                    dir = func_802519B4(arg0->unk74);
                    if (func_80252AF8(dir, arg0->unk38.i, range) != 0) {
                        dir = func_80252BF8(dir ^ 4, arg0->unk38.i);
                        entry = func_80251B08(2, arg0->unk38.i, dir);
                        if (entry != NULL) {
                            if (((UnkStructA *) entry)->unk8 & 2) {
                                dir = func_802519B4(arg0->unk74) ^ 4;
                            }
                        } else if (func_80252AF8(dir, arg0->unk38.i, range) != 0) {
                            dir = func_802519B4(arg0->unk74) ^ 4;
                        }
                    } else {
                        for (i = 0; i < 4; i++) {
                            if (func_80252918(arg0->unk38.i, dir, 1) != 0 && func_80252AF8(dir, arg0->unk38.i, range >> 1) == 0) {
                                break;
                            }
                            dir += 2;
                            dir &= 7;
                        }
                        if (i >= 4) {
                            arg0->unk7C = 0.0f;
                            break;
                        }
                        if (func_80251B08(0x3FFFF, arg0->unk38.i, dir) != NULL) {
                            dir ^= 4;
                        }
                    }
                    arg0->unk74 = dir * 45;
                } else {
                    if ((dist - limit) >= 200.0f) {
                        arg0->unk7C = 0.0f;
                        arg0->unk4 = (s32) arg0->unk8;
                    } else {
                        arg0->unk7C = 0.0f;
                    }
                    break;
                }
                } else {
                    arg0->unk7C = 0.0f;
                    arg0->unk4 = (s32) arg0->unk8;
                }
            } else {
                dir = func_802519B4(arg0->unk74);
                entry = func_80251B08(2, arg0->unk38.i, dir);
                if ((entry != NULL) && (((UnkStructA *) entry)->unk8 & 2)) {
                    arg0->unk74 = (func_802519B4(arg0->unk74) ^ 4) * 45;
                }
            }
            break;
        case 1:
            if (func_80251EE0((f32 *) &arg0->unk20) != 0) {
                arg0->unk7C = (f32) D_802ACFB8;
                target = func_80252CB4(arg0->unk18, &dist);
                if (target != NULL) {
                entry = (void *)(func_802703B4((PORT_RET(s32, void *)) target));
                if (entry == NULL) {
                    range = 3;
                } else {
                    range = ((s16) ((Ent88 *) entry)->unk66 >> 1) + 1;
                }
                if (dist <= (f32) range * 110.0f) {
                    limit = (f32) range * 110.0f;
                    wrap = dist * 0.01f;
                    if (wrap >= 0) {
                        wrap = wrap + 0.5f;
                    } else {
                        wrap = wrap - 0.5f;
                    }
                    range = (range - (s32) wrap) + 1;
                    dir = func_802519B4(arg0->unk74);
                    if (func_80252AF8(dir, arg0->unk38.i, range) != 0) {
                        dir = func_80252BF8(dir ^ 4, arg0->unk38.i);
                        if (func_80251B08(0x3FFFF, arg0->unk38.i, dir) != NULL) {
                            if (func_802529A4(arg0->unk18, 0x42, dir, limit) != 0) {
                                dir = func_802519B4(arg0->unk74) ^ 4;
                            }
                        } else if (func_80252AF8(dir, arg0->unk38.i, range) != 0) {
                            dir = func_802519B4(arg0->unk74) ^ 4;
                        }
                    } else {
                        for (i = 0; i < 4; i++) {
                            if (func_80252918(arg0->unk38.i, dir, 1) != 0 && func_80252AF8(dir, arg0->unk38.i, range >> 1) == 0) {
                                break;
                            }
                            dir += 1;
                            dir &= 7;
                        }
                        if (i >= 4) {
                            arg0->unk7C = 0.0f;
                            break;
                        }
                        if ((func_80251B08(0x3FFFF, arg0->unk38.i, dir) != NULL) || (func_802529A4(arg0->unk18, 0x42, dir, limit) != 0)) {
                            dir = (dir + 1) & 7;
                        }
                    }
                    arg0->unk74 = dir * 45;
                } else {
                    if ((dist - (f32) range * 110.0f) >= 200.0f) {
                        arg0->unk4 = (s32) arg0->unk8;
                    } else {
                        arg0->unk4 = (s32) arg0->unk8;
                    }
                    break;
                }
                } else {
                    arg0->unk4 = (s32) arg0->unk8;
                }
            } else if (func_8025156C(arg0->unk18) == 0) {
                angle = arg0->unk74 + 45.0f;
                if (angle >= 360.0f) {
                    arg0->unk74 = angle - 360.0f;
                } else {
                    if (angle < 0.0f) {
                        wrap = angle + 360.0f;
                    } else {
                        wrap = angle;
                    }
                    arg0->unk74 = wrap;
                }
            } else {
                dir = func_802519B4(arg0->unk74);
                if (func_80251B08(0x3FFFF, arg0->unk38.i, dir) != NULL) {
                    if (func_802529A4(arg0->unk18, 0x42, dir, 110.0f) != 0) {
                        arg0->unk74 = func_802519B4(arg0->unk74 + 45.0f) * 45;
                    }
                }
            }
            break;
        case 4:
            if ((func_80251EE0((f32 *) &arg0->unk20) != 0) || ((func_80252724(arg0) != 0))) {
                if (func_80234248(0xC8) < 0x32) {
                    i = func_80234248(8) & 6;
                    if ((func_80252918(arg0->unk38.i, i, 1) != 0) && ((func_80251B08(0x3FFFF, arg0->unk38.i, i) == NULL))) {
                        arg0->unk74 = (f32) ((f32) i * 45.0f);
                        arg0->unk7C = (f32) D_802ACFB4;
                    } else {
                        arg0->unk7C = 0.0f;
                    }
                }
                for (dir = 0; dir < 4; dir++) {
                    if (func_80251AC8(func_80252330(arg0->unk38.i, arg0->unk74)) == 0) {
                        break;
                    }
                    angle = arg0->unk74 + 90.0f;
                    if (angle >= 360.0f) {
                        arg0->unk74 = (f32) (angle - 360.0f);
                    } else {
                        if (angle < 0.0f) {
                            wrap = angle + 360.0f;
                        } else {
                            wrap = angle;
                        }
                        arg0->unk74 = wrap;
                    }
                }
            }
            if (func_8025156C(arg0->unk18) == 0) {
                arg0->unk7C = (f32) D_802ACFB4;
                arg0->unk74 = func_802523E0(arg0);
            }
            break;
        case 6:
            if (func_80251EE0((f32 *) &arg0->unk20) != 0) {
                target = func_80251974(arg0->unk18, &dist);
                if ((target != NULL) && (target->unk40->unk14 <= arg0->unk18->unk40->unk14)) {
                entry = func_8027A1A0(target);
                if ((dist <= 500.0f) && (((UnkStruct_800BB4A8 *) entry)->unk20 != 5)) {
                    pos[0] = target->unk40->unk10;
                    pos[1] = target->unk40->unk14;
                    pos[2] = target->unk40->unk18;
                    side = func_80252658((f32 *) &arg0->unk20, pos);
                    angle = arg0->unk20.x;
                    if (pos[0] < angle) {
                        dx = -(pos[0] - angle);
                    } else {
                        dx = pos[0] - angle;
                    }
                    angle = arg0->unk20.z;
                    if (pos[2] < angle) {
                        dz = -(pos[2] - angle);
                    } else {
                        dz = pos[2] - angle;
                    }
                    grid[0] = arg0->unk38.i[0];
                    grid[1] = arg0->unk38.i[1];
                    grid[2] = arg0->unk38.i[2];
                    dir = (side & 1) ? 2 : 6;
                    dirZ = (side & 2) ? 0 : 4;
                    if (dx < dz) {
                        if (func_80252918(grid, dirZ, (s32) (dz * 0.01f)) != 0) {
                            grid[2] += ((s32 (*)[2]) D_802A0EF0)[dirZ][1];
                            if (func_80252918(grid, dir, (s32) (dx * 0.01f)) != 0) {
                                if (dz != 0) {
                                    arg0->unk74 = dirZ * 45;
                                } else {
                                    arg0->unk74 = dir * 45;
                                }
                                break;
                            }
                            grid[2] -= ((s32 (*)[2]) D_802A0EF0)[dirZ][1];
                        }
                        if (func_80252918(grid, dir, (s32) (dx * 0.01f)) != 0) {
                            grid[0] += ((s32 (*)[2]) D_802A0EF0)[dir][0];
                            if (func_80252918(grid, dirZ, (s32) (dz * 0.01f)) != 0) {
                                if (dx != 0) {
                                    arg0->unk74 = dir * 45;
                                } else {
                                    arg0->unk74 = dirZ * 45;
                                }
                                break;
                            }
                            grid[0] -= ((s32 (*)[2]) D_802A0EF0)[dir][0];
                        }
                    } else {
                        if (func_80252918(grid, dir, (s32) (dx * 0.01f)) != 0) {
                            grid[0] += ((s32 (*)[2]) D_802A0EF0)[dir][0];
                            if (func_80252918(grid, dirZ, (s32) (dz * 0.01f)) != 0) {
                                if (dx != 0) {
                                    arg0->unk74 = dir * 45;
                                } else {
                                    arg0->unk74 = dirZ * 45;
                                }
                                break;
                            }
                            grid[0] -= ((s32 (*)[2]) D_802A0EF0)[dir][0];
                        }
                        if (func_80252918(grid, dirZ, (s32) (dz * 0.01f)) != 0) {
                            grid[2] += ((s32 (*)[2]) D_802A0EF0)[dirZ][1];
                            if (func_80252918(grid, dir, (s32) (dx * 0.01f)) != 0) {
                                if (dz != 0) {
                                    arg0->unk74 = dirZ * 45;
                                } else {
                                    arg0->unk74 = dir * 45;
                                }
                                break;
                            }
                            grid[2] -= ((s32 (*)[2]) D_802A0EF0)[dirZ][1];
                        }
                    }
                }
                }
                arg0->unk4 = (s32) arg0->unk8;
            } else if (func_80252724(arg0) != 0) {
                angle = func_80252490(arg0);
                arg0->unk74 = angle;
                arg0->unk88 = 0x14;
                arg0->unk7C = 60.0f;
                arg0->unk0 &= ~3;
                arg0->unk0 |= 0;
            }
            break;
        case 8:
            if (func_80251EE0((f32 *) &arg0->unk20) != 0) {
                dist = func_80251C48((f32 *) &arg0->unk20, (f32 *) &arg0->unk2C);
                if (D_802ACFB0 < dist) {
                    if (arg0->unk0 & 0x40) {
                        if (func_80251AC8(tile2) == 0) {
                            arg0->unk0 = ((arg0->unk0 & ~0x40));
                            arg0->unk74 = (f32) arg0->unk80;
                            arg0->unk74 = func_802523E0(arg0);
                        } else if (func_8025156C(arg0->unk18) == 0) {
                            angle = arg0->unk80 + 90.0f;
                            if (angle >= 360.0f) {
                                arg0->unk80 = (f32) (angle - 360.0f);
                            } else {
                                if (angle < 0.0f) {
                                    wrap = angle + 360.0f;
                                } else {
                                    wrap = angle;
                                }
                                arg0->unk80 = wrap;
                            }
                            angle = arg0->unk74 + 90.0f;
                            if (angle >= 360.0f) {
                                arg0->unk74 = (f32) (angle - 360.0f);
                            } else {
                                if (angle < 0.0f) {
                                    wrap = angle + 360.0f;
                                } else {
                                    wrap = angle;
                                }
                                arg0->unk74 = wrap;
                            }
                            arg0->unk74 = func_802523E0(arg0);
                        }
                    } else {
                        if (func_8025156C(arg0->unk18) == 0) {
                            arg0->unk0 = ((arg0->unk0 | 0x40));
                            arg0->unk80 = (f32) arg0->unk74;
                            arg0->unk74 = func_802526A0(arg0, (f32 *) &arg0->unk2C);
                            arg0->unk74 = func_802523E0(arg0);
                        } else {
                            arg0->unk74 = func_80252598((f32 *) &arg0->unk20, (f32 *) &arg0->unk2C);
                            arg0->unk74 = func_802523E0(arg0);
                        }
                    }
                    arg0->unk7C = D_802ACFB4;
                } else if (dist <= (D_802ACFB0 - 100.0f)) {
                    arg0->unk74 = func_80252598((f32 *) &arg0->unk2C, (f32 *) &arg0->unk20);
                    arg0->unk74 = func_802523E0(arg0);
                    arg0->unk7C = (f32) D_802ACFB4;
                } else {
                    arg0->unk7C = 0.0f;
                }
            } else if (func_8025156C(arg0->unk18) == 0) {
                dist = func_80251994((f32 *) &arg0->unk20, (f32 *) &arg0->unk2C);
                arg0->unk74 = func_80252490(arg0);
                arg0->unk74 = func_802523E0(arg0);
                arg0->unk7C = D_802ACFB4;
            }
            break;
        }
        switch (arg0->unk4 & 0xF0) {
        case 0x20:
            if (func_80251EE0((f32 *) &arg0->unk20) != 0) {
                if (func_80251C48((f32 *) &arg0->unk20, (f32 *) &arg0->unk2C) <= 300.0f) {
                    func_80251E5C(arg0);
                }
            }
            break;
        case 0x40:
            if (func_80251EE0((f32 *) &arg0->unk20) != 0) {
                func_80252174(arg0);
                arg0->unk4 = (s32) arg0->unk8;
            }
            break;
        case 0x80:
            if (func_80251EE0((f32 *) &arg0->unk20) != 0) {
                func_80252048(arg0);
                arg0->unk4 = (s32) arg0->unk8;
            }
            break;
        case 0xF0:
            if (func_80251EE0((f32 *) &arg0->unk20) != 0) {
                if ((*(u32 *) &arg0->unk4 & 0xF) != 5 /* (as in func_802553D4) */) {
                    v = func_80251A24(1, (f32 *) &arg0->unk20, arg0->unk74);
                    if ((tile & 0x60) || (v != 0)) {
                        func_80251E5C(arg0);
                        arg0->unk8 = arg0->unk4;
                        arg0->unk4 = 5;
                        arg0->unk7C = 0.0f;
                    } else {
                        target = func_80251D10(arg0->unk18, &dist);
                        if ((target != NULL) && (entry = func_80251C88((PORT_IP(s32)) target), limit = (entry != NULL) ? (f32) ((Rec926 *) entry)->unk36 : 2.0f, (dist < (limit * 100.0f)))) {
                            arg0->unk7C = 0.0f;
                        } else {
                            dist = func_80251C48((f32 *) &arg0->unk20, (f32 *) &arg0->unk2C);
                            if ((dist >= 400.0f) && (dist <= 500.0f)) {
                                arg0->unk8 = arg0->unk4;
                                arg0->unk4 = 0x40;
                                break;
                            }
                            if ((func_80251BDC((f32 *) &arg0->unk20, (f32 *) &arg0->unk2C) != -1) && (arg0->unk2C.y <= arg0->unk20.y) && (limit = func_80251994((f32 *) &arg0->unk20, (f32 *) &arg0->unk2C), dir = func_802519B4(limit), func_80251B08(1, arg0->unk38.i, dir) != NULL)) {
                                arg0->unk74 = func_80251994((f32 *) &arg0->unk20, (f32 *) &arg0->unk2C);
                                arg0->unk8 = arg0->unk4;
                                arg0->unk4 = 0x80;
                            } else {
                                goto block_296;
                            }
                        }
                    }
                } else {
block_296:
                    if ((arg0->unk4 & 0xF) != 6) {
                        target = func_80251974(arg0->unk18, &dist);
                        if ((target != NULL) && (target->unk40->unk14 <= arg0->unk18->unk40->unk14) && (dist <= 500.0f)) {
                            arg0->unk8 = arg0->unk4;
                            arg0->unk4 = 6;
                        }
                    }
                }
            }
            break;
        }
        break;
    }
    if ((D_802AC5D0 & 4) && (func_80243EB4(arg0->unkC, 0x20) != 0)) {
        arg0->unk9C->unk8 = (f32) (60.0f - arg0->unk7C);
    } else {
        arg0->unk9C->unk8 = (f32) arg0->unk7C;
    }
    arg0->unk9C->unk0 = arg0->unk74;
}

static s32 func_80252EA4(UnkStruct_800BCFE8 *arg0) {
    Seq *p = arg0->unk98;
    f32 f;
    s32 c = 1;
    s32 b = 1;
    s32 a = 1;

    if (p->len[0] != 0) {
        a = 0;
        if (p->cnt[0] != 0) {
            p->cnt[0]--;
        } else if (p->len[0] != p->idx[0]) {
            f = p->a[p->idx[0]].fC;
            arg0->unk7C = f;
            arg0->unk9C->unk8 = f;
            f = p->a[p->idx[0]].f4;
            arg0->unk74 = f;
            arg0->unk9C->unk0 = f;
            p->cnt[0] = p->a[p->idx[0]].n;
            p->idx[0]++;
            p->cnt[0]--;
        } else {
            arg0->unk7C = 0.0f;
            a = 1;
            arg0->unk9C->unk8 = 0.0f;
        }
    }
    if (p->len[1] != 0) {
        b = 0;
        if (p->cnt[1] != 0) {
            p->cnt[1]--;
        } else if (p->len[1] != p->idx[1]) {
            arg0->unk9C->unkC = p->b[p->idx[1]].v;
            p->cnt[1] = p->b[p->idx[1]].n;
            p->idx[1]++;
            p->cnt[1]--;
        } else {
            b = 1;
            arg0->unk9C->unkC = 0;
        }
    }
    if (p->len[2] != 0) {
        c = 0;
        if (p->cnt[2] != 0) {
            p->cnt[2]--;
        } else if (p->len[2] != p->idx[2]) {
            arg0->unk9C->unkE = p->c[p->idx[2]].v;
            p->cnt[2] = p->c[p->idx[2]].n;
            p->idx[2]++;
            p->cnt[2]--;
        } else {
            c = 1;
            arg0->unk9C->unkE = 0;
        }
    }
    if (a == 1 && b == 1 && c == 1) {
        return 1;
    }
    return 0;
}

static void func_80252D14(UnkStruct_800BCFE8 *arg0) {
    s32 i;

    if (func_80251D30(arg0, 8, 0, 0) == 0) {
        for (i = 0; i < 8; i++) {
            arg0->unk98->a[i].n = D_802ACFC4;
            arg0->unk98->a[i].fC = 70.0f;
            arg0->unk98->a[i].f4 =
                (i * 45.0f >= 360.0f) ? i * 45.0f - 360.0f : ((i * 45.0f < 0) ? i * 45.0f + 360.0f : i * 45.0f);
        }
    }
}

static f32 func_80252CD4(UnkStruct_800BCFE8 *arg0, f32 arg1) {
    if (func_80251AC8(func_80252330(arg0->unk38.i, arg1)) != 0) {
        return 0.0f;
    }
    return 1.0f;
}

static void *func_80252CB4(UnkStructA *arg0, f32 *arg1) {
    return func_8022FA88(arg0, 0x62, arg1);
}

static s32 func_80252BF8(s32 arg0, s32 *arg1) {
    s32 var_s0;
    s32 var_s3;
    s32 var_s4;
    s32 var_s6;
    s32 *temp_s1;

    var_s4 = 1;
    var_s6 = 0;
    var_s3 = 0;
    do {
        if (var_s3 != arg0) {
            var_s0 = 1;
            temp_s1 = D_802A0EF0[var_s3];
loop_3:
            if (func_80251AC8(func_8026D7D8(arg1[0] + temp_s1[0] * var_s0, arg1[1], arg1[2] + temp_s1[1] * var_s0)) == 0) {
                var_s0 += 1;
                goto loop_3;
            }
            if (var_s4 < var_s0) {
                var_s6 = var_s3;
                var_s4 = var_s0;
            }
        }
        var_s3 += 2;
    } while (var_s3 != 8);
    if (var_s4 == 1) {
        return arg0;
    }
    return var_s6;
}

static s32 func_80252AF8(s32 arg0, s32 *arg1, s32 arg2) {
    s32 *d;
    s32 *side;
    s32 x;
    s32 z;
    s32 i;
    s32 a;
    s32 b;
    s32 c;

    d = ((s32 (*)[2]) D_802A0EF0)[arg0];
    x = arg1[0] + d[0];
    z = arg1[2] + d[1];
    for (i = 0; i < arg2; i++) {
        side = ((s32 (*)[2]) D_802A0EF0)[(arg0 + 2) & 7];
        a = func_8026D7D8(side[0] + x, arg1[1], side[1] + z);
        b = func_8026D7D8(x, arg1[1], z);
        c = func_8026D7D8(x - side[0], arg1[1], z - side[1]);
        if (func_80251AC8(b) == 0) {
            if (func_80251AC8(a) == 0 || func_80251AC8(c) == 0) {
                return 0;
            }
        } else {
            return 1;
        }
        x += d[0];
        z += d[1];
    }
    return 0;
}

static s32 func_802529A4(UnkStructA *arg0, s32 arg1, s32 arg2, f32 arg3) {
    f32 sp3C;
    UnkStructA *temp_v0;
    s32 side;
    f32 sp28[3];
    f32 sp1C[3];

    temp_v0 = func_8022FA88(arg0, arg1, &sp3C);
    if ((temp_v0 != NULL) && (sp3C <= arg3)) {
        sp28[0] = arg0->unk40->unk10;
        sp28[1] = arg0->unk40->unk14;
        sp28[2] = arg0->unk40->unk18;
        sp1C[0] = temp_v0->unk40->unk10;
        sp1C[1] = temp_v0->unk40->unk14;
        sp1C[2] = temp_v0->unk40->unk18;
        side = func_80252658(sp28, sp1C);
        switch (side) {
        case 0:
            if (arg2 >= 4 && arg2 < 7) {
                return 1;
            }
            break;
        case 1:
            if (arg2 >= 2 && arg2 < 5) {
                return 1;
            }
            break;
        case 2:
            if (arg2 >= 6 && arg2 < 8) {
                return 1;
            }
            break;
        case 3:
            if (arg2 >= 0 && arg2 < 3) {
                return 1;
            }
            break;
        }
    }
    return 0;
}

static s32 func_80252918(s32 *arg1, s32 arg0, s32 arg2) {
    s32 *d;
    s32 i;
    s32 x;
    s32 z;

    d = ((s32 (*)[2]) D_802A0EF0)[arg0];
    x = arg1[0] + d[0];
    z = arg1[2] + d[1];
    for (i = 0; i < arg2; i++) {
        if (func_80251AC8(func_8026D7D8(x, arg1[1], z)) != 0) {
            return 0;
        }
        x += d[0];
        z += d[1];
    }
    return 1;
}

static s32 func_80252724(UnkStruct_800BCFE8 *arg0) {
    s32 n = 0;
    s32 max = 0;
    s32 i;
    s32 j;

    for (i = 0; i < 5; i++) {
        for (j = i + 1; j < 5; j++) {
            if (arg0->unkA4[i].i[0] == arg0->unkA4[j].i[0] &&
                arg0->unkA4[i].i[1] == arg0->unkA4[j].i[1] &&
                arg0->unkA4[i].i[2] == arg0->unkA4[j].i[2]) {
                n++;
            }
        }
        if (max < n) {
            max = n;
        }
    }
    if (max >= 3 || arg0->unk120 >= 0x1F) {
        return 1;
    }
    return 0;
}

static f32 func_802526A0(UnkStruct_800BCFE8 *arg1, f32 *arg0) {
    f32 var_fv1;
    s32 temp_v0;

    temp_v0 = func_80252658((f32 *) &arg1->unk20, arg0);
    if ((arg1->unk74 == 90.0f) || (arg1->unk74 == 270.0f)) {
        if (temp_v0 & 2) {
            var_fv1 = 0.0f;
        } else {
            var_fv1 = 180.0f;
        }
    } else if (temp_v0 & 1) {
        var_fv1 = 90.0f;
    } else {
        var_fv1 = 270.0f;
    }
    return var_fv1;
}

static s32 func_80252658(f32 *arg1, f32 *arg0) {
    s32 var_v1;

    var_v1 = 0;
    if (arg1[0] <= arg0[0]) {
        var_v1 = 1;
    }
    if (arg1[2] <= arg0[2]) {
        var_v1 |= 2;
    }
    return var_v1;
}

static f32 func_80252598(f32 *arg0, f32 *arg1) {
    f32 dx;
    f32 dz;
    f32 ret;

    dx = FDIFF(arg0[0], arg1[0]);
    dz = FDIFF(arg0[2], arg1[2]);
    if (dz < dx) {
        if (arg0[0] < arg1[0]) {
            ret = 90.0f;
        } else {
            ret = 270.0f;
        }
    } else if (arg0[2] < arg1[2]) {
        ret = 0.0f;
    } else {
        ret = 180.0f;
    }
    return ret;
}

static f32 func_80252490(UnkStruct_800BCFE8 *arg0) {
    s32 x;
    s32 z;
    f32 ret;

    x = (s32) arg0->unk20.x % 100;
    z = (s32) arg0->unk20.z % 100;
    if (z < x) {
        if (x >= 50) {
            ret = 270.0f;
        } else {
            ret = 90.0f;
        }
    } else if (z >= 50) {
        ret = 0.0f;
    } else {
        ret = 180.0f;
    }
    return ret;
}

static f32 func_802523E0(UnkStruct_800BCFE8 *arg0) {
    f32 a;
    s32 i;

    a = arg0->unk74;
    for (i = 0; i < 4; i++) {
        if (func_80252380(arg0, a) != 0.0f) {
            return a;
        }
        a = (a + 90.0f >= 360.0f) ? a + 90.0f - 360.0f : ((a + 90.0f < 0) ? a + 90.0f + 360.0f : a + 90.0f);
    }
    return arg0->unk74;
}

static f32 func_80252380(UnkStruct_800BCFE8 *arg0, f32 arg1) {
    if (func_80251AC8(func_80252330(arg0->unk38.i, arg1)) != 0 || func_80251A24(0x3FFFF, (f32 *) &arg0->unk20, arg1) != 0) {
        return 0.0f;
    }
    return 1.0f;
}

static s32 func_80252330(s32 *arg0, f32 arg1) {
    s32 *d = D_802A0EF0[func_802519B4(arg1)];

    return func_8026D7D8(arg0[0] + d[0], arg0[1], arg0[2] + d[1]);
}

static void func_80252174(UnkStruct_800BCFE8 *arg0) {
    s32 t1;
    s32 pad[3]; /* fake: frame-tuned */
    f32 *temp_s1;
    f32 *temp_s2;
    f32 ang[3];
    f32 temp_fv0;
    f32 a;

    temp_s1 = (f32 *) &arg0->unk20;
    temp_s2 = (f32 *) &arg0->unk2C;
    func_8022FF58(temp_s1, temp_s2, ang);
    a = ang[0];
    temp_fv0 = func_80251C48(temp_s1, temp_s2);
    func_8025216C(temp_fv0);
    t1 = func_80251D30(arg0, 1, 1, 4);
    if (t1 == 0) {
        arg0->unk98->a[0].n = 3;
        arg0->unk98->a[0].fC = 60.0f;
        arg0->unk98->a[0].f4 = a;
        arg0->unk98->b[0].n = 8;
        arg0->unk98->b[0].v = 0x4000;
        arg0->unk98->c[0].n = 6;
        arg0->unk98->c[0].v = 0;
        arg0->unk98->c[1].n = 1;
        arg0->unk98->c[1].v = 0x8000;
        arg0->unk98->c[2].n = 0x1E;
        arg0->unk98->c[2].v = 0;
        arg0->unk98->c[3].n = 1;
        arg0->unk98->c[3].v = 0x4000;
    }
}

static void func_80252048(UnkStruct_800BCFE8 *arg0) {
    s32 t1;
    s32 pad[3]; /* fake: frame-tuned */
    f32 ang[3];
    f32 a;

    func_8022FF58((f32 *) &arg0->unk20, (f32 *) &arg0->unk2C, ang);
    a = ang[0];
    t1 = func_80251D30(arg0, 1, 0, 4);
    if (t1 == 0) {
        arg0->unk98->a[0].n = 5;
        arg0->unk98->a[0].fC = 60.0f;
        arg0->unk98->a[0].f4 = a;
        arg0->unk98->c[0].n = 5;
        arg0->unk98->c[0].v = 0;
        arg0->unk98->c[1].n = 1;
        arg0->unk98->c[1].v = 0x8000;
        arg0->unk98->c[2].n = 1;
        arg0->unk98->c[2].v = 0;
        arg0->unk98->c[3].n = 1;
        arg0->unk98->c[3].v = 0x8000;
    }
}

#define ROUND100(x) ((f32) (((s32) ((x) >= 0.0f ? (x) + 0.5f : (x) - 0.5f) / 100) * 100))

static int func_80251EE0(f32 *arg0) {
    return func_8023369C(ROUND100(arg0[0]), arg0[0], 31.0f) && func_8023369C(ROUND100(arg0[2]), arg0[2], 31.0f);
}

static void func_80251E5C(UnkStruct_800BCFE8 *arg0) {
    if (func_80251D30(arg0, 0, 0, 2) == 0) {
        arg0->unk98->c[0].n = 1;
        arg0->unk98->c[0].v = 0x8000;
        arg0->unk98->c[1].n = 2;
        arg0->unk98->c[1].v = 0;
    }
}

static void *func_80251D10(UnkStructA *arg0, f32 *arg1) {
    return func_8022FA88(arg0, 0x40, arg1);
}

static void *func_80251C88(PORT_IP(s32) arg0) {
    s32 i;

    for (i = 0; i < 48; i++) {
        if (arg0 == (PORT_IP(s32)) D_8008E658[i].unk14) {
            return &D_8008E658[i];
        }
    }
    return NULL;
}

static f32 func_80251C48(f32 *arg1, f32 *arg0) {
    f32 temp_fv0;
    f32 temp_fv1;

    temp_fv0 = arg0[0] - arg1[0];
    temp_fv1 = arg0[2] - arg1[2];
    return ((sqrtf((temp_fv0 * temp_fv0) + (temp_fv1 * temp_fv1))));
}

static s32 func_80251BDC(f32 *arg1, f32 *arg0) {
    if (func_8023369C(arg1[2], arg0[2], 50.0f) != 0) {
        return 0;
    }
    if (func_8023369C(arg1[0], arg0[0], 50.0f) != 0) {
        return 1;
    }
    return -1;
}

static void *func_80251B08(s32 arg2, s32 *arg0, s32 arg1) {
    f32 v[3];
    s32 x;
    s32 z;
    PORT_IP(s32) r;

    x = arg0[0];
    z = arg0[2];
    for (;;) {
        if (func_80251AC8(func_8026D7D8(x, arg0[1], z)) != 0) {
            return NULL;
        }
        func_8026E338((f32) x, (f32) arg0[1], (f32) z, v, 0);
        r = func_80251A24(arg2, v, (f32) (arg1 * 45));
        if (r != 0) {
            return (void *) r;
        }
        x += ((s32 (*)[2]) D_802A0EF0)[arg1][0];
        z += ((s32 (*)[2]) D_802A0EF0)[arg1][1];
    }
}

static s32 func_80251AC8(s32 arg0) {
    if (((arg0 & 0xF) == 0xF) || (arg0 & 0x60) || (arg0 == 0x2010) || (arg0 == 0x10) || (arg0 & 0x8000)) {
        return 1;
    }
    return 0;
}

static PORT_IP(s32) func_80251A24(s32 arg0, f32 *arg1, f32 arg2) {
    s32 dir;
    f32 size[3];
    f32 pos[3];

    size[2] = 40.0f;
    size[1] = 40.0f;
    size[0] = 40.0f;
    dir = func_802519B4(arg2);
    pos[0] = arg1[0] + (f32) (((s32 (*)[2]) D_802A0EF0)[dir][0] * 100);
    pos[1] = arg1[1];
    pos[2] = arg1[2] + (f32) (((s32 (*)[2]) D_802A0EF0)[dir][1] * 100);
    return func_8022F77C(arg0, (PORT_IP(s32)) pos, (PORT_IP(s32)) size);
}

static s32 func_802519B4(f32 arg0) {
    f32 temp_fv0;
    f32 var_fv1;

    temp_fv0 = arg0 / 45.0f;
    if (temp_fv0 >= 0.0f) {
        var_fv1 = temp_fv0 + 0.5f;
    } else {
        var_fv1 = temp_fv0 - 0.5f;
    }
    return (s32) var_fv1 & 7;
}

static f32 func_80251994(f32 *arg0, f32 *arg1) {
    f32 sp1C[3];

    func_8022FF58(arg0, arg1, sp1C);
    return sp1C[0];
}

static void *func_80251974(UnkStructA *arg0, f32 *arg1) {
    return func_8022FA88(arg0, 8, arg1);
}

void func_80251804(s32 arg0) {
    UnkStruct_800BCFE8 *temp_s4;
    UnkStruct_8023A834 *sp40;
    s32 temp_v0;

    sp40 = func_8023A834();
    temp_s4 = &D_800BCFE8[arg0];
    temp_s4->unkC = arg0;
    temp_s4->unk9C = &D_802ACF08[arg0];
    temp_s4->unk0 = 1;
    do {
        temp_v0 = func_80251708(arg0);
        temp_s4->unk10 = temp_v0;
    } while (temp_v0 == -1);
    temp_s4->unk18 = func_802443F4(arg0);
    temp_s4->unk1C = func_802443F4(temp_s4->unk10);
    temp_s4->unk4 = 0xF3;
    func_802515D8(temp_s4);
    temp_s4->unk84 = 0;
    temp_s4->unk88 = 0;
    temp_s4->unk8C = 0;
    temp_s4->unk90 = 0;
    temp_s4->unk11C = 0;
    temp_s4->unk120 = 0;
    temp_s4->unk94 = 0;
    temp_s4->unk14 = -1;
    temp_s4->unk98 = 0;
    temp_s4->unk7C = 0.0f;
    D_802ACFB0 = 80.0f;
    D_802ACFB4 = 60.0f;
    D_802ACFB8 = 60.0f;
    D_802ACFC4 = D_802A1038[sp40->unk14[arg0]];
    func_80238A10(func_802553D4, (void *) temp_s4, 0, 0, 0x130);
}

static s32 func_80251708(s32 arg0) {
    UnkStruct_8023A834 *g;
    s32 p;

    g = func_8023A834();
    p = func_80234248(3);
    if ((D_800AEDF0[p].unk24 == 1 || D_800AEDF0[p].unk24 == 2) && func_80243EF0(p) == 0) {
        if (g->unk0 == 1 && g->unk90[p] == g->unk90[arg0]) {
            return -1;
        }
        if (g->unk0 == 0 && (g->unk24 - g->unkA4[p]) != 1 && func_80234248(100) < 51) {
            return -1;
        }
        if (p != arg0) {
            return p;
        }
    }
    return -1;
}

static void func_802515D8(UnkStruct_800BCFE8 *arg0) {
    s32 *cur;
    s32 *hist;

    func_80250338(arg0->unkC, &arg0->unk20);
    cur = arg0->unk38.i;
    func_8026DCAC(arg0->unk20.x, arg0->unk20.y, arg0->unk20.z, cur, 2);
    hist = ((s32 (*)[6]) (&arg0->unkA4))[arg0->unk11C];
    if (func_8025156C(arg0->unk18) != 0) {
        if (cur[0] != hist[0] || cur[1] != hist[1] || cur[2] != hist[2]) {
            arg0->unk120 = 0;
            if (++arg0->unk11C >= 5) {
                arg0->unk11C = 0;
            }
            hist = ((s32 (*)[6]) (&arg0->unkA4))[arg0->unk11C];
            hist[0] = cur[0];
            hist[1] = cur[1];
            hist[2] = cur[2];
        } else if (cur[0] == hist[0] && cur[1] == hist[1] && cur[2] == hist[2]) {
            arg0->unk120++;
        }
    } else {
        arg0->unk120++;
    }
}

static s32 func_8025156C(UnkStructA *arg0) {
    UnkStructA_40 *temp_v0;

    temp_v0 = arg0->unk40;
    if ((temp_v0->unk10 == arg0->unk58) && (temp_v0->unk14 == arg0->unk5C) && (temp_v0->unk18 == arg0->unk60)) {
        return 0;
    }
    return 1;
}

void func_80251534(s32 arg0) {
    switch (arg0) {                                 /* irregular */
    case 0:
        D_802ACFBC = 1;
        return;
    case 1:
        D_802ACFBC = 0;
        return;
    }
}

void func_802514CC() {
    s32 i;
    UnkStruct_800BCFE8 *p;

    for (i = 0; i < 4; i++) {
        p = &D_800BCFE8[i];
        if (p->unk98 != 0) {
            func_80251424(p);
        }
    }
}

static void func_80251424(UnkStruct_800BCFE8 *arg0) {
    if (arg0->unk98->len[0] != 0) {
        free(arg0->unk98->a);
    }
    if (arg0->unk98->len[1] != 0) {
        free(arg0->unk98->b);
    }
    if (arg0->unk98->len[2] != 0) {
        free(arg0->unk98->c);
    }
    free(arg0->unk98);
    arg0->unk98 = NULL;
    arg0->unk0 &= ~3;
}

void func_802513E0() {
    func_80297D30(0x2D, D_802A1184);
    D_800BD080 = 0;
    D_800BD1A8 = 0;
    D_800BD2D0 = 0;
    D_800BD3F8 = 0;
}
