#!/usr/bin/env python3
"""Plays the same buttons on the original (tools/emu.py) and on the whole game (wildside --script) and puts their
pictures side by side, the original above.

play.py ROM "start 5; wait 120" [--level N] [--port-script S] [--every K] [--out DIR] [--from STEP]

Without --level both begin at power-on (the two boots do not take the same time: give the port its own script with
--port-script). With --level N (hex) both begin inside that level. Buttons: up down left right jump run special start
wait, joined by '+'. Writes DIR/sheet_NN.png and prints what the port was showing at each picture.
Needs the converted assets and the built game. Run with `python -I -B` from the repository root.
"""
import argparse
import glob
import os
import struct
import subprocess
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from compare_play import CONSOLE, SETTLE
from emu import Emu

GAME = os.path.join("build", "local-win", "wildside.exe")
ASSETS = os.path.join("assets_generated", "wsl")
WIDTH, HEIGHT, COLUMNS, ROWS = 320, 224, 4, 4  # pictures a sheet: COLUMNS x ROWS pairs


def steps(script):
    for part in script.split(";"):
        if part.strip():
            names, count = part.split()
            yield names, int(count)


def original(rom, script, level, every, start):
    machine = Emu(rom)
    if level is not None:
        machine.boot()
        if level:
            machine.warp(2)
            machine.warp(0x31)
            machine.warp(level)
        machine.run(SETTLE)
    # how long the level has been running: the port waits as long, so that what moves by itself is where it is here
    age = machine.since_start + SETTLE if level is not None else 0
    shots, step = {}, 0
    for names, count in steps(script):
        held = "+".join(filter(None, (CONSOLE.get(n, n) for n in names.split("+"))))
        for _ in range(count):
            machine.run(1, held)
            if step % every == 0 and step >= start:
                shots[step] = machine.rgb()
            step += 1
    return shots, age


def port(script, level, every, start, out, age):
    folder = os.path.join(out, "port")
    os.makedirs(folder, exist_ok=True)
    for old in glob.glob(os.path.join(folder, "shot_*.ppm")):
        os.remove(old)
    name = os.path.join(ASSETS, "level_%02x.wsl" % (level or 0))
    extra = []
    if level is not None:  # the pictures must fall on the same steps: pad to a multiple of `every`
        extra = ["--play"]
        script = "wait %d; %s" % (age, script)
    command = [GAME, "--level", name, "--script", script, "--shots", folder, "--every", "1" if age % every else str(every)]
    command += extra
    subprocess.run(command, check=True, env=dict(os.environ, SDL_VIDEODRIVER="dummy"), timeout=1200)
    shots = {}
    for path in glob.glob(os.path.join(folder, "shot_*.ppm")):
        step = int(os.path.basename(path)[5:10])
        if step - age >= start and (step - age) % every == 0:
            with open(path, "rb") as f:
                magic, size, _, pixels = f.read().split(b"\n", 3)
            w, h = map(int, size.split())
            shots[step - age] = (w, h, pixels)
    with open(os.path.join(folder, "log.txt")) as f:
        for line in f:
            step, rest = line.split(" ", 1)
            if int(step) - age >= start and (int(step) - age) % every == 0:
                print(int(step) - age, rest.strip())
    return shots


def png(path, width, height, pixels):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    raw = b"".join(b"\0" + pixels[y * width * 3:(y + 1) * width * 3] for y in range(height))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def sheets(out, first, second):
    for old in glob.glob(os.path.join(out, "sheet_*.png")):
        os.remove(old)
    keys = sorted(set(first) | set(second))
    wide, high = COLUMNS * (WIDTH + 4), ROWS * (2 * HEIGHT + 12)
    for number in range(0, len(keys), COLUMNS * ROWS):
        canvas = bytearray(b"\xff" * (wide * high * 3))
        for slot, key in enumerate(keys[number:number + COLUMNS * ROWS]):
            left, top = slot % COLUMNS * (WIDTH + 4), slot // COLUMNS * (2 * HEIGHT + 12)
            for half, shots in enumerate((first, second)):
                if key not in shots:
                    continue
                w, h, pixels = shots[key]
                for y in range(min(h, HEIGHT)):
                    at = ((top + half * (HEIGHT + 2) + y) * wide + left) * 3
                    canvas[at:at + min(w, WIDTH) * 3] = pixels[y * w * 3:(y * w + min(w, WIDTH)) * 3]
        path = os.path.join(out, "sheet_%02d.png" % (number // (COLUMNS * ROWS)))
        png(path, wide, high, bytes(canvas))
        print(path, "steps", keys[number], "to", keys[min(number + COLUMNS * ROWS, len(keys)) - 1])


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("rom")
    parser.add_argument("script")
    parser.add_argument("--port-script")
    parser.add_argument("--level", type=lambda v: int(v, 16))
    parser.add_argument("--every", type=int, default=30)
    parser.add_argument("--from", dest="start", type=int, default=0)
    parser.add_argument("--out", default=os.path.join("scratch", "play"))
    a = parser.parse_args()
    os.makedirs(a.out, exist_ok=True)
    first, age = original(a.rom, a.script, a.level, a.every, a.start)
    second = port(a.port_script or a.script, a.level, a.every, a.start, a.out, age)
    sheets(a.out, first, second)


if __name__ == "__main__":
    main()
