/*
 * main_code's AA580 ("move.c"), IDO -O3; it matches in us, eu and jp:
 * an object's movement over the tile grid (func_802909FC steps it and
 * resolves the walls, slopes and edges around it; func_80291944 turns
 * it toward a direction; func_8029217C does both; func_802921C4
 * registers the three). Every function is emitted in the original's
 * order; the inlined statics carry the names of the stubs they leave. Its .data (the function table D_802A1D60) and .rodata (jump
 * tables and constants) are its own, placed in data_split.txt.
 *
 * How it was matched, pass by pass (each "Left" is as of that pass; the
 * fakes and spellings in the code are explained here):
 * p2 (1701 -> 849 in every version; per function, jp allf: FFA8 51,
 * 90498 16, 90708 0 (matches), stubs 6, 09FC 246, 1944 359):
 * - 09FC: the quadrant result goes into dx (not i) for the FD88 call;
 *   the corner case builds r = 0; r |= 1 ...; r |= 2 (uopt's one-pass
 *   constant propagation keeps the ori/move unfolded), then res |= r.
 *   Removing the unused i makes it worse.
 * - 1944: "t1.unk8 - 1 == t2.unk8" forms for the e tests.
 * - 90490/90498: an empty static func_80290490(s32 c) called once
 *   (inlined: its stub, +8 frame bytes) and the slope test as an inline
 *   if-chain on (code & 0xF): 143 -> 16 words. pos[] declared before tmp.
 * - 90708 matches: switch (mode) for dy, "5 == c", and the result
 *   masked at assignment (t2 = func_8026D7D8(...) & 0xF).
 * - FFA8: passes code2 & 0xF into func_8028FFA8_b (IPA argument
 *   registers follow the callee's colouring), which switches on it.
 * Left: three stubs before 9087C (statics inlined into 9087C keep it
 * matching, so they could go there); 90498 keeps t in s6 where the
 * original has a1 spilled at 160(sp) (frame 152 vs 168); FFA8's frame
 * 168 vs 160 (v_A 140 vs 124; dropping flag gives 160 but costs);
 * 09FC's quadrant in a3 vs v0, obj in v0 vs v1, the 0.0f not shared in
 * f0, arg setup before the 90708 calls; 1944's fast path reloads sdir
 * and branches past the join's lwc1 f0 (perhaps uopt PRE).
 *
 * p3 (849 -> 472 in every version; jp allf: FFA8 51, 90498 16 plus its
 * 4-byte size, stubs 0, 09FC 225, 1944 0 (matches in all three)):
 * - Stubs: three K&R empty statics (static void f() {}, no frame cost)
 *   defined just before 9087C and called first thing in 09FC give the
 *   four stubs there; the static run is 0xC78 against 0xC7C, the last
 *   4 bytes being 90498's missing spill.
 * - 1944: a bare ";" (or do {} while (0);) after the if/else at the end
 *   of the first else arm makes a join block of its own, where the
 *   original reloads sdir: 359 -> 112. The e tests as
 *   "t1.unk8 - 1 == t2.unk8" / "t1.unk8 + 1 == t2.unk8" (same for unk0)
 *   then match the rest.
 * - 09FC: the quadrant goes into i, passed as func_8028FD88(&dirA, i ^ 0,
 *   1) (i * 1 also works; | 0, + 0, & ~0 and casts don't): the identity
 *   op drops the a1 precolour, so i takes v0 and obj v1 as in the
 *   original. 246 -> 225.
 * - 90498: the instrumented uopt shows t (lr 19) costing 3 in a1/t-regs
 *   and 0 in s6/s7/fp (firstUseCost 18.5 isn't charged for them in this
 *   o3opt static), so t takes s6 and no spill/frame bytes appear. Tried
 *   without effect: declaration order, wrapping t's call in 90490,
 *   ternary/split returns, extra blocks everywhere, a non-inlined 90490.
 * Left: 90498's t (the 4 bytes shift every later static, ~170 words by
 * position); 09FC's c slot (0x54 vs 0x58), the corner 0.0f in f0 and r in
 * a0 vs v1, arg order before the 90708 calls, the sw v0,300(sp) schedule;
 * FFA8 (not looked at this pass).
 *
 * p4 (472 -> 254 in every version; jp allf: FFA8 29, 90498 0 (matches),
 * stubs 0, 09FC 225, 1944 0; the static run is now 0xC7C as original):
 * - 90498: a volatile struct local (volatile struct { s32 a, b, c, d; }
 *   sv;) with "sv.c = t | 0;" right after "if (res != 0) {" and
 *   "t = sv.c;" at the join reproduces the caller-saved spill exactly
 *   (frame 168, slot 160(sp), t in a1). "| 0" stops copy propagation so
 *   the stored register is a1, not v0 (* 1, ^ 0, + 0 don't). A volatile
 *   scalar goes to the frame bottom and shifts the locals; an array
 *   element adds an addiu. 472 -> 371.
 * - Stubs: the three K&R stubs called right after func_8029087C(&ctx)
 *   (not first thing in 09FC) still emit before 9087C and stop shifting
 *   the run: 371 -> 276.
 * - FFA8's dispatcher as "(code & 0xF) == 7 || (code & 0xF) == 8 || ..."
 *   (no c variable) gives the const-first beq order; in half B
 *   "dir->unk8 != -b", "ABS(ctx->unk24) > ABS(ctx->unk1C)" (larger side
 *   first) set the load order and t-regs; in half A "u = ...;" before
 *   "fb = b;". 51 -> 29.
 * - uopt (p4/uo, instrumented): s-regs cost 0 in an eb70=1 static; the
 *   func_8026E338 call forbids a1/a2 for every lr live across it; an lr
 *   splits when save * n <= mincost. Without effect or worse: a
 *   4-param wrapper static (frame 168 but locals +16), the slope test
 *   as a static, a switch dispatcher (881), "(c = code & 0xF) == 7".
 * p5 (254 -> 38 in every version; jp allf: FFA8 3, 09FC 35, the rest
 *   match; the static run stays 0xC7C).
 *   ABS(x) is ((x) < 0 ? -(x) : (x)): IDO keys float constants by
 *   spelling, so 0 and 0.0f are different CSE candidates (0.0F is the same
 *   as 0.0f); with the int 0 the corner's zero got its own range, with
 *   0.0f it is shared in f0 like the original (145 -> 82).
 *   unk6C == unk70 * 2 (an int 2 keeps lui/mul.s; 2.0f becomes add.s).
 *   (dirA.unk0 * 1) == 1 and (dirA.unk8 * 1) == 1 flip bne to v0,t6 when
 *   1 is CSE'd in v0 (1 == x does not).
 *   res = 0x51/0x52 after the two ctx updates (ugen hands t6-t9 out in
 *   source order).
 *   func_80290708(ctx, code, dirB, dir, mode): IPA argument moves follow
 *   the static's parameter order; all 120 orders tried (51 -> 38).
 *   #line 679 on the inlined "ctx->unk14 = func_8026EE18(...)" (split
 *   before the =) and #line 680 on ctx.unk1C = ... fix sw v0,300(sp).
 *   FFA8: every declared local takes a frame slot in declaration order
 *   (inlined statics' locals appended, rounded to 8): Vec3i v below
 *   s32 a, b and no obj in half B give frame 160 and the v slots; a
 *   named z = unk24 - fb * 50.0f gives half A's registers (27 -> 10);
 *   t = dx; t *= a; gives mul.s's operand order.
 * Left (38): 09FC c's spill slot 0x54 vs 0x58 (~15 words: the original
 *   looks like 8 fewer bytes of locals, td 240, with one more spill temp
 *   below c's bit that interferes with it); the corner's r and the unk44
 *   branch's p in v0/a0 vs v1 (~17; their ranges have cost 0 and nothing
 *   forbidden; the original reloads res into v0 before the final stores,
 *   ours at the return, which also costs a nop: 0xF4C vs 0xF48); FFA8
 *   half B's ctx->unk0 in v0 vs v1 (3).
 * p6 (38 -> 23 in every version; jp allf: FFA8 3, 09FC 20; 09FC is
 *   0xF4C vs 0xF48).
 *   c's spill slot: uopt puts global expression temps (Uand/Ucvt/Uilod
 *   ichains) at -(td+4+4*idx), idx handed out greedily by ichain bit;
 *   td is the local area (declared locals, inlined statics' parameters
 *   and locals, compiler temps such as ABS's). Ours had td 248 (c at
 *   0x54); the original's is 244 (0x58, same frame 336). Removing
 *   09FC's pad6 drops td by 8 (alignment); one local in the inlined
 *   func_8029085C adds back exactly 4 (35 -> 20): the angle sum held in
 *   `a` before the call (pass 2; it was a `s32 qq[1]` pad).
 * Left (23, p6): 09FC (20): the corner's r in a0 (it shares one range with
 *   the else branch's r; a fresh variable gets v0) and the unk44
 *   branch's p in v0, both v1 in the original, plus the t7/t9 rotation
 *   after; the original reloads res into v0 in the delay slot before the
 *   final stores, ours at the return with an extra nop. p is coloured
 *   first (highest priority) and takes v0 on a cost tie; the original
 *   needs v0 taken or forbidden there. FFA8 (3): half B's ctx->unk0 has
 *   cost 0 for every register and nothing forbidden, so it takes v0.
 *   Tried without effect: dead tests on 14 variables at every line, the
 *   if-chain rewrites (128 variants), r = 0 hoisted, the final stores as
 *   an inlined static returning res (td 256; compensated to 248, 47),
 *   a res temp, #line on the return.
 * Levers: td moves in 4s through an inlined static's locals, in 8s
 *   through the main function's; scratch/main11/p6/uo is uopt
 *   instrumented to print each ichain's type, frame offset and the
 *   colouring order (ASSIGN lines); a call's argument register is
 *   forbidden to ranges live across that block; a call result tested in
 *   the same block makes v0/v1 cost 1e20.
 * Left: FFA8's frame 168 vs 160 (v_A 140 vs 124, v_B 76 vs 68, flag
 * read at 184 vs 176), half A's float registers (orig fb f2, u f0, ab
 * f12, 50.0 temp f18, unk24 loaded early), half B's end (obj v1 vs v0,
 * mul.s f2,f16,f0 operand order twice); 09FC's 225 as listed under p3.
 *
 * p7 (23 -> 3 in every version; 09FC matches, FFA8 3):
 * - unk44 branch: "if (!ctx.unk0->unk40) {}" right after
 *   "p = ctx.unk0->unk40;" moves p's loads into v1 (23 -> 18).
 * - Corner: the callback's result kept in a fresh variable (hitXZ) with
 *   a dead "if (hitXZ) {}" inside the first arm stays live in v0 there,
 *   so the corner's bits (a fresh variable, not r) take v1 (18 -> 12);
 *   "corner |= 2" / "|= 8" after their float updates, not before, give
 *   ugen's t6-t9 rotation (12 -> 4).
 * - End: "r = res; res = 0;" before the final stores and "return r;"
 *   load res into v0 in the first store's delay slot (4 -> 0). A plain
 *   copy folds away; the dead kill of res keeps it (res = -1, res++ and
 *   other copies (i, code2, ...) work the same).
 * p8 (3 -> 0 in every version; every function matches):
 * - FFA8 half B: a fake "if (ctx->unk10 * ctx->unk10 == ctx->unk10 +
 *   ctx->unk14 + ctx->unk18) {}" right after dz. The repeated
 *   ctx->unk10 CSE is coloured first and takes v0, leaving v1 to
 *   ctx->unk0. The other two ctx field reads keep ctx's priority from
 *   dropping below half A's b (a fake with one ctx use takes v0 too,
 *   but then b wins the tie and ctx and b swap s2/s3). as1 deletes the
 *   fake's code.
 * Before p8 (3): FFA8 half B's ctx->unk0 (dx/dz) in v0, v1 in the original.
 *   uopt gives the CSE cost 0 everywhere, nothing forbidden. An inlined
 *   static returning ctx->unk0 (func_8028FD80(ctx)->unk58, with the
 *   error print written into FD88's default so the stub count holds)
 *   does put it in v1 and leaves FD88 matching, but each inlined
 *   parameter costs 4 bytes of FFA8's local area (frame 176, and ctx/b
 *   swap s2/s3): 52. An empty K&R inlined call costs nothing (160).
 *   Tried without effect: a local obj, dz before dx, res = 0 first,
 *   !res, an if (res != 0) block, a second result variable, return 0.
 * Fakes pass 7 (no code change; 13 -> 8 fake markers):
 * - func_8029085C, defined after 09FC, computes the cell and the offsets
 *   in it (unk1C/unk24 with their wraps): an inlined static's lines come
 *   from its definition and as1 orders by them, so its body placed after
 *   09FC puts ctx->unk14's store after the hoisted FD88 arguments and
 *   ctx->unk4's load before the 0.01f, which #line 679 and #line 637 did.
 *   Any extent from unk1C on matches (unk1C alone, with unk24, with the
 *   wraps): the whole cell setup is taken, a guess.
 * - The stubs 864/86C/874 are 9087C's (a static's callees are emitted just
 *   before it): 864 and 86C are the two x distances, which read
 *   ctx->unk0->unk40 again instead of obj/p, as a helper given ctx would
 *   (inlined parameters cost nothing in 9087C, a leaf). The third stays an
 *   empty K&R static: any one-statement helper matches there (a z distance
 *   taking (ctx, obj) does too), so nothing picks one.
 * - Not found: 90490 as the D7D8 call wrapper (frame +16, the size of sv,
 *   but without sv t takes s6), as the slope test or the res == 1 floor
 *   test; p's null check read through p (5 words: it must read the
 *   field again); dropping 9085C's `a` (td 4 short).
 * - The unk44 branch's empty test of ctx.unk0->unk40 is a check around a
 *   compiled-out debug print (DEBUG_PRINT; the condition is a guess, any
 *   test of the field matches). hitXZ's test stays marked: it is known 0 there,
 *   so no check would test it.
 * Fakes pass 8 (no code change):
 * - func_80290490 is an empty static called by func_80290498 (its stub
 *   comes just before it; the call is the 8 bytes of frame). Its
 *   parameter was no lever: (void), K&R, and the call at the top or at
 *   the end all match, so it is a plain call, no longer marked.
 * - func_80290874, 9087C's third inlined static, is (void) and empty
 *   too (the K&R spelling was no lever either). Whether it held one of
 *   9087C's statements is a guess, as for 54E40's inlined statics (a z
 *   distance taking (ctx, obj) matches too), so it is no longer marked.
 * - Marked now (they were unmarked): the two `* 1`s (p5), `res = 0` after
 *   `r = res` (p7) and 1944's bare `;` (p3).
 * - Tried: the quadrant into another existing local in place of
 *   `i ^ 0` (dx: 17 words, the value in a3; every other local changes
 *   func_8028FD88's own colouring, ~1400); a bounds test of the cell
 *   (unk10/14/18 against 0 and 64) around a DEBUG_PRINT in place of
 *   FFA8's unk10 * unk10 test (10 words at best: ctx and b swap s2/s3).
 */
#include "common.h"
#include "grid.h"
#include "4E030.h"
#include "87D80.h"
#include "AA580.h"
#include "48600.h"

typedef struct {
    /* 0x0 */ s32 unk0;
    /* 0x4 */ s32 unk4;
    /* 0x8 */ s32 unk8;
} Vec3i;

/* What func_802909FC works on (its 0x118), handed to its statics. */
typedef struct {
    /* 0x00 */ UnkStructA *unk0;
    /* 0x04 */ f32 unk4;
    /* 0x08 */ f32 unk8;
    /* 0x0C */ f32 unkC;
    /* 0x10 */ s32 unk10;
    /* 0x14 */ s32 unk14;
    /* 0x18 */ s32 unk18;
    /* 0x1C */ f32 unk1C;
    /* 0x20 */ f32 unk20;
    /* 0x24 */ f32 unk24;
    /* 0x28 */ s32 unk28;
    /* 0x2C */ f32 unk2C;
    /* 0x30 */ s32 (*unk30)(s32);
} UnkStruct_802909FC;

extern UnkStruct_800B15D8 D_800B15D8[];

void func_80239094(void);
void func_8026E6E4(UnkStructA_40 *, f32 *, f32 *);
f32 func_8026E938(void *);
f32 func_8026EAF8(UnkStructA *);
void func_80297D38(const char *, ...);

s32 func_802909FC(UnkStructA *obj, s32 (*cb)(s32));
void func_80291944(UnkStructA *obj, s32 dir, f32 speed);
PORT_RET(void, s32) func_8029217C(UnkStructA *obj, s32 dir, f32 speed, s32 (*cb)(s32));

#define ABS(x) ((x) < 0 ? -(x) : (x))

void *D_802A1D60[] = { func_8029217C, func_80291944, func_802909FC, NULL };

void func_802921C4(void) {
    func_80297D30(0x29, D_802A1D60);
}


static void func_8028FD80(s32 dir) {
    func_80297D38("move.c [Error] : move direction is inadequate 0x%02x\n", dir);
    for (;;) {
        func_80239094();
    }
}

static void func_8028FD88(Vec3i *out, s32 dir, s32 mode) {
    if (mode == 0) {
        switch (dir) {
            case 1:
                out->unk0 = 0;
                out->unk4 = 0;
                out->unk8 = 0;
                break;
            case 0x00:
                out->unk0 = 0;
                out->unk4 = 0;
                out->unk8 = -1;
                break;
            case 0x20:
                out->unk0 = 1;
                out->unk4 = 0;
                out->unk8 = -1;
                break;
            case 0x40:
                out->unk0 = 1;
                out->unk4 = 0;
                out->unk8 = 0;
                break;
            case 0x60:
                out->unk0 = 1;
                out->unk4 = 0;
                out->unk8 = 1;
                break;
            case 0x80:
                out->unk0 = 0;
                out->unk4 = 0;
                out->unk8 = 1;
                break;
            case 0xA0:
                out->unk0 = -1;
                out->unk4 = 0;
                out->unk8 = 1;
                break;
            case 0xC0:
                out->unk0 = -1;
                out->unk4 = 0;
                out->unk8 = 0;
                break;
            case 0xE0:
                out->unk0 = -1;
                out->unk4 = 0;
                out->unk8 = -1;
                break;
            default:
                func_8028FD80(dir);
                break;
        }
    } else if (mode == 1) {
        switch (dir) {
            case 0:
                out->unk0 = 0;
                out->unk4 = 0;
                out->unk8 = 0;
                break;
            case 1:
                out->unk8 = -1;
                out->unk0 = 0;
                out->unk4 = 0;
                break;
            case 2:
                out->unk8 = -1;
                out->unk0 = 1;
                out->unk4 = 0;
                break;
            case 3:
                out->unk0 = 1;
                out->unk4 = 0;
                out->unk8 = 0;
                break;
            case 4:
                out->unk0 = 1;
                out->unk4 = 0;
                out->unk8 = 1;
                break;
            case 5:
                out->unk0 = 0;
                out->unk4 = 0;
                out->unk8 = 1;
                break;
            case 6:
                out->unk0 = -1;
                out->unk4 = 0;
                out->unk8 = 1;
                break;
            case 7:
                out->unk0 = -1;
                out->unk4 = 0;
                out->unk8 = 0;
                break;
            case 8:
                out->unk0 = -1;
                out->unk8 = -1;
                out->unk4 = 0;
                break;
        }
    }
}

static s32 func_8028FFA8_a(UnkStruct_802909FC *ctx, s32 code) {
    s32 a;
    s32 b;
    Vec3i v;
    f32 u;
    f32 w;
    f32 ab;
    f32 fb;
    UnkStructA *obj;
    f32 z;

    a = 0;
    b = 0;
    func_8028FD88(&v, ctx->unk28, 0);
    switch (code) {
        case 7:
            a = -1;
            b = -1;
            break;
        case 8:
            a = -1;
            b = 1;
            break;
        case 12:
            a = 1;
            b = -1;
            break;
        case 13:
            a = 1;
            b = 1;
            break;
    }
    if (a == 0 || b == 0) {
        return 0;
    }
    u = ctx->unk1C - a * 50.0f;
    fb = b;
    z = ctx->unk24 - fb * 50.0f;
    obj = ctx->unk0;
    ab = a * b;
    w = -a * ((200.0f + fb * (z - ab * u)) * 0.5f) - u;
    ctx->unk4 = obj->unk58.x + w;
    ctx->unkC = obj->unk58.z + ab * w;
    return 0x13;
}

static s32 func_8028FFA8_b(UnkStruct_802909FC *ctx, Vec3i *dir, s32 code2, s32 flag) {
    Vec3i v;
    s32 a;
    s32 b;
    s32 res;
    f32 dx;
    f32 dz;
    f32 t;

    a = 0;
    b = 0;
    res = 0;
    func_8028FD88(&v, ctx->unk28, 0);
    switch (code2) {
        case 7:
            a = -1;
            b = -1;
            break;
        case 8:
            a = -1;
            b = 1;
            break;
        case 12:
            a = 1;
            b = -1;
            break;
        case 13:
            a = 1;
            b = 1;
            break;
    }
    if (a == 0 || b == 0) {
        return res;
    }
    if (flag == 0) {
        if (a == dir->unk0) {
            if (dir->unk8 != -b || !(ABS(ctx->unk24) > ABS(ctx->unk1C))) {
                res = 1;
            }
        } else if (dir->unk0 == -a && b == dir->unk8) {
            if (ABS(ctx->unk24) > ABS(ctx->unk1C)) {
                res = 1;
            }
        }
    } else {
        if (b == dir->unk8) {
            if (dir->unk0 != -a || !(ABS(ctx->unk1C) > ABS(ctx->unk24))) {
                res = 2;
            }
        } else if (dir->unk8 == -b && a == dir->unk0) {
            if (ABS(ctx->unk1C) > ABS(ctx->unk24)) {
                res = 2;
            }
        }
    }
    if (res == 0) {
        return res;
    }
    dx = ctx->unk4 - ctx->unk0->unk58.x;
    dz = ctx->unkC - ctx->unk0->unk58.z;
    /* fake: a CSE in v0 ahead of ctx->unk0's, and two more uses of ctx */
    if (ctx->unk10 * ctx->unk10 == ctx->unk10 + ctx->unk14 + ctx->unk18) {}
    res = 0;
    if (v.unk0 == a) {
        t = dx; t *= a;
        res = 1;
        ctx->unkC -= b * t * 0.70710677f;
        ctx->unk4 -= a * t * 0.29289323f;
    }
    if (v.unk8 == b) {
        t = dz; t *= b;
        res |= 2;
        ctx->unk4 -= a * t * 0.70710677f;
        ctx->unkC -= b * t * 0.29289323f;
    }
    return res;
}

static s32 func_8028FFA8(s32 code, UnkStruct_802909FC *ctx, Vec3i *dir, s32 code2, s32 flag) {
    s32 res;

    if ((code & 0xF) == 7 || (code & 0xF) == 8 || (code & 0xF) == 12 || (code & 0xF) == 13) {
        res = func_8028FFA8_a(ctx, code & 0xF);
    } else {
        res = func_8028FFA8_b(ctx, dir, code2 & 0xF, flag);
    }
    return res;
}

static void func_80290490(void) {
}

static s32 func_80290498(UnkStruct_802909FC *ctx, s32 dx, s32 dy, s32 dz, s32 code) {
    volatile struct { s32 a, b, c, d; } sv; /* fake: a volatile struct reproduces the caller-saved spill of t (header, p4) */
    f32 pos[3];
    UnkStructA_40 tmp; /* the model object func_8026E938 reads */
    s32 t;
    s32 slope;
    s32 res;
    f32 h;

    func_80290490();
    t = func_8026D7D8(ctx->unk10 + dx, ctx->unk14 + dy, ctx->unk18 + dz);
    slope = 0;
    res = 0;
    if ((code & 0xF) == 3 || (code & 0xF) == 4 || (code & 0xF) == 5 || (code & 0xF) == 6) {
        slope = 1;
    }
    switch (t & 0xF) {
        case 3:
            if (!slope && dy != -1 && ((dz == 0 && dx != 0) || dz == -1)) {
                res = 1;
            }
            break;
        case 4:
            if (!slope && dy != -1 && ((dz == 0 && dx != 0) || dz == 1)) {
                res = 1;
            }
            break;
        case 5:
            if (!slope && dy != -1 && ((dx == 0 && dz != 0) || dx == -1)) {
                res = 1;
            }
            break;
        case 6:
            if (!slope && dy != -1 && ((dx == 0 && dz != 0) || dx == 1)) {
                res = 1;
            }
            break;
        case 7:
            if (dx == 1 || dz == 1) {
                res = 2;
            }
            break;
        case 8:
            if (dx == 1 || dz == -1) {
                res = 2;
            }
            break;
        case 12:
            if (dx == -1 || dz == 1) {
                res = 2;
            }
            break;
        case 13:
            if (dx == -1 || dz == -1) {
                res = 2;
            }
            break;
    }
    if (res != 0) {
        sv.c = t | 0; /* fake: `| 0` stops copy propagation (header, p4) */
        if (res == 1) {
            h = func_8026EAF8(ctx->unk0);
            func_8026E338(ctx->unk10 + dx, ctx->unk14 + dy, ctx->unk18 + dz, pos, 0);
            tmp.unk10 = pos[0];
            tmp.unk14 = pos[1];
            tmp.unk18 = pos[2];
            if (h <= func_8026E938(&tmp)) {
                res = 2;
            }
        }
        t = sv.c; /* fake: see sv above */
        if (res == 2) {
            t = (t & ~0xF) | 0xF;
        }
    }
    return t;
}

static s32 func_80290708(UnkStruct_802909FC *ctx, s32 code, Vec3i *dirB, Vec3i *dir, s32 mode) {
    s32 res;
    s32 dy;
    s32 codeX;
    s32 codeZ;
    s32 c;

    res = 0;
    switch (mode) {
        case 0:
            dy = 0;
            break;
        case 2:
            dy = -1;
            break;
    }
    codeX = func_8026D7D8(ctx->unk10 + dir->unk0, ctx->unk14 + dy, ctx->unk18) & 0xF;
    codeZ = func_8026D7D8(ctx->unk10, ctx->unk14 + dy, ctx->unk18 + dir->unk8) & 0xF;
    c = code & 0xF;
    if ((5 == c && dirB->unk0 != -1 && dir->unk0 == 1 && codeX != 5) ||
        (c == 6 && dirB->unk0 != 1 && dir->unk0 == -1 && codeX != 6)) {
        res = 1;
    }
    if ((c == 3 && dirB->unk8 != -1 && dir->unk8 == 1 && codeZ != 3) ||
        (c == 4 && dirB->unk8 != 1 && dir->unk8 == -1 && codeZ != 4)) {
        res |= 2;
    }
    return res;
}

/* For func_8029087C: how far the object moved along x since its last step. */
static void func_80290864(UnkStruct_802909FC *ctx) {
    ctx->unk2C = ctx->unk0->unk40->unk10 - ctx->unk0->unk58.x;
}

static void func_8029086C(UnkStruct_802909FC *ctx) {
    ctx->unk2C = ctx->unk0->unk58.x - ctx->unk0->unk40->unk10;
}

static void func_80290874(void) {
}

static void func_8029087C(UnkStruct_802909FC *ctx) {
    UnkStructA *obj = ctx->unk0;
    UnkStructA_40 *p = obj->unk40;

    if (obj->unk58.x < p->unk10) {
        if (obj->unk58.z < p->unk18) {
            ctx->unk28 = 0x60;
        } else if (p->unk18 < obj->unk58.z) {
            ctx->unk28 = 0x20;
        } else {
            ctx->unk28 = 0x40;
        }
        func_80290864(ctx);
    } else if (p->unk10 < obj->unk58.x) {
        if (obj->unk58.z < p->unk18) {
            ctx->unk28 = 0xA0;
        } else if (p->unk18 < obj->unk58.z) {
            ctx->unk28 = 0xE0;
        } else {
            ctx->unk28 = 0xC0;
        }
        func_8029086C(ctx);
    } else if (obj->unk58.z < p->unk18) {
        ctx->unk28 = 0x80;
        ctx->unk2C = obj->unk40->unk18 - obj->unk58.z;
    } else if (p->unk18 < obj->unk58.z) {
        ctx->unk28 = 0;
        ctx->unk2C = obj->unk58.z - obj->unk40->unk18;
    } else {
        ctx->unk28 = 1;
        ctx->unk2C = 0.0f;
    }
    func_80290874();
}

static void func_8029085C(UnkStruct_802909FC *ctx, f32 angle);

#define func_802909FC_slope(c) ((c) == 3 || (c) == 4 || (c) == 5 || (c) == 6)

#ifdef TARGET_PC
/* whether func_802909FC's last call kept the position in save[], and its
 * y (save[1], left in its caller's stack: 9CAB0.c's sRange1) */
s32 port_909FC_saved;
f32 port_909FC_y;
#endif
s32 func_802909FC(UnkStructA *obj, s32 (*cb)(s32)) {
    s32 i;
    UnkStruct_802909FC ctx;
    f32 fx;
    f32 fz;
    f32 angle;
    f32 sdir;
    s32 r;
    s32 corner;
    Vec3i dirA;
    UnkStructA_40 *p;
    s32 layer;
    s32 nextB;
    s32 side;
    s32 nextX;
    s32 code;
    s32 codeX;
    s32 codeZ;
    s32 codeXZ;
    s32 yx;
    s32 yz;
    s32 res;
    Vec3i dirB;
    s32 dx;
    s32 dz;
    s32 below;
    s32 hitXZ;
    s32 code2;
    s32 nextZ;
    f32 newAngle;
    f32 save[3];
    f32 h1;
    f32 h2;
    UnkStructA_40 *pos;
    f32 a;
    f32 b;
    s32 c;

    PORT_ONLY(port_909FC_saved = 0;)
    ctx.unk0 = obj;
    ctx.unk4 = obj->unk40->unk10;
    ctx.unk8 = obj->unk40->unk14;
    ctx.unkC = obj->unk40->unk18;
    func_8029087C(&ctx);
    ctx.unk30 = cb;
    angle = 0.0f;
    sdir = 0.0f;
    if (ctx.unk0->unk6C == 0.0f && ctx.unk0->unk68 == 0.0f) {
        pos = ctx.unk0->unk40;
        func_8026E6E4(pos, &angle, &sdir);
    }
    func_8029085C(&ctx, angle);
    obj->unk40->unk10 = obj->unk58.x;
    obj->unk40->unk14 = obj->unk58.y;
    obj->unk40->unk18 = obj->unk58.z;
    if (ctx.unk1C > 0.0f) {
        if (ctx.unk24 > 0.0f) {
            i = 4;
        } else if (ctx.unk24 < 0.0f) {
            i = 2;
        } else {
            i = 3;
        }
    } else if (ctx.unk1C < 0.0f) {
        if (ctx.unk24 > 0.0f) {
            i = 6;
        } else if (ctx.unk24 < 0.0f) {
            i = 8;
        } else {
            i = 7;
        }
    } else {
        if (ctx.unk24 > 0.0f) {
            i = 5;
        } else if (ctx.unk24 < 0.0f) {
            i = 1;
        } else {
            i = 0;
        }
    }
    func_8028FD88(&dirA, i  ^ 0, 1); /* fake: `^ 0` drops the a1 precolour (header, p3) */
    code = func_8026D7D8(ctx.unk10, ctx.unk14, ctx.unk18);
    yx = 0;
    yz = 0;
    res = 0;
    below = 0;
    dx = dirA.unk0;
    dz = dirA.unk8;
    func_8028FD88(&dirB, ctx.unk28, 0);
    c = code & 0xF;
    if (func_802909FC_slope(c)) {
        r = func_80290708(&ctx, code, &dirB, &dirA, 0);
        if (r & 1) {
            yx = 1;
        }
        if (r & 2) {
            yz = 1;
        }
    } else if (c == 0) {
        code2 = func_8026D7D8(ctx.unk10, ctx.unk14 - 1, ctx.unk18);
        if ((code2 & 0xF) == 3 || (code2 & 0xF) == 4 || (code2 & 0xF) == 5 || (code2 & 0xF) == 6) {
            if (ctx.unk0->unk68 == 0.0f && ctx.unk0->unk6C == 0.0f) {
                r = func_80290708(&ctx, code2, &dirB, &dirA, 2);
                code = code2;
                if (!(r & 1)) {
                    yx = -1;
                }
                if (!(r & 2)) {
                    yz = -1;
                }
                below = 1;
                c = code & 0xF;
            }
        }
    }
    if (yx != -1 && yz != -1) {
        codeX = func_80290498(&ctx, dirA.unk0, yx, 0, code);
        codeZ = func_80290498(&ctx, 0, yz, dirA.unk8, code);
        codeXZ = func_80290498(&ctx, dirA.unk0, yx | yz, dirA.unk8, code);
    } else {
        if (below == 0) {
            if (yx == -1) {
                dx = dirB.unk0;
            }
            if (yz == -1) {
                dz = dirB.unk8;
            }
        } else {
            dz = dirA.unk8;
            dx = dirA.unk0;
        }
        codeX = func_80290498(&ctx, dx, yx, 0, code);
        codeZ = func_80290498(&ctx, 0, yz, dz, code);
        r = func_80290708(&ctx, code, &dirB, &dirA, 0) != 0 ? 1 : 0;
        if (ctx.unk14 + r >= D_800B15D8[0].unk0) {
            r = D_800B15D8[0].unk0 - ctx.unk14 - 1;
        }
        codeXZ = func_80290498(&ctx, dx, r, dz, code);
    }
    if (yx == -1) {
        if (below == 0) {
            dx = dirB.unk0;
        } else {
            dx = dirA.unk0;
        }
    } else {
        dx = dirA.unk0;
    }
    if (yz == -1) {
        if (below == 0) {
            dz = dirB.unk8;
        } else {
            dz = dirA.unk8;
        }
    } else {
        dz = dirA.unk8;
    }
    if (dx != 0) {
        if (ctx.unk30(codeX) == 0) {
            if ((c == 5 || c == 6) && dx == dirA.unk0 && dx == -dirB.unk0) {
                res = 0x81;
            } else {
                res = 1;
                ctx.unk4 -= ctx.unk1C;
            }
        } else {
            res = func_8028FFA8(code, &ctx, &dirA, codeX, 0);
        }
    }
    if (dz != 0) {
        if (ctx.unk30(codeZ) == 0) {
            if ((c == 3 || c == 4) && dz == dirA.unk8 && dz == -dirB.unk8) {
                res |= 0x82;
            } else {
                res |= 2;
                ctx.unkC -= ctx.unk24;
            }
        } else {
            side = func_8028FFA8(code, &ctx, &dirA, codeZ, 1);
            res |= side * 2;
        }
    }
    if (res == 0) {
        if (ctx.unk30(code) == 0) {
            res |= 0x13;
        } else if ((hitXZ = ctx.unk30(codeXZ)) == 0) {
            corner = 0;
            if (ABS(ctx.unk24) <= ABS(ctx.unk1C)) {
                corner |= 1;
                if (hitXZ) {} /* fake: dead read */
                ctx.unkC -= ctx.unk24;
                
                if (dirB.unk0 == 0 && dirB.unk8 == dirA.unk8) {
                    ctx.unk4 -= dirA.unk0 * 5.0f;
                    corner |= 2;
                }
            } else {
                corner |= 4;
                ctx.unk4 -= ctx.unk1C;
                if (dirB.unk8 == 0 && dirB.unk0 == dirA.unk0) {
                    ctx.unkC -= dirA.unk8 * 5.0f;
                    corner |= 8;
                }
            }
            res |= corner;
            res |= 0x20;
        } else if (ctx.unk0->unk44 == NULL) {
            p = ctx.unk0->unk40;
            if (ctx.unk0->unk40 == NULL) {
                DEBUG_PRINT(("ctx.unk0->unk40 == NULL\n"));
            }
            save[0] = p->unk10;
            save[1] = p->unk14;
            save[2] = p->unk18;
            PORT_ONLY(port_909FC_saved = 1; port_909FC_y = save[1];)
            p->unk10 = ctx.unk4;
            ctx.unk0->unk40->unk14 = ctx.unk8;
            ctx.unk0->unk40->unk18 = ctx.unkC;
            h1 = func_8026E938(ctx.unk0->unk40);
            ctx.unk0->unk40->unk10 = ctx.unk0->unk58.x;
            ctx.unk0->unk40->unk14 = ctx.unk0->unk58.y;
            ctx.unk0->unk40->unk18 = ctx.unk0->unk58.z;
            h2 = func_8026E938(ctx.unk0->unk40);
            layer = func_8026EE18(ctx.unk8);
            code2 = func_8026D7D8((ctx.unk0->unk40->unk10 + 50.0f) * 0.01f, layer,
                                  (ctx.unk0->unk40->unk18 + 50.0f) * 0.01f);
            ctx.unk0->unk40->unk10 = save[0];
            ctx.unk0->unk40->unk14 = save[1];
            ctx.unk0->unk40->unk18 = save[2];
            if ((code2 & 0xF) == 1 && h2 == ctx.unk0->unk58.y && h2 != h1 && c != 3 && c != 4 && c != 5 &&
                c != 6 && (func_8026D7D8(ctx.unk10, ctx.unk14 - 1, ctx.unk18) & 0xF) != 3 &&
                (func_8026D7D8(ctx.unk10, ctx.unk14 - 1, ctx.unk18) & 0xF) != 4 &&
                (func_8026D7D8(ctx.unk10, ctx.unk14 - 1, ctx.unk18) & 0xF) != 5 &&
                (func_8026D7D8(ctx.unk10, ctx.unk14 - 1, ctx.unk18) & 0xF) != 6) {
                nextX = func_8026D7D8(ctx.unk10 + dirA.unk0, ctx.unk14, ctx.unk18);
                if ((nextX & 0xF) == 1) {
                    res |= 0x41;
                    ctx.unk4 -= ctx.unk1C;
                }
                nextZ = func_8026D7D8(ctx.unk10, ctx.unk14, ctx.unk18 + dirA.unk8);
                if ((nextZ & 0xF) == 1) {
                    res |= 0x42;
                    ctx.unkC -= ctx.unk24;
                }
            }
        }
    }
    if (c == 0xF) {
        nextB = func_8026D7D8(ctx.unk10 + dirB.unk0, ctx.unk14, ctx.unk18 + dirB.unk8);
        if (ctx.unk30(nextB)) {
            ctx.unk4 += dirB.unk0 * 100.0f;
            ctx.unkC += dirB.unk8 * 100.0f;
            res = 0x51;
        } else if (ctx.unk30(func_8026D7D8(ctx.unk10 - dirB.unk0, ctx.unk14, ctx.unk18 - dirB.unk8))) {
            ctx.unk4 -= dirB.unk0 * 100.0f;
            ctx.unkC -= dirB.unk8 * 100.0f;
            res = 0x52;
        }
    }
    if (ctx.unk0->unk68 == 0.0f && ctx.unk0->unk6C == ctx.unk0->unk70 * 2) {
        a = 0.0f;
        b = 0.0f;
        func_8026E6E4(ctx.unk0->unk40, &a, &b);
        if (a != 0.0f) {
            if ((b == 90.0f && dirA.unk0 == -1 && dirB.unk0 == -1) ||
                /* fake: the two `* 1`s flip the bne to v0,t6 with 1 in v0 (header, p5) */
                (b == 270.0f && (dirA.unk0 * 1) == 1 && dirB.unk0 == 1) ||
                (b == 0.0f && dirA.unk8 == -1 && dirB.unk8 == -1) ||
                (b == 180.0f && (dirA.unk8 * 1) == 1 && dirB.unk8 == 1)) {
                newAngle = func_8026EAF8(ctx.unk0);
                ctx.unk8 = newAngle;
                ctx.unk0->unk6C = 0.0f;
            }
        }
    }
    r = res;
    res = 0; /* fake: a dead kill of res loads it into v0 before the stores (header, p7) */
    obj->unk40->unk10 = ctx.unk4;
    obj->unk40->unk14 = ctx.unk8;
    obj->unk40->unk18 = ctx.unkC;
    return r;
}

static void func_8029085C(UnkStruct_802909FC *ctx, f32 angle) {
    f32 a;
    ctx->unk10 = (ctx->unk0->unk40->unk10 + 50.0f) * 0.01f;
    ctx->unk18 = (ctx->unk0->unk40->unk18 + 50.0f) * 0.01f;
    a = ctx->unk8 + angle;
    ctx->unk14 = func_8026EE18(a);
    ctx->unk1C = ctx->unk4 - (s32) (ctx->unk4 * 0.01f) * 100.0f;
    if (ctx->unk4 < -50.0f) {
        ctx->unk1C += 100.0f;
    }
    ctx->unk24 = ctx->unkC - (s32) (ctx->unkC * 0.01f) * 100.0f;
    if (ctx->unkC < -50.0f) {
        ctx->unk24 += 100.0f;
    }
    if (ctx->unk1C >= 50.0f) {
        ctx->unk1C -= 100.0f;
    }
    if (ctx->unk24 >= 50.0f) {
        ctx->unk24 -= 100.0f;
    }
}

void func_80291944(UnkStructA *obj, s32 dir, f32 speed) {
    f32 angle;
    f32 sdir;
    Vec3i d;
    f32 sp;
    f32 cs;
    f32 y0;
    f32 a;
    f32 b;
    f32 a2;
    f32 b2;
    f32 c;
    f32 e;
    f32 h;
    f32 sinA;
    Unk8026DCAC cell;
    Unk8026DCAC prevCell;
    f32 sinB;
    Unk8026DCAC prevCell2;
    Unk8026DCAC cell2;
    f32 g;

    y0 = obj->unk40->unk14;
    func_8028FD88(&d, dir, 0);
    if (dir & 0x20) {
        speed *= 0.707;
    }
    func_8026E6E4(obj->unk40, &angle, &sdir);
    if (obj->unk6C == 0.0f) {
        cs = func_80234408(angle);
        sp = cs * speed;
    } else {
        sp = speed;
    }
    if (angle == 0.0f) {
        obj->unk40->unk10 += d.unk0 * sp;
        obj->unk40->unk18 += d.unk8 * sp;
    } else {
        if ((sdir == 0.0f || sdir == 180.0f) &&
            (dir == 0x40 || dir == 0x20 || dir == 0x60 || dir == 0xC0 || dir == 0xE0 || dir == 0xA0)) {
            obj->unk40->unk10 += d.unk0 * speed;
        } else {
            obj->unk40->unk10 += d.unk0 * sp;
            if (obj->unk68 == 0.0f && obj->unk6C == 0.0f) {
                a = 0.0f;
                b = 0.0f;
                func_8026E6E4(obj->unk40, &a, &b);
                if (a != 0.0f) {
                    if (sdir == 0.0f) {
                        sinA = func_80234434(angle);
                        obj->unk40->unk14 -= d.unk8 * sp * sinA;
                    } else if (sdir == 180.0f) {
                        sinB = func_80234434(angle);
                        obj->unk40->unk14 += d.unk8 * sp * sinB;
                    }
                } else {
                    obj->unk40->unk14 = y0;
                }
            }
            ; /* fake: an empty statement's join block, where sdir is reloaded (header, p3; a compiled-out DEBUG_PRINT would be the same) */
        }
        if ((sdir == 90.0f || sdir == 270.0f) &&
            (dir == 0 || dir == 0x20 || dir == 0xE0 || dir == 0x80 || dir == 0x60 || dir == 0xA0)) {
            obj->unk40->unk18 += d.unk8 * speed;
        } else {
            obj->unk40->unk18 += d.unk8 * sp;
            if (obj->unk68 == 0.0f && obj->unk6C == 0.0f) {
                a2 = 0.0f;
                b2 = 0.0f;
                func_8026E6E4(obj->unk40, &a2, &b2);
                if (a2 != 0.0f) {
                    if (sdir == 90.0f) {
                        obj->unk40->unk14 -= d.unk0 * sp * func_80234434(angle);
                    } else if (sdir == 270.0f) {
                        obj->unk40->unk14 += d.unk0 * sp * func_80234434(angle);
                    }
                } else {
                    obj->unk40->unk14 = y0;
                }
            }
        }
    }
    c = 0.0f;
    e = 0.0f;
    func_8026E6E4(obj->unk40, &c, &e);
    if (obj->unk68 == 0.0f && obj->unk6C == 0.0f) {
        if (angle != 0.0f) {
            obj->unk40->unk14 = func_8026EAF8(obj);
            if (c != 0.0f) {
                h = func_8026E938(obj->unk40);
                if (h != 20000.0f && obj->unk40->unk14 <= h + 100.0f) {
                    obj->unk40->unk14 = h;
                }
            } else {
                h = func_8026E938(obj->unk40);
                if (h != 20000.0f && obj->unk40->unk14 <= obj->unk58.y && obj->unk40->unk14 < h + 8.0f) {
                    obj->unk40->unk14 = h;
                }
            }
        } else if (angle == 0.0f && c != 0.0f) {
            func_8026DCAC(obj->unk40->unk10, obj->unk40->unk14, obj->unk40->unk18, &cell, 2);
            func_8026DCAC(obj->unk58.x, obj->unk58.y, obj->unk58.z, &prevCell, 2);
            if ((e == 0.0f && (cell.i[2] - 1 == prevCell.i[2] || dir == 0x80)) ||
                (e == 90.0f && (cell.i[0] - 1 == prevCell.i[0] || dir == 0x40)) ||
                (e == 180.0f && (cell.i[2] + 1 == prevCell.i[2] || dir == 0)) ||
                (e == 270.0f && (cell.i[0] + 1 == prevCell.i[0] || dir == 0xC0))) {
                obj->unk40->unk14 = func_8026EAF8(obj);
                h = func_8026E938(obj->unk40);
                if (h != 20000.0f && obj->unk40->unk14 <= h + 100.0f) {
                    obj->unk40->unk14 = h;
                }
            }
        }
    } else if (obj->unk6C != 0.0f && angle != 0.0f) {
        g = func_8026EAF8(obj);
        func_8026DCAC(obj->unk40->unk10, obj->unk40->unk14, obj->unk40->unk18, &cell2, 2);
        func_8026DCAC(obj->unk58.x, obj->unk58.y, obj->unk58.z, &prevCell2, 2);
        if (prevCell2.i[0] != cell2.i[0] || prevCell2.i[2] != cell2.i[2]) {
            if (obj->unk40->unk14 < g) {
                obj->unk40->unk14 = g;
            }
        }
    }
}

PORT_RET(void, s32) func_8029217C(UnkStructA *obj, s32 dir, f32 speed, s32 (*cb)(s32)) {
    func_80291944(obj, dir, speed);
    func_80230914(obj);
    PORT_V0(func_802909FC(obj, cb));
PORT_ONLY(return (s32)port_v0;) }

static void func_802921EC(void) {
}
