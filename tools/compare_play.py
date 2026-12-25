#!/usr/bin/env python3
"""Plays the same buttons on the original (tools/emu.py) and on the engine (ws_trace) and prints where they part.

compare_play.py ROM LEVEL "right 60; right+jump 20; wait 40" [--helmet N] [--all]   (LEVEL in hex)
Buttons: up down left right jump run special wait, joined by '+'. Needs the converted assets and the built game.
Run with `python -I -B` from the repository root.
"""
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from emu import Emu

TRACE = os.path.join("build", "local-win", "ws_trace.exe")
CONSOLE = {"run": "a", "jump": "b", "special": "c", "wait": ""}
SETTLE = 200


def signed(value):
    return (value - (1 << 32) if value & 0x80000000 else value) / 65536


def original(rom, level, script, helmet):
    machine = Emu(rom)
    machine.boot()
    if level or helmet:
        machine.warp(2)
        machine.warp(0x31)
        machine.warp(level, helmet=helmet)
    machine.run(SETTLE)
    # asked for, it is worn from the start (it may be lost while the level settles); else one may have been picked up
    helmet = "+%d" % helmet if helmet else str(machine.u16(Emu.HELMET))
    age = machine.since_start + SETTLE
    out = []
    for part in script.split(";"):
        names, count = part.split()
        held = "+".join(filter(None, (CONSOLE.get(n, n) for n in names.split("+"))))
        for _ in range(int(count)):
            machine.run(1, held)
            p = machine.player()
            if not p:
                return out, age, helmet
            out.append((machine.u16(p + 0x1A), machine.u16(p + 0x1E) - machine.top_margin(), signed(machine.u32(p + 0x26)),
                        signed(machine.u32(p + 0x2A)), machine.u16(Emu.HEALTH)))
    return out, age, helmet


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    helmet = 0
    if "--helmet" in sys.argv:
        at = sys.argv.index("--helmet") + 1
        helmet = int(sys.argv[at])
        args = [a for i, a in enumerate(sys.argv) if i and i != at and not a.startswith("--")]
    if len(args) != 3:
        sys.exit(__doc__)
    rom, level, script = args[0], int(args[1], 16), args[2]
    theirs, age, helmet = original(rom, level, script, helmet)  # the game acts on the pad a frame after it is read
    lines = subprocess.run([TRACE, "assets_generated/wsl/level_%02x.wsl" % level, str(age), "wait 1; " + script, helmet],
                           capture_output=True, text=True, check=True, timeout=60).stdout.split("\n")
    ours = [(int(w[1]), int(w[2]), float(w[3]), float(w[4]), int(w[5])) for w in map(str.split, lines) if w]
    worst = first = 0
    print("frame  original x y vx vy hp            engine x y vx vy hp")
    for i, (a, b) in enumerate(zip(theirs, ours)):
        apart = max(abs(a[0] - b[0]), abs(a[1] - b[1]))
        worst = max(worst, apart)
        if apart > 1 and not first:
            first = i + 1
        if "--all" in sys.argv or i % 10 == 9 or (first == i + 1):
            print("%4d   %5d %5d %7.3f %7.3f %d    %5d %5d %7.3f %7.3f %d" % ((i,) + a + b))
    print("frames %d, furthest apart %d px%s" % (len(theirs), worst,
                                                 ", first at frame %d" % (first - 1) if first else ""))


if __name__ == "__main__":
    main()
