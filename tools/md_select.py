"""select.wsi: the port's screen on which two playing at once choose their controls (docs/public/DECISIONS.md, D22).

The original has no such screen. It is put together here from what the original shows while it introduces the kid
(md_intro.py, the hero's scene), all of it from the user's ROM: the corridor and the boxes mirrored about the stack,
the kid on both sides of it, the one on the right in the second player's colours, and the story's letters. The file has
the format of intro.wsi: one scene, picture 0 the whole screen, then a picture for each tile of the letters' set.
"""
from extract_sprites import md_color
from md_intro import Screen, Timeline, discovery, helmets, hero, logo, meeting, u16, vanishing

WIDTH, HEIGHT = 320, 224
AXIS = 72        # the column of the hero's scene that becomes the middle of this screen
POSE = 200       # a frame of that scene on which the kid stands still, leaning
GLYPHS = 45      # tiles of the set: A-Z, a dot, 1-9, 0, punctuation, the space
TEXT = 0x1C736   # the record of the text of that scene, for the tile and colour line of its letters


def _scene(rom):
    screen, timeline = Screen(rom), Timeline()
    logo(screen, timeline)
    meeting(screen, timeline)
    discovery(screen, timeline)
    helmets(screen, timeline, 0)
    vanishing(screen, timeline)
    hero(screen, timeline, 0)
    return screen, timeline, timeline.scenes[-1]


def _second(picture, colour):
    """The kid as the second player: lighter hair, magenta lenses, a brown jacket, red trousers, blue shoes. The
    places are those of the pose, in the picture's own pixels."""
    _, _, width, height, pixels = picture

    def at(x, y):
        return pixels[y * width + x] if 0 <= x < width and 0 <= y < height else 0

    dark = (17, 28, 29, 30)  # black and the three blues

    def lens(x, y):
        return (28 <= y <= 37 and 35 <= x <= 64 and at(x, y) in dark
                and all(at(x + a, y + b) in dark for a, b in ((1, 0), (-1, 0), (0, 1), (0, -1))))

    rows = [y for y in range(height) for x in range(width) if lens(x, y)]
    top, low = (min(rows), max(rows)) if rows else (0, 1)
    out = {}
    for y in range(height):
        for x in range(width):
            v = at(x, y)
            if not v:
                continue
            c = colour(v)
            edge = not (at(x - 1, y) and at(x + 1, y) and at(x, y - 1) and at(x, y + 1))
            hem = 104 if x < 44 else 96 if x < 50 else 100 if x < 62 else 97  # where the jacket ends
            trousers = y >= hem
            jacket = not trousers and (y >= 50 or (y >= 36 and x < 47) or (y >= 46 and x >= 60))
            if y < 28 and v in (18, 19, 20, 21):
                c = {18: (72, 36, 0), 19: (109, 63, 18), 20: (182, 118, 45), 21: (159, 100, 36)}[v]
            elif lens(x, y):
                k, n = y - top, max(low - top, 1)  # from light at the top to deep at the bottom, row by row
                c = (255 - 105 * k // n, 110 - 110 * k // n, 255 - 95 * k // n)
            elif top <= y <= low and 35 <= x <= 64 and v in (24, 25, 26, 27):
                c = (255, 210, 255)  # the glint in a lens
            elif y >= 134 and x >= 55 and v in (24, 25, 26, 27):
                c = {24: (36, 36, 145), 25: (36, 72, 182), 26: (72, 109, 255), 27: (145, 182, 255)}[v]
            elif trousers and v in (28, 29, 30):
                c = {28: (109, 0, 0), 29: (172, 18, 18), 30: (218, 45, 36)}[v]
            elif jacket and v in dark and not (v == 17 and edge):
                c = {17: (63, 32, 9), 28: (105, 58, 22), 29: (145, 86, 36), 30: (191, 127, 63)}[v]
            out[x, y] = c
    return out


def select_screen(rom):
    screen, timeline, scene = _scene(rom)
    colours = [tuple(md_color(w)[:3]) for w in scene["colours"]]
    shown = {}  # what is on screen on the frame of the pose: (left, top, width, height) -> picture
    for number, first, end, x, y, *_ in scene["elements"]:
        picture = timeline.pictures[number]
        if first <= POSE < end:
            shown[(x >> 16) + picture[0], (y >> 16) + picture[1], picture[2], picture[3]] = picture

    def find(x, y, width=None):
        for key, picture in shown.items():
            if key[0] == x and key[1] == y and width in (None, key[2]):
                return picture
        raise ValueError("the hero's scene is not as expected")

    canvas = [(0, 0, 0)] * (WIDTH * HEIGHT)

    def put(x, y, c):
        if 0 <= x < WIDTH and 0 <= y < HEIGHT:
            canvas[y * WIDTH + x] = c

    def stamp(picture, left, top, mirrored=False):
        _, _, width, height, pixels = picture
        for y in range(height):
            for x in range(width):
                v = pixels[y * width + x]
                if v:
                    put(left + (width - 1 - x if mirrored else x), top + y, colours[v])

    back = find(0, 0, WIDTH)
    for y in range(HEIGHT):
        for x in range(WIDTH // 2):
            v = back[4][y * WIDTH + AXIS + x]
            put(WIDTH // 2 + x, y, colours[v])
            put(WIDTH // 2 - 1 - x, y, colours[v])
    for top in (79, 119):  # the sides of the two boxes, to both hands
        side = find(96, top)
        stamp(side, 184, top)
        stamp(side, 136 - side[2], top, True)
    crate = find(48, 128, 48)
    for left in (88, 136, 184):
        stamp(crate, left, 176)
    stamp(find(48, 80, 48), 136, 80)  # the stack as it is, so that its letter reads
    stamp(crate, 136, 128)
    kid = find(104, 30)
    start = 104 - AXIS + WIDTH // 2
    for (x, y), c in _second(kid, lambda v: colours[v]).items():
        put(start + x, 30 + y, c)
    stamp(kid, WIDTH - start - kid[2], 30, True)

    # The letters, in the colours of that scene's own.
    record = u16(rom, TEXT + 2)
    letters = [screen.plane([[(record + g) & 0xFFFF]]) for g in range(GLYPHS)]

    # One palette for all of it: entry 0 is see-through.
    palette = [(0, 0, 0)]
    index = {}

    def entry(c):
        if c not in index:
            index[c] = len(palette)
            palette.append(c)
        return index[c]

    whole = bytearray(entry(c) for c in canvas)
    pictures = [(0, 0, WIDTH, HEIGHT, bytes(whole))]
    for left, top, width, height, pixels in letters:
        pictures.append((left, top, width, height, bytes(entry(colours[v]) if v else 0 for v in pixels)))
    if len(palette) > 64:
        raise ValueError("the selection screen has more colours than a palette holds")

    out = Timeline()
    out.pictures = pictures
    made = out.scene(1, [0] * 64, fade_in=0)
    data = bytearray(out.data())
    # its colours are not all the console's, so they are written over the scene's: after the header, the pictures, the
    # scene's count and its three numbers and end colour
    at = 8 + sum(8 + len(p[4]) for p in pictures) + 2 + 6 + 3
    for i, c in enumerate(palette):
        data[at + 3 * i:at + 3 * i + 3] = bytes(c)
    assert made is out.scenes[0]
    return bytes(data)
