#!/usr/bin/env python3
"""Extract animation streams from the user's own ROM: a JSON description plus PNG strips for visual checking.

Output goes ONLY under assets_generated/ (git-ignored, ROM-derived: never commit).

Stream grammar (docs/public/RESEARCH.md, "Animation VM"): opcode byte, then
  0 = END; 1 = FRAME  <duration byte> <frame id word>; 2 = JUMP <signed byte>, target = address_of_that_byte - value.
Frame ids are byte offsets into the frame table at ROM 0xA09FE (see extract_sprites.py).
The list of stream addresses comes from tools/data/anim_stream_addrs.txt (harvested from the game's own call sites).

Usage: python -I tools/extract_animations.py <rom> [--out assets_generated/animations] [--addrs FILE]
"""
import argparse
import json
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import extract_sprites as es  # noqa: E402


def parse_stream(rom, start, limit=400):
    """Returns dict(ops=[...], loop_to=index or None). ops: {'frame': id, 'dur': n} / {'end': True} / {'jump': off}."""
    ops, index_of, p, loop_to = [], {}, start, None
    for _ in range(limit):
        if p in index_of:
            loop_to = index_of[p]
            break
        index_of[p] = len(ops)
        op = rom[p]
        if op == 0:
            ops.append({"end": True})
            break
        if op == 1:
            ops.append({"frame": struct.unpack_from(">H", rom, p + 2)[0], "dur": rom[p + 1]})
            p += 4
        elif op == 2:
            off = rom[p + 1] - 256 if rom[p + 1] > 127 else rom[p + 1]
            ops.append({"jump": off})
            p = p + 1 - off
        else:
            raise ValueError(f"bad opcode {op:#x} at {p:#x}")
    return {"ops": ops, "loop_to": loop_to}


def strip_image(rom, ptrs, frames, ids):
    """Composite the given frame ids side by side, aligned on the object origin. Returns (w, h, rgba list)."""
    fl = [frames[i] for i in ids]
    min_x = min(-f["x_off"] for f in fl)
    max_x = max(-f["x_off"] + f["w"] for f in fl)
    min_y = min(f["y_off"] - f["height"] for f in fl)
    max_y = max(f["y_off"] - f["height"] + f["h"] for f in fl)
    cw, ch = max_x - min_x + 2, max_y - min_y + 2
    W, H = cw * len(fl), ch
    out = [(0, 0, 0, 0)] * (W * H)
    for k, (fid, f) in enumerate(zip(ids, fl)):
        pal = es.set_palette(rom, ptrs, fid)
        ox = k * cw + 1 - f["x_off"] - min_x
        oy = 1 + f["y_off"] - f["height"] - min_y
        for y in range(f["h"]):
            for x in range(f["w"]):
                v = f["img"][y * f["w"] + x]
                if v:
                    out[(oy + y) * W + ox + x] = pal[v]
    return W, H, out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("rom")
    ap.add_argument("--out", default="assets_generated/animations")
    ap.add_argument("--addrs", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "data", "anim_stream_addrs.txt"))
    ap.add_argument("--scale", type=int, default=2)
    a = ap.parse_args()
    rom = open(a.rom, "rb").read()
    os.makedirs(a.out, exist_ok=True)
    ptrs, frames, _, _ = es.load_streamed_frames(rom)

    addrs = [int(l.split("#")[0].strip(), 16) for l in open(a.addrs) if l.split("#")[0].strip()]
    anims, strips = [], []
    for ad in addrs:
        st = parse_stream(rom, ad)
        ids = []
        for o in st["ops"]:
            if "frame" in o and o["frame"] not in ids:
                ids.append(o["frame"])
        missing = [i for i in ids if i not in frames]
        anims.append({"addr": f"0x{ad:06x}", **st, "frames": ids, "missing_frames": missing,
                      "ticks": sum(o.get("dur", 0) for o in st["ops"])})
        if ids and not missing:
            w, h, rgba = strip_image(rom, ptrs, frames, ids)
            name = f"anim_{ad:06x}_{len(ids)}f.png"
            es.write_png(os.path.join(a.out, name), w, h, list(range(w * h)), a.scale, rgba)
            strips.append((w, h, rgba))
    with open(os.path.join(a.out, "animations.json"), "w") as f:
        json.dump({"frame_table": "0xA09FE", "animations": anims}, f, indent=1)

    # one big sheet with every renderable animation, one per row
    if strips:
        W = max(s[0] for s in strips)
        H = sum(s[1] for s in strips)
        sheet = [(0, 0, 0, 0)] * (W * H)
        y0 = 0
        for (w, h, rgba) in strips:
            for y in range(h):
                sheet[(y0 + y) * W: (y0 + y) * W + w] = rgba[y * w:(y + 1) * w]
            y0 += h
        es.write_png(os.path.join(a.out, "_all_animations.png"), W, H, list(range(W * H)), 1, sheet)
    print(f"streams: {len(anims)}, with a strip: {len(strips)}, with missing frames: {sum(1 for x in anims if x['missing_frames'])}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
