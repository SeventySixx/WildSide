#!/usr/bin/env python3
"""Compares where the enemies are, in the original and in the engine, on a level with the player standing still.

compare_enemies.py ROM [--early] [LEVEL ...]   (levels in hex; all by default). With --early the comparison
starts as the level does, before the two sides can drift apart or the player be hurt. Needs the converted assets and the built game.
Run with `python -I -B` from the repository root. For each enemy type it prints how many were seen by each side and
the worst distance between an engine enemy and the nearest original one of that type.
"""
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from emu import Emu

TRACE = os.path.join("build", "local-win", "ws_trace.exe")
AT = (20, 80, 200)  # frames after the settling
EARLY = (5, 30, 60)
SLOTS = (0xFF2578 - 20 * 0x4C, 0xFF2578 + 60 * 0x4C)


def original_objects(machine):
    """{type: [(x, y)]} of the objects in the slots of work RAM (0x4C bytes each, type at +0x3A, flags above)."""
    found = {}
    for at in range(SLOTS[0], SLOTS[1], 0x4C):
        kind = machine.u16(at + 0x3A) & 0x3FFF
        x, y = machine.u16(at + 0x1A), machine.u16(at + 0x1E) - machine.top_margin()
        if kind < 38 and 0 < x < 0x2000 and 0 < y < 0x1000:
            found.setdefault(kind, []).append((x, y))
    return found


def engine_objects(level, age, at):
    """The same from ws_trace, one dictionary for each of the frames in AT."""
    run = subprocess.run([TRACE, "assets_generated/wsl/level_%02x.wsl" % level, str(age), "wait %d" % (at[-1] + 1),
                          "0", "enemies"], capture_output=True, text=True, check=True, timeout=60)
    frames = {f: {} for f in at}
    for line in run.stderr.split("\n"):
        w = line.split()
        if w and w[1] == "type" and int(w[0][1:]) in frames:
            frames[int(w[0][1:])].setdefault(int(w[2]), []).append((int(w[4]), int(w[5])))
    return frames


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    early = "--early" in sys.argv
    at = EARLY if early else AT
    levels = [int(a, 16) for a in sys.argv[2:] if a != "--early"] or list(range(1, 106))
    machine = Emu(sys.argv[1])
    machine.boot()
    machine.warp(2)
    machine.warp(0x31)
    start = machine.save()
    for level in levels:
        try:
            machine.load(start)
            machine.warp(level, 0 if early else 120)
        except RuntimeError as error:
            print("level %02x: %s" % (level, error))
            continue
        ours = engine_objects(level, machine.since_start, at)
        done, notes = 0, {}
        for frame in at:
            machine.run(frame + 1 - done)
            done = frame + 1
            theirs = original_objects(machine)
            for kind, places in ours[frame].items():
                for x, y in places:
                    near = min((max(abs(x - a), abs(y - b)) for a, b in theirs.get(kind, [])), default=999)
                    notes.setdefault(kind, []).append(near)
        bad = {k: v for k, v in notes.items() if max(v) > 3}
        print("level %02x: %s" % (level, " ".join("%d:%d/%d max %d" % (k, sum(d <= 3 for d in v), len(v), max(v))
                                                   for k, v in sorted(bad.items())) or "ok (%d)" % sum(
            len(v) for v in notes.values())), flush=True)


if __name__ == "__main__":
    main()
