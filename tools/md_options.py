"""options.wsi, the options screen (state 0x14, 0x1CA06), and demo.wsd, the recorded demos (state 0x10, 0x11996).

docs/public/RESEARCH.md, "Options, demo and two players". Everything comes from the user's ROM.
"""
import struct

from extract_sprites import md_color
from md_enigma import decompress as enigma
from md_intro import FONT, Screen, cropped, theme_tiles, u16

TEXT = (7, 6)           # column and screen row the strings' offsets are counted from (0x1CE2A, scrolled by four rows)
PLAIN, CHOSEN = 0xC000, 0xE000   # colour lines 2 and 3
HEADING, VALUE = 0x4DC, 0x509    # the font, and the same with another colour
DEMOS = ((0x1E2FE, 0x1B), (0x1E4F1, 0x15))  # inputs and level id, in the order they are played
DEMO_FRAMES = 0x3F2
FACE_TOP = 40


class Lines:
    """The cells of one row of the menu, filled as 0x1D014 and 0x1D02E print."""

    def __init__(self, screen, colour):
        self.screen, self.colour = screen, colour
        self.cells = [[None] * 40 for _ in range(28)]

    def text(self, font, column, row, string):
        for i, code in enumerate(string):
            self.cells[row][column + i] = self.colour + font + code - 0x41

    def string(self, font, at):
        """A string record: column and row offset, then letters up to a zero. Returns where the next one starts."""
        rom = self.screen.rom
        column, row = TEXT[0] + rom[at], TEXT[1] + rom[at + 1]
        end = rom.index(0, at + 2)
        self.text(font, column, row, rom[at + 2:end])
        return end + 1

    def picture(self):
        return self.screen.plane(self.cells)


def controls_row(screen, colour, mode):
    """0x1CEA4: the heading, the mode's digit and what each of the three buttons does in it."""
    rom = screen.rom
    lines = Lines(screen, colour)
    mode_at = lines.string(HEADING, 0x1CE8E) + 1  # a byte of padding follows the heading (0x1CEBE)
    lines.string(VALUE, mode_at)
    after = TEXT[0] + rom[mode_at] + rom.index(0, mode_at + 2) - (mode_at + 2)
    lines.text(VALUE, after, TEXT[1] + rom[mode_at + 1], bytes([0x41 + 0x1B + mode]))
    for button in range(3):
        name = 0x1CF40 + rom[0x1CF28 + 4 * mode + button]
        lines.text(VALUE, TEXT[0] + 9, TEXT[1] + 5 + 2 * button, rom[name:rom.index(0, name)])
    at = 0x1CF58
    for _ in range(3):
        at = lines.string(HEADING, at)
    return lines.picture()


def options_screen(rom):
    screen = Screen(rom)
    base, map_at, _ = theme_tiles(screen)
    screen.load(base, 0x1780)
    screen.load(FONT, HEADING * 32)
    screen.load(FONT, VALUE * 32, rom[0x1CA68:0x1CA78])
    screen.load(0x1DD5C, 0x5580)
    screen.load(0x1DC8F, 0xA6C0)
    screen.palette(0x1C97C, 64)  # 0x1C896

    back = bytearray(320 * 224)
    for source, base_word in ((base + map_at, 0x00BC), (0x1E264, 0xA536)):
        left, top, width, height, pixels = screen.plane(screen.map(source, base_word, 40, 28))
        for i, value in enumerate(pixels):
            if value:
                back[(top + i // width) * 320 + left + i % width] = value
    pictures = [(0, 0, 320, 224, back)]

    # The face behind the text is two sprites, the right one mirrored, each drawn half at a time in a chequer that
    # changes every frame (0x1CCAE, 0x1CC88). Its place on the screen is measured: x 48..271, y 40..199.
    _, _, width, height, pixels = screen.sprite(0x11B4, 0x2AC, 1)
    for phase in (0, 1):
        both = bytearray(320 * 224)
        for mirrored in (False, True):
            for i, value in enumerate(pixels):
                px, py = i % width, FACE_TOP + i // width
                px = 0x110 - 1 - px if mirrored else 0x30 + px
                if value and (px + py + phase) % 2 == 0:
                    both[py * 320 + px] = value
        pictures.append(cropped(0, 0, 320, 224, both))

    # Row by row, each value in the plain and in the chosen colour.
    for second_pad in (0, 1):
        for colour in (PLAIN, CHOSEN):
            lines = Lines(screen, colour)
            lines.string(HEADING, 0x1CE5C)
            lines.string(VALUE, 0x1CE7C if second_pad else 0x1CE6A)
            pictures.append(lines.picture())
    for mode in range(6):
        for colour in (PLAIN, CHOSEN):
            pictures.append(controls_row(screen, colour, mode))
    for fast in (0, 1):
        for colour in (PLAIN, CHOSEN):
            lines = Lines(screen, colour)
            lines.string(HEADING, 0x1CF9E)
            lines.string(VALUE, lines.string(VALUE, 0x1CFD0 if fast else 0x1CFB0))
            pictures.append(lines.picture())
    for colour in (PLAIN, CHOSEN):
        lines = Lines(screen, colour)
        lines.string(HEADING, 0x1D00A)
        pictures.append(lines.picture())

    data = b"WSOP" + struct.pack("<H", 1)
    for word in screen.colours:
        data += bytes(md_color(word)[:3])
    data += struct.pack("<H", len(pictures))
    for left, top, width, height, pixels in pictures:
        data += struct.pack("<hhHH", left, top, width, height) + bytes(pixels)
    return data


def demos(rom):
    """demo.wsd: per demo the level's file number (the level number of 0xFC44) and the controller byte of every
    frame."""
    data = b"WSDM" + struct.pack("<HH", 1, len(DEMOS))
    for inputs, level in DEMOS:
        # one byte for two frames (0x0C22)
        data += struct.pack("<HH", level, DEMO_FRAMES)
        data += bytes(rom[inputs + frame // 2] for frame in range(DEMO_FRAMES))
    return data
