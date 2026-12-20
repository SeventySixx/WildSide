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
