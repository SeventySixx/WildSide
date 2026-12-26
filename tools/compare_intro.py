"""Compare what is shown before the title screen (logo, story, title) with the original, picture by picture.

    python -I -B tools/compare_intro.py <rom> [every] [round]

`round` picks a later turn of the attract loop (the original left alone), which shows other figures and another title.

The engine does not show the console's 36 black frames before the logo (at power-on, and again in every later round),
so its frame f is the original's f + 36.
For each sampled frame: the samples that differ at that frame, the fewest within a second and at which shift.
Needs the built game and the converted levels; writes pictures under scratch/compare_intro/.
"""
import os
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from compare_ending import differing, sample  # noqa: E402
from emu import Emu  # noqa: E402

BOOT, END = 36, 3300


def main():
    rom = sys.argv[1]
    every = int(sys.argv[2]) if len(sys.argv) > 2 else 40
    turn = int(sys.argv[3]) if len(sys.argv) > 3 else 0
    original = {}
    machine = Emu(rom)
    # A later round starts when the state goes back to the logo; its frames count from there as from power-on.
    state, logos = None, 0
    while logos < turn:
        machine.run(1)
        now = machine.u16(0xFFFBCA)
        logos += now == 0 and state not in (None, 0)
        state = now
    for frame in range(1, END):
        machine.run(1)
        if frame % every == 0:
            original[frame] = sample(machine.rgb()[2])

    folder = os.path.join("scratch", "compare_intro")
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(folder)
    game = os.path.join("build", "local-win", "wildside.exe")
    subprocess.run([game, "--level", "assets_generated/wsl/level_00.wsl", "--intro", "--round", str(turn), "--script", "wait %d" % END,
                    "--shots", folder, "--every", "2"],
                   env=dict(os.environ, SDL_VIDEODRIVER="dummy"), check=True, capture_output=True)
    engine = {}
    for name in os.listdir(folder):
        if name.endswith(".ppm"):
            with open(os.path.join(folder, name), "rb") as picture:
                engine[int(name[5:10])] = sample(picture.read().split(b"\n", 3)[3])

    for frame, shown in sorted(original.items()):
        near = {d: differing(shown, engine[frame - BOOT + d]) for d in range(-60, 61, 2) if frame - BOOT + d in engine}
        if near:
            best = min(near, key=lambda d: (near[d], abs(d)))
            print(frame, "differing", near.get(0), "best", near[best], "at shift", best)


if __name__ == "__main__":
    main()
