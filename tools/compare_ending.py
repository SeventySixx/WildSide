"""Compares what follows the last level on the original and on the engine, picture by picture.

    python -I -B tools/compare_ending.py <rom> [--at FRAME ...] [--keep folder]

The original is taken there by playing: level 0x33, the last boss given its 36th blow and dropped on, the flag, the
tally. Then both are sampled every second frame (every fourth pixel) from the start of the ending, and for each frame
asked for the engine's closest one is looked for within 80 frames: printed are how many samples differ and how many
frames the engine is away (negative: it is there earlier). The explosions are random: expect a few differences there.
"""
import argparse
import os
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from emu import Emu  # noqa: E402
from fight_boss import put  # noqa: E402

ENGINE = os.path.join("build", "local-win", "wildside.exe" if os.name == "nt" else "wildside")
STATE, ENDING, HEALTH, LIVES, BOSS = 0xFFFBCA, 0x30, 0xFFFC40, 0xFFFC3E, 0xFFFB72
LENGTH = 4100
AT = (60, 120, 180, 420, 480, 540, 600, 700, 800, 1100, 1800, 2444, 3100, 3650, 4000)


def sample(pixels):
    return bytes(pixels[(y * 320 + x) * 3 + c] for y in range(0, 224, 4) for x in range(0, 320, 4) for c in range(3))


def differing(a, b):
    return sum(1 for i in range(0, len(a), 3) if sum(abs(a[i + c] - b[i + c]) for c in range(3)) > 40)


def face(machine):
    o = machine.u32(0xFFF858)
    while o:
        if machine.u16(o + 0x3A) & 0x3FFF == 32 and 0xDF0 <= machine.u16(o + 0x22) < 0xDF4:
            return machine.u16(o + 0x1A), machine.u16(o + 0x1E)
        o = machine.u32(o)


def wait(machine, frames):
    for _ in range(frames):
        if machine.player():
            machine.poke16(HEALTH, 3)
        machine.run(1)


def original(rom):
    machine = Emu(rom)
    machine.boot()
    machine.warp(2)
    machine.warp(0x31)
    machine.warp(0x33, after=0)
    wait(machine, 60)
    put(machine, 48, 384)
    wait(machine, 120)
    machine.poke16(machine.u32(BOSS) + 0x3E, 36)
    for _ in range(60):
        at = face(machine)
        if not at or not 150 <= at[1] < 0x8000:
            wait(machine, 20)
            continue
        before, lives = machine.save(), machine.u16(LIVES)
        put(machine, at[0], at[1] - 114)
        wait(machine, 14)
        put(machine, 48, 384)
        wait(machine, 20)
        if not machine.player() or machine.u16(LIVES) != lives:
            machine.load(before)
            wait(machine, 10)
        elif machine.u16(machine.u32(BOSS) + 0x3E) != 36:
            break
    for _ in range(5000):  # its death, the flag under the player, the tally
        if machine.u16(STATE) == ENDING:
            break
        wait(machine, 1)
    else:
        sys.exit("the original did not get to the ending")
    seen = {}
    for f in range(1, LENGTH + 100):
        machine.run(1)
        if machine.u16(STATE) != ENDING:
            break
        if f % 2 == 0:
            seen[f] = sample(machine.rgb()[2])
    return seen


def engine(folder):
    env = dict(os.environ, SDL_VIDEODRIVER="dummy")
    subprocess.run([ENGINE, "--level", "assets_generated/wsl/level_33.wsl", "--ending", "--script",
                    "wait %d" % (LENGTH + 100), "--shots", folder, "--every", "2"], check=True, env=env,
                   capture_output=True, timeout=600)
    seen = {}
    for name in sorted(os.listdir(folder)):
        if name.endswith(".ppm"):
            with open(os.path.join(folder, name), "rb") as f:
                seen[int(name[5:10])] = sample(f.read().split(b"\n", 3)[3])
    return seen


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("rom")
    parser.add_argument("--at", type=int, nargs="+", default=AT)
    parser.add_argument("--keep", help="where to leave the engine's pictures (otherwise a temporary folder)")
    a = parser.parse_args()
    folder = a.keep or tempfile.mkdtemp()
    os.makedirs(folder, exist_ok=True)
    theirs, ours = original(a.rom), engine(folder)
    for f in a.at:
        f -= f % 2
        near = {d: differing(theirs[f], ours[f + d]) for d in range(-80, 81, 2) if f in theirs and f + d in ours}
        if near:
            shift = min(near, key=lambda d: (near[d], abs(d)))
            print("frame %4d: %4d samples differ, engine %+d frames" % (f, near[shift], shift))
    print("the original leaves the ending at frame %d" % (max(theirs) + 2))
    if not a.keep:
        shutil.rmtree(folder)


if __name__ == "__main__":
    main()
