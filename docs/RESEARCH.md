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
  symbols created; 63 functions found without running auto-analysis. See `docs/TOOLS.md`.
- MAME (has a 68000 debugger and genesis driver): `a local MAME install` — not yet tested.
- Schematics folder: `a local folder of Mega Drive schematics` — not yet opened.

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
