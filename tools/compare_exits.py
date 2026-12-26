"""Leaves every level by each of its ways out, on the original and on the engine, and compares where one arrives.

    python -I -B tools/compare_exits.py <rom> [LEVEL (hex)...]

The player is put on each exit block (and at the flag) and held in good health until the level is left. Printed: the
level and point reached on both sides when they differ.
"""
import os
import struct
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from compare_play import TRACE  # noqa: E402
from emu import Emu  # noqa: E402

HEALTH, LEVEL = 0xFFFC40, 0xFFFC44
SETTLED = 60  # frames after arriving
NEAR = 2      # pixels


def path(level):
    return "assets_generated/wsl/level_%02x.wsl" % level


def chunks(level):
    data = open(path(level), "rb").read()
    out, at = {}, 8
    while at + 8 <= len(data):
        size = struct.unpack_from("<I", data, at + 4)[0]
        out[data[at:at + 4].decode()] = data[at + 8:at + 8 + size]
        at += 8 + size
    return out


def ways_out(level):
    """[(name, x, y to stand at)] in the original's coordinates."""
    c = chunks(level)
    width, _, _, _, gx, gy = struct.unpack("<HHhhhh", c["INFO"])
    out, seen = [], set()
    exits = c.get("EXIT", b"\0\0")
    for i in range(struct.unpack_from("<H", exits)[0]):
        cell, to, x, y = struct.unpack_from("<IHhh", exits, 2 + 10 * i)
        if (to, x, y) not in seen:
            seen.add((to, x, y))
            bx, by = cell % width, cell // width
            out.append(("exit %02x(%d,%d)" % (to, x, y), bx * 16 + 8, by * 16 - 1))
    if "NEXT" in c:
        out.append(("flag", gx, gy - 1))
    return out


def engine(level, script):
    run = subprocess.run([TRACE, path(level), "0", script], capture_output=True, text=True, timeout=120)
    finish = [l.split()[1:] for l in run.stderr.split("\n") if l.startswith("finish ")]
    rows = [l.split() for l in run.stdout.split("\n") if l]
    return (list(map(int, finish[0])) if finish else None), rows


def original(machine, level, x, y):
    """(level reached, x, y) or None if the level is not left."""
    top = machine.top_margin()
    player = machine.player()
    for offset, value in ((0x1A, x), (0x1C, 0), (0x1E, y + top), (0x20, 0), (0x26, 0), (0x28, 0), (0x2A, 0), (0x2C, 0)):
        machine.poke16(player + offset, value)
    lives = machine.u16(machine.LIVES)
    for i in range(2000):  # the flag's level ends with a count; an exit block may lead back into its own level
        machine.poke16(HEALTH, 3)
        machine.run(1, "start" if i > 400 and i % 60 == 59 else "")
        if not machine.player() or machine.u16(LEVEL) != level:
            break
    else:
        return None
    if machine.u16(machine.LIVES) < lives:
        return "died"
    for i in range(1500):  # out of the old level
        if not machine.player():
            break
        machine.run(1, "start" if i % 60 == 59 else "")
    for i in range(1500):  # into the new one: an exit block shows no card, so the frames count from the arrival
        if machine.player():
            break
        machine.run(1, "start" if i % 60 == 59 else "")
    else:
        return None
    machine.run(SETTLED)
    if not machine.player():
        return None
    p = machine.player()
    return machine.u16(LEVEL), machine.u16(p + 0x1A), machine.u16(p + 0x1E) - machine.top_margin()


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    levels = [int(a, 16) for a in sys.argv[2:]] or [n for n in range(1, 106) if os.path.exists(path(n))]
    machine = Emu(sys.argv[1])
    machine.boot()
    machine.warp(2)
    machine.warp(0x31)
    base = machine.save()
    tried = agreed = 0
    for level in levels:
        ways = ways_out(level)
        if not ways:
            continue
        machine.load(base)
        try:
            machine.warp(level, after=4)  # later, the enemies of some levels have already thrown the player off
        except RuntimeError as error:
            print("level %02x: %s" % (level, error), flush=True)
            continue
        here = machine.save()
        for name, x, y in ways:
            machine.load(here)
            try:
                theirs = original(machine, level, x, y)
            except RuntimeError as error:
                print("level %02x %s: original: %s" % (level, name, error), flush=True)
                continue
            finish, _ = engine(level, ("" if name == "flag" else "alone; ") +  # a boss has to stay: its flag waits for it
                               "at %d %d; wait 400" % (x, y))
            ours = None
            if finish:
                to, to_point, tx, ty = finish
                _, rows = engine(to, ("arrive %d %d; " % (tx, ty) if to_point else "") + "wait %d" % SETTLED)
                ours = (to, int(rows[-1][1]), int(rows[-1][2]))
            if theirs == "died":  # nothing to compare: something got to him while he stood there
                print("level %02x %s: the original's player dies there" % (level, name), flush=True)
                continue
            tried += 1
            same = (theirs is None and ours is None) or (
                theirs is not None and ours is not None and theirs[0] == ours[0]
                and abs(theirs[1] - ours[1]) <= NEAR and abs(theirs[2] - ours[2]) <= NEAR)
            agreed += same
            if not same or theirs is None:
                print("level %02x %-18s from (%d,%d): original %s engine %s%s" % (level, name, x, y, theirs, ours,
                                                                              "" if not same else " (neither leaves)"),
                      flush=True)
    print("%d ways out tried, %d the same" % (tried, agreed))


if __name__ == "__main__":
    main()
