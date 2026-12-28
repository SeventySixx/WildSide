#!/usr/bin/env python3
"""Parse the level headers of the user's own ROM; render each level's foreground, special blocks, enemies and collision classes.

Format knowledge: docs/public/RESEARCH.md, "Level format". Output is ROM-derived: it goes under assets_generated/
(git-ignored), never commit it.

Not rendered: the background layer, moving platforms' motion and the player. Enemies are drawn with one frame each at
their spawn position; hidden blocks look like scenery, as in the game (see the collision image).
The palettes of CRAM lines 2 and 3 are not known yet; tiles using them are drawn in grayscale.

Usage: python -I tools/extract_levels.py <rom> [--out assets_generated/levels] [--level N ...]
"""
import argparse
import json
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from extract_sprites import md_color, write_png  # noqa: E402
from md_entities import (apply_blocks, behaviour_frames, enemies, enemy_graphics, static_frame,  # noqa: E402
                         variant_of)  # noqa: E402
from md_lz import decompress  # noqa: E402

LEVEL_COUNT = 0x6A  # indices 0x00-0x69 have their own headers (UNVERIFIED as the real upper bound)


def u16(rom, a):
    return struct.unpack_from(">H", rom, a)[0]


def s16(rom, a):
    return struct.unpack_from(">h", rom, a)[0]


def u32(rom, a):
    return struct.unpack_from(">I", rom, a)[0]


def pc_target(rom, at):
    """Target of the `lea d16(pc),An` instruction at `at`."""
    return at + 2 + s16(rom, at + 2)


def parse_header(rom, level):
    index = struct.unpack_from(">b", rom, u32(rom, 0x4033E) + level)[0]
    at = 0x4033A + s16(rom, 0x40342 + 2 * index)
    width = rom[at] * 20
    height = (rom[at + 1] & 0x3F) * 14 + (rom[at + 1] >> 6) * 2
    return dict(level=level, header=at, width=width, height=height, kind=rom[at + 2] & 0x3F,
                theme=rom[at + 3] & 0x0F, index=index, start=(u16(rom, at + 4), u16(rom, at + 6)),
                flag=(u16(rom, at + 8), u16(rom, at + 10)), map=u32(rom, at + 12), objects=u32(rom, at + 16))


def block_map(rom, h):
    """One byte per 16x16 block, row-major. Some levels store a few bytes more or fewer than width*height."""
    data, _ = decompress(rom, h["map"])
    size = h["width"] * h["height"]
    return (data + bytes(size))[:size], len(data)


# Collision classes (bits 12-14 of the map word). Seen in data and code: 4 and 5 are the two slope directions, 6 is
# solid; 7 is treated like a solid variant; 0 is empty. Names beyond that are not established.
CLASS_COLOURS = [(20, 20, 40), (230, 230, 230), (255, 60, 60), (60, 255, 60), (60, 120, 255), (255, 220, 0),
                 (255, 0, 255), (0, 255, 255)]


def map_words(rom, h, blocks, revealed=None, contents=None):
    """The word map the game builds: bits 12-15 attribute, low byte block id, then the special blocks on top."""
    table = u32(rom, u32(rom, 0x7B030) + 4 * h["kind"])
    words = [(rom[table + b] & 0x0F) << 12 | b for b in blocks]
    objects = apply_blocks(rom, h, blocks, words, revealed, contents)
    return words, objects


def remap_tables(rom, h):
    """(block graphics table, theme graphics table): the 16-entry colour remaps chosen at 0x11E38-0x11E9E."""
    kind = {10: 0x11E44, 9: 0x11E50, 7: 0x11E5C}.get(h["kind"], 0x11E38)
    theme = {9: 0x11E86, 7: 0x11E92, 3: 0x11E9E}.get(h["theme"], 0x11E7A)
    return pc_target(rom, kind), pc_target(rom, theme)


def load_vram(rom, h):
    vram = bytearray(0x10000)

    def load(source, dest, remap=None):
        data, _ = decompress(rom, source)
        if remap is not None:
            lut = rom[remap:remap + 16]
            data = bytes(((lut[b >> 4] << 4) | lut[b & 15]) & 0xFF for b in data)
        data = data[:len(vram) - dest]
        vram[dest:dest + len(data)] = data

    kind_remap, theme_remap = remap_tables(rom, h)
    theme_table = u32(rom, 0x7B01C)
    load(u32(rom, u32(rom, 0x7B018) + 4 * h["kind"]), 0x1780, kind_remap)
    load(u32(rom, theme_table + 4 * h["theme"]), 0xF000, theme_remap)
    if h["theme"] == 3:  # a fourth block of tiles (0x11EAE)
        load(u32(rom, theme_table + 0x34), 0xF800, pc_target(rom, 0x11EAE))
    if h["theme"] == 7:  # and a small one, in two variants (0x11ECC, 0x11EEE)
        variant = rom[h["header"] + 3] >> 4 in (2, 3)
        load(u32(rom, theme_table + (0x30 if variant else 0x2C)), 0xFCA0, pc_target(rom, 0x11EEE if variant else 0x11ECC))
    load(u32(rom, 0x7B034), 0x4400)
    load(u32(rom, 0x7B03C), 0xD740)
    compose_rubber(rom, h, vram)
    return vram


def compose_rubber(rom, h, vram):
    """The rubber block's eight tiles (VRAM 0x5E60) are built at level load (0x144DE): tiles 0x26E.. over the four
    tiles of one block of the level's kind (number: table 0x14576), used twice. Colour 0 lets the block through."""
    block = u32(rom, u32(rom, 0x7B020) + 4 * h["kind"]) + 8 * rom[0x14576 + h["kind"]]
    under = [(u16(rom, block + 2 * q) & 0x7FF) * 32 for q in range(4)]
    built = bytearray()
    for i in range(8):
        for a, b in zip(vram[(0x26E + i) * 32:(0x26F + i) * 32], vram[under[i % 4]:under[i % 4] + 32]):
            built.append((a & 0xF0 or b & 0xF0) | (a & 0x0F or b & 0x0F))
    vram[0x5E60:0x5E60 + len(built)] = built


def palettes(rom, h):
    """4 CRAM lines of RGBA; unknown entries are grayscale."""
    pal = [(i % 16 * 17, i % 16 * 17, i % 16 * 17, 255) for i in range(64)]

    def colour(a):
        return md_color(u16(rom, a)) + (255,)

    fg = u32(rom, 0x7B018 + s16(rom, u32(rom, 0x7B028) + 2 * h["kind"]))
    bg = u32(rom, 0x7B018 + s16(rom, u32(rom, 0x7B02C) + 2 * h["theme"]))
    # A few levels have colours of their own (0x11D72-0x11E16), picked by the index of their header.
    index = h.get("index")
    fg = {3: 0x12CDA, 8: 0x12CDA, 5: 0x12CBC, 0x17: 0x12D26, 0x1A: 0x12D26}.get(index, fg)
    bg = {3: 0x12CF8, 8: 0x12CF8, 0x17: 0x12D54, 0x1A: 0x12D54}.get(index, bg)
    for k in range(15):
        pal[1 + k] = colour(fg + 2 * k)
    pal[0] = colour(bg)
    pal[16 + 8] = (0, 0, 0, 255)  # not loaded with the theme: the line holds black there
    for k in range(7):
        pal[16 + 9 + k] = colour(bg + 2 + 2 * k)
    if h["theme"] == 9:  # colours 8 and 10 change places once, as the level is loaded (0x129AE)
        pal[24], pal[26] = pal[26], pal[24]
    return pal


def render(rom, h, words):
    vram, pal = load_vram(rom, h), palettes(rom, h)
    table = u32(rom, u32(rom, 0x7B020) + 4 * h["kind"])
    special = u32(rom, 0x7B024)  # used by map words with bit 15 set
    width, height = h["width"] * 16, h["height"] * 16
    img = bytearray(width * height)  # CRAM index per pixel, 0 = backdrop
    cache = {}

    def tile(word):
        if word not in cache:
            at = (word & 0x7FF) * 32
            px = []
            for b in vram[at:at + 32]:
                px += (b >> 4, b & 15)
            rows = [px[8 * y:8 * y + 8] for y in range(8)]
            if word & 0x800:
                rows = [r[::-1] for r in rows]
            if word & 0x1000:
                rows = rows[::-1]
            line = ((word >> 13) & 3) * 16
            cache[word] = [bytes(line + v if v else 0 for v in r) for r in rows]
        return cache[word]

    for n, cell in enumerate(words):
        block, source = cell & 0xFF, special if cell & 0x8000 else table
        bx, by = n % h["width"] * 16, n // h["width"] * 16
        for q in range(4):
            rows = tile(u16(rom, source + 8 * block + 2 * q))
            x, y = bx + (q & 1) * 8, by + (q >> 1) * 8
            for r in range(8):
                start = (y + r) * width + x
                img[start:start + 8] = rows[r]
    return width, height, img, pal


def draw_enemies(rom, h, width, height, img, pal, cache):
    """Appends the enemy colours to `pal` and draws each spawn into `img` (8-bit indices)."""
    slots, spawns = enemies(rom, h)
    for s in spawns:
        kind = s["type"]
        key = (kind, variant_of(rom, slots, kind))
        if key not in cache:
            tiles, colours = enemy_graphics(rom, *key)
            frames = (static_frame(rom, tiles, i) for i in behaviour_frames(rom, kind))
            # first frame that is reasonably large, so effects and projectiles are not picked
            cache[key] = (next((f for f in frames if f and f["h"] >= 16), None), colours)
        frame, colours = cache[key]
        if frame is None:
            continue
        base = len(pal)
        if base + 16 > 256:
            raise ValueError("palette overflow")
        found = next((i for i in range(64, base, 16) if pal[i:i + 16] == colours), None)
        if found is None:
            pal += colours
        else:
            base = found
        left, top = s["x"] - frame["x_off"], s["y"] - frame["height"] + frame["y_off"]
        for y in range(max(0, -top), min(frame["h"], height - top)):
            for x in range(max(0, -left), min(frame["w"], width - left)):
                v = frame["img"][y * frame["w"] + x]
                if v:
                    img[(top + y) * width + left + x] = base + v
    return spawns


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("rom")
    ap.add_argument("--out", default="assets_generated/levels")
    ap.add_argument("--level", type=lambda s: int(s, 0), action="append", help="render only these (repeatable)")
    a = ap.parse_args()
    with open(a.rom, "rb") as f:
        rom = f.read()
    os.makedirs(a.out, exist_ok=True)

    headers, failed, enemy_cache = [], 0, {}
    for level in range(LEVEL_COUNT):
        h = parse_header(rom, level)
        headers.append(h)
        if a.level and level not in a.level:
            continue
        try:
            blocks, stored = block_map(rom, h)
            h["stored_blocks"] = stored
            words, h["objects_list"] = map_words(rom, h, blocks)
            width, height, img, pal = render(rom, h, words)
            h["enemy_slots"] = enemies(rom, h)[0]
            h["enemies"] = draw_enemies(rom, h, width, height, img, pal, enemy_cache)
        except (ValueError, IndexError, struct.error) as e:
            failed += 1
            print(f"level {level:02x}: {e}")
            continue
        write_png(os.path.join(a.out, f"level_{level:02x}.png"), width, height, img, 1, pal)
        write_png(os.path.join(a.out, f"level_{level:02x}_collision.png"), h["width"], h["height"],
                  [(w >> 12) & 7 for w in words], 4, [c + (255,) for c in CLASS_COLOURS])
        print(f"level {level:02x}: {h['width']}x{h['height']} blocks, type {h['kind']}, theme {h['theme']}, "
              f"map bytes {stored}, objects {len(h['objects_list'])}, enemies {len(h['enemies'])}")
    with open(os.path.join(a.out, "levels.json"), "w", encoding="utf-8") as f:
        json.dump(headers, f, indent=1)
    print(f"headers: {len(headers)}, render failures: {failed}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
