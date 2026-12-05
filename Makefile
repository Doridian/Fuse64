BASENAME  = bm64
VERSION  := us

VERSIONS  := us eu jp
ifeq ($(filter $(VERSION),$(VERSIONS)),)
$(error Unknown VERSION '$(VERSION)'; expected one of $(VERSIONS))
endif

# asm/ and assets/ hold one version at a time; leftovers from another
# VERSION would link in silently and only show as a sha1 mismatch.
ifneq ($(filter-out clean setup libultra-ref build/libultra_bm64/%,$(or $(MAKECMDGOALS),all)),)
TREE_VERSION := $(shell cat .version 2>/dev/null)
ifneq ($(TREE_VERSION),)
ifneq ($(TREE_VERSION),$(VERSION))
$(error tree holds $(TREE_VERSION) output; run 'make clean' first)
endif
endif
endif

# SHIFT=1 builds into its own directory, so a shifted and a matching build
# sit side by side (tools/shift_check.py compares them)
SHIFT     ?= 0
BUILD_DIR = build/$(VERSION)$(if $(filter-out 0,$(SHIFT)),-shift)
TOOLS_DIR = tools
VENV      = .env
PYTHON    = $(VENV)/bin/python3

CROSS     = mips-linux-gnu-
AS        = $(CROSS)as
LD        = $(CROSS)ld
OBJCOPY   = $(CROSS)objcopy

ASFLAGS   = -EB -mtune=vr4300 -march=vr4300 -mabi=32 -I include

# C (src/): IDO 5.3 through asm-processor, which assembles the GLOBAL_ASM
# functions in place.  A text object is C when src/ has its file
# (tools/layout.py makes it a `c` subsegment).  docs/DECOMPILING.md has the
# loop and the evidence for the flags.
IDO       = $(TOOLS_DIR)/ido/5.3/cc
ASM_PROC  = $(PYTHON) $(TOOLS_DIR)/asm-processor/build.py
VERSION_DEFINE := VERSION_$(shell echo $(VERSION) | tr a-z A-Z)
# include/ultralib last: the game's own C may include ultralib's headers
# (boot_code's scheduler: PR/sched.h, which includes <ultra64.h>)
INCLUDE_CFLAGS := -I include -I include/PR -I src -I include/ultralib
CFLAGS    = -G 0 -Xfullwarn -Xcpluscomm -nostdinc -non_shared -Wab,-r4300_mul \
            -D_LANGUAGE_C -D_FINALROM -D$(VERSION_DEFINE) -woff 649,838,712,807 \
            $(INCLUDE_CFLAGS)
# Hudson's game code: -mips1 (a nop fills every load delay slot it can't
# schedule, and no branch-likely) at -O2.  Overridden per file below.
OPT_FLAGS = -O2
MIPSISET  = -mips1 -32
BASEROM   = baserom.$(VERSION).z64
CONFIG    = $(BASENAME).$(VERSION).yaml
LD_SCRIPT = $(BASENAME).$(VERSION).ld
TARGET    = $(BUILD_DIR)/$(BASENAME).$(VERSION)

# splat writes the linker script; every object it names is built below.
# Paths in it are relative to the repo root and start with build/.
LD_OBJS  := $(shell grep -o 'build/[^ ()]*\.o' $(LD_SCRIPT) 2>/dev/null)
O_FILES  := $(patsubst build/%,$(BUILD_DIR)/%,$(LD_OBJS))

# The code image (tools/layout.py): the ROM below the first archive, then
# every overlay inflated.  The link rebuilds it from asm/ and the bins;
# tools/rom.py builds the ROM from it and the archives in assets/bankNN/.
IMAGE        = $(BUILD_DIR)/code.bin
ARCHIVE_SRCS = $(shell find assets -path 'assets/bank*/*' -type f 2>/dev/null)

# SHIFT=1: every movable module gets SHIFT_PAD bytes of zeros after its entry
# and at the start of its data (tools/ld_fix.py), which proves nothing
# depends on where things are.  Not sha1-checked.
SHIFT_PAD ?= 0x10
ifneq ($(SHIFT),0)
SHIFT_PAD_USED := $(SHIFT_PAD)
else
SHIFT_PAD_USED := 0
endif

# The Hudson LZSS encoder in C (tools/hudson_lzss.py falls back to Python).
LZSS_LIB  = build/tools/libhudson_lzss.so
# a mupen64plus video plugin that counts frames, for tools/emu_ram.py
VICOUNT   = build/tools/m64p_vicount.so
# and an input plugin that plays a script on controller 1
INPUTSCRIPT = build/tools/m64p_inputscript.so

### Targets

default: all

all: verify

# The tools, once per checkout: submodules (the permuter with our speed
# patch, tools/decomp-permuter.patch), the venv, IDO.
setup:
	git submodule update --init --recursive
	git -C tools/decomp-permuter apply --reverse --check $(CURDIR)/tools/decomp-permuter.patch 2>/dev/null || \
		git -C tools/decomp-permuter apply $(CURDIR)/tools/decomp-permuter.patch
	test -d $(VENV) || python3 -m venv $(VENV)
	$(VENV)/bin/pip install -q -r requirements.txt
	$(TOOLS_DIR)/get_ido.sh
	$(MAKE) $(LZSS_LIB)

check: .baserom.$(VERSION).ok

stamp:
	@echo $(VERSION) > .version

# The archives become assets/bankNN/ (checked to rebuild) and the code
# image assets/code.bin, which splat then splits into asm/ and bins.
extract: check stamp $(LZSS_LIB)
	$(PYTHON) $(TOOLS_DIR)/assets.py extract $(VERSION)
	$(PYTHON) $(TOOLS_DIR)/split.py $(VERSION) | grep -v "^File split suggestions" || true
	$(PYTHON) $(TOOLS_DIR)/postsplit.py $(VERSION)
	$(PYTHON) $(TOOLS_DIR)/vermap.py --rename $(VERSION)

# eu's and jp's address maps (tools/vermap.py): regenerate after the ROMs or the tool
# change; needs us's ROM and theirs.  `make extract` for eu and jp renames with them.
vermap:
	$(PYTHON) $(TOOLS_DIR)/vermap.py

# the rebuilt code image, checked against the extracted one
image: $(IMAGE)
	@cmp $(IMAGE) assets/code.bin && echo "$(IMAGE): OK"

verify: $(TARGET).z64
ifeq ($(SHIFT),0)
	@echo "$$(cat $(BASENAME).$(VERSION).sha1)  $<" | sha1sum --check
else
	@$(PYTHON) $(TOOLS_DIR)/n64crc.py $< --check
	@echo "$<: shifted build (SHIFT_PAD=$(SHIFT_PAD)), not sha1-checked"
endif

clean:
	rm -rf asm assets build include/macro.inc
	rm -f *auto.txt $(BASENAME).*.ld .version

### Recipes

$(LZSS_LIB): $(TOOLS_DIR)/src/hudson_lzss.c
	@mkdir -p $(dir $@)
	$(CC) -O2 -shared -fPIC -o $@ $<

$(VICOUNT): $(TOOLS_DIR)/src/m64p_vicount.c
	@mkdir -p $(dir $@)
	$(CC) -O2 -shared -fPIC -o $@ $<

$(INPUTSCRIPT): $(TOOLS_DIR)/src/m64p_inputscript.c
	@mkdir -p $(dir $@)
	$(CC) -O2 -shared -fPIC -o $@ $<

# The shifted build run against the original in mupen64plus (the system's, or
# the unpacked Linux bundle in $M64P_DIR) with tools/inputs/menus.txt on
# controller 1: the same game state at every checkpoint frame.
SHIFT_FRAMES ?= 300,900,1800,3600,6000,10300,12000,18000,24000
# and with tools/inputs/battle.<v>.txt: battle mode, one human and three CPU
# players, several matches.  --expect makes it fail unless the arena
# (ovl_17_01) and the result screen (ovl_0B_07) were loaded at checkpoints.
shift-check: shift-build $(VICOUNT) $(INPUTSCRIPT)
	$(PYTHON) $(TOOLS_DIR)/shift_check.py $(VERSION) --frames $(SHIFT_FRAMES) $(SHIFT_CHECK_FLAGS)
	$(PYTHON) $(TOOLS_DIR)/shift_check.py $(VERSION) \
		--input tools/inputs/battle.$(VERSION).txt --expect ovl_17_01,ovl_0B_07 $(SHIFT_CHECK_FLAGS)

# only the battle run
shift-check-battle: shift-build $(VICOUNT) $(INPUTSCRIPT)
	$(PYTHON) $(TOOLS_DIR)/shift_check.py $(VERSION) \
		--input tools/inputs/battle.$(VERSION).txt --expect ovl_17_01,ovl_0B_07 $(SHIFT_CHECK_FLAGS)

shift-build:
	$(MAKE) VERSION=$(VERSION) SHIFT=0
	$(MAKE) VERSION=$(VERSION) SHIFT=1

# every compressed member decompresses and recompresses to the ROM's bytes
lzss-check: check $(LZSS_LIB)
	$(PYTHON) $(TOOLS_DIR)/lzss_check.py $(BASEROM)

# the NON_MATCHING drafts (nonmatching/, and src/'s -O2 functions under
# #ifdef NON_MATCHING, compiled with -DNON_MATCHING; docs/DECOMPILING.md):
# each still compiles and differs in no more words than recorded; needs the
# linked build's map for the functions already C in src/
nonmatching-check: $(TARGET).elf
	$(PYTHON) $(TOOLS_DIR)/nonmatching.py --check

.baserom.$(VERSION).ok: $(BASEROM)
	@echo "$$(cat $(BASENAME).$(VERSION).sha1)  $<" | sha1sum --check
	@touch $@

$(BUILD_DIR)/%.s.o: %.s
	@mkdir -p $(dir $@)
	$(AS) $(ASFLAGS) -o $@ $<

### Per-file compiler flags (paths under src/; the same in every version)

# main_code's entry (func_80225800): -g (every value goes through the stack,
# and the return is branched to).  So is all of ovl_16_01.
G_C_FILES  := main_code_entry.c overlays/ovl_16_01/ovl_16_01_entry.c overlays/ovl_16_01/2A4DF0.c
# -O3: IDO inlines a file's small functions into their callers there (40FB0:
# func_80226860 holds func_80226818's and func_802267E0's bodies), which
# -O2 never does.  asm-processor can't do -O3 either: these are all C.
O3_C_FILES := 10D0.c 13F0.c 14B0.c 404C0.c 40FB0.c 412F0.c 41FD0.c 426E0.c 45170.c 46300.c 479D0.c 47A80.c 48300.c 48600.c 4DE50.c 4E030.c 4ED50.c 52270.c 530C0.c 53D70.c 54E40.c 5E3F0.c 6BBE0.c 78CA0.c 78F60.c 7B2D0.c 7C4D0.c 7D840.c 80580.c 85A10.c 86680.c 87D80.c 8A7A0.c 926A0.c 93850.c 949A0.c 96540.c 97610.c 995C0.c 9A5F0.c 9BFD0.c 9CAB0.c A1EA0.c A2840.c A4CE0.c A8DE0.c AA580.c ACA00.c AD5B0.c AFBF0.c B11F0.c B6680.c \
              overlays/ovl_09_01/120010.c overlays/ovl_09_02/1219F0.c overlays/ovl_09_03/1234C0.c overlays/ovl_09_04/124F10.c overlays/ovl_0A_01/126950.c overlays/ovl_0A_02/12C630.c overlays/ovl_0A_03/131B30.c overlays/ovl_0A_04/137330.c overlays/ovl_0A_05/13A9F0.c overlays/ovl_0A_06/1412C0.c overlays/ovl_0B_03/14FAB0.c overlays/ovl_0B_04/155D90.c overlays/ovl_0B_05/15D020.c overlays/ovl_0B_06/1607E0.c overlays/ovl_0B_07/167D70.c overlays/ovl_0B_01/1457B0.c overlays/ovl_0B_02/148730.c \
              overlays/ovl_0C_01/16BB60.c overlays/ovl_0C_02/1734E0.c overlays/ovl_0C_03/17A5B0.c overlays/ovl_0C_04/17CC20.c overlays/ovl_0C_05/17F9F0.c overlays/ovl_0C_06/182450.c overlays/ovl_0C_07/1887C0.c overlays/ovl_0C_08/18D110.c overlays/ovl_0C_09/18F6B0.c overlays/ovl_0C_10/194190.c overlays/ovl_0D_01/197800.c overlays/ovl_0D_02/19C2D0.c overlays/ovl_0D_03/1A0CD0.c overlays/ovl_0D_04/1A5E10.c overlays/ovl_0D_05/1A9E30.c overlays/ovl_0D_06/1ACF60.c overlays/ovl_0D_07/1B1510.c overlays/ovl_0E_01/1B4BF0.c overlays/ovl_0E_02/1B88D0.c overlays/ovl_0E_03/1BC030.c overlays/ovl_0E_04/1BFC40.c overlays/ovl_0E_05/1C3B40.c overlays/ovl_0E_09/1CD770.c overlays/ovl_0E_11/1D2C60.c overlays/ovl_0E_12/1D6120.c overlays/ovl_0E_13/1D93D0.c overlays/ovl_0E_15/1DF480.c overlays/ovl_0F_01/1E2D80.c overlays/ovl_0F_02/1E84A0.c overlays/ovl_0F_03/1EE1A0.c overlays/ovl_0F_04/1F2230.c overlays/ovl_0F_05/1F7CA0.c overlays/ovl_0F_06/1FB180.c overlays/ovl_0F_07/1FCAC0.c overlays/ovl_0F_08/1FF8F0.c overlays/ovl_0F_09/202690.c overlays/ovl_0F_10/205890.c overlays/ovl_10_01/209370.c overlays/ovl_10_02/20D660.c overlays/ovl_10_03/210390.c overlays/ovl_10_04/214340.c overlays/ovl_10_05/217050.c overlays/ovl_10_06/21AF30.c overlays/ovl_10_07/222A90.c overlays/ovl_10_08/229610.c overlays/ovl_10_09/22FCD0.c overlays/ovl_10_10/236680.c overlays/ovl_10_11/23A720.c overlays/ovl_10_12/23DDC0.c overlays/ovl_10_13/2439F0.c overlays/ovl_12_01/24B540.c overlays/ovl_12_02/24EA00.c overlays/ovl_12_03/250B70.c overlays/ovl_12_04/253A10.c overlays/ovl_12_05/255A80.c overlays/ovl_12_06/25D670.c overlays/ovl_13_01/2605F0.c overlays/ovl_13_02/2697F0.c overlays/ovl_14_01/274480.c overlays/ovl_14_02/27E920.c overlays/ovl_15_01/28BB90.c overlays/ovl_15_02/296AC0.c \
              overlays/ovl_17_01/2A7080.c overlays/ovl_17_06/2B1100.c overlays/ovl_17_07/2B3940.c overlays/ovl_17_08/2B60C0.c overlays/ovl_17_09/2B8D20.c overlays/ovl_17_10/2BC0B0.c
# -mips2: main_code's objects after its ZeroJump block (branch-likely).
MIPS2_C_FILES := B6680.c
$(foreach f,$(G_C_FILES),$(BUILD_DIR)/src/$(f).o): OPT_FLAGS := -g
$(foreach f,$(O3_C_FILES),$(BUILD_DIR)/src/$(f).o): OPT_FLAGS := -O3
$(foreach f,$(MIPS2_C_FILES),$(BUILD_DIR)/src/$(f).o): MIPSISET := -mips2 -32

# libultra (src/libultra/, docs/LIBULTRA.md): ultralib's headers
# (include/ultralib) and its flags for 2.0I's libultra_rom: -mips2, -O1,
# and -O3 for libaudio, libc and gu.  Its handwritten .s files are
# assembled by IDO too (it schedules them): -O1, -O2 in libc, and -mips3
# for exceptasm.s, as ultralib does.
LIB_CPPFLAGS = -D_MIPS_SZLONG=32 -DF3DEX_GBI -DBUILD_VERSION=VERSION_I \
               '-DBUILD_VERSION_STRING="2.0I"' -non_shared -DNDEBUG -D_FINALROM -D$(VERSION_DEFINE)
LIB_INCLUDE  = -I include/ultralib -I include/ultralib/compiler/ido -I include/ultralib/PR -I src/libultra
LIB_CFLAGS   = -Wab,-r4300_mul -G 0 -nostdinc -Xcpluscomm -fullwarn -woff 516,649,838,712 \
               -D_LANGUAGE_C $(LIB_CPPFLAGS) $(LIB_INCLUDE)
LIB_ASFLAGS  = -Wab,-r4300_mul -G 0 -nostdinc -woff 516,649,838,712 $(LIB_CPPFLAGS) $(LIB_INCLUDE)
LIB_O3_DIRS  = audio libc gu
LIB_AS_MIPS3 = os/exceptasm
# a library .s's optimization and ISA, from its path without the extension
lib_as_flags = $(if $(filter libc/%,$1),-O2,-O1) $(if $(filter $(LIB_AS_MIPS3),$1),-mips3,-mips2) -32
$(BUILD_DIR)/src/libultra/%.o: CFLAGS = $(LIB_CFLAGS)
$(BUILD_DIR)/src/libultra/%.o: INCLUDE_CFLAGS = $(LIB_INCLUDE)
$(BUILD_DIR)/src/libultra/%.o: MIPSISET := -mips2 -32
$(BUILD_DIR)/src/libultra/%.o: OPT_FLAGS := -O1
$(foreach d,$(LIB_O3_DIRS),$(BUILD_DIR)/src/libultra/$(d)/%.o): OPT_FLAGS := -O3

# libmalloc (src/libmalloc/gmalloc.c, docs/LIBMALLOC.md): GNU malloc's
# single-file build, as Hudson compiled it: -g -mips1, STDC_HEADERS and a
# 4 KiB PAGESIZE, with our stub headers for the libc ones it includes.  It
# calls the game's own sbrk, memmove, memcpy and memset (40300.c), which keep
# their address names (memcpy is libultra's in boot_code), so the names are
# mapped here rather than in the file.
MALLOC_INCLUDE = -I src/libmalloc/include -I src/libmalloc
MALLOC_CFLAGS  = -G 0 -Xfullwarn -Xcpluscomm -nostdinc -non_shared -Wab,-r4300_mul \
                 -woff 649,838,712,807 -D_LANGUAGE_C -D$(VERSION_DEFINE) \
                 -DSTDC_HEADERS -DPAGESIZE=0x1000 \
                 -Dsbrk=func_80225B00 -Dmemmove=func_80225BB8 -Dmemcpy=func_80225C44 \
                 -Dmemset=func_80225C7C $(MALLOC_INCLUDE)
$(BUILD_DIR)/src/libmalloc/%.o: CFLAGS = $(MALLOC_CFLAGS)
$(BUILD_DIR)/src/libmalloc/%.o: INCLUDE_CFLAGS = $(MALLOC_INCLUDE)
$(BUILD_DIR)/src/libmalloc/%.o: OPT_FLAGS := -g

# libc's long long helpers are built -O1 -mips3 -32, as in the SDK, and
# relabelled mips2 for ld like exceptasm.s (below).
LIB_MIPS3_C = libc/ll libc/llcvt
$(foreach f,$(LIB_MIPS3_C),$(BUILD_DIR)/src/libultra/$(f).c.o): $(BUILD_DIR)/src/libultra/%.c.o: src/libultra/%.c
	@mkdir -p $(dir $@)
	$(IDO) -c $(LIB_CFLAGS) -O1 -mips3 -32 -o $@ $<
	$(PYTHON) $(TOOLS_DIR)/elf_mips2.py $@
	$(write_deps)

# A library .s is a `hasm` subsegment (tools/layout.py), which the link
# script names asm/libultra/...; it is built from src/libultra/ instead
# of splat's disassembly.  IDO's assembler leaves local undefined symbols
# after the globals, which GNU ld rejects: rewriting the object with strip
# (as ultralib does for a modern ld) and dropping .mdebug fixes that.  And
# ld won't mix a -mips3 object with the -mips2 ones, so it's relabelled
# mips2 (the code is what it is).
$(BUILD_DIR)/asm/libultra/%.s.o: src/libultra/%.s
	@mkdir -p $(dir $@)
	$(IDO) -c $(LIB_ASFLAGS) $(call lib_as_flags,$*) -o $@ $<
	$(CROSS)strip $@ -N __rewrite_the_symbol_table__
	$(OBJCOPY) --remove-section .mdebug $@
	$(PYTHON) $(TOOLS_DIR)/elf_mips2.py $@

# zerojump (its code and its strings) is a `hasm` subsegment as well, built
# from its source in src/ rather than splat's disassembly.
$(BUILD_DIR)/asm/zerojump.s.o: src/zerojump.s
	@mkdir -p $(dir $@)
	$(AS) $(ASFLAGS) -o $@ $<

# The SDK's microcode (src/ucode/, tools/layout.py's UCODE): labels and an
# .incbin of the bytes extract wrote to assets/ucode/.
$(BUILD_DIR)/src/ucode/%.s.o: src/ucode/%.s assets/ucode/%.textbin.bin
	@mkdir -p $(dir $@)
	$(AS) $(ASFLAGS) -o $@ $<

# The library's sources built on their own, as reference objects for
# tools/libmatch.py and gen_symbols.py (docs/LIBULTRA.md, "Workflow"): they
# are a libultra revision like ultralib's builds.  Needs no extract.
LIB_SRCS := $(shell find src/libultra -name '*.c' -o -name '*.s' 2>/dev/null)
LIB_REF  := $(patsubst src/libultra/%,build/libultra_bm64/src/%.o,$(basename $(LIB_SRCS)))
libultra-ref: $(LIB_REF)
build/libultra_bm64/src/%.o: src/libultra/%.c
	@mkdir -p $(dir $@)
	$(IDO) -c $(LIB_CFLAGS) $(if $(filter $(LIB_MIPS3_C),$*),-O1 -mips3,$(if $(filter $(addsuffix /%,$(LIB_O3_DIRS)),$*),-O3,-O1) -mips2) -32 -o $@ $<
build/libultra_bm64/src/%.o: src/libultra/%.s
	@mkdir -p $(dir $@)
	$(IDO) -c $(LIB_ASFLAGS) $(call lib_as_flags,$*) -o $@ $<

# IDO can't write dependency files: the headers come from the host's cpp
# (.d), the .s files the GLOBAL_ASM lines pull in from asm-processor
# (.asmproc.d; re-extracting rewrites them).  Both give every prerequisite
# an empty rule too (as -MP does).
define write_deps
	@cpp -MM -MP -MT $@ $(INCLUDE_CFLAGS) -D_LANGUAGE_C -D_FINALROM -D$(VERSION_DEFINE) $< > $(@:.o=.d) 2>/dev/null || echo "$@: $<" > $(@:.o=.d)
endef

# PERMUTER=1 (tools/permute.sh) shows the plain IDO command.
# A file with GLOBAL_ASM left goes through tools/version_ifs.py (which
# decides the VERSION_* #ifs, so asm-processor only sees the GLOBAL_ASM
# lines this version has a .s for) and then asm-processor (which can't do
# -g with -mips1: such a file has to be all C); the rest IDO compiles as
# they are.  PERMUTER=1 compiles the file as is (the permuter's own
# preprocessing handles #if).
ifndef PERMUTER
$(BUILD_DIR)/%.c.o: %.c
	@mkdir -p $(dir $@)
	@rm -f $(@:.o=.asmproc.d)
	@if grep -q '^ *#pragma  *GLOBAL_ASM' $<; then \
		echo "asm-processor $<"; \
		$(PYTHON) $(TOOLS_DIR)/version_ifs.py $(VERSION_DEFINE) $< -o $(@:.o=.vi.c); \
		$(ASM_PROC) $(IDO) -- $(AS) $(ASFLAGS) -- -c $(CFLAGS) $(OPT_FLAGS) $(MIPSISET) -o $@ $(@:.o=.vi.c); \
	else \
		echo "$(IDO) -c $(CFLAGS) $(OPT_FLAGS) $(MIPSISET) -o $@ $<"; \
		$(IDO) -c $(CFLAGS) $(OPT_FLAGS) $(MIPSISET) -o $@ $<; \
	fi
	$(write_deps)
else
$(BUILD_DIR)/%.c.o: %.c
	$(IDO) -c $(CFLAGS) $(OPT_FLAGS) $(MIPSISET) -o $@ $<
endif

-include $(foreach o,$(filter %.c.o,$(O_FILES)),$(o:.o=.d) $(o:.o=.asmproc.d))

$(BUILD_DIR)/%.bin.o: %.bin
	@mkdir -p $(dir $@)
	$(LD) -r -b binary -o $@ $<

# splat's script, with the fixed ROM positions kept and (SHIFT=1) the
# modules padded (tools/ld_fix.py); it names build/..., and this version's
# objects live in $(BUILD_DIR).
$(BUILD_DIR)/$(BASENAME).ld: $(LD_SCRIPT) $(TOOLS_DIR)/ld_fix.py $(BUILD_DIR)/shift.stamp
	@mkdir -p $(dir $@)
	$(PYTHON) $(TOOLS_DIR)/ld_fix.py $(VERSION) $< $@.tmp --shift $(SHIFT_PAD_USED)
	sed 's|build/|$(BUILD_DIR)/|g' $@.tmp > $@ && rm $@.tmp

$(BUILD_DIR)/shift.stamp: FORCE
	@mkdir -p $(dir $@)
	@if [ "$$(cat $@ 2>/dev/null)" != "$(SHIFT_PAD_USED)" ]; then echo "$(SHIFT_PAD_USED)" > $@; fi

$(TARGET).elf: $(O_FILES) $(BUILD_DIR)/$(BASENAME).ld module_syms_auto.txt undefined_syms_auto.txt undefined_funcs_auto.txt
	$(LD) -T $(BUILD_DIR)/$(BASENAME).ld -T module_syms_auto.txt \
		-T undefined_syms_auto.txt -T undefined_funcs_auto.txt \
		-Map $(TARGET).map --no-check-sections --emit-relocs -o $@

$(IMAGE): $(TARGET).elf
	$(OBJCOPY) -O binary $< $@

$(TARGET).z64: $(IMAGE) $(ARCHIVE_SRCS) $(CONFIG) $(TOOLS_DIR)/rom.py $(TOOLS_DIR)/assets.py $(wildcard $(TOOLS_DIR)/assetlib/*.py) $(TOOLS_DIR)/hudson_lzss.py | $(LZSS_LIB)
	$(PYTHON) $(TOOLS_DIR)/rom.py $(VERSION) --image $(IMAGE) --elf $(TARGET).elf --out $@
	$(PYTHON) $(TOOLS_DIR)/n64crc.py $@

.SECONDARY:
.PHONY: FORCE libultra-ref all image check shift-check shift-check-battle shift-build clean default extract lzss-check nonmatching-check setup stamp verify vermap
# bash from PATH: not every host has /bin/bash (NixOS).
SHELL := $(shell command -v bash) -e -o pipefail
