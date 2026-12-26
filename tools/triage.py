#!/usr/bin/env python3
"""Says what the long games of long_play.py differ about: how much of each is identical, whether the difference comes
from chance, and what surrounds the player where it starts.

triage.py ROM [--frames N] [--seeds N] [--helmet N] [--out FILE] [LEVEL ...]   (levels in hex; 1..69 by default)
triage.py --summary FILE...

Chance is told apart by playing the original a second time with its random number state scrambled: if it then parts
from itself no later than the engine does, the engine is not to blame for that game. One line per game is written:
level, seed, identical frames, frames played, field ("ok" if none), kind, detail. Run with `python -I -B` from the
repository root.
"""
import argparse
import collections
import os
import struct
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from compare_play import CONSOLE, SETTLE, TRACE
from emu import Emu
from long_play import first_difference, original, script_of

RNG_STATE, RNG_BYTES = 0xFFFBDA, 55  # the lagged generator of 0x9FE
ROWS = 0xFF4A04                      # one word per map row: the low half of its address
NEAR = 48                            # pixels


def engine(level, age, helmet, parts):
    script = "wait 1; " + "; ".join("%s %d" % p for p in parts)
    run = subprocess.run([TRACE, "assets_generated/wsl/level_%02x.wsl" % level, str(age), script, helmet, "x"],
                         capture_output=True, text=True, check=True, timeout=120)
    states = [((int(w[1]), int(w[2])), int(w[5]), int(w[6]), int(w[7]), int(w[8]))
              for w in map(str.split, run.stdout.split("\n")) if w]
    return states, run.stderr.split("\n")


def play(machine, parts, frames):
    """Replays the first `frames` frames of the script."""
    for names, count in parts:
        held = "+".join(filter(None, (CONSOLE.get(n, n) for n in names.split("+"))))
        for _ in range(count):
            if frames <= 0:
                return
            machine.run(1, held)
            frames -= 1


def cell(machine, x, y):
    if x < 0 or y < 0:
        return 0
    return machine.u16((0xFF0000 | machine.u16(ROWS + 2 * (y // 16))) + 2 * (x // 16))


def surroundings(machine):
    """What the original's map holds around the player."""
    p = machine.player()
    x, y = machine.u16(p + 0x1A), machine.u16(p + 0x1E) - machine.top_margin()
    half = machine.u16(0xFFFA78)
    tall = 16 if machine.u16(machine.HELMET) in (5, 9) else 32
    kinds = lambda xs, ys: {cell(machine, i, j) & 0x7000 for i in xs for j in ys}
    found = []
    if kinds((x - half - 8, x, x + half + 8), (y - 8, y, y + 8)) & {0x4000, 0x5000}:
        found.append("slope")
    body = range(y - tall + 2, y, 8)
    if 0x6000 in kinds((x - half - 2, x + half + 2), body):
        found.append("wall")
    if 0x6000 in kinds((x - half, x, x + half), (y - tall - 6,)):
        found.append("ceiling")
    found.append("ground" if kinds((x - half, x, x + half), (y + 1,)) & {0x4000, 0x5000, 0x6000} else "air")
    special = [w for w in (cell(machine, i, j) for i in (x - half - 2, x, x + half + 2)
                           for j in (y - tall - 2, y - tall // 2, y + 1)) if w & 0x8000 and w & 0x6000 == 0x6000]
    if special:
        found.append("block%x" % ((special[0] >> 8) & 0xF))
    return found


def enemies_near(lines, frame, at):
    found = set()
    for line in lines:
        w = line.split()
        if len(w) > 5 and w[0] == "f%d" % frame and w[3] == "at":
            if abs(int(w[4]) - at[0]) <= NEAR and abs(int(w[5]) - at[1]) <= NEAR:
                found.add("%s%s" % (w[1], w[2]))
    return sorted(found)


def examine(machine, start, level, seed, helmet, frames):
    machine.load(start)
    machine.warp(level, helmet=helmet)
    warped = machine.save()
    machine.run(SETTLE)
    age, worn = machine.since_start + SETTLE, machine.u16(machine.HELMET)
    begin = machine.save()
    parts = script_of(level, seed, frames)
    theirs = original(machine, parts)
    ours, lines = engine(level, age, "+%d" % helmet if helmet else str(worn), parts)
    with open("assets_generated/wsl/level_%02x.wsl" % level, "rb") as f:
        data = f.read()
    bottom = struct.unpack_from("<H", data, data.find(b"INFO") + 10)[0] * 16
    found = first_difference(theirs, ours, bottom)
    if not found:
        if len(theirs) < MIN_FRAMES:  # the original's player was gone almost at once: nothing was compared
            return len(theirs), len(theirs), "empty", "empty", ""
        return len(theirs), len(theirs), "ok", "ok", ""
    at, field = found

    # twice, scrambled before and after the level settles: enemies draw at their creation and as they go
    end = at + 30
    for state, wait in ((start, None), (warped, SETTLE), (begin, 0)):
        machine.load(state)
        for i in range(RNG_BYTES):
            machine.poke8(RNG_STATE + i, machine.u8(RNG_STATE + i) ^ (0x5B + 37 * i))
        if wait is None:  # before the level is built
            machine.warp(level, helmet=helmet)
            wait = SETTLE
        machine.run(wait)
        if not machine.player():
            continue
        again = original(machine, parts)
        if first_difference(theirs[:end], again[:end], bottom) or len(again) < min(end, len(theirs)):
            return at, len(theirs), field, "chance", ""

    machine.load(begin)
    play(machine, parts, at + 1)
    around = surroundings(machine) if machine.player() else []
    near = enemies_near(lines, at, ours[at][0])
    changed = any(theirs[i][2] != theirs[at][2] for i in range(max(0, at - 100), at))
    if at < 3:
        kind = "start"
    elif changed or theirs[at][2] != ours[at][2]:
        kind = "helmet"
    elif near:
        kind = "enemy"
    else:
        kind = next((k for k in ("slope", "wall", "ceiling") if k in around), around[-1] if around else "gone")
    return at, len(theirs), field, kind, " ".join(near + around)


MIN_FRAMES = 100


def summary(paths):
    games = []
    for path in paths:
        with open(path) as f:
            games += [line.rstrip("\n").split("\t") for line in f if line.count("\t") >= 6]
    empty = sum(g[4] == "empty" for g in games)
    if empty:
        print("%d games compared nothing (under %d frames) and are left out" % (empty, MIN_FRAMES))
        games = [g for g in games if g[4] != "empty"]
    bad = [g for g in games if g[4] != "ok"]
    played = sum(int(g[3]) for g in games)
    print("games %d, identical %d, frames identical before the first difference %.1f%%"
          % (len(games), len(games) - len(bad), 100 * sum(int(g[2]) for g in games) / max(1, played)))
    for title, key in (("kind", lambda g: g[5]), ("field and kind", lambda g: g[4] + " " + g[5])):
        print("-- by " + title)
        for name, n in collections.Counter(map(key, bad)).most_common():
            print("%5d  %s" % (n, name))
    print("-- enemy types at hit point differences")
    types = collections.Counter(t for g in bad if g[4] == "hp" and g[5] == "enemy"
                                for t in g[6].split() if t.startswith(("type", "shot")))
    for name, n in types.most_common(15):
        print("%5d  %s" % (n, name))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("rom", nargs="?")
    parser.add_argument("levels", nargs="*", type=lambda v: int(v, 16))
    parser.add_argument("--frames", type=int, default=1500)
    parser.add_argument("--seeds", type=int, default=6)
    parser.add_argument("--helmet", type=int, default=0)
    parser.add_argument("--out")
    parser.add_argument("--summary", nargs="+")
    a = parser.parse_args()
    if a.summary:
        summary(a.summary)
        return
    machine = Emu(a.rom)
    machine.boot()
    machine.warp(2)
    machine.warp(0x31)
    start = machine.save()
    out = open(a.out, "w") if a.out else sys.stdout
    for level in a.levels or range(1, 106):
        for seed in range(a.seeds):
            try:
                row = examine(machine, start, level, seed, a.helmet, a.frames)
            except (RuntimeError, subprocess.SubprocessError, IndexError) as e:
                print("%02x s%d: %s" % (level, seed, e), file=sys.stderr)
                continue
            print("%02x\t%d\t%d\t%d\t%s\t%s\t%s" % ((level, seed) + row), file=out, flush=True)


if __name__ == "__main__":
    main()
