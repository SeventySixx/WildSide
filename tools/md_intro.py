"""intro.wsi: what the original shows before the title screen (docs/public/RESEARCH.md, "Before the game").

The Sega logo (state 0x00), the five story scenes (0x04, 0x18, 0x1C, 0x20, 0x24) and the arrival of the title's
lettering (0x28) are worked out here into a timeline: for each scene a palette, pictures, and for each picture the
frames it is on screen and how it moves. The engine only plays the timeline. Everything drawn and every table comes
from the user's ROM; the frame counts and positions written below are those of the original's code.
"""
import struct

from extract_sprites import load_streamed_frames, md_color, pieces_for
from md_enigma import decompress as enigma
from md_lz import decompress

FONT = 0x1DA86          # tiles 0x7D3 on: letters from 'A', the space at 'A' + 0x2C
FADE_FRAMES = 17        # 0x1C204: from black in steps of 0x10 up to 0x100
ONE = 1 << 16           # positions and speeds are 16.16 fixed point

# The story changes from one round to the next. Byte 0xFC82 picks one of three sets of art for the hero's scene and the
# title (below, "variant"); byte 0xFC83 one of four groups of figures for the third scene ("crowd").
VARIANTS, CROWDS = 3, 4
FIGURE_TILES = (0x26E3D, 0x2927C, 0x282C1)  # 0x1B2A4


def u16(rom, at):
    return struct.unpack_from(">H", rom, at)[0]


def u32(rom, at):
    return struct.unpack_from(">I", rom, at)[0]


def s16(rom, at):
    return struct.unpack_from(">h", rom, at)[0]


class Screen:
    """The console's video memory and colours, as far as these scenes use them. Colours stay loaded between scenes."""

    def __init__(self, rom):
        self.rom = rom
        self.vram = bytearray(0x10000)
        self.colours = [0] * 64
        self.frames = load_streamed_frames(rom)[0]

    def load(self, source, to, remap=None):
        data = decompress(self.rom, source)[0]
        if remap:
            data = bytes(remap[b >> 4] << 4 | remap[b & 15] for b in data)
        self.vram[to:to + len(data)] = data

    def palette(self, source, count, first=0):
        for i in range(count):
            self.colours[first + i] = u16(self.rom, source + 2 * i)

    def pixel(self, tile, x, y):
        return self.vram[32 * tile + 4 * y + x // 2] >> (0 if x % 2 else 4) & 15

    def plane(self, cells, left=0, top=0):
        """A picture of rows of name table words (None: leaves what is there), cropped to what it covers."""
        width = 8 * max((len(row) for row in cells), default=0)
        height = 8 * len(cells)
        pixels = bytearray(width * height)
        for row, words in enumerate(cells):
            for column, word in enumerate(words):
                if word is None:
                    continue
                line = 16 * (word >> 13 & 3)
                for y in range(8):
                    for x in range(8):
                        value = self.pixel(word & 0x7FF, 7 - x if word & 0x0800 else x, 7 - y if word & 0x1000 else y)
                        if value:
                            pixels[(8 * row + y) * width + 8 * column + x] = line + value
        return cropped(left, top, width, height, pixels)

    def map(self, source, base, columns, rows):
        words = enigma(self.rom, source, base)
        words += [0] * (columns * rows - len(words))
        return [words[y * columns:(y + 1) * columns] for y in range(rows)]

    def sprite(self, frame_id, tile, line):
        """A frame whose tiles are in video memory; its left and top are relative to the object's position."""
        record = self.frames[frame_id // 4]
        x_off, y_off = struct.unpack_from(">bb", self.rom, record + 2)
        width, height = u16(self.rom, record + 4), u16(self.rom, record + 6)
        pixels, at = bytearray(width * height), tile + u16(self.rom, record)
        for ox, oy, columns, rows in pieces_for(width, height):
            for y in range(8 * rows):
                for x in range(8 * columns):
                    value = self.pixel(at + x // 8 * rows + y // 8, x % 8, y % 8)
                    if value and ox + x < width and oy + y < height:
                        pixels[(oy + y) * width + ox + x] = 16 * line + value
            at += columns * rows
        return -x_off, y_off - height, width, height, pixels


def cropped(left, top, width, height, pixels):
    """The smallest rectangle holding every opaque pixel."""
    used = [i for i, v in enumerate(pixels) if v]
    if not used:
        return left, top, 0, 0, bytearray()
    x0, x1 = min(i % width for i in used), max(i % width for i in used) + 1
    y0, y1 = used[0] // width, used[-1] // width + 1
    cut = bytearray()
    for y in range(y0, y1):
        cut += pixels[y * width + x0:y * width + x1]
    return left + x0, top + y0, x1 - x0, y1 - y0, cut


class Timeline:
    def __init__(self):
        self.pictures = []
        self.known = {}
        self.scenes = []

    def picture(self, picture):
        key = picture[:4] + (bytes(picture[4]),)
        if key not in self.known:
            self.known[key] = len(self.pictures)
            self.pictures.append(key)
        return self.known[key]

    def scene(self, length, colours, fade_in=FADE_FRAMES, fade_out=0, out_word=0):
        scene = {"length": length, "fade_in": fade_in, "fade_out": fade_out, "out": out_word,
                 "colours": list(colours), "elements": [], "sounds": []}
        self.scenes.append(scene)
        return scene

    def show(self, scene, picture, first=0, end=None, x=0, y=0, vx=0, vy=0, ay=0):
        end = scene["length"] if end is None else min(end, scene["length"])
        if first >= end or not picture[2]:
            return
        scene["elements"].append((self.picture(picture), first, end, x * ONE, y * ONE, vx, vy, ay))

    def data(self):
        out = bytearray(b"WSIN" + struct.pack("<HH", 1, len(self.pictures)))
        for left, top, width, height, pixels in self.pictures:
            out += struct.pack("<hhHH", left, top, width, height) + pixels
        out += struct.pack("<H", len(self.scenes))
        for s in self.scenes:
            out += struct.pack("<HHH", s["length"], s["fade_in"], s["fade_out"])
            out += bytes(md_color(s["out"])[:3])
            for word in s["colours"]:
                out += bytes(md_color(word)[:3])
            out += struct.pack("<H", len(s["elements"]))
            for e in s["elements"]:
                out += struct.pack("<HHHiiiii", *e)
            out += struct.pack("<H", len(s["sounds"]))
            for frame, sequence in s["sounds"]:
                out += struct.pack("<HB", frame, sequence)
        return bytes(out)


def typed_text(screen, timeline, scene, record, dy=0, first=0):
    """The printer task 0x1C7A0: one letter every few frames, with the pauses and new lines of the record."""
    rom = screen.rom
    base, delay, left, row = u16(rom, record + 2), u16(rom, record + 4), u16(rom, record + 6), u16(rom, record + 8)
    at, column, frame = record + 10, left, first + 1
    while rom[at] != 0xFF:
        code = rom[at]
        at += 1
        if code == 0xFD:  # new line
            column, row = left, row + 2
        elif code == 0xFE:  # pause
            frame += rom[at]
            at += 1
        else:
            glyph = (0x6D if code == 0x20 else code) - 0x41
            timeline.show(scene, screen.plane([[(base + glyph) & 0xFFFF]], 8 * column, 8 * row + dy), first=frame)
            column += 1
            frame += delay


def logo(screen, timeline):
    """State 0x00 (0x12DD0): four rows of tiles, then 21 steps of turning colours."""
    rom = screen.rom
    screen.load(0x12F30, 0x1780)
    screen.palette(0x12EEE, rom[0x12EED] + 1)
    scene = timeline.scene(11 + 129, screen.colours, fade_in=0)
    cells = [[0x80BC + 12 * y + x for x in range(12)] for y in range(4)]
    _, _, width, height, pixels = picture = screen.plane(cells, 14 * 8, 12 * 8)
    # The scene keeps one palette, so each step is a picture of its own using spare entries for its colours.
    steps = [11 + 20 + 4 * i for i in range(21)]
    timeline.show(scene, picture, 0, steps[0])
    colours = [u16(rom, 0x12EEE + 2 * i) for i in range(13)]
    for i, first in enumerate(steps):
        entries = list(range(13))
        for k in range(11):
            word = u16(rom, 0x12EF2 + 40 - 2 * i + 2 * k)
            if word not in colours:
                colours.append(word)
            entries[2 + k] = colours.index(word)
        turned = bytearray(entries[v] if v < 13 else v for v in pixels)
        timeline.show(scene, picture[:4] + (turned,), first, steps[i + 1] if i + 1 < len(steps) else None)
    scene["colours"][:len(colours)] = colours


def stage(screen):
    """The loads of 0x1B850, shared by the first and third story scenes: the two planes."""
    rom = screen.rom
    for source, to in ((0x2D73B, 0x1780), (0x2D71A, 0x2740), (0x2DEBF, 0x2800), (0x261D7, 0x3AC0), (FONT, 0xFA60)):
        screen.load(source, to)
    front = screen.plane(screen.map(0x2FDE0, 0x80BC, 40, 28))
    back = screen.plane([[w] * 40 for w in enigma(rom, 0x2FDCE, 0x413A)[:28]])
    screen.palette(0x1C28A, 51)  # 0x1C4EA
    return back, front


def meeting(screen, timeline):
    """State 0x04 (task 0x1B8F4)."""
    back, front = stage(screen)
    scene = timeline.scene(FADE_FRAMES + 300, screen.colours)
    timeline.show(scene, back)
    timeline.show(scene, screen.sprite(0x11D4, 0x140, 0), x=0x81, y=0xC8)
    timeline.show(scene, front)
    typed_text(screen, timeline, scene, 0x1C604)


def theme_tiles(screen):
    base = u32(screen.rom, 0x7186)
    return base, u16(screen.rom, 0x718A), u16(screen.rom, 0x718E)


def discovery(screen, timeline):
    """State 0x18 (task 0x1B9D0): the second plane's picture appears pixel by pixel in every tile."""
    rom = screen.rom
    base, map_at, extra = theme_tiles(screen)
    screen.load(base, 0x2280)
    screen.load(base + extra, 0x3540)
    cells = screen.map(base + map_at, 0x2114, 40, 28)
    at = 0x1B7E0  # where 0x1B7B6 puts its two-by-two blocks: addresses in the map buffer at 0xFFFF77B2
    while u16(rom, at) != 0xFFFF:
        index = (u16(rom, at) - 0x77B2) // 2
        for offset, word in ((0, 0x21AB), (1, 0x21AC), (40, 0x21AD), (41, 0x21AE)):
            y, x = divmod(index + offset, 40)
            if y < 28:
                cells[y][x] = word
        at += 2
    screen.load(FONT, 0xFA60)
    remap = rom[0x1C336:0x1C346]
    art = decompress(rom, 0x243D5)[0]
    art = bytes(remap[b >> 4] << 4 | remap[b & 15] for b in art)[:0xB00]
    front = screen.map(0x2E7C6, 0x00BC, 40, 28)
    screen.palette(0x1C2F0, 35)  # 0x1C4FE
    scene = timeline.scene(FADE_FRAMES + 60 + 330, screen.colours)
    timeline.show(scene, screen.plane(cells))
    # The dissolve 0x1C1A2: step k opens one more pixel of each of the 88 tiles, in the order of the table 0x1C1F4.
    order = [rom[0x1C1F4 + k // 4] + 32 * (k & 1) + 4 * (k >> 1 & 1) for k in range(64)]
    shown = bytearray(64)
    previous = 0
    for frame in range(64):
        steps = max(0, min(64, 2 * frame + 2 - 64 + 1))
        if steps == previous:
            continue
        for k in range(previous, steps):
            shown[order[k] & 63] = 1
        previous = steps
        for tile in range(len(art) // 32):
            for i in range(32):
                mask = (0xF0 if shown[2 * i] else 0) | (0x0F if shown[2 * i + 1] else 0)
                screen.vram[0x1780 + 32 * tile + i] = art[32 * tile + i] & mask
        end = None if steps == 64 else FADE_FRAMES + 60 + frame + 1
        timeline.show(scene, screen.plane(front), FADE_FRAMES + 60 + frame, end)
    typed_text(screen, timeline, scene, 0x1C65C)


def helmets(screen, timeline, crowd):
    """State 0x1C (task 0x1B93E with 0x1C572, 0x1C58C and the helmeted figures of 0x1AE9E)."""
    rom = screen.rom
    back, front = stage(screen)
    scene = timeline.scene(FADE_FRAMES + 240, screen.colours)
    timeline.show(scene, back)
    timeline.show(scene, screen.sprite(0x11D4, 0x140, 0), x=0x81, y=0xC8)
    # One of the four sets of figures (the original takes the next one each time round). Bit 0 of the frame
    # word puts a figure before the front plane (priority byte +0x10).
    figures = []
    for index in rom[0x1AF78 + 8 * crowd:0x1AF80 + 8 * crowd]:
        if index >= 0x80:
            break
        figures.append(struct.unpack_from(">HHH", rom, 0x1AF24 + 6 * index))
    def show_figures(before):
        for x, y, what in figures:
            if what & 1 == before:
                timeline.show(scene, screen.sprite(what & ~3, 0x1D6, 1), x=x, y=y)

    show_figures(0)
    # The two halves of the door close in front of those behind the front plane, the one in the doorway among them.
    for frame_id, x, step in ((0x11D8, 0x3A, 1), (0x11DC, 0xDE, -1)):
        picture = screen.sprite(frame_id, 0x140, 0)
        timeline.show(scene, picture, 0, 60, x=x, y=0xC8)
        timeline.show(scene, picture, 60, 60 + 66, x=x + step, y=0xC8, vx=step * ONE)
        timeline.show(scene, picture, 60 + 66, x=x + 66 * step, y=0xC8)
    timeline.show(scene, front)
    show_figures(1)
    typed_text(screen, timeline, scene, 0x1C69C)


def vanishing(screen, timeline):
    """State 0x20 (task 0x1B988): a picture and the text, the text's plane four pixels up."""
    base, map_at, _ = theme_tiles(screen)
    screen.load(base, 0x1780)
    screen.load(FONT, 0xFA60)
    screen.palette(0x1C2F0, 35)
    scene = timeline.scene(FADE_FRAMES + 540, screen.colours)
    timeline.show(scene, screen.plane(screen.map(base + map_at, 0x20BC, 40, 28)), y=-1)  # as the original shows it
    typed_text(screen, timeline, scene, 0x1C6BE, dy=-4)


def hero_picture(screen, number):
    """0x1C034: picture `number` of the table 0x1C126, placed in a buffer of 16 x 25 cells shown at column 10, row 3."""
    rom = screen.rom
    entry = 0x1C126 + 10 * number
    wide, high, offset = u16(rom, entry + 4), u16(rom, entry + 6), u16(rom, entry + 8)
    words = enigma(rom, u32(rom, entry), 0xA340)
    cells = [0] * 400
    for y in range(high):
        for x in range(wide):
            at = offset // 2 + 16 * y + x
            if at < 400 and y * wide + x < len(words):
                cells[at] = words[y * wide + x]
    return screen.plane([cells[16 * y:16 * (y + 1)] for y in range(25)], 80, 24)


def hero(screen, timeline, variant):
    """State 0x24 (task 0x1BA28 with 0x1BC36 and 0x1BCD0). The variant changes the piece that jumps out."""
    rom = screen.rom
    piece = (0x213D9, 0x219C1, 0x216B7)[variant]  # 0x1B0E0
    for source, to in ((0x1E6E3, 0x1780), (0x20D36, 0x4D80), (0x2A992, 0x6800), (piece, 0xBD60)):
        screen.load(source, to)
    back = screen.plane(screen.map(0x2E154, 0x00BC, 40, 28))
    screen.load(FONT, 0xFA60, rom[0x1C3F0:0x1C400])
    screen.palette(0x1C346, 64)  # 0x1C512
    if variant:
        screen.palette((0x1C3C6, 0x1C3D4)[variant - 1], 14, 49)  # 0x1C524
    length = FADE_FRAMES + 445
    scene = timeline.scene(length, screen.colours, fade_out=9, out_word=0x0AAA)
    timeline.show(scene, back)

    def part(frame_id, x, y, first=0, end=None):
        timeline.show(scene, screen.sprite(frame_id, 0x26C, 2), first, end, x=x, y=y)

    part(0x11B8, 0x30, 0x80, end=416)
    part(0x11BC, 0x60, 0x80, end=416)
    part(0x11C0, 0x00, 0xE0)
    part(0x11C0, 0x30, 0xB0)
    part(0x11C4, 0x60, 0xB0)
    # What flies apart after 416 frames: frame, position, speed in pixels and life (0x1BE18), gravity 1/4.
    for i in range(3):
        frame_id, x, y, vx, vy, life = struct.unpack_from(">HHHhhH", rom, 0x1BE18 + 12 * i)
        timeline.show(scene, screen.sprite(frame_id, 0x26C, 2), 416, 416 + life + 1, x=x, y=y, vx=vx * ONE,
                      vy=vy * ONE, ay=0x4000)
    # 0x1BC36: the pictures and how long each stays.
    frame = 0
    for number, wait in ((0, 0xA0), (1, 0x90), (2, 0x0B), (3, 0x0B), (4, 0x0B), (5, 0x37), (6, 8), (7, 8), (6, 0x0F),
                         (5, None)):
        timeline.show(scene, hero_picture(screen, number), frame, None if wait is None else frame + wait)
        if number == 4:
            small = screen.map(0x2FDA6, 0xA340, 10, 9)
            timeline.show(scene, screen.plane(small, 24, 152), frame, frame + wait)
        frame += wait or 0
    # The piece that jumps out (0x1BE88), before the planes; slower after 29 frames.
    head = screen.sprite((0x11E0, 0x11E8, 0x11E4)[variant], 0x5EB, 3)
    left, top = (0x30, 0x70) if variant == 1 else (0x2A, 0x74)
    x, y, vx, vy, gravity = left * ONE, top * ONE, 0x2F000, -0x8F000, 0x9000
    timeline.show(scene, head, 416, 416 + 29, x=left, y=top, vx=vx, vy=vy, ay=gravity)
    landed_x = x + 29 * vx
    landed_y = y + 29 * vy + gravity * 29 * 28 // 2
    timeline.show(scene, head, 416 + 29, x=landed_x // ONE, y=landed_y // ONE)

    typed_text(screen, timeline, scene, 0x1C736)


def title_colours(screen, variant):
    screen.palette(0x1C400, 51)  # 0x1C4B2
    if variant:
        screen.palette((0x1C466, 0x1C48C)[variant - 1], 19, 13)


def arrival(screen, timeline, variant):
    """State 0x28 (0x1B160, tasks 0x1B37C, 0x1B43A, 0x1BAB0): the figure appears, then the title's lettering."""
    rom = screen.rom
    for source, to in ((0x2A756, 0x1820), (FIGURE_TILES[variant], 0x21E0), (0x2A961, 0x6620), (FONT, 0xFA60)):
        screen.load(source, to)
    screen.vram[0xF000:0xF040] = rom[0x1B32C:0x1B36C]
    title_colours(screen, variant)
    flash = 189
    low = 16 if variant == 2 else 48  # how far below its place the figure appears: the third one higher up (0x1B1DA)
    scene = timeline.scene(flash + 180, screen.colours, fade_in=0)

    def figure(number):
        entry = 0x1BFB0 + 6 * (number + 7 * variant if number else 0)  # 0x1BF24
        wide = u16(rom, entry + 4)
        words = enigma(rom, u32(rom, entry), 0x20C1 if number == 0 else 0x210F)
        cells = [[0x20BC] * 18 for _ in range(20)]
        for y in range(20):
            for x in range(min(wide, 18)):
                if y * wide + x < len(words):
                    cells[y][x] = words[y * wide + x]
        return cells

    def on_plain(cells):
        """The figure on the plain plane: its see-through pixels show the flashing plane behind."""
        return screen.plane(cells, 168 - 72, 8 + low)

    # Before the flash: the back plane flashes (0x1B37C: four tiles, five drawings), seen through the figure.
    drawings = [(0, 0), (3, 1), (6, 0), (9, 2), (12, 0)]
    drawings += [(15 + 3 * i, ((44 - i) & 3) + 1) for i in range(45)]
    drawings += [(150, 0), (153, 1), (156, 0), (159, 2), (162, 0)]
    scene["sounds"] = [(f, 0x77) for f in (6, 12, 150, 156, 162)]

    plain = bytearray([0x11] * 32)
    screen.vram[0x1780:0x17A0] = plain
    for i, (first, drawing) in enumerate(drawings):
        screen.vram[0x17A0:0x1820] = rom[0x2A4D6 + 0x80 * drawing:0x2A4D6 + 0x80 * (drawing + 1)]
        rows = [[0xBD + 2 * (y & 1) + (x & 1) for x in range(40)] for y in range(28)]
        end = drawings[i + 1][0] if i + 1 < len(drawings) else flash
        timeline.show(scene, screen.plane(rows), first, end)

    # The plain plane around the figure's 18 x 20 cells, then the figure itself, changing every three frames.
    solid = bytearray([0x11]) * (320 * 224)
    for y in range(20 * 8):
        solid[(8 + low + y) * 320 + 96:(8 + low + y) * 320 + 96 + 144] = bytes(144)
    timeline.show(scene, (0, 0, 320, 224, solid), 0, flash)
    pictures = [on_plain(screen.map(0x2F7D0, 0x20C1, 18, 20))]
    times = [0]
    frame, at = 0x2A, 0x1B4D6
    while rom[at] != 0xFF:
        frame += 3
        pictures.append(on_plain(figure(rom[at])))
        times.append(frame)
        at += 1
    for i, picture in enumerate(pictures):
        timeline.show(scene, picture, times[i], times[i + 1] if i + 1 < len(times) else flash)

    # One dark frame, then the title's picture takes its place and slides to the right and up.
    screen.load(0x22080, 0x6760, rom[0x1B4F4:0x1B504])
    for source, to in ((0x24985, 0x9A60), (0x26036, 0xA360), (0x2A479, 0xA980)):
        screen.load(source, to)
    screen.vram[0x1780:0x17A0] = bytes(32)
    after = flash + 1
    back = screen.plane([[w] * 40 for w in enigma(rom, 0x2F840, 0x331)[:28]])
    timeline.show(scene, back, after)
    final = screen.plane(figure(7), 168, 8)
    move = after + 1 + 10 + 14  # 0x1B504: ten frames (14 more on the running game), then sixteen equal steps
    timeline.show(scene, final, after, move, x=-72, y=low)
    timeline.show(scene, final, move, move + 16, x=-72, y=low, vx=72 * ONE // 16, vy=-low * ONE // 16)
    timeline.show(scene, final, move + 16)

    start = after + 30 + 16  # 0x1B6AC and 0x1B5CE wait thirty frames (16 more on the running game)
    mark = screen.sprite(0x10A8, 0x4BD, 2)
    timeline.show(scene, mark, start, start + 0x27, x=0x10C - 8 * 0x27, y=0x94, vx=8 * ONE)
    timeline.show(scene, mark, start + 0x27, x=0x10C, y=0x94)
    letters = [screen.map(u32(rom, 0x1B70A + 4 * i), 0x433B, 29, 7) for i in range(4)]
    letters = [[row[:21] if y == 0 else row for y, row in enumerate(m)] for m in letters]  # the top row is cut short
    for step in range(40 - 33, 40):  # one column further right each frame until 0x22 steps are done
        left = 5 - (40 - step)
        cells = [row[max(0, -left):] for row in letters[step // 4 % 4]]
        timeline.show(scene, screen.plane(cells, 8 * max(0, left), 144), start + step, start + step + 1)
    for frame in range(start + 40, scene["length"], 4):
        timeline.show(scene, screen.plane(letters[frame // 4 % 4], 40, 144), frame, frame + 4)
    kid = screen.sprite(0x1204, 0x4D3, 2)
    timeline.show(scene, kid, start, start + 43, x=0x2E, y=-0x5D, vx=0, vy=6 * ONE)
    timeline.show(scene, kid, start + 43, x=0x2E, y=0xA5)
    typed_text(screen, timeline, scene, 0x1C78A, first=start + 40 + 30)
    # The two sparkles over the lettering (0x1B652, animation 0x1B68A), once "KID" has landed.
    for x, y, late in ((0x2E, 0x8C, 0), (0x5A, 0x98, 10)):
        first = start + 43 + 20 + late
        for frame_id, at in ((0x1260, 0), (0x1264, 4), (0x1258, 108), (0x125C, 112)):
            timeline.show(scene, screen.sprite(frame_id, 0x54C, 2), first + at, first + at + 4, x=x, y=y)


FADE_OUT = 16
# Frames between a scene and the next while the original unpacks its tiles (measured): black after the first five,
# white after the flash that ends the sixth.
WAITS = ((29, 0), (27, 0), (27, 0), (21, 0), (41, 0), (24, 0x0AAA))


def paced(timeline):
    """Gives the first five scenes the fade the original ends them with, and puts the loading waits between all."""
    scenes = timeline.scenes[:]
    for scene in scenes[:5]:
        old = scene["length"]
        scene["length"] = old + FADE_OUT
        scene["fade_out"] = FADE_OUT
        scene["elements"] = [(e[0], e[1], e[2] + FADE_OUT if e[2] == old else e[2], *e[3:]) for e in scene["elements"]]
    late = 10  # the sixth scene turns white this much later than its own count says
    old = scenes[5]["length"]
    scenes[5]["length"] = old + late
    scenes[5]["elements"] = [(e[0], e[1], e[2] + late if e[2] == old else e[2], *e[3:]) for e in scenes[5]["elements"]]
    timeline.scenes = []
    for scene, wait in zip(scenes, WAITS):
        timeline.scenes.append(scene)
        timeline.scene(wait[0], [wait[1]] * 64, fade_in=0)
    timeline.scenes.append(scenes[-1])


def whole(rom, variant, crowd):
    screen = Screen(rom)
    timeline = Timeline()
    logo(screen, timeline)
    meeting(screen, timeline)
    discovery(screen, timeline)
    helmets(screen, timeline, crowd)
    vanishing(screen, timeline)
    hero(screen, timeline, variant)
    arrival(screen, timeline, variant)
    paced(timeline)
    return timeline


def only(timeline, numbers):
    """A timeline of some of the scenes, with just the pictures they use."""
    part = Timeline()
    for number in numbers:
        scene = dict(timeline.scenes[number])
        scene["elements"] = [(part.picture(timeline.pictures[e[0]]), *e[1:]) for e in scene["elements"]]
        part.scenes.append(scene)
    return part


# Where the scenes that change are among all of them (each but the last is followed by its loading wait).
CROWD_SCENES = (6,)
VARIANT_SCENES = (10, 11, 12)  # the hero's, the wait, the arrival of the title


def intros(rom):
    """The files of the story by name: intro.wsi whole, as the first round shows it, then the scenes that differ."""
    files = {"intro.wsi": whole(rom, 0, 0).data()}
    for variant in range(1, VARIANTS):
        files["intro_%d.wsi" % variant] = only(whole(rom, variant, 0), VARIANT_SCENES).data()
    for crowd in range(1, CROWDS):
        files["intro_figures_%d.wsi" % crowd] = only(whole(rom, 0, crowd), CROWD_SCENES).data()
    return files
