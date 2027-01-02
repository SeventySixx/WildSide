# Research log

Convention: every claim is tagged **VERIFIED (source/method)** or **UNVERIFIED**. Nothing here has
been verified yet against primary sources; the Mega Drive facts below are general background
knowledge recorded at project start and must be confirmed before the engine relies on them.

## Mega Drive hardware (background) — all UNVERIFIED
- CPU Motorola 68000 ~7.67 MHz (game logic); Zilog Z80 ~3.58 MHz (typically audio driver).
- VDP: two scroll planes (A/B) + window plane, 8×8 4bpp tiles, 4 palette lines × 16 colours
  (colour 0 transparent), 9-bit colour, per-cell/per-line scroll, up to 80 sprites (64 in 256-px mode)
  with per-line limits, 320×224 (NTSC) or 256×224.
- Audio: Yamaha YM2612 (6-ch FM) + SN76489 (PSG).
- Engine consequence (decision, not a fact about the hardware): we do not emulate these chips;
  we model palette/tilemap/sprite concepts in software.

## Kid Chameleon (reference game) — all UNVERIFIED
- Level format, compression, physics constants, enemy AI, transformation ("mask") behaviour:
  unknown until analysed in Ghidra / MAME debugger (Phase 5).

## Local resources
- ROM dump (user-provided, not in repo): `<PROJECT_ROOT>\resources\Kid Chameleon (USA, Europe).md`,
  1,048,576 bytes (size VERIFIED via directory listing; content not yet inspected).
- Ghidra 12.2: `<TOOLS_DIR>\ghidra_12.2_PUBLIC` (JDK 25 at `<TOOLS_DIR>\jdk-25`). Genesis loader installed and
  **VERIFIED** (headless import of the ROM, 2026-12-20): loader "Sega Mega Drive / Genesis Loader", default language
  `68000:BE:32:MC68020` (the loader's choice; we import with `-processor 68000:BE:32:default`, which works),
  blocks ROM 0x000000–0x0FFFFF, Z80 0xA00000, I/O 0xA10000.., VDP 0xC00000, RAM 0xFF0000; exception-vector
  symbols created; 63 functions found without running auto-analysis. See `docs/public/TOOLS.md`.
- MAME (has a 68000 debugger and genesis driver): a local MAME install — not yet tested.
- Schematics folder: a local folder of Mega Drive schematics — not yet opened.

## Open questions
1. ~~Which Ghidra Genesis loader works with Ghidra 12.2?~~ Answered: lab313ru/ghidra_sega_ldr, locally rebuilt.
2. Is MAME's debugger sufficient, or do we want BlastEm/Exodus for VRAM/CRAM/sprite inspection?
3. Real VDP DAC levels (current palette scaling is a linear approximation).

## Ghidra project (VERIFIED 2026-12-20)
- Persistent project outside the repo: `<PROJECT_ROOT>\ghidra\` (project `KidChameleon`,
  program `Kid Chameleon USA - Europe.md`), language `68000:BE:32:default`, full default auto-analysis run.
- Numbers after auto-analysis: 391 functions, 16,260 instructions, 533 symbols, ROM block 1,048,576 bytes.
  Most of the 1 MiB is therefore data (graphics, levels, music), probably partly compressed — UNVERIFIED.
- Decompiler warnings like "Unable to read bytes at ram:24cc0000" come from pointers into unmapped space;
  probably benign (data misread as code or computed addresses), not yet investigated.

## Boot, interrupts and main loop (found 2026-12-20; all VERIFIED by reading the disassembly in Ghidra
## unless marked otherwise. Interpretations of purpose are marked UNVERIFIED.)

**ROM header (0x100–0x1FF), read directly:** "SEGA MEGA DRIVE", copyright 1991 DEC, title "KID CHAMELEON"
(domestic and overseas), serial `GM MK-1010 -00`, regions `JUE`.

**Vectors:** initial SSP = `0xFFFFF7FE`; reset = `0x0004B0`. The standard exception vectors point to tiny stubs
at `0x2D2`–`0x480`. Only two interrupts are really used:

| Vector | Handler | What it does (VERIFIED) |
|---|---|---|
| Level 6 (V-Int) | `0x000488` | increments the 32-bit counter at `0xFFFFF806`; sets the byte flag `0xFFFFF80A` to `0xFF`; `rte`. Nothing else: no DMA, no drawing in the interrupt. |
| Level 4 (H-Int) | `0x000492` | rewrites the interrupt mask in the *stacked* SR to 5 and returns, so after the first H-Int only level-6 can interrupt. |

**Reset path:** `0x4B0` is the standard Sega boot sequence (TMSS check, VDP/Z80/PSG setup, RAM clear) and then
jumps to `0x5AA` (VERIFIED). `0x5AA` (VERIFIED, purpose of each step UNVERIFIED for details): sets SP=`0xFFFFF7FE`,
initialises the controller ports, writes a table of VDP registers, **clears all of work RAM at
`0xFFFF0000–0xFFFFFFFF` except the long at `0xFFFFFDC8`** (saved and restored; reset to 0 if > 5 — looks like a
value that survives soft resets), clears VRAM and VSRAM, calls `0xE1324`, `0x20C` and `0x21C` (UNVERIFIED: probably
sound/Z80 setup), initialises many game variables in `0xFFFFFBC8–0xFFFFFD26`, then enters the main loop.

**Main loop at `0x738`** (VERIFIED): each pass waits for the next V-Int (`0x93A`), then calls the handler of the
current game state (the word at `0xFFFFFBCA`, always a multiple of 4) through the jump table at `0x746`.
- `0x93A`: clears the flag `0xFFFFF80A`, spins until the V-Int sets it, then if the byte `0xFFFFFC80` is non-zero
  busy-waits ~1,250 `dbf` iterations (UNVERIFIED guess: a deliberate slowdown/PAL-timing compensation).
- Game-state variable: **`0xFFFFFBCA`** (word). Values written elsewhere: `0x00, 0x04, 0x08, 0x10, 0x14, 0x20,
  0x24, 0x28, 0x2C`. The table at `0x746` has 12 definite entries (states `0x00–0x2C`) and a probable 13th at
  `0x776` (state `0x30`, UNVERIFIED if reachable). Targets: states `0x00,04,08,18,1C,20,24,28,2C` -> `0x77A`;
  states `0x0C,0x10` -> `0x7C8`; state `0x14` and `0x30` -> `0x7A6`. (Table decoded by hand from the words;
  re-check in Ghidra before relying on it.)
- `0x77A` is a shared per-frame routine that calls about ten subroutines (`0x956`, `0x970`, `0xA5C`, `0x2FFDC`,
  `0x1596`, `0xE12`, `0x1444`, `0xB6C`, `0x1492`, `0x14C0`). Because most states share it, the state is also
  consulted inside subroutines (e.g. compares against `0x24`, `0x28`, `0x10` at `0x1C250`, `0x1C258`, `0x3681A`).
  Next step: name those subroutines (input, sprites, objects, scrolling...).
- The only readers of the V-Int counter `0xFFFFF806` besides the handler are three byte reads in `0x1D84A–0x1D8E4`
  (UNVERIFIED: likely pseudo-random numbers taken from the frame counter).

**Consequence for the engine design (hypothesis):** the original is a polled single-threaded loop locked to V-Int
with a coarse state machine — it maps naturally onto our fixed 60 Hz `world_step`.

## The per-frame routine at 0x77A (found 2026-12-20)
Tags: VERIFIED = read directly in the disassembly; DECODED = VDP/controller register values decoded by hand with
background hardware knowledge (itself UNVERIFIED against a manual); UNVERIFIED = interpretation.

**Fixed-address call table.** `0x200-0x2FF` is a table of 4-byte `jmp` stubs to internal routines (e.g. `0x210` -> wait
V-Int `0x93A`, `0x218` -> `0x970`, `0x230` -> `0xA5C`, `0x288` -> `0x11B6`). Code calls the stubs, not the routines.
`0xE1300-0xE13xx` is a second stub table in the far ROM area (sound/Z80 side, UNVERIFIED). VERIFIED.

**Order of work each frame (state-independent part, `0x77A`):** `0x956` short busy-wait -> `0x970` palette upload ->
`0xA5C` sprite/VRAM-list upload -> `0x2FFDC` (far, not yet read) -> `0x1596` queued small VRAM writes ->
`0xE12` task scheduler -> `0x1444` object motion/animation -> `0xB6C` controller input -> `0x1492` per-object draw
pass -> `0x14C0` (not yet read).

**Video uploads happen in the main loop right after the V-Int wake-up, not in the interrupt.** (VERIFIED order.)
- `0x970` (skipped if byte `0xFFFFF890` != 0): requests the Z80 bus (`0xE1304` writes `0x100` to `0xA11100` and polls
  bit 0 - VERIFIED), programs a 68k->VDP DMA and releases the bus. DECODED: 64 words from RAM `0xFF4E58` to CRAM
  address 0, i.e. the whole 64-colour palette, from a RAM palette buffer. The VDP command long is staged in RAM
  (`0xFFFFF800`) and written as two words (known idiom).
- `0xA5C` (does nothing if the long at `0xFFFFF832` is `0xFFFF0000`): DECODED: DMA of 0x140 words (640 bytes = 80
  sprites x 8 bytes, UNVERIFIED that it is the sprite table) from RAM `0xFF0000` to VRAM `0x1000`; then
  a queue at RAM `0xFF0500` is processed (UNVERIFIED purpose).
- `0x1596`: walks a table at RAM `0xFFFF43BC` writing VDP commands + 32-bit data (small tile/VRAM updates).

**Objects are cooperative tasks with their own scripts (the key architectural finding).**
- `0xE12` (task scheduler, VERIFIED): head pointer at `0xFFFFF842`; each node is linked via a next-pointer at +0.
  Per node: word counter at +8 is decremented; at zero the scheduler stores the node in `0xFFFFF846`, **restores
  registers D0-D3/A0-A3 from the node (+0x16..)**, restores the stack pointer saved in `0xFFFFF84C` and **jumps to the
  resume address stored at +4**. So every task is a coroutine: (delay counter, resume address, saved registers).
  A global pause byte `0xFFFFFA2A` plus a per-node byte at +0x10 gate the update (every 4th frame while set).
- `0x1444` (VERIFIED): second list, head at `0xFFFFF858`, nodes in A3. Per node, `0x1120`: if byte +0x14 is set,
  adds the long at +0x26 to the long at +0x1A and the long at +0x2A to the long at +0x1E (**position += velocity,
  32-bit each**; 16.16 format is a UNVERIFIED guess). `0x113E`: if byte +0x15 is set, reads a bytecode stream pointed
  to by +0x2E with a frame timer at +0x32; each opcode byte indexes a table of handler addresses at `0x1176`
  (**animation/script bytecode interpreter**). Both are skipped while byte `0xFFFFF80B` is set.
- `0x1492` (VERIFIED structure): walks the same list calling the routine at `0x11B6` (via stub `0x288`) with output
  pointers kept in `0xFFFFF832`/`0xFFFFF838` (+ counter `0xFFFFF83C` = 0x625). UNVERIFIED: this builds the sprite
  list that `0xA5C` uploads on the next frame.

**Input (`0xB6C`, VERIFIED pattern):** reads the controller ports `0xA10003` (pad 1) and `0xA10005` (pad 2) with the
standard two-phase TH read (`0xCAA`/`0xCCE`), inverts to active-high, stores into `0xFFFFF80C...` and keeps the
previous state in `0xFFFFF80D/E`, `0xFFFFF810/811`. It can also take the pad state from `0xFFFFF812/813` when
`0xFFFFFDC8`/`0xFFFFFC39` are set (UNVERIFIED: probably demo/attract playback).

**Implication for our engine (for discussion, no change made):** the original entity model is "linked list of
nodes with 32-bit position/velocity + animation bytecode + coroutine task". Our data-driven entity design should be
able to express (a) fixed-point motion, (b) frame-timed animation scripts, (c) per-entity scripted behaviour with
timers. We should decide with the user whether behaviours are reimplemented as C++ state machines or as a small
script VM that mirrors the original opcodes.

## Animation VM, sprite drawing, camera, scrolling (found 2026-12-20)

**Animation bytecode: only 3 opcodes (VERIFIED, handlers disassembled).** The interpreter at `0x1158` reads an opcode
byte and jumps through a 3-entry table at `0x1176`:
- op 0 (`0x1182`) END: sets flag byte +0x18, clears the animation-enable byte +0x15, timer = 1.
- op 1 (`0x1194`) FRAME: next byte = duration in frames (-> +0x32), next word = frame id (-> +0x22); calls the stub at
  `0x270`; saves the stream pointer to +0x2E.
- op 2 (`0x11AC`) JUMP BACK: next byte is a signed offset subtracted from the stream pointer (loop).
This is trivial to reimplement (and probably to extract: streams are in ROM, pointed to by +0x2E).

**Object node layout, as far as seen (VERIFIED offsets; names are my interpretation):**
`+0x00` next node (long) | `+0x04` resume address of the task | `+0x08` task delay | `+0x10` priority/mode byte |
`+0x11` palette line | `+0x12` horizontal-flip | `+0x13` visible | `+0x14` motion enabled | `+0x15` animation enabled |
`+0x16/+0x17` flags | `+0x18/+0x19` flags (+0x19 set while off-screen) | `+0x1A` X position (long) |
`+0x1E` Y position (long) | `+0x22` frame id (word) | `+0x24` tile-base offset (word) | `+0x26` X velocity (long) |
`+0x2A` Y velocity (long) | `+0x2E` animation stream pointer | `+0x32` animation timer | `+0x16..+0x35` saved task registers
(overlap with the flag bytes above — layout of the task area vs. the flag area is NOT resolved; treat as UNVERIFIED).
Positions are **32-bit with the integer part in the high word**: the draw code reads the *word* at +0x1A/+0x1E as the
pixel position, which strongly suggests 16.16 fixed point (same format as our `Fixed`). X/Y assignment: the culling in
the draw routine uses `+0x1E` against `0xFFFFF820` with a symmetric margin of 0x80 around a 224-pixel range, and `+0x1A`
against `0xFFFFF81C` with a 320-ish range -> **camera X = `0xFFFFF81C`, camera Y = `0xFFFFF820`** (UNVERIFIED, inferred).

**Sprite drawing (`0x11B6`, per object, VERIFIED flow):** skip if +0x13 clear; look up a sprite-frame definition via
a table of longs at ROM `0xA09FE` indexed by the frame id; compute the position relative to the camera; cull if
outside roughly -0x80..0x160 (Y) / -0x40..0x160 (X); build the VDP sprite attribute word from the palette line,
priority (+0x10), tile base (first word of the frame record + +0x24) and the flip flag. The word at +4 / +6 (chosen by
the vertical flip) is subtracted from the screen y: the sprite's top is `y - camera - height + y_offset`, so its last
row is the object's own y. VERIFIED (disassembly; sprite table and picture of the running game).

**The player's y is one row above the floor line** (a standing player on a floor at line `F` has y = `F - 1`). The
engine keeps the player's position on the floor line and draws from one row above it. Rock columns are cells drawn in front, the floor under
them is not: the map words of levels 02 and 03 give the same priorities as the engine's blocks. VERIFIED (running game;
the same picture at 35 places behind rock columns).

**Where a creature's y is.** The same sprite routine draws them, last row on the object's y, but the types do not agree
on where that y is for one standing on a floor at line `F`: types 0, 1, 3, 4, 8, 9, 10, 11, 13, 16, 17, 18, 19 and 26
keep `F`, the others measured keep `F - 1`. The engine keeps `F - 1` for all and draws the first group a row lower.
VERIFIED (object positions of all levels against the engine's; the picture of the dragon of level 00 against the
original's). Types 5, 20 and 22 were found at either, by level; they are drawn from the engine's y (UNVERIFIED which
spawns differ and why).

**Scrolling (VERIFIED code, DECODED values):** the three stubs at `0x2FFDC` go to `0x3009A`, `0x30194`, `0x3038A`.
- `0x3009A`: writes camera Y (`0xFFFFF820`) to VSRAM for plane A, and `>>2` for plane B (the background moves at 1/4
  speed vertically — VERIFIED), then DMA of 0x1C0 words (448 = 224 lines x 2 planes) from RAM `0xFF7432` to VRAM
  `0x1400`: a **per-scanline horizontal scroll table** (DECODED; VRAM `0x1400` matches the earlier init that clears it).
- `0x14C0`: builds parallax: fills a 15-byte table at `0xFFFFF878` with linearly decreasing factors from
  `0x100 - (0xFFFFF876)`, then expands it into the line-scroll buffers; runs only when `0xFFFFF888|0xFFFFF88C` != 0.
- `0x30194`: streams new tile columns when the camera crosses an 8-pixel boundary (compares `camera>>3` with the previous
  value kept in `0xFFFFF82E`), using a RAM row-address table at `0xFFFF4A04` and a level pointer at `0xFFFFF8AE`
  (UNVERIFIED: level data source).
- `0x3038A`: per-frame level-layer update, calls `0x3043C`, `0x304E8` and (unless `0xFFFFFB48/49` say otherwise)
  `0x30744`, `0x307D8`. Not yet read.

**Corrections to earlier notes:** the "VSRAM + DMA" routine is the scroll updater, not a generic DMA. Camera
variables are widely used (about 80 readers of `0xFFFFF820`), so camera logic is spread across the whole game.

## Level/background engine at 0x30000+ (first look, 2026-12-20)
Tags as before. Data values below were read from the ROM with Ghidra; only addresses are recorded here.

- **Level index** is the word at `0xFFFFFC44`. `0x307D8` uses it to select the background layer map: a long stored in ROM
  at `0x4033E` (= `0x0004043E`) points to a byte table (one byte per level), whose value x4 indexes a table of pointers
  reached through the long stored at ROM `0x7B040` (= `0x0007B1EC`; the words that follow at `0x7B044...` are
  `0x9784A, 0x97B2C, 0x97E0E, 0x980F0, 0x7B684, 0x7B6A2, 0x7B6C0`, i.e. ROM pointers — exact table boundaries NOT yet
  determined). VERIFIED chain of reads; the meaning "one map per level" is an interpretation.
- The selected map is a **byte array (0xFF terminates)**. [CORRECTED 2026-12-20: it is indexed by the camera Y divided by 32, not by X - see below.] Each byte selects a column
  description via a RAM table at `0xFFFF7392` (+4 word = a width/position value) and a 256-entry word lookup table in ROM
  at `0x309B8` that converts bytes into VDP nametable words (UNVERIFIED for the exact meaning).
- `0x307D8` writes tile rows to VDP address `0xE000 + ...` (nametable with 64-column rows, writes 41 entries per row;
  DECODED). With the init code that set VDP register 4, this is the **background plane B nametable at VRAM 0xE000**.
- `0x3043C`: maintains 19 8-byte descriptors at RAM `0xFFFF7392` (2 + 17 bands: previous/current scroll positions) and
  calls `0x304B4` when a band crosses an 8-pixel column. This is the parallax band bookkeeping.
- **Level size/limit variables** `0xFFFFF8A0..F8AC` are only ever READ (comparisons with camera positions, e.g. against
  `0xE0` and `0x1C` in the scroll code). They are written indirectly (block copy via a base register); the writer has
  NOT been found yet. Foreground layer (plane A) and the collision/block map have NOT been located yet.

## Level tables, background maps, graphics loading, RNG (2026-12-20, second pass)

**Level index chain (VERIFIED reads):** word `0xFFFFFC44` = level number (values seen compared up to `0x33`, so >= 52
levels, UNVERIFIED count). `byte = table[0x4043E + level]` (values up to
`0x74` seen, several levels share a value). That byte x4 indexes the pointer table whose base is stored at ROM `0x7B040`
(= `0x7B1EC`; entries seen: `0x9FB08, 0x9FB3A, 0x9FBA4, 0x9FBC8, 0x9F9F2, 0x9FA16, 0xA048E, ...`; `0xA048E` repeats, probably
an empty/default map). A second routine (`0x2366`) turns the same byte into a signed word from a table at `0x43A6`, adds `0x2BB6`
and stores the result in `0xFFFFFA88` (purpose UNVERIFIED).

**Background maps are tiny and uncompressed (VERIFIED by dumping one at 0x9FB08):** a byte array indexed by
`cameraY >> 5` (one byte per 32 pixel row), values like `0x10, 0x30, 0x40, 0x50, 0x60` (multiples of 8 = offsets into the 19
descriptors x 8 bytes at RAM `0xFFFF7392`, i.e. **which parallax band is shown at that height**), terminated by `0xFF`.
`0x30744` and `0x307D8` both walk it. So plane B is built from horizontal parallax bands selected per height; the real
tile graphics of the bands are elsewhere (not yet located).

**Graphics loading is DMA from ROM, uncompressed, at least for sprites (VERIFIED code, DECODED values):**
- The queue at RAM `0xFF0500` (processed by `0xA5C`): entries are a word tile count (0 ends the list) followed by a long
  source address; the loader sets the DMA length to count x 16 words, source = that address, and destinations are
  consecutive in VRAM starting at `0xC4A0`. The queue is filled by the per-object draw pass (`0x1492` -> `0x11B6`), i.e.
  **each visible sprite requests its own tiles every frame** (tile streaming; typical for this hardware).
- `0x5D4A`/`0x5DA6`: single DMA of a block whose pointer is read from a table based at ROM `0x7B0AC` (index in A0).
- No `roxl`, `roxr` or `addx` instruction exists anywhere in the analysed code, so a classic bit-stream decompressor is
  unlikely. **WRONG (corrected 2026-12-21):** there is an LZ decompressor that reads its control bits with `add.b`;
  see "Compressed tile blocks" below.

**Sprite frame definition (partly decoded):** table of longs at ROM `0xA09FE` indexed by the frame id (first entry 0, then
`0xA1C72, 0xA1C72, 0xA23CC, 0xA2552, ...`, records of ~0x186 bytes). The draw code reads: a word that is added to the tile
base, two x-extent words (+4 / +6) selected by the flip flag, then two signed bytes (x and y offset), then width and height in
pixels (multiples of 8). The frame is cut into hardware sprites: 32-pixel-wide columns/rows first (size code 0xF = 4x4 tiles),
remainders with smaller size codes, each emitted by `0x13C0`. Per-piece tile addresses and the exact record layout are
NOT yet decoded.

**Random numbers (VERIFIED code):** stubs `0x21C` (init), `0x220` (byte), `0x224` (word), `0x228` (long). It is a lagged
subtractive generator over a 55-byte circular state in RAM (`byte[i] -= byte[i + 31 mod 55]`, then returns it); init
copies 55 bytes from ROM `0x9C6`. Deterministic, trivially portable; needed for exact replay compatibility.

## Sprite frame records - decoded and VISUALLY VERIFIED (2026-12-21)

Method: decoded from the draw code (`0x11B6`, `0x129E`, `0x132A`, `0x13C0`, `0x141A`), then confirmed by extracting 301 frames
with `tools/extract_sprites.py` and looking at a contact sheet: coherent characters, including multi-piece frames wider
than 32 px, so the piece order below is right.

**Corrections:** object byte `+0x12` is NOT the horizontal flip. It selects **streamed** sprites (tiles come from ROM through the
DMA queue every frame) versus **static** sprites (tiles already in VRAM, pattern base taken from the record). The horizontal flip is
byte `+0x16` (it takes the mirrored path at `0x132A`, which sets pattern bit 11 - inferred from `bset #3` on the high byte).

**Table:** ROM `0xA09FE`, 32-bit big-endian pointers, index = frame id / 4 (the id stored at object `+0x22` is a byte offset).
Entry 0 is null. About 1181 entries (bound assumed from the first record address; UNVERIFIED). Some entries point at palettes
(e.g. `0xA1C72` = 16 words like `0000 0666 0888 0ccc 0eee ...`, format `0BGR`, 4 bits per channel = even values only - VERIFIED
by reading) and some at static records; 301 of 1155 distinct pointers fit the streamed format.

**Streamed record (VERIFIED):**
```
+0  int8   x offset   (sprite left  = object X - x_off)
+1  int8   y offset   (sprite top   = object Y - height + y_off; CORRECTED 2026-12-21, see below)
+2  uint16 width  in pixels
+4  uint16 height in pixels
+6  tile data: 4 bits/pixel, 32 bytes/tile, high nibble = left pixel; consecutive pieces are consecutive
```
Static records have an extra leading word (tile number relative to object `+0x24`), the same four fields, and no
tile data.
**Piece decomposition (emission order = data order):** while height >= 32: a row of 4x4-tile pieces for each full 32 px of width,
then one piece of (remaining width rounded up to 8)/8 x 4 tiles; then the remaining height (rounded up to 8): full-width pieces
of 4 x rows tiles, and a final corner piece of (remaining width/8) x rows. Inside a piece tiles are **column-major** (VDP
order). The tile count of a piece is read from a table at ROM `0x13FA` (index = size code; 4*(cols-1)+(rows-1)... see code).
The streamed path appends `(tile count, ROM pointer)` to the DMA queue and advances the pointer by count x 32.

**Palette:** an object's palette line is object byte `+0x11` (0-3) and the colours live in the RAM palette buffer
(uploaded by `0x970`); which ROM palette block is loaded for which frame is NOT yet known, so the extractor writes
grayscale (index x 17) PNGs. Transparent index = 0.

## Palettes (2026-12-21)

**Format (VERIFIED by reading and by the rendered result):** 16-bit words `0000BBB0GGG0RRR0` (`0BGR`, 3 bits per channel in bits
1-3 / 5-7 / 9-11, so only even nibble values occur). Index 0 of every line is transparent for sprites and tiles.

**RAM palette buffers:** `0xFFFF4E58` (64 words = 4 lines x 16; uploaded to CRAM by `0x970` every frame) and a second 64-word
buffer at `0xFFFF4ED8` (used by fades: `0x289A` copies the first into the second; `0x1C85E` manipulates entries - role
UNVERIFIED). Line 1 = `0xFFFF4E78`, line 2 = `0xFFFF4E98`, line 3 = `0xFFFF4EB8`.

**Palettes live in the same pointer table as the sprite frames (`0xA09FE`).** Loaders `0x80D4`, `0x810A`, `0x8148` take an id
from small index tables in ROM and copy words from that table entry into line 3 of the RAM buffer (from `0xFFFF4EBA`):
- `0x80D4`: **12 words** (colours 1-12); index table at ROM `0x80F2` = `04 118 38C 2B8 328 414 4A4 208 98 178` (10 entries).
- `0x810A`: **15 words** (colours 1-15); index table at `0x8128` = same list + 8 (except the first, `04`).
- `0x8148`: 3 words into `0xFFFF4EC2`, index from a table at `0x8162` selected by word `0xFFFFFC46`.
The 10 entries are frame-table offsets of the palette of each of **10 sprite sets** (UNVERIFIED reading: the 10 transformations
/ forms). The frames of a set follow its palette entry (a frame belongs to the set of the nearest palette id below it).
Callers: `0x7D54`, `0x7D76`, `0x7DF6`, `0x7DFA`, `0xBC68`.
Other palette sources seen: block copies in `0x1C4B2` (51 words from PC-relative data), `0x1C820` (16 words), `0x6CCA` (all 64 words from a
RAM copy at `0xFFFF7D8E`), `0x6122` (pointer from the resource index entry at `0x7B0C8`), 30-byte palette blocks (15 words) in
`0x7B684..0x7B8CC` referenced by the resource index at `0x7B040` (entries 5-22). Which of these the levels use is NOT yet known.

**Resource index at ROM `0x7B040`** (long per entry, entry n at `0x7B040 + 4n`): entry 0 = level map table; 1-4 = `0x9784A`,
`0x97B2C`, `0x97E0E`, `0x980F0` (0x2E2 apart; UNVERIFIED: tile/block data); 5.. = palette-sized blocks; `0x7B0AC...` DMA blocks; further
entries at `0x7B000-0x7B03F` (negative side) are other tables (e.g. `0x7B104`, `0x7B130`, `0x7B168`, `0x7B194`).

**Extractor result:** with the 15-word palette (`--pal-mode 2`, default) the 301 frames render with natural colours and
coherent auras/effects (fire, lightning). With the 12-word palette colours 13-15 are missing (auras look magenta) and the costumes
look different (e.g. teal vs red clothes on the axe/mask character) - so the two palettes are alternatives (UNVERIFIED which is the
normal one; maybe a damaged/alternate state). Colour conversion is linear (D8 assumption).

## Animation streams (2026-12-21)

**Grammar confirmed on real data (VERIFIED):** 80 distinct stream addresses were harvested from the game's own call sites of the
start-animation stub (`0x274` -> `0x1040`; 91 call sites, most pass `move.l #addr,D7`) and ALL 80 parse with the 3-opcode grammar
(END / FRAME dur,id / JUMP back) without a single invalid opcode, 35 of them loop and 45 end. Random addresses would not do that.
- Stream = bytes: `01 dd ff ff` (FRAME: duration `dd` in frames, frame id `ffff`, always a multiple of 4 and < `0x1274`), `00` (END),
  `02 oo` (JUMP: new position = address of `oo` minus signed `oo`).
- Start routine `0x1040`: stores the pointer in `+0x2E`, timer `+0x32` = 1, animation-enable `+0x15` = FF, end flag `+0x18` = 0 and takes
  the first frame id from stream offset +2 (so a stream must start with a FRAME).
- Opcode FRAME also calls the stub `0x270` -> `0x103E` (a hook; UNVERIFIED but looks like an empty `rts`).
- The animation tables are not in one place: each behaviour passes its own immediate address (spread over `0x8B86..0x10C2E`,
  `0x1B68A`, `0x1DA0E`, `0x326EE..0x345E4`, `0x34C92..0x37C0E`, `0x39FC6..0x3A762`, `0x3B81C..0x3CCC8`). Some callers pick from tables
  (`0x33B4C`, `0x33B8A`: index byte -> long) or use `(0x62,A5)` as saved stream pointer; those were not harvested.
- Draw order: `0xFF6` (stub `0x26C`) re-inserts a node into the object list `0xFFFFF858` **sorted by the word at +0x0A** (draw priority).
  Stubs `0x260`/`0x264` -> `0xF5E`/`0xF66` create objects (details not read yet).

**Results of the extractor (`tools/extract_animations.py`):** 80 streams -> JSON; only **15** render completely, because the other 65 use
frame ids whose records are NOT in the streamed format (static records: tiles already in VRAM) - the player's own animations are among the
streamed ones, enemies/items/background objects mostly are not. A rendered check shows coherent animations (e.g. a 4-frame spinning axe).

**Open:** decode static frame records and learn which tiles are in VRAM when (level graphics loading) before the other 65 can be drawn.

## Compressed tile blocks and static sprites (2026-12-21)

**LZ decompressor (VERIFIED by disassembly, by decoding the ROM blocks and by looking at the result).** Core at `0x13684`
(unrolled 8 times, one copy per control-bit position); entry `0x142FA` (stub `0x11938`): D0 = VRAM byte address, A0 = source.
`0x143C0` (stub `0x11940`) is the same with a nibble colour remap (16-byte table at A3).
- Input: word n, then n bytes of control bits (MSB first), then the byte stream.
- `1` literal. `00b` short copy: offset = 1 byte, length 3 if b else 2. `01hhh` long copy: offset = hhh:byte (11 bits),
  then `00` length 3, `01` length 4, `10` length 5, `11` length = next byte (0 = end; 1..5 = no output, the routine
  flushes its RAM window; 6.. = that length).
- Implementation: `tools/md_lz.py`; synthetic tests: `tools/test_md_lz.py`.
- Evidence: the blocks decode to whole numbers of tiles; consecutive blocks start exactly where the previous one ends
  (e.g. `0x5B92` + 241 = `0x5C83`); block `0xE06B5` shows readable lettering (BONUS, SCORE, TIME, ...).

**Loader calls (VERIFIED by scanning the ROM bytes):** 48 `jsr` to the two stubs, many in code Ghidra has not
disassembled. `tools/extract_vram.py` resolves source and destination for 43 of them (34 distinct blocks). The other 5
take them from tables or variables; `0x36E24`/`0x36E38` follow a comparison with the word at `0xFFFFF8AC`, so they are
probably the per-level graphics loader (UNVERIFIED).

**Static sprite frames (VERIFIED by disassembly at `0x11B6`/`0x129E`/`0x13C0` and visually):**
- Record: `+0` word tile number, `+2` int8 x_off, `+3` int8 y_off, `+4` width, `+6` height. No pixel data.
- First VRAM tile = object `+0x24` + record word; following pieces are consecutive (same decomposition as streamed).
- Object `+0x24` is set by the code that creates the object. Values `0x409` and `0x517` are exactly the VRAM tile
  numbers where blocks `0x19C68` (to `0x8120`) and `0xE06B5` (to `0xA2E0`) are loaded; frames rendered with them give
  clean single letters and the words BONUS, PATH, SCORE, SPEED, TIME, UNDER.
- So a static frame can only be drawn knowing (frame id, tile base, loaded blocks): an asset pipeline needs that
  pairing per object type, not per frame.

**Vertical anchor, correction (VERIFIED, `0x11D6`-`0x11EE` and `0x129E`):** top = object Y - height + y_off, left =
object X - x_off. Object Y is therefore near the sprite's feet. The animation strips were aligned wrongly before.

**Second format at `0x134CA` (stub `0x11944`, 20 calls):** expands to RAM and adds a base tile to the output words. It
looks like Sega's "Enigma" tilemap compression (UNVERIFIED; not implemented).

## Level format (2026-12-21)
Tags: VERIFIED = read in the disassembly AND confirmed by rendering the levels with `tools/extract_levels.py`.

**Header lookup (VERIFIED, `0x11A32`):** `index = int8 table[0x4043E + level]`; `header = 0x4033A + int16 [0x40342 + 2*index]`.
Levels `0x00`-`0x69` give plausible headers (upper bound UNVERIFIED).

| Offset | Field |
|---|---|
| +0 | width in screens (1 screen = 20 blocks of 16 px) |
| +1 | bits 0-5 height in screens (14 blocks each); bits 6-7: 0-3 extra pairs of rows |
| +2 | bits 0-5 level "kind" (`0xFFFFF8AA`); bits 6-7 flags (`0xFAC1/0xFAC2`, meaning unknown) |
| +3 | low nibble theme (`0xFFFFF8AC`); high nibble (`0xFFFFFB40`) |
| +4 | 2 words: player start x, y (UNVERIFIED meaning; skipped when `0xFFFFFC29` is set) |
| +8 | 2 words: second position, probably the goal flag (UNVERIFIED) |
| +12 | long: block map, LZ-compressed (format above, no VRAM) |
| +16 | long: object list (bit-packed, see `tools/md_objects.py`) |

**Block map (VERIFIED):** one byte per 16x16 block, row-major. Stored length is usually width*height, sometimes a few bytes
off or whole rows more/fewer (the extractor pads or cuts). At load it becomes a word map at `0xFFFFA652` (row pointers at
`0xFFFF4A04`): low byte = block id, bits 12-15 = `attribute[id] & 0x0F`, attribute table = `[[0x7B030] + 4*kind]`.

**Collision (VERIFIED for classes 4-6 by code and picture):** bits 12-14 of the map word (code masks `0x7000`).
6 = solid, 4 and 5 = the two slope directions, 0 = empty, 7 tested together with 6. Classes 1-3 and bit 15 (a special
drawing path at `0x30336`) are not analysed. Bits 8-11 are zero at load and used at run time (e.g. `0xC00` at `0xF108`).

**Graphics per level (VERIFIED, `0x11E2A`-`0x11F12`):**
| Source (pointer at) | Index | VRAM | Loader |
|---|---|---|---|
| `[0x7B018]` | kind | `0x1780` | remap, table chosen by kind |
| `[0x7B01C]` | theme | `0xF000` (themes 3 and 7 load one more block at `0xF800` / `0xFCA0`) | remap, table by theme |
| `0x7B034` (direct data) | - | `0x4400` | plain |
| `0x7B03C` (direct data) | - | `0xD740` | plain |

**Block to tiles (VERIFIED):** `[0x7B020] + 4*kind` -> table (pointer also kept at `0xFFFFF8AE`), 8 bytes per block id: four
nametable words TL, TR, BL, BR. `0x7B024` -> 162 longs copied to `0xFFFF503A`, used instead when bit 8 of the map word is set.

**Level palettes (VERIFIED visually):** `[0x7B018 + word[[0x7B028] + 2*kind]]` = 15 colours for line 0 (indices 1-15);
`[0x7B018 + word[[0x7B02C] + 2*theme]]` = backdrop colour followed by 7 colours for line 1 (indices 9-15). Some level
levels override these by the index of their header (`0x11D72`-`0x11E16`, VERIFIED by code): line 0 is taken from
`0x12CDA` (indices 3, 8), `0x12CBC` (5) or `0x12D26` (`0x17`, `0x1A`), line 1 from `0x12CF8` (3, 8) or `0x12D54` (`0x17`,
`0x1A`). Levels `0x33` (the last boss), `0x3A`, `0x42` and `0x60` have such an index. Lines 2 and 3 as used by level tiles:
not determined. In theme 9 the routine at `0x129AE` swaps colours 8 and 10 of line 1 (the water). VERIFIED: the palette copy in work
RAM (line 1 at `0xFF4E78`) read in the emulator.

**Background layer (partly understood):** `[0x7B038] + 4*theme` -> list of chunks (w, h, bytes) that `0x12848` stamps into a
map at `0xFFFF87B2` of size `0xF8A6` x `0xF8A8` (about a quarter of the foreground, matching the 1/4 scroll speed).
Placement logic (`0x128C4`-) not read yet.

## Level objects and enemies (2026-12-21)
Note: the word list at header +16 holds **special blocks**, not enemies.

**Packing (VERIFIED, `0x132A6`; all 103 distinct headers decode, every coordinate is inside its map, each list ends where
the next known block starts, +0/1 byte):** byte `0x40`, 4 bits = X width, 4 bits = Y width; groups of 1 flag bit + 5-bit
type (31 = end); records of X (all ones ends the group), Y, type-specific fields. Decoder: `tools/md_objects.py`.
X, Y are block coordinates. 9,357 records in total.

**Block types (VERIFIED from the handlers in the table at `0x12274`; names are not assigned):** fields "count, dir" mean a
run of `count` cells, horizontal (dir 0) or vertical (1).

| Type | Fields | Map word(s) written |
|---|---|---|
| 0, 2, 5, 7, 9 | count, dir | `E001`, `E203`, `E50B`, `E710`, `E919` |
| 1 | count, dir, one value per cell (top bit) | `E101` if set else `E102` |
| 3 | count, dir, 8, 3, 8, 8 bits | `E304` cells only when the 3-bit value is 0; a runtime record is kept (probably moving) |
| 4 | - (16 + 9 bits) | 2 cells `E407`, `E408` |
| 6 | count, dir | `E60E` over a non-empty layout cell, else `E60C` |
| 8 | count, dir | 2x2 cells `B811`-`B814` |
| 10, 12 | count, dir, one value per cell | `EA1C`+value, `EC2D`+value |
| 11 | - | `EB2C` |
| 16 | count, dir, one value per cell | collision-shape override: high byte = class from `0x1274E` << 4 + 1, low = layout |

The group flag bit means **hidden**: the word becomes `0x20` << 8 | layout byte (class 2, looks like scenery).
**Type 16 and priority. VERIFIED (code `0x12752`; the word maps of levels `02 0a 0f 18 2e 44` compared with the game's):**
the value picks the class from `00 05 04 06`. A slope written this way also sets bit 8 (drawn in front) of the block
beyond its foot (right of a class 4, left of a class 5) and of the one under it, unless that word has bit 15.

**Drawing:** words with bit 15 use the special table `[0x7B024]` (8 bytes per id; its tiles come from the block `0x7B034` at
`0x4400`); words with bit 8 set and bit 15 clear use the normal table with priority.

**Enemies (header +24, VERIFIED by code and by the rendered levels):** long -> `[long spawn table][word][3 words]`. The 3
words are the types whose graphics are loaded (slot 0-2; bits 14-15 = colour variant; `FFFF` = none). Spawn table:
word `n` (low byte = count - 1, `FFFF` = none), then 8-byte records: type, byte, word, int16 x, int16 y (pixels). Types
that share graphics (e.g. `0x0C`/`0x0D`, `0x0A`/`0x0B`) are covered by one slot. Record bytes 1-3 are not understood.

**Enemy types (`0x36EC2`, 37 entries of 8 bytes):** word palette entry, word graphics entry (both ids in the frame table
`0xA09FE`), long behaviour code address. Slot 0/1/2: VRAM `0x5F60` / `0x8120` / `0xA2E0` (table `0x36E4E`), tile base
`0x2FB` / `0x409` / `0x517`, palette line 1 / 2 / 2. Seven colours are copied (15 for types 15, 18, 31, 32 and 34-36, `0x36D68`..`0x36D96`) and colour 8 of the line is
set to black (`0x36DC2`; VERIFIED against the emulator); variant adds 4 bytes
per step to the palette entry. Frames of a type are static records relative to the slot's tile base.

**Background (header +20, partly understood):** `0x1280A` reads chunk placements (chunk id, x, y) ending with a negative
word (`0x8000` prefix = with an origin); themes with `0xFB48` set store a byte array instead.

## Player movement

VERIFIED (read from the disassembly; not yet compared against the running original) unless noted. Values stay in the ROM;
`tools/convert_levels.py` reads them at the addresses given.

- Pad: `0xF80C` current, `0xF812`/`0xF813` held/latched presses (bit 4 = B, 5 = C, 6 = A). `0x7464` splits the held byte into
  one flag per button at `0xF814`.. (A, C, B, right, left, down, up).
- `0xFC46` = helmet, 0 = none. Object: `+0x1A` x, `+0x1E` y (16.16, y = bottom pixel), `+0x26` vx, `+0x2A` vy, `+0x16` faces left.
- B jumps (`0xA426`): vy = -(strength[helmet] x (0x100 + floor(|vx| x 16)) x 16), strengths at `0xA49E`; vx becomes 3/4.
  No gravity on the take-off frame.
- Gravity (`0xB168`): one value while falling, a smaller one while rising with B held; vy clamped both ways.
- Ground (`0x9ADC` on): table `0x9C0A` (7 longs: walk max, accel, decel, turn decel, run max, run accel, turn decel); variants
  for helmets 5 and 9 and surface types `0xFA0A` = 1 (ice) and 2 (rubber), see "Surfaces" below. A = run. Walking rightwards uses
  its own, smaller turn deceleration.
- Air (`0xB084`): accel `0xA4B2`, max `0xA4C6` (per helmet), x1.5 with A; above the max, speed decays slowly; separate friction.
- Body: half width = byte table `0xB408`; height two blocks (head probe at `0x908C`), one block for helmets 5, 9 and when
  crawling (down held).
- Crawling (`0x8218`, down held on the ground): half width 14 (set at `0x8228`), one block tall, no jumping. Entry needs room
  at the sides (`0x7A10`); standing needs head room, with a sideways nudge (`0x81B4`); cannot climb slopes (`0x83E6`); falling
  stands the player up. Speeds: per-surface pointers at `0x84FA` to 5 longs (max, accel, overspeed decel, friction, turn).
- Not covered here: helmets and their powers have their own sections below. See DIFFERENCES.md for what is left.

## Player animation (helmet-less)

VERIFIED by reading the code and looking at the extracted frames; timing not compared with the running original.

- Frame id = object `+0x22`. Sources: idle `0x79B2` (per helmet, chosen at `0x78E8`); walk `0x9618` (pointers per helmet, 6
  frames); skid immediate at `0x959C` (moving against the facing direction); rising/falling `0xB3B8` (4 words per helmet, `0xB304`);
  crawl `0x84A2` (pointers per helmet, 3 frames).
- Cycle position: phase += floor(|vx| x 32) per frame, frame = phase / 256. The separate running cycle at `0x9688` belongs to
  helmet 7 only (the test at `0x94F8`), not to the helmet-less kid.
- Streamed sprite mirrored (`0x132A`): right edge = X + x_off (read from the code).

## Player animation on slopes (2027-01-02)

VERIFIED (disassembly of 0x9D22..0xA18C; level `2c` in the emulator, up, sliding back and down).

- Walking on a slope is a movement state of its own. Its frames come from the table at `0xA190` (one pointer per helmet): six
  words to go up, six more to come down. The phase advances by `0x40` a frame whatever the speed (`0x50` uphill with run).
- The player faces the way held on the pad (up = uphill, down = downhill), else the way they move: with nothing held they
  slide, looking downhill. Helmets 3, 4 and 8 always look downhill (their "up" words are another helmet's).
- The charging run of helmet 7 does not show there. That its counter survives to the next flat ground is read from the
  code only (UNVERIFIED in play).

## Block reactions and level order

VERIFIED by reading the code, not compared with the running original.

- Bits 8-11 of a special word (bit 15) are the behaviour type, the low byte only picks graphics. Head hit dispatch `0xBB54`
  (table `0xBB80`); one block per hit, chosen by `0xBBE2`.
- Type 0 (`0x10E86`) breaks. A broken cell becomes the layout block with its own collision class (`0x11542`).
- Type 1 (`0x1002E`) prize box: bumps, releases its content (not studied), turns into word `0xE001` (breakable rock).
- Type 6: rubber; the vertical probe `0x914A` reports it and the vertical speed is negated, on landing too.
- Types 2, 5, 7, 9 (`0x10F44`, `0x110D0`, `0x11364`, `0x11430`): not reimplemented (they stay plain solid blocks).
- Hidden cells are revealed while moving up into them (`0xDFB0`). VERIFIED (code, then poking a hidden word in RAM and
  jumping): the row looked at is that of the pixel two above the head, and only when the head enters it from the row
  below, so a hidden block flush above a standing player is passed through unrevealed. Columns: the player's x - 4 to
  x + 3; helmet 5: x - 16 to x + 15 with a height of 16; helmet 9: x - 2 to x + 1 with a height of 16.
- Level order: byte list `[0x4033E]` maps position to header; the converter's file numbers are positions. Finishing a level adds
  1 (`0xD806`), except at position `0x33` (special sequence, not studied).
- 48 of 106 levels have no flag (header position outside the map): they are left through exit blocks.
- **Exit blocks** are object type 4 (two cells, type-4 special words). Standing on one for 90 ground frames (`0xB43A`,
  counter `0xFA70`) leads away (`0xBC80`). Fields: destination header id (high byte of the first), arrival row (low byte) and
  column (second); packing confirmed in the unpacker (`0x1342E`). Data check: all 334 cells lead to an arrival inside the
  destination map, and 103 of 106 levels are reachable from the first (not `0x38`, `0x47`, `0x69`; how those are entered is
  unknown).
- **Class 7** cells are solid and harmful (`0x914A` sets the hit code `0x28` at object `+0x38`); the engine treats them so
  (`HURT` chunk). (An earlier note called them teleporters: wrong.)

## Enemy behaviour and contact (2026-12-21)

Read from disassembly; none of it compared with the running original yet.

**Enemy type 13** (code `0x3CD46`, behaviour `0x3DEA0`; a small dragon, VERIFIED visually):
- hit points = spawn record word + 1; with 3 it walks at 1.5 px/frame, otherwise 0.5 (`0x3CDEC`/`0x3CDFC`);
- walks towards where the player is at start; turns at walls, and by itself after 300 and then 50 frames, alternating
  (`0x3CE18`); walks off ledges; falls with gravity `0x4000`, capped at 24 px/frame (`0x3E6AE`);
- every 300 frames (then 500) it also attacks with a short-range object (`0x3CF6E` -> `0x3D02A`): the dragon
  stands with frame `0x55C` while a flame (stream `0x3CCC8`, 68 frames) sits 28 pixels ahead. The flame is an object of
  list 3, which the contact routine always answers with `0x28` (`0x1C22`): it hurts from any side. A stomp on the dragon
  ends it; skipped if the dragon is airborne when due;
- art faces left; `+0x16` set means facing right (mirrored).

**Contact** (`0x1B76`..`0x1D58`): boxes come from the table at `0x30BF4`, indexed by frame id (4 words: x, width, y,
height; mirrored with the sprite). The relative velocity decides which face was entered. Result codes go to `+0x38` of
both objects: `0x20`/`0x24` sides, `0x28` enemy above, `0x2C` player lands on the enemy (only while in movement state 3,
falling; otherwise the player just gets `0x28`).
- Player (`0xB610`): sides and `0x28` hurt; `0x2C` bounces (vy -4 px/frame, x velocity x1.5, `0xB6A8`) without damage.
- Hurt (`0xB6F6`): hit points `0xFC40`, maximum per helmet in a table at `0xBDB6` (2 without helmet, 3 with one, 5 with helmet 6: VERIFIED on level `0F` for helmet 7); then 11 blinks of
  6 frames of invulnerability (`0xBC40`).
- Player projectiles give enemies code `0x1C` (`0x1D76`): the helmet powers of the engine use it.
- `0xFA6E` is the helmet 7 charge (see below). Unknown: the role of `0xFA6A` in contacts; enemy culling when more than 10 are active (`0x3E8BA`).

**Enemy types 10 and 11** (code `0x3B2A8`/`0x3B530`, walker `0x3C026`..`0x3C34E`), read from disassembly:
- two objects: legs, and a head 8 pixels higher (6 once hit). The leg frames have empty contact boxes, so only the head can
  be stomped or hurts;
- hit points = spawn word + 2; speed 0.5, 1.0 or 1.5 px/frame for 2, 3, 4+ hit points;
- walk: turn at walls and at ledges (unlike type 13), no timed turns; gravity `0x2000`, capped at 8 px/frame;
- a hit that does not kill sets the speed to 0 for the rest of the enemy's life;
- type 10's head snaps (stream `0x3B27E`, cosmetic). Type 11 spits: when the head shows frame `0xAF0` with 5 ticks left
  (`0x3C4F8`) a projectile starts 15 pixels ahead, 14 above the feet, at 3 px/frame; it dies on walls, on the player or
  off screen (`0x3B730`). Head cycle 232 frames, 116 with 4+ hit points.
Simplifications: slopes block these walkers like walls (original handling not analysed); the 5-frame stagger after a hit
is our reading of `0x3B4B2`.

**Enemy type 28** (code `0x3E9C8`), a hopper, read from disassembly:
- not present until the player is within 80 px sideways and 0..160 px below its spawn point; then falls at 2.5 px/frame,
  accelerating by `0x1200`;
- appearing, it hangs for 10 frames before it falls (`0x3EA52`, VERIFIED in the emulator);
- after landing: rests 21 frames, turns towards the player (turning costs another rest), crouches 11 frames, jumps with
  vy -3.5, vx 1.5 (-4.5 and 1.75 when the spawn word is not 0); walls mirror it, ceilings throw it down;
- hit points = word + 1; stomped in the air it drops straight (2.53 px/frame) and dies or recovers on landing.
Terrain codes written by the object movement routine (`0x16F0`): 4/8 right/left wall, `0xC` floor, `0x10` ceiling,
`0x14`/`0x18` slopes. Simplifications: slopes are plain floors for it; no culling when many enemies are active.

**Enemy type 14** (code `0x35B44`), a flying ice, read from disassembly:
- flies horizontally, leftwards first, at 0.19 / 0.31 / 0.44 px/frame (spawn word 0..2), turning at walls; one hit kills;
- aims when the player is level with it (within 24 px, ahead), straight below (within 16 px) or diagonally below; winds
  up, then shoots one bolt sideways, down or diagonally (6 px/frame, 3+3 when diagonal) until it hits something.
The diagonal shot needs the player below and ahead with `dx - 16 <= dy <= dx` in the original's own `y` values
(the player's is the lowest pixel of the body). VERIFIED (compared on level `18`).
VERIFIED (emulator: the 6816 bytes at tile `0x409` of level `18` are the block `0xCDAB8`; pictures cut from it): the
bolt frames `0x720` (sideways), `0x724` (down) and `0x728` (diagonal) are the first tiles of the type's own graphics
(`0x35DF0` picks one by the speeds). The flag of the bolt is the inverse of the flyer's.

**Enemy type 3** (code `0x3A770`, walker `0x3C026`, attack check `0x3C538`), a two-piece walker, read from disassembly:
- walks at 0.5 px/frame (1 when the spawn word is not 0), turning at walls and ledges; hit points = word + 2;
- the head turns on its own. In the fourth step of its animation it may throw: word 0 throws where it looks; word 1 and 2
  first turn the head towards the player if needed (3 steps of 9 frames). The projectile leaves 10 frames into the
  throwing pose at 5 px/frame;
- word 0 and 1 throw only when a random test passes; word 2 always;
- a hit staggers it for 9 frames; the last hit turns it into a harmless runner (2.5 px/frame).
Port choices: the random test is one draw of the engine's own generator, even chances (see "Creature review",
2026-12-31); no random turns while running away; the runner is removed when it leaves the view.

**Enemy type 22** (code `0x3333E`, creature `0x335D8`), a nest, read from disassembly:
- floats up to the ceiling and cannot be touched; after a wait (random, mixed with the player position) it drips; the
  drop falls with gravity `0x2000`. Two drops grow a puddle under it, the third hatches a creature (at most 5 alive);
- the creature crawls at 0.19 px/frame (x2, x3 for spawn word 1, 2) in a random direction along floors, walls and
  ceilings; any stomp kills it; it disappears when it leaves the view.
Port choices: no random part in the wait; creatures head towards the player when hatching; corners are followed pixel
by pixel on block solidity (slopes count as blocks); on walls and ceilings the crawling frames are rotated (which art
the original uses there is UNVERIFIED).

**Enemy type 5** (code `0x321C0`, script at `0x32264`), a turret, read from disassembly:
- cycle: comes out (28 frames), changes its lamp at pauses of 90, 5, 10, 7, 50 frames, shoots (projectile 9 frames
  into a 27 frame pose, 4 px/frame), waits 30, hides 70, comes out turned round for 20, hides 70;
- can be hit only while fully out; hit points 2, 4 or 6 by spawn word; a hit interrupts the current pause.
- its lamp is a second object over it; it is put out while the turret flinches and for good when it dies (`0x323C6`,
  `0x323E6`). VERIFIED (disassembly).
The debris thrown by the projectile and on death is described under "Effects" below.

**Enemy type 6** (code `0x35EF2`), a bouncing ball, read from disassembly (a wall is met by the whole height of its box,
not by its middle alone; its leading corner alone counts as a wall only if it went in further than its speeds account for,
`0x1862`, and otherwise as floor or ceiling: VERIFIED, levels `1A`, `3A`, `4D`):
- starts rightwards at 1 px/frame, gravity `0x800` per frame; walls turn it round, floors send it back up at the same
  speed, ceilings at half; any hit (player's stomp or shot) destroys it (30 frame explosion); touching it from the side
  hurts the player (player code). Off a slope (`0x36012`, `0x36032`) the frame after touching it, the last step is taken
  back and the speeds change places: (-vy, -vx) off a slope rising rightwards, (vy, vx) off the other. VERIFIED on level
  `5D` (reproduced; a ball there stays caught for some 130 frames in both).
- **Slopes and the object routine** (`0x16F0`): a slope is never a wall or ceiling; only the lower corner of the body on
  its low side is tried (x + half for a slope rising rightwards, x - half for the other), when falling or moving towards
  the slope faster than rising (`0x1A94`). A hopper (type 28) caught by one is set at cell + 16 - (y & 15), or
  cell + (y & 15) (`0x3F366`, `0x3F3A6`), VERIFIED on level `44`. Its drop speed is `0x1000` higher for a spawn word that
  is not 0.
(An earlier note here took type 24 for a moving platform: it is a whirlwind, see below.)

**Thrown away.** (Straight up at 4.5 px/frame with gravity `0x4000` VERIFIED in the running game for types 1, 13
and 16.) A charging player (flag `0xFA6E`) who beats an enemy from the side does not leave it to die on the
spot: it takes one picture of its own, goes up at 4.5 px/frame with gravity `0x4000`, meets nothing and is removed below
the screen. Pictures: type 0 `0x668`, 1 `0xC60`, 4 `0x610`, 8 `0x5C4`, 13 `0x544`, 16 `0x954`, 17 `0xA00`, 19 `0xA38`,
20 `0x9A4`, 28 `0xBAC`. Type 27 keeps its picture, takes the player's speed sideways and rises at 3 with gravity
`0x6000`. VERIFIED (disassembly; not compared with the running game).

**Enemy type 4** (code `0x3C6DC`, walker shared with the dragon, `0x3E392`), a charger, read from disassembly:
- patrols like the dragon (turns every 300 / 50 frames, and at walls; falls off ledges) at 0.5, 1.5 or 2.5 px/frame
  (spawn word 0, 1, 2+); hit points = word + 1;
- when the player is within 96 px sideways it turns to them and rushes at 3.5 px/frame (4.5 for word 2+); the rush ends
  when the player is further than 112 px or at a wall, followed by 120 frames without rushing;
- while rushing it cannot be hurt (a stomp only bounces the player); a hit staggers it 20 frames and resets the pause.

**Enemy type 16** (code `0x3C9F8`, hurt `0x3CC18`, same walker as type 4: `0x3E392` rightwards, `0x3E546` leftwards),
VERIFIED (disassembly; not compared against the running original):
- 0.5 / 1.5 / 2.5 px/frame and rush speed 3.5 / 3.5 / 4.5 (spawn word 0, 1, 2+); hit points = word + 3; body 18 x 16;
- the charger's proximity rule (96 / 112 px, 120 frames between rushes), but every stomp or attack counts, also during a
  rush;
- the charger's walker (all of types 4, 8, 16), VERIFIED (disassembly `0x3E392`..`0x3E8B6`, and compared on levels `44`
  and `60`): a rush writes only the whole pixels of the speed (`move.w`), so the walk's fraction stays (3.5, 3.5 and
  4.5 px/frame for the three paces); a walker that stands pushing at a wall starts the 120 frames again on every frame,
  so it never rushes from there; setting out on a rush, turning to the player or giving a rush up takes one frame
  without a step; landing starts the wait again;
- while not rushing it turns to a player more than 32 px away; its class byte `0x10` makes the walker stand at a wall instead of
  turning (the walker probe `0x36972` reports walls only; with no floor under the body it falls, as type 4 does).

**Enemy type 8** (code `0x3D158`, per-frame `0x3D21E`/`0x3D2DE`, same walker), VERIFIED (disassembly):
- 0.5 px/frame, rush 3.5 px/frame with the charger's distances; 4 hit points whatever the spawn word; half width 14,
  height 27;
- every 300 frames, and at any time while rushing, a player within 48 px sideways triggers a leap: 6 frames crouched,
  then vx 3 px/frame gaining 1/128 per frame, vy -2.5, gravity 3/32; a wall stops the sideways motion; 6 frames after
  landing it walks again;
- a stomp or attack in the air knocks it down (vy 1.5); the last hit makes it drop and die where it lands.
Not reproduced: the turn-back on slopes during the leap; the windup on slopes.

**Enemy type 19** (code `0x3DB9C`, per-frame `0x3DC86`/`0x3DD7E`, same walker), a scorpion, read from disassembly:
- 1.5 px/frame; within 170 px sideways spawn word 2+ runs at 3.5; hit points = word + 3; body 18 x 22;
- it faces the player every frame, except after a wall has turned it, until the player is beyond 170 px and moving;
- within 36 px and facing the player, from word 1 on, with the player's feet from 32 above to 48 below its own, it stops
  and stings (animation `0x3DB8E`: the middle frame `0xA58` reaches 32 px ahead) and stays reared up while the player
  stands still;
- while he stands still the sting goes round: reared 6 frames, sting 15, reared 6 and one more (VERIFIED in the
  emulator, level `62`);
- its raised tail is an unseen object of class `0x4013` (box of frame `0xA5C`, 25 x 8, 22..30 px above the floor, over
  the back half of the body), gone while it stings. Landing on it throws the player up, as a stomp does, and hurts; the
  scorpion is not harmed. VERIFIED (disassembly; landing on it in level `61`).

**Dead on arrival.** VERIFIED in the emulator (12 of the 13 cases in the game; reproduced). A spawn point is one pixel
above its floor. The walkers of `0x3C026` (types 0, 1, 3, 9, 10, 11, 20, 26) test the body for terrain before their first
step (`0x36972`), at that height, so the cells they test are the ones over their own: with terrain there they die as they
appear. Type 23 dies when no solid cell is under it within 14 px (`0x32AFE`).

**Enemy type 26** (code `0x3BCF0`, per-frame `0x3BE78`, walker `0x3C026`), a driller, read from disassembly:
- a small body (half width 12, height 16) with a drill object 24 px to each side; 0.5, 1 or 1.5 px/frame and 2, 3, 4+ hit
  points (spawn word + 2);
- only a stomp (code `0x2C`) hurts it; the attack code `0x1C` is ignored;
- when the leading drill meets a wall it reads the map word there: a breakable block is broken (`0xDEEE`), a block of the
  `0x200` kind is opened (`0xDEF6`).
VERIFIED in the emulator (level `55`): touching a drill hurts; landing on one throws the player up as a stomp does,
  hurts him and leaves the body below untouched.

**Enemy type 9** (code `0x3AF96`, per-frame `0x3B048`, walker `0x3C026`), a shy walker, read from disassembly:
- 0.5 px/frame with 2 hit points (spawn word 0), 1.5 with 3 or more; half width 12, height 30;
- it faces the player, except after a wall has turned it, until the player is beyond 224 px or comes towards it from
  within 64 px;
- while the player is within 64 px and faces it, it stands curled up (frame `0x944`);
- stomps are not handled at all; the attack code `0x1C` counts only when it is not curled up and faces the player.
(Slowing and the speed it stops at VERIFIED in the running game.) A charging player sends it sliding at twice their speed, slowing 0.25 px/frame^2 on the ground, turned back by walls,
harmless, until it is down to 0.5 px/frame and walks again (`0x3B180`). VERIFIED (disassembly; not compared).

**Enemy type 20** (code `0x3B84A`), a splitter, read from disassembly:
- stands still (64 x 31) with a piece circling 26 px above it (x offsets at `0x3B9A0`);
- any stomp or attack makes two walkers appear 32 px to each side, thrown with vx 3.5 (slowing by `0x1200` a frame) and
  vy -1 (gravity `0x2800`); at a wall or below vx `0x3000` they walk (walker `0x3C026`) at 1.5 px/frame, with spawn word
  + 1 hit points.
At the split the pair goes up in a ball between the two (frame `0x99C` of its own art, about 45 frames; VERIFIED in the emulator, level `63`) and the circling piece sways down (see "Effects"). The pace of the circling piece is a
choice of the port (6 frames a step, as the body animates).

**Enemy type 18** (code `0x3DF56`, per-frame `0x3E318`/`0x3E03C`, walker `0x3E392`; orb `0x3E12A`), read from
disassembly:
- 1.5 px/frame (2.5 for spawn word 2); hit points = word + 6; half width 20, height 47;
- it faces a player more than 64 px away, except after a wall has turned it, until he is 160 px away;
- after 60 frames and then every 180, if its orb is gone: the throw (animation `0x3DF0E`), the orb leaving at frame
  `0xA98`, 10 px ahead and 24 up, vx 6;
- the orb steers on each axis by `0x2000` a frame (cap 6) towards the player's x and 16 px below his y; on terrain it
  is mirrored and flies 16 frames without steering; a stomp or attack destroys it; it goes when the owner dies or when
  it leaves the view.
The port mirrors the orb per axis on any solid block (the original also swaps the velocity on slopes).

**Enemy type 7** (code `0x33FDA`, arrow `0x34266`), a skeleton archer, read from disassembly:
- fixed in place; one stomp or attack kills it (the player bounces either way);
- after a random first wait it takes aim at the start of each round: level (script `0x340DC`) or upwards (`0x34102`)
  when the player's middle is above its own, mirrored towards him; three poses of 100, 6 and 12 frames with the nocked
  arrow, then the shot and 20 frames; the arrow leaves at one of two headings per script (level: left or right;
  upwards: about 50 degrees);
- an arrow flies at 2 px/frame on 28 headings (table `0x3437A`; angle table at `0x34404`) and turns one heading towards
  the player every 30, 20 or 10 frames (spawn word 0, 1, 2); terrain, a stomp or an attack destroys it, so does hitting
  the player.
Port choices: the random first wait is spread by spawn order; one box of 8 x 6 for every arrow (the original uses the
frame's own box).

**Enemy type 23** (code `0x32782`) and the player flag `0xFFFFFA28`, read from disassembly:
- patrols a floor at 0.19 / 0.28 / 0.375 px/frame (spawn word 0, 1, 2), turning at ledges and walls; one stomp kills it;
  touching it from the side while it patrols hurts the player;
- when the player is ahead of it, within 64 / 80 / 100 px and no higher above its head than away (a 45 degree cone),
  it leaps (vy -(base + 0..3), vx base + 0..3 towards them, base 1 / 2 / 3; gravity 0.25 px/frame^2). In the air it
  cannot be stomped (the player only bounces); touching the player there makes it cling instead of hurting;
- while it clings (position: player + 2 px ahead, 4 px up) the flag is set; the player must turn round ten times to
  shake it off, then it is thrown away (base 2) and patrols again;
- port: once shaken off it cannot cling again, nor hurt, until it has landed (without this it clung again on the same
  frame to a player on the ground). UNVERIFIED what the original does in those first frames: after the tenth turn it
  turns collisions back on (`0x3298E`) and its flight handler has no timer (`0x32A86`);
- VERIFIED (disassembly of the player code): while the flag is set, the jump is 2 px/frame slower upwards
  (`0xA458`), getting down is skipped (`0x7778` standing, `0x8C80` walking: down held, so no crawl and no camera look
  down) and so is the plain form's ledge climb (`0xAB82`). The powers are not affected: VERIFIED in the emulator by
  setting the flag by hand (helmets 1 to 5 and 8 still act). All three are in the port.
Random numbers of the original come from the world's generator here (not the original's sequence).

**Enemy type 25** (code `0x32BBE`), a bouncing fireball, read from disassembly:
- gravity 0.0625 / 0.125 / 0.1875 px/frame^2 and sideways speed 1.5 / 2 / 2.5 px/frame (spawn word 0, 1, 2), going left
  first; walls turn it round; floors and ceilings reverse the vertical speed plus a random amount of up to 0.25 px, and a
  rising bounce is capped at 3 / 4 / 5 px/frame; any stomp or shot destroys it;
- a floor bounce leaves an ember on the floor (two ahead of the ball, only on flat floor, at most 5 alive, 150 frames);
  UNVERIFIED that embers hurt: inferred from them having contact boxes and not the "no collision" flag.
- terrain codes are those of the object routine `0x16F0`. Off a slope the last step is taken back and the speeds change
  places, as for the ball: (-vy, -vx) off a slope rising rightwards (`0x32D16`), (vy, vx) off the other (`0x32DD2`);
- a slope bounce leaves a spark (code `0x330D0`, stream `0x330C2`, 150 frames) on the slope cell behind the ball, if
  that cell is a slope of the same kind. Embers and sparks share one count of five, and both go when out of the picture;
- the picture follows the direction of flight (`0x32F3E`, tables `0x32EDC` and `0x33080`): nine angles from up to down,
  mirrored when flying left, two pictures each, alternating every 5 frames. VERIFIED (compared with the running game:
  2480 of 2480 object frames on levels `0B`, `13`, `19`, `1F`);
- its death picture is the common puff (`0x345E4`).
The slope bounce and the sparks are VERIFIED (disassembly) only: the five levels with fireballs (`0B`, `0C`, `13`, `19`,
`1F`) have few slopes or none, and no ball reached one in the trials.

**Types 15 and 24: heading engine** (code `0x34D54` and `0x35898`; routines `0x35326` pick, `0x35444` load, `0x35008`
accelerate, `0x35056` contact dispatch), read from disassembly (VERIFIED (disassembly), nothing played):
- a heading is four longs: target vx, target vy, acceleration x, acceleration y (0 = 0.047 px/frame^2); the acceleration
  always works towards the target. 16 headings sit at `0x35344` (the compass: speeds 0, 1, 1.5, 2 px/frame); one is
  taken from the random number xor the x position, and lasts a period, then the next is taken. Walls reverse vx and floors
  and ceilings vy, each with the target set to 0. Objects only run while near the view (window `0x320E2`: -0x1A4..0x2E4 by
  -0x1A4..0x284 from the camera); outside it the original deletes them, the port freezes them.
- the spawn word picks a variant: flags "doubled accelerations" (word 1, 2) and "doubled target speeds" (word 2).
- type 15, a flying machine, HP 2 (first hit breaks its cover and knocks it down 4 px/frame, showing a rider drawn 4 px
  ahead and 11 above; the second kills it, falling at 3 px/frame). Period 60 frames. Word 1 and 2 chase: when the player
  is below and within 48 px sideways it holds its height and accelerates towards it (2 px/frame, 0.0625 acceleration).
  When the player is below and within 2 px sideways, and no other one is bombing, it stops and drops bombs: three, 5 frames
  apart (4 countdowns, the last one only ends it), 4 px ahead and 10 below, falling 3 px/frame until they meet terrain
  (box 6x8); it then waits 50 frames. UNVERIFIED that a bomb hurts the player: it has a contact box. Flag `0xFFFFFA27` is
  only the "one attacker at a time" flag, no player code reads it. A random start of bombing exists in the code (5/256 per
  frame) but is switched off for every variant.
- type 24 is not a platform: it is the same flyer (a whirlwind), HP 1, period 60 / 40 / 30 frames by variant; after the
  first random heading it takes the 16 headings at `0x35A0C` in turn (diagonals at 1.5 px/frame). Its contact handler
  pushes the player sideways only when player flag `0xFFFFFA68` is set (a power the port does not have: UNVERIFIED what
  sets it, written at `0xA838` and `0x8190`), so here it hurts like any enemy.

**Type 12, a swooping bat** (code `0x34664`), VERIFIED (disassembly): a script per variant (`0x346EE` table, words of
(frames, command)): 0 wait, 1 fly sideways (0.5 px/frame, +0.0078 per frame up to 1.5, turns at walls), 2 turn round,
3 face the player, 4 swoop, 5 fly sideways while looking for a dive, 6 climb back to its home height (+0.0156 acceleration,
a glitch resets it from -0.94 to -0.5), 255 restart. A dive starts when the player is below and on the line
`y = bat y + 3 * dx` (bat facing left, dx = bat x - player x) or `+ -2 * dx` (facing right), within 8 px. The swoop is a
list of (vx, vy, frame, frames) at `0x34554` (pixels per frame; mirrored when facing right) with a turn round and an egg
(drops with the bat's speed, 3 px/frame down, box 16x8) in the middle; the table has a second list that nothing uses.
The next command of a script is read on the frame the previous one ends. A new contact with the player during a
bounce or the climb home ends it, and turns a bat that is flying level; while the touch lasts nothing more reaches it.
The list writes only the whole pixels of both speeds, so the fraction left by the flight stays (a "-1" may well be
-0.25). VERIFIED (disassembly, compared on level `44`).
Touching terrain in a swoop bounces it off (2 px/frame wall, 3 up from a floor, 3 down from a ceiling, slowing) and it
then climbs home. Off a floor or ceiling it keeps moving sideways while it bounces; a second contact, the climb home or
the end of the list all go on with the next command of the script, both speeds cleared (`0x346C4`). Beaten, it goes on on foot (see "Effects"). (The random start of bombing of type 15 is switched off for every variant, so it has none.)

**Enemy type 0** (code `0x3A392`, walker `0x3C026`/`0x3C0D2`), VERIFIED (disassembly): a 14x30 creature, hits = spawn word + 3
(3, 4, 5), speed 0.5 / 1 / 1.5 px/frame by the word, body half-width 11 and height 32; no timed turns. Only the player's
helmet attack (contact code `0x1C`) hurts it; a stomp (not handled by it) leaves it untouched, and contact from the side
hurts the player. The first record of a level's object list is often an all-zero record that reads as type 0 at (0, 0): it
is padding and is skipped by the converter. In the port only the helmet powers can kill it.
It burns: at the first frame of each round of its walk (frame `0x658`, `0x3A542`) it leaves a flame on the floor
(`0x3A63C`; frames `0x684`..`0x698`, six ticks each), if the three cells under it are solid and fewer than seven burn
(`0xFB44`). A flame lasts 150 frames or until it is out of the picture, hurts on touch without a bounce, box 12x4 on the
floor. VERIFIED (level `06`: a flame every 36 frames, 18 px apart; landing on one). The colours 1..7 of the walker and
its flames turn (`0x3A48E`): three sets (longword at `0xA1032` + 12 x variant), in the order 0, 1, 2, 1, three frames
each. VERIFIED (palette buffer watched on level `06`).
Whether the player bounces off it when landing is UNVERIFIED (the port bounces).

**Enemy type 27** (code `0x361AE`), a stone head, read from disassembly:

- waits 60 frames plus a random part, then, as soon as the 28 x 28 box above the player is free of solid cells and inside
  the level, appears there (animation `0x3647E`, harmless): 80, 60 or 40 px above (spawn word 0, 1, 2; table `0x361A2`);
- falls with gravity `0x4000`, `0x6000` or `0x8000`, at most 6 px/frame; blows are ignored while it falls;
- on the ground it faces the player and plays `0x363FE` (148 frames); a stomp or an attack destroys it (`0x36468`);
  otherwise it fades (`0x36456`, harmless) and starts waiting again.

Port choice: the random part of the wait is 0..127 (UNVERIFIED).

**Enemy type 29** (code `0x364A0`), an armoured hopper, read from disassembly:

- hits 2, 3 or 4 (spawn word 0, 1, 2 and up); hops at 1 px/frame, vy -2, gravity `0xFA0`, turning at walls and 64 px from
  the level's bounds (words `0xF93A`/`0xF93C`, taken as the level's sides: UNVERIFIED);
  it hops as soon as it appears, rightwards (`0x3651E`, seen on level `46`); the list of spawn states at
  `0xF8FE` holds 30 records, and level `46` has 32: the 31st state lands on `0xF93A` (a bug of the original), so the
  hopper there turns leftwards after every rest (VERIFIED in the emulator, reproduced);
- can be hurt only while it rests between hops (`0x367AE` 80 frames, then `0x367B4`); a hit throws the player up at
  3 px/frame and leaves it out of reach while it plays `0x367CC`;
- the last hit plays `0x367FA`.

- off a slope (`0x36706`, `0x36720`) the two speeds change places as for the ball and it turns round, without landing;
- it lands on full blocks; it rests only if the cell at (x + 2, y + 8) holds something (`0x33286`), otherwise it hops
  again at once, and a resting one hops as soon as that cell is empty;
- the hop after a rest takes the speed it had when it landed;
- dying with that cell empty it goes down at 2 px/frame, through everything (`0x36664`).
These four are VERIFIED (disassembly) only. The port takes the speed of the hop in progress where an immediate second
hop happens before any rest (the original reads a register whose first value is UNVERIFIED).

**Enemy type 17** (code `0x3D518`, per-frame `0x3D606`, walker `0x3E392`/`0x3E546`), a guard, read from disassembly:

- hits = spawn word + 2; 0.5, 1 or 1.5 px/frame (the base speed 0.5 is inferred from type 16); further than 128 px sideways
  it turns to the player;
- shield up (frame `0xA04`) against a player 32..80 px above and within 16 px sideways, kept while above within 96 px, or
  for helmet 3 while more than 4 px above; shield low (`0xA08`) for helmet 3 within 48 px at about its height, or for
  helmet 8 with the first object of the list at `0xF866` within 90 px (read as the bolt: UNVERIFIED);
- behind the shield it stands still and blows are ignored;
- otherwise a blow takes a hit (hurt `0x3D504`, 20 frames; death `0x3D50A`);
- leaps (vy -4.5, gravity `0x2800`, vx 1 px/frame rightwards or 1.5 leftwards) after 300 and 50 frames in turn; a blow on the
  way knocks it down.
- Measured against the running game (level `56`): it chooses the way it faces only as the shield goes up, not while it
  holds it; the count to the next leap stands still while it falls (level `31`); the leap comes after that frame's walking step.
  The running game walks on the moment it lands, but its 40 frame animation starts over about 4 frames later (seen on
  level `56`), and the leap is timed by that animation. The port stands those 4 frames instead: walking through them
  agreed no better in the games compared, and failed one fixed script. A shield already up is
  kept only by the player's place; helmet 3 overhead raises a low shield, it does not keep a high one (disassembly).

- Charging player (flag `0xFFFFFA6E`), VERIFIED (disassembly):
  - with no shield raised and the player within 80 px sideways, it leaps at once, the way it faces and without the walking
    step (`0x3D74A` -> `0x3D9A4`); VERIFIED too by forcing the flag in the running game (levels `31`, `56`);
  - on the ground any side touch of a charging player throws it away, shield or not (`0x3D698`);
  - in the air (`0x3D878`) only stomps and side touches are looked at, not powers. A side touch counts when the player
    wears helmet 7 and shows frame `0x228` or lower, which of that helmet's pictures are those of the charging run;
  - a blow in the air stops its sideways movement; the last one makes it fall with gravity `0x1800`.

**When objects run**, VERIFIED (disassembly):

- the level's object block gives the record list (`0xF8F6`) and its sections (`0xF8F2`): each section has a left bound and
  three graphics slots, the next section's bound follows; every level has a single section (bounds 0 and 32000). The list is
  a count word (the low byte is the number of records) and records of 8 bytes: type, mode, spawn word, x, y;
- the spawner (`0x36814`, every frame) creates a record's object when its position is within -128..448 px horizontally
  and -128..352 px vertically of the camera. After the first pass it never creates one inside -32..352 x -32..256;
- a table of one word per record (`0xF8FE`, set up at `0x31F8E`) follows its state, from the record's mode byte:
  0: after its removal it comes back after 360 frames; `0xFF`: never again; n = 1..4: a generator, which makes one every
  n x 240 frames and has at most 3 alive;
- removal for being far (`0x32054`): outside -420..740 x -420..644 of the camera, or -260..580 x -260..484 with more than
  20 objects active. The second walker engine (`0x3E8BA`) keeps its objects while 10 or fewer are active, unless they
  leave the level. Removal and death treat the record alike;
- the spawn word is passed on unchanged (values such as 66 or 130 are really that large).

## Helmet attacks (reconnaissance for the plan, 2026-12-21)

VERIFIED (read from disassembly, nothing run) unless noted. Helmets are numbered 1..9 in `0xFC46` (0 = none); the maximum hit
points per helmet are the bytes at `0xBDB6` (2, 3, 3, 3, 3, 3, 5, 3, 3, 3 for helmets 0..9).
- Attacks are separate objects, not a hit box on the player. One routine (`0x1D84`, called for two attacker lists, `0xF862` and
  `0xF5A0`) tests each attacker's frame boxes (table `0x30BF4`, facing taken into account) against every object of the target
  list at `0xF866` (objects with `+0x3D` set are skipped). On overlap the target gets contact code `0x1C` or `0x2C`, chosen by
  a table of words at `0x1EBE` indexed by the target's class byte `+0x3A` (`0x1C` for classes 0, 1, 4-7, 12, 14, 15, 21-25, 27,
  29-31; `0x2C` for 3, 8-11, 13, 16-20, 26, 28; class 2 gets 0), and the attacker gets code 4 (it is consumed). Attacks that
  show a frame between `0x1160` and `0x1180` take another branch. This is how the type 0 walker gets hurt.
- The special button (C, `0xF813` bit 5, tested at `0x8CB6`) starts the power of: helmet 8 (object `0x89D2`, one at a time by
  flag `0xFA65`, the player stops), helmet 3 (object `0x868E`, one at a time by `0xFA6F`), helmet 5 (object `0x86FA`, only
  on the ground, at most 7 alive by counter `0xFB70`). Helmet 4 works on Start with A (run) held while it has at least 2 hit points
  (`0x8C2A`, flags `0xFAB8`, animation `0x8B36`; object `0x86FA` is created at `0x7730`). Helmets 1, 2, 6, 7 and 9 have no
  C-button handler: their abilities are in movement code (`0x9A20` for helmet 1, `0xAF7A`/`0xA96E` for 6, `0xA72C`.. for 9).
  UNVERIFIED which game name belongs to which number; the objects' own code is not read yet.
  Names matched by looking at the extracted sprites against common knowledge of the game (UNVERIFIED from the ROM): 1 Skycutter,
  2 Cyclone, 3 Red Stealth, 4 Eyeclops, 5 Juggernaut, 6 Iron Knight, 7 Berzerker, 8 Maniaxe, 9 Micromax.
- Down held crawls (`0x8C7A`), except in helmets 5 and 9: that is not an attack.
Plan for the work (agreed with the user, who asked for all the helmets): (1) read each power's object code and sprites,
(2) add `World::helmet` and attacker objects with boxes to the simulation, (3) one helmet at a time, (4) pick-ups from prize blocks.

### Helmet powers 8, 3, 5 and 4: the objects read (2026-12-21)
VERIFIED from the disassembly (nothing run). Task helpers: `0x248` = wait N frames (word argument), `0x24C` = wait one frame,
`0x23C` = create a task (resume address into `+4` of the new node), `0x258` = end the task, `0x260` = create an object node.
Velocities are 16.16 longs; the code writes only the high word, so "5" means 5 px per frame. Frame boxes: table `0x30BF4`.
- **Helmet 8** (task `0x89D2`, started at `0x8CD2` on C when flag `0xFA65` is clear; the player's vx is zeroed, pose animation
  `0x8B4E`, 17 ticks, frames `0xDC..0xE8`). The task waits 6 frames, then spawns a small object (animation `0x8B86`, 4 frames x 2
  ticks, box 4x14) at the player's X and Y-16, moving horizontally at 5 px/frame plus the player's vx, facing the player's way;
  every 12 frames the sprite is mirrored (spinning look). It flies until: the block at its position has type `0x6000` (wall), it
  leaves the window (camera X-16 .. +0x160, camera Y-16 .. +0x100), or contact code `+0x38` is set (it hit an enemy). On wall hit
  it stops and plays the puff `0x8BDE` (4 x 2 ticks). UNVERIFIED: where `0xFA65` is cleared (no direct write exists; probably a
  block clear or an indexed store).
- **Helmet 3** (task `0x868E`, C when `0xFA6F` is clear; pose animation `0x8B3C`, 12 ticks, frames `0x2C4..0x2D0`). The task waits
  8 frames, then makes an invisible-looking hit box (frame `0x1134`, box 12x16 at (-6,-8)) 28 px in front of the player at Y-10 for
  4 frames; on contact (`+0x38`) it plays sound `0x5A`. `0xFA6F` is also read by the movement code at `0xB00A`.
- **Helmet 5** (task `0x86FA`, C, only while the player's animation-enable `+0x15` is clear = on the ground, and fewer than 8 live
  throwables `0xFB70`). The player shows pose `0x8BD8` (11 ticks, box 46x15 at (-23,-15)); an attacker object follows the player
  with animation `0x8BA2` (11 ticks, same 46x15 box: a sweep around the player, tested by `0x1D84`). On the 3rd frame it spawns a
  child task (`0x87B0`): a bouncing throwable (animation `0x8B98`, box 6x7) placed 26 px in front of the player at Y-8, vx +-4,
  gravity +0x1000 (1/16 px/frame^2) on vy, at most 4 bounces: on a wall vx is reversed and decays by 1, on the floor vy is
  reversed and scaled by 3/4 (`v' = -v/2 - v/4`), dies on 0 bounces, off-window or hit. Death
  puff `0x8BDE`, sound `0x24`.
- **Helmet 4**: Start with A held (`0xF812` bits 7 and 6; not A+C, measured) with at least 2 diamonds (`0xFC42`, see the correction below): sets `0xFAB8 = 0x8001`, remembers the
  facing in `0xFABE`, pose animation `0x8B36` (10 ticks, frame `0x360`), sound `0x3B`. C alone sets `0xFAB8 = 1`. `0xE790` counts
  `0xFAB8` up to 3: the effect itself is not read yet.
- Not read yet: helmets 1, 2, 6, 7, 9 (movement-code abilities) and the effect of `0xFAB8`.

### Helmets 4 (effect), 1, 2, 6, 7, 9: what the movement code does (2026-12-22)
Read from the disassembly, nothing run. What a helmet "is" is named only by behaviour; which game name belongs to which number
is UNVERIFIED. The helmet number is the word at `0xFC46`; compares against it are spread over the movement code (count of
`cmpi.w #n,(0xFC46)` sites in the ROM: helmet 1 13, 2 2, 3 8, 4 9, 5 21, 6 4, 7 1 (enemy side), 8 6, 9 17), so each helmet is
a set of small branches, not one routine.
- **Helmet 4 effect** (`0xE49A` and following, state word `0xFAB8`, facing `0xFABE`): C alone sets `0xFAB8 = 1`; A+Start needs 2 hit
  points and sets bit 15 as well. Each frame `0xFAB8` counts up (`0xE79C`); from the 3rd step on, one more block of a horizontal
  row in front of the player is processed per frame by `0xE446`: a cell whose type bits are `0x2000` is removed (the cell is
  rewritten and the tile redrawn). So it digs a row of type-2 blocks. Bit 15 (A+Start): creates object `0xEADE` (three stacked
  sprites drawn in front of the player at 16 or 24 px) and subtracts 2 from `0xFC42`. UNVERIFIED: which block
  type 2 is in our `BlockKind` (prize and breakable boxes are the candidates).
- **Helmet 1** (walk code at `0x9A20`, taken only while `0xFA65` is clear): different ground speed rules: acceleration `0x2000`
  per frame up to `0x20000` (2 px/frame), or `0x4000` up to `0x40000` (4 px/frame) when the direction flag `0xF814` is held;
  above 2 px/frame without it, it slows by `0x2000` back to 2. UNVERIFIED which input `0xF814` is. Jump start (`0xAD00`):
  when `0xFA6A` is set it probes the cell 33 px above (`0xB43A`); else sets `0xFA69`. `0xFA6A` is read in six places: probably a
  ceiling or wall state (UNVERIFIED).
- **Helmet 2** (`0xACBA`, `0xB18A`): the jump start sets `0xFA68`. While it is set the player sprite is picked by a rotation
  counter (`0xFA76`, frames from `0x398` in steps of 4, wrapped at `0x300 >> 8` entries): a spinning jump (`0xB2A4..0xB2D8`).
  Enemy code reads the same flag (`0x35986`, and type 24's push, see "To verify later"). So `0xFA68` is "spinning".
- **Helmet 6**: (a) landing check `0xAF7A`: when falling at 4.5 px/frame or more (`D6 >= 0x48000`) or `0xFA6B` is set, it probes
  the block below (`0xBBE2`) and, for block types 0..5, calls one of five handlers (`0xAFF0`, `0xDEFA`, `0xDEF6`, `0xDF02`; two
  types do nothing); then the player bounces with vy = -0x8000. A ground-pound that breaks blocks (UNVERIFIED which). Sound `0x4C`
  at `0xA96E`. (b) C near a wall (`0x7678`): probes the column `FA78+1` px ahead with `0x922C` (type `0x6000` = solid, `0x7000`
  = harmful, sets `0x28`); if solid, `0xA276` starts a state with `0xFA62` set, vy = -0.25 px/frame and `0xFA56 = 4`: climbing a
  wall (UNVERIFIED).
- **Helmet 9**: no crawling and a short body: `0x922C` probes only 15 px instead of 31 for helmets 5 and 9 (and for state
  `0xFA56 = 1`). In the air (`0xA9E8`) it plays sound `0x22` and, if not rising, sets vy = 0, `0xFA66` and animation `0x8B6A`;
  `0xA5EA` then runs a state where `0xFA98` grows by `0x800` per frame: a glide or flutter (UNVERIFIED).
- **Helmet 7**: no player-side branch at all. Its only test is in the code of enemy type 17 (`0x3D8A8`): if the player's frame id
  is `0x228` or lower the enemy takes contact code `0x2C` (as if hit). The "fast run" animation table `0x9688` belongs to it
  (MISTAKES.md). Type 17 also tests helmets 3 and 8 at `0x3D6E4`, `0x3D76C`, `0x3D77C`, `0x3D7C2`: it reacts to helmets.
- Helmets 5 and 9 are short: their player frames and boxes differ (UNVERIFIED sizes).

### Helmet powers: what the engine does (2026-12-22)
- **Player sprites per helmet** (VERIFIED by building the files and looking at them): idle frame = word at `0x79B2 + 2*helmet`;
  walk = pointer at `0x9618 + 4*helmet` to 6 frame ids (0 = special code, helmets 1 and 5); air = 4 words at `0xB3B8 + 8*helmet`
  (rising, rising, falling, falling); crawl = pointer at `0x84A2 + 4*helmet` to 3 frames (0 for helmets 5 and 9, which do not
  crawl). The skid frame (`0x959E`) is used for helmet 0 only; other helmets show their idle frame there (UNVERIFIED). Each helmet
  has its own palette: the converter checks that all frames of one helmet file share it.
- **`0xFA65` (helmet 8) is cleared by the frame chooser at `0xB334`** once the pose animation `0x8B4E` has ended (VERIFIED by
  reading), not by the bolt. The engine does the same: the pose lasts 17 frames; a new press is possible then, even while the
  bolt still flies. In the original the movement code returns early while the flag is set; the engine only stops steering on
  the ground (UNVERIFIED for the air).
- **Helmet 8 as built:** pose 17 frames, bolt after 6 frames at (x, feet-16), 5 px/frame plus the player's speed, mirrored every
  12 frames, ends on a solid cell, outside the window (16 px margin) or on the first enemy it can hurt (box 4x14). The death
  puff `0x8BDE` is the common puff (see "Effects"). A hit calls the enemy's stomp reaction, but kinds that
  cannot be stomped die of it (UNVERIFIED: the original chooses by the class table `0x1EBE`).
- **Helmet 3 as built:** pose 12 frames (walking is not stopped), after 8 of them an invisible box 12x16 appears 28 px in front of
  the player and 10 above the feet for 4 frames; the first enemy it overlaps takes the hit and ends it. NOT done (UNVERIFIED
  what it means): while `0xFA6F` is set the movement code at `0xB00A` looks at the cell under the feet and, if its word has bit
  15, breaks it through `0xDEEA` with a bounce of -3.5 px/frame (the same block-type table as helmet 6's landing).
- **Helmet 5 as built:** pose 11 frames (a single frame held), on the ground only and with fewer than 8 tosses flying. A box
  46x15 around the player (the sweep, drawn with its own animation) hurts the first overlapping enemy on each of 11 frames. On
  the 3rd frame the toss starts (26 ahead, 8 above the feet, 4 px/frame): gravity 1/16 px/frame^2, four bounces in all (wall:
  reversed and one pixel slower, at least 1; floor or ceiling: vy becomes -3/4 vy), ends on the 4th, on an enemy or outside the
  window. Probes are the original's (the cell at the toss's position, looked at when a step crosses a block edge; the downward
  probe is made every frame because the original's comparison there is always true). The toss art is not in the streamed
  format: it is drawn as its box. UNVERIFIED: whether the sweep hits one enemy per frame or all of them; the engine hits one.
- **Helmet 2 as built (spin):** a jump that starts on the ground sets `World::spinning` (the original's `0xFA68`, set at `0xACC4`)
  and shows the 3 spin frames `0x398..0x3A0`, two ticks each (the counter at `0xB2A4`: it advances by 128 of 768 per frame),
  until the player lands. Falling off a ledge is no spin; where the original clears the flag is UNVERIFIED (landing is assumed).
  What the spin DOES is only partly read and not built: contact code `0x18` is ignored while it is set (`0xB69E`), and the
  whirlwind enemy (type 24, `0x35986`) pushes a spinning player sideways at 2 px/frame and makes it bounce back at half that.

**Correction (2026-12-22): `0xFC42` is the diamond counter, not hit points** (VERIFIED by reading: it is incremented by two
pick-up routines with thresholds 20, 50 and 99 and capped at 99). The current hit points are `0xFC40`, clamped to the helmet's
maximum from the table at `0xBDB6` (`0xB704..0xB72C`). So helmet 4's A+Start attack needs 2 diamonds and costs 2.
- **Helmet 4 wave (A+Start) as read:** per frame `s = 0, 1, 2..`: a hurt box 8 px wide at x = player +- (34 + 8 s) (towards the facing
  taken when it started), top at feet - 19 - 2 s, height 16 + 4 (s & ~1) capped at 80 (the frames `0x1160..0x1180`, boxes 8 wide
  and 16..80 tall). It follows the player's position each frame and ends when its tip leaves the window. The effect is drawn
  with hardware sprites built from tile tables (not extractable yet): the engine draws its box. UNVERIFIED: whether it hurts
  each enemy once or every frame. The C-only mode (showing hidden blocks, `0xE446`) is the beam.

## Prize box contents (read 2026-12-22)

Read from disassembly; nothing here has been compared with the running original.

- **Where the content lives. VERIFIED (code and data):** a prize group is a level object of kind 1 with `count`, `vertical` and then one
  word per cell. The level builder (`0x123DC..0x12480`) writes the cell as `0xE101` when bit 15 of that word is set, else `0xE102`, and
  appends an 8-byte record to the per-level list pointed to by `0xF8D4`: cell address, column, row, the whole word. Only the low four
  bits matter later (the word is shifted left by 2 and used as an index into a 16-entry table, so bit 15 drops out).
- **Words found in the 106 levels:** `0` (2729 cells), `1..15` (about 1100 cells together), and `0x8000`/`0x8003`/`0x8007`/`0x800A..0x800E`
  (178 cells). So the content kind is `word & 15`, and 0 is by far the most common.
- **Two hits for `0xE101`. VERIFIED (code):** a hit on `0xE101` only plays the bump and turns the cell into `0xE102` (`0x101D8` path, no
  item). A hit on `0xE102` bumps, turns the cell into `0xE001` and starts two small tasks, one of them the item spawner (`0x10330`).
- **The spawner. VERIFIED (code):** it searches the sorted list for the cell, reads the content word and jumps through the table at
  `0x102F0` (16 entries; kinds 0 and 15 share the first routine).
- **Item codes. VERIFIED (code):** each routine sets the item's contact code at `+0x3A`: kind 0 = `0x64`, kinds 2..10 = `0x6C, 0x70 ... 0x8C`
  (step 4), kind 11 = `0x90`, 12 = `0x94`, 13 = `0x98`; kinds 1 and 14 set it elsewhere. The hit routine (`0x1D5A..0x1D74`) gives any
  contact code `>= 0x64` to the player's object (`+0x3A`, with `+0x38 = 0x28`).
- **Helmet items. VERIFIED mapping (2026-12-22, by colour):** kinds 2..10 are nine routines that load a three-word descriptor from ROM and use codes
  `0x6C..0x8C`; the helmet numbers 1..9 would follow in order. `0x10CEC` removes any other helmet item on screen first (codes `0x6C..0x8C`).
- **Kind 0 (most likely a diamond). UNVERIFIED:** falls with gravity `0x1388` per frame, lives 500 frames; kind 1 (`0x10A90`) adds 10000 to
  the score at `0xFC4C` and gives a life (`0xFC3E`, capped at 99) each time the score crosses a multiple of 50000 (the divisor is
  `0xC350`; an earlier line of this note said 100000, wrong).
- **Counters. VERIFIED (xrefs):** `0xFC3E` lives (HUD routine `0xBF2A`, cap 99), `0xFC42` diamonds (cap 99, sounds at 20 and 50),
  `0xFC4C` score (cap 9999999), `0xFC44` level number.
- **Not found yet:** the code in the player that consumes the item code (who writes the helmet number; `0xFC46` has only clears and the
  copy from `0xFBD0` at `0x7CD0`, and `0xFBD0` has only clears, so it is written through a pointer).

**Struck down with a helmet on. VERIFIED (code `0xB7EA`; timed on level `00` with helmet 1):** unless he has fallen out
of the level, the change routine (`0x7C40`) first takes the helmet off (47 frames for helmet 1, its script) and only
then is the player thrown; crushing comes the same way (`0xB66C`).

**Lives and loss. VERIFIED (code):** a new game sets 3 lives (`0xD3CC`); the death routine (`0xB830..0xB840`) decrements them, clears the
helmet (`0xFC46`) and sets the hit points back to 2. The diamond counter is cleared only by a new game (`0xD3DA`).
**Kind 14 (`0x108CA`). VERIFIED (code, and counted in the emulator on level `1E`):** ten flying objects; the table at `0x108AC` lists one index or `0xFF` for each of 30 frames (four at once, six from the 24th); each
is read as one diamond. Kinds 11, 12, 13 (`0x10706`, `0x1076C`, `0x107F2`) are falling bonuses that play a sound when taken (12 also
counts in `0xFB55`); what they give is not known. Each routine first calls `0x10848`, which turns the item into a plain kind-0 one
when the same box has already been emptied (a list of up to 40 per player, by place and level, filled when the box is
opened; reproduced in the engine).

### Prize contents: what the engine does
- The converter writes the content (word & 15) and the two-hit flag into `TRIG`; a hit on a two-hit box shows `0xE102`, the next releases.
- VERIFIED (emulator, one box, compared frame by frame): the item appears about 34 frames after the hit, when the box
  has finished bouncing, falls out through the bottom of the box, and a crouching player picks it up with the lower box.
- The item starts just inside the box, falls through open cells (gravity `0x1388` per frame, as in the original) and lives 500 frames
  (800 for helmets, UNVERIFIED lifetime; original is 300 + a blink phase). Only one helmet item lies around.
- A diamond taken flies to the counter and is counted on arrival, 33 frames later (VERIFIED, compared on level `02`).
- Pick-up by overlap of the player's box with a 16x16 box. Kind 0/15 = 1 diamond (cap 99), 1 = 10000 points, 2..10 = helmet 1..9
  (UNVERIFIED mapping), 14 = 4 diamonds (UNVERIFIED), 11..13 = taken, no effect.
- A death in the app (`level_player_died`) costs a life and the helmet; with no life left the counters start over (a game over screen
  follows; it is the engine's own). A tiny HUD shows diamonds, lives and the helmet number.

### Helmet 6 on a wall (read 2026-12-23)

VERIFIED (code `0x7678`, `0xA276`-`0xA426`, probe `0x922C`); not compared against the running game.

- the special button, pressed with a solid cell 1 px beyond the player's half width, anywhere along the body, grabs the
  wall: vy = -0.25 px/frame;
- every frame an acceleration grows by `0x80` (at most `0x1800`); a fresh press takes `0x1800` from it (not below
  `-0x800`); it is added to vy, held within -1.5..4 px/frame;
- jump leaps off; the direction away from the wall turns round and lets go; being hurt lets go;
- when the cell 24 px up beside the player is no longer solid, the player is thrown up at 4 px/frame;
- poses `0x4B8`, `0x4B4`, `0x4B0` by a phase 0..191 that advances with vy.

### Helmet abilities against the running game (read and compared 2026-12-28)

VERIFIED (same button script on the original and the engine for all nine helmets on level `02`; positions compared
every frame, pictures by eye).

- A power shows 2 frames after the press: pose, the hold on the ground, the shot and the wave all start that late. The
  walking player's speed is cleared on the press itself. The tank is slower still: smoke after 2 frames, skull at the 6th.
- Which powers exist depends on the state the player is in, not on one common test. Standing (`0x766E`): helmet 6 grab,
  3 strike, 8 bolt, 5 shot, 4 beam. Walking (`0x8CB6`): the same without the grab. Jumping (`0xA7F8`): 8 (its own pose,
  `0x8B60`), 2 spin, 1 turn over, 5 shot, 4 beam; no strike and no grab. A held C while falling turns helmet 3's sword
  down (`0xB340`).
- **Helmet 1**: the board keeps its own pace lying down as well (`0x9A0A`), goes on when the rider gets up, and in the
  air meets walls as a walker does. A press turns it over and restarts a turn already under way (`0xA864`); upside down
  it needs room above (`0xA848`). Upside down it rises faster while neither jump nor right is held, to 7.5 px/frame at
  most (`0xB1A4`). Two sprites (`0x98F2`): the rider, frames `0x13C`..`0x150` in the order of the pairs at `0x96AC`, and
  a flame behind (`0x12C`..`0x134`) that runs twice as fast with A held.
- **Helmet 5**: two sprites, the tank (`0x474`..`0x480`, one step per 16 px/frame of speed, also in the air) and the
  gunner (`0x975C`: `0x448`, a waving flag in the air, `0x438` firing, ducked `0x42C` while down is held or a solid cell
  is where his head is, `0x96E8`). The shot (`0x86FA`) is the same on the ground and in the air. Skulls use the player's
  colour line.
- **Player colours**: a helmet's line is the twelve words at the set's own entry of the frame table; entries 13..15 are
  black.

### Type 35: the three flying heads (read 2026-12-23)

VERIFIED by reading, and the frames by rendering them; not compared against the running game.

- One spawn record (level order 0x1E) makes three heads (`0x37DB4`) at x, x-200 and x-450, each with 30 hit points and its
  own movement script (`0x398F0`, `0x39988`, `0x39A1A`): (frames, vx, vy) at half speed until a negative count.
- Damage (`0x3A292`): contact codes `0x1C` (power) and `0x2C` (landed on); `0x20`/`0x24` (sides) only while charging.
- A player whose y is within 64 px above the head's makes it face them, play `0x39FC6`, throw a boomerang (`0x3A1EA`,
  frames from `0x3A308`; 3 px/frame, -`0x7D0` a frame, 400 frames) 24 px ahead, and turn back with `0x39FD8`.
- When the third dies, the level's flag object (pointer at `0xFA30`) is switched on (`0x39EC2`).
- Boss types: 32 (level order 0x33, the last), 34, 35, 36 (0x10, 0x1E, 0x2A).

### Type 36 and the eyes of the heads (read 2026-12-23)

VERIFIED by reading, and the frames by rendering them; not compared against the running game.

- Type 36 (`0x37C14`) is the same three heads (`0x39478`, `0x39598`, `0x396BE` with `D2 = 1`) at the spawn, 100 left and
  150 up, and 300 up, with scripts `0x39AB2`, `0x39C2E`, `0x39D80`. Instead of a boomerang they throw an orb (`0x3A0D2`):
  3 px/frame for 50 frames, then at rest for 200; a power or a stomp pops it.
- Each head of both types has two eyes (`0x38C92`.., `0x39022`..): frames `0xE20`..`0xE3C`, one per direction towards the
  player (`0x37A22`), placed 37 px up and sideways by the tables at `0x39416`/`0x3946E` (negated when facing right).
- Their art (and the orb's) is in the graphics block of type **33**, not the head's: object class `0x21` selects it
  (`0x32146`).

### Type 34: the column of heads (read 2026-12-23)

VERIFIED by reading, and the frames by rendering them; not compared against the running game.

- Type 34 (`0x381D6`) uses the heads of type 36 with `D2 = 0`: at the spawn, 72 and 144 below it, all three on one
  script (`0x39872`, a square of 180 px at 0.5 px/frame), 20 hit points each. They throw orbs (`D1 = 0` at `0x397E4`).
- Nine pieces of a column (`0x38494`..`0x38884`, frames `0xEDC`, `0xED8` x7, `0xED4`, from 90 px above to 174 below)
  follow the same script and have no contact code.
- When the third head dies each piece flies off with its own speeds (up 6..8, sideways 0.5..0.875 px/frame, gravity
  `0x1B58`) until it is below the view.

### Type 32: the last boss (read 2026-12-23)

VERIFIED by reading, and the frames by rendering them. Compared with the running game (2026-12-24): the little head
follows the same path for 219 frames. It starts two frames after the level does, stops on the last frame of its chase,
compares whole pixels when steering (level with the player counts as short of him) and appears where the mouth was one
frame before. Landing on it follows the general contact rule, from the first frame of a fall.

- `0x373C0`: two mirrored halves of a face (frame `0xDF0`), a mouth (`0xDF4`..`0xE04`) 31 px below, red strips
  (`0xE18`) behind, and twelve eyes (`0xE20`..) at x -/+ 12, y -86 + 16 n. It ignores the terrain.
- Each frame every part gets the same velocity: 0.5 px sideways towards the player (only after 4 blows), down
  `0x4800` or up `0x5000` so that the mouth stays about 40 px below his feet. It stands still while `0xFB4F` is set.
- Only landing on it counts (contact `0x2C`, `0x37708`). The word table `0x3795E` names the eye each of 36 blows
  lands on: an eye's first blow brings it in front of the face (sort key +2), the second puts it back, the third
  knocks it out (`0x37332`, a falling eye; `0x3729E`, a little face in the socket for about 300 frames, which sets
  `0xFB4F`). The 37th blow kills.
- Mouth (`0x37B8A`: shut 150, half 10, open 40): at its end a little head is spat (`0x370D2`) and a counter from 10
  goes down; above 5 the next comes after `0x37B98` (45 frames) and the shut mouth again, else after a fast cycle.
- The little head falls (`0x2710` a frame) while it grows, follows the player for 120 frames (`0x7D0` a frame,
  unlimited), stops for 100 and fires a dart (`0x37002`: follows with `0xFA0` a frame for 60). Stomps and powers
  remove both.
- Death: 450 frames of shaking, harder towards the end; then the goal is switched on and the halves part at
  `0x26D18` and the mouth drops at `0x13880` a frame for 200 frames.

### Helmet 1: upside down (read 2026-12-23)

VERIFIED by reading; not compared against the running game.

- **C** in the air (`0xA864`, `0xAD26`) starts a turn counted in `0xFA69`: it grows by 2 a frame from 1, at `0x11` flag
  `0xFA6A` is inverted and the sprite is flipped vertically (`0x991A`), and it ends at `0x20`.
- With `0xFA6A` set gravity is negated: vy -= `0x4000` a frame, or `0x2000` while jump is held (`0xB19C`), down to
  `-0x78000`. Jump then throws the player downwards at 3 px/frame plus half the speed (`0xA7DE`).
- Landing on the floor or dismounting clears it (`0xDB26`).

### Helmet 2: the spin flies (read 2026-12-23)

VERIFIED by reading; not compared against the running game. It corrects the note that the jump starts the spin.

- The jump clears `0xFA68` and sets the lift word `0xFA76` to `0x2000` (`0xA426`). **C** pressed in the air sets `0xFA68`
  (`0xACC4`, `0xA838`).
- While spinning (`0xB214`), each frame: lift += `0x400`, capped at `0x1200`; a fresh C press subtracts `0x3000`; the lift
  is a 16-bit word that wraps, so a press below `-0x5000` turns it positive (the floor `-0x7FFF` only meets `-0x8000`
  itself); vy += lift, kept within `-0x30000`..`0x28000`. Tapping C flies. VERIFIED (lift and speed read from the running
  game during the first demo).
- Landing ends it (`0xDB22`).

### Helmet 7: the charge (read 2026-12-23)

VERIFIED by reading; not compared against the running game. It replaces the note "no player-side branch at all".

- While walking forwards at 1 px/frame or more (`0x94F4`, helmet 7 only) a counter grows by `0x10` a frame; after 16
  frames flag `0xFA6E` is set and the run uses frames `0x214`..`0x228` (table `0x9688`). Walking slower clears it; a jump
  keeps it.
- Side probe (`0x92DE`, table `0x933E` by block type): types 0 and 1 break (a prize box gives nothing), type 2 runs its
  handler, type 5 slides; the charge ends at the wall.
- In the air (state 3) the charge breaks nothing: it only ends at the wall (`0x92E4`, `0x932E`). VERIFIED, level `02`.
- Enemies test `0xFA6E` in their contact code (some forty places): a side touch kills or counts as a hit, per enemy.

### Helmet 4: C alone shows hidden blocks (read 2026-12-23)

VERIFIED by reading; not compared against the running game. It corrects the "digging" reading below: cells of class 2 are
the **hidden** blocks, not a kind of rock.

- C alone (`0x7750`) starts the beam (it costs nothing and hurts nothing; its geometry: "Helmet power art"); A+Start is the wave.
- From the third frame, the column at the tip and the one behind it are processed (`0xE446`): a hidden cell is replaced by
  its block and put on a list with a timer of `0x12C` (300) frames (`0xE9C2`). When it runs out the cell is hidden again,
  unless its word changed in the meantime.

### Helmets 9 and 3 in the air, and per-helmet values (read 2026-12-23)

VERIFIED by reading the code; not compared against the running game.

- jump unit (table `0xA49E`), air acceleration (`0xA4B2`) and air top speed (`0xA4C6`) are indexed by helmet: helmet 3 jumps
  higher and helmets 1 and 3 steer differently;
- held buttons (`0x7464`): `0xF814` A, `0xF815` C, `0xF816` B, `0xF817` right, `0xF818` left;
- helmets 5 and 9 are short (probe 15 px instead of 31) and do not crawl;
- helmet 9 (`0xAA5C`, `0xB168`): at the top of a jump vy is set to 0 once, then gravity is `0x600` until 1 px/frame, with
  animation `0x8B6A`; touching a wall, jump kicks off it (`0xAC4C`: vy -4, vx 2 away);
- helmet 3 (`0xB340`-`0xB39E`, `0xB00A`): while falling with C held, `0xFA6F` grows by `0x10` up to `0x7F` and picks the
  frames `0x2D8`..`0x2E4`; while it is set a block of the special kind under the feet is broken and the player bounces at
  -3.5 px/frame. This is the downward blow the notes below called unread.

### Hit points per helmet and helmet 6, 1 (2026-12-22)
- **Hit points. VERIFIED (code `0xB700..0xB740`, table `0xBDB6`):** the maximum is a byte per helmet 0..9 = 2, 3, 3, 3, 3, 3, 3, 5, 3, 3
  (plus a bonus word `0xFC4A`, always cleared in what was read). A hit clamps the current points (`0xFC40`) to 1..max, then
  subtracts one. At zero, a player with a helmet loses the helmet (`0xB786`: `0xFBCF` set, target helmet `0xFBD0` cleared, which the
  change routine `0x7C1C` applies and refills the points to the new maximum) and survives; without a helmet the death routine runs.
  Taking a helmet refills the points the same way.
- **Helmet 6 ground-pound. VERIFIED (code `0xAF7A..0xAFC8`):** landing with a vertical speed of `0x48000` (4.5 px/frame) or more probes
  the block underneath (`0xBBE2`) and calls the same reaction routines as a hit from below (break, prize), with strength 0; the
  player then bounces at -0x8000 (half a pixel per frame upwards). No reacting block, no bounce.
- **Helmet 3 (`0xB000..0xB056`). UNVERIFIED reading:** when `0xFA6F` is set (only read here, written through a pointer) it probes
  a cell in the player's direction (`0xB55C`), calls the block reaction of a special cell and bounces the player up at -3.5 px/frame.
  Sounds like a downward sword blow; the state flag was not found, so it is not built.
- **Engine, as built:** `max_health()` and `set_helmet()` in `items.cpp`; the hurt rule in `enemies.cpp`; helmet 6's pound in
  `move_vertically`; helmet 1's slower ground speeds in `control()` (walk 0x2000 up to 2 px/frame, run button 0x4000 up to 4;
  that the run button is the original's held flag is UNVERIFIED). Not built: helmet 9's short body and glide, helmet 7 (no
  player-side rule exists), helmet 3's downward blow, helmet 4's dig, the spin's side effects, the
  helmet-change animation.

### Pick-up checks (2026-12-22)
- **Kinds 2..10 are helmets 1..9. VERIFIED by colour:** each routine loads three colours from a table (pointers at `0xA0A9A..0xA0EA6`,
  colours at `0xA1CA2..0xA1EAC`). They match the palettes of the helmet files in order: kind 2 white and green = helmet 1 (green),
  kind 3 reds and purples = helmet 2, kind 4 red, yellow, grey = helmet 3, kind 5 greens = helmet 4, kind 6 blues = helmet 5, kind 7
  purples = helmet 6, kind 8 greys = helmet 7, kind 9 white = helmet 8, kind 10 blue, white, red = helmet 9.
- **Lifetimes. VERIFIED (code):** kind 0 counts down 500 frames (`0x10368`) and changes picture at 200 left (`0x103A0`); helmets use 800
  (`0x10CC2`), bonuses 11..13 use 800 (`0x10C8A`) and change picture at 300 left (`0x10726`). Kinds 1 and 14 are not checked.
- **Pick-up art (not extracted):** kind 0 is a four-frame spinning diamond (frames `0x1064..0x1070`, tiles at VRAM `0xDE40`); kinds
  11..13 are frames `0x1130`, `0x1124`, `0x1128` made of tiles `0x4620`, `0x46A0`, `0x4720` that the interrupt code refreshes every
  frame from animation tables (`0x44D0` and the tables at `0x451C..0x45CE`): animated icons, not static tiles. The tiles of the
  level's block art (`0x7B034` at `0x4400`) do not contain them. Their loader is not found yet.

### Harmful blocks and enemy type 1 (2026-12-22)
- **Class 7 cells hurt. VERIFIED (code `0x914A`, `0x922C`):** both probes report type `0x7000` as hit code `0x28` (the side-contact
  code of an enemy). The converter writes them to a `HURT` chunk (60 levels, 5299 cells); the engine hurts the player when his box,
  one pixel larger all round, touches one, with the usual invulnerability. UNVERIFIED: any knock-back, and whether the original
  tests the same box.
- **Enemy type 1 (code `0x3ACDA`), VERIFIED (code and data):** a crystal (24x32, hit frame, a burst when it dies). Hits = spawn word + 2;
  the word is 0 or 1 in every level (46 spawns). Word 0 walks at 1 px/frame, word 1 at 1.5 (`0x10000`, plus `0x8000`); a larger word
  would make it a bouncing flyer (`0x3AD7C`: 1.5 px/frame sideways, 1.75 down, bounces off walls and floors) which no level uses,
  so it is not built. Body half-width 10, height 32. It uses the stalker's walker engine (`0x3C026`/`0x3C0D2`) but its class byte
  is 1 (the stalker's is 0). It turns at ledges (VERIFIED in the emulator, level `24`: an earlier reading of the flag `0x15`
  said it walks off them). Like the stalker only the attack code
  `0x1C` hurts it (class 1 in the table at `0x1EBE`).
- Enemy type 16 was first noted here; it is built and described with the other enemies above.
- **Lives. VERIFIED (code `0xB838`):** the death routine decrements `0xFC3E` and, when it reaches zero, leaves for the game over
  routine (`0xD052`). The engine does the same: three lives mean three deaths, then `game_over`.

## Pick-up pictures and bursts (2026-12-23)

VERIFIED (code, and by rendering with the engine; not compared with the original running). This replaces the earlier notes
that the art was not found and that kinds 1 and 14 are items lying around.

- **Helmets** (kinds 2..10) show one streamed frame each: `0x138, 0x3A4, 0x2D4, 0x340, 0x498, 0x4BC, 0x25C, 0xB8, 0x19C`, in
  palette line 3, whose colours 13..15 are the three words the routine copies to `0xFFFF4ED2`.
- **Diamonds** are static records (tiles `0x6F2`, small `0x6ED`) whose tiles the interrupt rewrites: 514 bytes to VRAM `0xDD40`
  from the list at `0x7B0AC`, four pictures of 6 frames each (table `0x461C`, `0x5D4A`). Palette line 0.
- **Bonuses 11..13** likewise: 128 bytes from the ROM to VRAM `0x4620/0x46A0/0x4720`, (ticks, offset) tables `0x4570`, `0x45C4`,
  `0x4506` into the lists `0x457A`, `0x45CE`, `0x451C`.
- **Kind 1 and kind 14 are never picked up.** `0x10A90` adds 10000 at once and throws the five digits of "10000" (static frames
  `0x11B0`, `0x11AC`; table `0x10BF4`), one every 6 frames: 8 frames of flight, a pause, then from frame 88 of each they leave to
  the left at 6 px a frame. `0x108CA` throws ten small diamonds (`0x11A8`, velocities `0x10A52`; four, then six from frame 24), which from their
  frame 88 fly to screen point (294, 48) in 32 frames; each counts one diamond as it arrives.

## Background layer (2026-12-23)

VERIFIED (code, and by rendering one or more levels of every theme with the engine; not compared with the original running):

- Plane B (VRAM `0xE000`, 64 cells wide) holds the background. It moves vertically at a quarter of the camera (`0x3009A`).
- Its rows are grouped in 32-pixel camera steps into speed bands: the list at `[0x7B040 + 4 * level byte of 0x4033E]`, one byte per
  row, `0xFF` ends it; byte >> 3 is the band. `0x3043C` computes the bands: 0 and 1 move by an eighth of the camera (plus a
  drift counter), band `2 + n` by `n` sixteenths.
- Themes 1, 2, 4, 6, 8, 10: a byte map of `(width * 2) / 4 + 30` x `(height * 2) / 4 + 21` cells (width and height in 16-pixel
  blocks), built by `0x1280A` from placements at header `+20` (`piece, x, y` words, negative ends; a leading `0x8000` gives an
  origin and then the pointer to the list). Pieces are `width, height, bytes`, listed per theme at `[0x7B038 + 4 * theme]`.
  Each byte selects a name table word in the table at `0x309B8`. The map repeats sideways.
- Themes 3, 5, 7, 9: three Enigma-compressed streams (decompressor `0x134CA`) listed at `[0x7B038 + 4 * theme]`, loaded by
  `0x128BA` with base `0x2780` (`0x780` for theme 9; the third stream of theme 3 `0x7C0`); theme 7 patches the third with a
  fourth stream. Each is 28 rows of 32 words. Header `+20` points at one byte per background row (plus 1, theme 5 plus 2)
  giving the two 32-word halves of a 64-cell row (`0x303BA`).
- Theme tiles are loaded at VRAM `0xF000` from `[0x7B01C + 4 * theme]`; theme 3 also loads entry 13 at `0xF800`, theme 7 entry
  11 or 12 at `0xFCA0`.

## Slope shape (2026-12-23)

VERIFIED (code `0x9386..0x9428` and `0xA254..0xA274`; not compared with the running game): slopes are 45 degrees, corner to
corner. The routine looks at the cell of the player's position (else the one below) for class `0x4000` or `0x5000` and stores a
line constant at `0xFFFFFA24` with a direction flag at `0xFFFFFA26`; while on a slope the position is `y = constant - x`
(class 4) or `y = constant + x` (class 5). With `y` the last free pixel row, the surface inside a cell is `top + 15 - k`
(class 4) and `top + k` (class 5), `k` = x within the cell: the same as the engine's. The solid probes `0x914A` and `0x922C` test
only classes 6 and 7, so a slope is neither a wall nor a ceiling.

## Timed blocks (2026-12-23)

VERIFIED (code `0x124A6` builder, `0xF730` runtime; not compared with the running game). Level object type 3 is not a moving
platform: it is a run of blocks (word `0xE304`) that vanishes and returns. Fields: count, direction, first wait (8 bits),
starting state (3 bits), frames solid (8), frames gone (8); 352 groups in 64 levels, 347 starting solid. The records (16
bytes each, list at `0xFFFFF8DA`) count down every frame, on screen or not:

| State | At the end of the wait | Next wait |
|---|---|---|
| 0 (solid) | cells replaced by the bare layout block (no collision), state `0x8001` | 2 |
| `0x8001`, then `0x8002` | next state; `0x8002` goes to 3 | 2, then "gone" |
| 3 (gone) | state `0x8004` | 2 |
| `0x8004`, then `0x8005` | next state; `0x8005` writes `0xE304` and goes to 0 | 2, then "solid" |

A wait of 0 (one group in level `0x3B` stays 0 frames "solid") wraps the 16-bit counter: 65536 frames.
While bit 15 is set a 16x16 sprite covers each cell: tile `0x24A` for odd states, `0x24E` for even (palette line 0).

## Block types 2, 5, 7 and 9 (2026-12-23)

VERIFIED (code: head table `0xBB80`, side table `0x933E`; not compared with the running game). All are solid.

- **2, ice** (3890 cells, `0x10F44`): breaks like type 0 and throws three 8x8 shards the way the blow went (from below:
  up; charged: onwards), unless the next cell that way is solid or sloped (`0x11006`). They start at the centre of the block
  and two points behind it, 4 px a frame (`0xEDFA`); the cell tested advances every 4 frames. A solid cell stops one; a type
  0, 1 or 9 block there breaks, a type 2 breaks and fires on the same way (table `0xEFEA`; type A is activated).
- **5, slider** (7048 cells): a head hit only bumps it. A charge (`0x111F4`) walks to the far end of the row of sliders; if the
  cell beyond is not solid, that end block slides 4 px a frame until the next cell is solid, and stays there.
- **7, riser** (930 cells, `0x11364`): hit from below, moves up one cell unless that cell is solid or sloped.
- **9, grower** (565 cells, `0x11430`): hit from below, copies itself to every empty cell (map word 0) among above, above
  left and above right; if none, it disappears.

## Surfaces (2026-12-23)

VERIFIED (code at `0x8600`, `0x9AE0`, `0x84FA`; not compared with the running game). On the ground (standing, walking,
crawling) the row under the feet is looked at, across the body: `0xFA0A` = 1 if more than half of the solid cells (classes 6
and 7) are type 2 blocks (ice), then 2 if at least half are type 6 blocks (rubber). With no solid cell there at all the
second test also passes, so a slope moves like rubber. Each surface has its own walk/run table (with variants for helmets 9
and 5) and crawl table: ice accelerates and stops very slowly and has a higher top speed; rubber is slower and grips hard.
Helmet 1 uses its own routine (`0x9A20`). Nothing else read so far behaves like a conveyor belt (UNVERIFIED that none exists).

## Between levels (2026-12-23)

VERIFIED by reading the code, not compared with the running game. Leaving a level first fades all colours in 16 steps to
the colour in `0xFFFFFBCC` (`0x2898`): black after a death, `0x0EE` (yellow) through an exit block. Unless an exit block
was taken (`0xFFFFFC29`), game state 8 then shows a card (`0x19AA8`): the picture of the level's kind (header byte 2, low
nibble) centred on its own background tile, with the name of the level (table `0x1A842`, 10 bytes a level up to `0x49`:
text, places for each line, act number drawn as strokes) flying in letter by letter from random points of the screen's
edges, 64 frames. Start goes on to state `0xC`, the level.

## Time limit and the three bonuses (2026-12-23)

VERIFIED by reading the code, not compared with the running game.

- The clock (`0xFC22` minutes, `0xFC20` tens, `0xFC1E` seconds, 60 frames a second at `0xFC1C`) is set to 3:00 when a level
  is started with `0xFFFFFC36` set (`0x6526`: new game, a different level number, after a death). At 0:00 (`0xBED2`) the
  player gets contact code 4, which leads to the death routine.
- Kind 11 (`0x10706`, then `0xFE7A`): a life. Kind 12 (`0x1076C`, then `0xFF1E`): a second and three minutes are added, to
  10 minutes at most. Kind 13 (`0x107F2`, `0xB95C`): adds one to `0xFC48`, the continues.
- Game over (`0xD252`): with `0xFC48` above 0, a button press takes one and restarts the level with 3 lives, no helmet and no
  diamonds (`0xD3BC`); the score stays.

## Helmet change (2026-12-23)

VERIFIED (code `0x7C1C`, handlers `0x7D44`..`0x7D9D`; not compared with the running game). Each helmet has a script at
`0x7EE2 + word[0x7EE2 + 2 * helmet]`: steps of a byte of frames, a byte naming the handler and a word with the player's
frame, ended by `0xFFFF`. Handler 0 shows a helmet-less frame, 4 a frame in the helmet's colours, 8 the helmet's standing
frame, 12 a helmet-less frame with the helmet item floating 14 px above. The old helmet's script is played backwards, then
the new one forwards. The player is held still and the clock stops (`0xFA6D`).

## Helmet power art (2026-12-24, replaces "not found" of 2026-12-23)

VERIFIED (code and rendered tiles; not compared with the running game). Every level load writes these tiles
(`0x11EFA..0x11F22`):
- `0x129CE`: the two pictures of helmet 5's skull, raw at `0x12A08` and `0x12A8C`, to VRAM `0xCDC0` (tiles `0x66E..0x675`);
  a star at `0x12B0C` to `0xDF40` (user not identified).
- `0x12D64`: 32 packed tiles at `0x12D70` to VRAM `0xCEC0` (`0x676..0x695`): helmet 4's beam (`0x676..0x68D`, drawn in
  colour line 3, the helmet's) and wave (`0x68E..0x695`, line 0).

The sprites of both are built by `0xE49A..0xE994`, `s` the frame from 0:
- **Wave** (A+Start): a top, a middle repeated `s / 2` times (and once more, 4 px up, for an odd `s`) and the top upside down,
  8 px rows; 16, 24 and then 32 px wide, ending at the tip `player x +- (34 + 8 s)`; top at `y - 19 - 2 s`.
- **Beam** (C): frames 0..3 are four shapes (tables `0xE570..0xE5FA`) from `(x +- 18, y - 15)`. From frame 4, with
  `k = s - 2`: 32 px wide from `x +- (18 + 12 k)`, a cap, `12 k + 8` px of body and the cap upside down, top at
  `y - 31 - 6 k`; the column it looks at is `x +- (50 + 12 k)`. It ends when the picture leaves the screen.

## Crumbling blocks, type 10 (2026-12-23)

VERIFIED (code `0xEAE4`, `0xDF68`, `0xEC22`; not compared with the running game). Words `0xEA1C..0xEA2B`; the low byte minus
`0x1C` is a mask of directions (bit 0 up, 1 right, 2 down, 3 left). Every frame the player is on screen, the cells touching
the body (its box grown by a pixel) are searched for one; the first becomes a type 3 word and joins a timed list. It fires one
ice-like shard from its centre in each direction of the mask, blinks six times (timer table `0xECEC`, one entry a frame) and
on the 13th frame is replaced by the layout block. A shard that hits one sets it off too. The head table has no entry for it:
touch alone does it.

## Spiked blocks, type 12 (2026-12-23)

VERIFIED (code `0xF096`, `0xF2B6`, `0xF568`, `0x1F52`; not compared with the running game). Words `0xEC2D..0xEC3C`; the low
byte minus `0x2D` is a mask of sides (bit 0 up, 1 right, 2 down, 3 left). A block starts when it enters a window of 3 columns
each side of the player's block, 5 rows above and 2 below (only the column or row that has just come in is looked at, so a
block already inside, as at the start of a level, sleeps until it is left and reached again; the remembered block starts at
0, UNVERIFIED). States advance every 3 frames: spikes come out, loop four
pictures up to 10 times while the player is near (4 columns, 6 rows above, 3 below), go in, wait 50 frames, and then either
start over or sleep. While fully out (states 2..5) each side has two hurt rectangles, 8 and 12 pixels deep (builder
`0xF568`, tested by `0x1F52`, contact code `0x28` as for an enemy). The rectangles are compared with the player's frame
box, whose lowest row is one above the engine's `y`. VERIFIED (compared on level `18`). Pictures are the special-table blocks `0x3D..0x50`
(table `0xF376`): five stages of four sides.

## Type 11 blocks: the countdown (2026-12-24, corrects the note of 2026-12-23)

VERIFIED (code `0xFAFE`..`0xFD08`, tiles rendered; not compared with the running game). Only a blow from below does
anything. The cell shows the layout block under it but stays solid while a copy of the block (tile `0x2BF`) shakes for 31
frames; then it shows special block `0x2C` and the digits 9 to 0 (tiles `0x2C5..0x2CE`, stream `0xFD10`, 40 frames each)
count in its window, followed by a flash (stream `0xFD3A`, tiles from `0x2CF`, 24 frames). Then a lid (tile `0x2C3`, 16x8,
sound `0x27`) flies up, 1 px/frame at first and `0x708` faster each frame for 50 pixel moves, then `0x7D0` slower each
frame, until below the level; the cell becomes the layout block with that block's collision (`0x11542`).

**The lid is a platform of 16x8. VERIFIED (code `0xFC42`..`0xFC9A`; run in the emulator, level `09`, 2027-01-01):** one
standing on the block is carried up (to 178 px above it here), down again and set on the floor below; falling on the head
of one standing under it, it crushes them.

## Growing blocks (2026-12-24)

VERIFIED (code `0x11430`..`0x1152C`). A new copy shows special block `0x1A` for 8 frames, then `0x1B` for 8, then the
grower (`0x19`); it is solid and inert meanwhile. A block with no room shows `0x1B` then `0x1A` for 8 frames each and gives
way to the layout block. No sound.

## The common puff (2026-12-24)

VERIFIED (streams `0x8BDE`, `0x345E4`; code `0x32E8C`, `0x3492E`). Four 24x24 pictures (frames `0x10D4..0x10E0`, tiles from
`0x2CF` of the block at VRAM `0x4400`, colour line 0), 2 ticks each. The bat (type 12/13) and the spiked ball die in it,
and helmet 5's skull goes in it (sound `0x24`) when it hits something or has bounced out. This replaces the earlier notes
that these puffs are in another graphics set.

## More sounds (2026-12-24)

VERIFIED (the calls read; not compared by ear): `0x5F` footfalls of type 3 (not type 0), frame `0xD1C` with 4 ticks left,
and once more after its head's action; `0x0B` a driller's drills when they are created; `0x52` the guard's shield taking a
blow; `0x3F` a hopper appearing, and 15 frames after its death; `0x19` the motor of the flying machine, started when one is
within 160 px sideways and 160 above to 80 below the player and stopped (`0xE132C`) when none is; `0x68` a helmet lost;
`0x51` the clock running out; `0x6A` the item of a continue going (taken, timed out or fallen: `0x10838`); `0x64` the plain kid's climb onto a ledge: with no
helmet and button A, the wall ahead free at `y - 20`, the cells above and behind free and ground at least 16 px below the
top, the player is put on it (`x` moved by half width + 5) with animation `0x8BB4`.

Compared with the running game (2026-12-27): the commands the game queues for its driver (read from the Z80's ring in
saved states) against the engine's, frame by frame in both demos, and in short runs with helmets 3, 6 and 7. Helmet 2's
presses in the air and helmet 7's charge have no sound.

## Helmet details (2026-12-24)

VERIFIED by reading. The spin's picture (`0xB2AC`): a phase word grows by `((0x2000 - lift) * 4 & 0xFFFF) >> 8` a frame,
modulo `0x300`; its high byte picks frame `0x398`, `0x39C` or `0x3A0`. While a helmet is put on (`0x7D7C`) the helmet above
the head is mirrored as the player is, the other way round for helmets 3, 6 and 7. After helmet 9's wall kick nothing
restricts steering (`0xFA66`/`0xFA67` only govern the glide and the frame chooser). The wall jump of helmet 6 is the common
jump (`0xA426`): with no speed it has no push sideways. Helmet 6 takes only class `0x6000` cells as a wall, so slopes are none.

## Boss animations (2026-12-24)

VERIFIED by reading. A head that dies lets both eyes fall: up at 3 px/frame, 0.25 px/frame apart, gravity `0x7D0`, until
below the level (`0x38CF2`). A struck orb plays `0x3A1E0` (4 frames), a struck little head `0x37BC6` (40 frames); its
dart just goes. The last boss turns colour 15 of its line through 32 shades (`0x379A8`, one a frame, `0x379E8`).

## Contact while charging, and enemies that hurt when landed on (2026-12-24)

VERIFIED by reading (player contact handler `0xB610`, and the 44 places that test `0xFA6E`); the hurt on landing on a
crystal (type 1) VERIFIED in the emulator (hit points 2 to 1 with the bounce), the rest not compared. The contact routine puts the other object's class word (`+0x3A`: type, plus bits 15 and 14) on the player.

- Side contact (`0xB678`): a charging player is never hurt; with bit 15 set his sideways speed is reversed. Type 24 is
  ignored while he spins (`0xFA68`); its own code still sends `0x28`.
- Landing on it (`0xB6A8`): bounce, and with bit 14 set the player is hurt too. Bit 14: types 0 and 1 always, type 4 while
  bit 15 is set.
- Bit 15: boss heads, types 10, 11, 18 and 20 in some states, type 9 curled up, the shared walker while turning.
- Beaten by a charge: types 0, 1, 3, 4, 9 (shoved along at twice his speed, not beaten), 13, 16, 17, 19, 20, 22, 27, 28
  and the boss heads (one hit). No test in 5, 6, 7, 10, 11, 12, 14, 15, 18, 23..26, 29, 32. Most fly up (-4.5 px/frame,
  gravity `0x4000`); type 27 takes the player's sideways speed.

## The camera (2026-12-24)

VERIFIED: read (`0x71E4`, `0x11F50`) and checked against positions read in the emulator. The target puts the player's
feet 160 pixels down and his middle 160 across, within the level. Each frame each axis moves `(target - camera + 4) >> 3`
pixels, at most 8, so it settles within 4 of the target. A level starts with the camera on the screenful holding the
starting point (start / 320 x 320, start / 224 x 224). Crouching with down held counts up `0xFB58`; from 30 on the
target goes that much lower (the counter falls by 8 a frame once released, and by 1 while the player is near the top).

## The advancing wall (2026-12-24)

VERIFIED by reading (`0x1409A`, `0x7302`, `0x5E02`); seen in the emulator in level `21`. Header byte 2: bit 7 gives the
level a wall (`0xFAC1`), bit 6 makes it come from the right (`0xFAC2`, used by no level). Levels `08`, `21`, `3E`. It
starts 48 pixels beside the camera, gains `0x100` of 16.16 speed a frame up to 2 px/frame (1.5 in level 8), pushes the
camera and stays at most 128 pixels behind it (256 in level 8). Touching it kills. It is drawn as columns of four 24x24
sprites from the block at `0x13AA4` (four pictures, 5 frames each), colours at `0x1408A` over line 1; the music is
sequence 9.

## Ledge climb and whirlwind (2026-12-24)

VERIFIED (code `0xAB6E..0xAC3E`, `0xAF10`, `0x35986`). In the air, against a wall (any class `0x6000`/`0x7000` cell beside
the body), a press of jump with no helmet and no clinging enemy: see "More sounds" for the cells tested; built. A
spinning player (`0xFA68`) touching a type 24 whirlwind is set to 2 px/frame away, the whirlwind to 1 px/frame the other
way; if the player is higher it dies (stream `0x35B1E`), else the player gets contact code `0x28`. UNVERIFIED which contact
codes reach it.

## Crumbling debris (2026-12-24)

VERIFIED (code `0xEC22`, table `0xECEC`). On the odd frames after it is set off an 8x8 piece (tile `0x294`) shows at the
cell's centre; the block is gone on the 13th frame and the piece blinks on until the 22nd.

## The goal flag (2026-12-25)

VERIFIED (code `0xBFA6`, compared with the running game). Two objects at the header's second position: frame `0x112C`,
the foot of the pole (16x16 below the point, tiles `0x696`, data at `0x12BA4`), and frame `0x1140` above it, 40x32 with
the pole and the cloth (tiles `0x69A`). The cloth waves by copying six pictures of 640 bytes (`0x4C92`, `0x4F12`,
`0x5192`, `0x5412`, `0x5692`, `0x5912`) over those tiles, six frames each (`0x4640`, table `0x465A`, DMA at `0x5DA6`).
Both use colour line 0 of the level. Hidden in levels `0x10`, `0x1E`, `0x2A` and `0x33` until something turns them on.

## Reaching the flag (2026-12-23, compared with the running game 2026-12-28)

VERIFIED (code `0xC048`, and the running game frame by frame on level `02`). Scenery and objects stop. The background
tiles dissolve over 16 steps (4x4 ordered pattern, offsets at `0xC418`) while the objects' tiles (`0x2FB..0x624`) are
wiped one row of every tile at a time (`0xC2F2`). After a 36-frame wait the flag and every object but the player are
removed, the player's tiles (`0x625..`) are wiped the same way (`0xC326`) and the status bar's sprites leave for the
sides, 1 px a frame (`0xC428`). A wireframe room (tiles at `0xC65A`, Enigma map of 40x28 at `0xCC0E`, loaded at tile
`0x2FB`) is written to the **background plane only**, while the palette fades over 16 steps, the backdrop going to
black: the level's foreground stays in front of it. Then the foreground is redrawn cell by cell as a plan (`0xC1FE`;
12 units of work a frame, an empty cell 2, others 6): six 16x16 blocks for empty, the two slopes, solid, class 7 and
special words (bit 15), tiles at `0xCAB2`, kinds at `0xC2C2`, colours at `0xD00C`. An empty cell of the plan takes
away what was there. The bar, made of sprites, stays in front. Then (`0xD468`) the lines fly in at 8 pixels a frame,
from the bottom up: CONTINUES, SCORE, and the bonuses (words: tiles at `[0xA1A52]`; digits: ids at `0xC550`):

| Bonus | Points | Given when |
|---|---|---|
| TIME | the clock's digits (M, SS) x 10 | always |
| "NO HIT" | 5000 | flag `0xFFFFFC3B` clear: never hurt on this try |
| "NO PRIZE" | 5000 | flag `0xFFFFFC3C` clear: nothing picked up |
| PATH | table `0xD8E8` x 1000 | levels below `0x49` with a figure |
| SPEED, "UNDER n SECONDS!" | 10000 | levels below `0x49`, seconds played (`0xFFFFFC3D`, clocks included) within table `0xD934` |

Measured on the console (which takes more than a frame a step here), in frames after the flag: the background
dissolves from 4 to 54; the objects lose their rows from 8, one every 6; the flag and the objects are gone at 60; the
room comes in from 68 to 84; the bar sets off at 69; the player loses a row every 4 from 72; the plan starts at about 85.
From when the words set off, the count waits 90 frames, 8 to dim and 20 more (`0xD702`); the console stretches that
too, by 20 to 50 frames. The room, the plan and the words use the colours at `0xD00C`, and only the room and the plan
are dimmed before the count. VERIFIED (compared). During the
count the original often takes two frames a step (the console cannot keep up), and a score that brings an extra life
sends "EXTRA LIFE" flying round the screen (object `0xC5DE`, frame `0xF00`, 116 x 8, in the words' art): from
x = -64, y = 0 of the view at 2 and 4 px a frame, turning back past x -8 and 208 and past y 8 and 216. VERIFIED
(disassembly; 349 of 349 places compared with the running game).

The counting moves 40 points a frame into the score, four times as many after every 120 frames. Then the next level
number; after level `0x33` the ending starts instead (`0xD806`).

## Things that move by themselves (2026-12-23)

VERIFIED by reading the code and rendering; not compared with the running game. Set up at level load (`0x11F7C`):
- **Kinds 7 and 8** (`0x1222C`): colours 7..10 of line 0 turn one place (7 to 8, ... 10 to 7) every 5 frames in kind 7 and
  every 8 in kind 8.
- **Theme 4** (`0x1202A`, not in those kinds): 23 tiles at VRAM `0xF600`, four uncompressed pictures at `[0x7B044]`,
  `[0x7B048]`, `[0x7B04C]`, `[0x7B050]` (+2). The first 6 tiles and the next 5 change every 9 frames through pictures
  0..3; the last 12 go through 0, 1, 2, 3, 2, 1 for 25, 30, 30, 20, 15 and 10 frames (table `0x12226`).

## Drift and waves of the background (2026-12-23)

VERIFIED by reading the code; not compared with the running game. A frame counter (`0xFFFFFC24`, `0x30398`) drives:
- **Bands 0 and 1** (`0x3043C`): camera / 8 plus the counter (band 0) or half of it (band 1).
- **Theme 9** (`0x305AC`): 64 lines of plane B from the line `8 x` (first byte at header +20) `- camera Y / 4` are shifted
  by the signed bytes at `0x3061A + ((counter >> 2) & 63)`, one a line.
- **Theme 5** (`0x3069A`): the same for 16 lines with the bytes at `0x30704 + (counter & 0x30)`.

## Status bar (2026-12-23)

VERIFIED by reading the code and rendering with the engine; not compared with the running game.
- Ten fixed sprites from the table at `0x1427C` (copied by `0x14244`); tiles of the level's first colour line.
- Digits, colon and "x": tiles `0x6BA..0x6C5` of the block at `[0x7B03C]`. A value below 10 is followed by "x" (`0xBF82`).
- Time at y 16, x 16, 24, 29, 37 (`0xBD8E`); lives at (272, 16) with their picture at (289, 13); diamonds at (272, 36) with
  theirs at (288, 34). Lives' picture: tiles `0x231`, (ticks, offset) pairs at `0x4570` into the list at `0x457A`.
- Hit points (`0xBDC0`): one 8x8 cell each from (16, 36), tiles `0x22D` (full) and `0x22F` (lost), written from `0x12C3C`.
- Under 30 seconds (`0xBF12`, `0xBD38`) minutes and colon are hidden and the two digits hang 44 pixels above the player
  (x - 7 and x + 1).

## Exit blocks: no visual effect of their own (2026-12-23)

VERIFIED by reading the code, not compared with the running game. While the player stands on the block only a counter runs
(`0xFA70`, its only users are `0xA70E` and `0xB43A`). Leaving (`0xBC80`) plays sound `0x76` (`0xB858`) and fades to yellow
(`0x2898`), both before the destination is loaded; the fade is all there is to see. The engine does the fade.

## The sound driver (2026-12-23)

VERIFIED by reading the code (68000 stubs from `0xE1300`, the Z80 program `0xFE976..0xFFFFA`, read with `tools/z80dis.py`);
checked by playing the data with the engine; not compared by ear with the console. Its layout and command set match those of
Sega's GEMS driver (UNVERIFIED: no name in the ROM).

- `0xE14C8` hands it four banks: instruments `0xE160E`, pitch envelopes `0xE25EA`, sequences `0xE2766` (120), samples
  `0xE8716`. Commands go through a ring at Z80 `0x1A40`: `FF`, command, arguments. `0x10 n` starts sequence n (`0xE1328`).
- **Sequences.** A table of 16-bit offsets; a sequence is a channel count and a 16-bit offset (from the bank) per channel.
  A channel is a stream: `0x00..0x5F` a note; `0x80..0xBF` the length of the following notes and `0xC0..0xFF` the pause after
  events (six bits a byte, several bytes chain); `60` end, `61 n` instrument, `62 n` envelope, `64 n` / `65` loop (127 = for
  ever), `66` envelope at every note, `67` voice choice, `68 n` tempo (n + 40 beats a minute, 24 ticks a beat), `69` mute,
  `6A n` priority, `6B n` start a sequence, `6C lo hi` pitch bend, `6E n` sample rate. All but `64`, `65` are followed by
  the pause.
- **Instruments.** A table of 16-bit offsets; the first byte is the type. 0, FM (39 bytes): register `22`, channel 3 mode,
  `B0`, `B4`, then `30..80` for each of the four operator slots, eight channel 3 pitches, the key mask. 1, sample: rate. 2 and
  3, square and noise: noise control, attack rate, sustain level, peak level, decay rate, release rate.
- **Envelopes.** A table of 16-bit offsets; a starting offset in semitones (8.8), then (ticks, step) runs, 0 ticks ends.
- **Samples.** Records of 12 bytes: flags (low nibble the rate: output every n FM samples; bit 4 loop), 24-bit offset, skip,
  length, loop length, two unused. Notes from 48 up pick the record `note - 48`; 8-bit unsigned on the DAC (channel 6).
- **Timing.** Square envelopes step once a picture frame; the tempo adds `beats * 436 / 256` 256ths of a tick a frame. Note
  lengths, pauses and pitch envelopes count ticks.

## Which sound is which (2026-12-23)

VERIFIED (the calls of `0xE1328` and their surroundings read in the code; the engine's recording of the first level's music
matches its sequence); not compared with the console. Numbers are sequence numbers.

- **Music** (`0x11FF2`): by level kind from the 12 bytes at `0x1201E`; 9 if bit 6 of the header's byte 2 is set. It is started
  when the level number changes or after a death. Tempo per kind at `0x7ECC` (entry 11 for those flagged), set again after a
  helmet change (`0x7E14`).
- Leaving a level pauses everything (`0xB852`); an exit block then plays `0x76`. Bonus screen `0x74`, ending `0x05`.
- Jump `0x17`, hurt `0x61` (see below), death `0x60`. Helmets: see "Sounds of the prize contents".
- Blocks: break and ice `0x11`, prize `0x0D`, slider `0x12`, riser `0x15`, crumbling `0x14`, rubber `0x56` (UNVERIFIED which
  routine is the rubber's).
- Items: diamond `0x2D`, the 20th and 50th `0x28`; the rest under "Sounds of the prize contents".
- Powers: helmet 3 `0x23`, helmet 4 beam `0x35` and wave `0x3B`, helmet 5 `0x3E`, helmet 8 `0x20`; see "Sounds of the player transformed".

### Enemy and power sounds (2026-12-24)
VERIFIED that each type's code calls these (the 108 calls of `0xE1328` found by scanning; most are skipped when the
object's byte `0x19`, taken as "off screen", is set). The moment each one belongs to is our reading: UNVERIFIED.

- Turret: comes out `0x54`, sinks `0x53`, destroyed `0x5E`. Nest drop splashes `0x58`. Archer fires `0x59`. Fireball
  destroyed `0x5D`. Thrower throws `0x3A`; flying machine starts bombing `0x3A`. Stone head appears `0x60`, destroyed
  `0x11`. Armoured hopper hit `0x5C`, destroyed `0x26`. Biter bites `0x1F`, spitter spits `0x41`, dragon fires `0x46`.
  Boss heads throw `0x60`, hit `0x5C`, fall `0x48`; last boss `0x60` and `0x48`.
- Player: helmet 6 push on the wall `0x1C` (`0xA364`), helmet 6 landing `0x4C` (`0xA97C`), landing on an enemy `0x4C`
  (`0xB6B6`, contact code `0x2C`), helmet 3 sword turning down `0x13` (`0xB39E`), helmet 9 wall kick `0x22`, a sword
  strike that connects `0x5A`, a bolt against a wall `0x4B`, extra life `0x29`, continue `0x2C`.

### The hurt sound
VERIFIED (code `0x1CF2..0x1D52`, `0xB610`, `0xB73C`, and every writer of offset `0x3A` found by scanning for it); not
seen running. What hits the player leaves its type number in the player's `0x3A` (cleared after each hit), and the hurt
routine picks the sound by it: `0x40` plays `0x6C`, `0x50` plays `0x6B`, `0x30` would play `0x6D`, anything else `0x61`.

- Enemies and their shots have types `0x01..0x24`, and harmful blocks leave 0: all `0x61`.
- `0x40` and `0x50` are set only by the timed traps of the levels whose header effect is 1 (below), at `0x14A9E` and
  `0x14B16`.
- `0x30` is set only together with hit code 4, which kills at once (`0xB66C`): `0x6D` is never reached from these.

### Level effect 1: timed traps (lava jets)
VERIFIED by reading code and data and by rendering the result; not compared with the running game. The high nibble of
header byte 3 selects a level effect (`0x145B6`, table `0x145A2`). Effect 1 (`0x14C36`) is in levels `0x05`, `0x3C`, `0x65`.

- Traps: a list per level (pointers at `0x14C26`, picked by header number 0, 2, 4, other) of x, y, word. Bit 15 of the
  word picks the leaping ball, the low nibble a starting delay (table `0x14710`, 10 frames a unit), the rest the length.
- Column (`0x14730`): goes back into its base (stream `0x146B6`), sound `0x1E` stops, 60 frames, sound `0x1E`, comes out
  (`0x146A0`), grows 16 pixels every 3 frames to its length, then goes between two segments shorter and full, 30 changes
  7 frames apart, and shrinks 16 pixels every 2 frames (VERIFIED, level `65`: sampled in step with the original). Touch box: 3..29 from x, from 16 below its top to its base.
- Ball (`0x1499C`): path at `0x146CC` (128 pixels up and down), 60 frames between leaps. Box 1..7 from x (`0x14AB0`).
- Sprite tables `0x145CA`..`0x14696`, tiles packed at `0x983D2`, eight colours (`[0x7B0D4]`) at the start of line 1;
  colours 4..7 turn every 5 frames (`0x14B28`).
- UNVERIFIED: the condition at `0x14780` (byte `0x19` of an object) that can keep sound `0x1E` from starting.

## The ending (state 0x30, 2026-12-24; compared 2026-12-26)

VERIFIED: read from `0x1D128..0x1DA86` and compared picture by picture with the running game
(`tools/compare_ending.py`).

- Sequence `0x05` is the music. Planes: the machine's room with the boss's face (seven pictures of 14 x 14 cells at
  `0x2E39A`, offsets at `0x1D936`) in front, a second plane behind. Bit 15 of the picture number (`0x1D944`) puts it
  on the second plane, with tiles from `0x2DC` and colour line 1.
- Black for 49 frames, then the faces change by the script at `0x1D91C` (pairs: frames minus one, picture), 133
  frames. Only then the explosions (`0x1DA0E`, five frames of three ticks): every other frame for 42, then every frame
  with the screen shaking for 91. Then 102 frames with the three who were held (line 2) falling after a random wait
  (`0x800` a frame a frame) and explosions that show only through the hole; 120 frames; the colours of line 1 alone
  fade out in 8 steps of 6 frames, two levels a step; 20 frames of loading.
- Credits: the frame of the options screen slides down (112 frames) with a blue inside (frame `0x11EC`, two sprites,
  the right one mirrored, each half of a chequer on alternate frames, x 48..271, y 40..199) over the broken room. Lines
  at `0x1D48C` (column, row, text), typed a letter in three frames; `0xFFFF` ends a page, which stays 201 frames,
  loses its portraits (`0x1D75A`, per page) and fades its letters in 32 frames. The last page stays 401 frames; then
  the game restarts, with no fade.

## Options, demo and two players (2026-12-24)

VERIFIED by reading the code and composing the screens from it. The options screen was also compared with the running
game, frame by frame: from the press the title fades for 16 frames, black until frame 53, the panel comes down two
pixels a frame until 165, the text appears at 166 (buttons count from 53); leaving fades out and the title is back at
once on frame 59. Demo and two players were not compared this way.

- Options (state `0x14`, `0x1CA06`): sequence `0x65`. Rows: `0xFDC8` one or two controllers; `0xFDCA` 0..5, what the
  buttons A, B and C do (table `0x1CF28`; mode 0 is run, jump, special); `0xFDC9` the run button inverted; "exit".
  Left and right change a row, on "exit" they leave, as start does anywhere. The setting survives a reset.
- The face behind the options text is frame `0x11B4` (tiles at `0x1DD5C`), two sprites with the right one mirrored,
  covering x 48..271, y 40..199, each half of a chequer on alternate frames. VERIFIED (compared).
- From the title or the game over to a level card the picture fades out and the screen stays black: 37 to 39 frames
  from the press to the card's picture. VERIFIED (measured on levels `00` and `02`).
- Demo (state `0x10`, `0x11996`): 640 frames on the title without a press. Levels `0x1B` and `0x15` in turn, one
  recorded controller byte for two frames (`0x1E2FE`, `0x1E4F1`), 1010 frames; start goes to the title, the end to
  state 0. The recorded bytes are not remapped by the options.
- Two players (`0xFC38`, set by "start two"): each has a block of eleven words (`0xFC54`, `0xFC6A`: lives, hit points,
  diamonds, level and so on). After a death or a continue the other one plays, if they have a life (`0xB872..0xB8E2`,
  `0xFC39`); with neither, the game starts over. The level card adds "PLAYER" and the number (`0x1AD80`): after 64
  frames, when the name has landed, they come in at 4 px a frame for 36 frames (VERIFIED, compared).

## The game over screen (2026-12-24)

VERIFIED by reading `0xD052` and composing the screen from it, then compared with the running game: what is left of the
dimmed colours is half of each component on the console's eight levels, the rest dropped.

- After 36 frames the parts of the status bar start out, those left of the middle leftwards and the others rightwards,
  a pixel a frame (`0xC428`). VERIFIED (code; pictures of the running game).
- After 36 frames the objects other than the player are removed and the level's colours 0..15 and 22..31 go down to
  0x70/0x100 in steps of 0x10 a frame. Lettering: LZ block at the pointer in `0xA1A52`, colours 33..47 from `0xD02A`,
  frames `0xF0C` `0xF10` "GAME" "OVER", `0xEF8` "CONTINUE", `0xF2C` "SCORE", digits by the table `0xC550` (seven
  places, 12 pixels apart). Everything slides in for 28 frames.
- Without continues: start is read after 60 more frames; it, or 420 frames, leads to state 0 (the logo).
- With continues: start is read at once for 292 frames; then the lettering leaves to the right for 240 frames, start
  still being read. A continue restarts the level with three lives, no helmet, no diamonds and **score 0** (`0xD1DA`).
- `0xFC38` (set by "start two") adds the player's label (`0xFD0`, `0xFD4`/`0xFD8`).

## Before the game: states and the title screen (2026-12-24)

VERIFIED by reading the code and composing the title screen from it; not compared with the running game. The main loop
(`0x6E2`) runs the state in `0xFFFFFBCA`; table `0x11962` gives each state's setup routine:
`0x00` Sega logo (`0x12DD0`), `0x04` `0x18` `0x20` `0x24` `0x1C` `0x28` the story and the lettering sliding in, in that
order (`0x1AE48` ... `0x1B160`), `0x2C` title (`0x1B242`), `0x10` demo play (`0x11996`), `0x14` options (`0x1CA06`),
`0x08` game, `0x30` ending (`0x1D128`). Start skips the story to the title.

Title (`0x1B242`): music sequence 3. Plane A is at VRAM 0, plane B at `0xE000`. Tiles are unpacked by `0x1B2A4` and
`0x1B576` (other sets for two further languages, byte `0xFC82`); the backdrop is one word per row (`0x2F840`), the figure
picture 7 of the table `0x1BFB0`, the lettering four maps (`0x1B70A`) changing every 4 frames, "KID" sprite frame
`0x1204`, the colours at `0x1C400`. Start opens the menu (map `0x2EAAE`, cursor frame `0x1250`, rows 10 pixels apart,
sound `0x2D`); without a press for 640 frames the demo starts.

The scenes before the title (2026-12-24, VERIFIED by reading the code and composing every scene from it; not compared
with the running game; `tools/md_intro.py` is the executable form of these notes):

- Every scene is a state of its own; its last task writes the next state. Order: `0x00`, `0x04`, `0x18`, `0x1C`, `0x20`,
  `0x24`, `0x28`, `0x10`. Start (`0x1C246`) leaves the logo for the story and the story for the title.
- Logo: tiles `0x12F30`, four rows of twelve; 11 frames, then 129 in which colours 2..12 turn 21 times.
- Fades in are 17 steps (`0x1C204`). Text is typed by the task `0x1C7A0` from records (plane, tile base, delay, column,
  row, letters; `FE n` pause, `FD` new line, `FF` end): `0x1C604`, `0x1C65C`, `0x1C69C`, `0x1C6BE`, `0x1C736`.
- State `0x18` opens its front picture one pixel per tile and step, in the order of the table `0x1C1F4`.
- The third scene's figures are records at `0x1AF24` (x, y, frame word; bit 0 = before the front plane), grouped by the
  four lists at `0x1AF78`.
- Object byte `+0x10` is the sprite's priority (1 = before the high planes), `+0x16` picks the static frame emitter.
  The two halves of the door in the third scene are drawn over the figures behind the front plane: closed, they hide
  the one in the doorway (VERIFIED in the emulator).
- State `0x24` shows the pictures of the table `0x1C126` in the order and for the times written in `0x1BC36`; after 416
  frames pieces fly off (`0x1BE18`, `0x1BE88`). The scene fades to grey (`0xAAA`).
- State `0x28`: the figure builds up (list `0x1B4D6`, pictures of `0x1BFB0`) over a plane of one colour with the back
  plane flashing through it (`0x1B37C`, sound `0x77`), a dark frame, then the title slides into place. Its task
  `0x1BAB0` then is the title's own loop, so a press after 185 frames opens the menu.
- The byte `0xFC82` (2 at boot) selects one of three sets of art. It goes up, modulo 3, as state `0x24` starts, or when
  start skips the story before that (`0x1C260`, `0x1C278`). It changes the piece that jumps out of the hero's scene
  (tiles `0x1B0E0`, frame and place `0x1BEAC`, colours `0x1C524`) and the arrival and the title: figure tiles
  (`0x1B2BC`), pictures 1..7, 8..14 or 15..21 of the table `0x1BFB0` (`0x1BF2A`), 19 colours from the 13th on
  (`0x1C4C2`); the third figure appears 32 px higher (`0x1B1DA`).
- The byte `0xFC83` goes up as state `0x1C` builds its figures (`0x1AEA8`) and picks one of the four lists at
  `0x1AF78`, modulo 4.
- VERIFIED: the original left alone for four turns of the loop (screenshots, and `tools/compare_intro.py <rom> 100 N`
  for turns 0..3), and a skip during the second scene of the first turn.

## Movement compared frame by frame (2026-12-24)

VERIFIED (`tools/compare_play.py`: the same buttons on the original in an emulator and on the engine, level 1):

- the game acts on the pad one frame after reading it;
- leftwards from a standstill the reversal value is used (`0x3000` on the first frame), rightwards the plain
  acceleration: the walk code at `0x9B98` branches with `bpl`, which includes zero;
- past the air speed limit the speed is not cut down to it: the acceleration is undone and `0x100` taken off (`0xB0F0`);
- the frame that finds no floor under the player only moves him one pixel down: same speed, no sideways movement;
- in the air the vertical movement comes before the horizontal one (a jump into the underside of a ledge stops at once),
  and the frame that lands does not move sideways;
- the edge of the level stops the speed as a wall does;
- being hurt does not knock the player back; the blinking lasts 66 frames.
- a helmet's power takes one hit point from an enemy that cannot be stomped (`0x3A5A0`); it does not kill it outright.
- helmet 9 floats only on a wall (see below), not after a plain jump;
- helmet 1 (the board) never stands still on the ground: it accelerates the way it faces with nothing held, and past
  2 pixels per frame without run it loses `0x2000`, from exactly 2 as well, so it hovers between 1.875 and 2 (`0x9A20`).
  Its ledge behaviour could not be compared: with the helmet number forced into memory the original stops there.

## Enemies compared position by position (2026-12-24)

VERIFIED (`tools/compare_enemies.py`, emulator against engine):

- some spawn points are the corner of a cell; a walker placed there stands on the floor, not one pixel inside it;
- a bouncing ball (type 6) is placed by its centre, the middle of the cell;
- a fireball (type 25) may be placed inside a wall and flies out of it;
- the guard (type 17) walks off ledges like the charger it shares its walker with.

Still differing, causes not analysed: whirlwinds (24), fireballs after their first bounces (random part), and a few
walkers that take another floor.

More from `tools/sweep_play.py` (the same scripts on all levels), VERIFIED in the emulator:

- getting down or up takes a frame without movement; standing up with no direction held stops dead;
- a fall that ends exactly level with a floor lands on the next frame (the floor has to be passed);
- hidden blocks are looked for two pixels higher than a visible ceiling stops the head (`0xDFB0`); the top of the level
  is a ceiling;
- on some levels the original's vertical positions are shifted by 16 x byte `0xFFFAD2` pixels (not a game difference).

## Walking on slopes (2026-12-24)

VERIFIED (code `0x9D22..0x9F50`, `0x9386`, `0xA254`; compared with the running game on level `38` with helmets 3, 4, 8, 9
and none: 0-1 px apart). Speeds are along x; on a slope the vertical speed equals them.

- Two tables of 13 longs at `0x9EB0` (helmet 9 at `0x9EE4`): limit uphill and downhill, loss above the walking limit,
  idle acceleration and idle speed, then walking and running pace (max and acceleration, up and down). Uphill is slow
  (0.5 px/frame, 1 running), downhill fast (1.5, 3), and with nothing held the player slides back at 0.5.
- Up and down on the pad also walk up and down a slope. Turning round uses twice the acceleration.
- Helmets 3, 4 and 8 have no footing: they slide down, gaining 1/16 px per frame (`0x9E6C`).
- Only the middle of the body counts on a slope, also while a side is still over the block next to it.
- The lowest pixel of the body is on row `16 - k` of a cell rising to the right and `1 + k` of one rising to the left,
  counted from the cell's top (`k` = x within the cell). The engine stands one pixel below it, as on flat ground.

Landing from the air. VERIFIED (code `0x16F0`, `0x1A94`, `0xB9A2`; compared with the running game): slopes are not
floors for the falling check, which knows solid cells only. The collision looks at the lower corner of the body (x +/- 5
on a player box 10 x 31) on the side of the slope's low end; at or below the line it catches him, always when falling,
and rising only if he goes towards the slope faster than he climbs. Then, by what is under the middle: the same slope,
he stands and walks on in the same frame (x moves twice); solid, he stands on it; open, the low end stops him like a
wall. Helmets 1 and 5 are thrown back (-2, -2 px/frame).

VERIFIED (code `0x1844`-`0x19CE`; level `38`, compared with the running game): a full block that the corner meets as a
wall, with the slope of that direction on its low side, counts as the slope. Wall or floor is told by the depth of the
corner against the speeds (`py * vx > px * vy` is a wall), or by there being another block over it (under it, rising).

VERIFIED (code `0x8E98`, compared with helmets 1, 3, 4, 8): helmets 1, 3, 4, 5 and 8 cannot walk up onto a slope from
the flat.

VERIFIED (code `0xA8DE`, `0xA9E4`, `0xAA5C`, `0xAD34`, compared on level `55`): helmet 9 floats only while it stays on a
wall it has bumped into in the air (from the moment it stops rising). Every way off the wall ends the float, the kick
included; a kick into open air falls normally.

VERIFIED (code `0xB092` calls `0x9A20`, compared): the board of helmet 1 steers in the air as on the ground.
- A wall stops the player by taking back the whole pixels and clearing the fraction of x (`0x8F6E`-`0x8F74`; an earlier
  note here said the fraction stays). After such a bump
  in the air, holding towards the wall gives no speed while it is still beside him (`0xAAA0`). VERIFIED, compared.

## Level start (2026-12-24)

VERIFIED in the emulator (frame by frame from the start of levels `29`, `52`, `55`):

- the player starts as if on the ground: with no floor there the first frame drops him 1 px and he falls from that, which
  also sets the phase of an endless rubber bounce (level `52`);
- levels `29` and `42` have two extra rows at the top (header byte 1, bits 6-7; `0xFFFAD2`), and the start position of the
  header is *not* moved down with the map: in the engine's coordinates it is 32 px higher than the header says;
- a wall overlapping the body at the start pushes him out sideways (level `29`).

UNVERIFIED: whether the goal flag of those two levels is shifted in the same way.

## Enemies compared with the emulator (2026-12-24)

VERIFIED with `tools/compare_enemies.py` and by tracing single objects:

- the ball (type 6) and the fireball (type 25) turn their speed round on the frame after they touch a surface, after
  gravity, and are first put against it (one pixel short of a floor), so a ball gains height as it bounces. The bottom of
  the level holds a ball up. A ball placed above a floor starts falling from the spawn point;
- walkers on the engine at `0x3E392` (types 4, 8, 16, 19, the hurler, the guard) fall with gravity `0x4000` and a limit
  of 24 px a frame (`0x3E682`), twice the gravity of the other walkers;
- the bosses made of heads are created, like other enemies, only when the view comes near their record;
- a spawn point on a cell corner counts as on the floor when any part of the body has floor under it.

Where positions still differ: types 15 and 24 pick headings at random and type 25 adds random speed to each bounce, so
they cannot agree frame by frame.
- the walkers that rush (types 4, 8, 16) are created with their 120 frame pause between rushes already running, and type 8
  with its 300 frame leap counter full (VERIFIED in the emulator, the pause word `0x42` at creation).
- pushing on the ground at a wall he already touches, the player's `vx` stays zero (the edge of the map only clamps the
  position); a rubber wall throws him back whichever of the body's cells hits it. VERIFIED in the emulator (levels `02`,
  `49`). UNVERIFIED where the original zeroes the speed. A crouching player is different: the speed goes on growing until a
  whole pixel would be crossed into the wall (VERIFIED, compared on level `5d`, 2026-12-25).
- type 23 always sets out leftwards (`0x327BE`), wherever the player is (VERIFIED in the emulator, level `66`).
- the edge of the map is not a wall: it takes the speed and the fraction of x (`0x8F90`), in the air too.
- a crumbling block stays solid for 14 frames from the touch (VERIFIED in the emulator, levels `4c`, `2e`).

## Contacts and the shield guard (2026-12-24)

- What a touch of an enemy or its shot does comes to the player on the next frame (VERIFIED in the emulator).
- Type 17's leap: once its wait is over it goes only at the 37th frame of its 40-frame walk cycle (`0x3D948`, VERIFIED:
  three leaps measured); it stands a few frames after landing and the
  cycle starts over (port: 4 frames, fitted to the measured leaps). Gravity is added after the step. A walker's y is the
  pixel above the floor.
- The frame after a bump into a wall in the air has no steering (`0xA9E4`, state 3 skips the horizontal move). A player
  gliding on the ground away from where he faces is not stopped before reaching the next pixel of a wall (VERIFIED,
  compared).
- Terrain of class 7 takes its hit on the next frame, as enemy contacts do (VERIFIED, level `4f`).

## Where a walker stands (2026-12-24)

VERIFIED (105 levels, 100 frames in): the walkers of types 0, 1, 3, 4, 8..11, 13, 16..19 and 26 have their y one pixel
below the spawn y (on the top row of the floor, not above it), in the air too, and their contact boxes go from there. The
engine keeps them one row up and takes the boxes one row down (not yet for type 17). VERIFIED that this matters: with
helmet 2 a stomp on a type 10 on level `01` came one frame early.

## One stomp per touch (2026-12-24)

VERIFIED (disassembly of 0x844, 0x1C2C; levels `06`, `01`): a contact with an enemy sets `0xFA75`; its value of the
previous frame is kept in `0xFA74`. While that is set, a contact only gives the player code 0x28 (hurt): the enemy gets no
message and cannot be stomped until a frame passes without touching.

## Leaving a wall in the air (2026-12-24)

VERIFIED (disassembly of 0xAA88..0xAD64, 0xAF10; level `06` frame by frame): after a bump in the air the state lasts while
something solid is still beside the body and the player is not pushing away. When the wall ends and he is still pushing
towards it he is first set one pixel on, without speed (`0xAD34`), and steers again from the next frame.

## The same helmet again (2026-12-24)

VERIFIED (writing `0xFBD0`/`0xFBCF` as a pickup does, walking and crawling): taking the helmet already worn refills the
hit points and sets the horizontal speed back to 0.

## Walking onto a slope (2026-12-24)

VERIFIED (compared, levels `06`, `1f`, `2c`, `63`, `68`, uphill and down): the frame that walks from flat ground onto a
slope moves only x; y follows the slope from the next frame (movement state 2 becomes 6).

## Shards hurt the player (2026-12-24)

VERIFIED (disassembly of 0x219C; level `4d`, frame by frame): a shard of a crumbling block whose point gets strictly inside
the player's box is spent and hurts him on the following frame. That the shards of a broken ice block do the same is
UNVERIFIED (assumed: they are the same kind of object in the engine).

## Nothing else moves while a helmet goes on (2026-12-24)

VERIFIED (emulator, level `55`): for the roughly 60 frames of the change after picking up a helmet the enemies stand still.
Whether platforms, timed blocks and shards stop too is UNVERIFIED (the engine lets them go on).

## Leaving a wall in the air (2026-12-25)

VERIFIED (compared on levels `4d` and `12`): after bumping into a wall in the air, the frame on which the opposite
direction is first held has no sideways step; steering starts on the next one.

## Braking to nothing on the ground (2026-12-25)

VERIFIED (code `0x8E22..0x8E3A`; compared on level `12`): when the walking speed reaches exactly zero the player becomes
standing and the standing routine runs in the same frame, so a held direction gives its first step at once.

## No climb onto a ledge while turning away (2026-12-25)

VERIFIED (compared on level `35`): jump pressed together with the direction away from the wall does not climb onto the
ledge.

## Hauling onto a ledge takes time (2026-12-25)

VERIFIED (code `0xAC16..0xAC2C` waits for an animation; measured on level `35`): after the climb onto a ledge nothing
moves the player for 21 frames; steering starts on the one after. The animation is the stream `0x8BB4` (frames
`0x28`..`0x40`, three ticks each), drawn at the place on the ledge.

The fraction of the height the player had is kept on the ledge (VERIFIED, second demo: 336.5 in the air becomes 319.5
standing); later jumps are a pixel different without it.

## A wide body steps over no block (2026-12-25)

VERIFIED (compared on level `06` with helmet 1): walking against a one block high wall stops the player however wide the
body is.

## A helmet given to the running game (tool note, 2026-12-25)

VERIFIED (measured): writing `0xFFFC46` in a running level changes the number only; the body (width `0xFA78`) stays the
helmet-less one. Written (with `0xFFFBD0`) while the level loads, the player is created wearing it
(`Emu.warp(level, helmet=N)`, used by `--helmet`). Comparisons made with the old way are not valid.

## A level starts with what the player brings (2026-12-25)

VERIFIED (compared on level `12` with helmet 5): a wide body that starts against the edge of the map is pushed inside it.
VERIFIED (read: the writes of `0xFC40` are the new game, the death, a hit, a heal and the helmet change): the hit points
are not filled again by a level starting; they carry over.

## Slopes and crouching (2026-12-26)

VERIFIED (compared on levels `01`, `06`, `38`): on a slope holding down walks down it instead of crouching; getting down
on the flat beside the foot of a slope, the wider crouching body is pushed off it as off a wall; and pushing from the
flat at the foot of a slope that the helmet cannot walk onto builds up no speed (helmets 3, 4, 5, 8).

## A hole in a wall, entered from the air (2026-12-26)

VERIFIED (disassembly `0xAAC8`, `0xADB8`, `0xAE6E`; compared on level `55`): while the player pushes against a wall in
the air, a hole in it exactly as high as the body (one block for helmets 5 and 9, two otherwise) takes him in: he moves
one pixel into it, stands on its floor and the vertical speed is dropped. Rising, the hole is looked for on the frame the
feet pass into another row of blocks; falling, on the frame the head does.

## Helmet 9's kick (2026-12-26)

VERIFIED (code `0xAB74`-`0xAC84`, compared on level `55`): the kick exists only while the player is on the wall (pressing
away from it lets go first), nothing moves on the frame it starts, and a head bump beside a wall's end lets go of the
wall on the same frame.

## The top of a slope (2026-12-26)

VERIFIED (compared on level `1e`): standing level with the top of a slope that lies in the row below, and heading up it,
is still flat ground: no slope pace applies.

## The frame after a helmet change (2026-12-26)

VERIFIED (watched in the emulator, level `05`): no controller is read while a helmet goes on (`0x7C40`-`0x7EB0`), and the
speeds are cleared at the end; the first frame after it still acts on the buttons held when the change began.

## Picking items up (2026-12-26)

VERIFIED (measured in the emulator by placing the player around a helmet item): contact needs |dx| < half width + 7 and,
vertically, the player's feet between 12 pixels above the item's origin and 31 below it (32 tall player). It is tested
against where the player was before this frame's movement. An item at rest has its origin 2 pixels below the port's.

## A head bump while moving sideways (2026-12-24, corrected 2026-12-25)

VERIFIED (code `0xA75A`/`0xA762` and `0x914A`; compared on levels `19`, `31`, `4d`, `5b`, `65`): in the air the player is
moved up first and sideways afterwards, so the ceiling is looked for at the x they are at before the frame's sideways
step. It is looked for in every block from x - half width to x + half width, both included. (The earlier rule, "at the x
this frame leads to", looked right only because the width used was one pixel short.)

## Wide and narrow bodies (2026-12-24)

VERIFIED (code `0xB41C`, `0xB43A`, `0x8E3E..0x8EA2`; box read in the emulator for helmets 1..9; movement compared on
levels `01`, `02`, `05`, `06`): the half width comes from the byte table `0xB408` for the helmet worn. Standing looks at
every block between the two edges of the body, not at a few points. Helmets 1 and 5 do not walk down slopes: they stay
level while anything solid is under them.

## The big walkers in the air (2026-12-24)

VERIFIED (code `0x3E682..0x3E750`; compared with the running game on levels `07` and `46`): the walker at `0x3E392`
calls no behaviour code while it falls, so no throw count, rush or strike moves on; a wall met in the fall clears its
sideways speed until it lands.

## Platforms that are not in the map (2026-12-24)

VERIFIED (disassembly of 0x2366, 0x23EA, 0x2574, 0x2744, 0x40D2 and 0x8D72; then compared frame by frame with the
emulator): platforms are records of their own, neither map cells nor objects, in 21 of the 105 levels.

- Data: table of s16 offsets at 0x43A6 indexed by the header number (byte per level at the table of 0x4033E), into
  records of 12 bytes from 0x2BB6, ended by a byte with bit 7 set: u16 x, u16 y (blocks); u8 left, right, top, bottom
  of the window (units of 32 px); u8 shape (0 single row, 2 capped row, 4 capped column, 6 tiled; bit 7 = special);
  u8 size (high nibble width - 1, low nibble height - 1, in blocks); u16 script.
- One record is looked at per frame. A platform exists while the player is inside its window.
- Script (from 0x3602): legs of u16 frames, s32 vx, s32 vy (16.16); a frame count with bit 15 set is followed by a u32
  address to go on from. 0 frames lasts 65536.
- Special records: script 0 sinks when landed on (at half the landing speed, all of it with helmet 6, a quarter with
  helmet 9) and springs back by 0x7000 a frame, at most 1.5 px; 4 falls once stood on; 8 rises once stood on by 0.25 px
  a frame up to 4; 12 is seven pieces waving up and down (velocities at 0x436E).
- Collision: the player's box (x +/- half width, 32 px high) is pushed out along the side it overlaps by less; from above
  he stands on it and is carried. Carried into a ceiling, or pushed both ways, he dies.
- Pictures: the streams at 0x5B92 and 0x5C83, unpacked at 0x1280 and 0xD5C0; palette line 0, above the blocks.

Compared: scripted paths match the RAM records exactly; standing, carrying, sinking and rising match the player's
position. UNVERIFIED: what a rider of a falling platform does when it leaves its window (the original keeps moving him by
its last speed for a while, the engine drops him); whether enemies can stand on platforms (they cannot here).

## Effects (2026-12-25)

A census of what the original draws that is only there to be seen. Read from the disassembly; what says so was also
watched in the emulator.

**A broken block** (rock `0x10E86`, ice `0x10F44`), VERIFIED (disassembly; positions compared frame by frame with the
emulator, level `01`, a blow from below): the map cell is replaced at once; a 16x16 picture (tile `0x224`, ice `0x241`)
stands 4 px towards the way of the blow for 2 frames (ice 3); then `0x292E` (jump slot `0x2A4`) adds five 8x8 fragments
(tile `0x228`, in front of everything) at offsets (0,0) (0,8) (8,8) (8,0) (4,4). Velocities by direction are in the tables
at `0x29FC..0x2A42`, gravity `0x36B0` a frame (`0x2A4C`). There are six groups, used in turn; a group goes when its last
fragment (the one tested at `0x2A94`) leaves the screen.

**A charged rubber block** (`0x10DA4`, side table `0x933E`), VERIFIED (disassembly): sound `0x56` and 15 frames in which two
pictures take turns (special words `0xE60C/D` for a block whose low byte is `0x0C` or `0x0D`, else `0xE60E/F`; the second
one first, for 2,1,1,1,2,2,3,3 frames); at most ten at a time. The picture was checked, the motion not watched.

**The common puff** (`0x1D84` with task `0x1F08`), VERIFIED (disassembly): a helmet's attack that overlaps an enemy leaves
the puff at its own position, except frames `0x1160..0x1180`. Helmet 8's bolt also puffs against a wall.

**Bits thrown off** (all harmless), VERIFIED (disassembly; pictures checked, motion not watched):
- turret (`0x324F8`), when its projectile ends and when it dies (from 16 px up): five shells (frame `0x6EC`, `0x6F0` after
  the first bounce) at (1,-1) (-1,-1) (0.5,-2) (-0.5,-2) (0.125,-1.75), gravity `0x1000`, turned back with half speed by
  what they meet (off a slope the two speeds change places instead, at full speed, `0x326C6`/`0x326DC`), gone at the
  third meeting;
- a nest's creature (`0x338F8`): one such bit (frame `0x900`) at twice its sideways speed;
- flying machine, first hit (`0x351EE`): ten pieces (frame `0xDD8`), speeds half the table at `0x351C4` plus half its
  own, gravity `0x3000`, through everything, mirrored after 5 frames and then every 10;
- splitter (`0x3B9B0`): the circling piece (frame `0x9C8`) sinks a pixel a frame, swaying by the speeds at `0x3BA60`, five
  4-frame steps each way;
- a bat's egg (`0x34C4A`): frames `0x584` and `0x588`, 3 frames each, where it stops.

**Type 12 goes on as type 13.** VERIFIED (disassembly `0x3492C -> 0x3CD16`, and watched in the emulator, level `06`): the
"bat" is a winged dragon; two frames into its puff a dragon on foot (type 13) appears 16 px below, with the hit points and
speed that its own spawn word gives that type, and falls to the ground.

The sparks left on slopes by the spiked ball (type 25) are described with it above.

## Pause (2026-12-25)

VERIFIED by reading the code and by running both sides (`tools/play.py`).

- Start (without A held) in a level sets `0xFFFFFAD0` (`0x74C8`); the main loop then runs `0x6874`: every colour of the
  level is halved (`0x6C54`, except colour 15 of the first line, the white of the counters) and a box of 16 x 5 tiles is
  written over the foreground at camera + (96, 64), in whole tiles. Its letters are the 25 tiles at `0x6552`.
- Up and down choose; only start confirms. The maps are at `0x6D84` ("resume play", "restart round") and, with one life
  left, `0x6CE4` ("resume play", "give up").
- "Restart round" (`0x6B40`) takes a life and the helmet, sets the hit points to 2 and loads the level again with the
  clock at 3:00: a fade to black and the level, without the card a death brings.
- "Give up" plays sequence `0x68` and kills the player: game over. The music stays held (no `0x000E1338`), so only that
  sequence and the death's (`0x60`) are heard. After a last death without the pause the level's music plays on under the
  game over screen (both measured on the emulator's sound output).
- Start with A held does not pause (`0x74C8`). The level skip of the code (`0x74E0`: hold A, C and start) needs
  `0xFFFFFC37`, which is only set if the ROM word at `0x7190` is not zero (`0x0B98`); here it is zero, so the skip is
  switched off (VERIFIED: A+C+start changes nothing in the emulator).

## The wait between pictures (2026-12-25)

VERIFIED (measured frame by frame on the emulator, level `02`): a fade takes 16 frames; the screen then stays of that
colour while the next thing loads, about 20 frames before a level card and 58 before a level. The level starts running
some 5 frames before the end of that wait and fades in over 16 frames, taking the pad all the while. A card left with
start fades out like a level. Through an exit block the wait is yellow and the fade in starts from black.

## The death as it is shown (2026-12-25)

VERIFIED (code `0xB79C`; path compared frame by frame with the emulator on level `02`).

- Sequence `0x60`; then the pose (frame `0x54`) for one frame, and each frame after it `vy += 0x3000` from -4 pixels and
  `x += 0x8000`. A helmet is taken off first (`0x7C40`).
- Out of the bottom of the level (`0x9142`) the pose is left alone and the fall goes on, with `0x4000` of gravity.
- The camera stays, the clock goes on, the music plays. The enemies stand still (VERIFIED in the emulator, levels `5C` and
  `62`: positions and pictures do not change; an earlier note here said they go on). Whether platforms, timed blocks and
  shards do too is UNVERIFIED (the engine lets them go on). About 384 pixels below the picture's top the
  player is gone: only then is the life taken, and the fade or the game over screen follows.
- A new game has 3 continues (`0x06AA`).

## Setting off from standing (2026-12-27)

VERIFIED (code `0x77A4`, probe `0x922C`; compared on levels `16`, `22`, `66`). Only in the standing state, with a
direction held, the original looks at the column x + half + 1 (or x - half - 1), over the body's height, and stays with no
speed if it is solid. Walking does not look: a speed taken away there does not make him stand again. The probe does not
reject the column past the right edge of the map (`0x924A` takes it as equal to the width), so it reads the first cell of
the next row: at the right edge he stays still or not according to what starts the rows below.

## The frame a helmet is taken (2026-12-27)

VERIFIED on levels `0F`, `35` (and `0x7ACC`, width table `0xB408`). On the ground the original stops before that
frame's step (in the air it takes it), and if the new helmet's body would be in a wall it is pushed clear at once.

## The walking animation on ice (2026-12-27)

VERIFIED (code `0x95A4`, frames watched on levels `08` and `0A`): the cycle advances `0x40` of a picture-per-`0x100` a
frame whatever the speed, and with neither direction held the standing picture shows while he slides. VERIFIED
(disassembly only, `0x95EA`): on other ground helmet 9 advances the cycle twice as fast; the skid picture is the plain
kid's only.

A score or diamond burst starts when its box has finished bouncing, like any other content (VERIFIED on level `1E`:
the ten diamonds are counted 34 frames after the engine used to count them).

## Bosses compared with the running game (2026-12-27)

With `tools/compare_boss.py` (player standing, health held) and `tools/fight_boss.py` (dropped on a head at the same
frames on both sides). VERIFIED:
- the heads of types 34 and 36 and the parts of type 32 follow the same paths to the pixel over 900 frames (type 35
  too, but created a few frames earlier after the player is moved across the level);
- a head's script starts two frames after the level; it sees the player when its `y` is 0..64 below the player's
  (original coordinates); what it throws appears two frames after the windup;
- a boomerang moves first and slows after (`0x3A24C`); the little head of the last boss is still for two frames, and
  after firing stays whole for 50 frames and shrinks for 30 (`0x37BFC`);
- the thrown thing shows two frames after the windup but starts from where the head was at the windup;
- the flag is switched on the moment the third head starts to die (`0x39EC2`), same frame on both sides for types
  34, 35 and 36; a boss object is created two frames after the view comes near its record;
- a thing thrown or fired that touches the player obeys the one-stomp-per-touch rule too (level `33`, the little head);
- head contact reaches from 64 px above its base; hit points are at object `+0x3E` (20 for type 34, 30 for 35 and
  36): one a blow, same bounces and deaths on both sides for the blows compared (type 34: two deaths; 35 and 36: one
  blow each); the last boss's blows count 1 to 7 alike.

Fought to the flag with `--weak` (one blow left): all four bosses agree in every bounce, death and in the frame the
flag appears (the last boss: 23 blows alike as they come, then its 37th). The last boss counts its blows in `+0x3E` of
an object of its own (`0xFFFFFB72`), not of the face. The ending itself is compared under "The ending".

## Timing of the scenes before the title

VERIFIED (running game in an emulator, picture by picture): the first five scenes fade out over 16 frames; between
scenes the screen stays black for 29, 27, 27, 21 and 41 frames, and white for 34 after the flash before the title,
while tiles are unpacked. The background of the fourth story scene sits one pixel higher than its map.
UNVERIFIED: whether these waits are the same on real hardware.
The title waits 14 frames more before sliding, and its lettering 2 more after that, than the code's counts alone give;
the original leaves the title for the demo about 837 frames after the figure's scene begins.

## Timing details found with the demos (2026-12-26)

- Prize box: its object (`0x1007A`) makes the cell solid, moves 6 px up, 6 down, 5 up, 5 down, 4 up, 5 down at 2 px a
  frame (31 frames), then writes the breakable block (or, after a first blow of two, the one-blow box, `0x101D8`) and
  spawns the content. VERIFIED (code; the frame the box opens and the item appears, against the first demo).
  While it moves it flickers between the spent rock and its own face, three frames each (stream `0x101B6`, frames
  `0x1058`/`0x1060`, the common tiles the map uses too). VERIFIED (pictures of the running game). A bumped slider plays
  stream `0x111CE`: frames `0x1088`..`0x1094` four frames each, `0x1084` for 20, then the four again (52 frames; the
  block is written back when the stream ends); the riser's frame `0x109C` is its own picture. VERIFIED (code and tiles;
  for the slider, frame ids and timing read from the running game on level `0C`).
- Stomp bounce (`0xB6A8`): only the pixel words of the old position are written back, so x and y keep the fractions of
  the current frame; then the whole x velocity is subtracted and half of it added to it. VERIFIED (code; position to the
  fraction in the second demo).
- A walker that has stood on ground keeps its sideways step on the frame it walks off a ledge; one created in mid-air
  does not move on its first frame. VERIFIED (the dragons of the second demo, position by position).

## Contacts and pickups (2026-12-26)

- Contact boxes that only meet count (`0x1B76`): the player's box is in `0xFA7A`..`0xFA80`, the other from the frame
  table. VERIFIED (code; the stomp on a dragon in the second demo, edge on edge).
- A helmet touched on one frame goes on in the next: on the ground before the step, which is not taken; in the air
  after it. VERIFIED (both demos, long games, and the start of level `55`).
- A dragon (type 13) walks on its attack frame before the count is looked at, and waits two frames after its flame
  (`0x3CFE4`, `0x3CFEA`): 71 still frames. VERIFIED (code; pauses timed on levels `0D`, `15`, `44`).

## Shards' first cell, and hauling onto a ledge (2026-12-27)

VERIFIED (disassembly of `0xEE1A`-`0xEE50`; shard and crumbling lists read from the emulator, level `45`): a shard moves
on the frame it is made. When its timer first reaches 0 it moves into the next cell without looking at it (`0xEE24`);
the cell is looked at from the next frame on, and every later one as soon as it is entered. That a broken ice block's
shards follow the same rule is UNVERIFIED (assumed: the same objects).

VERIFIED (disassembly of `0xAA94`-`0xAC3E`; long games on every level): whether a jump pressed in the air hauls the
player onto a ledge is decided after the frame's vertical movement.

**The rubber block's picture** (`0x144DE`), VERIFIED (disassembly; the eight tiles compared byte for byte with video
memory on level `01`): tiles `0x2F3`..`0x2FA` are not stored. At level load the four tiles of one block of the level
kind's table (`[0x7B020]`, block number from the bytes at `0x14576`, one per kind) are read back from video memory,
used twice, and tiles `0x26E`..`0x275` are laid over them (colour 0 lets the block through). The result goes to VRAM
`0x5E60`. A block that is away from its cell (bouncing) leaves the block under it in the map.

## Opening a box and taking what comes out (2026-12-28)

VERIFIED (disassembly; one box of level `11` with its content rewritten in the emulator, all 16 values, compared with
the engine frame by frame):

- When the box has finished bouncing, a second task (`0x102B8`) shows a flash one block above it: tiles from `0x2CF`,
  24 x 24, four pictures for 4, 6, 10 and 4 frames (script `0x102DE`). It is drawn over what falls out.
- A diamond, an extra life (`0xFE7A`) and a clock (`0xFF1E`) do not count when touched: they fly over the screen for
  32 frames, to (294, 48), (295, 31) and (56, 31), and count on arrival.
- A player a helmet is going on sets off no block: a crumbling block beside him starts when the helmet is on.
- While he cannot be hurt again, the hit player is plain white for 2 frames out of every 6 (level `11`, frame by frame).

**Pick-ups left lying** (2026-12-28). VERIFIED (disassembly `0x10354`-`0x10434`, `0x10450`-`0x1047C`, `0x10C38`; one
box of level `11`, every frame for up to 2400 frames):

- A helmet has no lifetime and never flickers. This replaces "helmets use 800" above.
- A diamond lasts 500 frames; for the last 200 its picture goes 3 frames on, 3 off (script `0x10D80`).
- An extra life, a clock and a continue last 800; for the last 300, 6 on, 6 off (script `0x10C0E`).
- A falling pick-up stops on any cell whose class is not 0 or 2, slopes included (VERIFIED by reading; the stop on a
  slope was not watched). The engine's cells of classes 1 and 3 count as empty, so there it still falls through.

**A timed block coming back around the player** (2026-12-28). VERIFIED (compared on level `06`, game 5 of `long_play`;
thresholds found by moving the player in the emulator one frame before the block returns): a player falling with the
feet inside the returning block is taken up onto it when the frame began with them at most 18 pixels below its top; at 19
they fall on. The same happens to a player standing still (level `5d`, game 0: the feet 16 pixels below the top).
The routine that does this has not been found (UNVERIFIED). Measured with no helmet.

## Creature review against the running game (2026-12-31)

Each type was put beside the original in the emulator, the player started near it and dropped on it.

- **Chains of crumbling blocks** go a cell every three frames (VERIFIED: the frames of their sound on level `18`): a
  block set off by a shard does not move its own shards until the next frame.
- **The ball** (type 6) lands on a block that only one of its lower corners comes down on (VERIFIED, level `16`).
- **The thrower** (type 3, `0x3C538`, VERIFIED by reading): spawn word 2 always throws when it may, words 0 and 1 about
  every other time (random). It takes a palette of sixteen colours of its own (`0x36D7A`, pictures compared).
- **Heard or not** (VERIFIED by reading, `0x11F0`..`0x1218`): a creature's byte `+0x19` is clear while x - camera is in
  -64..352 and its sprite's y - camera in -128..352.
- **Turret** (type 5): `0x5E` is its shot as well as its end; script command 5 starts the object that plays it
  (VERIFIED, frames compared on level `0b`).
- **Fireball** (type 25): `0x5D` at every surface it touches (`0x32C60`, VERIFIED, frames compared), not only when it
  is destroyed.
- The flames of the burning walker are not drawn by the original on level `06` (the objects exist and hurt is
  presumably the same, UNVERIFIED); on levels `3c` and `40` they show.

## The foot of a slope, and deaths in the air (2026-12-31)

- VERIFIED (running game, level `04`, from x 56, y 340, no input): sliding off the low end of a slope with nothing
  under the middle of the body, the player falls, although a side is over a block whose top is level with the slope's
  foot.
- VERIFIED (running game): the flying creatures were beaten in the original by writing the "landed on" code (`0x2C`) to
  `+0x38` of their object, and compared with the port's stomp: flying rock (14), whirlwind (24), fireball (25), airship
  (15), winged dragon (12). The winged dragon bursts in its own colours, over the dragon on foot that comes out of it.

## Blows and deaths compared one by one (2026-12-31)

- VERIFIED (running game, pictures and palette memory, level `10`): a boss's head that has been hit is drawn with the
  fourth colour line, a silver one of its own (ROM `0xA1C70`, entries 1-15), and two frames in every six that line is
  filled with white; the flash lasts ten frames. Seen on levels `1E` and `2A` too (white frames).
- VERIFIED (running game, sequence of object frames against the ROM animation): the port's death pictures are the
  original's, with the same lengths, for types 4, 6, 7, 10, 11, 13, 18, 19 and 27; types 8 and 16 too (object frames
  read side by side).
- Method: writing `0x2C` to `+0x38` of an object does not reach every creature (the thrower consumes it without
  reacting); putting the player just above it, falling, does.

## Sound review (2026-12-31)

`0xE1328` starts sequence D0 (108 calls), `0xE132C` stops it (8 calls).

- VERIFIED (code `0x3C352`, `0x3C474`, table `0x3C46C` = `0B 1F 42`): the walkers of types 26 and 10/11 have a looping
  sound, started when the first of a type is in view and stopped when the last leaves: `0x0B` for type 26, `0x1F` for 10
  and 11 (the third table byte is not reached).
- VERIFIED (code `0x3B426`..`0x3B45E`; `0x3C`/`0x42` heard in the emulator, level `01`): type 10's head plays `0x42` at
  the start of its 80-frame cycle and `0x3C` as it snaps.
- VERIFIED (code `0x10780`, `0x107E0`): the falling clock starts `0x0E` (a loop) when it appears; the last one to go stops it.
- VERIFIED (code `0xD760`): the count after a level runs with `0x0C` looping, stopped at its end; an extra life there plays `0x29`.
- VERIFIED (code `0x112D6`): a row of sliders sending its end block off plays `0x10`.
- VERIFIED (code `0x36320`, reached from `0x362BA`): the stone head (type 27) plays `0x25` as it starts to fade.
- VERIFIED (code `0x39EE2`..`0x39FC0`): a dying head of a boss turns for 120 frames, mirrored for stretches, plays
  `0x57`, turns ten times 17 frames more and is gone (290 frames in all).
- VERIFIED (code `0x371E6`, `0x378F8`): the little head of the last boss, giving up the chase, plays `0x4E` (a sequence
  with no channels) or `0x57` by a bit of the frame counter; the last boss coming apart plays `0x57`.

## Sound review, second pass (2027-01-01)

- VERIFIED (recorded from the running game with the music muted, against the driver's output): the loop of types 10
  and 11 (`0x1F`) is steady. A key released and pressed again in the same instant is lost on an emulated YM2612 that
  was not clocked in between; `ws::Chips` holds the press back one sample.
- VERIFIED (disassembly, stream `0x367CC`): the armoured hopper that outlives a blow plays `0x5C` 36, 54, 72 and 90
  frames after it and `0x60` after 112 (`0x3660E`, `0x3662A`). Not compared with the running game.
- VERIFIED (disassembly): type 3 plays `0x5F` when it straightens up from a blow it outlived (`0x3A930`); a hopper's
  `0x3F` comes 15 frames after its death (`0x3F3F0`). Not compared with the running game.
- UNVERIFIED: the `0x5F` of `0x3A87E`, reached as a type 3 is set up; the engine does not play it.

## Sounds of the prize contents (2027-01-01)

VERIFIED (code; each content made to come out of one real prize box of level `03` in the emulator and the commands to the
sound driver read frame by frame; helmet changes by writing the helmet to be put on). The box itself: `0x0D`.

| Content | As it comes out | When taken |
|---|---|---|
| diamond | nothing | `0x2D` |
| 10000 points | nothing, also when they give a life | (needs no touch) |
| ten diamonds | `0x2D` for each: four frames in a row, six more from the 24th | (needs no touch) |
| helmet | nothing | see below |
| extra life | nothing | `0x29` at the touch (`0xB94C`) |
| clock | `0x0E` for as long as it is about (`0x1078A`, stopped at `0x107E8`) | nothing |
| continue | nothing | `0x2C` at the touch, and `0x6A` as it goes (also if it goes untaken) |

An extra life from the score is silent, except in the count at the end of a level (`0xD7B2`).

Helmets (`0x7C40`): the one already worn gives `0x2A` and nothing else changes. Otherwise the old one comes off with the
music going on; then the music is held and the new one's sound plays (table `0x7ED8`). One that is only lost plays `0x68`
once it is off, and the music is not held. Seen: `0x2E` 72 frames after a change from helmet 2 to 3, `0x68` 54 frames after
losing helmet 3; both are the lengths of the scripts of the helmet coming off.

## Sounds of the player transformed (2027-01-01)

VERIFIED (every call to the sound driver in the player's code read; each helmet tried in the emulator on level `02`, the
driver's commands read frame by frame). The player's code has no command that stops a sequence: none of his sounds is a
loop. The jump is `0x17` for every helmet.

| Helmet | Sounds |
|---|---|
| 3 | strike `0x23` at the press, `0x5A` if it hits; `0x13` as the sword turns down in a fall |
| 4 | beam `0x35`; wave `0x3B`, fired by **Start with run held** (`0xFAB8`), not by A+C |
| 5 | shot `0x3E`, `0x24` as the skull goes up in its puff |
| 6 | `0x4C` on landing |
| 8 | the bolt `0x20` as it appears and **every 8 frames while it flies** (`0x8A64`); `0x4B` on a wall or a creature |
| 9 | `0x22` **each time it catches a wall** (`0xA9F6`); the kick off it is silent |

Landing on a creature is `0x4C`, climbing `0x1C` (helmet 6's claws), hauling up onto a ledge `0x64`. The diamond powers make no
sound of their own.

## Sounds of dying and of what the levels are made of (2027-01-01)

VERIFIED (code `0xB6F6..0xB852`, `0x5E02`; each death brought about in the emulator and the driver's commands read).

- A blow: `0x61`, `0x6B` from a trap's ball, `0x6C` from its column (`0x6D` is for contact code `0x30` with a blow, which only
  the advancing wall sets and with another kind of contact, so it is never heard). A blow that takes the helmet is still a
  blow; `0x68` follows once the helmet is off.
- Death: `0x60`, however it comes; the wall kills outright with it. With a helmet on, `0x68` once it is off - also when he
  has fallen out of the level, after as long as the coming off would take.
- Out of time: `0x51` and `0x60` together, and `0x51` again a second later.
- The level's own elements with a sound: break and ice `0x11`, prize box `0x0D`, slider `0x12`, riser `0x15`, side slide
  `0x10`, crumbling `0x14`, rubber `0x56`, count blocks `0x27`, traps `0x1E` (stopped as they hide), thunder `0x77`, the
  exit `0x76`. Moving platforms, spiked blocks and flags have none.

## Weather (2026-12-31)

VERIFIED by reading the code and, where said, against the running game. The high nibble of header byte 3 is the level's
effect: 1 the geysers and columns of lava, **2** night and rain (levels `29`, `4E`, `56`), **3** those and hail (`0C`,
`26`, `2B`, `5F`, `0F`). Set up at `0x14CBA`; run each frame at `0x6048`; `t` is the frame counter of the level `0xF808`.

- **Night** (`t` > 1200): colour 0 and colours 25..31 fade to the words at `[0x7B0C4]`; in theme 7 colours 1..15 too, to
  the words at `[0x7B0C0]`, and colour 0 and 25..31 take words 0 and 1..7. The fader (`0x14C0`) is run each frame on its
  own output with 4 of 256 more (63 frames): per 3-bit channel `c = (2c - ((64 - k(t - c)) >> 7)) >> 1`, `k` = 4, 8, ...
  (compared: 900 values of 900, with one frame of lag).
- **Lightning** (theme 7, `t` > 1500): a counter from 1; at 0 sound `0x77` and the colours at `[0x7B0C8]`; 27 frames on,
  the night's colours again and a new wait of `247 - (random & 0xF5)` (compared: the flash, the sound).
- **Rain** (`t` > 2100): one frame in four the background's name table is one at `0x6000`, a 64x64 pattern of line 0
  (map `[0x7B0BC]`, tiles `[0x7B0D8]`; theme 2 `[0x7B0E0]`, `[0x7B0E4]`, where it looks like snow), scrolled 8 pixels
  further down and to the left each time (compared by eye).
- **Hail** (effect 3, `t` > 2163): on for 1200 frames, off for 600. Up to five stones, a new one every 22..37 frames at
  `x` = camera + 40 + (random & 0xFF) on the view's top; 4 down and 1 left a frame; six pictures, 6 frames each
  (tiles `[0x7B0CC]`, line 1). A stone inside the height of the player's box and across it gives contact code `0x28`
  (a hit like any other; it goes on: compared). On ground or a slope it breaks into a splinter of two pictures that moves
  4 up and left.

## Inverse review (2026-12-31)

Lists made from the original (object routines started through `0x23C`, level data fields, block tables, pad reads,
counter writes, animation streams) and set against the port.

- VERIFIED (run in the emulator, level `02`): **the diamond power**. With A held, Start (`0x3F656`) takes 20 diamonds,
  and 30 more when there are that many left (the stronger form), and runs the helmet's effect from the table
  `0x3F6CE` (10 + 10 entries). Helmet 4 pays 2 (its wave) and helmet 5 pays 5. Seen with 20: gems circling (no
  helmet and most helmets), gems flying out (helmets 2 and 5); with 50: other patterns, `+1` hit point for helmet 6
  (word `0xFC4A`, `0x3FC44`), a life for helmet 8. See "Diamond power" below.
- VERIFIED (code `0x10A90`-`0x10ADA`, `0xD980`, not run): **a secret warp**. Taking a 10000 item on level number 4 with
  a score of 100000 or more starts 60 frames, after which the game goes to level `0x1F` with score 1000001 and no
  helmet.
- VERIFIED (code `0x35180`, `0x355E2`-`0x35875`; path, walk, stomp and death run in the emulator, level `20`): a flying
  machine brought down after its cover sends its pilot off as a creature of its own, 11 px above it, with the whole
  pixels of the machine's sideways speed and 1 px/frame upwards, gravity `0x2000`. It lands and walks at half a pixel a
  frame; at a ledge it turns round, or (roll of 0..10 in 0..47, by reading) hops on. One blow or power ends it: in the
  air it falls out of the picture, on foot it lies for 297 frames. Box of frame `0xD8C`. That touching its side hurts is
  by reading only.

## Diamond power

VERIFIED (code `0x3F580`-`0x40300`; the start and the look of every effect also run in the emulator on level `02`).

- **Start.** With no effect running, A and Start both held (`0x3F656`) take 20 diamonds, and 30 more when there are as
  many left: the effect is `0x3F6CE[helmet]`, ten further on for the stronger form. Helmet 4 gets nothing here. Helmet 5
  pays 5 (flag `0xFA29`, `0x7428`). While any gem remains no other effect starts.
- **Effects.** 20 / 50 diamonds, by helmet: 0 orbit / train; 1 shield / train; 2 rain / seeking rain; 3 slow / train;
  5 bouncing gems; 6 orbit / a hit point; 7 shield / sweeping rows; 8 orbit / a life; 9 short train / wide train.
- **Creatures.** The gems are a second attacker list of the contact routine (`0xF5A0`): each creature gets the code of
  the table at `0x1EBE` for its type, `0x1C` (a blow), `0x2C` (landed on) or nothing (type 2).
- **Shield** (flag `0xFA2B`, `0x1D02`): contacts no longer hurt the player; the creature still gets its code.
- **Slow** (flag `0xFA2A`, `0xE24`, `0x1444`): the level's creatures (object byte `+0x10`, set by the spawner at
  `0x36934`) and moving objects of classes 2 and 3 run one frame in four.
- **Hit point** (helmet 6): word `0xFC4A`, at most 4, added to the helmet's maximum; cleared by a death or a new game.

## The secret way out of level 4

VERIFIED (code `0x10AC2`, `0x7456`, `0xD980`-`0xDA6C`; the sequence also run in the emulator by setting `0xFB4C`; the
condition itself only read). A 10000 taken with a score of 100000 or more on level number 4 starts 60 frames; the colours
then run wild for some 300 frames and level `0x1F` starts at (`0x20`, `0x48F`) with no helmet and 1000001 points.

The sequence, after the 60 frames (VERIFIED by reading; times and video memory watched in the emulator): tiles
`0x2FB`..`0x624`, which nothing on screen showed, are cleared a row every 4 frames (`0xC2F2`); at 36 frames every object
but the player is removed; from about frame 43 the colours run. From frame 44 the background's tiles (`0x780`..`0x7FF`)
are cleared a sixteenth of their pixels every 3 frames, in the 4x4 order of the table at `0xC418` (`0xC378`), and each of
the 16 steps holds the colour run up for a frame.
Over it no sound command is sent but the arrival's (VERIFIED, sound queue watched), so the music goes on.

The colours (vblank routine `0x14C0`, VERIFIED by computing them against the emulator's palette) are the game's palette
blend run past its end. For each of the 64 entries, `source = colour & 0xEEE`, `target = (colour - 0x888) & 0xEEE`,
`x = 17 * frame`; for each nibble `d = (target - source) >> 1` and `channel = (source - (((-d * x + 64) >> 7) & 0xFF)) &
0xFF`; the three bytes are then packed with 4-bit rotations, so what overflows one channel runs into the next.

VERIFIED in the emulator (four boss and ordinary levels): under the slow effect the bosses' objects, too, move at a
quarter of their pace.

While a diamond power is about (flag `0xF5B8`), the eyes of the boss heads stop following the player and roll between
up and down every 8 frames (`0x37A22`, `0x37AF0`; read only).

**Run and Start with the run button inverted (`0xFDC9`). VERIFIED (run in the emulator, level `02`):** A with Start uses the
diamond power (and helmet 4's wave) with the option on or off, and Start alone never does: both read the button itself,
not the inverted flag that movement follows.

## Census of mechanisms after the countdown lid (2027-01-01)

VERIFIED (code and the data of every level; not a check of how exactly each behaves). The lid had been ported as a
picture only, so what can carry or act was listed again:

- Moving surfaces are allocated by `0x238E` alone: map platforms (`0x27B4`), the seven pieces of the waving row
  (`0x4328`) and the countdown lid (`0xFC52`, through the vector `0x29C`). All three are now solid.
- Every kind of special block and level object present in the data has a behaviour in the engine. Object types 8, 13, 14
  and 15 occur in no level. Eight cells of level `42` are slopes flagged special; the engine treats them as plain slopes.
- Level header effects are 0..3 and the only header flag used is the advancing wall: all implemented.

## What a sliding block does on its way (2027-01-01)

VERIFIED (code `0x1E4E`..`0x1E94`; run in the emulator, helmet 7, levels `39`, `11`, `17`, `1F`, each against the same
run with the block's object taken away). The flying block (object class `0x3C`) is an attacker of the contact routine: a
creature it meets gets the code -1, which its routine reads as death at once, whatever its hit points, and the block goes
on. The player is neither hurt nor pushed by it. What it does to a pick-up was not looked at.

The tank's gunner (`0x9832`), VERIFIED (code, and run with a creature put beside the tank on level `00`): he ducks when a
touchable creature's box is within x +/- 40 and y - 31..y - 15 of the tank.

**Attacks against creatures and blocks. VERIFIED (code `0x1D76`..`0x1EBA`, `0xBB80`, `0x933E`, `0x2574`):** an attack of the
first list gives every creature `0x1C` and leaves the puff; frames `0x1160`..`0x1180` (helmet 4's wave) and the second list
(the gems) give the code of the table at `0x1EBE` by creature type. Blocks are broken by the player's head and sides and
by shards, never by an attack. Platforms collide with the player only.
