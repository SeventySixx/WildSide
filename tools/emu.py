#!/usr/bin/env python3
"""Headless Mega Drive emulator for comparing the engine with the original game.

A minimal libretro frontend around the Genesis Plus GX core, which is not part of the repository: put
genesis_plus_gx_libretro.dll in <PROJECT_ROOT>/toolchain/gpgx/ (see docs/public/TOOLS.md). No window, no sound; the
caller drives the pad, takes pictures and reads or writes the 68000 work RAM. Run it with `python -I -B`.

As a module:  emu = Emu(rom); emu.run(600); emu.run(5, "start"); emu.shot("a.ppm"); emu.u16(0xFFFC46)
As a script:  emu.py ROM "wait 600; start 5; wait 60; shot a.ppm; u16 0xfffc46; save a.state"

Commands: boot (power-on to level 0) | warp LEVEL | wait N | <buttons joined by +> N | shot FILE | save FILE | load FILE | u8/u16/u32 ADDR |
poke8/poke16/poke32 ADDR VALUE. Buttons: up down left right a b c start.
Pictures, states and memory dumps come from the ROM: keep them in a git-ignored folder.
"""
import ctypes as C
import os
import sys

CORE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "toolchain", "gpgx",
                    "genesis_plus_gx_libretro.dll")
# libretro joypad ids; the core maps its Y, B, A to the console's A, B, C
BUTTONS = {"b": 0, "a": 1, "start": 3, "up": 4, "down": 5, "left": 6, "right": 7, "c": 8}

ENVIRONMENT = C.CFUNCTYPE(C.c_bool, C.c_uint, C.c_void_p)
VIDEO = C.CFUNCTYPE(None, C.c_void_p, C.c_uint, C.c_uint, C.c_size_t)
AUDIO = C.CFUNCTYPE(None, C.c_int16, C.c_int16)
AUDIO_BATCH = C.CFUNCTYPE(C.c_size_t, C.c_void_p, C.c_size_t)
INPUT_POLL = C.CFUNCTYPE(None)
INPUT_STATE = C.CFUNCTYPE(C.c_int16, C.c_uint, C.c_uint, C.c_uint, C.c_uint)


class GameInfo(C.Structure):
    _fields_ = [("path", C.c_char_p), ("data", C.c_void_p), ("size", C.c_size_t), ("meta", C.c_char_p)]


class Emu:
    def __init__(self, rom, core=CORE):
        self.pad = 0
        self.frame = 0
        self.picture = (b"", 0, 0, 0)
        self._format = 0
        self._dir = C.c_char_p(os.path.dirname(os.path.abspath(core)).encode())
        self.core = C.CDLL(os.path.abspath(core))
        self.core.retro_get_memory_data.restype = C.c_void_p
        self.core.retro_get_memory_size.restype = C.c_size_t
        self.core.retro_serialize_size.restype = C.c_size_t
        self.core.retro_load_game.restype = C.c_bool
        self.core.retro_serialize.restype = C.c_bool
        self.core.retro_unserialize.restype = C.c_bool
        self._callbacks = (ENVIRONMENT(self._environment), VIDEO(self._video), AUDIO(lambda l, r: None),
                           AUDIO_BATCH(lambda data, frames: frames), INPUT_POLL(lambda: None),
                           INPUT_STATE(self._input))
        for name, callback in zip(("environment", "video_refresh", "audio_sample", "audio_sample_batch",
                                   "input_poll", "input_state"), self._callbacks):
            getattr(self.core, "retro_set_" + name)(callback)
        self.core.retro_init()
        with open(rom, "rb") as f:
            data = f.read()
        self._rom = C.create_string_buffer(data, len(data))
        info = GameInfo(os.path.abspath(rom).encode(), C.cast(self._rom, C.c_void_p), len(data), None)
        sys.stdout.flush()
        saved, quiet = [os.dup(1), os.dup(2)], os.open(os.devnull, os.O_WRONLY)
        os.dup2(quiet, 1)
        os.dup2(quiet, 2)
        try:
            loaded = self.core.retro_load_game(C.byref(info))
        finally:
            C.CDLL("msvcrt").fflush(None)  # the core's own buffers
            for number, copy in enumerate(saved, 1):
                os.dup2(copy, number)
                os.close(copy)
            os.close(quiet)
        if not loaded:
            raise RuntimeError("the core refused the ROM")
        self._ram = self.core.retro_get_memory_data(2)  # work RAM, 0xFF0000..0xFFFFFF
        if not self._ram or self.core.retro_get_memory_size(2) < 0x10000:
            raise RuntimeError("no work RAM")

    def _environment(self, command, data):
        if command == 10:  # pixel format
            self._format = C.cast(data, C.POINTER(C.c_int))[0]
            return True
        if command in (9, 31):  # system and save directories
            C.cast(data, C.POINTER(C.c_char_p))[0] = self._dir
            return True
        return False

    def _video(self, data, width, height, pitch):
        if data:
            self.picture = (C.string_at(data, pitch * height), width, height, pitch)

    def _input(self, port, device, index, ident):
        return (self.pad >> ident) & 1 if port == 0 else 0

    def run(self, frames=1, buttons=""):
        """Runs some frames with the named buttons held ("right+b")."""
        self.pad = sum(1 << BUTTONS[n] for n in buttons.split("+") if n)
        for _ in range(frames):
            self.core.retro_run()
            self.frame += 1

    # The core keeps work RAM as host words, so on a little-endian host each byte's neighbour is swapped.
    def u8(self, address):
        return C.c_uint8.from_address(self._ram + ((address & 0xFFFF) ^ 1)).value

    def u16(self, address):
        return self.u8(address) << 8 | self.u8(address + 1)

    def u32(self, address):
        return self.u16(address) << 16 | self.u16(address + 2)

    def poke8(self, address, value):
        C.c_uint8.from_address(self._ram + ((address & 0xFFFF) ^ 1)).value = value & 0xFF

    def poke16(self, address, value):
        self.poke8(address, value >> 8)
        self.poke8(address + 1, value)

    def poke32(self, address, value):
        self.poke16(address, value >> 16)
        self.poke16(address + 2, value)

    def rgb(self):
        """The last picture as (width, height, RGB bytes)."""
        data, width, height, pitch = self.picture
        out = bytearray()
        for y in range(height):
            row = data[y * pitch:]
            if self._format == 2:  # RGB565
                for x in range(width):
                    v = row[2 * x] | row[2 * x + 1] << 8
                    r, g, b = v >> 11, (v >> 5) & 63, v & 31
                    out += bytes((r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2))
            else:  # XRGB8888
                for x in range(width):
                    out += row[4 * x:4 * x + 3][::-1]
        return width, height, bytes(out)

    def shot(self, path):
        width, height, pixels = self.rgb()
        with open(path, "wb") as f:
            f.write(b"P6\n%d %d\n255\n" % (width, height) + pixels)

    def save(self):
        size = self.core.retro_serialize_size()
        buffer = C.create_string_buffer(size)
        if not self.core.retro_serialize(buffer, C.c_size_t(size)):
            raise RuntimeError("cannot save the state")
        return buffer.raw

    def load(self, state):
        if not self.core.retro_unserialize(C.create_string_buffer(state, len(state)), C.c_size_t(len(state))):
            raise RuntimeError("cannot load the state")

    # --- the game itself (USA/Europe ROM) ---

    PLAYER = 0xFFF85E  # long: the player's object, 0 while no level is running
    LEVEL, HELMET, HEALTH, LIVES = 0xFFFC44, 0xFFFC46, 0xFFFC40, 0xFFFC3E
    NEXT_HELMET = 0xFFFBD0  # the one being put on

    def player(self):
        """Address of the player's object: +0x1A x, +0x1E y (16.16), +0x26 vx, +0x2A vy."""
        return self.u32(self.PLAYER)

    def top_margin(self):
        """Pixels the original's vertical positions are shifted by on this level (byte 0xFAD2, in cells of 16): take
        them off to get the engine's coordinates."""
        return 16 * self.u8(0xFFFAD2)

    def objects(self, kind):
        """Live objects whose class word (+0x3A, low 14 bits) is `kind`, an enemy type with bit 14 or 15 set."""
        found = []
        for at in range(0xFF0000, 0x1000000, 2):
            word = self.u16(at)
            if word & 0x3FFF == kind and word & 0xC000:
                found.append(at - 0x3A)
        return found

    def _leave_card(self, after=120):
        since = None  # frames the level has been running: since_start, for tools that need the same age
        for i in range(1500):
            self.run(1)
            if self.player() and since is None:
                since = 0
            elif since is not None:
                since += 1
            if i > 200 and self.player():
                self.run(after)
                self.since_start = since + after
                return
            if not self.player() and i % 60 == 59:
                self.run(3, "start")
        raise RuntimeError("no level started")

    def boot(self):
        """From power-on to the first level, one player."""
        for buttons, frames in (("", 900), ("start", 5), ("", 120), ("start", 5), ("", 200), ("start", 5), ("", 400)):
            self.run(frames, buttons)
        self._leave_card()

    def warp(self, level, after=120, helmet=0):
        """From a running level to another one (0..): sets the level number and drops the player out of the map.

        The death goes differently for some pairs of levels and then nothing happens: every level can be reached
        from 0x31, which itself can be reached from 2.

        With a helmet the player starts the level wearing it. It has to be given while the level loads: written
        later, the number changes but the body stays the one without a helmet."""
        self.poke16(self.LIVES, 9)
        self.poke16(self.LEVEL, level)
        self.poke16(self.player() + 0x1E, 0x2000)
        for _ in range(400):
            self.run(1)
            if not self.player():
                break
        run = self.run

        def wearing(frames, buttons=""):
            for _ in range(frames):
                if not self.player():
                    self.poke16(self.HELMET, helmet)
                    self.poke16(self.NEXT_HELMET, helmet)
                run(1, buttons)

        if helmet:
            self.run = wearing
        try:
            self._leave_card(after)
        finally:
            if helmet:
                del self.run
        if self.u16(self.LIVES) >= 9:
            raise RuntimeError("the level did not change (no life was lost)")

    def command(self, line):
        words = line.split()
        if not words:
            return
        verb, args = words[0].lower(), words[1:]
        if verb == "wait":
            self.run(int(args[0]))
        elif verb == "shot":
            self.shot(args[0])
        elif verb == "save":
            with open(args[0], "wb") as f:
                f.write(self.save())
        elif verb == "load":
            with open(args[0], "rb") as f:
                self.load(f.read())
        elif verb == "boot":
            self.boot()
        elif verb == "warp":
            self.warp(int(args[0], 0))
        elif verb in ("u8", "u16", "u32"):
            print("%s %s = 0x%X" % (verb, args[0], getattr(self, verb)(int(args[0], 0))))
        elif verb in ("poke8", "poke16", "poke32"):
            getattr(self, verb)(int(args[0], 0), int(args[1], 0))
        elif all(n in BUTTONS for n in verb.split("+")):
            self.run(int(args[0]) if args else 1, verb)
        else:
            raise ValueError("unknown command: " + line)


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    machine = Emu(sys.argv[1])
    for part in ";".join(sys.argv[2:]).split(";"):
        machine.command(part)
