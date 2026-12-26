"""ending.wsi: what follows the last level (state 0x30, 0x1D128; docs/public/RESEARCH.md, "The ending").

The same timeline format as intro.wsi: the machine breaking up, then the credits. Everything drawn, the text and the
tables come from the user's ROM; the frame counts and positions written below are those of the original's code. Where
the original draws random numbers (explosions, the shaking, the falling pieces) a fixed sequence of our own is used.
"""
from md_enigma import decompress as enigma
from md_intro import FONT, ONE, Screen, Timeline, cropped, u16

EXPLOSION = (0x11F0, 0x11F4, 0x11F8, 0x11FC, 0x1200)  # 0x1DA0E, three frames each
TEXT = 0x1D48C
PORTRAITS = 0x1D75A
PORTRAIT_COUNT = 16
PIECE_LINE = 2   # the colour line of the three who fall out of the machine
PANEL_TOP = 40     # of the blue inside, measured: it covers x 48..271, y 40..199


class Dice:
    def __init__(self):
        self.value = 0x2A6D365A

    def below(self, limit):
        self.value = (self.value * 1103515245 + 12345) & 0xFFFFFFFF
        return (self.value >> 16) % limit


def palette_words(rom, exploding):
    """0x1C820: the first line from 0x1C8AA, the other three from 0x1C8CA; five colours change for the explosions."""
    words = [u16(rom, 0x1C8AA + 2 * i) for i in range(16)] + [u16(rom, 0x1C8CA + 2 * i) for i in range(48)]
    if exploding:
        words[9:14] = [0x0040, 0x00A0, 0x00E0, 0x04EE, 0x0EEE]
    return words


LOAD = 20       # frames before the credits' panel starts down (measured)
BLACK = 49      # frames the screen stays black while the original loads its tiles (measured)


def breaking_up(screen, timeline, dice):
    rom = screen.rom
    theme = int.from_bytes(rom[0x7186:0x718A], "big")
    for source, to in ((theme, 0x1780), (0x1FC20, 0x27C0), (0x23E77, 0x5220), (0x24CD0, 0x5B80), (0x2D51B, 0x7BA0)):
        screen.load(source, to)
    screen.colours = palette_words(rom, False)
    machine = screen.map(theme + u16(rom, 0x718A), 0x80BC, 40, 28)

    def face(number, base=0x813E):
        """0x1D944: one of seven pictures of 14 x 14 cells, at column 13, row 7."""
        offset = u16(rom, 0x1D936 + 2 * number)
        return screen.map(0x2E39A + offset, base, 14, 14)

    def with_face(number):
        cells = [row[:] for row in machine]
        for y, row in enumerate(face(number)):
            cells[7 + y][13:27] = row
        return screen.plane(cells)

    def walled(picture):
        """From here the explosions are behind the room and show only through the hole: the black between its lines
        is painted, outside the 14 x 14 cells of the pictures."""
        left, top, width, height, pixels = picture
        black = next(i for i in range(1, 64) if screen.colours[i] == 0)
        full = bytearray(320 * 224)
        for y in range(224):
            for x in range(320):
                inside = left <= x < left + width and top <= y < top + height
                value = pixels[(y - top) * width + x - left] if inside else 0
                if not value and not (104 <= x < 216 and 56 <= y < 168):
                    value = black
                full[y * 320 + x] = value
        return 0, 0, 320, 224, full

    def behind(number):
        """On the second plane, with its own tiles and colour line (bit 15 of the number at 0x1D944)."""
        return screen.plane(face(number, 0x22DC), 104, 56)

    # The faces and how long each stays (the script at 0x1D91C); nothing else happens yet.
    script, at = [], 0x1D91C
    while rom[at] < 0x80:
        script.append((rom[at + 1], rom[at] + 1))
        at += 2
    scene = timeline.scene(BLACK + sum(wait for _, wait in script), screen.colours, fade_in=0)
    frame = BLACK
    for number, wait in script:
        timeline.show(scene, with_face(number), frame, frame + wait)
        frame += wait

    # Then the explosions: every second frame for 42, every frame with the screen shaking for 91.
    screen.colours = palette_words(rom, True)
    cracking = 2 * 21 + 91
    pieces_time = 2 * 51
    length = cracking + pieces_time + 121  # until the hole starts to fade
    scene = timeline.scene(length, screen.colours, fade_in=0)
    last = with_face(script[-1][0])
    for frame in range(cracking):
        shake = (dice.below(8) - 4, dice.below(8) - 4) if frame >= 42 else (0, 0)
        timeline.show(scene, last, frame, frame + 1, x=shake[0], y=shake[1])

    def explosion(first, x, y):
        for i, frame_id in enumerate(EXPLOSION):
            timeline.show(scene, screen.sprite(frame_id, 0x291, 0), first + 3 * i, first + 3 * i + 3, x=x, y=y)

    def scatter(first):
        explosion(first, 0xA0 + dice.below(128) - 64, 0x70 + dice.below(128) - 64)

    for i in range(21):
        scatter(2 * i)
    for f in range(42, cracking):
        scatter(f)

    # The broken machine: picture 5 behind, later 6; picture 4 (with the room) in front of what comes out of it.
    timeline.show(scene, behind(5), cracking, cracking + pieces_time)
    timeline.show(scene, behind(6), cracking + pieces_time)
    for i in range(51):
        scatter(cracking + 2 * i)
    for i, (frame_id, at) in enumerate(((0x1268, 0x1D83A), (0x126C, 0x1D83E), (0x1270, 0x1D842))):
        picture = screen.sprite(frame_id, 0x3DD, PIECE_LINE)
        x, y = u16(rom, at), u16(rom, at + 2)
        wait = cracking + dice.below(128)
        timeline.show(scene, picture, cracking, wait, x=x, y=y)
        timeline.show(scene, picture, wait, wait + 121, x=x, y=y, ay=0x800)
    front = walled(with_face(4))
    timeline.show(scene, front, cracking)

    # Only the colours of the second plane fade, two levels in eight steps of six frames: the room stays lit. Then
    # the original unpacks the tiles of the credits with that still on screen. A scene a step, each with its colours.
    for step in range(1, 9):
        colours = screen.colours[:]
        colours[16:32] = [sum(max(0, (word >> shift & 0xF) - 2 * step) << shift for shift in (0, 4, 8))
                          for word in screen.colours[16:32]]
        dark = timeline.scene(6 if step < 8 else 6 + LOAD, colours, fade_in=0)
        timeline.show(dark, behind(6))
        timeline.show(dark, front)


def records(rom):
    """The credits: pages of lines (column, row, text), with the portraits shown under each page."""
    pages, at = [[]], TEXT
    while u16(rom, at) != 0:
        if u16(rom, at) >= 0x8000:
            pages.append([])
            at += 2
            continue
        end = rom.index(0, at + 2)
        pages[-1].append((rom[at], rom[at + 1], rom[at + 2:end]))
        at = end + 1
    groups, at = [], PORTRAITS
    for _ in pages:
        group = []
        while rom[at]:
            group.append((rom[at] + 0x32, rom[at + 1] + 0x40, 0x1208 + rom[at + 2]))
            at += 3
        at += 1
        groups.append(group)
    return pages, groups


def credits(screen, timeline):
    rom = screen.rom
    # The second plane keeps the broken machine of the first part, standing still behind the panel.
    theme = int.from_bytes(rom[0x7186:0x718A], "big")
    cells = screen.map(theme + u16(rom, 0x718A), 0x80BC, 40, 28)
    for y, row in enumerate(screen.map(0x2E39A + u16(rom, 0x1D936 + 2 * 4), 0x813E, 14, 14)):
        cells[7 + y][13:27] = row
    machine = screen.plane(cells)
    colours = screen.colours[:]
    colours[16:32] = [0] * 16  # faded out at the end of the first part
    for i in range(9):
        colours[7 + i] = u16(rom, 0x1C92A + 2 * i)
    for source, to in ((0x21B79, 0x5580), (0x1DC8F, 0x5220), (FONT, 0x9B80), (0x261D7, 0xA120)):
        screen.load(source, to)
    back = screen.plane(screen.map(0x1E264, 0x8291, 40, 28))
    # The blue inside of the panel: two sprites, the right one mirrored, each drawn half at a time in a chequer that
    # changes every frame, so that the room shows through.
    left, top, width, height, pixels = screen.sprite(0x11EC, 0x2AC, 0)
    ornaments = []
    for phase in (0, 1):
        both = bytearray(320 * 224)
        for mirrored in (False, True):
            for i, value in enumerate(pixels):
                px, py = i % width, PANEL_TOP + i // width
                px = 0x110 - 1 - px if mirrored else 0x30 + px
                if value and (px + py + phase) % 2 == 1 and 0 <= px < 320 and 0 <= py < 224:
                    both[py * 320 + px] = value
        ornaments.append(cropped(0, 0, 320, 224, both))

    pages, groups = records(rom)
    typed = [3 * sum(len(line) for _, _, line in page) for page in pages]
    slide = 112  # the screen comes down two pixels a frame
    between = 201 + 8 * 4 + 2  # a full page stays, then its letters fade (two frames more, measured)
    length = slide + sum(typed) + between * (len(pages) - 1) + 401
    scene = timeline.scene(length, colours, fade_in=0, fade_out=0)

    timeline.show(scene, machine)
    timeline.show(scene, back, 0, slide, y=-224, vy=2 * ONE)
    timeline.show(scene, back, slide)
    for frame in range(length):
        down = min(0, 2 * frame - 224)  # it comes down with the frame
        timeline.show(scene, ornaments[frame % 2], frame, frame + 1, y=down)

    # The fading letters need colours of their own: darker copies of the few the font uses, in the line that stayed black.
    spare = iter(range(16, 32))
    entries = {}

    def faded(picture, step):
        pixels = bytearray(picture[4])
        for i, value in enumerate(pixels):
            if value:
                word = colours[value]
                dark = 0
                for shift in (0, 4, 8):
                    dark |= max(0, (word >> shift & 0xF) - 4 * (step + 1)) << shift
                if dark not in entries:
                    entries[dark] = next(spare)
                    scene["colours"][entries[dark]] = dark
                pixels[i] = entries[dark]
        return picture[:4] + (pixels,)

    frame = slide
    for number, page in enumerate(pages):
        end = frame + typed[number] + 201
        last = number == len(pages) - 1
        shown = []
        for column, row, line in page:
            for code in line:
                x, y = 8 * column, 8 * row + 40
                column += 1
                picture = screen.plane([[0xE4DC + code - 0x41]], x, y)
                if picture[2]:
                    shown.append((picture, 0, 0))
                    timeline.show(scene, picture, frame, None if last else end)
                frame += 3
        for x, y, frame_id in groups[number - 1] if number else []:
            picture = screen.sprite(frame_id, 0x509, 2)
            timeline.show(scene, picture, frame - typed[number], None if last else end, x=x, y=y)
        if not last:
            for step in range(4):  # the original's eight steps of four frames, two at a time
                for picture, x, y in shown:
                    timeline.show(scene, faded(picture, step), end + 8 * step, end + 8 * step + 8, x=x, y=y)
            frame = end + 8 * 4 + 2


def ending(rom):
    screen = Screen(rom)
    timeline = Timeline()
    breaking_up(screen, timeline, Dice())
    credits(screen, timeline)
    return timeline.data()
