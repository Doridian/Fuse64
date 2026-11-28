#ifndef PROTO_AD5B0_H
#define PROTO_AD5B0_H

/* src/AD5B0.c's functions that other files call: their one declaration
 * (docs/DECOMPILING.md, "Prototypes"). */

#include "common.h"

/* A slot of the EEPROM save (D_80063000.unk8[3]): 18 blocks of 8 bytes,
 * into which func_802930F8 packs the game's flags and counters in
 * checksummed chunks (96540 reads the name and the nibbles of the
 * Controller Pak file from it). */
typedef struct {
    /* 0x00 */ u8 unk0[4];
    /* 0x04 */ u8 unk4; /* 0x80: in use */
    /* 0x05 */ u8 unk5;
    /* 0x06 */ u8 unk6;
    /* 0x07 */ u8 unk7;
    /* 0x08 */ u8 unk8[8]; /* the name */
    /* 0x10 */ u8 unk10[3];
    /* 0x13 */ u8 unk13;
    /* 0x14 */ u8 unk14;
    /* 0x15 */ u8 unk15[3];
    /* 0x18 */ u8 unk18[6][0x10]; /* func_80294A48's kinds 2-7 */
    /* 0x78 */ u8 unk78[2];
    /* 0x7A */ u8 unk7A[0x16]; /* func_80294A40's counts */
} SaveSlot96540; /* size 0x90 */

/* The EEPROM save image D_80063000 (0x37 blocks of 8 bytes): a header
 * ("BAKU", the revision and the option flags, "Hu", a sum: func_80294D34)
 * and the three slots. */
typedef struct {
    /* 0x00 */ u8 unk0[4];
    /* 0x04 */ u8 unk4; /* the revision (0x1F) and the option flags */
    /* 0x05 */ u8 unk5[3];
    /* 0x08 */ SaveSlot96540 unk8[3];
} UnkStruct_80063000; /* size 0x1B8 */

s32 func_802947AC(void);
s32 func_80294CE8(s32 i);
s32 func_80294E54(void);
s32 func_80295330(s32 i);
void func_80295384(void);
void func_802953B0(void);

#endif
