#!/usr/bin/env python3
"""Special blocks and enemies of a level (formats: docs/public/RESEARCH.md, "Level objects and enemies")."""
import struct

from extract_sprites import decode_tile, md_color, pieces_for
from md_lz import decompress
from md_objects import decode

FRAME_TABLE = 0xA09FE
ENEMY_TYPES = 0x36EC2  # 8 bytes per type: palette entry id, graphics entry id, behaviour code address
ENEMY_TYPE_COUNT = 37
WIDE_PALETTE_TYPES = (3, 15, 18, 31, 32, 34, 35, 36)  # 15 colours instead of 7 (0x36D68..0x36D96; type 3: 0x36D7A)

# Map word written by each simple block type (handler 0x122B8 and friends)
PLAIN_BLOCKS = {0: 0xE001, 2: 0xE203, 5: 0xE50B, 7: 0xE710, 9: 0xE919}
SHAPE_CLASSES_AT = 0x1274E  # 4 collision classes used by type 16


def u16(rom, a):
    return struct.unpack_from(">H", rom, a)[0]


def u32(rom, a):
    return struct.unpack_from(">I", rom, a)[0]


def apply_blocks(rom, h, layout, words, revealed=None, contents=None):
    """Writes the level's special blocks into `words` (one map word per cell). Returns the decoded object list.
    A group with its flag bit set is hidden: class 2, graphics of the underlying layout block; `revealed`, if given,
    receives {cell index: word it turns into}. `contents`, if given, receives {cell index: content word} for prize boxes."""
    objects, _ = decode(rom, h["objects"])
    width, height = h["width"], h["height"]

    def put(x, y, word, hidden=False):
        if 0 <= x < width and 0 <= y < height:
            at = y * width + x
            words[at] = 0x2000 | layout[at] if hidden else word
            if revealed is not None:
                revealed.pop(at, None)
                if hidden:
                    revealed[at] = word

    for o in objects:
        kind, x, y, f, hidden = o["type"], o["x"], o["y"], o["fields"], bool(o["flag"])
        if kind in PLAIN_BLOCKS or kind in (1, 6, 10, 12, 16):
            count, vertical = f[0], f[1]
            for i in range(count):
                cx, cy = (x, y + i) if vertical else (x + i, y)
                if cx >= width or cy >= height:
                    continue
                under = layout[cy * width + cx]
                if kind in PLAIN_BLOCKS:
                    put(cx, cy, PLAIN_BLOCKS[kind], hidden)
                elif kind == 1:
                    put(cx, cy, 0xE101 if f[2 + i] & 0x8000 else 0xE102, hidden)
                    if contents is not None:
                        contents[cy * width + cx] = f[2 + i]
                elif kind == 6:
                    put(cx, cy, 0xE60E if under else 0xE60C, hidden)
                elif kind in (10, 12):
                    put(cx, cy, (0xEA1C if kind == 10 else 0xEC2D) + f[2 + i], hidden)
                else:  # 16: collision shape override
                    shape = rom[SHAPE_CLASSES_AT + (f[2 + i] & 3)]
                    if shape in (4, 5):  # a slope puts the blocks beyond its foot and under it in front (0x12752)
                        for nx, ny in ((cx + (1 if shape == 4 else -1), cy), (cx, cy + 1)):
                            if 0 <= nx < width and 0 <= ny < height and not words[ny * width + nx] & 0x8000:
                                words[ny * width + nx] |= 0x100
                    put(cx, cy, ((shape << 4 | 1) << 8) | under)
        elif kind == 3:  # fields: count, vertical, ?, mode, ?, ?; cells are written only when mode is 0
            if f[3] == 0:
                for i in range(f[0]):
                    put(x, y + i, 0xE304) if f[1] else put(x + i, y, 0xE304)
        elif kind == 4:
            put(x, y, 0xE407, hidden)
            put(x + 1, y, 0xE408, hidden)
        elif kind == 8:  # 2x2 blocks
            for i in range(f[0]):
                bx, by = (x, y + 2 * i) if f[1] else (x + 2 * i, y)
                for q in range(4):
                    put(bx + (q & 1), by + (q >> 1), 0xB811 + q)
        elif kind == 11:
            put(x, y, 0xEB2C, hidden)
    return objects


def enemies(rom, h):
    """Returns (the 3 graphics slots as (type, colour variant) or None, list of spawns). Spawn x, y are pixels."""
    p = u32(rom, h["header"] + 24)
    slots = [u16(rom, p + 8 + 2 * k) for k in range(3)]  # p + 6 is the left bound of the list
    slots = [None if s == 0xFFFF else (s & 0x0FFF, min(s >> 14, 2)) for s in slots]
    table = u32(rom, p)
    count = u16(rom, table)
    spawns = []
    if count != 0xFFFF:
        for i in range(count & 0xFF):
            a = table + 2 + 8 * i
            if rom[a] >= ENEMY_TYPE_COUNT or not enemy_type(rom, rom[a])[2]:
                continue  # empty record
            x, y = struct.unpack_from(">hh", rom, a + 4)
            if rom[a] == 0 and x == 0 and y == 0:
                continue  # an all-zero record is padding, not a type 0 enemy
            spawns.append(dict(type=rom[a], byte1=rom[a + 1], word=u16(rom, a + 2), x=x, y=y))
    return slots, spawns


def enemy_type(rom, kind):
    a = ENEMY_TYPES + 8 * kind
    return u16(rom, a), u16(rom, a + 2), u32(rom, a + 4)


def behaviour_frames(rom, kind):
    """Frame ids referenced by the behaviour code of a type (heuristic scan up to the next behaviour)."""
    code = enemy_type(rom, kind)[2]
    starts = sorted({enemy_type(rom, k)[2] for k in range(ENEMY_TYPE_COUNT)} - {0})
    end = min(next((s for s in starts if s > code), code + 0x1000), code + 0x1000)
    ids = []
    for a in range(code, end, 2):
        op = u16(rom, a)
        if op == 0x2E3C:  # move.l #stream,d7
            s = u32(rom, a + 2)
            while 0x1000 < s < len(rom) - 4 and rom[s] == 1:
                ids.append(u16(rom, s + 2))
                s += 4
        elif op == 0x377C and u16(rom, a + 4) == 0x22:  # move.w #id,(0x22,a3)
            ids.append(u16(rom, a + 2))
    return list(dict.fromkeys(i for i in ids if i < 0x1274 and i % 4 == 0))


def variant_of(rom, slots, kind):
    """Colour variant of a spawned type: that of the slot which loaded its graphics (several types share them)."""
    graphics = enemy_type(rom, kind)[1]
    return next((v for k, v in filter(None, slots) if k < ENEMY_TYPE_COUNT and enemy_type(rom, k)[1] == graphics), 0)


def enemy_graphics(rom, kind, variant=0):
    """(tile data, palette of 16 RGBA entries: the enemy colours from index 1, the rest grayscale)."""
    palette_id, graphics_id, _ = enemy_type(rom, kind)
    tiles, _ = decompress(rom, u32(rom, FRAME_TABLE + graphics_id))
    at = u32(rom, FRAME_TABLE + palette_id + 4 * variant)
    count = 15 if kind in WIDE_PALETTE_TYPES else 7
    pal = [(0, 0, 0, 0)] + [md_color(u16(rom, at + 2 * k)) + (255,) for k in range(count)]
    pal += [(k * 16, k * 16, k * 16, 255) for k in range(count + 1, 16)]
    if count == 7:
        pal[8] = (0, 0, 0, 255)  # the loader clears colour 8 of the line (0x36DC2, 0x36DDA, 0x36DF2)
    return tiles, pal


def static_frame(rom, tiles, frame_id):
    """Draws a static frame record from a tile block: dict(w, h, height, x_off, y_off, img) or None."""
    p = u32(rom, FRAME_TABLE + frame_id)
    if not 0 < p < len(rom) - 8:
        return None
    tile, width, height = u16(rom, p), u16(rom, p + 4), u16(rom, p + 6)
    if not (0 < width <= 128 and 0 < height <= 128):
        return None
    pw, ph = (width + 7) & ~7, (height + 7) & ~7
    img = [0] * (pw * ph)
    for x0, y0, cols, rows in pieces_for(width, height):
        for c in range(cols):
            for r in range(rows):
                if (tile + 1) * 32 > len(tiles):
                    return None
                px = decode_tile(tiles, tile * 32)
                tile += 1
                for y in range(8):
                    for x in range(8):
                        img[(y0 + r * 8 + y) * pw + x0 + c * 8 + x] = px[y * 8 + x]
    x_off, y_off = struct.unpack_from(">bb", rom, p + 2)
    return dict(w=pw, h=ph, height=height, x_off=x_off, y_off=y_off, img=img)
