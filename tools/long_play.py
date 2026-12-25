#!/usr/bin/env python3
"""Plays long, repeatable random games on every level, on the original and on the engine, and prints the first thing
that differs: the position, the hit points, the helmet, the diamonds or the score.

long_play.py ROM [--frames N] [--seeds N] [--helmet N] [--show] [LEVEL ...]   (levels in hex; 1..69 by default)

A game is a chain of button holds picked from the level number and the seed, leaning to the right so it gets somewhere.
--helmet N puts that helmet on (1..9) once the level has started.
--show prints the script and the 20 frames before the difference. Needs the converted assets and the built game. Run
with `python -I -B` from the repository root.
"""
import argparse
import os
import random
import struct
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from compare_play import CONSOLE, SETTLE, TRACE
from emu import Emu

MOVES = (("right", 6), ("right+run", 5), ("right+jump", 4), ("right+run+jump", 4), ("jump", 2), ("wait", 2),
         ("left", 2), ("left+run", 1), ("left+jump", 2), ("down", 1), ("down+right", 1), ("up", 1), ("special", 1))
DIAMONDS, SCORE = 0xFFFC42, 0xFFFC4C
FIELDS = ("position", "hp", "helmet", "diamonds", "score")
# Frames a difference must last: the two need not change a figure on the same frame. The original changes the helmet
# number only once the old one has come off, some 80 frames after the engine does.
STAYS = {"position": 8, "hp": 8, "helmet": 130, "diamonds": 8, "score": 8}


def script_of(level, seed, frames):
    pick = random.Random(level * 1000 + seed)
    parts, total = [("wait", 10)], 10
    while total < frames:
        names = pick.choices([m for m, _ in MOVES], [w for _, w in MOVES])[0]
        count = pick.randint(4, 40)
        parts.append((names, count))
        total += count
    return parts


def original(machine, parts):
    states = []
    for names, count in parts:
        held = "+".join(filter(None, (CONSOLE.get(n, n) for n in names.split("+"))))
        for _ in range(count):
            machine.run(1, held)
            p = machine.player()
            if not p or not machine.u16(machine.HEALTH):
                return states
            states.append(((machine.u16(p + 0x1A), machine.u16(p + 0x1E) - machine.top_margin()),
                           machine.u16(machine.HEALTH), machine.u16(machine.HELMET), machine.u16(DIAMONDS),
                           machine.u32(SCORE)))
    return states


def engine(level, age, helmet, parts):
    script = "wait 1; " + "; ".join("%s %d" % p for p in parts)
    out = subprocess.run([TRACE, "assets_generated/wsl/level_%02x.wsl" % level, str(age), script, helmet],
                         capture_output=True, text=True, check=True, timeout=120).stdout.split("\n")
    states = []
    for w in map(str.split, out):
        if w:
            states.append(((int(w[1]), int(w[2])), int(w[5]), int(w[6]), int(w[7]), int(w[8])))
    return states


def differs(a, b, field):
    if field == 0:
        return max(abs(a[0][0] - b[0][0]), abs(a[0][1] - b[0][1])) > 2
    return a[field] != b[field]


def first_difference(theirs, ours, bottom):
    runs = [0] * len(FIELDS)
    for i, (a, b) in enumerate(zip(theirs, ours)):
        if max(a[0][1], b[0][1]) >= bottom:
            break  # a fall off the level
        # the figures the game started with are not compared, only what changes them
        for f in range(len(FIELDS)):
            x, y = (a, b) if f in (0, 1, 2) else (((0, 0), 0, 0, a[3] - theirs[0][3], a[4] - theirs[0][4]),
                                                   ((0, 0), 0, 0, b[3] - ours[0][3], b[4] - ours[0][4]))
            runs[f] = runs[f] + 1 if differs(x, y, f) else 0
            if runs[f] == STAYS[FIELDS[f]]:
                return i - runs[f] + 1, FIELDS[f]
    return None


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("rom")
    parser.add_argument("levels", nargs="*", type=lambda v: int(v, 16))
    parser.add_argument("--frames", type=int, default=1500)
    parser.add_argument("--seeds", type=int, default=3)
    parser.add_argument("--helmet", type=int, default=0)
    parser.add_argument("--show", action="store_true")
    a = parser.parse_args()
    machine = Emu(a.rom)
    machine.boot()
    machine.warp(2)
    machine.warp(0x31)
    start = machine.save()
    for level in a.levels or range(1, 106):
        out = []
        for seed in range(a.seeds):
            machine.load(start)
            try:
                machine.warp(level, helmet=a.helmet)
            except RuntimeError as e:
                out.append("s%d %s" % (seed, e))
                continue
            machine.run(SETTLE)
            age, helmet = machine.since_start + SETTLE, machine.u16(machine.HELMET)
            parts = script_of(level, seed, a.frames)
            theirs = original(machine, parts)
            ours = engine(level, age, "+%d" % a.helmet if a.helmet else str(helmet), parts)
            path = "assets_generated/wsl/level_%02x.wsl" % level
            with open(path, "rb") as f:
                data = f.read()
            bottom = struct.unpack_from("<H", data, data.find(b"INFO") + 10)[0] * 16
            found = first_difference(theirs, ours, bottom)
            if found:
                at, what = found
                out.append("s%d f%d/%d %s o=%s e=%s" % (seed, at, len(theirs), what, theirs[at], ours[at]))
                if a.show:
                    print("; ".join("%s %d" % p for p in parts))
                    for i in range(max(0, at - 20), min(at + 8, len(theirs), len(ours))):
                        print(i, theirs[i], ours[i])
            else:
                out.append("s%d ok %d" % (seed, len(theirs)))
        print("%02x" % level, " | ".join(out), flush=True)


if __name__ == "__main__":
    main()
