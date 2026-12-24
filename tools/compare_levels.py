#!/usr/bin/env python3
"""Pictures of the start of levels, the original (left, run in tools/emu.py) beside the engine (right).

compare_levels.py ROM [LEVEL ...]   (levels in hex; all of them without arguments)
Writes scratch/compare/XX.ppm per level and sheet_N.png with several levels each. Needs the converted assets and the
built game. Run with `python -I -B` from the repository root. The pictures come from the ROM: never commit them.
"""
import os
import struct
import subprocess
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from emu import Emu

GAME = os.path.join("build", "local-win", "wildside.exe")
OUT = os.path.join("scratch", "compare")
WIDTH, HEIGHT, PER_SHEET, FRAMES = 320, 224, 6, 185


def read_ppm(path):
    with open(path, "rb") as f:
        magic, size, maximum, pixels = f.read().split(b"\n", 3)
    width, height = map(int, size.split())
    return width, height, pixels


def fitted(path):
    """The picture as HEIGHT rows of WIDTH pixels, cut or padded."""
    width, height, pixels = read_ppm(path)
    rows = []
    for y in range(HEIGHT):
        row = pixels[y * width * 3:(y * width + min(width, WIDTH)) * 3] if y < height else b""
        rows.append(row + b"\x00" * (WIDTH * 3 - len(row)))
    return rows


# the console has 8 levels a channel; the two programs scale them to bytes a little differently
LEVEL = bytes((v * 7 + 127) // 255 for v in range(256))


def difference(left, right):
    """Share of the pixels, below the status bar, whose colours differ."""
    differing = total = 0
    for a, b in zip(left[56:], right[56:]):
        x, y = a.translate(LEVEL), b.translate(LEVEL)
        total += WIDTH
        differing += sum(x[i:i + 3] != y[i:i + 3] for i in range(0, 3 * WIDTH, 3))
    return differing / total


def write_png(path, width, rows):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))

    raw = b"".join(b"\x00" + row for row in rows)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, len(rows), 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    levels = [int(a, 16) for a in sys.argv[2:]] or list(range(106))
    os.makedirs(OUT, exist_ok=True)
    machine = Emu(sys.argv[1])
    machine.boot()
    first = machine.save()
    machine.warp(2)  # some levels cannot be reached from the first one (the death goes another way)
    machine.warp(0x31)  # and some only from here
    start = machine.save()
    env = dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy")
    pairs, scores = [], []
    for level in levels:
        original = os.path.join(OUT, "%02x_original.ppm" % level)
        ported = os.path.join(OUT, "%02x.ppm" % level)
        try:
            machine.load(start if level else first)
            if level:
                machine.warp(level)
            else:
                machine.run(1)  # a loaded state has no picture until a frame has run
            machine.shot(original)
        except RuntimeError as error:
            print("level %02x: %s" % (level, error))
            continue
        subprocess.run([GAME, "--level", "assets_generated/wsl/level_%02x.wsl" % level, "--frames", str(FRAMES),
                        "--dump", ported], env=env, check=True, capture_output=True, timeout=100)
        gap = [b"\xff\x00\xff" * 4] * HEIGHT
        left, right = fitted(original), fitted(ported)
        pairs.append([a + g + b for a, g, b in zip(left, gap, right)])
        scores.append((difference(left, right), level))
    width = 2 * WIDTH + 4
    for first in range(0, len(pairs), PER_SHEET):
        rows = []
        for pair in pairs[first:first + PER_SHEET]:
            rows += pair + [b"\xff\xff\x00" * width] * 4
        name = os.path.join(OUT, "sheet_%02d.png" % (first // PER_SHEET))
        write_png(name, width, rows)
        print(name, " ".join("%02x" % l for l in levels[first:first + PER_SHEET]))
    print("most different:", ", ".join("%02x %.0f%%" % (l, 100 * d) for d, l in sorted(scores, reverse=True)[:20]))


if __name__ == "__main__":
    main()
