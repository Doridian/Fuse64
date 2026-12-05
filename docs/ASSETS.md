# Assets

What the archives hold, how the game finds it, and what is known about each
format. This started as phase 5's inventory; the pictures ("Pictures as
PNGs"), the models ("Models as yaml"), the stage maps ("Stage maps as
yaml"), the stored tables ("Stored tables as yaml") and the sound ("Sound
as yaml, WAVs and sequences") are converted to editable files and
rebuilt, the rest is still research. Offsets and addresses are US's
(`NBME`) unless said otherwise; the EU and JP differences are in "US and
EU" and "US and JP" below.

```
tools/inventory.py                  summary per bank (every version)
tools/inventory.py --entries us     one line per entry
tools/inventory.py --csv docs       writes docs/inventory.<v>.csv (us, eu, jp)
tools/inventory.py --check docs     fails if those files are out of date
tools/inventory.py --diff           the entries that differ between us and eu, jp
```

It reads `baserom.<v>.z64` itself (through `tools/assets.py` and
`tools/layout.py`), so it needs no `make extract`, and it takes about three
seconds. Run it with `.env/bin/python3` (it imports `yaml` through
`assets.py`). The classification is by content only, and the heuristics
(the display list scanner above all) are in the file's comments.

## What there is

Everything that is not code is in one archive, **bank 0x18** (`0x300000`,
873 entries, 4.9 MB stored, 10.2 MB inflated). The other 14 archives
(banks 0x09-0x17, 95 overlays and their 14 index entries) are code and are
not looked into: `docs/LAYOUT.md` has them. Outside the archives there is
no asset data: the ROM below 0x120000 is the two code modules, zerojump and
the two tables (the segment size table and the file table, LAYOUT.md,
"Loaders"). The RSP microcode is in main_code's data (`0xBF2F0`, "RSP Gfx
ucode F3DEX.NoN 1.21", ROM `0xBF2F0`).

Counts by class, bank 0x18 (`tools/inventory.py us`):

| class | entries | stored | inflated | what it is |
| --- | ---: | ---: | ---: | --- |
| `model` | 639 | 2.14 MB | 5.03 MB | "64" container with F3DEX display lists (543 kind 0, 69 kind 5, 15 kind 8, 11 kind 6, 1 kind 1) |
| `image` | 129 | 0.50 MB | 1.72 MB | "64" container of pictures: 81 CI4, 31 CI8, 17 RGBA32 |
| `stage_map` | 96 | 0.09 MB | 1.26 MB | the stages' cell maps: layers of 8x8-cell blocks of u16 attributes ("Stage maps") |
| `sound_seq` | 1 | 1.04 MB | 1.04 MB | entry 32, `"S2"`: the music, 47 libaudio compact sequences and an ALBankFile with its waves ("Sound") |
| `sound_wave` | 1 | 1.08 MB | 1.08 MB | entry 33, `"T2"`: the sound effects, a table of 762 entries, 417 ALSounds and their waves, the voice scripts |
| `font` | 2 | 86 KB | 86 KB | entries 71, 72: the text fonts, 16-colour palettes and 256 CI4 glyphs (24x24 and 8x12; "The text fonts") |
| `table` | 3 | 3.8 KB | 3.8 KB | entries 220, 221, 267, stored, read by main_code with the open-file API ("The stored tables") |
| `model_nodl` | 2 | | | entries 79, 472: a "64" container without a display list |

866 entries are Hudson-LZSS (`docs/COMPRESSION.md`); the 7 stored ones are
32, 33, 71, 72, 220, 221, 267. There is nothing else: no separate palette,
vertex or animation entries, no level geometry separate from the models
(the fonts are 71 and 72; the text is in main_code, below).
EU has the same 873 entries in the same classes; JP the first 870 of
them ("US and JP").

## How the game finds an entry

There are four ways, in increasing order of how raw they are.

**1. Overlays** (banks 0x09-0x17) go through the file table: LAYOUT.md,
"Loaders". The overlay loader is `func_8022691C(id)`.

**2. The asset archive's open-file API** (`40FB0.s`, `404C0.s`). The asset
archive is the one the game keeps open: `func_80226860` (called once at
startup) loads the file table and makes `0x300000` the open archive;
`func_802266E8(base)` opens an archive (it reads the 8-byte header,
`0x2008, 0x400`, to `D_8014B000`, and puts the table at `D_802A5300 =
base + 8`); `func_802267E0(n)` and `func_802267B0(a)` switch the open
archive to bank `n` (`n << 17`) or address `a`. An **entry id is the entry
number**: `func_80226604(id, flags)` opens it into one of the open-file
slots (0x14 bytes at `D_8014B808`: `{id, rom address, position, size,
flags}`), `func_8022616C(dst, size, count, handle)` reads from it through a
1 KiB buffer (`D_8014B8A8`, filled by `func_802260A8`), `func_80226304`
reads a byte, `func_80225CCC` seeks, `func_80226368` closes. The id's
high byte is the page of the archive's table (256 entries of 8 bytes, 0x800
bytes), and `func_80225E2C` swaps the right page in. The entry's offset and
size are just the `(offset, size)` pairs of LAYOUT.md.

**3. The asset cache** is how nearly everything is loaded: zerojump module
**0x14**, registered by `func_8026C990` with `D_802A13D0 = { func_8026CE28,
func_8026CCBC }`. Function 0 (call stub `li $t0, 0x1400`, or
`func_8026CE28` directly from main_code) is `get(id)`: it looks `id` up in
a 100-slot cache (`D_800A7F30`, 0x10 bytes per slot: `{id, pointer,
?, reference count}`), and on a miss opens the entry (`func_802267E0(0x18)`,
`func_80226604(id, 1)`), reads the u32 size, allocates it
(`func_802998EC`), and inflates it from the open file with
`func_80292BD0`, the streaming LZSS decoder. It returns the inflated
pointer. Function 1 releases it. So **an entry that goes through the cache
is always LZSS**: that is why the 7 stored entries are the other kind.

**4. Stored entries** are read raw: the sound init `func_8026C77C`
(`86680.s`) opens entries `0x20` and `0x21` (32 and 33), takes the
ROM address from each open file (offset 4) and hands it to the audio
code (`func_802690DC` for 32, `func_80267730` for 33), which reads the
ROM itself. Entries `0xDC` and `0xDD` (220, 221) and `0x10B` (267) are
opened and read with `func_80226604` / `func_8022616C` directly
(`949A0.c`, `9CAB0.c`, `A2840.c`; "The stored tables"). Entries 71 and 72, the fonts, are
read the same way, their id from a variable (`D_802A1A34`, "The text fonts").

Callers with an immediate id (found by scanning the asm for calls of the
cache's `get` with `li $a0, id` just before: 38 call sites in main_code and
the overlays, 9 distinct ids): 25 (call sites 0x80233E08, 0x8023B9CC, 0x802405A4), 62
(0x80242AE8), 63 (0x8023C25C), 304 and 305
(0x8023B0E4, 0x8023CED4, ...; CI4 sprite sheets of 16x16 x 11
and 10x18 x 13, so most likely digits), 600 (overlays 0F_01-0F_04 and 17_09; a CI4
16x16), 814 (0x8025D38C), 831 (0x80295D78; a CI8 215x45
picture), 846 (0x8022DEB0, 0x8023B02C; a CI4 16x16). All the other
ids come from tables or computations (18 of those 38 call sites load the
id from a register or memory). Only 6 of the 95 overlays (0B_02, 0F_01-0F_04,
17_09) call the cache's stub at all; how the others get their models is
open (below).

### Segments

The microcode is **F3DEX 1.21 (NoN)**: `RSP Gfx ucode F3DEX.NoN     1.21
Yoshitaka Yasumoto Nintendo.` at `0xBF2F0`. The commands in the data fit
F3DEX 1.x and not F3DEX2: `G_VTX` is `0x04` with `n << 10 | (16n - 1)`,
`G_TRI1` `0xBF`, `G_TRI2` `0xB1`, `G_ENDDL` `0xB8`, `G_TEXTURE` `0xBB`,
`G_MOVEWORD` `0xBC` with the index in the low byte, `G_SETOTHERMODE_L/H`
`0xB9/0xBA` (`bc00 200a rrggbb00` is a light colour set by MOVEWORD, as
F3DEX 1.x lights are).

The display lists address memory through segments, set by
`G_MOVEWORD G_MW_SEGMENT` (`0xBC000006 | seg << 10`, "`gSPSegment`"):

| segment | what the code puts there |
| --- | --- |
| 0 | 0 |
| 1 | a colour framebuffer: `0x100000 + 0x25800 * n` (320x240x2), set each frame at the start of `func_80227464` (`412F0.s`); the screen-capture textures use it |
| 2 | **the model itself**: the draw code (`func_8022D58C`, `47A80.s`; `func_80297564`, `B11F0.s`) writes `gSPSegment(2, asset pointer)` before each object's display lists. All offsets inside a model (`G_VTX`, `G_SETTIMG`, `G_DL`) are `0x02xxxxxx` and relative to the start of the inflated entry |
| 3..14 | the object's **external textures**: `func_802289C0` (`426E0.s`) walks the object's list of `{texture asset pointer, frame index}` and sets segment 3, 4, ... to `asset + record[frame].offset` (the 12-byte record's second word, below). A model's display list refers to them as `0x03000000` (`G_SETTIMG` and `G_LOADTLUT`) |

36 models use segment 3, 23 segment 4, and a few use up to 14 (entries 60,
73, 377, 389, 639, 663, ...).

## The "64" container

770 entries (all but the 103 above) start with `36 34 00 38`: `"64"` and a
u16 `0x38` (the game builds the same container at run time for screen
captures, `func_802957C0` and `func_80280814`, with magic `0x36340037`;
nothing checks the magic). The header:

| offset | meaning |
| --- | --- |
| 0x00 | `0x36340038` |
| 0x04 | `N`, the number of 12-byte records |
| 0x08 | 4 bytes: `02 02 02 02` in nearly all (0 in a few) |
| 0x0C | `kind` (u32) |
| 0x10 | `N` records of 12 bytes, `{u32 a, u32 offset, u32 b}` |

`kind` selects what the file is. The records are the file's directory;
offsets are from the start of the entry and the data follows the records.

### Images (129 entries)

`kind` is the pixel format: **0x12 CI4** (81 entries), **0x15 CI8** (31),
**0x19 RGBA32** (17), and **0x16 RGBA16** (the run-time screen capture,
never in the ROM). The records come in pairs for CI images: `{w << 16 | h,
offset of the pixel block, 0x1a}` and then `{colours, offset of the
palette, 0x12}`; an RGBA32 file has just the pixel records. The pixel
block is `w * h / 2` (CI4), `w * h` (CI8) or `w * h * 4` (RGBA32) bytes
rounded up to 8 and the palette (16 or 256 RGBA16 colours) follows it. Many
files are several frames of the same size (a sprite sheet: 24x24 x 12, 100x30 x 6, 16x16
x 11, ...), each with its own palette, and `func_802289C0` picks the
frame. Sizes in use: 16x16, 32x32, 64x64, 256 wide backgrounds (256x96,
256x192, 256x288, 256x384, 320x320, 320x240), a few odd pictures (151x19,
174x13, 264x197, 215x45). The RGBA32 files of 32x32 x 1 (12, 61, 511, 676,
...) are single-colour fills, and 35 is a 320x160 fill: probably
placeholders for textures the game draws into (they have one record and
a 0x18-byte header, where the others have 0x10 + 12 N).

### Models (639 entries)

A model is the container's header and records, then display lists, the
vertices, textures and palettes they load, and (for a hierarchy) a node
table, poses and animations. The records are a chain (as in the
pictures, below): each is `{a, offset, type of the next record}`, the
header's `kind` word is the type of record 0, and the last record's third
word is 0, or missing when `N` is odd. So `kind` is only the first
record's type (0 for 543 files, 5, 8, 6 or 1 for the others). The types,
from the code that reads them (`func_8022D58C` and `func_8022D414` in
`47A80.s` draw, `func_8022A6C4` and `func_8022AF1C` in `426E0.s` set up an
object):

| type | `a` | offset points to | read by |
| ---: | --- | --- | --- |
| 0 | 1.0 | a display list | `func_8022D58C`: `gSPSegment(2, file)`, `gSPDisplayList(file + offset)` |
| 5 | 1.0 | a display list, drawn under a pushed matrix that undoes the rotation (`func_8022928C` inverts the 3x3 of the current matrix times `D_802A5418` and drops the translation): a billboard | `func_8022D58C` |
| 6 | 1.0 | a display list, drawn after the code's own `D_8029FCC8` and a `G_SETTILESIZE` from `D_802A2D50` (a moving texture); the next record of another type gets `G_TEXTURE` off and texgen cleared | `func_8022D58C` |
| 8 | 1.0 | a display list, drawn with `G_TEXTURE_GEN` (0x40000) set (an environment map) | `func_8022D58C` |
| 1 | the root node | the node table | `func_8022D414`, recursively |
| 4 | 0 | nothing: the offset is left-over junk (`"0000"`, `"  0 "`, 41, ...) | nobody; it ends the parts before 2, 3, 7 |
| 2 | the number of pose groups | the poses | `func_8022AF1C` |
| 3 | the number of animations | the animations | `func_8022AF1C` |
| 7 | 4 | six u32s: `0x11, 0x13, 0x15, 0x35, 0x33, 0x34` in all 638 | `func_8022AF1C`, only when `a` is 4 |

The `a` of a display list record (1.0) is read by nothing found. An
object (`D_800A0D00`, 0x50 bytes) holds the file (`+0x3C`) and a record
index (`+0x38`); `func_8022A6C4` chooses it: the type 1 record if there is
one, else the first record of a type below 0x10, and with a type 3 record
the object is animated (`func_8022AF1C` builds the animation set,
`func_8022D1D0` its node tree). The ASCII words the inventory saw "in the
directory" are type 4's offsets.

**The node** (0x30 bytes, `func_8022D414` and `func_8022D280`): `s32` the
record to draw (-1: none); `f32[3]` a translation and `f32[3]` a rotation
in degrees, each applied only when not all zero (`func_8029CA80`,
`func_8029C7A8`: the rotation is about Y, then X, then Z, and comes
before the translation, all relative to the parent);
`f32[3]` a scale (1.0 in all 3442 nodes; the animation players set it,
but neither draw, `func_8022D414` static nor `func_8022D980` animated,
reads it);
`s32` the next sibling and `s32` the first child, both relative to the
node's own index (0: none). The table is as long as what the root reaches.
Its values are the **rest pose**: an animated model (`func_8022D1D0`)
copies the tree (`UnkNode`, children in order) and resets every node to
them before each frame's first animation (`func_8022C480`).

**Poses** (type 2, read by `func_8022AF1C`): `a` poses of `{u32 id, u32
m}` and `m` node values `{u32 c, c u32s, f32[9]}`. The `c` u32s are a
**path** to the node: the first is the root (0 in all 5663, not read), each
next one the index of a child among its parent's children (`func_8022C2A4`
and `func_8022BCC8` walk `node = node->children[path[j]]` for j from 1);
in us, 8 values of model 808's poses 42-45 name a child that isn't there
(no clip plays those poses). The nine floats are the node's translation,
rotation (degrees) and scale (1.0 in all 5663), absolute, as in the node
table. The `id` is unused: `func_8022AD98` builds an id-to-index table,
but its only reader, `func_8022CD98`, has no caller; the players take a
pose by its index (the ids repeat in 73, 377, 639, 663 and 668 as if
copied from an earlier pose).

**Animations** (type 3, read by `func_8022AF1C`, set up by
`func_8022C8B8`, played by `func_8022C530`): `a` clips of `{u32 id, u32 m,
u32 length}` and `m` tracks. A clip is picked by its index
(`func_80229E38(obj, clip, slot)`; the id is unused like the poses', its
id-to-index table `D_8029F880` read by nothing). `length` is the clip's
length in frames: `func_8022827C` advances the clip's time by 1.0 each
call and, at `length`, takes it back to the start or (object flag 0x20)
holds it at `length - 0.001`. A track is one of:

- `{0x2F, u32 c, u32 start}` and `c` keys `{u32 pose, u32 frames}`: **key
  poses**. Key `i` starts at the sum of the earlier keys' `frames`; between
  two keys every node either pose names (the other side: the rest pose)
  goes linearly from one to the other (`func_8022C2A4`, `func_8022C09C`):
  translation and scale straight, each rotation angle after taking 360
  off one above 180 (`func_8022BF9C`). The values replace the node's. The
  last key's `frames` is 0 in all 242 tracks, so the track ends on it.
- `{0x30, u32 start, u32 length, u32 c, u32 pose}` and `c` keys `{u32
  frame, f32 weight}`: **a pose's weight over time**, linear between keys
  (`func_8022BE48`, `frame` from the track's start). Each node the pose
  names gets `(pose's value - rest value) * weight` added to its
  translation, rotation and scale (`func_8022BCC8`): an additive pose.
  Weights are not limited to 0..1 (-8 to 450 in us: 212 of the 289
  tracks go outside it).

A track plays from `start` to `start` + its length (the sum of the key
poses' frames, or `length`), in the clip's frames, and does nothing
outside that. In the ROM every `start` is 0 and every track is exactly
as long as its clip (0x30's `length` is the clip's, its first key at 0 and
its last at `length`; a 0x2F's frames add up to it). All tracks of a
clip play in order, and several clips can play at once on one object
(slots of `func_80229E38`; the first slot's resets the nodes to rest,
the others' add to or replace what it left). Lengths are 1 to 1500
frames (60, 30, 75, 120 most often).

Display lists are F3DEX 1.21 and address the model as segment 2: `G_VTX`
loads 16-byte vertices, `G_SETTIMG` + `G_LOADBLOCK` (or `G_LOADTILE`) +
the render tile's `G_SETTILE` a texture (its width is the tile's line,
its height the load's size), `G_SETTIMG` + `G_LOADTLUT` a palette (the
load's count is often 256 while the palette has fewer colours: the load
reads on into what follows, even past the file's end in 279), `G_DL` more
lists. Everything a model holds is reached that way, except 20 KB in 15
files that nothing in the file points at (below, "Models as yaml").

What the scanner finds, over all 639 models (`tools/inventory.py us`):

| | count |
| --- | ---: |
| display lists | 2796 |
| triangles | 60243 |
| vertices (as loaded, `G_VTX` ranges counted once) | 121640 |
| textures embedded in the model | 2038 (CI4 1779, CI8 253, RGBA32 6) |
| palettes embedded | 2092 |
| bytes accounted for (header, display lists, vertices, textures, palettes) | 88.6% |

The textures, from `G_SETTIMG` / `G_SETTILE` / `G_SETTILESIZE` /
`G_LOADBLOCK`: 32x32 CI4 (1472 of them: 16 colours, 512 bytes), 32x32
CI8 (221), 16x16 CI4 (186), 64x64 CI4 (52), and a handful of 16x32,
32x16, 16x8, 32x64, 64x32, 128x32 CI4 and CI8. Palettes are loaded with
`G_LOADTLUT` from inside the model. Vertices are 16 bytes (`Vtx`: x, y, z
s16, flag, s, t, and four bytes of colour or normal) and sit, in the
files looked at, just before the display list that loads them. A
`G_VTX` loads up to 32 (the F3DEX 1.x vertex buffer), and many
display lists set the lights with `G_MOVEWORD(LIGHTCOL)`. The other 11%
is the tail: the node table and
whatever the `{n, offset, 3}` and `{n, offset, 7}` records point at (the
biggest, entries 800 and 639, are 70-80% tail: 800 has 57 KB from 0x68B0 to
0x15AA0 behind a `{0x64, 0x68B0, 3}` record, which is the biggest
candidate for animation data).

Models with no display list: **472** (168 bytes) is an empty hierarchy, a
node table of two nodes that draw nothing (`-1`), the type 4 record and
the six words: a placeholder. **79** (280 bytes) has one record, of type
4 (`{1.0, 0xC8}`), so nothing draws it; at 0xC8 there is a display list in
the older **Fast3D** encoding (`G_VTX` as `04 70 00 80`, the count less one
in bits 20-23; `G_TRI1` indices times 10, `00 00 0a 14`) with its addresses
in segment 0 (raw file offsets: vertices at 0x18 and 0x48). A leftover
from an earlier version of the engine; it stays raw bytes.

### Stage maps (96 entries)

A stage's map: a grid of cells, 100 units on a side, in layers, each cell
a u16 of attributes that the collision, the floor heights and the
objects placed at load read. main_code's 87D80 (`src/87D80.c`, zerojump
module 13) loads one into `D_800B15D8`: a room's overlay calls module
13's function 0 (`func_8026FF64`, stub `0x0D00`) with the map's entry
id, which takes it through the asset cache (`func_8026FC08`), then
places the objects its cells ask for (`func_8026F8B0`). Module 14's
function 0 (`func_8027FC78`, `src/99F40.c`) reads the first layer of
another map into one of six side blocks (`D_800B5F20`), which
`func_8027F9E4`/`func_8027FB18` copy into the stage's map (Blue Resort's
rooms and two Black Fortress ones, below). The format (big-endian):

| offset | size | what the code does with it |
| --- | --- | --- |
| 0x00 | u8 | `n`, the number of layers (1 to 6) |
| 0x01 | 3 x u8 | the map's origin in cells, x, layer, z: every cell's position is offset by it, and the area the lookups allow (`D_800B15D8->unk4`/`unk8`, in blocks) includes it; 0, 0, 0 but in 313 (16, 0, 8) |
| 0x04 | u8 | low 7 bits: the floor below every layer is at `-100 *` that (`func_8026E8B8`, what `func_8026E938` gives below the map); bit 7 (`func_8026E8C8`): 20000.0 there instead |
| 0x05 | | `n` layers |

A layer is `u8 w, u8 h` (its size in blocks of 8x8 cells: 6x4 in all but
nine layers, so 48x32 cells), `u8 unit` (its height in hundreds, which
`func_8026DC74` gives and `func_8026E2B0` adds up into a layer's floor
height; the debug dump `func_8026ECF4` prints it as "Layer Unit"; most
maps' last layer has 255, and 374, 482 and 484 a middle one), then `w * h` blocks of 130 bytes, `{u8 bx, u8 bz, u16
cells[64]}`: the block's place in blocks and its 64 cells row by row, cell
`j` at `x = x0 + 8 bx + j % 8`, `z = z0 + 8 bz + j / 8`. The blocks are in
row order (`bx = i % w`, `bz = i / w`) in every map but 599, whose second
and third layers (4x4 and 4x1 blocks) start at `bx = 1`. The loader fills
a layer with `0x2010` before it reads the blocks, and a lookup outside the
map reads `D_802AFC58` (`0x2010` too). Nothing follows the last layer.
That is the whole file: 307 and 309 have a 4x4 and a 5x4 layer, 313 three
2x2 ones, 599 the offset layers, and every other record is the 3123
bytes of a 6x4 layer (`3 + 24 x 130`).

What the code does with a cell. 87D80 loads and queries the map; the
other modules read cells through `func_8026D7D8` (`0x0D0B` from the
overlays), and the readers below are all of them (`tools/assetlib/bm64stage.py`
has the same list, and the yaml's legend says it for each value):

| bits | what |
| --- | --- |
| `0x000F` | the shape. 0: nothing here (`func_8026E938` and `func_8026E3AC` look a layer down); 1: floor; 3-6: a slope (`func_8026E278`; `func_8026E6E4` turns 3, 4, 5, 6 into 180, 0, 270, 90 degrees and `func_8026DFB8` interpolates the height); 7, 8, 0xC, 0xD: a wall on two sides, +x/+z, +x/-z, -x/+z, -x/-z (AA580's `func_80290498`, the movement); 0xF: solid (and what a cell below the map reads as). 2, 0xA, 0xB: a floor that queues an event for a player on it, 0x50, 0x52, 0x53 (5E3F0, `func_80243824`, once per visit); 9: a floor that costs a player a life (`func_80248148(id, 4)`), sets off a bomb (8A7A0's `func_80275948`) and stops an enemy whose flags have 0x20 (9CAB0's `func_8028456C`) |
| `0x0010` | no random block: `func_8026F8B0` at load (`func_8027DF9C()` blocks of class 0x20) and 97610's refill put them only where the cells they take have none of `0x70`. In 94% of the cells; most of the rest are the floors random blocks may cover |
| `0x0060` | a block of class 0x20, 0x40 or 0x60 (`func_8027DF40`: the room's `D_802B0190[0-2]` makes each class 1 cell, 2 high, 2 x 2 or 2 x 2 x 2): `func_8026F5E8` makes it at load (`func_8026F068`, `func_8027E8EC`) and sets the bits in the cells it takes; set and cleared while playing (`func_8026EEF0`). When it is destroyed, its class is the column of entry 220's rows its item comes from (97610's `func_8027D398`). Players can't enter it (`func_80245150`, unless their flag 0x80 is set), nor enemies without 0x10 in 221's `unk24` |
| `0x0380` | a start, made at load (`func_8026F5E8`): 1 is player 1's (`func_802511EC(0)`, which places a player at the cell); 2-4 are players 2-4's in battle (`D_802AC5D0 & 4`, and when `func_8023A840()->unk0 & 6`), else enemies 0-2; 5-7 enemies 3-5 (story only). Enemy n is `func_80286CA8(n)`: the enemy the room's overlay set up as `D_800BA8E8[n]` (ZeroJump `0x2A00`, `func_80287008(n, record, model)`: 221's record and the model's entry). Each of the ten battle maps has 1-4 once (544: inside its four corners). 0D_02 reads the field for objects of its own |
| `0x1C00` | a trigger, 1-7: a player (5E3F0; 54E40's `func_8023FAA0`), a bomb (8A7A0) or an enemy (9CAB0, with flags 0x20) on the cell calls the room's handler n (`func_8027F858`), which the room's overlay registers with ZeroJump `0x0E02` (0C_01 and 0C_02: 1 and 5; 0C_05: 1 and 2). 23 maps have them: 309, 374, 543, 545, 546, 567-576, 588, 589, 592, 594, 635, 661, 701, 735 |
| `0x2000` | enemies can't enter (9CAB0's `func_8028556C`, whatever their `unk24`). 79 maps |
| `0x4000` | no bombs: 8A7A0's `func_80273A5C` refuses the cell, to a bomb placed there (`func_80273AD4`) and to the two cells in front that `func_80274994` tests, and a player on it doesn't call `func_80274994` (5E3F0). In 307, 309, 313, 320, 323 and 599 |
| `0x8000` | players can't enter: 5E3F0's `func_80245150` (a living player's wall test, with 0xF and 0x60) and 6BBE0's `func_80251AC8`. 48 maps |

`func_8026E608`, whose tests 8 and 0x10 are 0x2000 and 0x8000, is only
called with 0x11 (`func_80245150`). Other readers test only the shape:
4ED50 (a solid cell or `0x2010` above), 48600 (the height above a
column), 6BBE0's walker (`func_80251AC8`: 0xF, 0x60, 0x8000, and the
values 0x10 and `0x2010`), the overlays 0E_01-0E_03 (0xF), 13_02 (1, and
any shape) and 10_06 (sets 0x40 in four cells).

130 different values occur in us. Which map each room loads (the
immediate ids of the overlays' `0x0D00` calls; Blue Resort's rooms and
10_08 load with `0x0D0C`, `func_8026FC08`, and place the objects
themselves; `0x0E00` loads the side maps):

| maps | loaded by |
| --- | --- |
| 307, 309, 862, 313 | the logos and the opening (09_01-09_04; 862 again in 0A_01) |
| 321, 825, 739 | the menus (0A_02: 321 and 825; 0A_03, 0A_04: 825; 0A_05: 739) |
| 588-597 | Green Garden (0C_01-0C_10) |
| 320-325 | Blue Resort (0D_01-0D_06, `0x0D0C`) |
| 400-408, 421-425, 427 | Red Mountain (0E_01-0E_15) |
| 567-570, 572-576 | White Glacier (0F_01-0F_10; 573 in 0F_05 and 0F_07; 577 in 12_06) |
| 481-486, 499, 500, 502-505, 507 | Black Fortress (10_01-10_13; 500 in 10_08, `0x0D0C`) |
| 735-740 | Rainbow Palace (12_01-12_05) |
| 661, 374, 466, 635, 701, 743 | the last bosses (13_01, 13_02, 14_01, 14_02, 15_01, 15_02) |
| 537-546 | the ten battle stages (17_01-17_10) |
| 340-347, 487, 488, 501 | side maps (`0x0E00`: 0D_01, 0D_03-0D_06, 10_06, 10_08) |

(0F_05, 0F_08, 0F_09 and 17_09 make the call in their `statics.h`.) No
constant in main_code or any overlay reaches 311, 368, 571 or 599, so
those four are unused: 571 has 568's and 572's triggers, 599 is the map
with offset layers. 0x170 (368) and 0x23B (571) do occur, as a camera
move and a sound. The ending (16_01) passes `0x234`, 564, which is a
model.

### The stored tables (220, 221, 267)

Three small entries that main_code reads with the open-file API (above),
not through the cache, so they are stored. They are the same bytes in us,
eu and jp. The formats come from their readers; the field names below are
the struct members the code copies them to (`tools/assetlib/bm64table.py`
has the details, "Stored tables as yaml" the editable form).

**Entry 220** (2882 bytes), read whole into a `malloc`'d copy by
`func_8027A640` (`src/949A0.c`), is a **directory and its records**: 64
directory entries of 7 bytes, `{u8 key[3], u16 offset, u16 length}`, ended
by a byte `0x80`, then the records' data, each at `offset` from just after
the `0x80` (each follows the one before; nothing reads `length`). The key
is compared with the low halves of `func_8023A840()`'s `unk4`, `unk8` and
`unkC`, each plus one; the first match is the record used, and with none
every row below stays 0. 54E40's `func_8023D0F8` sets the three from the
room (`D_802AC5D4`): in the story `unk4` is the world (0-5) and `unk8`
the stage in it (0-3), from the room ranges `D_802A04C8[world]`; stages 0
and 2 have several rooms and `unkC` is the room in the stage, stages 1
and 3 one (`unkC` 0). In battle (rooms 0x90-0x99) they are 9, 0 and the
battle stage. So a key is `[world, stage, room]` from 1, and the table
has the story's stages 1 and 3 (Green Garden's five and four rooms are
`[1, 1, 1-5]` and `[1, 3, 1-4]`; Blue Resort's room 0x3B, entered during
its stage 3, counts as that stage's third room, `[2, 3, 3]`; White Glacier's stage 1 has six rooms but
four records) and `[10, 1, 1-10]`, battle's ten stages. A record is:

- items `{u8 c, u8 x, u8 y, u8 z}` up to a byte `0xF8` or `0x88`, and after
  an `0xF8` a second list up to the `0x88`: `func_8027D398`
  (`src/97610.c`) takes the first when `func_8023A840()->unk10` (the
  "mode") is 0, the second otherwise, and an object whose `unk1C` is
  `(x, y, z)` calls `func_8027B828(c, x, y, z)`, which is
  `func_8027AA74(c, ...)` at that cell. The objects are the blocks
  (a map cell's `0x60`), and this runs when one is destroyed (97610), so
  a list item puts item `c` in the block at `(x, layer, z)`;
- `0x88`, then rows `{u8 row, u8 three[3], u8 three[3]}` up to a byte
  `0xF0`: `func_8027A640` copies the second three into `D_802AFE88[row]`
  in mode 0, the first in mode 1, and sets row 9 of each column whose sum
  is at most 100 to 100 minus the sum. An object in neither list calls
  `func_8027B8D4(x, y, z, column)` (column 0, 1, 2 by its `unk1A &
  0x60`), which draws `func_80234248(100)` against the column's running
  sum and calls `func_8027AA74(row, ...)` for the row it lands in (rows 6
  and 9, and none, make nothing). The column is the block's class (its
  cells' `0x60`: 0x20, 0x40, 0x60).

So the lists put given items in given blocks and the rows are each item
kind's percentage in the other blocks, per block class, room and mode.
The mode, `func_8023A840()->unk10`, is a setting kept in the save
(`func_8028A060(3)`, the top bit of a byte AD5B0 reads), 0 in battle;
with 0 the rows' second three and the first list are used, the
enemies are slower (221 below) and the stages' times are
`D_802A0958`'s, not `D_802A09B8`'s.

The item kinds (`func_8027AA74`; what a player who takes one gets is
93850's `func_802797BC`):

| kind | model entry | a player who takes it |
| --- | --- | --- |
| 0 | 18 | the bomb's range one more (`D_800AEDF0[i].unk20`, up to 4, or 7 with the flags 1 or 4) |
| 1 | 19 | a bomb more (`unk1C`, up to 8) |
| 2, 3 | 20, 21 | the player's flag 1, 2 (`unk18`) |
| 4 | 22 | `func_8024512C(i, 2)` (with `D_802AC5D0 & 8`, players 2-4 get `unk14` one more instead) |
| 5 | 23 | one of six effects, for 1200 frames (`func_80279628`) |
| 6 | 24 | one of seven `func_80246F00` calls (`func_80279560`); in battle, the first block destroyed while `func_8027D398`'s test of `func_8023A834()`'s time holds leaves one instead |
| 7, 8 | 30, 31 | one, five more in `func_8023A840()->unk1C`; at 50, `unk18` one more (the count 54E40 starts at 3 and takes one off when the player is lost) |
| 9-44 | 25 | the story's stage flags: flag `0x2C + 20 world + 5 stage + i`, three per stage 0 and 2 (i 0-2) |
| 45-56 | 25 | flag i = 3 of the same stages; 9CAB0 drops the room's one (`D_802A1AF0[world][stage]`) at the 30th, 60th and 90th enemy beaten (at the 99th kinds 4, 8, 8) |
| 57-62, 63-68, 69-74, 75-80 | 26, 27, 28, 29 | flags 2-7, 13-18, 24-29, 35-40 |

Kinds 9-80 are made only while their flag is clear (`func_802791C4`,
`func_8028A36C`), so each is taken once. Flag `0x2C + 20 world + 5
stage + 4` is set when the stage's time beats its target (54E40).

**Entry 221** (820 bytes) is 41 records of 20 bytes, the enemies'
parameters, read by `func_80285A8C` (`src/9CAB0.c`, and inlined in
`src/A1EA0.c`) one at a time: record `i` for the enemy made from
`D_800BA8E8[n]` whose `unk0` is `i` (it seeks to `20 * i`; there is no
count). A room's overlay sets up its enemies, up to six, with ZeroJump
`0x2A00` (`func_80287008(n, record, model)`), mostly from a table of
`{n, record, model}` in its data; the model is an entry id, usually
record + 0xDE (222-262, the 41 models after the tables), but not
always: record 5 has model 847 (0x34F) in Green Garden, records 0x22,
0x23, 0x25 and 0x26 have 0xE0, 0xE2, 0xDE and 0xF5, and Black
Fortress's 10_06 gives record 0xC model 0xE0 as well as 0xEA. The
enemies are placed by the map's `0x380` starts (5-7 and, outside battle,
2-4: enemy n = start - 2) or by the overlay (`0x2A01`, `func_80286CA8`;
`0x2A02`, `func_802867E4`). The record goes into the enemy's
`UnkStruct_80288040`: `u8 unk1F, unk3E, unk3C, unk3D, unk50.b[0], unk1E;
u32 unk24; s16 v` (`unk2C = 2 * v * 0.01`)`; u8 unk1D, unk44, unk6C,
unk6D, unk70, unk74, unk7C, unk7E` (`unk70` and `unk74` become floats).
When `func_8023A840()->unk10` is 0 the code then halves `unk2C`, doubles
`unk3E` and takes one off `unk6D` if it is 2 or more. The last two records
are almost all zero. What 9CAB0 and A2840 do with the fields:

| field | what |
| --- | --- |
| `unk1F` | its movement: `func_80283D9C` makes below 20, 20-39 and 40 up three kinds; 40 doesn't move in state 0; A2840 keeps it aside during an action |
| `unk3E` | frames between its actions (`func_8028456C` counts `unk40` up to it) |
| `unk3C`, `unk3D` | indexes into A2840's action tables (`D_802A1B74[unk3D]`, `D_802A1B8C`, `D_802A1BB0`, `D_802A1BD4[unk3C]`); `unk3D` 0 is none |
| `unk50.b[0]` | the kind of moving object it throws (A8DE0's `func_8028E8A4`, `D_802A1D30[kind]`) |
| `unk1E` | kept aside and set to 10 by A2840's actions; tested by `func_80284B20` and `func_80283DF0` |
| `unk24` | the cells it may enter (`func_8028556C`): bit 1 shape 0, 2 shape 1, 4 shapes 2, 9, 0xA, 0xB, 8 the slopes, 0x10 blocks (`0x60`), 0x20 solid; 0x40 compares the shape with 0x1C00 and never matches; `0x2000` cells never. Most records have 0x46, 0x47 or 0x4F |
| `unk2C` | its speed, `2 * v / 100` a frame (`func_80291944`) |
| `unk1D` | 0-5: `func_802836F0` takes `unk1D % 3`, `func_80283F28` tells 0-2 from 3-5 |
| `unk44` | 0-8: its model's size for `func_80230CB4` (0x60 for 0-3, then 0x50, 0x40, 0x30, 0x20, 0xC0) and its collision flags (`func_802824B4`) |
| `unk6C` | flags: the low 4 bits pick what `func_80284CAC` does on touching an object flagged 0x2000 and 0x400 (0: it returns 4; 1: `func_8028304C(.., 0)`); 0x10 lets `func_8028304C` act; 0x20 makes the trigger cells call their handler and shape 9 stop it |
| `unk6D` | its hit points: `func_80284CAC` takes one off a hit (more for hits flagged 0x2000, 0x4000) and returns 2 at 0 |
| `unk70`, `unk74` | its model's radius and height, in tens (the object's `unk34`, `unk38`) |
| `unk7C`, `unk7E` | the chance in percent that it leaves an item when beaten, and the item's kind (`func_8027AA74`; mostly 60 and 7) |

**Entry 267** (92 bytes) is read whole into a 200-byte stack buffer by
`func_802883B0` (`src/A2840.c`): a u8 count (10, `D_802A1B70`; at most 16,
`D_800BC9F0`'s size), then 9-byte records `{u8 unk0, u8 unk1, s16 x, y,
z, u8 unk2}`, and a zero to make the size even: where an enemy's thrown
object starts. `func_80288C40` (an action, counting its frames in
`unk4C`) takes the first record whose `unk0 + 0xDE` is the enemy's model
entry (`D_800BA8E8[...].unk2`; so `unk0` is a model, not a 221 record).
At frame `unk1` it throws (221's `unk50.b[0]`, A8DE0's `func_8028E8A4`)
from `(x, y, z)`, an offset from the enemy turned by its direction
(`unk50.b[1]`, eight steps of 45 degrees); at frame `unk2` the action
ends (it returns 0). An enemy whose model has no record throws from its
own position on frame 0 and ends with `func_80288C08`.

## Sound (entries 32 and 33, 2.1 MB)

Both are stored and read by Hudson's sound manager (`src/80580.c`, over
libultra's audio library): the sound init `func_8026C77C` (`src/86680.c`)
opens them and passes their ROM addresses to `func_802690DC` (32) and
`func_80267730` (33), and the manager DMAs what it needs
(`func_80269144`). The formats below are its readers'
(`tools/assetlib/bm64sound.py` has them field by field; "Sound as yaml,
WAVs and sequences" the editable form). Offsets are from the entry's
start.

**Entry 32, `S2`, the music** (1,036,512 bytes in us and jp, 1,038,936 in
eu), read by `func_8026A164` (the setup, from `func_8026A754`) and
`func_802691A0` (a sequence and its bank): a `SeqFile`
(`"S2"`, a count of 47, and 47 `{offset, len}`), then per sequence a
`SeqInfo` `{u8 bank, s8 vol, u16 0xFFFF, bankRom, bankLen, table}`: the
`bankArray` index, the volume, and the ALBankFile and `.tbl` it plays
with (all 47: bank 0, the file at 0x470, 0x9448 bytes, the `.tbl` at
0x98B8). Then `0xFF` to 0x470, **libultra's ALBankFile** (`.ctl`, `"B1"`:
3 banks of 126, 4 and 124 program slots, 58 instruments, 165 sounds and
envelopes, 158 waves), its **`.tbl`** (0x98B8-0xE0D28: VADPCM, order 2,
four predictors each), and the **47 sequences**, stored in another order
(the nine 184-byte ones last). They are libaudio's compact sequences
(`ALCSeq`, played by the `ALCSPlayer`, `alCSeqNew` in
`src/libultra/audio/cseq.c`): 16 track offsets and the division (480),
then per track the MIDI events with running status, note-ons carrying
their duration (no note-offs), loop start/end metas (`FF 2E`, `FF 2D`)
and `FE` back-references to earlier bytes of the track (`FE FE` is a
literal `FE`). The `.ctl` is laid out exactly as libultra's instrument
compiler (`ic`) writes one: per instrument in source order, its sounds'
keymaps, envelopes, books, loops and wavetables, then the instrument;
the banks last; everything 8-aligned. Instrument 0 is in no bank (ic
wrote it all the same: a one-sound instrument whose wave is the first
0x10BC bytes of the `.tbl`).

**Entry 33, `T2`, the sound effects** (1,080,664 bytes in us and eu,
1,127,160 in jp), read by `func_80269AFC`: `"T2"`, a count of 762, and
762 8-byte **sound table** entries (`func_8026706C`'s `SndEntry`): a
byte that is the pan (`>= 0`, the next byte the volume) or the top of a
script number (`< 0`: `(b0 & 0x7F) << 8 | b1`), `unkE` (to `SndDef`),
the priority (high nibble) and voice slot (low), the `ALSound` (15 bits;
the top bit sets `SndDef.unkF`) and the rate in Hz (the pitch is
`rate / outputRate`). 645 of the 762 run a script. At `4 + 8n + (4 +
8n) % 8` (the code's own formula) a 0x1C-byte header `{count, rom, len,
table, tableLen, scriptRom, s16 unk18, s16 scriptLen}`; then the
**sounds' block** (0x17F8: 417 `ALSound`s, then per sound, the first
time each is used, its envelope and its wave's loop, book and
`ALWaveTable`; offsets in it are from the block's start, which
`func_80269A84` relocates them by), the **wave data** (0xC028, 187 waves,
jp 189: VADPCM, each 8-aligned, the block padded to `tableLen`) and the
**voice scripts** (0x100258, 31,486 bytes: a u32 offset of a u16 table of
the scripts' offsets, then the bytecode `func_80267A18` runs, 3 bytes
of opcode and wait and then the operands: child sounds, loops, jumps and
settings of the `VoiceScript`'s fields; "The voice scripts as text").

**Entries 71 and 72 are not sound**: they are the text fonts ("The text
fonts", below).

## The text fonts (entries 71 and 72)

9A5F0 draws text into a CI4 picture of its own (`func_80280814` builds a
one-frame "64" file in a malloc'd block, `func_8022A6C4` shows it): it
opens the font entry `D_802A1A34` with the open-file API, takes palette
`arg5` (`func_802807A8`: 32 bytes at `8 + 32 n`) and copies each text
byte's glyph into the picture (`func_80280358`, jp `func_802800B4_jp`).
The glyph size is the code's, not the file's: `func_8028124C(w, h,
entry, flags)` sets it with the entry, 24x24 and entry 71 by default,
8x12 and entry 72 for `func_80281270`'s small text. The file:

| offset | what |
| --- | --- |
| 0x00 | u32 0 (nothing reads it) |
| 0x04 | u32: the glyphs' offset (`func_80280358` reads it first) |
| 0x08 | palettes, 16 RGBA16 colours each, up to the glyphs: 8 in 71, 3 in 72 |
| offset | 256 glyphs of `w * h / 2` bytes (288 and 48), glyph `c` at `offset + c * size` (`func_80280274`) |

A glyph is CI4, two pixels to a byte, with its rows **bottom up**
(`func_80280028` copies the file's row `h - 1 - y` to the picture's row
`y`). Glyph `c` is drawn for the text byte `c` (0 ends the string, 0xFF a
line; "Text" below). The two fonts' encodings differ past the letters:

| codes | 71 (24x24) | 72 (8x12) |
| --- | --- | --- |
| 0x10-0x19, 0x1A-0x33 | 0-9, A-Z | 0-9, A-Z |
| 0x34-0x41 | (empty in 71) | `!"#'*+,-./:=?@` |
| 0x3A-0x53 | a-z | |
| 0x42-0x44 | | `。゛゜` |
| 0x55-0x5F / 0x45-0x4F | small katakana, ヲ, ン | the same |
| 0x60-0xA4 / 0x50-0x94 | katakana アイウ...パピプペポ | the same |
| 0xA5-0xF4 | small hiragana, を, ん, hiragana あいう...ぱぴぷぺぽ | |
| 0xA0-0xB9 | | a-z |
| 0xF6-0xFC | `!?.ー♥/'` | |

Both fonts have the kana in every version. us and eu don't draw them
(`func_80280274`: in 71 codes 0x55-0xF4 become 0xF9, `ー`; in 72 codes
0x42-0x94 become 0x3B, `-`); jp draws every code with its own glyph. jp's
71 differs from us's in two glyphs only (0xFB and 0xFC, `/` and `'`), and
72 is the same: the Japanese glyphs were there all along.

**Widths.** us and eu have a proportional mode (`func_802811F0` and
`func_80280BD0` set `D_802A1A44`): each glyph of 71 is drawn from its
left edge `unk0` for `unk2 - unk0` pixels, from the table `D_802A1630` in
`src/9A5F0.c` (`func_80280358`, `func_80280C08` measures a string with
it). That table is code data, not in the font; jp has no such mode.

## Text and fonts

There is no text in the archive. The game's text is in **main_code's
data** (`0xBA9E8` to `0xBCCA8`): stage and menu names (`Untouchable`,
`Treasure`, `Switches`, `Bridges`, `Artemis`, `Avenger`, `Blizzard`, ...,
`Continue`, `Credits`, `Failure`) and the credits. It is **ASCII minus 0x27**
(`A` is 0x1A, `a` is 0x3A; a space stays 0x20): a custom encoding the
drawing code maps to the font sprites (the mapping was found by decoding
the strings; the digits are 0x10-0x19, and the code that reads them draws
byte `c` with the font's glyph `c`: "The text fonts"). Other text is pictures: entries 304
and 305 (CI4 sprite sheets: 16x16 x 11 and 10x18 x 13) are digits and
symbols, and the large CI4 pictures are screens with their text drawn in
(the 256x96..256x384 backgrounds).

## US and EU

The 873 entries are the same in both versions except **entry 32**: 0xFDA58
bytes in EU against 0xFD0E0 (0x978 longer). Its 47 sub-blocks are the
same except two sequences: number 1 (0x28D0 bytes in US, 0x3150 in EU,
0x880 longer) and number 26 (0xF90, 0x1088, 0xF8 longer). Everything
else, the ALBankFile and the samples, is the same. There is no language
data: the text strings in main_code are identical in both versions (the
only difference is the build date string), and no asset is localised. So
the EU differences are sound (a different arrangement for 50 Hz, or
different music) and code. Three overlays also differ in content only
(bank 0x0B entry 1, bank 0x10 entry 13, bank 0x12 entry 5: same
compressed size), LAYOUT.md.

## US and JP

jp's asset archive (*Baku Bomberman*) has **870 entries**: us's 0-869
under the same numbers, without us's last three (870: a 320x240 CI4
picture, 871: an 88x66 CI8, 872: a 19x11 CI4). 825 of the 870 are the
same as us's (entry 32, the `S2` sequences, is us's, not eu's); 45 differ
(`tools/inventory.py --diff jp`, `docs/inventory.jp.csv`):

- **Pictures with text** (40 entries): 37 (us's `PUSH START` banner,
  151x19, is 137x19 in jp), 40, 49, 53, 54, 55, 67 and the screens with
  their text drawn in (205, 206, 629-632, 654-657, 816-824, 843, 844,
  856-861, 863-868: Japanese captions in kana). Most keep their sizes;
  some frames are a few bytes longer or shorter (a palette or pad).
- **Models** 51 (a textured kind 0 card), 62 and 63 (kind 6, much
  smaller in jp: 96 and 175 triangles against us's 196 and 284;
  probably 3D lettering).
- **Sound**: entry 33 (`T2`, the sound effects) is 1,127,160 bytes
  (us 1,080,664, 46,496 more: two waves and three envelopes more, other
  waves and table entries; Japanese voices, presumably).
- **Fonts**: entry 71 (the big font) differs in two glyphs (0xFB, 0xFC:
  `/` and `'`); 72 is the same. The kana are in us's too ("The text fonts").

In the classes: 126 pictures (79 CI4, 30 CI8, 17 RGBA32; 11 of them with a
model behind them), the same 641 models (639, and 2 without a display
list), 96 stage maps, the same tables.
Every picture and model converts and rebuilds byte for byte as in us
(`tools/test_assets.py --rom jp`).

**Text.** jp's strings are in main_code's data like us's (they start at
`0x8029F8C8`, us `0x802A01E8`), in another one-byte encoding: Latin
letters and digits are us's (ASCII minus 0x27: `VS` is `2F 2C`), and
bytes 0x60-0xFF, which us's text doesn't use, are the Japanese glyphs
(0x0F is where us has a space). us's font pictures (304, 305) are the
same in jp; the glyphs are entries 71 and 72's ("The text fonts"), whose
kana us has too but doesn't draw.

## Evidence and how to check

- Every number above is from `tools/inventory.py` (`docs/inventory.us.csv`
  `.eu.csv` and `.jp.csv`, one row per entry of every bank) or from the code at the
  addresses named. The code's asset path is `40FB0.s`, `404C0.s`,
  `87190.s` (the cache), `AD3D0.s` (the LZSS decoder), `86680.s` (sound
  init), `426E0.s` / `47A80.s` (the segments).
- Display lists: a run of 8-byte words is a display list only if every
  command's arguments are plausible (a `G_VTX` count and size that agree,
  triangle indices even and at most 0x7E, segment numbers 1-15, ...) and
  it holds a vertex load, a triangle or an end. 2796 runs; the model
  entries with none are 79 and 472. The textures check: sizes come out
  as powers of two, the byte counts as `w * h * bpp / 8`, and the palettes
  as 16 or 256 colours.
- Every LZSS entry inflates and recompresses to the ROM's bytes
  (`tools/assets.py extract`, `make lzss-check`).
- The model format: the display list scanner's counts above are the
  inventory's heuristic; bm64model.py walks the display lists from the
  records instead (2689 lists, every command known, every byte placed but
  20 KB) and checks that each file packs back to itself. The numbers in
  "Models" (3442 nodes, 5663 pose parts, 289 + 242 tracks, ...) are from
  parsing all 652 files.

## Open questions

1. **The model format** is answered ("Models" above, "Models as yaml"
   below). Left: what the six words of the type 7 record (`0x11, 0x13,
   0x15, 0x35, 0x33, 0x34` everywhere) select (`func_8022AF1C` copies them
   to the animation set's `+0x00` and `+0x0C`); what the code's own display
   list `D_8029FCC8` does for a type 6 record; what the 20 KB that nothing in
   their files points at are for (textures and palettes in 241, 800, 389,
   ..., most likely swapped in by code); the model-swap table `D_80098C18`
   (five slots of `{count, object, files, record indices}`, `func_802280F4`)
   that `func_8022D58C` draws in place of an object's own record.
2. **Animation** is answered ("Models": **Poses**, **Animations**). A
   pose is absolute translation, rotation (degrees) and scale for the
   nodes its paths name; a 0x2F track steps through key poses
   (`{pose, frames}`), interpolated linearly; a 0x30 track's `z` is a pose
   whose difference from the rest pose it adds with a weight over time;
   `x` is the track's start and `y` its length, in frames. The ids of
   poses and clips are read by nothing that runs. Left: what the clip
   indices the objects ask for (`func_80229E38`'s second argument: 0x13,
   0x14, 0x16, ...) are per model, and why scale is animated but never
   drawn.
3. **Which id is which.** Only 9 ids have immediate callers. The overlays'
   (and main_code's) asset id tables are the next thing to find: a table of
   u16/u32 ids below 873 in the `.data` of an overlay or main_code, indexed
   by a character, a stage, a menu. `docs/inventory.us.csv` gives each
   entry's class, so a table of ids shows what it points at.
4. **Stage maps** are answered ("Stage maps" above, "Stage maps as yaml"
   below), every bit of a cell included: 0x10 keeps random blocks out,
   0x1C00 is a trigger number (the room's handlers), 0x2000, 0x4000 and
   0x8000 keep out enemies, bombs and players, the `0x380` starts place
   the players (`func_802511EC`) and the room's enemies (`func_80286CA8`).
   311, 368, 571 and 599 are loaded by nothing. Left: what each room's
   trigger handlers and its event ids 0x50, 0x52, 0x53 do (overlay code),
   and the gameplay names of the block classes.
5. **The stored tables** 220, 221, 267 are answered ("The stored tables"
   above, "Stored tables as yaml" below): 220's key is world, stage and
   room, its mode the save's setting `func_8028A060(3)`; the item kinds;
   221 is an enemy's parameters, picked by the room's overlay
   (`0x2A00`); 267 where an enemy's thrown objects start, per model.
   Left: what A2840's action tables do per `unk3C`/`unk3D`, 221's
   `unk1D`, `unk1E` and `unk44` past the code they select, the six and
   seven effects of item kinds 5 and 6, and the moving objects' kinds
   (`unk50.b[0]`). Entries 71 and 72 are the fonts ("The text fonts"),
   as PNG sheets ("Fonts as PNG sheets").
6. **Sound** is answered ("Sound" above, "Sound as yaml, WAVs and
   sequences" below): S2 is Hudson's `SeqFile` of compact sequences
   with a per-sequence bank, then the ALBankFile and its `.tbl`; T2 a
   sound table, a header, its own ALSounds and waves, and the voice
   scripts; the waves are VADPCM. Left: the sequences as MIDI (they are
   kept as libaudio's compact sequences), the voice scripts' bytecode
   as text (kept as bytes), and what the table's `unkE` and `unkF` do.
7. **Kinds 1, 4** are answered: the header's `kind` is the first record's
   type, 4 is an end marker, 79 is a Fast3D leftover and 472 an empty
   hierarchy ("Models").
8. **EU's longer sequences** (S2's sequences 1 and 26): what was added.
9. **Unreferenced entries.** Some entries may be used by nothing in the
   code; a complete id table (3) will show it.

## Pictures as PNGs (phase 5, done)

`make extract` turns the 118 picture entries of bank 0x18 into PNGs, and
`make` builds them back into the same bytes (then recompresses the entry);
the other 11 pictures are in front of a model and go with it ("Models as
yaml"):
`tools/assetlib/bm64image.py` is the converter, `tools/assets.py` calls it,
`tools/test_assets.py` tests it (`make`-free; it reads baserom.*.z64 if present).

```
assets/bank18/NNN.img.yaml     the entry's metadata (archive.yaml lists it in place of NNN.bin)
assets/bank18/NNN.png          one frame;  NNN.F.png  frame F of several (366 PNGs in all)
assets/bank18/NNN.rest.bin     the model part of a hybrid, if the model converter can't take it (none)
```

- **CI4 and CI8** are indexed PNGs (4 and 8 bits) with the picture's palette
  in `PLTE` and the alpha bit in `tRNS`. **RGBA32** is an 8-bit RGBA PNG.
  RGBA16 colours widen the way the RDP does (5 bits to 8 by replicating the
  high bits) and narrow by a shift, so a PNG written by the tool reads back
  to the same bytes. Alpha is one bit: 128 and up is opaque.
- **Edit** a pixel or the palette in any editor that keeps an indexed PNG
  (GIMP, Aseprite; not "convert to RGB"), run `make`, and the entry
  changes. Palette entries are the PLTE's, so a CI4 picture can have up to
  16 and a CI8 up to 256; the picture's size is the PNG's. Everything after
  the edited frame moves with its size (offsets and the record table are
  regenerated, 8-aligned), and the archive build already lets an entry grow
  inside its slot.
- **`NNN.img.yaml`** has one line per frame, `{fmt, w, h}`, plus what a PNG
  can't carry, only when it isn't the default: `pad`/`palpad` (the bytes
  after the pixels or the palette, if not zeros up to the next multiple of
  8), `tailnib` (the unused low nibble of the last byte of an odd-sized CI4
  picture), `colours` (a palette shorter than the highest index used),
  `palextra` (palette bytes past 16 or 256 colours), `hdr` (header bytes
  8-11 if not `02 02 02 02`), and `model` for the hybrids.

### What the format turned out to be

Found while converting (the earlier text above is right but incomplete):

- **The records are a chain.** Each record is `{a, offset, type of the next
  record}`, the header's word at 0x0C is the type of record 0, and the last
  record's third word is 0. Types: `0x12` CI4 pixels, `0x15` CI8 pixels,
  `0x19` RGBA32 pixels, `0x16` RGBA16 pixels, `0x1a` a palette. So **the
  file's `kind` is only its first frame's format**: entry 68 mixes CI4 and
  CI8 frames (as do 304, 74-77, 452, ...), and the pair `{w << 16 | h,
  off, 0x1a}, {colours, off, next format}` is just the chain.
- When the record count `N` is odd the last record is 8 bytes and the data
  starts at `align8(0x10 + 12 N - 4)`: that is why the RGBA32 files of one
  frame have the pixels at 0x18 and only `0x10 + 8` bytes of table.
- The palette's count is the real number of colours (5, 6, 15, ...), not 16
  or 256. Pixel indices past it occur (872: indices up to 8 with 5 colours);
  the PNG palette is then padded up to the highest index and `colours`
  keeps 5. Entry 378 has a CI8 palette count of 290 (`palextra`).
- Pixel data is **packed, with no row padding**: 37 (151x19 CI4, "PRESS
  START") reads right only that way, and its odd last nibble is `7`.
  Between the 1435 pixel bytes and the palette it has the leftover text
  `bff 0xff7` (`pad`); 872 has 7 stray bytes after a palette.
- **11 "image" entries are hybrids** (452-458, 512, 803, 808, 838): the
  kind word says CI, the records start as pictures, and then the chain
  continues with `{0x3f800000, offset, ...}` model records, a model whose
  textures are the pictures at the front. The converter makes PNGs of the
  pictures and keeps the model records and its bytes (`NNN.rest.bin`)
  untouched; offsets in those records that point into the rest are stored
  relative to it (`model.rel` in the yaml), so they follow when a picture
  changes size. This was the stopgap until the models were decoded: now
  `tools/assets.py` converts the 11 with bm64model.py (pictures, model and
  display lists in one yaml), and bm64image.py's handling is the fallback.

### Reuse by the PC port

The port loads assets from the user's ROM at startup (`ASSET_INIT`, as in
DozerEncore, a PC port of Blast Corps): it inflates entries with
`tools/hudson_lzss.py`'s algorithm (C in the port) and needs the pictures as texel data, not PNG files. The
converter is written for that: `bm64image.parse(bytes)` gives
`{frames: [{fmt, w, h, pixels, palette}]}` and `pack()` is its inverse, both
pure functions on bytes and plain data with no build-tree knowledge; PNG is
only `write_png`/`read_png`/`dump`/`load`. A port that wants the user's
modded assets can read the same `NNN.img.yaml` + PNGs through `load()`.

## Models as yaml (phase 5, done)

`make extract` turns the 641 model entries of bank 0x18, and the 11 picture
files with a model behind them, into a yaml each and a PNG per texture, and
`make` builds them back into the same bytes: `tools/assetlib/bm64model.py`
is the converter, `tools/assets.py` calls it (an entry it couldn't take
would stay `NNN.bin`: none in us or eu), `tools/test_assets.py` tests it.

```
assets/bank18/NNN.mdl.yaml          the records and the blocks (archive.yaml lists it in place of NNN.bin)
assets/bank18/NNN.tex_XXXX.png      a texture (2202 PNGs in all)
```

**The yaml** has `records`, the chain (`{type, a, at}`), and `blocks`, the
file after the header in order. A block's label is its kind and its
offset in the ROM's file (`dl_06B8`, `vtx_08B8`, `tex_0058`); labels are
names and don't change when a block moves. `at` and every segment 2
address in a display list are a label, or `label+0xN` inside a block. An
address in another segment (3 to 14, the external textures) stays a
number, and so does type 4's junk offset.

| block | in the yaml |
| --- | --- |
| display list | `dl:`, one command per line, `name field=value ...`: `vtx v0=0 n=8 addr=vtx_08B8+0x180`, `tri2 a=0 b=1 c=2 d=2 e=3 f=0`, `settile fmt=ci siz=8b line=4 ...`, `loadtlut tile=7 colours=256`, `settimg fmt=ci siz=16b width=1 addr=tex_0058`, `moveword offset=0x20 index=10 data=0xFFFFFF00`, ... (F3DEX 1.21's opcodes; vertex indices as indices, not doubled; `raw 0xW0 0xW1` for a pair that isn't a known command: none in the ROM) |
| vertices | `vtx:`, one `[x, y, z, flag, s, t, r, g, b, a]` per vertex (r, g, b are a normal on lit models) |
| texture | `{fmt, w, h, pal, owner}` and `NNN.tex_XXXX.png`: CI4/CI8 indexed with their palette, RGBA16/32 as RGBA, as for the pictures |
| palette | `{colours: N}`: N colours, taken from the PLTE of the texture marked `owner` (the first texture drawn with all of it); a palette no texture shows would be a list of RGBA16 hex values (none) |
| node table | `nodes:`, `{draw, pos, rot, scale, next, child}` per node |
| poses | `poses:`, `{id, parts: [{path, pos, rot, scale}]}` per pose: a node's path from the root (child indices) and its translation, rotation (degrees) and scale ("Models", **Poses**) |
| animations | `anims:`, `{id, length, tracks}` per clip; a track is `{tag: 47, start, keys: [[pose, frames]]}` (key poses, each held `frames` to the next) or `{tag: 48, start, length, pose, keys: [[frame, weight]]}` (a pose's weight over time) ("Models", **Animations**) |
| type 7 | `words:`, the six u32s |
| anything else | `raw:` (hex) or `zeros:` (a count) |

Floats are written as YAML floats when they read back to the same bits
(all of them in the ROM), else as hex. Older yaml, from before the poses'
and tracks' fields were understood, called a pose's `path` `words` and a
track's `start`, `length`, `pose` `x`, `y`, `z`; both readers (bm64model.py
and the port's pack.c) still take those names.

For example, model 073's clip 0 (180 frames) is one key pose track,
`keys: [[0, 45], [1, 45], [0, 45], [2, 45], [0, 0]]`: poses 0, 1, 0, 2, 0,
45 frames apart. In poses 0, 1 and 2 the node at `path: [0, 0, 1, 1, 0,
0, 0, 0]` has `rot: [0.0, 0.0, 50.0]` (40 in 1 and 2); 150 in all three
raises that arm, in the intro (retrace 420 of menus.txt) and in stage 1
(retrace 1400), in the port from a pack with that edit (headless
screenshots against the unedited pack's; the pictures differ from
retrace 400 on, where the model is first drawn).

**Layout.** `pack()` puts each block after the one before; a block that
started on a multiple of 8 does so again, with zeros in between (the
ROM's zero gaps before an 8-aligned block are exactly that and aren't
kept; any other gap is a `raw` block). Then it resolves the labels. So a
block can grow or shrink, more vertices, a bigger texture, a longer
display list, and everything after it moves with the references to it.
What stays the editor's job: the commands that load a block (`vtx`'s
`n`, a texture's `loadblock`/`settile`/`settilesize` for another size,
`loadtlut`'s count) and, in the 11 hybrids, a picture record's `a` (`w <<
16 | h`, a colour count).

**How a file is cut** (`parse()`): the records give the display lists,
the node table (as long as what the root reaches), the poses and the
animations (whose shapes give their lengths), the type 7 words and, in
the hybrids, the pictures. Walking every display list (and the ones it
calls) gives the vertex runs (`G_VTX`), the palettes (`G_SETTIMG` +
`G_LOADTLUT`) and the textures (`G_SETTIMG` + `G_LOADBLOCK` or
`G_LOADTILE`, then the render tile's `G_SETTILE`: the width is the tile's
line, or the `G_SETTIMG` width for `G_LOADTILE`, and the height the load's
size; a CI texture's palette is the last `G_LOADTLUT` before it). Loads
of the same kind that overlap or touch are one block (vertex runs, a
smaller load of a texture); a palette is cut where the next block starts.
A block that doesn't decode and encode back to its bytes stays `raw`
(none), and `parse()` fails unless `pack()` gives back the input. In us
and eu: 2689 display lists, 2689 vertex blocks (1.95 MB), 2202 textures
(CI4 1883, CI8 313, RGBA32 6; 1.31 MB), 2196 palettes, 319 node tables,
125 pose and 125 animation blocks, 638 type 7 blocks, and 16 `raw` blocks
(20 KB) in 15 files: 79's Fast3D list ("Models"), and textures with their
palettes that nothing in their file loads (241: 7408 bytes, 800: 7728, 389,
391, 393, 395, 397 and 529: 528 each, 395 and 418: 544, ...).

**Edit** a vertex, a node, a key or a command in the yaml, a texel or a
palette colour in the owner's PNG (an indexed PNG stays indexed), and
`make`. A texture that isn't its palette's owner shows the palette in its
PNG, but its PLTE is ignored (a CI4 texture drawn with colours 16 n and on
of a bigger palette, `settile pal=n`, is never an owner).

### Reuse by the PC port (models)

`parse(bytes)` and `pack(model)` are pure functions on bytes and plain
data, like the pictures': a parsed model has its records, its display lists
as command text (`cmd_words()` gives the words back, with a resolver for
the labels), vertex rows, nodes, poses and animations. A port can draw a
model the way `func_8022D58C` does with any F3DEX 1.x display list
renderer, segment 2 being the inflated file, and animate it from the
decoded poses and tracks as "Models" describes them.

## Stage maps as yaml (phase 5, done)

`make extract` turns the 96 stage maps of bank 0x18 into a yaml each, and
`make` builds them back into the same bytes (then recompresses the entry):
`tools/assetlib/bm64stage.py` is the converter, `tools/assets.py` calls it,
`tools/test_assets.py` tests it (every map in us, eu and jp rebuilds byte
for byte and recompresses to the ROM's bytes; a cell edit changes that
cell's two bytes and nothing else).

```
assets/bank18/NNN.map.yaml     the map (archive.yaml lists it in place of NNN.bin)
```

Each layer is a **grid of one character per cell**, a row per z and a
column per x, with a `legend` from characters to cell values (hex, with a
comment saying what the code does with the value: "Stage maps" above).
544, the eighth battle stage, starts:

```
origin: [0, 0, 0]  # x, layer, z (cells)
depth: 0x86  # low 7 bits: floor at -100 * that; bit 7: at 20000 instead
legend:  # character: cell value
  '.': 0x0010  # low 0 nothing
  '-': 0x0011  # low 1 floor
  '#': 0x001F  # low F solid
  'a': 0xA010  # low 0 nothing, no enemies, no players
  'b': 0x0001  # low 1 floor, random block ok
  'c': 0x0091  # low 1 floor, start: player 1
  'd': 0x0111  # low 1 floor, start: player 2 or enemy 0
  ...
layers:
- unit: 1  # height in 100s
  grid: |
    ...............#################................
    ...............#---------------#................
    ...............#-c-----------e-#................
    ...............#---b-b---b-b---#................
```

- The characters are arbitrary: `_ . - #` are `0x0000`, `0x0010`,
  `0x0011` and `0x001F` wherever they occur, and the other values take
  letters (then digits and punctuation) by how often they occur in the
  map. They are not names.
- **Edit** a character in a grid to any the legend has, or add a line to
  the legend (`'X': 0x0031`) and use it; `make` packs the map again.
  A layer's size is its grid's, in blocks of 8: a grid 8 columns wider or
  8 rows longer is a layer a block bigger (everything after it moves; the
  map's file has no offsets). `at: [bx, bz]` is there when a layer's first
  block isn't at (0, 0) (599); a layer whose blocks aren't in row order
  (none in the ROM) is written as `size` and a list of `blocks`, each with
  its `at` and an 8x8 grid.
- What stays the editor's job: the game's limits. `D_800B15D8` has room
  for 6 layers (more is past it), and a layer's cells live in its 23
  0x82-byte records, so a layer of more than 23 blocks (6x4 is 24) already
  runs into the next layer's on the N64; the port follows it (docs/PORT.md,
  "The scattered layout"). The values the code tests are above; the
  objects a cell places at load (`0x60`, `0x380`) need their overlays'
  code to agree.

An edit seen in play: a legend line `'X': 0x0031` (low 1 and `0x20`)
and a row of `X` along the first row inside 544's arena, bank 0x18
rebuilt with `assets.build_bank` and written over a copy of the us ROM.
The port (the node build, `PORT_WARP=151 --headless --deterministic
--input tools/inputs/battle.us.txt`, screenshots every 250 retraces)
draws the same pictures as with the original ROM until the stage, then a
row of barrels, the objects `0x20` places, along the arena's back edge,
where the original has the open row; the round plays out differently
(the original's ends at retrace 2345, the edited one is still on at
3000).

### Reuse by the PC port (stage maps)

`parse(bytes)` gives `{origin, depth, layers: [{w, h, unit, blocks:
[{at, cells}]}]}` and `pack()` is its inverse; `to_yaml`/`from_yaml` are
the text. The port reads the maps from the ROM through the game's own
loader (`func_8026FC08` through the asset cache), so a ROM with the
rebuilt bank is all it needs to show an edited map; from a resource pack
it builds the map's entry from the yaml itself (port/host/pack.c, "The
pack" below).

## Stored tables as yaml (phase 5, done)

`make extract` turns the three stored tables of bank 0x18 (220, 221, 267)
into a yaml each, and `make` packs them back into the same bytes, stored
as before: `tools/assetlib/bm64table.py` is the converter (its docstring
has the formats, "The stored tables" above the code that reads them),
`tools/assets.py` calls it for those three entry numbers, and
`tools/test_assets.py` tests it (each table rebuilds byte for byte in us,
eu and jp, an edit of a 221 field changes those two bytes only; synthetic
tables of each kind round trip, a field edit changes that field, an item
more moves the 220 records after it, and what the readers can't take is
refused).

```
assets/bank18/220.tbl.yaml     each the table (archive.yaml lists it in place of NNN.raw)
assets/bank18/221.tbl.yaml
assets/bank18/267.tbl.yaml
```

A file's `reader:` names the function whose format it is. The keys are the
struct members the code copies each value to (`unk50_b0` for
`unk50.b[0]`); what the code does with them is in the comments, the
converter's docstring and "The stored tables" above.

```
reader: func_8027A640  # see tools/assetlib/bm64table.py
records:  # in directory order; the first whose key matches is used
# key: [world, stage, room] from 1 (func_8023A840()'s unk4, unk8, unkC
# plus one), 10 for battle; mode0/mode1: [item, x, layer, z]; rows: an
# item kind's percentage per block class (0x20, 0x40, 0x60)
- key: [1, 1, 2]  # world 1, stage 1, room 2
  mode0: [[9, 2, 5, 1], [3, 3, 4, 0x13], [3, 0x2D, 2, 0x16]]
  mode1: [[3, 3, 4, 0x13], [9, 2, 5, 1]]
  rows:
  - {row: 0, mode1: [0, 0, 0], mode0: [0, 0, 50]}
  - {row: 1, mode1: [80, 0, 0], mode0: [90, 0, 50]}
  ...
```

- **220**: a record per key; `mode0` and `mode1` are the two lists of `[c,
  x, y, z]` (a record without the `0xF8` has no `mode1`), `rows` the
  percentage rows, each with its mode 1 and mode 0 columns. The directory's
  offsets and lengths are regenerated, so a list or row more or less just
  moves the records after it. `pack` refuses what the readers would
  misread: a list byte `0x88` (or `0xF8` in `mode0`, which the mode-1 scan
  looks for byte by byte), a row outside 0-9, a key starting `0x80`.
- **221**: a line per record, `{unk1F: 24, ..., unk24: 0x00000046, unk2C:
  140, ...}  # i`, `unk2C` the s16 as stored (the struct gets 2% of it).
  Records can be added at the end (the code has no count).
- **267**: a line per record, `{unk0, unk1, pos: [x, y, z], unk2}`; the
  count is written from the list (at most 16), and the file must stay
  within the reader's 200-byte buffer.
- Every table is padded to an even size with a zero (267 has one, 220 and
  221 are even); other trailing bytes would be a `tail:` in hex (none).

An edit seen in play: every 220 record emptied (no lists, no rows, so row 9
is 100 in every column and `func_8027B8D4` makes nothing), bank 0x18
rebuilt with `assets.build_bank` and written over a copy of the us ROM
(everything after 220 moves; a control copy with the bank rebuilt
unchanged runs identically to the original). The port (the node build,
`PORT_WARP=151 PORT_DIGEST=... --headless --deterministic --input
tools/inputs/battle.us.txt --frames 3000`, screenshots every 500
retraces): the digest is the same as the original's until frame 1608,
when the random generator's draw count first differs; at retrace 2000 the
edited round is already over (the results screen) where the original's is
still on, with 1:50 left.

### Reuse by the PC port (stored tables)

`parse(bytes, reader)` gives `{reader, records, tail}` and `pack()` is its
inverse; `to_yaml`/`from_yaml` are the text; `ENTRIES` maps the entry
numbers to their readers. The port reads the tables from the ROM through
the game's own open-file API, so a ROM with the rebuilt bank is all it
needs; from a resource pack it builds the table from the yaml itself
(port/host/pack.c, "The pack" below).

## Sound as yaml, WAVs and sequences (phase 5, done)

`make extract` turns the two sound entries of bank 0x18 (32 `S2`, 33
`T2`) into a yaml each and a directory of WAVs and sequences, and `make`
packs them back into the same bytes, stored as before:
`tools/assetlib/bm64sound.py` is the converter (its docstring has the
formats, "Sound" above the code that reads them), `tools/assets.py` calls
it for those two entry numbers, and `tools/test_assets.py` tests it (both
rebuild byte for byte in us, eu and jp, through the files; a WAV given
another wave's samples is encoded again; synthetic files of each kind
round trip, an envelope edit changes those four bytes, an edited WAV is
encoded again with its loop's state following, a longer sequence moves
the one after it, a sequence's MIDI file without its chunk gives the
same events and transposed the keys move, an instruction more in the
scripts' text moves the scripts after it, and what the code can't read
is refused). The
game-agnostic parts (libultra's ALBankFile, VADPCM) are where
DozerEncore's `assetlib/audio.py` keeps the `.ctl` and `.tbl` as bytes;
here they are taken apart.

```
assets/bank18/032.snd.yaml           S2: the sequences' list, the ALBankFile
assets/bank18/032.snd/seq_NN.mid     its 47 sequences, as standard MIDI files
assets/bank18/032.snd/wave_NNN.wav   its 158 waves
assets/bank18/033.snd.yaml           T2: the sound table, the sounds
assets/bank18/033.snd/wave_NNN.wav   its 187 waves (jp 189)
assets/bank18/033.snd/scripts.txt    the voice scripts, as text
```

```
kind: S2  # see tools/assetlib/bm64sound.py
pad: 0xFFFF  # SeqInfo's halfword after vol
sequences:  # SeqData and SeqInfo: the sequence (a MIDI file), the bank's index, the volume
- {file: 032.snd/seq_00.mid, bank: 0, vol: 127}  # 0
...
layout: [1, 2, 3, 4, 5, 6, 7, 8, 10, ...]  # the order they are stored in
bankfile:  # the ALBankFile (.ctl) and its .tbl
  banks:  # ALBank; instruments by index, null for an empty slot
  - sampleRate: 32000
    flags: 0
    percussion: 57
    instruments: [2, 1, 3, 5, 6, 7, null, 54, ...]
  instruments:  # ALInstrument; sounds by index
  - {volume: 127, pan: 64, priority: 5, flags: 0, trem: [0, 0, 0, 0], vib: [0, 0, 0, 0], bendRange: 200, sounds: [0]}  # 0
  sounds:  # ALSound; keymap [velocityMin, velocityMax, keyMin, keyMax, keyBase, detune]
  - {envelope: 0, wave: 0, keymap: [1, 127, 0, 127, 84, 0], pan: 64, volume: 127, flags: 0}  # 0
  envelopes:  # ALEnvelope [attackTime, decayTime, releaseTime, attackVolume, decayVolume]
  - [0, 400000, 1000, 127, 80]  # 0
  waves:  # ALWaveTable: the samples, the VADPCM book, the loop (in samples)
  - file: 032.snd/wave_000.wav  # 0
    book: {order: 2, coefs: [-916, -814, ...]}
  ...
    loop: {start: 3990, end: 8508, count: -1}
```

```
kind: T2  # see tools/assetlib/bm64sound.py
table:  # SndEntry: {pan, vol} or {script}; unkE, prio, the ALSound, unkF, the rate (Hz)
- {script: 0, unkE: 0, prio: 97, sound: 0, unkF: 1, rate: 16000}  # 0
- {pan: 64, vol: 127, unkE: 0, prio: 97, sound: 2, unkF: 0, rate: 11025}  # 2
...
unk18: 0
scripts: 033.snd/scripts.txt  # the voice scripts (text)
sounds: ...  envelopes: ...  waves: ...  (as in S2's bankfile)
```

- **The layouts are regenerated.** The `.ctl` is written as ic writes
  one (instruments in list order, each after its sounds, the sounds in
  index order and each after its keymap, envelope and, the first time,
  its wave's book, loop and wavetable; the banks last; 8-aligned), T2's
  sounds' block as Hudson's tool did (the `ALSound`s, then per sound its
  envelope and its wave's loop, book and wavetable the first time each
  is used). The lists are in that order, so an unchanged file packs to
  the same bytes; a record more or less, a longer book or another wave
  just moves what follows, and the pointers, the header's offsets and
  lengths, and every `SeqInfo` are written from it. The waves are in
  the `.tbl` in list order, each 8-aligned. `parse` checks all of this by
  packing again, and fails (the entry stays `NNN.raw`) otherwise.
- **A wave is a WAV**: 16-bit mono, the VADPCM decoded as libultra's
  decoder does (the book's prediction from the two samples before, the
  4-bit residual times the frame's scale, clamped). Its rate is a hint
  for players (S2: the bank's `sampleRate`; T2: the first table entry's
  rate); the game's pitch is the yaml's. The WAV also carries the
  VADPCM it came from in a chunk of its own (`bm64`: the data chunk's
  sha1, then the encoded bytes), so an unedited WAV packs back exactly;
  an editor that saves the file drops the chunk (or the sha1 no longer
  matches) and the wave is encoded again with its own book (each frame
  the predictor and scale nearest to it; zero samples to a frame, a zero
  byte to an even length, as the originals are). A loop's state (the
  decoder's state the loop goes back to) is the decoded frame that holds
  the loop's start, as Hudson's encoder wrote it; the yaml has a `state`
  only for the three loops whose state is not that (one in S2, two in
  T2), and an edited wave's loop takes the derived one. A loop past the
  wave's samples is refused. A new book is not computed (that is SGI's
  `tabledesign`): a wave very unlike the old one may want another
  wave's book in the yaml.
- **A sequence is a MIDI file** ("Sequences as MIDI" below); the yaml
  has its bank and volume and the order they are stored in (one not in
  `layout` goes last; each is 8-aligned).
- **T2's table** is a line per entry: `{pan, vol}` or `{script}` (the
  first byte's sign), then `unkE`, `prio`, `sound` (an index into
  `sounds`), `unkF` (its top bit) and `rate`. The scripts are text ("The
  voice scripts as text" below).
- The instrument no bank points at (S2's instrument 0) is kept in its
  place; wave data before the first wave that nothing points at would be
  `unused:` (none is left once that instrument is found).

An edit heard in the port: S2's wave 2 (instrument 2, program 0 of bank
0; a scan of the sequences' bytes finds program 0 in 23 of the 47) replaced in its WAV by a sine of the
same length, bank 0x18 rebuilt and written over a copy of the us ROM
(the other entries as they are; the same ROM rebuilt without the edit is
byte for byte the original). The port, headless and deterministic
(`--frames 3000 --input tools/inputs/menus.txt --wav`; a native x86-64
build): the sound is the original's sample for sample until 27.56 s
(the first sound is at 10.0 s), and from there on differs (the
difference's RMS 811 against the original's 8155: the instrument is a
sine now).

### Sequences as MIDI

Each of S2's 47 sequences is a standard MIDI file (`seq_NN.mid`, format
1, 480 ticks a quarter note as the sequence has it), written from the
compact sequence as libaudio reads it (`alCSeqNew`,
`__alCSeqGetTrackEvent` in `src/libultra/audio/cseq.c`: the `FE`
back-references followed, running status, a note-on's duration):

- an MTrk per track the sequence has (its 16 tracks are the 16 MIDI
  channels: track N holds channel N's events, track 0 the tempo too);
- a compact note-on (with its duration) is a note-on and a note-off
  (`8n key 40`) that many ticks later; at a tick, the note-offs of
  earlier notes come first;
- the controllers, program changes and pitch bends as they are; the
  tempo `FF 51 03`;
- the loop metas as SGI's MIDI files have them: a loop start `FF 2E 01
  number` (compact `FF 2E number FF`), a loop end `FF 2D 02 count number`
  (compact `FF 2D count count` and the distance back to the loop start,
  computed again); a loop goes back to the most recent loop start of
  its number (all of Hudson's are number 0, count 255 (for ever) or 3);
- each MTrk's end at the compact track's end (or its last note-off, when
  a note outlasts it).

The file also carries the compact sequence in a chunk of its own
(`bm64`: the sha1 of the file before the chunk, then the bytes; MIDI
readers skip chunks they don't know), so an unedited `.mid` packs back
to the same bytes. A file saved by an editor (no chunk, or the file
before it changed) is written from its events as an uncompressed compact
sequence (`midi_to_cseq`, `cseq_write`): an MTrk's channel events go to
their channel's track, its tempo and loop metas and its end to the
track of its first channel event (track 0 if it has none), each track's
events in time (then by MTrk, then in the MTrk's order); a note-off (or
a note-on of velocity 0) ends the earliest note of its key and channel
still on, and a note never ended lasts to its MTrk's end; the delta
times and durations as variable-length numbers, running status (none
after a meta event, as libaudio wants), a `FE` doubled, no
back-references, zeros to 8. System exclusive and the other meta events
(names, time and key signatures) have no place in a compact sequence and
are dropped; a format 2 file, SMPTE time and a loop end without a loop
start before it are refused. Each sequence's MIDI events alone give its
events back (`test_assets.py`), except what a MIDI file can't say: 39 of
the 47 exactly; in the other 8, where two notes of a key overlap and
the earlier one outlasts the later, the first note-off ends the first
note (first in, first out: 18 notes' durations in 4 tracks), a track
that ends before its last note ends (3 tracks) ends with it, and
sequence 6's second loop end (whose distance Hudson's tool wrote over:
it is never reached, the loop before it is for ever) goes back to the
loop start. Written without back-references a sequence is about twice
as long (all 47 in us: 115,640 bytes become 256,472), and all of them
at once still fit the asset bank (290 KB of room in us). The game
allocates its sequence buffer at the longest sequence's length (from
the sound heap, `func_8026A164`).

An edited sequence heard in the port (a native x86-64 build, headless and
deterministic, `--frames 3000 --input tools/inputs/menus.txt --wav`, a
fresh save directory each run, the pack's directory given to the port so
pack.c builds the bank): from us's pack as made, the sound is the ROM's
sample for sample (50 s); with all 47 MIDI files' `bm64` chunks dropped
(every sequence written again from its MIDI events, without
back-references) still the ROM's sample for sample; with sequence 1 (the
menus' music, found by transposing halves) transposed two semitones up
in its MIDI file, the ROM's until 14.44 s (the first sound is at
10.0 s) and different from there on (the difference's RMS 9414 against
the original's 6631).

### The voice scripts as text

T2's scripts (`scripts.txt`) are a line per instruction of
`func_80267A18` (`src/80580.c`), which runs one a frame per voice whose
T2 entry has a script (`func_80268430` starts it): an instruction is the
opcode, a 16-bit wait (frames until the next one runs) and the operands.
In the text, `script N:` is where T2's script table points script N (the
scripts in the file's order; several may point at the same place),
`NAME:` a label (`L0`, `L1`, ... as written), and an instruction is the
op, its operands separated by commas and `wait N` when N is not 0:

```
head: 00000000
script 1:
    vol 127
    pan 64
    fxmix 24
    wait 6
L0:
    vol_add -5 wait 1
    loop 25, L0
    stop
```

| op | opcode | operands | what `func_80267A18` does |
| --- | --- | --- | --- |
| `end` | 0x80 | | the voice and its children stop |
| `stop` | 0x81 | | the script stops, the sound plays on |
| `wait N` | 0x82 | | nothing; N is the instruction's wait |
| `child` | 0x83 | entry (u16) | another T2 entry on a voice of its own, a child (three at most) |
| `loop` | 0x84 | count (u8), label | back to the label `count` more times (`VoiceScript.loop`), then on |
| `jump` | 0x85 | label | |
| `vibrato_set` | 0x88 | mode, rate, depth (u8) | `unk1D` (1: the vibrato runs), `unk1F` (its period is 0x105 minus it), `unk1E` (its depth, a power of 1.031) |
| `vol` / `vol_add` | 0x90 / 0x91 | u8 / s8 | `unk10`, the volume (0-127) |
| `pan` / `pan_add` | 0x98 / 0x99 | u8 / s8 | `unk12`, the pan (0-127) |
| `pan_ramp` | 0x9A | direction (u8), frames (u16) | the pan to 127 (bit 0 set) or to 0 over the frames |
| `pitch` / `pitch_add` | 0xA0 / 0xA1 | s16 | `unkE`, the pitch in cents (at most 1200) |
| `vibrato` | 0xA2 | u8 | the vibrato on (not 0) or off |
| `pitch_slide` | 0xA3 | on (u8), cents, frames (s16) | `unk26` (1: on): the pitch moves by the cents over the frames |
| `fxmix` | 0xA8 | u8 | the voice's FX mix (`alSndpSetFXMix`) |

The file's layout is regenerated: a u32 offset of the table (after the
`head:` bytes: four zeros), the table of u16 offsets (as many as the
highest `script N` plus one; every one must be there), then the
instructions in the text's order; a loop's and a jump's operand is the
label's distance from the instruction. An instruction more or less
moves the scripts after it and their table entries. The scripts are at
most 32,767 bytes (T2's header counts them in an s16: us's are 31,486,
which leaves 1,281; more is refused). Scripts that don't decode this way
would stay `scripts.bin` (none do). An edit heard in the port (as for
the sequences above): `pitch_add 700` at the start of scripts 0-99 (500
bytes more, the scripts after them moved) makes the menus' sound differ
from the first sound on (10.0 s; the difference's RMS 1166 against the
original's 6320).

### Reuse by the PC port (sound)

The port plays the sound from the ROM as the N64 does (the manager DMAs
from the entries' ROM addresses), so a ROM with the rebuilt bank is all
it needs. `parse(bytes)` gives the entry as dicts (`kind` `S2` or `T2`,
the waves' data as bytes), `pack()` is its inverse, `dump`/`load` the
files, `decode`/`encode` the VADPCM. From a resource pack the port builds
the entries itself, the encoder in C (port/host/pack.c, "The pack"
below).

## The pack

A resource pack is the asset archive as these editable files, zipped, made
from the user's ROM by `port/make_pack.py ROM` (it runs `tools/assets.py`'s
`extract_bank` on bank 0x18 and checks that `build_bank` gives the ROM's
bytes back), and Fuse64 plays from it instead of the ROM (docs/PORT.md,
"Resource packs"). Everything in it is the ROM's: it is the user's, never
shipped.

```
pack.yaml           format 1, the version, the ROM's sha1 and size, what goes where (below)
bank18/             make extract's assets/bank18/: archive.yaml, NNN.img.yaml + PNGs,
                    NNN.mdl.yaml + NNN.tex_XXXX.png, NNN.map.yaml, NNN.tbl.yaml,
                    NNN.snd.yaml + NNN.snd/ (WAVs, MIDI files, scripts), NNN.fnt.yaml + NNN.png +
                    NNN.pal.png (the fonts), NNN.bin (inflated), NNN.raw (stored)
rom/head.bin        the ROM below 0x120000 (the code, the two tables), as the ROM has it
rom/bankNN.bin      the overlay archives (0x09-0x17), as the ROM has them
README.txt          a short note for whoever opens the zip
```

`pack.yaml`'s `rom:` lists the ROM in order, each `{at, file}` (bytes as
they are) or `{at, bank}` (an archive built from its directory, its slot
up to the next piece's `at` or `rom_size`); `crc32:` has each archive
entry's CRC-32 as the ROM has it, so that the port can name the entries an
edit changed. us: 3,755 files, 12.5 MB zipped (27 MB unpacked: the
models' yaml and the WAVs), 20 s.

**What the port does with it** (port/host/pack.c, in C, at startup): it
builds each picture and model from its yaml and PNGs exactly as
bm64image.py's and bm64model.py's `load` and `pack` do (the display
lists' text, the vertices, the nodes, the poses, the animations, the
labels resolved after the blocks are laid out), each stage map, stored
table and sound entry from its yaml as bm64stage.py's, bm64table.py's and
bm64sound.py's `from_yaml`/`load` and `pack` do (the grids through the
legend; the 220 directory's offsets regenerated; the .ctl in ic's layout,
T2's sounds' block in Hudson's, an unedited WAV's VADPCM from its `bm64`
chunk and an edited one encoded again with the wave's book, bit for bit
as bm64sound.py's `encode`, its loop's state derived from the new data;
a sequence's compact bytes from its MIDI file's `bm64` chunk, an edited
MIDI file's events written as `cseq_write` writes them; the voice
scripts assembled from their text as `scripts_pack` does), each text font from its yaml, sheet and palettes as bm64font.py's `load`
and `pack` do (the sheet's indices, the rows bottom up again, the glyphs'
offset regenerated),
compresses every LZSS entry with Hudson's encoder
(tools/src/hudson_lzss.c itself), and lays the archive out as assets.py's
`pack_bank` (the table, the entries back to back, the tail, zeros to the
slot's end). From an unmodified ROM's pack the image is the ROM byte for
byte (us, eu and jp; `-v` says so, `PORT_PACK_DUMP=FILE` writes it).
`port/tools/pack_check.py PACK` checks this against the Python: it builds
pack.c alone for the pack's version, and from a copy with an edit of
every kind below, the archive must be `build_bank`'s of the same files.

**Editing:**

| what | how | the game |
| --- | --- | --- |
| a picture | `NNN.png` / `NNN.F.png`: an indexed PNG for CI4 and CI8 (its palette the picture's, up to 16 or 256 colours), any PNG for RGBA32; another size moves what follows it ("Pictures as PNGs") | the entry is rebuilt and compressed again: the game inflates the edited picture |
| a model's texture | `NNN.tex_XXXX.png`, the same; a palette's colours are its owner's PNG's (`owner: true`) | rebuilt the same way |
| a model | `NNN.mdl.yaml`: vertices, display lists, nodes, poses, animations ("Models as yaml") | rebuilt the same way |
| a higher-resolution texture | `NAME.hd.png` beside a picture's or texture's PNG: any PNG k = 2, 3, 4 ... times as wide and high | gl-fast scaled draws it in place of the texture; the game and every other renderer never see it (docs/PORT.md) |
| a stage map | `NNN.map.yaml`: a grid's characters, the legend's lines, a layer's size ("Stage maps as yaml") | rebuilt and compressed again |
| a stored table | `NNN.tbl.yaml`: the records' fields, records added or removed ("Stored tables as yaml") | rebuilt, stored as it is |
| the sound | `NNN.snd.yaml`: instruments, sounds, envelopes, the sound table, loops, books; `NNN.snd/wave_KKK.wav`: any 16-bit mono WAV (its length may change; the rate is only a hint); `NNN.snd/seq_KK.mid`: a standard MIDI file; `NNN.snd/scripts.txt`: the voice scripts ("Sound as yaml, WAVs and sequences") | rebuilt, stored; an edited WAV is encoded to VADPCM with its wave's book (raw16 waves as they are), an edited MIDI file written as a compact sequence, the scripts assembled |
| a text font | `NNN.png`: the glyph sheet, an indexed PNG of indices 0-15, 16 glyphs a row (more rows: more glyphs, up to 256); `NNN.pal.png`: a palette a row (a row more moves the glyphs), with `palettes` in `NNN.fnt.yaml` ("Fonts as PNG sheets") | rebuilt, stored |
| `NNN.bin`, `NNN.raw` | the bytes | compressed again (`.bin`) or as they are |
| `rom/` | not editable | |

Hudson's LZSS is lossless and the encoder exact, so an edited entry is
simply compressed again: its stream has another size and the entries
after it move, which only changes the archive's table (the game finds an
entry through it). The archive has to fit its slot (0x500000; us's
contents leave 290 KB): what doesn't fit is an error that says by how much.
The YAML is read by DozerEncore's parser (port/host/pack_yaml.c): block
and flow style, plain and quoted scalars, comments; PyYAML's output and
what an editor makes of it.

## Fonts as PNG sheets (phase 5, done)

`make extract` turns the two fonts into a PNG sheet each, and `make`
builds them back into the same bytes (stored, as in the ROM):
`tools/assetlib/bm64font.py` is the converter, `tools/assets.py` calls it,
`tools/test_assets.py` tests it.

```
assets/bank18/NNN.fnt.yaml    w, h, the glyph and palette counts, and a chart of the glyphs
assets/bank18/NNN.png         the glyphs, 16 a row: glyph c at column c % 16, row c / 16, upright
assets/bank18/NNN.pal.png     the palettes, an RGBA PNG 16 wide, a palette a row
```

- **The sheet** is an indexed 4-bit PNG (384x384 for 71, 128x192 for 72);
  its PLTE is palette 0, only to view it. Draw with indices 0-15 in an
  editor that keeps them (GIMP, Aseprite); index 0 is transparent in every
  palette. The rows come out upright: the file's bottom-up order is the
  converter's business.
- **The palettes** are `NNN.pal.png`'s rows (RGBA16 widened and narrowed as
  in "Pictures as PNGs"); which one a text uses is the drawing call's
  `arg5`. A row more moves the glyphs, and the glyphs' offset is
  regenerated.
- **`NNN.fnt.yaml`** says `w` and `h` (the code's, `func_8028124C`: changing
  them changes how the file is cut, not how the game reads it), `glyphs`
  (256; the sheet may hold fewer) and `palettes`, with `head`/`tail` when
  the file has them (neither does), and a comment chart of what each code
  shows. The proportional widths (`D_802A1630`) are in `src/9A5F0.c`.
- An edited glyph shows in the port: with `E` and `e` of both fonts made a
  checkerboard (the bank rebuilt by `assets.py`, spliced into a copy of
  the ROM), a headless run of `tools/inputs/menus.txt` draws them in the
  mode select (`Adventure`, `Battle`), the file select (`Select File`,
  `New`, `Erase File`), the world select's `Play Time` and the stage
  intro (`STAGE 1`, `Untouchable Treasure` in the proportional mode,
  `Target Time`), and changes nothing else. All of that is font 71 (in
  several palettes); 72's small text didn't come up on that path.

The port reads the fonts out of the ROM as the N64 does (the open-file
API, `func_80226604`), so a ROM with the rebuilt bank is all it needs; a
resource pack's `NNN.fnt.yaml` is built at startup by `port/host/pack.c`'s
`build_font`, `bm64font.load` + `pack` in C ("The pack"). `parse(bytes,
w, h)` and `pack()` are pure functions on bytes and plain data.

## Not yet

- The ROM link places the bank by its contents' sizes: `rom.py` already packs
  archives from `assets/bankNN/` and refuses a bank that outgrows its
  slot. Bank 0x18's slot is 0x500000 (`0x300000-0x800000`) and US's
  contents end at `0x7B75A4`, so 0x48A5C bytes (290 KB) of room is left; an
  edited asset that grows costs the rest of the archive its position,
  which is fine because only the table of offsets changes (`0x300000`,
  segment 0x18, is hard-coded in `40FB0.s` and nowhere else).
- For the PC port: models need the segment 2/3.. rules, and the display
  lists need a F3DEX 1.x renderer (the same as DozerEncore's if it is
  F3DEX 1.x too); the animation tracks' meaning is known ("Models").
