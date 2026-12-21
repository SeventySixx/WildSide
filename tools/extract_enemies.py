#!/usr/bin/env python3
"""Draw the frames of every enemy type from the user's own ROM, one row per type.

Output is ROM-derived: it goes under assets_generated/ (git-ignored), never commit it.

Usage: python -I tools/extract_enemies.py <rom> [--out assets_generated/enemies]
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from extract_sprites import write_png  # noqa: E402
from md_entities import (ENEMY_TYPE_COUNT, behaviour_frames, enemy_graphics, enemy_type,  # noqa: E402
                         static_frame)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("rom")
    ap.add_argument("--out", default="assets_generated/enemies")
    a = ap.parse_args()
    with open(a.rom, "rb") as f:
        rom = f.read()
    os.makedirs(a.out, exist_ok=True)

    for kind in range(ENEMY_TYPE_COUNT):
        if not enemy_type(rom, kind)[2]:
            continue
        tiles, pal = enemy_graphics(rom, kind)
        ids = behaviour_frames(rom, kind)
        frames = [f for f in (static_frame(rom, tiles, i) for i in ids) if f]
        if not frames:
            print(f"type {kind:02d}: no frames found")
            continue
        cw = max(f["w"] for f in frames) + 2
        ch = max(f["h"] for f in frames) + 2
        cols = 8
        width, height = cw * cols, ch * ((len(frames) + cols - 1) // cols)
        out = [(90, 90, 120, 255)] * (width * height)
        for n, f in enumerate(frames):
            ox, oy = n % cols * cw + 1, n // cols * ch + 1
            for y in range(f["h"]):
                for x in range(f["w"]):
                    v = f["img"][y * f["w"] + x]
                    if v:
                        out[(oy + y) * width + ox + x] = pal[v]
        write_png(os.path.join(a.out, f"enemy_{kind:02d}.png"), width, height, range(len(out)), 2, out)
        print(f"type {kind:02d}: {len(tiles) // 32} tiles, {len(frames)}/{len(ids)} frames drawn")
    return 0


if __name__ == "__main__":
    sys.exit(main())
