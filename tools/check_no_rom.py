#!/usr/bin/env python3
"""Fails if the git index contains anything that looks like ROM-derived data.

Heuristics (not proof): files larger than 256 KiB, ROM-like extensions, or files
containing the Mega Drive cartridge header magic strings.
Run before every commit (see docs/public/TOOLS.md):  python tools/check_no_rom.py
"""
import subprocess
import sys

MAX_SIZE = 256 * 1024
# The project's own artwork: allowed to be large.
LARGE_OK = {"images/logo.png", "images/icon.png",
            "libs/retrofx/generated/shaders.hpp"}  # the compiled screen filters (libs/retrofx)
BAD_EXT = {".gen", ".smd", ".bin", ".rom", ".68k", ".z80", ".sav", ".srm"}
# Built at runtime so this file does not match its own check.
MAGICS = (b"SEGA MEGA " + b"DRIVE", b"SEGA " + b"GENESIS")


def main() -> int:
    files = subprocess.run(
        ["git", "ls-files", "-z", "--cached"], capture_output=True, check=True
    ).stdout.split(b"\0")
    bad = []
    for raw in files:
        if not raw:
            continue
        path = raw.decode()
        ext = "." + path.rsplit(".", 1)[-1].lower() if "." in path else ""
        try:
            with open(path, "rb") as f:
                data = f.read()
        except OSError:
            continue
        if len(data) > MAX_SIZE and path not in LARGE_OK:
            bad.append((path, "larger than 256 KiB"))
        elif ext in BAD_EXT:
            bad.append((path, "ROM-like extension"))
        elif any(m in data[:0x400] for m in MAGICS):
            bad.append((path, "Mega Drive header magic"))
    for p, why in bad:
        print(f"BLOCKED: {p}: {why}")
    if bad:
        return 1
    print("check_no_rom: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
