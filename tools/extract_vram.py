#!/usr/bin/env python3
"""Decompress the tile blocks the original game loads into VRAM and write them as tile sheets.

The blocks are found by scanning the user's ROM for calls to the two loader stubs (0x11938 plain,
0x11940 with colour remap; see docs/public/RESEARCH.md). Source and VRAM destination are recovered from the
instructions just before the call; call sites that take them from variables or tables are reported as
unresolved. Output is ROM-derived: it goes under assets_generated/ (git-ignored), never commit it.

The colour remap of the 0x11940 loader is NOT applied, and sheets are grayscale.

Usage: python -I tools/extract_vram.py <rom> [--out assets_generated/vram]
"""
import argparse
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from extract_sprites import decode_tile, write_png  # noqa: E402
from md_lz import decompress  # noqa: E402

LOADERS = (0x11938, 0x11940)
COLS = 16


def find_calls(rom):
    """Yield the address of every `jsr (abs.l)` to a loader stub."""
    for stub in LOADERS:
        pattern = b"\x4e\xb9" + struct.pack(">I", stub)
        at = rom.find(pattern)
        while at >= 0:
            if at % 2 == 0:
                yield at
            at = rom.find(pattern, at + 1)


def arguments(rom, site):
    """Returns (source address or None, VRAM address or None) from the instructions before a call."""
    src = dst = None
    for p in range(site - 2, site - 24, -2):
        op = struct.unpack_from(">H", rom, p)[0]
        if src is None:
            if op == 0x41FA:  # lea d16(pc),a0
                src = p + 2 + struct.unpack_from(">h", rom, p + 2)[0]
            elif op in (0x41F9, 0x207C):  # lea abs.l,a0 / movea.l #imm,a0
                src = struct.unpack_from(">I", rom, p + 2)[0]
            elif op in (0x2078, 0x2079):  # movea.l (abs),a0: a pointer, usable only if it is stored in ROM
                size = 2 if op == 0x2078 else 4
                ptr = int.from_bytes(rom[p + 2:p + 2 + size], "big")
                if op == 0x2078 and ptr >= 0x8000:
                    ptr = len(rom)  # sign-extends into work RAM
                if ptr + 4 <= len(rom):
                    src = struct.unpack_from(">I", rom, ptr)[0]
        if dst is None and op == 0x303C:  # move.w #imm,d0
            dst = struct.unpack_from(">H", rom, p + 2)[0]
    return src, dst


def write_sheet(path, data):
    n = len(data) // 32
    width, height = COLS * 8, max(1, (n + COLS - 1) // COLS) * 8
    img = [0] * (width * height)
    for t in range(n):
        px = decode_tile(data, t * 32)
        for y in range(8):
            for x in range(8):
                img[((t // COLS) * 8 + y) * width + (t % COLS) * 8 + x] = px[y * 8 + x]
    write_png(path, width, height, img, 4)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("rom")
    ap.add_argument("--out", default="assets_generated/vram")
    a = ap.parse_args()
    with open(a.rom, "rb") as f:
        rom = f.read()
    os.makedirs(a.out, exist_ok=True)

    done, unresolved, total = set(), [], 0
    for site in sorted(find_calls(rom)):
        total += 1
        src, dst = arguments(rom, site)
        if src is None or dst is None or src >= len(rom):
            unresolved.append(f"{site:06x}: arguments not found")
            continue
        try:
            data, _ = decompress(rom, src)
        except ValueError as e:
            unresolved.append(f"{site:06x}: source {src:06x}: {e}")
            continue
        if len(data) % 32:
            unresolved.append(f"{site:06x}: source {src:06x}: {len(data)} bytes is not whole tiles")
            continue
        if (src, dst) not in done:
            done.add((src, dst))
            write_sheet(os.path.join(a.out, f"blk_{src:06x}_vram{dst:04x}.png"), data)
            print(f"call {site:06x}: {src:06x} -> VRAM {dst:04x} (tile {dst // 32:03x}), {len(data) // 32} tiles")
    print(f"loader calls: {total}, blocks written: {len(done)}, unresolved: {len(unresolved)}")
    for line in unresolved:
        print("  " + line)
    return 0


if __name__ == "__main__":
    sys.exit(main())
