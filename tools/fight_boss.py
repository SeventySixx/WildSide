"""Drops the player on a boss again and again, at the same frames on the original and on the engine, until it dies.

    python -I -B tools/fight_boss.py <rom> LEVEL [--period N] [--blows N] [--verbose]     (LEVEL in hex: 10, 1e, 2a, 33)

Every --period frames the player is put just above a head (where the original's is) and left to fall on it, his health
held. Printed: after which blow each side bounces and how many heads each side still has.
"""
import argparse
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from compare_play import TRACE  # noqa: E402
from emu import Emu  # noqa: E402

HEALTH = 0xFFFC40
ALIVE = {0x10: (34, range(0xEE0, 0xEF8), 64), 0x1E: (35, range(0xEE0, 0xEF8), 64),
         0x2A: (36, range(0xEE0, 0xEF8), 64), 0x33: (32, range(0xDF0, 0xDF4), 112)}
AT = {0x10: (300, 304), 0x1E: (300, 271), 0x2A: (400, 300), 0x33: (48, 384)}  # where the player waits for the boss
FIRST = 120  # frames before the first blow
BLOW = 14  # frames a blow is given to land


def heads(machine, kind, frames):
    found, o = set(), machine.u32(0xFFF858)
    while o:
        if (machine.u16(o + 0x3A) & 0x3FFF == kind and machine.u16(o + 0x22) in frames
                and (kind == 32 or machine.u16(o + 0x3E) != 0)):  # a dying head has none left
            found.add((machine.u16(o + 0x1A), machine.u16(o + 0x1E)))
        o = machine.u32(o)
    return sorted(found)


def put(machine, x, y):
    p = machine.player()
    for offset, value in ((0x1A, x), (0x1C, 0), (0x1E, y), (0x20, 0), (0x26, 0), (0x28, 0), (0x2A, 0), (0x2C, 0)):
        machine.poke16(p + offset, value)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("rom")
    parser.add_argument("level", type=lambda s: int(s, 16))
    parser.add_argument("--period", type=int, default=48)
    parser.add_argument("--blows", type=int, default=120)
    parser.add_argument("--verbose", action="store_true")
    parser.add_argument("--weak", action="store_true", help="one hit left to each head, to compare the deaths")
    a = parser.parse_args()
    kind, frames, tall = ALIVE[a.level]
    machine = Emu(a.rom)
    machine.boot()
    machine.warp(2)
    machine.warp(0x31)
    machine.warp(a.level, after=0)
    age = machine.since_start
    script, blows, now, flag_at = ["safe"], [], 0, None

    def hit_points():
        found, o = [], machine.u32(0xFFF858)
        while o:
            if machine.u16(o + 0x3A) & 0x3FFF == kind and machine.u16(o + 0x22) in frames:
                found.append(machine.u16(o + 0x3E))
            o = machine.u32(o)
        return sorted(v for v in found if v)  # the dead have none left (and the last boss: only its count)

    def step(count, watch):
        nonlocal now, flag_at
        bounced, last = False, None
        for _ in range(count):
            machine.poke16(HEALTH, 3)
            machine.run(1)
            now += 1
            pole = machine.u32(0xFFFA30)  # the flag: there from the start, hidden on a boss's level
            if flag_at is None and pole and machine.u8(pole + 0x13):
                flag_at = now - 1
            p = machine.player()
            if watch and p:  # seen from the position: the velocity is not always kept in the object
                y = machine.u16(p + 0x1E)
                bounced |= last is not None and y < last
                last = y
        script.append("wait %d" % count)
        return bounced

    put(machine, *AT[a.level])
    script.append("at %d %d" % AT[a.level])
    step(FIRST, False)
    if a.weak and kind == 32:  # the last boss counts its blows, on an object of its own (0xFB72): 37 kill
        machine.poke16(machine.u32(0xFFFB72) + 0x3E, 36)
        script.append("weak")
    elif a.weak:
        o = machine.u32(0xFFF858)
        while o:
            if machine.u16(o + 0x3A) & 0x3FFF == kind and machine.u16(o + 0x22) in frames:
                machine.poke16(o + 0x3E, 1)
            o = machine.u32(o)
        script.append("weak")
    tries = 0
    while len(blows) < a.blows and machine.player():
        alive = heads(machine, kind, frames)
        if not alive:
            break
        reachable = [h for h in alive if tall + 20 <= h[1] < 0x8000]  # higher ones are above the level
        if not reachable:
            step(a.period, False)
            if now > 20000:
                break
            continue
        x, y = reachable[tries % len(reachable)]  # in turn: dropping on some of them kills him
        before = machine.save(), now, len(script), hit_points(), machine.u16(0xFFFC3E)
        spot = (x, y - tall - 2)
        put(machine, *spot)
        script.append("at %d %d" % spot)
        start = now
        bounced = step(BLOW, True)
        put(machine, *AT[a.level])  # back to safety, or he falls out of the level
        script.append("at %d %d" % AT[a.level])
        points = hit_points()
        step(a.period - BLOW, False)
        if machine.u16(0xFFFC3E) != before[4] or not machine.player() or hit_points() == before[3]:
            if a.verbose:
                print("    tried %s: lives %d->%d, hit points %s->%s, player %s" % (spot, before[4], machine.u16(0xFFFC3E), before[3], hit_points(), bool(machine.player())), flush=True)
            machine.load(before[0])  # it missed or killed him: undo, wait a little and look again
            now = before[1]
            if flag_at is not None and flag_at >= now:
                flag_at = None
            del script[before[2]:]
            tries += 1
            step(a.period // 4, False)
            if now > 20000:
                break
            continue
        blows.append((start, spot, bounced, len(heads(machine, kind, frames)), points))
        if a.verbose:
            p = machine.player()
            print("  f%d heads %s player %s lives %d" % (now, heads(machine, kind, frames), p and (machine.u16(p + 0x1A), machine.u16(p + 0x1E)), machine.u16(0xFFFC3E)), flush=True)

    for _ in range(600):  # what follows the last death
        step(1, False)
    run = subprocess.run([TRACE, "assets_generated/wsl/level_%02x.wsl" % a.level, str(age), "; ".join(script), "0",
                          "enemies"], capture_output=True, text=True, check=True, timeout=300)
    ys = [int(w[2]) for w in map(str.split, run.stdout.split("\n")) if w]
    rose = lambda s: any(b < a_ for a_, b in zip(ys[s:s + BLOW], ys[s + 1:s + BLOW]))
    if a.verbose:
        open("scratch/w/fight.err", "w").write(run.stderr)
        open("scratch/w/fight.out", "w").write(run.stdout + "\n" + ";".join(script))
    count, points_at = {}, {}
    for w in map(str.split, run.stderr.split("\n")):
        if len(w) > 9 and w[1] == "type" and int(w[2]) == kind and w[7] == "0":
            f = int(w[0][1:])
            count[f] = count.get(f, 0) + 1
            points_at.setdefault(f, []).append(int(w[11] if kind == 32 else w[9]))  # the last boss counts blows
    differ = []
    for i, (start, spot, theirs, left, points) in enumerate(blows):
        ours = rose(start)
        mine = count.get(start + a.period - 1, 0)
        held = sorted(points_at.get(start + BLOW - 1, []))
        if a.verbose or ours != theirs or mine != left or held != points:
            differ.append("blow %d at %s: bounce %d/%d, heads left %d/%d, hit points %s/%s"
                          % (i + 1, spot, theirs, ours, left, mine, points, held))
    shown = [int(line.split()[0][1:]) for line in run.stderr.split("\n") if line.endswith("flag shown")]
    print("flag first shown: original frame %s, engine frame %s" % (flag_at, shown[0] if shown else None))
    print("\n".join(differ[:20]))
    print("level %02x: %d blows; original bounced %d, heads left %d; engine bounced %d, heads left %d; %d differ"
          % (a.level, len(blows), sum(b[2] for b in blows), blows[-1][3] if blows else -1,
             sum(rose(s) for s, *_ in blows),
             count.get(now - 601, 0), sum(1 for d in differ if "blow" in d)))


if __name__ == "__main__":
    main()
