"""Follows a boss on the original and on the engine with the player put at one spot and kept in good health.

    python -I -B tools/compare_boss.py <rom> LEVEL X Y [--frames N] [--every N]     (LEVEL in hex: 10, 1e, 2a, 33)

Printed every --every frames: the player and the boss's parts (types 30 to 36) on both sides, and at the end the first
frame at which a part of the engine has no part of the original within 3 pixels.
"""
import argparse
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from compare_enemies import original_objects  # noqa: E402
from compare_play import TRACE  # noqa: E402
from emu import Emu  # noqa: E402

PARTS = range(30, 37)
NEAR = 3
HEALTH = 0xFFFC40


def original(machine, level, x, y, frames):
    machine.warp(2)
    machine.warp(0x31)
    machine.warp(level, after=0)
    age, top = machine.since_start, machine.top_margin()
    p = machine.player()
    for offset, value in ((0x1A, x), (0x1C, 0), (0x1E, y + top), (0x20, 0), (0x26, 0), (0x28, 0), (0x2A, 0), (0x2C, 0)):
        machine.poke16(p + offset, value)
    rows = []
    for _ in range(frames):
        machine.poke16(HEALTH, 3)
        machine.run(1)
        p = machine.player()
        if not p:
            break
        parts = {k: sorted(v) for k, v in original_objects(machine).items() if k in PARTS}
        rows.append(((machine.u16(p + 0x1A), machine.u16(p + 0x1E) - top), parts))
    return age, rows


def engine(level, age, x, y, frames):
    run = subprocess.run([TRACE, "assets_generated/wsl/level_%02x.wsl" % level, str(age),
                          "safe; at %d %d; wait %d" % (x, y, frames), "0", "enemies"],
                         capture_output=True, text=True, check=True, timeout=120)
    rows = [((int(w[1]), int(w[2])), {}) for w in map(str.split, run.stdout.split("\n")) if w]
    for line in run.stderr.split("\n"):
        w = line.split()
        if len(w) > 5 and w[1] == "type" and int(w[2]) in PARTS:
            rows[int(w[0][1:])][1].setdefault(int(w[2]), []).append((int(w[4]), int(w[5]) + 1))  # traced 1 high
        elif len(w) > 5 and w[1] == "shot":  # thrown things, and the last boss's little head
            rows[int(w[0][1:])][1].setdefault("shot%s" % w[2], []).append((int(w[4]), int(w[5])))
    for _, parts in rows:
        for v in parts.values():
            v.sort()
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("rom")
    parser.add_argument("level", type=lambda s: int(s, 16))
    parser.add_argument("x", type=int)
    parser.add_argument("y", type=int)
    parser.add_argument("--frames", type=int, default=900)
    parser.add_argument("--every", type=int, default=100)
    a = parser.parse_args()
    machine = Emu(a.rom)
    machine.boot()
    age, theirs = original(machine, a.level, a.x, a.y, a.frames)
    ours = engine(a.level, age, a.x, a.y, a.frames)
    first, player_first, worst = {}, None, {}
    for f, ((op, o), (ep, e)) in enumerate(zip(theirs, ours)):
        if player_first is None and max(abs(op[0] - ep[0]), abs(op[1] - ep[1])) > NEAR:
            player_first = f
        # the original has more pieces than the engine (columns, eyes): each of the engine's has to be found there
        all_theirs = [place for places in o.values() for place in places]
        for kind, places in e.items():
            for x, y in places:
                if not (0 < x and 0 < y):
                    continue  # above the level: the original's list leaves those out
                off = min((max(abs(x - i), abs(y - j)) for i, j in all_theirs), default=999)
                if off > NEAR:
                    count = first.get(kind, (0, f, f))[0]
                    first[kind] = (count + 1, first.get(kind, (0, f, f))[1], f)
                if off < 999:
                    worst[kind] = max(worst.get(kind, 0), off)
        if f % a.every == 0:
            print("%4d orig %s %s\n     eng  %s %s" % (f, op, o, ep, e))
    print("level %02x, %d frames; player first apart at %s; engine parts without a match (times, first frame, last): %s; worst distance %s"
          % (a.level, min(len(theirs), len(ours)), player_first, first or "none", worst))


if __name__ == "__main__":
    main()
