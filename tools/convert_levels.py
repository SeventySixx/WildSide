#!/usr/bin/env python3
"""Convert the levels of the user's own ROM into the engine's format (docs/public/FORMAT.md).

Output is ROM-derived: it goes under assets_generated/ (git-ignored), never commit it.

Usage: python -I tools/convert_levels.py <rom> [--out assets_generated/wsl] [--level N ...]
"""
import argparse
import hashlib
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from extract_levels import (LEVEL_COUNT, block_map, load_vram, map_words, palettes, parse_header,  # noqa: E402
                            u16, u32)
from extract_sprites import load_streamed_frames, pieces_for, set_palette, md_color, SET_PALETTE_IDS  # noqa: E402
from md_enigma import decompress as enigma  # noqa: E402
from md_lz import decompress  # noqa: E402
from md_entities import enemies, enemy_graphics, static_frame, variant_of  # noqa: E402
from md_intro import FIGURE_TILES, VARIANTS, Screen, intros  # noqa: E402
from md_ending import ending
from md_select import select_screen  # noqa: E402
from md_options import demos, options_screen  # noqa: E402

# The dump of the USA / Europe cartridge (a checksum only, nothing of its contents).
ROM_SHA256 = "bc08b0188fb715ae469806843a8418d4937d2098b66d04227668865b3d4d5baa"

# Original collision class -> engine shape. Classes 1 and 3 are not understood and become empty; 7 is
# solid (and hurting, see the HURT chunk), 2 as hidden.
SHAPES = {0: 0, 1: 0, 2: 4, 3: 0, 4: 2, 5: 3, 6: 1, 7: 1}


def physics(rom):
    """Movement values of the player without a helmet, read from the user's ROM (docs/public/RESEARCH.md)."""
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


def surfaces(rom):
    """Ground movement on normal ground, ice and rubber: the tables of 0x9AE0 (each surface: others, helmet 9,
    helmet 5) and the crawl tables behind the pointers at 0x84FA."""
    values = [u32(rom, base + 0x1C * group + 4 * i) for base in (0x9C0A, 0x9CCE, 0x9C7A) for group in range(3)
              for i in range(7)]
    values += [u32(rom, u32(rom, 0x84FA + 4 * surface) + 4 * i) for surface in range(3) for i in range(5)]
    return struct.pack("<%dI" % len(values), *values)


def slopes(rom):
    """Walking on slopes (0x9D22): the tables at 0x9EB0, others and then helmet 9."""
    return struct.pack("<26i", *struct.unpack_from(">26i", rom, 0x9EB0))


def helmet_physics(rom):
    """Per helmet 0..9: jump unit (table 0xA49E), acceleration (0xA4B2) and top speed (0xA4C6) in the air, and the
    body's half width (0xB408)."""
    return b"".join(struct.pack("<4I", u16(rom, 0xA49E + 2 * h) * 16, u16(rom, 0xA4B2 + 2 * h), u32(rom, 0xA4C6 + 4 * h),
                                rom[0xB408 + 2 * h])
                    for h in range(10))


# Animations of the helmet powers, in the order of ws::PowerAction (docs/public/RESEARCH.md, "Helmet powers"): each is a stream
# address giving one frame id per simulation frame. Helmets without an entry use their idle frame for every slot.
POWER_ANIMATIONS = {
    8: {0: 0x8B4E, 1: 0x8B86, 8: 0x8B60},  # pose of the thrown bolt, the bolt, the pose of a bolt thrown in the air
    3: {2: 0x8B3C, 8: [0x2D8, 0x2DC, 0x2E0, 0x2E4]},  # pose of the strike, the sword pointing down (0xB37C)
    # pose of the sweep, the sweep; the gunner the tank carries (second object, 0x975C): his duck, his seat and the
    # flag waving in the air (0x9826); the tank itself (0x94E6)
    5: {3: 0x8BD8, 4: 0x8BA2, 2: [0x434, 0x42C, 0x438], 6: [0x448, 0x44C, 0x450, 0x454, 0x458, 0x45C],
        8: [0x474, 0x478, 0x47C, 0x480, 0x474, 0x478]},
    4: {5: 0x8B36},             # pose of the wave (a single frame held)
    6: {8: [0x4B8, 0x4B4, 0x4B0]},  # on a wall (table at 0xA420)
    9: {8: 0x8B6A},  # the flutter
    7: {8: [0x214, 0x218, 0x21C, 0x220, 0x224, 0x228]},  # the charging run (table 0x9688)
    1: {},  # the board has no power; board_actions() fills the slots its pictures use
    2: {7: [0x398, 0x398, 0x39C, 0x39C, 0x3A0, 0x3A0]},  # the spin: 3 frames, 2 ticks each (code at 0xB2A4)
}
POWER_ACTIONS = 9
HELMETS = tuple(sorted(POWER_ANIMATIONS))


def change_scripts(rom):
    """The helmet-change animations (0x7C1C): per helmet a script of (frames, handler, player frame) steps at 0x7EE2.
    Returns the helmet-less frames used, {helmet: its frames used} and {helmet: [(flags, frame number) per simulation
    frame]}, where flags 1 = a frame (and colours) of the helmet, 2 = the helmet floats above the head."""
    plain, own, steps = [], {}, {}
    for helmet in HELMETS:
        at = 0x7EE2 + u16(rom, 0x7EE2 + 2 * helmet)
        frames, out = [], []
        while u16(rom, at) != 0xFFFF:
            ticks, handler, frame = rom[at], rom[at + 1], u16(rom, at + 2)
            at += 4
            if handler == 8:  # the helmet's standing frame
                handler, frame = 4, u16(rom, 0x79B2 + 2 * helmet)
            ids = frames if handler == 4 else plain
            if frame not in ids:
                ids.append(frame)
            flags = {0: 0, 4: 1, 12: 2}[handler]
            out += [(flags, ids.index(frame))] * ticks
        own[helmet], steps[helmet] = frames, out
    return plain, own, steps


def change_chunk(rom):
    steps = change_scripts(rom)[2]
    return b"".join(struct.pack("<H", len(steps.get(h, ()))) + bytes(v for step in steps.get(h, ()) for v in step)
                    for h in range(10))


def board_actions(rom):
    """Helmet 1's pictures (0x98F2), in power slots it has no use for: 6 the flame behind the board, 7 the board
    turning over, 8 the rider, one frame per simulation frame (the pairs (picture, ticks) at 0x96AC)."""
    ride = [u16(rom, 0x99FE + 2 * rom[at]) for at in range(0x96AC, 0x96D0, 2) for _ in range(rom[at + 1])]
    turning = [u16(rom, 0x993A + 2 * i) for i in range(4)]
    return {6: [0x12C, 0x130, 0x134], 7: turning, 8: ride}


def player_sprites(rom, helmet=0):
    """The player's sprites as a .wss file. Frame ids come from the animation code (docs/public/RESEARCH.md): per helmet
    tables at 0x79B2 (idle), 0x9618 (walk), 0xB3B8 (air) and 0x84A2 (crawl). A helmet file also holds the power animations."""
    def cycle(at, count):
        return [u16(rom, at + 2 * i) for i in range(count)]

    idle = cycle(0x79B2 + 2 * helmet, 1)
    walk_at, crawl_at = u32(rom, 0x9618 + 4 * helmet), u32(rom, 0x84A2 + 4 * helmet)
    actions = [  # order of ws::Action
        idle,
        cycle(walk_at, 6) if walk_at else idle,
        cycle(0x959E, 1) if helmet == 0 else idle,  # skid (immediate operand); other helmets: unknown, idle is used
        cycle(0xB3B8 + 8 * helmet, 1),      # rising
        cycle(0xB3B8 + 8 * helmet + 4, 1),  # falling
        cycle(crawl_at, 3) if crawl_at else idle,
    ]
    if helmet:
        powers = board_actions(rom) if helmet == 1 else POWER_ANIMATIONS[helmet]
        actions += [(powers[i] if isinstance(powers.get(i), list) else animation(rom, powers[i])) if i in powers else idle
                    for i in range(POWER_ACTIONS)]
    plain, own, _ = change_scripts(rom)
    actions.append(own[helmet] if helmet else plain)  # the frames of the helmet-change animation
    if not helmet:
        actions.append([0x54])  # struck down (0xB806)
        actions.append(animation(rom, 0x8BB4))  # hauling onto a ledge (0xAC16)
    actions += slope_actions(rom, helmet, idle)  # the last two of every player file
    ptrs, _, _, _ = load_streamed_frames(rom)
    pal = set_palette(rom, ptrs, idle[0])
    for a in actions:
        for fid in a:
            if set_palette(rom, ptrs, fid) != pal:
                raise ValueError(f"helmet {helmet}: frame {fid:#x} has another palette than its idle frame")
    return sprite_file(rom, actions)


def slope_actions(rom, helmet, idle):
    """Walking up a slope and coming down it (0xA13A): per helmet six frames at the address in the table at 0xA190, and
    six more after them. Helmets 3, 4 and 8 get no footing there and only ever come down (their first six are another
    helmet's); the board and the tank do not walk on slopes."""
    if helmet in (1, 5):
        return [idle, idle]
    at = u32(rom, 0xA190 + 4 * helmet)
    down = [u16(rom, at + 12 + 2 * i) for i in range(6)]
    up = down if helmet in (3, 4, 8) else [u16(rom, at + 2 * i) for i in range(6)]
    return [up, down]


def player_palette(rom, ptrs, frame_id):
    """The player's colour line for the set a frame belongs to: twelve words at the set's entry of the frame table
    itself (the set eight entries on, which set_palette reads, is not the one the player is drawn with: compared with
    the running game's colours for every helmet). The last three entries are black there."""
    base = ptrs[max([i for i in SET_PALETTE_IDS if i <= frame_id] or [SET_PALETTE_IDS[0]]) // 4]
    return [(0, 0, 0)] + [md_color(u16(rom, base + 2 * k)) for k in range(12)] + [(0, 0, 0)] * 3


def sprite_file(rom, actions):
    """A .wss file (docs/public/FORMAT.md) from lists of frame ids, one list per action."""
    ptrs, frames, _, _ = load_streamed_frames(rom)
    by_record = {ptrs[fid // 4]: f for fid, f in frames.items()}
    ids = sorted({fid for a in actions for fid in a})
    data = b"WSLS" + struct.pack("<HH", 1, 0)
    data += bytes(c for colour in player_palette(rom, ptrs, ids[0]) for c in colour)
    data += struct.pack("<H", len(ids))
    for fid in ids:
        f = by_record[ptrs[fid // 4]]
        data += struct.pack("<hhHH", -f["x_off"], f["y_off"] - f["height"], f["w"], f["h"]) + bytes(f["img"])
    for a in actions:
        data += struct.pack(f"<{len(a) + 1}H", len(a), *[ids.index(fid) for fid in a])
    return data


def animation(rom, at):
    """An animation stream (docs/public/RESEARCH.md) as one frame id per tick, up to its end or loop."""
    ticks = []
    while rom[at] == 1 and len(ticks) < 1024:
        ticks += [u16(rom, at + 2)] * rom[at + 1]
        at += 4
    return ticks


# Enemy types with behaviour in the engine: the dragon (13) and the two-piece walkers (10 bites, 11 spits).
# Values are read from their code (docs/public/RESEARCH.md).
DRAGON, BITER, SPITTER, HOPPER, FLYER, THROWER, NEST, TURRET, BALL, CHARGER, POUNCER, SPIKE = 13, 10, 11, 28, 14, 3, 22, 5, 6, 4, 23, 25
STALWART = 16  # a charger that follows the player and waits at walls
LEAPER = 8  # a charger that also leaps
PURSUER = 19  # walks after the player and rears up to strike
DRILLER = 26  # a small walker with a drill on each side
SHY = 9  # walks up behind the player's back
SPLITTER = 20  # a pair that comes apart at the first blow
HURLER = 18  # a big walker that throws a homing orb
ARCHER = 7  # a fixed archer with turning arrows
GUARD = 17  # a walker with a shield that leaps forward
DROPPER = 27  # a stone head that appears over the player and falls
BOUNDER = 29  # an armoured hopper
HEADS, ORB_HEADS = 35, 36  # the bosses of three flying heads
PILLAR_HEADS = 34  # the same heads, one above the other on a column
PILLAR = 30  # not a type of the original (its table row is empty): the column, drawn with the art of type 34
FACE = 32  # the last boss
BOSS_PARTS = 33  # not a spawn: the art of their eyes and of the orbs of type 36
# movement scripts of the three heads, and where they start from the spawn record
HEAD_BOSSES = {
    PILLAR_HEADS: ((0x39872, 0x39872, 0x39872), ((0, 0), (0, 72), (0, 144))),
    HEADS: ((0x398F0, 0x39988, 0x39A1A), ((0, 0), (-200, 0), (-450, 0))),
    ORB_HEADS: ((0x39AB2, 0x39C2E, 0x39D80), ((0, 0), (-100, -150), (0, -300))),
}
PILLAR_PIECES = ((0x38494, -90), (0x38512, -50), (0x38590, -18), (0x3860E, 14), (0x3868C, 46), (0x3870A, 78),
                 (0x38788, 110), (0x38806, 142), (0x38884, 174))
BAT, AIRSHIP, DRIFTER, STALKER, GEM = 12, 15, 24, 0, 1
ENEMIES = (FACE, PILLAR, PILLAR_HEADS, HEADS, ORB_HEADS, GUARD, DROPPER, BOUNDER, ARCHER, HURLER, SPLITTER, SHY, DRILLER, PURSUER, LEAPER, STALWART, STALKER, GEM, BITER, SPITTER, DRAGON, HOPPER, FLYER, THROWER, NEST, TURRET, BALL, CHARGER, POUNCER, SPIKE, BAT,
           AIRSHIP, DRIFTER)
PARAMS = 32  # style specific values per ENMY entry
# The sounds of each type, the calls of 0xE1328 in its code (ws::EnemyCue).
CUE_ORDER = ("attack", "shot", "hurt", "die", "out", "in", "step", "special")
CUES = {TURRET: {"out": 0x54, "in": 0x53, "die": 0x5E, "shot": 0x5E}, SPIKE: {"die": 0x5D, "step": 0x5D}, NEST: {"attack": 0x58},
        ARCHER: {"shot": 0x59}, AIRSHIP: {"attack": 0x3A, "special": 0x19},
        THROWER: {"shot": 0x3A, "step": 0x5F}, HOPPER: {"out": 0x3F, "die": 0x3F}, 
        GUARD: {"special": 0x52},
        DROPPER: {"out": 0x60, "in": 0x25, "die": 0x11}, BOUNDER: {"hurt": 0x5C, "die": 0x26}, 
        SPITTER: {"shot": 0x41}, DRAGON: {"attack": 0x46}, FACE: {"shot": 0x60, "die": 0x48},
        **{k: {"shot": 0x60, "hurt": 0x5C, "die": 0x48} for k in (HEADS, ORB_HEADS, PILLAR_HEADS)}}
PATH_WORDS = 192  # and style specific tables


def params(*values):
    return struct.pack(f"<{PARAMS}i", *values, *[0] * (PARAMS - len(values)))


def animations(rom, kind):
    """One frame list per ws::EnemyAction."""
    if kind == STALKER:  # walk, walk fast, die, ..., effect = the flame it leaves, hurt
        walk, quick, die, hurt, flame = (animation(rom, at) for at in (0x3A31A, 0x3A334, 0x3A378, 0x3A34E, 0x3A622))
        return [walk, quick, die, walk, flame, walk, walk, hurt]
    if kind == GEM:  # walk, walk fast, die, ..., hurt
        walk, die, hurt = animation(rom, 0x3ACA8), animation(rom, 0x3ACC4), animation(rom, 0x3ACBE)
        return [walk, walk, die, walk, walk, walk, walk, hurt]
    if kind == AIRSHIP:  # walk = covered, walk fast = rider showing, head = rider, effect = bomb
        cover, open_, die, rider = (animation(rom, at) for at in (0x34C7E, 0x34C92, 0x34CA0, 0x34D02))
        return [cover, open_, die, [0xDA4], [0xDA4], rider, cover, cover]
    if kind == DRIFTER:
        body, die = animation(rom, 0x35B10), animation(rom, 0x35B1E)
        return [body, body, die, body, body, body, body, body]
    if kind == BAT:  # walk = flying, walk fast = after a bounce, attack = swoop poses, effect = egg
        fly, quick = (animation(rom, at) for at in (0x34600, 0x34652))
        die = [0x594] * 8  # not drawn: these go in the common puff (kPuffDeath)
        swoop = [u16(rom, 0x345F6 + 2 * i) for i in range(5)]
        egg = [0x57C] * 7 + [0x580] * 60
        return [fly, quick, die, swoop, egg, fly, fly, fly]
    if kind == SPIKE:  # walk = nine directions of flight, two pictures each, die = puff, attack = embers,
        # effect = sparks left on slopes
        spin = [u16(rom, 0x33026 + 2 * i) for i in range(18) for _ in range(5)]
        puff, ember = [0x7A8] * 8, animation(rom, 0x330A8)  # the puff is not drawn (kPuffDeath)
        return [spin, spin, puff, ember, animation(rom, 0x330C2), spin, spin, spin]
    if kind == POUNCER:  # walk, walk, die, leap, effect, head, head, latched
        walk, leap, die = animation(rom, 0x32B6A), animation(rom, 0x32B56), animation(rom, 0x32B78)
        return [walk, walk, die, leap, walk, walk, walk, [0x7F4]]
    if kind == CHARGER:  # walk, walk (pace 1, 2), die, rush, effect, head, rush (pace 2), hurt
        walk, quick, rush, quick_rush, die, hurt = (animation(rom, at) for at in
                                                    (0x3C632, 0x3C64C, 0x3C666, 0x3C680, 0x3C69A, 0x3C6D0))
        return [walk, quick, die, rush, walk, walk, quick_rush, hurt]
    if kind == STALWART:  # as the charger
        walk, quick, rush, quick_rush, die, hurt = (animation(rom, at) for at in
                                                    (0x3C97C, 0x3C996, 0x3C9B0, 0x3C9CA, 0x3C9EA, 0x3C9E4))
        return [walk, quick, die, rush, walk, walk, quick_rush, hurt]
    if kind == LEAPER:  # walk, landing, die, rush, crouch, air, -, hurt
        walk, rush, die, hurt = (animation(rom, at) for at in (0x3D0A2, 0x3D0D4, 0x3D11E, 0x3D118))
        return [walk, [0x5CC], die, rush, [0x5C4], [0x5C8], rush, hurt]
    if kind == PURSUER:  # walk, walk, die, strike, -, -, -, hurt
        walk, die, hurt, strike = (animation(rom, at) for at in (0x3DB60, 0x3DB80, 0x3DB7A, 0x3DB8E))
        return [walk, walk, die, strike, walk, walk, walk, hurt]
    if kind == DRILLER:  # walk, walk, die, drills, drills dying, -, -, hurt
        walk, side, hurt, die, gone = (animation(rom, at) for at in (0x3BCB2, 0x3BCBC, 0x3BCCE, 0x3BCD4, 0x3BCE2))
        return [walk, walk, die, side, gone, walk, walk, hurt]
    if kind == SHY:  # walk, walk, die, curled, -, -, -, hurt
        walk, hurt, die = (animation(rom, at) for at in (0x3AF62, 0x3AF7C, 0x3AF82))
        return [walk, walk, die, [0x944], walk, walk, walk, hurt]
    if kind == SPLITTER:  # walk = the pair, walk fast = one of them, die, attack = the piece above, effect = the ball
        # the pair goes up in, -, -, hurt
        pair, one, hurt, die = (animation(rom, at) for at in (0x3B7F0, 0x3B81C, 0x3B836, 0x3B83C))
        return [pair, one, die, [0x9C8], [0x99C], pair, pair, hurt]
    if kind == HURLER:  # walk, walk fast, die, throw, orb, -, -, hurt
        walk, quick, throw, orb, hurt, die = (animation(rom, at) for at in
                                              (0x3DEDA, 0x3DEF4, 0x3DF0E, 0x3DF34, 0x3DF42, 0x3DF48))
        return [walk, quick, die, throw, orb, walk, walk, hurt]
    if kind == GUARD:  # walk, shield up, die, leap: rising, apex, falling, shield low, hurt
        walk, hurt, die = (animation(rom, at) for at in (0x3D4EA, 0x3D504, 0x3D50A))
        return [walk, [0xA04], die, [0x9F8], [0x9FC], [0xA00], [0xA08], hurt]
    if kind == DROPPER:  # walk = falling, attack = appearing, effect = lying, head = fading
        appear, lie, fade, die = (animation(rom, at) for at in (0x3647E, 0x363FE, 0x36456, 0x36468))
        return [[0xB10], [0xB10], die, appear, lie, fade, fade, lie]
    if kind == FACE:  # walk = half face and flesh, walk fast = mouths, die = a little head forming, attack = it waiting,
        # effect = its dart, head = the face in a socket (0x372E8: a pose, 100 frames, another pose)
        grow, peek, leave = (animation(rom, at) for at in (0x37BD8, 0x37BEA, 0x37BFC))
        waiting = animation(rom, 0x37C0E)
        rest, popping = [0xDF0], animation(rom, 0x37BC6)
        return [[0xDF0, 0xE18], [0xDF4, 0xDF8, 0xDFC, 0xE04], grow, waiting, [0xE08],
                peek + [0xE14] * 100 + leave, popping, rest]
    if kind == PILLAR:  # walk = the top, middle and bottom piece
        return [[0xEDC, 0xED8, 0xED4]] * 8
    if kind == BOSS_PARTS:  # walk = an eye in its 8 directions, die = orb popping, attack = orb, effect = orb at rest
        eyes = list(range(0xE20, 0xE40, 4))
        orb = animation(rom, 0x3A1CC)
        return [eyes, eyes, animation(rom, 0x3A1E0), orb, animation(rom, 0x3A1D6), eyes, eyes, eyes]
    if kind in HEAD_BOSSES:  # walk = facing out, die = spinning, attack = turning to throw and back, effect = boomerang
        windup, back = animation(rom, 0x39FC6), animation(rom, 0x39FD8)
        spin = sum((animation(rom, at) for at in (0x39FEE, 0x3A004, 0x3A016, 0x3A028, 0x3A03A, 0x3A050, 0x3A062, 0x3A074)), [])
        spin += 10 * sum((animation(rom, at) for at in (0x3A086, 0x3A09C, 0x3A0AE, 0x3A0C0)), [])
        return [[0xEE0], [0xEE0], spin, windup + back, animation(rom, 0x3A308), [0xEE0], [0xEE0], [0xEE0]]
    if kind == BOUNDER:  # walk = in the air, walk fast = resting, attack = getting ready, hurt = recoil
        land, rise, hop, hurt, die = (animation(rom, at) for at in (0x367AE, 0x367B4, 0x367BE, 0x367CC, 0x367FA))
        return [hop, land + rise, die, rise, rise, rise, rise, hurt]
    if kind == ARCHER:  # walk = aiming level, walk fast = aiming up, die, -, arrows by heading
        level, up = [0xC90, 0xC94, 0xC98, 0xC9C], [0xC80, 0xC84, 0xC88, 0xC8C]
        die = animation(rom, 0x33FC2)
        return [level, up, die, level, [0xCB8 + 4 * i for i in range(13)], level, up, die]
    if kind == BALL:
        roll, die = animation(rom, 0x36174), animation(rom, 0x36182)
        return [roll, roll, die, roll, roll, roll, roll, roll]
    if kind == TURRET:  # walk = out, walk fast = rising, attack = shooting, head = lamp, head fast = sinking
        hurt, die, rise, sink = (animation(rom, at) for at in (0x326EE, 0x32700, 0x3272E, 0x3274C))
        shoot = [0x6C4] * 9 + [0x6C8] * 9 + [0x6C4] * 9 + [0x6C0]
        return [[0x6C0], rise, die, shoot, [0x6E4], [0x6E8], sink, hurt]
    if kind == NEST:  # crawl, hatch, die, drip, falling drop, splash, puddle sizes, (unused)
        crawl, hatch, die, drip = (animation(rom, at) for at in (0x33F14, 0x33FA6, 0x33F06, 0x33F90))
        return [crawl, hatch, die, drip, [0x8A4], [0x8DC],
                [u16(rom, 0x33520), u16(rom, 0x33522)], die]
    if kind == THROWER:  # die = transforming, attack = head turning and throwing, effect = projectile
        body, run, head, run_head, spin, shot = (animation(rom, at) for at in
                                                 (0x3A6E2, 0x3A6FC, 0x3A716, 0x3A730, 0x3A74A, 0x3A754))
        turning = [f for f in (u16(rom, 0x3C59E), u16(rom, 0x3C5F8), u16(rom, 0x3C5FA)) for _ in range(9)]
        return [body, run, spin, turning + [u16(rom, 0x3AA3A)], shot, head, run_head, [0xD4C]]
    if kind == FLYER:  # attack = winding up; head = its bolt, by the way it goes: sideways, down, diagonally (0x35DF0)
        flap, die, charge = (animation(rom, at) for at in (0x35EA0, 0x35EBA, 0x35EC8))
        return [flap, flap, die, charge, flap, [0x720, 0x724, 0x728], flap, flap]
    if kind == HOPPER:  # walk = drop, fast walk = rising, attack = sitting, effect = crouching, head = falling
        drop, die = animation(rom, 0x3E98E), animation(rom, 0x3E9AC)
        return [drop, [0xBCC], die, [0xBC4], [0xBC8], [0xBD0], [0xBD0], animation(rom, 0x3E9C2)[:1]]
    if kind == DRAGON:
        walk, fast = (animation(rom, u32(rom, at)) for at in (0x3CE4A, 0x3CE36))
        die = animation(rom, u32(rom, 0x3CEFE))
        breathe = animation(rom, 0x3CCC2)[:1]  # held until the flame is over
        flame = animation(rom, 0x3CCC8)
        return [walk, fast, die, breathe, flame, walk, walk, walk]
    hurt = animation(rom, 0x3B294)
    shot = animation(rom, 0x3B526)
    if kind == BITER:
        legs, head, fast_head, die = (animation(rom, at) for at in (0x3B270, 0x3B27E, 0x3B27E, 0x3B29A))
    else:
        legs, head, fast_head, die = (animation(rom, at) for at in (0x3B4CA, 0x3B4F6, 0x3B4D8, 0x3B518))
    return [legs, legs, die, legs, shot, head, fast_head, hurt]


def frame_box(rom, frame_id):
    """First contact box of a sprite frame: (x, y, width, height) from the actor position."""
    dx, w, dy, h = struct.unpack_from(">4h", rom, 0x30BF4 + struct.unpack_from(">h", rom, 0x30BF4 + frame_id // 4 * 2)[0])
    return dx, dy, w, h


def enemy_hits_and_pace(kind, word):
    """(total hits, pace) of a spawn."""
    hits = (word & 0xFF) + (1 if kind == DRAGON else 2)
    hits = min(hits, 64)
    if kind == FLYER:
        return 1, min(word, 2)
    if kind == GEM:  # hits 2, 3; speed 1, 1.5 px/frame
        return min(word, 1) + 2, min(word, 1)
    if kind == STALKER:  # hits 3, 4, 5; speed 0.5, 1, 1.5 px/frame
        return min(word, 2) + 3, min(word, 2)
    if kind == SPIKE or kind == BAT or kind == DRIFTER:
        return 1, min(word, 2)
    if kind == AIRSHIP:
        return 2, min(word, 2)
    if kind == POUNCER:
        return 1, min(word, 2)
    if kind == CHARGER:
        return min(word + 1, 64), min(word, 2)
    if kind == GUARD:  # hits 2, 3, 4 and up
        return min(word + 2, 64), min(word, 2)
    if kind == DROPPER:  # one blow; the spawn word sets how high it appears and how fast it falls
        return 1, min(word, 2)
    if kind == PILLAR:
        return 1, 0
    if kind == FACE:  # not hits: the count of mouthfuls (0x3740A)
        return 10, 0
    if kind in HEAD_BOSSES:  # 20 or 30 blows each; the pace says which head (set when the spawn is split in three)
        return 20 if kind == PILLAR_HEADS else 30, word
    if kind == BOUNDER:  # hits 2, 3, 4
        return min(word + 2, 4), 0
    if kind == ARCHER:  # one blow; the spawn word sets how fast its arrows turn
        return 1, min(word, 2)
    if kind == HURLER:  # hits 6, 7, 8 and up; word 2 walks faster
        return min(word + 6, 64), 1 if word >= 2 else 0
    if kind == SPLITTER:  # the hit points are those of each walker; the pair takes one blow
        return min(word + 1, 64), 0
    if kind == SHY:  # hits 2 (0.5 px/frame), 3 and up (1.5)
        return min(word + 2, 64), min(word, 1)
    if kind == DRILLER:  # hits 2, 3, 4 and up; faster with them
        return min(word + 2, 64), min(word, 2)
    if kind == PURSUER:  # hits 3, 4, 5 and up
        return min(word + 3, 64), min(word, 2)
    if kind == LEAPER:  # always 4 hits
        return 4, 0
    if kind == STALWART:  # hits 3, 4, 5 and up; faster with them
        return min(word + 3, 64), min(word, 2)
    if kind == BALL:
        return 1, 0
    if kind == TURRET:
        return 2 * (min(word, 2) + 1), 0  # table at 0x321BC: 2, 4, 6
    if kind == NEST:
        return 1, min(word, 2)
    if kind == THROWER:
        return min(word + 2, 64), min(word, 2)
    if kind == HOPPER:
        hits = min((word & 0xFF) + 1, 64)
        return hits, 1 if word else 0
    if kind == DRAGON:
        return hits, 1 if hits == 3 else 0
    return hits, 0 if hits < 3 else 1 if hits == 3 else 2


def hopper_kind(rom, variant):
    sets = animations(rom, HOPPER)
    vy, vx = s32(rom, 0x3F118), u32(rom, 0x3F120)
    entry = struct.pack("<BBiiHHhhhhHHHH", HOPPER, variant, 0, 0, 5, 11, *frame_box(rom, 0xBC4), 0, 0,
                        len(animation(rom, 0x3E9C2)), len(sets[2]))
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
    entry += struct.pack("<BBiiihHHHihhhhhh", 0, 1, 0, u32(rom, 0x3EA76), 8 << 16, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    return entry + params(u16(rom, 0x3E9E4), u16(rom, 0x3E9F4), u32(rom, 0x3EA6E), vy, vx,
                          vy + s32(rom, 0x3F12E), vx + u32(rom, 0x3F136), u16(rom, 0x3F008), u16(rom, 0x3F0A6),
                          u32(rom, 0x3F1EE))


def s32(rom, a):
    return struct.unpack_from(">i", rom, a)[0]


def flyer_kind(rom, variant):
    sets = animations(rom, FLYER)
    speeds = [-s32(rom, 0x35B38 + 4 * i) for i in range(3)]

    def bolt(frame_id, turned):  # box of a bolt frame as x, y, width, height, facing left
        x, y, w, h = frame_box(rom, frame_id)
        return (-x - w if turned else x, y, w, h)

    entry = struct.pack("<BBiiHHhhhhHHHH", FLYER, variant, speeds[0], speeds[1], 14, 22,
                        *frame_box(rom, sets[0][0]), 0, 0, 1, len(sets[2]))
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
    entry += struct.pack("<BBiiihHHHihhhhhh", 0, 2, speeds[2], 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    # shot speeds 6 and 3, muzzle 11 above, 4 forward when diagonal; aim bands 24 (level) and 16
    return entry + params(6 << 16, 3 << 16, 11, 4, len(sets[3]), 24, 16,
                          *bolt(0x720, True), *bolt(0x724, False), *bolt(0x728, True))


def thrower_kind(rom, variant):
    sets = animations(rom, THROWER)
    step = u32(rom, 0x3A7F0)
    lift = u16(rom, 0x3A856)
    # contact box: the head's and the legs' together
    hx, hy, hw, hh = frame_box(rom, sets[5][0])
    entry = struct.pack("<BBiiHHhhhhHHHH", THROWER, variant, step, 2 * step, u16(rom, 0x3A7D0), u16(rom, 0x3A7CA),
                        hx, hy - lift, hw, lift - hy, 0, 0, len(animation(rom, 0x3A744)), len(sets[2]))
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
    # turns at ledges; the head cycle is 6 frames of 9 ticks, a throw is considered in the fourth
    entry += struct.pack("<BBiiih", 1, 3, 2 * step, u32(rom, 0x3C24C), u32(rom, 0x3C252), lift)
    entry += struct.pack("<HHHihhhhhh", len(sets[5]), 4 * 9, 0, -s16(rom, 0x3ABFA) << 16, -s16(rom, 0x3ABFE),
                         -(lift - 2), *frame_box(rom, sets[4][0]))
    # head turns 9 frames a step, throws 10 frames into a 25 frame pose, every third cycle below pace 2
    return entry + params(9, 10, 25, 3, u32(rom, 0x3A9A8))


def nest_kind(rom, variant):
    sets = animations(rom, NEST)
    speed = u32(rom, 0x33616)
    entry = struct.pack("<BBiiHHhhhhHHHH", NEST, variant, speed, 2 * speed, 5, 8, *frame_box(rom, sets[0][0]), 0, 0, 1,
                        len(sets[2]))
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
    entry += struct.pack("<BBiiihHHHihhhhhh", 0, 4, 3 * speed, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    # a drop falls with gravity 0x2000; two of them make the puddle, the third hatches; at most five alive
    return entry + params(speed, len(sets[3]), u32(rom, 0x33466), 1, 2, len(sets[1]), u16(rom, 0x334CE))


def turret_kind(rom, variant):
    sets = animations(rom, TURRET)

    def wait(index):  # a pause in the turret's script: the count is the high byte of the word
        return rom[0x32264 + 2 * index]

    entry = struct.pack("<BBiiHHhhhhHHHH", TURRET, variant, 0, 0, 12, 29, *frame_box(rom, 0x6C0), 0, 0,
                        len(animation(rom, 0x326EE)), len(sets[2]))
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
    entry += struct.pack("<BBiiihHHHihhhhhh", 0, 5, 0, 1, 1, 0, 0, 0, 9, -s16(rom, 0x324D2) << 16,
                         -u16(rom, 0x324A2), -u16(rom, 0x3249E), *frame_box(rom, 0x6E4))
    pauses = [wait(i) for i in (2, 4, 6, 8, 10)]
    return entry + params(len(sets[1]), *pauses, wait(13), wait(15), wait(18), 27)


def ball_kind(rom, variant):
    sets = animations(rom, BALL)
    entry = struct.pack("<BBiiHHhhhhHHHH", BALL, variant, u32(rom, 0x35F44), 0, 7, 14, *frame_box(rom, 0xC34), 0, 0, 1,
                        len(sets[2]))
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
    entry += struct.pack("<BBiiihHHHihhhhhh", 0, 6, 0, u32(rom, 0x35F64), 8 << 16, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    return entry + params()


def walker_fall(rom):
    """(gravity, fastest fall) of the walkers on the engine at 0x3E392, which fall faster than the other enemies."""
    return u32(rom, 0x3E784), u32(rom, 0x3E78A)


def rush_speeds(rush, walk):
    """A rush writes only the whole pixels of the speed (move.w), so the walk's fraction stays: 3.5, 3.5 and 4.5."""
    return [(whole << 16) | (speed & 0xFFFF) for whole, speed in zip((rush, rush, rush + 1), walk)]


def charger_kind(rom, variant):
    sets = animations(rom, CHARGER)
    s0 = u32(rom, 0x3C76E)
    speeds = [s0, s0 + u32(rom, 0x3C758), s0 + u32(rom, 0x3C758) + u32(rom, 0x3C748)]
    rush = u16(rom, 0x3C768)
    turns = u32(rom, 0x3C78A)
    entry = struct.pack("<BBiiHHhhhhHHHH", CHARGER, variant, speeds[0], speeds[1], u16(rom, 0x3C784),
                        u16(rom, 0x3C77E), *frame_box(rom, 0x61C), turns & 0xFFFF, turns >> 16,
                        len(animation(rom, 0x3C6D0)), len(sets[2]))
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
    entry += struct.pack("<BBiiih", 0, 7, speeds[2], *walker_fall(rom), 0)
    entry += struct.pack("<HHHihhhhhh", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    # starts a rush within 96 px, ends it beyond 112; 120 frames between rushes
    return entry + params(*rush_speeds(rush, speeds), 0x60, 0x70, 0x78, 1)


def stalwart_kind(rom, variant):
    """Type 16 (code 0x3C9F8, walker 0x3E392 as the charger): speed 0.5, 1.5, 2.5 px/frame, rush 3.5, 3.5, 4.5; turns to a
    player further than 32 px, waits at walls, and every hit counts, also during a rush."""
    sets = animations(rom, STALWART)
    entry = struct.pack("<BBiiHHhhhhHHHH", STALWART, variant, 0x8000, 0x18000, 9, 16, *frame_box(rom, 0x978), 0, 0,
                        len(sets[7]), len(sets[2]))
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
    entry += struct.pack("<BBiiih", 8, 7, 0x28000, *walker_fall(rom), 0)
    entry += struct.pack("<HHHihhhhhh", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    return entry + params(*rush_speeds(3, (0x8000, 0x18000, 0x28000)), 0x60, 0x70, 0x78, 0, 0x20)


def leaper_kind(rom, variant):
    """Type 8 (code 0x3D158): the charger's walker at 0.5 px/frame, rush 3.5, 4 hits. Every 300 frames (at any time while
    rushing) a player within 48 px makes it crouch 6 frames and leap: vx 3 gaining 1/128 per frame, vy -2.5, gravity
    3/32."""
    sets = animations(rom, LEAPER)
    entry = struct.pack("<BBiiHHhhhhHHHH", LEAPER, variant, 0x8000, 0x8000, 14, 27, *frame_box(rom, 0x5D0), 0, 0,
                        len(sets[7]), len(sets[2]))
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
    entry += struct.pack("<BBiiih", 0, 7, 0x8000, *walker_fall(rom), 0)
    entry += struct.pack("<HHHihhhhhh", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    return entry + params(*[0x38000] * 3, 0x60, 0x70, 0x78, 0, 0,
                          0x12C, 0x30, 6, 0x30000, 0x28000, 0x200, 0x1800)


def pursuer_kind(rom, variant):
    """Type 19 (code 0x3DB9C): 1.5 px/frame (3.5 within 170 px for spawn word 2+), half width 9. From word 1 it rears up
    at a player within 36 px in front of it, from 32 above to 48 below."""
    sets = animations(rom, PURSUER)
    entry = struct.pack("<BBiiHHhhhhHHHH", PURSUER, variant, 0x18000, 0x18000, 9, 22, *frame_box(rom, 0xA3C), 0, 0,
                        len(sets[7]), len(sets[2]))
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
    entry += struct.pack("<BBiiih", 0, 12, 0x18000, *walker_fall(rom), 0)
    entry += struct.pack("<HHHihhhhhh", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    return entry + params(0xAA, 0x24, 0x20, 0x30, 0x38000, len(sets[3]), *frame_box(rom, 0xA54), 6, 21, *frame_box(rom, 0xA58))


def driller_kind(rom, variant):
    """Type 26 (code 0x3BCF0, walker 0x3C026): 0.5, 1 or 1.5 px/frame, turns at walls and ledges, only a stomp hurts it.
    The drills (frame 0xBEC, 24 px to each side) hurt, and break the blocks they run into."""
    sets = animations(rom, DRILLER)
    x, y, w, h = frame_box(rom, 0xBEC)
    entry = struct.pack("<BBiiHHhhhhHHHH", DRILLER, variant, 0x8000, 0x10000, 12, 16, *frame_box(rom, 0xC08), 0, 0,
                        len(sets[7]), len(sets[2]))
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
    entry += struct.pack("<BBiiih", 1 | 16, 0, 0x18000, u32(rom, 0x3C24C), u32(rom, 0x3C252), 0)
    entry += struct.pack("<HHHihhhhhh", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    return entry + params(24 - x - w, w, y, h, 24, 1)


def shy_kind(rom, variant):
    """Type 9 (code 0x3AF96, walker 0x3C026): 0.5 px/frame (1.5 from spawn word 1). Curls up (frame 0x944) while the
    player looks at it from within 64 px; stomps do nothing, helmet attacks count only from the front."""
    sets = animations(rom, SHY)
    entry = struct.pack("<BBiiHHhhhhHHHH", SHY, variant, 0x8000, 0x18000, 12, 30, *frame_box(rom, 0x92C), 0, 0,
                        len(sets[7]), len(sets[2]))
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
    entry += struct.pack("<BBiiih", 1 | 4, 13, 0x18000, u32(rom, 0x3C24C), u32(rom, 0x3C252), 0)
    entry += struct.pack("<HHHihhhhhh", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    return entry + params(0x40, 0xE0)


def splitter_kind(rom, variant):
    """Type 20 (code 0x3B84A): stands still with a piece circling 26 px above (offsets at 0x3B9A0). One blow and two
    walkers (1.5 px/frame, walker 0x3C026) are thrown 32 px to each side: vx 3.5 slowing by 0x1200, vy -1, gravity
    0x2800."""
    sets = animations(rom, SPLITTER)
    entry = struct.pack("<BBiiHHhhhhHHHH", SPLITTER, variant, 0x18000, 0x18000, 11, 28, *frame_box(rom, 0x9D0), 0, 0,
                        len(sets[7]), len(sets[2]))
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
    entry += struct.pack("<BBiiih", 1, 14, 0x18000, u32(rom, 0x3C24C), u32(rom, 0x3C252), 0)
    entry += struct.pack("<HHHihhhhhh", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    return entry + params(32, 0x38000, 0x10000, 0x2800, 0x1200, 0x3000, *frame_box(rom, 0x9B0), -26, 6,
                          *[s16(rom, 0x3B9A0 + 2 * i) for i in range(8)])


def hurler_kind(rom, variant):
    """Type 18 (code 0x3DF56, walker 0x3E392): 1.5 px/frame (2.5 for spawn word 2), half width 20. After 60 frames and
    then every 180 it throws an orb (vx 6, steering 1/8 px/frame^2 per axis up to 6) if its last one is gone."""
    sets = animations(rom, HURLER)
    entry = struct.pack("<BBiiHHhhhhHHHH", HURLER, variant, 0x18000, 0x28000, 20, 47, *frame_box(rom, 0xAA0), 0, 0,
                        len(sets[7]), len(sets[2]))
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
    entry += struct.pack("<BBiiih", 0, 15, 0x28000, *walker_fall(rom), 0)
    entry += struct.pack("<HHHihhhhhh", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    # The first count is 60 in the code; in the running game the walker is a few frames into its walk before it starts
    # (level 07: it steps off a ledge before the first throw).
    return entry + params(0x40, 0xA0, 63, 180, len(sets[3]), sets[3].index(0xA98), 10, -24, 6 << 16, 0x2000, 6 << 16,
                          16, 16, *frame_box(rom, 0xA6C))


def guard_kind(rom, variant):
    """Type 17 (code 0x3D518, per-frame 0x3D606, walker 0x3E392 as the charger): 0.5, 1 or 1.5 px/frame, falling off ledges. Shield up
    against a player above, low against helmet 3 and helmet 8's bolt; leaps (vy -4.5, gravity 0x2800) after 300 and 50
    frames in turn."""
    sets = animations(rom, GUARD)
    entry = struct.pack("<BBiiHHhhhhHHHH", GUARD, variant, 0x8000, 0x10000, 11, 29, *frame_box(rom, 0xA0C), 0, 0,
                        len(sets[7]), len(sets[2]))
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
    entry += struct.pack("<BBiiih", 0, 19, 0x18000, *walker_fall(rom), 0)
    entry += struct.pack("<HHHihhhhhh", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    return entry + params(300, 50, 0x80, 0x20, 0x50, 0x10, 0x60, 0x30, 4, 0x5A, 0x10000, 0x18000, 0x48000, 0x2800,
                          0x38000, 0x50, 0x1800)


def dropper_kind(rom, variant):
    """Type 27 (code 0x361AE): waits 60 frames plus a random part, appears over the player (height and gravity by spawn
    word, table 0x361A2), falls at up to 6 px/frame,
    lies there and fades. One blow while it lies there destroys it."""
    sets = animations(rom, DROPPER)
    table = [struct.unpack_from(">HH", rom, 0x361A2 + 4 * i) for i in range(3)]
    entry = struct.pack("<BBiiHHhhhhHHHH", DROPPER, variant, 0, 0, 14, 28, *frame_box(rom, 0xB10), 0, 0, 1,
                        len(sets[2]))
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
    entry += struct.pack("<BBiiih", 0, 17, 0, 2 * table[0][1], 6 << 16, 0)
    entry += struct.pack("<HHHihhhhhh", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    return entry + params(*(h for h, _ in table), *(2 * g for _, g in table), 60, 128,
                          len(sets[3]), len(sets[4]), len(sets[5]))


def boss_scripts(rom, kind):
    """(words of the SCPT chunk, offset of each head's script). A script (read at 0x39846) is (frames, vx, vy) at half
    speed until a negative count; stored as the number of legs, then the legs."""
    words, starts = [], []
    for at in HEAD_BOSSES[kind][0]:
        legs = []
        while s16(rom, at) > 0 and len(legs) < 255:
            legs.append((s16(rom, at), s16(rom, at + 2) * 0x8000, s16(rom, at + 4) * 0x8000))
            at += 6
        starts.append(len(words))
        words += [len(legs)] + [v for leg in legs for v in leg]
    return words, starts


def heads_kind(rom, kind, variant):
    """Types 34, 35 and 36 (code 0x381D6, 0x37DB4, 0x37C14): three heads follow scripts and take 20 (type 34) or 30
    blows each (stomps, powers, a charge). Types 34 and 36 throw orbs.
    One level with the player (feet within 64 px above its own) turns, and after the windup 0x39FC6 throws: type 35 a
    boomerang (0x3A1EA: 3 px/frame, 0x7D0 taken off each frame, 400 frames), type 36 an orb (0x3A0D2: 3 px/frame for
    50 frames, then at rest for 200). The eyes (0x393C8, 0x39420) sit 37 px up, placed by how far the head is turned."""
    sets = animations(rom, kind)
    entry = struct.pack("<BBiiHHhhhhHHHH", kind, variant, 0, 0, 16, 56, *frame_box(rom, 0xEE0), 0, 0, 1, len(sets[2]))
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
    entry += struct.pack("<BBiiih", 0, 20, 0, 0x4000, 6 << 16, 0)
    entry += struct.pack("<HHHihhhhhh", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    throws = 0 if kind == HEADS else 1
    frame, life, back = (0xE64, 250, 0) if throws else (0xE78, 0x190, 0x7D0)
    eyes = [s16(rom, at + 2 * i) for at in (0x39416, 0x3946E) for i in range(5)]
    values = [10, 64, len(animation(rom, 0x39FC6)), len(sets[3]), 24, 3 << 16, back, life, *frame_box(rom, frame),
              throws, 50, *frame_box(rom, 0xE6C), -37, *eyes, *boss_scripts(rom, kind)[1]]
    return entry + params(*values)


def face_kind(rom, variant):
    """Type 32 (code 0x373C0): see docs/public/RESEARCH.md, "Type 32"."""
    sets = animations(rom, FACE)
    entry = struct.pack("<BBiiHHhhhhHHHH", FACE, variant, 0x8000, 0x8000, 32, 112, *frame_box(rom, 0xDF0), 0, 0, 1, 1)
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
    entry += struct.pack("<BBiiih", 16, 22, 0x8000, 0x4000, 6 << 16, 0)  # the helmet attacks do nothing
    entry += struct.pack("<HHHihhhhhh", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    idle = [rom[0x37B8A + 4 * i + 1] for i in range(3)]
    jaw = idle + [len(animation(rom, 0x37B98)), len(animation(rom, 0x37BC0))] + [25, 5, 15]
    values = [0x5000, 0x4800, 31 - 0x28, 4, 0x1C2, 0xC8, *jaw, *frame_box(rom, 0xE14), *frame_box(rom, 0xE08),
              len(sets[2]), 0x2710, 0x78, 0x7D0, len(sets[3]), 0xFA0, 0x3C, len(sets[5])]
    # which eye each blow lands on: offsets into the object table after the mouth (0x3795E)
    blows = [s16(rom, 0x3795E + 2 * i) // 4 - 1 for i in range(1, 37)]
    # from word 64 on, the shades its colour 15 runs through (0x379E8)
    words = blows + [0] * (64 - len(blows)) + [u16(rom, 0x379A8 + 2 * i) for i in range(32)]
    return entry + params(*values) + struct.pack(f"<{PATH_WORDS}i", *words, *[0] * (PATH_WORDS - len(words)))


def pillar_kind(rom, variant):
    """The column of type 34 (PILLAR_PIECES): moves on the heads' square (0x39872); each piece, once all heads are
    dead, takes the speeds written in its code (+0x56 whole pixels up, +0x5C sideways 16.16) under gravity (+0x68)."""
    entry = struct.pack("<BBiiHHhhhhHHHH", PILLAR, variant, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1)
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
    entry += struct.pack("<BBiiih", 0, 21, 0, 0x4000, 6 << 16, 0)
    entry += struct.pack("<HHHihhhhhh", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    values = []
    for at, height in PILLAR_PIECES:
        values += [height, struct.unpack_from(">i", rom, at + 0x5C)[0], s16(rom, at + 0x56) << 16]
    return entry + params(*values, u32(rom, PILLAR_PIECES[0][0] + 0x68), boss_scripts(rom, PILLAR_HEADS)[1][0])


def bounder_kind(rom, variant, turn_back=32000 - 64):
    """Type 29 (code 0x364A0): hops at 1 px/frame (vy -2, gravity 0xFA0), rests on the ground and can only be hurt then;
    a hit throws the player up at 3 px/frame."""
    sets = animations(rom, BOUNDER)
    land, rise = animation(rom, 0x367AE), animation(rom, 0x367B4)
    entry = struct.pack("<BBiiHHhhhhHHHH", BOUNDER, variant, 0x10000, 0x10000, 10, 25, *frame_box(rom, 0xB60), 0, 0, 1,
                        len(sets[2]))
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
    entry += struct.pack("<BBiiih", 0, 18, 0x10000, 0xFA0, 6 << 16, 0)
    entry += struct.pack("<HHHihhhhhh", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    return entry + params(2 << 16, len(land) + len(rise), len(rise), len(sets[7]), 3 << 16, 64, turn_back)


def archer_kind(rom, variant):
    """Type 7 (code 0x33FDA): fixed, one blow kills. Two scripts (level 0x340DC, upwards 0x34102) of heading of the
    arrow facing left and right, then (frames, frame, x, y) three times and the shot. A arrow flies at 2 px/frame on
    28 headings (0x3437A) and turns one towards the player every 30, 20 or 10 frames (0x33FD4)."""
    sets = animations(rom, ARCHER)
    tables = []
    for at in (0x340DC, 0x34102):
        w = [s16(rom, at + 2 * i) for i in range(18)]
        tables.append((w[0:2], [w[2], w[6], w[10]], [w[4], w[5], w[8], w[9], w[12], w[13]]))
    turns = [u16(rom, 0x33FD4 + 2 * i) for i in range(3)]
    entry = struct.pack("<BBiiHHhhhhHHHH", ARCHER, variant, 0, 0, 9, 27, *frame_box(rom, 0xC90), 0, 0, 1,
                        len(sets[2]))
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
    entry += struct.pack("<BBiiih", 0, 16, 0, u32(rom, 0x3C24C), u32(rom, 0x3C252), 0)
    entry += struct.pack("<HHHihhhhhh", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    path = []
    for i in range(28):
        vx, vy = struct.unpack_from(">bb", rom, 0x3437C + 4 * i)
        path += [vx << 12, vy << 12]
    path += list(rom[0x34404:0x34404 + 64])
    path += [rom[0x3437B + 4 * i] | (0x100 if rom[0x3437A + 4 * i] else 0) for i in range(28)]
    # the box of an arrow is fixed here; its frames have their own in the original
    entry += params(*tables[0][1], 20, *tables[0][2], *tables[1][2], *tables[0][0], *tables[1][0], *turns, -4, -3, 8, 6)
    return entry + struct.pack(f"<{PATH_WORDS}i", *path, *[0] * (PATH_WORDS - len(path)))


def pouncer_kind(rom, variant):
    sets = animations(rom, POUNCER)
    rows = [(u16(rom, 0x3276A + 8 * i), u16(rom, 0x3276C + 8 * i), -s32(rom, 0x3276E + 8 * i)) for i in range(3)]
    entry = struct.pack("<BBiiHHhhhhHHHH", POUNCER, variant, rows[0][2], rows[1][2], 14, 9, *frame_box(rom, 0x7DC),
                        0, 0, 1, len(sets[2]))
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
    entry += struct.pack("<BBiiih", 1, 8, rows[2][2], u32(rom, 0x328FE), 8 << 16, 0)
    entry += struct.pack("<HHHihhhhhh", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    # leap range and strength per pace, 10 turns to shake it off, it sits 2 px ahead and 4 px above the feet
    return entry + params(*[r[0] for r in rows], *[r[1] for r in rows], 10, 2, -4)


def spike_kind(rom, variant):
    sets = animations(rom, SPIKE)
    rows = [(s32(rom, 0x32BA6 + 8 * i), s32(rom, 0x32BAA + 8 * i)) for i in range(3)]
    sides = [-(r[1] // 2) for r in rows]  # the cap is negative; the sideways speed is half of it
    entry = struct.pack("<BBiiHHhhhhHHHH", SPIKE, variant, sides[0], sides[1], 4, 8, *frame_box(rom, 0x77C), 0, 0, 1,
                        len(sets[2]))
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
    entry += struct.pack("<BBiiih", 32, 9, sides[2], rows[0][0], 8 << 16, 0)
    entry += struct.pack("<HHHihhhhhh", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    # the bounce cap, embers last 150 frames, five at most, box of an ember and of a spark (facing left), and the
    # angles where the picture tilts further (the table at 0x32EDC)
    tilts = [next(a for a in range(64) if rom[0x32EDC + a] == step) for step in (1, 2, 3)]
    return entry + params(rows[0][1], 150, 5, 1, *frame_box(rom, 0x7B0), *frame_box(rom, 0x7C4), *tilts)


def path_kind(rom, kind, variant, box_frame, die_ticks, hurt_ticks, params_, path):
    sets = animations(rom, kind)
    entry = struct.pack("<BBiiHHhhhhHHHH", kind, variant, 0, 0, 14, 20, *frame_box(rom, box_frame), 0, 0, hurt_ticks,
                        die_ticks)
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
    entry += struct.pack("<BBiiih", 32 if kind == BAT else 0, 10 if kind != BAT else 11, 0, 1 << 14, 8 << 16, 0)
    entry += struct.pack("<HHHihhhhhh", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    entry += params(*params_)
    return entry + struct.pack(f"<{PATH_WORDS}i", *path, *[0] * (PATH_WORDS - len(path)))


def headings(rom, at):
    """Target vx, target vy, acceleration x, acceleration y of 16 headings."""
    return [s32(rom, at + 4 * i) for i in range(64)]


def airship_kind(rom, variant):
    sets = animations(rom, AIRSHIP)
    p = [60] * 3 + [0, 1, 1] + [0, 0, 1] + [0, 1, 1]  # period; doubled accelerations; doubled targets; chases
    p += [3, 5, 50, 3 << 16, *frame_box(rom, 0xDA4), 4, 10, 0, 0x30, 2 << 16, 0x1000, 2, 4 << 16, 4, -11, 3 << 16]
    # from word 128 of the path (ws::kPfPilotBox): the box of the pilot on their own
    path = headings(rom, 0x35344)
    path += [0] * (128 - len(path)) + list(frame_box(rom, 0xD8C))
    return path_kind(rom, AIRSHIP, variant, 0xDE0, len(sets[2]), 30, p, path)


def drifter_kind(rom, variant):
    sets = animations(rom, DRIFTER)
    p = [60, 40, 30] + [0, 1, 1] + [0, 0, 1] + [0, 0, 0] + [0] * 8 + [0, 0, 1]
    return path_kind(rom, DRIFTER, variant, 0x708, len(sets[2]), 30, p, headings(rom, 0x35344) + headings(rom, 0x35A0C))


def bat_kind(rom, variant):
    sets = animations(rom, BAT)
    path = []
    for v in range(3):
        at, words = u32(rom, 0x346EE + 4 * v), []
        while u16(rom, at) < 0x8000 and len(words) < 14:  # up to seven commands, two values each
            word = u16(rom, at)
            words += [word >> 8, (word & 0xFF) // 4]
            at += 2
        words += [0, 255]
        path += words + [0] * (16 - len(words))
    at = 0x34554
    while True:  # the swoop: moves, turn round, egg, end
        word = u16(rom, at)
        if word == 0xD8F1:
            path += [3, 0, 0, 0]
            break
        if word == 0xDD48:
            path += [1, 0, 0, 0]
        elif word == 0xE19F:
            path += [2, 0, 0, 0]
        else:
            second = u16(rom, at + 2)
            path += [0, struct.unpack(">b", bytes([word >> 8]))[0], struct.unpack(">b", bytes([word & 0xFF]))[0],
                     (second >> 8) // 2 << 16 | second & 0xFF]
            at += 2
        at += 2
    ex, ey, ew, eh = frame_box(rom, 0x57C)
    p = [3, -2, 10, 10, 3 << 16, ex, ey, ew, eh]
    return path_kind(rom, BAT, variant, 0x58C, len(sets[2]), 30, p, path)


def gem_kind(rom, variant):
    """Type 1 (code 0x3ACDA): a crystal that walks at 1 px/frame (spawn word 0) or 1.5 (word 1), hits = word + 2. Like the
    stalker, only the helmet attacks hurt it, and it turns at ledges."""
    sets = animations(rom, GEM)
    entry = struct.pack("<BBiiHHhhhhHHHH", GEM, variant, 0x10000, 0x18000, 10, 32, *frame_box(rom, 0xC60), 0, 0,
                        len(sets[7]), len(sets[2]))
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
    entry += struct.pack("<BBiiih", 1 | 4, 0, 0x18000, u32(rom, 0x3C24C), u32(rom, 0x3C252), 0)
    entry += struct.pack("<HHHihhhhhh", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    return entry + params()


def stalker_kind(rom, variant):
    """Type 0 (code 0x3A392): a burning walker that leaves flames on the floor."""
    sets = animations(rom, STALKER)
    # three sets of the colours 1..7, which turn on the walker and its flames (0x3A48E)
    at = u32(rom, 0xA1032 + 0xC * variant)
    path = [u16(rom, at + 2 * i) for i in range(21)]
    entry = struct.pack("<BBiiHHhhhhHHHH", STALKER, variant, 0x8000, 0x10000, 11, 32, *frame_box(rom, 0x658), 0, 0,
                        len(sets[7]), len(sets[2]))
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
    # turns at ledges, cannot be stomped; no timed turns
    entry += struct.pack("<BBiiih", 1 | 4, 0, 0x18000, u32(rom, 0x3C24C), u32(rom, 0x3C252), 0)
    entry += struct.pack("<HHHihhhhhh", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    # a flame at the start of every round of the walk (0x3A542), alive 150 frames, seven at most
    return (entry + params(0, 0, 0, 0, 0, 0, 0, 0, len(sets[1 if variant == 2 else 0]), 150, 7, 0, *frame_box(rom, sets[4][0]))
            + struct.pack(f"<{PATH_WORDS}i", *path, *[0] * (PATH_WORDS - len(path))))


def enemy_kind(rom, kind, variant):
    """One ENMY entry."""
    if kind == HOPPER:
        return hopper_kind(rom, variant)
    if kind == FLYER:
        return flyer_kind(rom, variant)
    if kind == THROWER:
        return thrower_kind(rom, variant)
    if kind == NEST:
        return nest_kind(rom, variant)
    if kind == TURRET:
        return turret_kind(rom, variant)
    if kind == BALL:
        return ball_kind(rom, variant)
    if kind == CHARGER:
        return charger_kind(rom, variant)
    if kind == POUNCER:
        return pouncer_kind(rom, variant)
    if kind == STALWART:
        return stalwart_kind(rom, variant)
    if kind == LEAPER:
        return leaper_kind(rom, variant)
    if kind == PURSUER:
        return pursuer_kind(rom, variant)
    if kind == DRILLER:
        return driller_kind(rom, variant)
    if kind == SHY:
        return shy_kind(rom, variant)
    if kind == SPLITTER:
        return splitter_kind(rom, variant)
    if kind == HURLER:
        return hurler_kind(rom, variant)
    if kind == ARCHER:
        return archer_kind(rom, variant)
    if kind == GUARD:
        return guard_kind(rom, variant)
    if kind == DROPPER:
        return dropper_kind(rom, variant)
    if kind == FACE:
        return face_kind(rom, variant)
    if kind == PILLAR:
        return pillar_kind(rom, variant)
    if kind in HEAD_BOSSES:
        return heads_kind(rom, kind, variant)
    if kind == BOSS_PARTS:  # inert: only its art is used
        entry = struct.pack("<BBiiHHhhhhHHHH", kind, variant, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1)
        entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, 0, 0, 0, 0)
        entry += struct.pack("<BBiiih", 0, 0, 0, 0x4000, 6 << 16, 0)
        entry += struct.pack("<HHHihhhhhh", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
        return entry + params()
    if kind == BOUNDER:
        return bounder_kind(rom, variant)
    if kind == SPIKE:
        return spike_kind(rom, variant)
    if kind == STALKER:
        return stalker_kind(rom, variant)
    if kind == GEM:
        return gem_kind(rom, variant)
    if kind == BAT:
        return bat_kind(rom, variant)
    if kind == AIRSHIP:
        return airship_kind(rom, variant)
    if kind == DRIFTER:
        return drifter_kind(rom, variant)
    sets = animations(rom, kind)
    none = (0, 0, 0, 0)
    if kind == DRAGON:
        step = u32(rom, 0x3CDFE)
        turns = u32(rom, 0x3CE1A)
        entry = struct.pack("<BBiiHHhhhhHHHH", kind, variant, step, u32(rom, 0x3CDEE) + step,
                            u16(rom, 0x3CE14), u16(rom, 0x3CE0E), *frame_box(rom, sets[0][0]),
                            turns & 0xFFFF, turns >> 16, len(animation(rom, 0x3CCE6)), len(sets[2]))
        # attack: first after 300 frames, then every 500; the flame appears 28 pixels ahead
        entry += struct.pack("<HHHhhhhh", u16(rom, 0x3CE62), u16(rom, 0x3CF70), len(sets[4]), 0x1C,
                             *frame_box(rom, sets[4][0]))
        entry += struct.pack("<BBiiihHHHihhhhhh", 0, 0, u32(rom, 0x3CDEE) + step, 0x4000, 24 << 16, 0,
                             0, 0, 0, 0, 0, 0, *none)
        return entry + params()
    step_at, height_at, half_at = (0x3B374, 0x3B346, 0x3B34C) if kind == BITER else (0x3B5FC, 0x3B5CE, 0x3B5D4)
    step = u32(rom, step_at)
    lift = u16(rom, 0x3B668)
    head = sets[5]
    x, y, w, h = frame_box(rom, head[0])
    # HP, speed: +step per level of pace; the head stops the legs for good once hit
    entry = struct.pack("<BBiiHHhhhhHHHH", kind, variant, step, 2 * step, u16(rom, half_at), u16(rom, height_at),
                        x, y - lift, w, h, 0, 0, 5, len(sets[2]))
    entry += struct.pack("<HHHhhhhh", 0, 0, 0, 0, *none)
    # turns at ledges and stops when hit; gravity and fall cap of this walker
    entry += struct.pack("<BBiiih", 3, 0, 3 * step, u32(rom, 0x3C24C), u32(rom, 0x3C252), lift)
    if kind == BITER:
        return entry + struct.pack("<HHHihhhhhh", 0, 0, 0, 0, 0, 0, *none) + params()
    # spits when the head shows frame 0xAF0, one tick into it
    delay = head.index(0xAF0) + 1
    return entry + struct.pack("<HHHihhhhhh", len(head), len(sets[6]), delay, -s16(rom, 0x3B76C) << 16,
                               -s16(rom, 0x3B770), -(lift + 6), *frame_box(rom, sets[4][0])) + params()


def s16(rom, a):
    return struct.unpack_from(">h", rom, a)[0]


def bounder_turn_back(rom, h):
    """Where the armoured hopper (type 29) turns leftwards: 64 px short of the word 0xF93A. The list of spawn states at
    0xF8FE has room for 30 records; in a level with more, the 31st one's state lands on that word (0x31FFC)."""
    table = u32(rom, u32(rom, h["header"] + 24))
    count = u16(rom, table)
    if count == 0xFFFF or (count & 0xFF) <= 30:
        return 32000 - 64
    record = table + 2 + 8 * 30
    mode = rom[record + 1]
    if mode != 0 and mode < 0x80:
        raise ValueError("hopper bound from a counted spawn state is not handled")
    return ((0x8000 if mode else 0) - 64 + 0x8000) % 0x10000 - 0x8000


def enemy_chunk(rom, slots, spawns, turn_back=32000 - 64):
    """The ENMY payload, or None if no spawn of the level has behaviour."""
    kinds = [k for k in ENEMIES if any(s["type"] == k for s in spawns)]
    if not kinds:
        return None
    if any(k in HEAD_BOSSES or k == FACE for k in kinds):
        kinds.append(BOSS_PARTS)
    # a winged dragon that is beaten leaves a dragon on foot (0x3492C -> 0x3CD16), drawn with the graphics it had
    if BAT in kinds and DRAGON not in kinds:
        kinds.append(DRAGON)
    drawn = lambda k: BAT if k == DRAGON and not any(s["type"] == DRAGON for s in spawns) else k
    # player hits without helmet, invulnerability (11 blinks of 6 frames), bounce after a stomp
    head = struct.pack("<HHIH", rom[0xBDB6], 66, (1 << 32) - u32(rom, 0xB6CC), len(kinds))
    entries = [bounder_kind(rom, variant_of(rom, slots, art_of(k)), turn_back) if k == BOUNDER
               else enemy_kind(rom, k, variant_of(rom, slots, art_of(drawn(k)))) for k in kinds]
    # kinds without tables of their own still take the room for them
    entries = [e + bytes(4 * PATH_WORDS) if len(e) == 84 + 4 * PARAMS else e for e in entries]
    return head + b"".join(e + bytes(CUES.get(k, {}).get(cue, 0) for cue in CUE_ORDER) for k, e in zip(kinds, entries))


def spawn_record(s):
    packed = 0
    if s["type"] in ENEMIES:
        hits, pace = enemy_hits_and_pace(s["type"], s["word"])
        packed = (hits - 1) | pace << 6
    # byte 1 of the record: 0 comes back after a while, 1..4 a generator, anything else (0xFF) once only
    mode = 1 + s["byte1"] if s["byte1"] <= 4 else 0
    return struct.pack("<BBhhB", s["type"], packed, s["x"], s["y"], mode)


def art_of(kind):
    """The type whose graphics a kind is drawn with."""
    return PILLAR_HEADS if kind == PILLAR else kind


def enemy_sprites(rom, kind, variant):
    tiles, pal = enemy_graphics(rom, art_of(kind), variant)
    actions = animations(rom, kind)
    # 8: what is thrown off (turret and nest shells, a flying machine's cover, a splitter's leaf, an egg's splash)
    chips = {TURRET: [0x6EC, 0x6F0], NEST: [0x900], AIRSHIP: [0xDD8] + animation(rom, 0x34CD0) + animation(rom, 0x34CAE),
             SPLITTER: [0x9C8],
             BAT: [0x584] * 3 + [0x588] * 3}.get(kind, actions[0][:1])
    # the picture of one thrown away by a charging player (the tests of 0xFA6E)
    thrown = {STALKER: 0x668, GEM: 0xC60, 4: 0x610, 8: 0x5C4, 13: 0x544, 16: 0x954, 17: 0xA00, 19: 0xA38, 20: 0x9A4,
              28: 0xBAC}
    if kind in thrown:
        # a splitter has both: the one thrown away first, what circled above the pair last
        chips = [thrown[kind]] + (chips if kind == SPLITTER else [])
    actions = actions + [chips]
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


def animation_chunk(rom, h, animated):
    """What moves by itself in a level's picture: the four colours that turn in kinds 7 and 8 (0x1222C, every 5 and 8
    frames) and theme 4's tiles, in three groups with their own pace (0x1202A, durations at 0x12226)."""
    period = {7: 5, 8: 8}.get(h["kind"], 0)
    tracks = []
    if animated:
        pictures = [u32(rom, 0x7B044 + 4 * i) + 2 for i in range(4)]
        for first, count, steps in ((0, 6, [(9, 0), (9, 1), (9, 2), (9, 3)]), (6, 5, [(9, 0), (9, 1), (9, 2), (9, 3)]),
                                    (11, 12, list(zip(rom[0x12226:0x1222C], (0, 1, 2, 3, 2, 1))))):
            track = struct.pack("<HH", count, len(steps))
            track += struct.pack(f"<{count}H", *(animated[0x7B0 + first + i] for i in range(count)))
            track += struct.pack(f"<{len(steps)}H", *(ticks for ticks, _ in steps))
            for _, picture in steps:
                at = pictures[picture] + first * 32
                track += bytes(v for b in rom[at:at + count * 32] for v in (b >> 4, b & 15))
            tracks.append(track)
    # The waves of the background: water in theme 9 (64 lines, table 0x3061A) and hot air in theme 5 (16 lines, table
    # 0x30704), from the line given by the first byte at header +20.
    wave = {9: (1, 64, 0x3061A, 128), 5: (2, 16, 0x30704, 64)}.get(h["theme"])
    if not period and not tracks and not wave:
        return None
    data = struct.pack("<BB", period, len(tracks)) + b"".join(tracks)
    if wave:
        kind, lines, table, size = wave
        data += struct.pack("<BHHH", kind, rom[u32(rom, h["header"] + 20)] * 8, lines, size) + rom[table:table + size]
    else:
        data += struct.pack("<B", 0)
    return data


# The sprite tables of the timed traps, in the engine's order (ws::kTrapPictures): the column coming out, its two heads,
# middle and foot, then the pictures of the leaping ball.
TRAP_TABLES = (0x145CA, 0x145D4, 0x145DE, 0x145E8, 0x14602, 0x14624, 0x14636, 0x1465A, 0x14650,
               0x14664, 0x1466E, 0x14678, 0x14682, 0x1468C, 0x14696)


def trap_pieces(rom, table):
    """(dx, top, tile attribute, width, height) of a table's sprites, `top` measured from the table's bottom line."""
    pieces, y = [], 0
    for i in range(u16(rom, table) + 1):
        dx, dy, attr, size = struct.unpack_from(">hhHH", rom, table + 2 + 8 * i)
        y -= dy
        pieces.append((dx, y, attr, ((size >> 10) & 3) + 1, ((size >> 8) & 3) + 1))
    return pieces


def level_effect(rom, h):
    return rom[h["header"] + 3] >> 4


# Platforms outside the block map (0x2366): a list per header number of 12-byte records.
PLATFORM_LISTS, PLATFORM_RECORDS, PLATFORM_SCRIPTS, PLATFORM_WAVE = 0x43A6, 0x2BB6, 0x3602, 0x436E
PLATFORM_TILES = {0: 0x6AE, 2: 0x94, 4: 0x6AE, 6: 0x25A}  # by shape: single row, capped row, column, tiled (0x282E)


def platform_script(rom, at):
    """(legs of (frames, vx, vy), the leg to go back to) of a movement script (read at 0x23EA)."""
    legs, seen = [], {}
    while at not in seen:
        frames = u16(rom, at)
        if frames & 0x8000:
            at = u32(rom, at + 2)
            continue
        seen[at] = len(legs)
        legs.append((frames, s32(rom, at + 2), s32(rom, at + 6)))
        at += 10
    return legs, seen[at]


def platforms(rom, h):
    """The level's platforms as dicts (behaviour 4: a piece made together with the record before it). Records with bit 7 of the shape set run code instead of a script (table 0x40D2):
    0 sinks under a landing and comes back, 4 falls once stood on, 8 rises once stood on, 12 is a row of seven pieces
    waving up and down."""
    at = PLATFORM_RECORDS + s16(rom, PLATFORM_LISTS + 2 * h["index"])
    out = []
    while not rom[at] & 0x80:
        x, y = u16(rom, at), u16(rom, at + 2)
        left, right, top, bottom, kind, size = rom[at + 4:at + 10]
        script = u16(rom, at + 10)
        at += 12
        if not left | right | top | bottom:
            continue  # the empty record that stands for "none"
        shape = kind & 0x7F
        record = dict(x=16 * x, y=16 * y, window=(32 * left, 32 * right, 32 * top, 32 * bottom), shape=shape,
                      width=(size >> 4) + 1, height=(size & 15) + 1, behaviour=0, legs=[], loop=0)
        if not kind & 0x80:
            record["legs"], record["loop"] = platform_script(rom, PLATFORM_SCRIPTS + script)
        elif script < 12:
            record["behaviour"] = 1 + script // 4
        else:
            for i in range(7):
                v = s32(rom, PLATFORM_WAVE + 4 * i)
                out.append(dict(record, x=record["x"] + 16 * i * record["width"], behaviour=4 if i else 0,
                                legs=[(61, 0, v), (121, 0, -v), (121, 0, v)], loop=1))
            continue
        out.append(record)
    return out


def platform_chunk(records, vram, cell):
    """The chunk PLAT and the block pictures it needs: `cell` turns four tile words into a block number."""
    out = struct.pack("<H", len(records))
    for r in records:
        first = PLATFORM_TILES[r["shape"]]
        # a sprite's tiles run down its columns: 2x2 tiles, but 2x4 for the single row (a top and a bottom block)
        if r["shape"] == 0:
            blocks = [cell((t, t + 4, t + 1, t + 5)) for t in (first, first + 2)]
        else:
            blocks = [cell((t, t + 2, t + 1, t + 3)) for t in (first + 4 * i for i in range(3 if r["shape"] in (2, 4) else 1))]
        blocks += blocks[:1] * (3 - len(blocks))
        out += struct.pack("<HHHHHHBBBB3HHH", r["x"], r["y"], *r["window"], r["width"], r["height"], r["shape"],
                           r["behaviour"], *blocks, len(r["legs"]), r["loop"])
        out += b"".join(struct.pack("<Hii", *leg) for leg in r["legs"])
    return out


def tile_pixels(tiles, n):
    """Tile n of a block of 4-bit tiles, as 64 bytes."""
    return [v for byte in tiles[32 * n:32 * n + 32] for v in (byte >> 4, byte & 15)]


def weather_chunk(rom, h):
    """The night, lightning, rain and hail of level effects 2 and 3 (0x6048..0x64B8, set up at 0x14CBA)."""
    theme2 = h["theme"] == 2  # it has rain of its own
    storm = h["theme"] == 7
    night = [u16(rom, u32(rom, 0x7B0C4) + 2 * i) for i in range(8)]
    bolt = [u16(rom, u32(rom, 0x7B0C8) + 2 * i) for i in range(8)]
    near = [u16(rom, u32(rom, 0x7B0C0) + 2 * i) for i in range(15)] if storm else [0] * 15
    # mountains take colour 0 from the first word and 25..31 from the next; elsewhere it is black and the first seven
    sky, far = (night[0], night[1:8]) if storm else (0, night[0:7])
    drops_at = u32(rom, 0x7B0E8 if theme2 else 0x7B0DC)
    drops = [u16(rom, drops_at + 2 * i) for i in range(8)]
    data = struct.pack("<BBH7H15HH7H8H", level_effect(rom, h), storm, sky, *far, *near, bolt[0], *bolt[1:8], *drops)

    # the rain: a plane of 64x32 that repeats every 8 cells each way
    tiles, _ = decompress(rom, u32(rom, 0x7B0E4 if theme2 else 0x7B0D8))
    entries = u32(rom, 0x7B0E0 if theme2 else 0x7B0BC) + 4
    rain = bytearray(64 * 64)
    for row in range(8):
        for column in range(8):
            word = (u16(rom, entries + 16 * row + 2 * column) + 0x380) & 0xFFFF
            pixels = tile_pixels(tiles, (word & 0x7FF) - 0x380)
            line = 16 * ((word >> 13) & 3)
            for y in range(8):
                for x in range(8):
                    v = pixels[(7 - y if word & 0x1000 else y) * 8 + (7 - x if word & 0x800 else x)]
                    rain[(8 * row + y) * 64 + 8 * column + x] = line + v if v else 0

    # hail: six stones of 2x2 tiles, then a splinter of 2x2 and one of 3x3; a sprite's tiles go down, then across
    art, _ = decompress(rom, u32(rom, 0x7B0CC))
    stones, first = bytearray(), 0
    for side in [2] * 7 + [3]:
        picture = bytearray(64 * side * side)
        for t in range(side * side):
            pixels = tile_pixels(art, first + t)
            for y in range(8):
                for x in range(8):
                    picture[((t % side) * 8 + y) * 8 * side + (t // side) * 8 + x] = pixels[8 * y + x]
        stones += picture
        first += side * side
    return data + bytes(rain) + bytes(stones)


def trap_chunk(rom, h):
    """The timed traps of level effect 1 (0x14C36): which list by the level's header number, then what they show."""
    which = {0: 0, 2: 1, 4: 2}.get(h["index"], 3)
    at = u32(rom, 0x14C26 + 4 * which)
    data = struct.pack("<H", u16(rom, at))
    for i in range(u16(rom, at)):
        x, y, word = u16(rom, at + 2 + 6 * i), u16(rom, at + 4 + 6 * i), u16(rom, at + 6 + 6 * i)
        data += struct.pack("<HHBHH", x, y, word >> 15, (word & 0x7FFF) >> 4, u16(rom, 0x14710 + 2 * (word & 15)))

    def stream(at, end):
        tables = []
        while u16(rom, at) != end:
            tables += [TRAP_TABLES.index(0x11934 + u16(rom, at + 2))] * (u16(rom, at) + 1)
            at += 4
        return struct.pack("<H", len(tables)) + bytes(tables)

    data += stream(0x146A0, 0xFFFF) + stream(0x146B6, 0xFFFE)
    # the ball's flight, one (picture, height above its base) per frame (0x146CC)
    at, y = 0x146CC, 0
    path = [(TRAP_TABLES.index(0x11934 + u16(rom, at + 4)), 0)]
    while u16(rom, at) < 0x8000:
        picture = TRAP_TABLES.index(0x11934 + u16(rom, at + 4))
        for _ in range(u16(rom, at)):
            y += s16(rom, at + 2)
            path.append((picture, y))
        at += 6
    data += struct.pack("<H", len(path)) + b"".join(struct.pack("<Bh", *p) for p in path)
    for table in TRAP_TABLES:
        # height, and what the ball's box adds at its top and bottom edges (0x14AE4)
        top = -3 if table == 0x1466E else 3 if table == 0x1468C else 0
        bottom = -7 if table == 0x14664 else 7 if table == 0x14696 else 0
        data += struct.pack("<Hbb", -min(p[1] for p in trap_pieces(rom, table)), top, bottom)
    return data


def trap_sprites(rom):
    """trap.wss: one picture per table. Tiles from 0x983D2 (VRAM 0x5F60), drawn with the level's colour line 1."""
    tiles, _ = decompress(rom, 0x983D2)
    frames = []
    for table in TRAP_TABLES:
        pieces = trap_pieces(rom, table)
        left, top = min(p[0] for p in pieces), min(p[1] for p in pieces)
        width = max(p[0] + 8 * p[3] for p in pieces) - left
        height = max(p[1] + 8 * p[4] for p in pieces) - top
        image = [0] * (width * height)
        for dx, y, attr, w, h in reversed(pieces):  # the first sprite of the list is in front
            for py in range(8 * h):
                for px in range(8 * w):
                    sx = 8 * w - 1 - px if attr & 0x0800 else px
                    sy = 8 * h - 1 - py if attr & 0x1000 else py
                    tile = (attr & 0x7FF) - 0x2FB + sx // 8 * h + sy // 8
                    value = tiles[32 * tile + 4 * (sy % 8) + sx % 8 // 2] >> (0 if sx % 2 else 4) & 15
                    if value:
                        image[(y - top + py) * width + dx - left + px] = value
        frames.append((left, top, width, height, image))
    return pictures_file([(0, 0, 0)] * 16, frames, [[n] for n in range(len(frames))])


def title_screen(rom, variant):
    """title.wsi, the title screen (state 0x2C, 0x1B242): the pictures the game composes in video memory, cut out.
    Its figure and colours are one of three sets (md_intro.py, "variant")."""
    vram = bytearray(0x10000)

    def load(source, to, remap=None):
        data, _ = decompress(rom, source)
        if remap:
            data = bytes(remap[b >> 4] << 4 | remap[b & 15] for b in data)
        vram[to:to + len(data)] = data

    # the routines 0x1B2A4 and 0x1B576; the second remaps the colours of the large figure's tiles
    for source, to in ((0x2A756, 0x1820), (FIGURE_TILES[variant], 0x21E0), (0x2A961, 0x6620), (0x1DA86, 0xFA60),
                       (0x24985, 0x9A60),
                       (0x26036, 0xA360), (0x2A479, 0xA980)):
        load(source, to)
    load(0x22080, 0x6760, rom[0x1B4F4:0x1B504])
    vram[0xF000:0xF040] = rom[0x1B32C:0x1B36C]  # the trade mark sign

    def plane(words, columns, rows, left, top, opaque=False):
        """A picture (left, top, width, height, pixels) from a block of name table words."""
        width, height = 8 * columns, 8 * rows
        pixels = [0] * (width * height)
        for i, word in enumerate(words[:columns * rows]):
            line = 16 * ((word >> 13) & 3)
            for y in range(8):
                for x in range(8):
                    sx, sy = 7 - x if word & 0x0800 else x, 7 - y if word & 0x1000 else y
                    value = vram[32 * (word & 0x7FF) + 4 * sy + sx // 2] >> (0 if sx % 2 else 4) & 15
                    if value:
                        pixels[(i // columns * 8 + y) * width + i % columns * 8 + x] = line + value
        return left, top, width, height, pixels

    def over(back, picture):
        left, top, width, height, pixels = picture
        for i, value in enumerate(pixels):
            if value:
                back[(top + i // width) * 320 + left + i % width] = value

    def words(source, base):
        return enigma(rom, source, base)

    back = [0] * (320 * 224)
    over(back, plane([w for w in words(0x2F840, 0x331) for _ in range(40)], 40, 28, 0, 0))  # one tile a row
    entry = 0x1BFB0 + 6 * 7 * (variant + 1)  # the figure: picture 7, 14 or 21 of the table, at column 21, row 1
    wide, art = u16(rom, entry + 4), words(u32(rom, entry), 0x210F)
    over(back, plane([art[y * wide + x] for y in range(20) for x in range(min(wide, 18))], min(wide, 18), 20, 168, 8))
    text = rom[0x1C78A + 10:rom.index(0xFF, 0x1C78A + 10)]  # "(c) 1992 SEGA" at column 25, row 25
    base = u16(rom, 0x1C78A + 2)
    over(back, plane([base + (0x6D if c == 0x20 else c) - 0x41 for c in text], len(text), 1, 200, 200))
    pictures = [(0, 0, 320, 224, back)]
    for i in range(4):  # the top row is cut at 21 cells (0x1B76E), leaving the figure's feet
        lettering = words(u32(rom, 0x1B70A + 4 * i), 0x433B)
        lettering[21:29] = [0] * 8
        pictures.append(plane(lettering, 29, 7, 40, 144))

    ptrs, _, _, _ = load_streamed_frames(rom)

    def sprite(frame_id, x, y, tile):
        """A frame whose tiles are in video memory, drawn with colour line 2 at object position x, y."""
        record = ptrs[frame_id // 4]
        x_off, y_off = struct.unpack_from(">bb", rom, record + 2)
        width, height = u16(rom, record + 4), u16(rom, record + 6)
        pixels, at = [0] * (width * height), tile + u16(rom, record)
        for ox, oy, columns, rows in pieces_for(width, height):
            for py in range(8 * rows):
                for px in range(8 * columns):
                    value = vram[32 * (at + px // 8 * rows + py // 8) + 4 * (py % 8) + px % 8 // 2]
                    value = value >> (0 if px % 2 else 4) & 15
                    if value and ox + px < width and oy + py < height:
                        pixels[(oy + py) * width + ox + px] = 32 + value
            at += columns * rows
        return x - x_off, y + y_off - height, width, height, pixels

    pictures.append(sprite(0x1204, 0x2E, 0xA5, 0x4D3))  # "KID"
    pictures.append(sprite(0x10A8, 0x10C, 0x94, 0x4BD))  # the trade mark sign
    pictures.append(plane(words(0x2EAAE, 0x451B), 13, 5, 32, 32))  # the menu's box
    pictures.append(sprite(0x1250, 0x28, 0x30, 0x54B))  # its cursor, on the first item
    # the sparkle's four drawings (animation 0x1B68A), at the first of its two places
    pictures += [sprite(frame_id, 0x2E, 0x8C, 0x54C) for frame_id in (0x1260, 0x1264, 0x1258, 0x125C)]

    data = b"WSTI" + struct.pack("<H", 1)
    colours = [u16(rom, 0x1C400 + 2 * i) if i < 51 else 0 for i in range(64)]  # 51 are loaded (0x1C4B2)
    if variant:
        source = (0x1C466, 0x1C48C)[variant - 1]
        colours[13:32] = [u16(rom, source + 2 * i) for i in range(19)]
    for word in colours:
        data += bytes(md_color(word)[:3])
    data += struct.pack("<H", len(pictures))
    for left, top, width, height, pixels in pictures:
        data += struct.pack("<hhHH", left, top, width, height) + bytes(pixels)
    return data


def pause_menu(rom):
    """pause.wsi, the menu start opens in a level (0x6874): the box with "restart round", the box with "give up" (the
    last life) and the cursor. Its letters are the 25 tiles at 0x6552, loaded as tiles 0x676 on."""
    def tiles_of(words, columns):
        width, height = 8 * columns, 8 * (len(words) // columns)
        pixels = bytearray(width * height)
        for i, word in enumerate(words):
            at = 0x6554 + 32 * ((word & 0x7FF) - 0x676)
            for y in range(8):
                for x in range(8):
                    sx, sy = 7 - x if word & 0x0800 else x, 7 - y if word & 0x1000 else y
                    pixels[(i // columns * 8 + y) * width + i % columns * 8 + x] = (
                        rom[at + 4 * sy + sx // 2] >> (0 if sx % 2 else 4) & 15)
        return width, height, pixels

    pictures = []
    for table in (0x6D84, 0x6CE4):
        words = [u16(rom, table + 2 * i) for i in range(5 * 16)]
        words[16 + 1] = words[2 * 16 + 1]  # the cursor is a picture of its own
        pictures.append(tiles_of(words, 16))
    pictures.append(tiles_of([0x867C], 1))
    data = b"WSPA" + struct.pack("<H", 1)
    for i in range(64):  # the letters use colour 1 (the ground of the box) and 15
        data += bytes((255, 255, 255) if i == 15 else (0, 0, 0))
    data += struct.pack("<H", len(pictures))
    for width, height, pixels in pictures:
        data += struct.pack("<hhHH", 0, 0, width, height) + bytes(pixels)
    return data


def music(rom, h):
    """The level's sequence and tempo (0x11FF2, 0x7E14): by its kind, or those of the levels flagged in the header."""
    if rom[h["header"] + 2] & 0x80:  # the advancing wall (0x11FF2)
        return struct.pack("<BB", 9, rom[0x7ECC + 0x0B])
    return struct.pack("<BB", rom[0x1201E + h["kind"]], rom[0x7ECC + h["kind"]])


def wall_chunk(rom, h):
    """The advancing wall of a level whose header has bit 7 of byte 2 set (0x1409A, 0x5E02): the side it comes from
    (1 left, 2 right: bit 6) and four pictures of 48x48 pixels, each four 3x3 sprites of the block at 0x13AA4."""
    tiles, _ = decompress(rom, 0x13AA4)
    out = struct.pack("<B", 2 if rom[h["header"] + 2] & 0x40 else 1)
    for frame in range(4):
        picture = bytearray(48 * 48)
        for part, (left, top) in enumerate(((0, 0), (0, 24), (24, 0), (24, 24))):
            first = 36 * frame + 9 * part
            for y in range(24):
                for x in range(24):
                    byte = tiles[32 * (first + x // 8 * 3 + y // 8) + 4 * (y % 8) + x % 8 // 2]
                    picture[48 * (top + y) + left + x] = byte >> (0 if x % 2 else 4) & 15
        out += bytes(picture)
    return out


def behaviour(word):
    """What a map word does when hit: 0 nothing, 1 breakable, 2 prize, 3 rubber, 4 ice, 5 riser, 6 grower,
    7 slider,
    8 crumbling, 9 spiked, 10 countdown (docs/public/RESEARCH.md)."""
    if word & 0x8000 and (word >> 12) & 7 == 6:
        return {0: 1, 1: 2, 6: 3, 2: 4, 7: 5, 9: 6, 5: 7, 10: 8, 12: 9, 11: 10}.get((word >> 8) & 15, 0)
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


# Themes whose background is stored as compressed name tables; the others are maps stamped from pieces.
PACKED_THEMES = (3, 5, 7, 9)


def packed_rows(rom, h, height):
    """The name table words of a packed theme (0x128BA, 0x303BA): three Enigma streams of 28 rows of 32 words (and a
    patch of the third for theme 7), put together as 64-wide rows by the list the level header points at."""
    theme, streams = h["theme"], u32(rom, u32(rom, 0x7B038) + 4 * h["theme"])
    base = 0x780 if theme == 9 else 0x2780
    bases = [base, base, 0x7C0 if theme == 3 else base]
    size = 28 * 32  # words
    buffer = []
    for i in range(3):
        words = enigma(rom, u32(rom, streams + 4 * i), bases[i])[:size]
        buffer += words + [0] * (size - len(words))
    if theme == 7:
        variant = rom[h["header"] + 3] >> 4 in (2, 3)
        words = enigma(rom, u32(rom, streams + (16 if variant else 12)), 0x27E5 if variant else 0x7E5)
        at = 2 * size + 0x340 // 2
        buffer[at:at + len(words)] = words[:len(buffer) - at]
    rows = u32(rom, h["header"] + 20) + (2 if theme == 5 else 1)
    out = []
    for r in range(height):
        v = rom[rows + r]
        left = v * 32 if v < 28 else size + v * 32
        right = size + v * 32
        row = [buffer[at:at + 32] for at in (left, right)]
        out += [w for half in row for w in half + [0] * (32 - len(half))]
    return out


def background(rom, h, cell):
    """The BGND payload: the layer behind the blocks, a quarter of the level plus a screen high; each of its rows
    scrolls at its own speed (band list of 0x7B040, 0x3043C). Most themes stamp a map out of pieces (0x1280A); the
    others repeat 512 pixels of compressed rows."""
    height = h["height"] * 2 // 4 + 21
    if h["theme"] in PACKED_THEMES:
        words = packed_rows(rom, h, height)
        translated = {w: cell(w) for w in set(words)}
        return (struct.pack("<HH", 64, height) + struct.pack(f"<{len(words)}H", *(translated[w] for w in words))
                + bytes(row_speeds(rom, h, height)))
    width = h["width"] * 2 // 4 + 30
    at, origin_x, origin_y = u32(rom, h["header"] + 20), 0, 0
    if u16(rom, at) == 0x8000:
        origin_x, origin_y = s16(rom, at + 2), s16(rom, at + 4)
        at = u32(rom, at + 6)
    stamped = bytearray(width * height)
    pieces = u32(rom, u32(rom, 0x7B038) + 4 * h["theme"])
    while s16(rom, at) >= 0:
        piece = u32(rom, pieces + 4 * s16(rom, at))
        left, top = s16(rom, at + 2) - origin_x, s16(rom, at + 4) - origin_y
        at += 6
        columns, rows = u16(rom, piece), u16(rom, piece + 2)
        for y in range(rows):
            for x in range(columns):
                if 0 <= left + x < width and 0 <= top + y < height:
                    stamped[(top + y) * width + left + x] = rom[piece + 4 + y * columns + x]
    # byte -> name table word (0x309B8)
    words = {b: cell(u16(rom, 0x309B8 + 2 * b)) for b in set(stamped)}
    return (struct.pack("<HH", width, height) + struct.pack(f"<{width * height}H", *(words[b] for b in stamped))
            + bytes(row_speeds(rom, h, height)))


def row_speeds(rom, h, height):
    """Sixteenths of the camera each row moves by: band n of the game moves by n - 2; bands 0 and 1 are the drifting ones."""
    band = rom[u32(rom, 0x4033E) + h["level"]]
    at = u32(rom, u32(rom, 0x7B040) + 4 * band)
    speeds = []
    while len(speeds) < height and rom[at + len(speeds)] != 0xFF:
        index = rom[at + len(speeds)] >> 3
        # 17 and 18: an eighth, and drifting on its own by 1 and 1/2 pixel a frame
        speeds.append(17 + index if index < 2 else min(index - 2, 16))
    return speeds + [speeds[-1] if speeds else 0] * (height - len(speeds))


# The pick-ups (kinds 2..10 of 0x102F0): the streamed frame and colour table of each helmet, 1..9.
HELMET_ITEMS = [(0x138, 0xA0B1A), (0x3A4, 0xA0D8E), (0x2D4, 0xA0CBA), (0x340, 0xA0D2A), (0x498, 0xA0E16),
                (0x4BC, 0xA0EA6), (0x25C, 0xA0C0A), (0xB8, 0xA0A9A), (0x19C, 0xA0B7A)]
# Helmets per file: each file's colours must fit one palette line (15 colours).
HELMET_GROUPS = (("items_a", range(0, 4)), ("items_b", range(4, 9)))


def pictures_file(palette, frames, actions):
    """A .wss file from (left, top, width, height, pixels) frames and one list of frame numbers per action."""
    data = b"WSLS" + struct.pack("<HH", 1, 0) + bytes(c for colour in palette for c in colour[:3])
    data += struct.pack("<H", len(frames))
    for left, top, w, h, pixels in frames:
        data += struct.pack("<hhHH", left, top, w, h) + bytes(pixels)
    for a in actions:
        data += struct.pack(f"<{len(a) + 1}H", len(a), *a)
    return data


def over_sprites(rom):
    """over.wss, the lettering of the game over screen (0xD052): "GAME", "OVER", "CONTINUE", "SCORE" and the digits
    (table 0xC550), with colour line 2 as the screen loads it (0xD02A)."""
    tiles, _ = decompress(rom, u32(rom, 0xA1A52))
    ptrs = load_streamed_frames(rom)[0]
    frames = []
    for frame_id in [0x0F0C, 0x0F10, 0x0EF8, 0x0F2C] + [u16(rom, 0xC550 + 2 * i) for i in range(10)]:
        record = ptrs[frame_id // 4]
        x_off, y_off = struct.unpack_from(">bb", rom, record + 2)
        width, height = u16(rom, record + 4), u16(rom, record + 6)
        pixels, at = [0] * (width * height), 32 * u16(rom, record)
        for ox, oy, columns, rows in pieces_for(width, height):
            for y in range(8 * rows):
                for x in range(8 * columns):
                    value = tiles[at + 32 * (x // 8 * rows + y // 8) + 4 * (y % 8) + x % 8 // 2]
                    value = value >> (0 if x % 2 else 4) & 15
                    if value and ox + x < width and oy + y < height:
                        pixels[(oy + y) * width + ox + x] = value
            at += 32 * columns * rows
        frames.append((-x_off, y_off - height, width, height, pixels))
    palette = [(0, 0, 0)] + [md_color(u16(rom, 0xD02A + 2 * i)) for i in range(15)]
    return pictures_file(palette, frames, [list(range(len(frames)))])


def item_sprites(rom):
    """{file name: .wss} of the pick-ups. items.wss is drawn with line 0 of the level's palette, the helmet files
    with palette lines of their own. Actions of items.wss: diamond, bonuses 11..13, the digits "1" and "0" of the
    score burst, the small diamond of the diamond burst."""
    frames, actions = [], []

    def picture(record, data, at):
        """A frame record that points at tiles elsewhere (tile, x, y, width, height), its tiles read from data[at:]."""
        x_off, y_off = struct.unpack_from(">bb", rom, record + 2)
        w, h = u16(rom, record + 4), u16(rom, record + 6)
        rows = (h + 7) // 8  # the tiles of a hardware sprite run down its columns
        pixels = [data[at + 32 * (x // 8 * rows + y // 8) + 4 * (y % 8) + x % 8 // 2] >> (0 if x % 2 else 4) & 15
                  for y in range(h) for x in range(w)]
        frames.append((-x_off, y_off - h, w, h, pixels))
        return len(frames) - 1

    # tiles of the static records come from the block loaded to VRAM 0xD740
    block, _ = decompress(rom, u32(rom, 0x7B03C))
    ptrs, streamed, _, _ = load_streamed_frames(rom)

    def static(frame_id):
        record = ptrs[frame_id // 4]
        return picture(record, block, u16(rom, record) * 32 - 0xD740)

    def diamond(frame_id, step):
        """The diamonds' tiles are rewritten by the interrupt (0x5D4A): 0xDD40 from the list at 0x7B0AC, 6 ticks each."""
        record = ptrs[frame_id // 4]
        return picture(record, rom, u32(rom, 0x7B0AC + 4 * step) + 2 + u16(rom, record) * 32 - 0xDD40)

    actions.append([n for step in range(4) for n in [diamond(0x1064, step)] * 6])
    # bonuses: their tiles are copied from the ROM by the interrupt, (ticks, offset) pairs picking from a list
    for frame_id, steps, table in ((0x1130, 0x4570, 0x457A), (0x1124, 0x45C4, 0x45CE), (0x1128, 0x4506, 0x451C)):
        ticks, seen, at = [], {}, steps
        while rom[at] != 0xFF:
            source = u32(rom, table + rom[at + 1])
            if source not in seen:
                seen[source] = picture(ptrs[frame_id // 4], rom, source)
            ticks += [seen[source]] * rom[at]
            at += 2
        actions.append(ticks)
    actions += [[static(f)] for f in (0x11B0, 0x11AC)]
    actions.append([n for step in range(4) for n in [diamond(0x11A8, step)] * 6])
    # the two pictures of a vanishing timed block: 16x16 sprites of tiles 0x24A and 0x24E (loaded at VRAM 0x4400)
    shared, _ = decompress(rom, u32(rom, 0x7B034))
    for tile in (0x24A, 0x24E):
        at = tile * 32 - 0x4400
        frames.append((0, 0, 16, 16, [shared[at + 32 * (x // 8 * 2 + y // 8) + 4 * (y % 8) + x % 8 // 2]
                                      >> (0 if x % 2 else 4) & 15 for y in range(16) for x in range(16)]))
        actions.append([len(frames) - 1])
    # the shards of a ice block, in the order up, right, down, left (0xEDFA): tiles 0x295 and 0x296, flipped
    for tile, left, top, flip_x, flip_y in ((0x295, -4, -8, False, False), (0x296, 0, -4, True, False),
                                            (0x295, -4, 0, False, True), (0x296, -8, -4, False, False)):
        at = tile * 32 - 0x4400
        pixels = [shared[at + 4 * (7 - y if flip_y else y) + (7 - x if flip_x else x) // 2]
                  >> (0 if (7 - x if flip_x else x) % 2 else 4) & 15 for y in range(8) for x in range(8)]
        frames.append((left, top, 8, 8, pixels))
        actions.append([len(frames) - 1])
    # 13..17: the piece left of a crumbled block, and a countdown block's copy, digits, flash and lid; all from the
    # tiles of the block at VRAM 0x4400 (tile 0x220), placed from their top left corner
    def plain(tile, width, height, left=0, top=0):
        at = (tile - 0x220) * 32
        rows = height // 8
        pixels = [shared[at + 32 * (x // 8 * rows + y // 8) + 4 * (y % 8) + x % 8 // 2] >> (0 if x % 2 else 4) & 15
                  for y in range(height) for x in range(width)]
        frames.append((left, top, width, height, pixels))
        return len(frames) - 1

    actions.append([plain(0x294, 8, 8)])
    actions.append([plain(0x2BF, 16, 16)])
    actions.append([plain(0x2C5 + i, 8, 8) for i in range(10)])
    actions.append([plain(0x2CF + 9 * i, 24, 24, -12, -12) for i in range(4)])
    actions.append([plain(0x2C3, 16, 8)])

    # 18..21: what helmets 5 and 4 send out. Their tiles are loaded with every level: the skull's two pictures from
    # 0x129CE, the wave's and the beam's from the block at 0x12D70 (VRAM 0xCEC0, tile 0x676).
    power, _ = decompress(rom, 0x12D70)

    def sprite(data, at, wide, high):
        """Rows of the pixels of a hardware sprite of wide x high tiles; its tiles run down its columns."""
        return [[data[at + 32 * (x // 8 * high + y // 8) + 4 * (y % 8) + x % 8 // 2] >> (0 if x % 2 else 4) & 15
                 for x in range(wide * 8)] for y in range(high * 8)]

    def put(rows, left, top):
        frames.append((left, top, len(rows[0]), len(rows), [v for row in rows for v in row]))
        return len(frames) - 1

    # the skull, offsets as records 0x49C and 0x4A0 give them: (x 6, y 4, height 14) and (6, 7, 16)
    actions.append([put(sprite(rom, 0x12A08, 2, 2), -6, -10), put(sprite(rom, 0x12A8C, 2, 2), -6, -9)])
    # the wave: top, middle and upside-down top, 2, 3 and 4 tiles wide, ending at the position
    wave = []
    for wide in (2, 3, 4):
        top = sprite(power, (0x68E - 0x676) * 32, wide, 1)
        middle = sprite(power, (0x692 - 0x676) * 32, wide, 1)
        wave += [put(rows, -8 * wide, 0) for rows in (top, middle, top[::-1])]
    actions.append(wave)

    def beam(tile, wide, high):
        return sprite(power, (tile - 0x676) * 32, wide, high)

    # the beam's first four frames (tables 0xE570..0xE5FA): pieces (y, size, tile, x, upside down), put together
    starts = []
    for table in (0xE570, 0xE596, 0xE5C4, 0xE5FA):
        pieces, at = [], table
        while u16(rom, at) != 0x8000:
            y, size, word, x = struct.unpack_from(">hHHh", rom, at)
            wide, high = (size >> 10 & 3) + 1, (size >> 8 & 3) + 1
            rows = beam(word & 0x7FF, wide, high)
            pieces.append((x, y, rows[::-1] if word & 0x1000 else rows))
            at += 8
        left, top = min(p[0] for p in pieces), min(p[1] for p in pieces)
        width = max(x + len(r[0]) for x, _, r in pieces) - left
        height = max(y + len(r) for _, y, r in pieces) - top
        canvas = [[0] * width for _ in range(height)]
        for x, y, rows in pieces:
            for dy, row in enumerate(rows):
                for dx, v in enumerate(row):
                    if v:
                        canvas[y - top + dy][x - left + dx] = v
        starts.append(put(canvas, left, top))
    actions.append(starts)
    cap = beam(0x676, 4, 2)
    actions.append([put(rows, 0, 0) for rows in (cap, beam(0x67E, 4, 4), cap[::-1])])
    # 22..24: a block breaking (0x10E86, 0x10F44): what stays of it for a moment (a rock one, an ice one) and the
    # fragment thrown off (0x292E)
    actions.append([plain(0x224, 16, 16)])
    actions.append([plain(0x241, 16, 16)])
    actions.append([plain(0x228, 8, 8)])
    # 25, 26: the goal flag (0xBFA6). Frame 0x1140 is the cloth: six pictures of 20 tiles, copied over 0x69A in turn, six
    # frames each (0x4640, table 0x465A). Frame 0x112C is the foot of the pole, tiles 0x696 (at 0x12BA4).
    record = ptrs[0x1140 // 4]
    cloth = [picture(record, rom, 0x4C92 + 0x280 * i) for i in range(6)]
    actions.append([n for n in cloth for _ in range(6)])
    actions.append([picture(ptrs[0x112C // 4], rom, 0x12BA4)])
    # The diamond power's gems (0x4020E): seven sizes of the animated tiles 0x6EA.., centred on size pixels from their
    # top left, four pictures of each; then the hit point and the life its gifts circle.
    GEM_TILES = ((0x6EA, 8), (0x6EB, 8), (0x6EC, 8), (0x6ED, 8), (0x6EE, 16), (0x6F2, 16), (0x6F6, 16))
    gems = []
    for step in range(4):
        for size, (tile, side) in enumerate(GEM_TILES):
            at = u32(rom, 0x7B0AC + 4 * step) + 2 + tile * 32 - 0xDD40
            rows = side // 8
            pixels = [rom[at + 32 * (x // 8 * rows + y // 8) + 4 * (y % 8) + x % 8 // 2] >> (0 if x % 2 else 4) & 15
                      for y in range(side) for x in range(side)]
            frames.append((-size, -size, side, side, pixels))
            gems.append(len(frames) - 1)
    actions.append(gems)
    # Their tiles are the status bar's, rewritten as the game runs: a hit point from 0x12C3C, then the turning life
    # tick by tick (the pairs at 0x4570).
    def icon(at, side, size):
        rows = side // 8
        frames.append((-size, -size, side, side,
                       [rom[at + 32 * (x // 8 * rows + y // 8) + 4 * (y % 8) + x % 8 // 2] >> (0 if x % 2 else 4) & 15
                        for y in range(side) for x in range(side)]))
        return len(frames) - 1

    lives = [icon(u32(rom, 0x457A + 4 * i), 16, 7) for i in range(3)]
    gifts, at = [icon(0x12C3C, 8, 8)], 0x4570
    while rom[at] != 0xFF:
        gifts += [lives[rom[at + 1] // 4]] * rom[at]
        at += 2
    actions.append(gifts)
    grey = [(i * 17, i * 17, i * 17) for i in range(16)]
    files = {"items": pictures_file(grey, frames, actions)}

    by_record = {ptrs[fid // 4]: f for fid, f in streamed.items()}
    for name, group in HELMET_GROUPS:
        palette, frames = [(0, 0, 0)], []
        for i in group:
            frame_id, table = HELMET_ITEMS[i]
            own = [tuple(c[:3]) for c in set_palette(rom, ptrs, frame_id)]
            colours = u32(rom, table)
            own[13:16] = [md_color(u16(rom, colours + 2 * k))[:3] for k in range(3)]
            f = by_record[ptrs[frame_id // 4]]
            remap = {0: 0}
            for v in sorted(set(f["img"]) - {0}):
                if own[v] not in palette[1:]:  # entry 0 is see-through, even where black is a colour of the picture
                    palette.append(own[v])
                remap[v] = palette.index(own[v], 1)
            frames.append((-f["x_off"], f["y_off"] - f["height"], f["w"], f["h"], [remap[v] for v in f["img"]]))
        if len(palette) > 16:
            raise ValueError("helmet colours do not fit a palette line")
        files[name] = pictures_file(palette + [(0, 0, 0)] * (16 - len(palette)), frames,
                                    [[n] for n in range(len(frames))])
    return files


def hud(rom):
    """hud.wss, the status bar (0x1427C, 0xBD0A-0xBFA4): 8x8 pictures 0..9, colon, "x", a hit point and a lost one; then
    the 16x16 pictures of the lives (0x4590) and of the diamonds (0x5D4A). All in the level's first colour line.
    Animation 0 is the lives' picture tick by tick, animation 1 the diamonds'."""
    block, _ = decompress(rom, u32(rom, 0x7B03C))

    def picture16(tiles, at, size):
        def pixel(x, y):
            tile = x // 8 * (size // 8) + y // 8
            return tiles[at + 32 * tile + 4 * (y % 8) + x % 8 // 2] >> (0 if x % 2 else 4) & 15
        return (0, 0, size, size, [pixel(x, y) for y in range(size) for x in range(size)])

    frames = [picture16(block, (0x6BA + i) * 32 - 0xD740, 8) for i in range(12)]
    frames += [picture16(rom, 0x12C3C + 32 * i, 8) for i in (0, 2)]
    frames += [picture16(rom, u32(rom, 0x457A + 4 * i), 16) for i in range(3)]
    frames += [picture16(rom, u32(rom, 0x7B0AC + 4 * step) + 2 + 0x6F2 * 32 - 0xDD40, 16) for step in range(4)]
    lives, at = [], 0x4570  # (ticks, picture) pairs
    while rom[at] != 0xFF:
        lives += [14 + rom[at + 1] // 4] * rom[at]
        at += 2
    diamonds = [17 + step for step in range(4) for _ in range(6)]
    return pictures_file([(0, 0, 0)] * 16, frames, [lives, diamonds])


def sound(rom):
    """sound.wsa: the four banks the driver is given (the immediate operands at 0xE14E4) and its two pitch tables, found
    in the program it loads (0xE13E8) at its addresses 0x0DBC and 0x0DD6."""
    starts = [u32(rom, at) for at in (0xE14E6, 0xE14F0, 0xE14FA, 0xE1504)]
    program = u32(rom, 0xE13EA)
    data = b"WSAU" + struct.pack("<H", 1)
    for start, end in zip(starts, starts[1:] + [program]):
        data += struct.pack("<I", end - start) + rom[start:end]
    for at, count in ((0x0DBC, 13), (0x0DD6, 64)):
        data += bytes(rom[program + at + i] for i in range(2 * count))
    return data


def tally(rom):
    """tally.wst, the screen at the end of a level (0xC048, 0xD468): the 16x16 blocks of the plan (tiles at 0xCAB2, the
    six kinds at 0xC2C2), their colours (0xD00C), the words (tiles at [0xA1A52]) and digits (ids at 0xC550) and each
    level's path bonus and time to beat (0xD8E8, 0xD934)."""
    plan, _ = decompress(rom, 0xCAB2)
    art, _ = decompress(rom, u32(rom, 0xA1A52))
    ptrs, _, _, _ = load_streamed_frames(rom)
    data = b"WSTL" + struct.pack("<H", 3)
    data += bytes(c for i in range(15) for c in md_color(u16(rom, 0xD00C + 2 * i))[:3])

    def pixel(tiles, at, x, y):
        return tiles[at + 4 * y + x // 2] >> (0 if x % 2 else 4) & 15

    # empty, the two slopes, solid, spikes, special; four tiles each, top row first
    for kind in range(6):
        words = [u16(rom, 0xC2C2 + 8 * kind + 2 * i) for i in range(4)]
        data += bytes(pixel(plan, ((words[y // 8 * 2 + x // 8] & 0x7FF) - 0x409) * 32, x % 8, y % 8)
                      for y in range(16) for x in range(16))
    # the room behind the plan (0xC136..0xC19A): tiles at 0xC65A, an Enigma map of 40x28 at 0xCC0E, the plan's colours
    screen = Screen(rom)
    screen.load(0xC65A, 0x2FB * 32)
    left, top, width, height, pixels = screen.plane(screen.map(0xCC0E, 0x2FB, 40, 28))
    room = bytearray(320 * 224)
    for y in range(height):
        room[(top + y) * 320 + left:(top + y) * 320 + left + width] = pixels[y * width:(y + 1) * width]
    data += room
    words = (0xEF4, 0xEF8, 0xF18, 0xF1C, 0xF24, 0xF2C, 0xF30, 0xF3C, 0xF44, 0xF4C)
    # the last one is "EXTRA LIFE", which flies round when the count earns a life (0xD7BA)
    ids = list(words) + [u16(rom, 0xC550 + 2 * d) for d in range(10)] + [0xF00]
    data += struct.pack("<H", len(ids))
    for frame_id in ids:
        record = ptrs[frame_id // 4]
        x_off, y_off = struct.unpack_from(">bb", rom, record + 2)
        w, h = u16(rom, record + 4), u16(rom, record + 6)
        rows = (h + 7) // 8
        at = u16(rom, record) * 32
        data += struct.pack("<hhHH", -x_off, y_off - h, w, h)
        data += bytes(pixel(art, at + 32 * (x // 8 * rows + y // 8), x % 8, y % 8) for y in range(h) for x in range(w))
    data += struct.pack("<H", 0x49)
    data += bytes(v for level in range(0x49) for v in (rom[0xD8E8 + level], rom[0xD934 + level]))
    return data


def cards(rom):
    """cards.wsc, the cards between levels (state 8, 0x19AA8): a picture for each level kind (art, Enigma map and size
    in tables at 0x19A7C, 0x155A8 and 0x19C32), the letters (art 0x19C68, frame ids at 0x1AC2A) and, for each level,
    where the letters of its name come to rest (table 0x1A842)."""
    def colours(at):
        return bytes(c for k in range(16) for c in md_color(u16(rom, at + 2 * k))[:3])

    letter_colours = colours(0x19C48)
    pictures = []
    for kind in range(11):
        pixels = bytearray(320 * 224)
        palette = bytes(48)
        if kind:
            art, _ = decompress(rom, u32(rom, 0x19A7C + 4 * kind))
            w, h = rom[0x19C32 + 2 * kind], rom[0x19C33 + 2 * kind]
            cells = enigma(rom, u32(rom, 0x155A8 + 4 * kind), 0x2FB)
            left, top = (40 - w) // 2, (28 - h) // 2
            for cy in range(28):
                for cx in range(40):
                    inside = left <= cx < left + w and top <= cy < top + h
                    word = cells[(cy - top) * w + cx - left] if inside else 0x2FB
                    at = ((word & 0x7FF) - 0x2FB) * 32
                    for y in range(8):
                        for x in range(8):
                            sx, sy = 7 - x if word & 0x800 else x, 7 - y if word & 0x1000 else y
                            byte = art[at + 4 * sy + sx // 2] if 0 <= at < len(art) else 0
                            pixels[(cy * 8 + y) * 320 + cx * 8 + x] = byte >> (0 if sx % 2 else 4) & 15
            palette = colours(u32(rom, 0x14FAE + 4 * kind))
        pictures.append(palette + letter_colours + bytes(pixels))

    letters, _ = decompress(rom, 0x19C68)
    ptrs = load_streamed_frames(rom)[0]
    glyphs, numbers = [], {}

    def glyph(c):
        if c not in numbers:
            record = ptrs[u16(rom, 0x1AC2A + 2 * c) // 4]
            x_off, y_off = struct.unpack_from(">bb", rom, record + 2)
            w, h = u16(rom, record + 4), u16(rom, record + 6)
            rows, at = (h + 7) // 8, u16(rom, record) * 32
            pixels = bytes(letters[at + 32 * (x // 8 * rows + y // 8) + 4 * (y % 8) + x % 8 // 2]
                           >> (0 if x % 2 else 4) & 15 for y in range(h) for x in range(w))
            numbers[c] = len(glyphs)
            glyphs.append(struct.pack("<hhHH", -x_off, y_off - h, w, h) + pixels)
        return numbers[c]

    levels = []
    for level in range(LEVEL_COUNT):
        entry = 0x1A842 + 10 * min(level, 0x49)
        text, places, acts = u32(rom, entry), u32(rom, entry + 4), u16(rom, entry + 8)
        placed = []

        def place():
            nonlocal places
            x, y = u16(rom, places), u16(rom, places + 2)
            places += 4
            return x, y

        x, y = place()
        while rom[text] != 0xFF:
            byte = rom[text]
            text += 1
            if byte == 0:
                x, y = place()
                continue
            if byte == 0x84:  # a space
                x += 16
                continue
            c = (byte - 0x61) & 0xFF
            placed.append((glyph(c), x, y - 8 if c == 0x22 else y))
            x += {8: 8, 0x1B: 0x28, 0x1C: 0x20, 0x1D: 0x18, 0x1E: 0x18, 0x22: 8}.get(c, 16)
        if acts:  # the act number, in strokes
            x, y = place()
            placed += [(glyph(26), x + 16 * k, y) for k in range(acts)]
        kind = parse_header(rom, level)["kind"] & 15
        levels.append(struct.pack("<BB", kind, len(placed)) + b"".join(struct.pack("<Bhh", *p) for p in placed))

    # "PLAYER", "1" and "2", shown when two play (0x1AD80, codes 0x80..0x82)
    player = [glyph(31), glyph(32), glyph(33)]

    return (b"WSCD" + struct.pack("<HH", 2, len(pictures)) + b"".join(pictures) +
            struct.pack("<H", len(glyphs)) + b"".join(glyphs) + struct.pack("<H", len(levels)) + b"".join(levels) +
            bytes(player))


def convert(rom, level):
    """Returns (file bytes, number of cells whose collision class is not understood)."""
    h = parse_header(rom, level)
    blocks, _ = block_map(rom, h)
    revealed, contents = {}, {}
    words, objects = map_words(rom, h, blocks, revealed, contents)
    attributes = u32(rom, u32(rom, 0x7B030) + 4 * h["kind"])
    vram = load_vram(rom, h)
    table = u32(rom, u32(rom, 0x7B020) + 4 * h["kind"])
    special = u32(rom, 0x7B024)

    tiles = [bytes(64)]  # tile 0 is fully transparent
    tile_ids = {tiles[0]: 0}
    out_blocks, block_ids = [], {}

    def unpacked(data):
        return bytes(v for b in data for v in (b >> 4, b & 15))

    # Theme 4 animates 23 tiles of its own (0x1202A): four pictures of them, uncompressed, from [0x7B044..0x7B050].
    animated = {}  # VRAM tile -> the id set aside for it
    if h["theme"] == 4 and h["kind"] not in (7, 8):
        first = u32(rom, 0x7B044) + 2
        vram[0xF600:0xF600 + 23 * 32] = rom[first:first + 23 * 32]
        for slot in range(0x7B0, 0x7B0 + 23):
            animated[slot] = len(tiles)
            tiles.append(unpacked(vram[slot * 32:slot * 32 + 32]))

    def cell(word):
        if word & 0x7FF in animated:
            return (word & 0xF800) | animated[word & 0x7FF]
        at = (word & 0x7FF) * 32
        pixels = unpacked(vram[at:at + 32])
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

    def picture(tile_words):
        cells = tuple(cell(t) for t in tile_words)
        if cells not in block_ids:
            block_ids[cells] = len(out_blocks)
            out_blocks.append(cells)
        return block_ids[cells]

    level_map = [block_of(w) for w in words]
    used_block = block_of(0xE001)  # a spent prize becomes a breakable rock
    second_block = block_of(0xE102)  # a two-hit prize looks like this after its first hit
    empty_block = block_of(0)  # a cell with nothing in it, where a growing block can put copies
    spikes = []  # five stages of spikes, each up, right, down, left (words 0x8D3D on, table 0xF376)
    if any(behaviour(revealed.get(at, w)) == 9 for at, w in enumerate(words)):
        spikes = [block_of(0x8D3D + i) for i in range(20)]
    effects = None  # the pictures of a growing block's copy appearing and of a countdown's face
    if any(behaviour(revealed.get(at, w)) in (6, 10) for at, w in enumerate(words)):
        effects = [block_of(w) for w in (0xEF1A, 0xEF1B, 0xEF2C)]
    wobble = None
    if any(behaviour(revealed.get(at, w)) == 3 for at, w in enumerate(words)):
        wobble = [block_of(0xE60C + i) for i in range(4)]
    spin = None  # a bumped slider's pictures (stream 0x111CE): four of it turning and its face, in the block's own palette line
    triggers = []
    for at, w in enumerate(words):
        if spin is None and behaviour(revealed.get(at, w)) == 7:
            line = u16(rom, (special if revealed.get(at, w) & 0x8000 else table) + 8 * (revealed.get(at, w) & 0xFF)) & 0xF800
            # sprite tiles run down the columns; a block's cells across the rows
            spin = [picture([line | t + k for k in (0, 2, 1, 3)]) for t in (0x25E, 0x262, 0x266, 0x26A, 0x25A)]
        real = revealed.get(at, w)
        kind = behaviour(real)
        if not kind and at not in revealed:
            continue
        under = (rom[attributes + blocks[at]] & 0x0F) << 12 | blocks[at]
        content = contents.get(at, 0)
        if kind == 8:  # a crumbling block: the directions of its shards are in its number
            content = (real & 0xFF) - 0x1C
        if kind == 9:  # a spike block: the sides its spikes come out of
            content = (real & 0xFF) - 0x2D
        if kind == 3:  # a rubber block: which of the two wobbles it does (0x10DF0)
            content = 1 if real & 0xFF in (0x0C, 0x0D) else 0
        # spare bytes: what a prize box holds (word & 15) and flags (bit 0: the first hit only changes the box)
        triggers.append(struct.pack("<IBBHHBB", at, kind, content & 15, block_of(real), block_of(under),
                                    SHAPES[(under >> 12) & 7], 1 if kind == 2 and content & 0x8000 else 0))
    timed = []
    for o in objects:
        if o["type"] != 3:
            continue
        count, vertical, delay, mode, on, off = o["fields"]
        cells = []
        for i in range(count):
            x, y = (o["x"], o["y"] + i) if vertical else (o["x"] + i, o["y"])
            if 0 <= x < h["width"] and 0 <= y < h["height"]:
                at = y * h["width"] + x
                cells.append(struct.pack("<IH", at, block_of(blocks[at])))
        if cells:
            state = mode if mode in (0, 3) else 0x8000 | mode
            timed.append(struct.pack("<HHHHHH", max(delay, 1), state, on, off, block_of(0xE304), len(cells))
                         + b"".join(cells))
    behind = background(rom, h, cell)
    if len(tiles) > 2048:
        raise ValueError(f"{len(tiles)} tiles do not fit the format")

    colours = palettes(rom, h)
    slots, spawns = enemies(rom, h)
    if any(s["type"] in HEAD_BOSSES for s in spawns):
        # the boss's own fourth line, the silver a head flashes in when it is hit (0xA1C70; index 0 is never drawn)
        colours = list(colours)
        for i in range(1, 16):
            colours[48 + i] = md_color(u16(rom, 0xA1C70 + 2 * i))
    # One record stands for the three heads of a boss (0x37E34, 0x37CBC).
    for s in [s for s in spawns if s["type"] in HEAD_BOSSES]:
        at = spawns.index(s)
        heads = [dict(s, x=s["x"] + dx, y=s["y"] + dy, word=n, byte1=0xFF)
                 for n, (dx, dy) in enumerate(HEAD_BOSSES[s["type"]][1])]
        if s["type"] == PILLAR_HEADS:  # first in the list, so that it is drawn behind them
            heads.insert(0, dict(s, type=PILLAR, word=0, byte1=0xFF))
        spawns[at:at + 1] = heads
    n = len(words)
    start = [v - 0x10000 if v > 0x7FFF else v for v in h["start"] + h["flag"]]
    # Levels with extra rows at the top (header byte 1, bits 6-7) do not move the player's start down with them.
    start[1] -= 32 * (rom[h["header"] + 1] >> 6)
    moving = platforms(rom, h)
    plat = None
    if moving:
        for stream, dest in ((0x5B92, 0x1280), (0x5C83, 0xD5C0)):  # their tiles (0x2348)
            data, _ = decompress(rom, stream)
            vram[dest:dest + len(data)] = data
        plat = platform_chunk(moving, vram, picture)

    data = b"WSLV" + struct.pack("<HH", 1, 0)
    data += chunk(b"INFO", struct.pack("<HHhhhh", h["width"], h["height"], *start))
    data += chunk(b"MUSC", music(rom, h))
    if level_effect(rom, h) == 1:
        # the traps' eight colours go to the start of line 1 (0x14C94)
        colours = list(colours)
        for i in range(8):
            colours[16 + i] = md_color(u16(rom, u32(rom, 0x7B0D4) + 2 * i))
        data += chunk(b"TRAP", trap_chunk(rom, h))
    if level_effect(rom, h) in (2, 3):
        data += chunk(b"WTHR", weather_chunk(rom, h))
    if rom[h["header"] + 2] & 0x80:
        colours = list(colours)
        for i in range(1, 8):  # the wall's colours go over the start of line 1 (0x140E2)
            colours[16 + i] = md_color(u16(rom, 0x1408A + 2 * i))
        data += chunk(b"WALL", wall_chunk(rom, h))
    data += chunk(b"PALT", bytes(c for colour in colours[:64] for c in colour[:3]))
    data += chunk(b"TILE", struct.pack("<H", len(tiles)) + b"".join(tiles))
    data += chunk(b"BLCK", struct.pack("<H", len(out_blocks)) + b"".join(struct.pack("<4H", *b) for b in out_blocks))
    data += chunk(b"MAPB", struct.pack(f"<{n}H", *level_map))
    if behind:
        data += chunk(b"BGND", behind)
    data += chunk(b"SURF", surfaces(rom))
    data += chunk(b"SLOP", slopes(rom))
    data += chunk(b"CHNG", change_chunk(rom))
    data += chunk(b"GROW", struct.pack("<H", empty_block))
    if effects:
        data += chunk(b"FXBK", struct.pack("<3H", *effects))
    if wobble:  # a charged rubber block's pictures (0x10DA4)
        data += chunk(b"WOBL", struct.pack("<4H", *wobble))
    if spin:
        data += chunk(b"SLID", struct.pack("<5H", *spin))
    if spikes:
        data += chunk(b"SPIK", struct.pack("<20H", *spikes))
    anim = animation_chunk(rom, h, animated)
    if anim:
        data += chunk(b"ANIM", anim)
    if timed:
        data += chunk(b"TIMD", struct.pack("<H", len(timed)) + b"".join(timed))
    if plat:
        data += chunk(b"PLAT", plat)
    data += chunk(b"COLL", bytes(SHAPES[(w >> 12) & 7] for w in words))
    hurting = [at for at, w in enumerate(words) if (w >> 12) & 7 == 7]
    if hurting:
        data += chunk(b"HURT", struct.pack("<I", len(hurting)) + struct.pack(f"<{len(hurting)}I", *hurting))
    data += chunk(b"SPWN", struct.pack("<H", len(spawns))
                  + b"".join(spawn_record(s) for s in spawns))
    enemy_data = enemy_chunk(rom, slots, spawns, bounder_turn_back(rom, h))
    if enemy_data:
        data += chunk(b"ENMY", enemy_data)
    for kind in {s["type"] for s in spawns if s["type"] in HEAD_BOSSES}:
        words = boss_scripts(rom, kind)[0]
        data += chunk(b"SCPT", struct.pack(f"<I{len(words)}i", len(words), *words))
    data += chunk(b"PHYS", physics(rom))
    data += chunk(b"HELM", helmet_physics(rom))
    data += chunk(b"TRIG", struct.pack("<HHH", used_block, second_block, len(triggers)) + b"".join(triggers))
    # Some levels have no flag (its position is outside the map): they are left through teleporters.
    gx, gy = start[2], start[3]
    out = exits(rom, objects, h["width"], h["height"])
    data += chunk(b"EXIT", struct.pack("<H", len(out)) + b"".join(out))
    if level + 1 < LEVEL_COUNT and 0 <= gx < h["width"] * 16 and 0 <= gy < h["height"] * 16:
        data += chunk(b"NEXT", struct.pack("<H", level + 1))
    return data, sum((w >> 12) & 7 in (1, 3) for w in words)


# Of the converted files, written to data.ver: raise it when a change here alters them, and the game asks the player to
# convert their ROM again (the build reads it from this line).
DATA_VERSION = 10


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("rom")
    ap.add_argument("--out", default="assets_generated/wsl")
    ap.add_argument("--level", type=lambda s: int(s, 0), action="append", help="convert only these (repeatable)")
    ap.add_argument("--verify", action="store_true", help="refuse any ROM but the one this was written for (exit 3)")
    ap.add_argument("--progress", action="store_true", help="print 'PROGRESS done total' after each file")
    a = ap.parse_args()
    with open(a.rom, "rb") as f:
        rom = f.read()
    if a.verify and hashlib.sha256(rom).hexdigest() != ROM_SHA256:
        print("not the expected ROM")
        return 3
    os.makedirs(a.out, exist_ok=True)

    total = 3 + len(HELMETS) + 22 + 3 * (len(ENEMIES) + 1) + len(a.level or range(LEVEL_COUNT))
    written = 0

    def save(name, data):
        nonlocal written
        with open(os.path.join(a.out, name), "wb") as f:
            f.write(data)
        written += 1
        if a.progress:
            print(f"PROGRESS {min(written, total)} {total}", flush=True)

    save("player.wss", player_sprites(rom))
    for helmet in HELMETS:
        save(f"player_{helmet}.wss", player_sprites(rom, helmet))
    for name, data in item_sprites(rom).items():
        save(f"{name}.wss", data)
    save("cards.wsc", cards(rom))
    save("tally.wst", tally(rom))
    save("hud.wss", hud(rom))
    save("over.wss", over_sprites(rom))
    save("trap.wss", trap_sprites(rom))
    save("pause.wsi", pause_menu(rom))
    for variant in range(VARIANTS):
        name = "title_%d.wsi" % variant if variant else "title.wsi"
        save(name, title_screen(rom, variant))
    for name, content in intros(rom).items():
        save(name, content)
    save("options.wsi", options_screen(rom))
    save("ending.wsi", ending(rom))
    save("select.wsi", select_screen(rom))
    save("demo.wsd", demos(rom))
    save("sound.wsa", sound(rom))
    for kind in ENEMIES + (BOSS_PARTS,):
        for variant in range(3):
            save(f"enemy_{kind:02x}_{variant:x}.wss", enemy_sprites(rom, kind, variant))

    done, failed, unknown = 0, 0, 0
    for level in a.level or range(LEVEL_COUNT):
        try:
            data, odd = convert(rom, level)
        except (ValueError, IndexError, struct.error) as e:
            failed += 1
            print(f"level {level:02x}: {e}")
            continue
        save(f"level_{level:02x}.wsl", data)
        done += 1
        unknown += odd
    if not failed:
        save("data.ver", b"%d\n" % DATA_VERSION)
    print(f"converted: {done}, failed: {failed}, cells with a collision class not understood: {unknown}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
