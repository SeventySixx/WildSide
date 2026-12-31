"""The original game in a window, from a given level: Genesis Plus GX (tools/emu.py) shown with SDL3.

play_original.py ROM LEVEL(hex)   Arrows, Z/Space jump (B), X (A), C (C), Enter start; a controller too.
F2 starts the level again, Tab held runs at a quarter of the speed, Esc quits."""
import ctypes as C
import os
import sys
import time

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(root, "tools"))
import emu

sound = bytearray()
def batch(data, frames):
    sound.extend(C.string_at(data, frames * 4))
    return frames
emu_batch = emu.AUDIO_BATCH(batch)

m = emu.Emu(sys.argv[1])
level = int(sys.argv[2], 16)
m.boot()
m.warp(2)
m.warp(0x31)
m.warp(level, 60)
start = m.save()
m.core.retro_set_audio_sample_batch(emu_batch)


class AvInfo(C.Structure):
    _fields_ = [("size", C.c_uint * 4), ("aspect", C.c_float), ("fps", C.c_double), ("rate", C.c_double)]


class Spec(C.Structure):
    _fields_ = [("format", C.c_uint32), ("channels", C.c_int), ("freq", C.c_int)]


info = AvInfo()
m.core.retro_get_system_av_info(C.byref(info))
sdl = C.CDLL(os.path.join(root, "build", "local-win", "SDL3.dll"))
P = C.c_void_p
for name, res, args in (
        ("SDL_Init", C.c_bool, [C.c_uint32]), ("SDL_CreateWindow", P, [C.c_char_p, C.c_int, C.c_int, C.c_uint64]),
        ("SDL_CreateRenderer", P, [P, C.c_char_p]), ("SDL_CreateTexture", P, [P, C.c_uint32, C.c_int, C.c_int, C.c_int]),
        ("SDL_SetTextureScaleMode", C.c_bool, [P, C.c_int]), ("SDL_UpdateTexture", C.c_bool, [P, P, P, C.c_int]),
        ("SDL_RenderClear", C.c_bool, [P]), ("SDL_RenderTexture", C.c_bool, [P, P, P, P]),
        ("SDL_RenderPresent", C.c_bool, [P]), ("SDL_PollEvent", C.c_bool, [P]),
        ("SDL_GetKeyboardState", C.POINTER(C.c_bool), [P]), ("SDL_GetGamepads", C.POINTER(C.c_uint32), [P]),
        ("SDL_OpenGamepad", P, [C.c_uint32]), ("SDL_GetGamepadButton", C.c_bool, [P, C.c_int]),
        ("SDL_GetGamepadAxis", C.c_int16, [P, C.c_int]),
        ("SDL_OpenAudioDeviceStream", P, [C.c_uint32, P, P, P]), ("SDL_ResumeAudioStreamDevice", C.c_bool, [P]),
        ("SDL_PutAudioStreamData", C.c_bool, [P, P, C.c_int]), ("SDL_GetAudioStreamQueued", C.c_int, [P])):
    f = getattr(sdl, name)
    f.restype, f.argtypes = res, args

sdl.SDL_Init(0x10 | 0x20 | 0x2000)
window = sdl.SDL_CreateWindow(b"Original (emulator)", 960, 672, 0x20)
renderer = sdl.SDL_CreateRenderer(window, None)
spec = Spec(0x8010, 2, int(info.rate))
stream = sdl.SDL_OpenAudioDeviceStream(0xFFFFFFFF, C.byref(spec), None, None)
if stream:
    sdl.SDL_ResumeAudioStreamDevice(stream)
pad = None
count = C.c_int()
ids = sdl.SDL_GetGamepads(C.byref(count))
if count.value:
    pad = sdl.SDL_OpenGamepad(ids[0])

texture, shape = None, None
event = (C.c_uint32 * 32)()
due = time.perf_counter()
was_f2 = False
while True:
    quit_ = False
    while sdl.SDL_PollEvent(C.byref(event)):
        quit_ |= event[0] == 0x100
    keys = sdl.SDL_GetKeyboardState(None)
    if quit_ or keys[41]:
        break
    held = {name for name, codes in (("up", (82,)), ("down", (81,)), ("left", (80,)), ("right", (79,)),
                                     ("b", (29, 44)), ("a", (27,)), ("c", (6,)), ("start", (40,)))
            if any(keys[c] for c in codes)}
    if pad:
        for name, button in (("up", 11), ("down", 12), ("left", 13), ("right", 14), ("b", 0), ("c", 1), ("a", 2),
                             ("start", 6)):
            if sdl.SDL_GetGamepadButton(pad, button):
                held.add(name)
        x, y = sdl.SDL_GetGamepadAxis(pad, 0), sdl.SDL_GetGamepadAxis(pad, 1)
        held |= {n for n, on in (("left", x < -16000), ("right", x > 16000), ("up", y < -16000), ("down", y > 16000)) if on}
    if keys[59] and not was_f2:
        m.load(start)
    was_f2 = keys[59]
    slow = keys[43]
    del sound[:]
    m.run(1, "+".join(held))
    if stream and not slow and sdl.SDL_GetAudioStreamQueued(stream) < int(info.rate) // 2:
        sdl.SDL_PutAudioStreamData(stream, bytes(sound), len(sound))
    data, width, height, pitch = m.picture
    if (width, height) != shape:
        shape = (width, height)
        texture = sdl.SDL_CreateTexture(renderer, 0x15151002 if m._format == 2 else 0x16161804, 1, width, height)
        sdl.SDL_SetTextureScaleMode(texture, 0)
    sdl.SDL_UpdateTexture(texture, None, data, pitch)
    sdl.SDL_RenderClear(renderer)
    sdl.SDL_RenderTexture(renderer, texture, None, None)
    sdl.SDL_RenderPresent(renderer)
    due += (4 if slow else 1) / info.fps
    wait = due - time.perf_counter()
    if wait > 0:
        time.sleep(wait)
    else:
        due = time.perf_counter()
