#!/usr/bin/env python3
"""Convert the levels of the user's own ROM into the engine's format (docs/FORMAT.md).

Output is ROM-derived: it goes under assets_generated/ (git-ignored), never commit it.

Usage: python -I tools/convert_levels.py <rom> [--out assets_generated/wsl] [--level N ...]
"""
import argparse
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from extract_levels import (LEVEL_COUNT, block_map, load_vram, map_words, palettes, parse_header,  # noqa: E402
                            u16, u32)
from extract_sprites import load_streamed_frames, set_palette  # noqa: E402
from md_entities import enemies, enemy_graphics, static_frame, variant_of  # noqa: E402

# Original collision class -> engine shape. Classes 1 and 3 are not understood and become empty; 7 is
# treated as solid, 2 as hidden.
SHAPES = {0: 0, 1: 0, 2: 4, 3: 0, 4: 2, 5: 3, 6: 1, 7: 1}


def physics(rom):
    """Movement values of the player without a helmet, read from the user's ROM (docs/RESEARCH.md)."""
    walk_max, walk_accel, walk_decel, turn_right, run_max, run_accel, turn = (u32(rom, 0x9C0A + 4 * i) for i in range(7))
    air_accel = u16(rom, 0xA4B2)
    air_max = u32(rom, 0xA4C6)
    air_friction, overspeed = u32(rom, 0xB104), u32(rom, 0xB0DC)  # immediate operands
    gravity, gravity_held, max_fall = u32(rom, 0xB1E2), u32(rom, 0xB1EA), u32(rom, 0xB1F0)
    jump_unit = u16(rom, 0xA49E) * 16
    half_width = rom[0xB408]
    height = 32  # two blocks: the head probe of the vertical movement
    crawl = u32(rom, 0x84FA)  # pointer to the normal-surface crawling table
    crawl_max, crawl_accel, crawl_over, crawl_friction, crawl_turn = (u32(rom, crawl + 4 * i) for i in range(5))
    crouch_half_width, crouch_height = 14, 16  # immediates at 0x8228 and in the head probe
    return struct.pack("<24I", walk_max, walk_accel, walk_decel, turn_right, turn, run_max, run_accel, air_accel,
                       air_max, air_friction, overspeed, gravity, gravity_held, max_fall, jump_unit, half_width,
                       height, crouch_half_width, crouch_height, crawl_max, crawl_accel, crawl_over, crawl_friction,
                       crawl_turn)


def player_sprites(rom):
    """The helmet-less player's sprites as a .wss file. Frame ids come from the animation code (docs/RESEARCH.md)."""
    def cycle(at, count):
        return [u16(rom, at + 2 * i) for i in range(count)]

    actions = [  # order of ws::Action
        cycle(0x79B2, 1),             # idle
        cycle(u32(rom, 0x9618), 6),   # walk
        cycle(0x959E, 1),             # skid (immediate operand)
        cycle(0xB3B8, 1),             # rising
        cycle(0xB3BC, 1),             # falling
        cycle(u32(rom, 0x84A2), 3),   # crouch / crawl
    ]
    ptrs, frames, _, _ = load_streamed_frames(rom)
    by_record = {ptrs[fid // 4]: f for fid, f in frames.items()}
    ids = sorted({fid for a in actions for fid in a})
    pal = set_palette(rom, ptrs, ids[0])
    data = b"WSLS" + struct.pack("<HH", 1, 0)
    data += bytes(c for colour in pal[:16] for c in colour[:3])
    data += struct.pack("<H", len(ids))
    for fid in ids:
        f = by_record[ptrs[fid // 4]]
        data += struct.pack("<hhHH", -f["x_off"], f["y_off"] - f["height"], f["w"], f["h"]) + bytes(f["img"])
    for a in actions:
        data += struct.pack(f"<{len(a) + 1}H", len(a), *[ids.index(fid) for fid in a])
    return data


def animation(rom, at):
    """An animation stream (docs/RESEARCH.md) as one frame id per tick, up to its end or loop."""
    ticks = []
    while rom[at] == 1 and len(ticks) < 1024:
        ticks += [u16(rom, at + 2)] * rom[at + 1]
        at += 4
    return ticks


# Enemy types with behaviour in the engine: the walker (13). Values are read from its code (docs/RESEARCH.md).
WALKER = 13


def walker_animations(rom):
    walk, fast = (animation(rom, u32(rom, at)) for at in (0x3CE4A, 0x3CE36))
    die = animation(rom, u32(rom, 0x3CEFE))
    breathe = animation(rom, 0x3CCC2)[:1]  # held until the flame is over
    flame = animation(rom, 0x3CCC8)
    return [walk, fast, die, breathe, flame]


def frame_box(rom, frame_id):
    """First contact box of a sprite frame: (x, y, width, height) from the actor position."""
    dx, w, dy, h = struct.unpack_from(">4h", rom, 0x30BF4 + struct.unpack_from(">h", rom, 0x30BF4 + frame_id // 4 * 2)[0])
    return dx, dy, w, h


def enemy_kinds(rom, variant):
    """The ENMY payload of a level whose walkers use this colour variant."""
    walk, _, die, _, flame = walker_animations(rom)
    slow = u32(rom, 0x3CDFE)
    turns = u32(rom, 0x3CE1A)
    entry = struct.pack("<BBiiHHhhhhHHHH", WALKER, variant, slow, u32(rom, 0x3CDEE) + slow,
                        u16(rom, 0x3CE14), u16(rom, 0x3CE0E), *frame_box(rom, walk[0]),
                        turns & 0xFFFF, turns >> 16, len(animation(rom, 0x3CCE6)), len(die))
    # attack: first after 300 frames, then every 500; the flame appears 28 pixels ahead
    entry += struct.pack("<HHHhhhhh", u16(rom, 0x3CE62), u16(rom, 0x3CF70), len(flame), 0x1C,
                         *frame_box(rom, flame[0]))
    # player hits without helmet, invulnerability (11 blinks of 6 frames), bounce after a stomp
    return struct.pack("<HHIH", rom[0xBDB6], 66, (1 << 32) - u32(rom, 0xB6CC), 1) + entry


def walker_sprites(rom, variant):
    tiles, pal = enemy_graphics(rom, WALKER, variant)
    actions = walker_animations(rom)
    ids = sorted({fid for a in actions for fid in a})
    data = b"WSLS" + struct.pack("<HH", 1, 0)
    data += bytes(c for colour in pal for c in colour[:3])
    data += struct.pack("<H", len(ids))
    for fid in ids:
        f = static_frame(rom, tiles, fid)
        data += struct.pack("<hhHH", -f["x_off"], f["y_off"] - f["height"], f["w"], f["h"]) + bytes(f["img"])
    for a in actions:
        data += struct.pack(f"<{len(a) + 1}H", len(a), *[ids.index(fid) for fid in a])
    return data


def chunk(name, payload):
    return name + struct.pack("<I", len(payload)) + payload


def behaviour(word):
    """What a map word does when hit: 0 nothing, 1 breakable, 2 prize, 3 rubber (docs/RESEARCH.md)."""
    if word & 0x8000 and (word >> 12) & 7 == 6:
        return {0: 1, 1: 2, 6: 3}.get((word >> 8) & 15, 0)
    return 0


def level_order(rom):
    """Header ids in playing order: a file number is a position in this list."""
    at, order = u32(rom, 0x4033E), []
    while rom[at] != 0xFF:
        order.append(rom[at])
        at += 1
    return order


def exits(rom, objects, width, height):
    """The exit blocks (object type 4, two cells each) as EXIT records."""
    order, out = level_order(rom), []
    for o in objects:
        if o["type"] != 4:
            continue
        where, column = o["fields"]
        target, row = where >> 8, where & 0xFF
        if target not in order:
            continue
        for x in (o["x"], o["x"] + 1):
            if 0 <= x < width and 0 <= o["y"] < height:
                out.append(struct.pack("<IHhh", o["y"] * width + x, order.index(target), column * 16, row * 16))
    return out


def convert(rom, level):
    """Returns (file bytes, number of cells whose collision class is not understood)."""
    h = parse_header(rom, level)
    blocks, _ = block_map(rom, h)
    revealed = {}
    words, objects = map_words(rom, h, blocks, revealed)
    attributes = u32(rom, u32(rom, 0x7B030) + 4 * h["kind"])
    vram = load_vram(rom, h)
    table = u32(rom, u32(rom, 0x7B020) + 4 * h["kind"])
    special = u32(rom, 0x7B024)

    tiles = [bytes(64)]  # tile 0 is fully transparent
    tile_ids = {tiles[0]: 0}
    out_blocks, block_ids = [], {}

    def cell(word):
        at = (word & 0x7FF) * 32
        pixels = bytes(v for b in vram[at:at + 32] for v in (b >> 4, b & 15))
        if pixels not in tile_ids:
            tile_ids[pixels] = len(tiles)
            tiles.append(pixels)
        return (word & 0xF800) | tile_ids[pixels]

    def block_of(w):
        # bit 15 selects the special table; otherwise bit 8 puts the normal tiles in front
        source = special if w & 0x8000 else table
        front = 0x8000 if not w & 0x8000 and w & 0x100 else 0
        cells = tuple(cell(u16(rom, source + 8 * (w & 0xFF) + 2 * q) | front) for q in range(4))
        if cells not in block_ids:
            block_ids[cells] = len(out_blocks)
            out_blocks.append(cells)
        return block_ids[cells]

    level_map = [block_of(w) for w in words]
    used_block = block_of(0xE001)  # a spent prize becomes a breakable rock
    triggers = []
    for at, w in enumerate(words):
        real = revealed.get(at, w)
        kind = behaviour(real)
        if not kind and at not in revealed:
            continue
        under = (rom[attributes + blocks[at]] & 0x0F) << 12 | blocks[at]
        triggers.append(struct.pack("<IBBHHBB", at, kind, 0, block_of(real), block_of(under),
                                    SHAPES[(under >> 12) & 7], 0))
    if len(tiles) > 2048:
        raise ValueError(f"{len(tiles)} tiles do not fit the format")

    colours = palettes(rom, h)
    slots, spawns = enemies(rom, h)
    n = len(words)
    start = [v - 0x10000 if v > 0x7FFF else v for v in h["start"] + h["flag"]]
    data = b"WSLV" + struct.pack("<HH", 1, 0)
    data += chunk(b"INFO", struct.pack("<HHhhhh", h["width"], h["height"], *start))
    data += chunk(b"PALT", bytes(c for colour in colours[:64] for c in colour[:3]))
    data += chunk(b"TILE", struct.pack("<H", len(tiles)) + b"".join(tiles))
    data += chunk(b"BLCK", struct.pack("<H", len(out_blocks)) + b"".join(struct.pack("<4H", *b) for b in out_blocks))
    data += chunk(b"MAPB", struct.pack(f"<{n}H", *level_map))
    data += chunk(b"COLL", bytes(SHAPES[(w >> 12) & 7] for w in words))
    data += chunk(b"SPWN", struct.pack("<H", len(spawns))
                  + b"".join(struct.pack("<BBhh", s["type"], s["word"] & 0xFF if s["type"] == WALKER else 0, s["x"], s["y"])
                             for s in spawns))
    if any(s["type"] == WALKER for s in spawns):
        data += chunk(b"ENMY", enemy_kinds(rom, variant_of(rom, slots, WALKER)))
    data += chunk(b"PHYS", physics(rom))
    data += chunk(b"TRIG", struct.pack("<HH", used_block, len(triggers)) + b"".join(triggers))
    # Some levels have no flag (its position is outside the map): they are left through teleporters.
    gx, gy = start[2], start[3]
    out = exits(rom, objects, h["width"], h["height"])
    data += chunk(b"EXIT", struct.pack("<H", len(out)) + b"".join(out))
    if level + 1 < LEVEL_COUNT and 0 <= gx < h["width"] * 16 and 0 <= gy < h["height"] * 16:
        data += chunk(b"NEXT", struct.pack("<H", level + 1))
    return data, sum((w >> 12) & 7 in (1, 3) for w in words)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("rom")
    ap.add_argument("--out", default="assets_generated/wsl")
    ap.add_argument("--level", type=lambda s: int(s, 0), action="append", help="convert only these (repeatable)")
    a = ap.parse_args()
    with open(a.rom, "rb") as f:
        rom = f.read()
    os.makedirs(a.out, exist_ok=True)
    with open(os.path.join(a.out, "player.wss"), "wb") as f:
        f.write(player_sprites(rom))
    for variant in range(3):
        with open(os.path.join(a.out, f"enemy_{WALKER:02x}_{variant:x}.wss"), "wb") as f:
            f.write(walker_sprites(rom, variant))

    done, failed, unknown = 0, 0, 0
    for level in a.level or range(LEVEL_COUNT):
        try:
            data, odd = convert(rom, level)
        except (ValueError, IndexError, struct.error) as e:
            failed += 1
            print(f"level {level:02x}: {e}")
            continue
        with open(os.path.join(a.out, f"level_{level:02x}.wsl"), "wb") as f:
            f.write(data)
        done += 1
        unknown += odd
    print(f"converted: {done}, failed: {failed}, cells with a collision class not understood: {unknown}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
