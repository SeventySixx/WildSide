#!/usr/bin/env python3
"""Extract the "streamed" sprite frames from the user's own ROM into PNG files.

Reads the ROM from a path given on the command line. Writes ONLY under assets_generated/ (git-ignored).
Never commit the output: it is derived from the original game.

Format knowledge (see docs/public/RESEARCH.md, "Sprite frame records"):
  * table of 32-bit big-endian pointers at ROM 0xA09FE, indexed by frame id / 4
  * a streamed record = int8 x_off, int8 y_off, uint16 width, uint16 height, then 4bpp tiles
  * the frame is cut into hardware sprite pieces in a fixed order; tiles of consecutive pieces are
    consecutive in ROM; inside a piece tiles are column-major (VDP order)
Records that do not fit this layout (palettes, "static" records) are skipped and counted.

Usage: python -I tools/extract_sprites.py <rom> [--out assets_generated/sprites] [--max N]
"""
import argparse
import os
import struct
import sys
import zlib

TABLE = 0xA09FE
TABLE_END = 0xA1C72  # first record pointed to by the table; entries are before this (UNVERIFIED bound)


# Offsets (bytes into the frame table, = frame id of the palette entry) of the 10 sprite sets. They come from the two
# index tables at ROM 0x80F2 / 0x8128 used by the palette loaders at 0x80D4 / 0x810A (see docs/public/RESEARCH.md).
PAL_MODE = 2  # 1 = 12-word palette (0x80D4), 2 = 15-word palette (0x810A); set with --pal-mode
SET_PALETTE_IDS = sorted([0x04, 0x118, 0x38C, 0x2B8, 0x328, 0x414, 0x4A4, 0x208, 0x98, 0x178])


def md_color(word):
    """Mega Drive 0BGR word (3 bits per channel) -> (r, g, b) 0..255, linear scale (approximation, D8)."""
    r, g, b = (word >> 1) & 7, (word >> 5) & 7, (word >> 9) & 7
    return (r * 255 // 7, g * 255 // 7, b * 255 // 7)


def set_palette(rom, ptrs, frame_id):
    """16-entry RGBA palette for a frame: colours 1..12 from the palette entry of the frame's set; 13..15 stay
    magenta (unknown). Colour 0 is transparent."""
    pid = max([i for i in SET_PALETTE_IDS if i <= frame_id] or [SET_PALETTE_IDS[0]])
    if PAL_MODE == 2:  # the 15-word palette used by the loader at 0x810A (index table at 0x8128 = first table + 8)
        base = ptrs[(pid + (0 if pid == 4 else 8)) // 4]
        return [(0, 0, 0, 0)] + [md_color(u16(rom, base + 2 * k)) + (255,) for k in range(15)]
    base = ptrs[pid // 4]
    pal = [(0, 0, 0, 0)] + [md_color(u16(rom, base + 2 * k)) + (255,) for k in range(12)]
    pal += [(255, 0, 255, 255)] * 3
    return pal


def u16(rom, a):
    return struct.unpack_from(">H", rom, a)[0]


def s8(v):
    return v - 256 if v > 127 else v


def pieces_for(w, h):
    """Yield (x, y, cols, rows) in the exact order the original emits them (non-flipped path, 0x129E).
    x,y are relative to the sprite's top-left corner."""
    out = []
    y = 0
    d5 = h
    while d5 >= 32:
        x, d2 = 0, w
        while d2 >= 32:
            out.append((x, y, 4, 4))
            d2 -= 32
            x += 32
        d2 = (d2 + 7) & 0xF8
        if d2:
            out.append((x, y, d2 // 8, 4))
        d5 -= 32
        y += 32
    d5 = (d5 + 7) & 0xF8
    if d5:
        x, d4 = 0, w
        while d4 >= 32:
            out.append((x, y, 4, d5 // 8))
            d4 -= 32
            x += 32
        d4 = (d4 + 7) & 0xF8
        if d4:
            out.append((x, y, d4 // 8, d5 // 8))
    return out


def decode_tile(data, off):
    """8x8 4bpp tile -> list of 64 indices (row-major). High nibble = left pixel."""
    px = []
    for i in range(32):
        b = data[off + i]
        px.append(b >> 4)
        px.append(b & 15)
    return px


def render(rom, rec, w, h):
    """Returns (width_px, height_px, indices list) of the frame's bounding area (w,h rounded up)."""
    pw, ph = (w + 7) & ~7, (h + 7) & ~7
    img = [0] * (pw * ph)
    pos = rec + 6
    for (x0, y0, cols, rows) in pieces_for(w, h):
        for c in range(cols):
            for r in range(rows):
                if pos + 32 > len(rom):
                    return None
                t = decode_tile(rom, pos)
                pos += 32
                for ty in range(8):
                    for tx in range(8):
                        X, Y = x0 + c * 8 + tx, y0 + r * 8 + ty
                        if X < pw and Y < ph:
                            img[Y * pw + X] = t[ty * 8 + tx]
    return pw, ph, img, pos - rec


def write_png(path, w, h, idx, scale=1, pal=None):
    rows = []
    for y in range(h):
        row = bytearray()
        for x in range(w):
            v = idx[y * w + x]
            rgba = pal[v] if pal else (v * 17, v * 17, v * 17, 0 if v == 0 else 255)
            row += bytes(rgba) * scale
        rows += [b"\x00" + bytes(row)] * scale

    def chunk(t, d):
        b = t + d
        return struct.pack(">I", len(d)) + b + struct.pack(">I", zlib.crc32(b) & 0xFFFFFFFF)

    png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w * scale, h * scale, 8, 6, 0, 0, 0))
           + chunk(b"IDAT", zlib.compress(b"".join(rows))) + chunk(b"IEND", b""))
    with open(path, "wb") as f:
        f.write(png)


def load_streamed_frames(rom):
    """Returns (ptrs, frames): ptrs = the frame-table pointers; frames = {frame id (byte offset): dict} for every
    record that fits the streamed format (x_off, y_off, pw, ph, height = unrounded height, img = list of colour
    indices, pw*ph). The sprite's left is object X - x_off, its top is object Y - height + y_off."""
    n_entries = (TABLE_END - TABLE) // 4
    ptrs = [struct.unpack_from(">I", rom, TABLE + 4 * i)[0] for i in range(n_entries)]
    uniq = sorted({p for p in ptrs if 0 < p < len(rom) - 6})
    nxt = {p: (uniq[i + 1] if i + 1 < len(uniq) else len(rom)) for i, p in enumerate(uniq)}
    frames, seen, skipped = {}, set(), 0
    for i, p in enumerate(ptrs):
        if p in seen or not (0 < p < len(rom) - 6):
            continue
        seen.add(p)
        w, h = u16(rom, p + 2), u16(rom, p + 4)
        if not (0 < w <= 256 and 0 < h <= 256):
            skipped += 1
            continue
        if 6 + 32 * sum(c * r for (_, _, c, r) in pieces_for(w, h)) > nxt[p] - p:
            skipped += 1
            continue
        res = render(rom, p, w, h)
        if res is None:
            skipped += 1
            continue
        pw, ph, img, _ = res
        frames[4 * i] = dict(x_off=s8(rom[p]), y_off=s8(rom[p + 1]), w=pw, h=ph, height=h, img=img)
    # a pointer shared by several ids (e.g. ids 4 and 8) is only extracted once, under its first id
    return ptrs, frames, skipped, len(uniq)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("rom")
    ap.add_argument("--out", default="assets_generated/sprites")
    ap.add_argument("--max", type=int, default=0)
    ap.add_argument("--scale", type=int, default=2)
    ap.add_argument("--pal-mode", type=int, choices=(1, 2), default=2)
    ap.add_argument("--gray", action="store_true", help="grayscale instead of the set palettes")
    ap.add_argument("--sheet", type=int, default=0, help="also write a contact sheet of the N widest frames")
    a = ap.parse_args()
    global PAL_MODE
    PAL_MODE = a.pal_mode
    rom = open(a.rom, "rb").read()
    os.makedirs(a.out, exist_ok=True)

    ptrs, fr, skipped, n_uniq = load_streamed_frames(rom)
    n_entries = len(ptrs)
    frames = []
    done = 0
    for fid, f in sorted(fr.items()):
        pw, ph, img = f["w"], f["h"], f["img"]
        pal = None if a.gray else set_palette(rom, ptrs, fid)
        write_png(os.path.join(a.out, f"frame_{fid:04x}_{pw}x{ph}.png"), pw, ph, img, a.scale, pal)
        frames.append((pw, ph, img, fid))
        done += 1
        if a.max and done >= a.max:
            break
    if a.sheet and frames:
        pick = sorted(frames, key=lambda f: -f[0] * f[1])[: a.sheet]
        cell_w = max(f[0] for f in pick) + 4
        cell_h = max(f[1] for f in pick) + 4
        cols = 8
        rows_n = (len(pick) + cols - 1) // cols
        W, H = cols * cell_w, rows_n * cell_h
        sheet = [0] * (W * H)
        # colour sheet: every cell is converted to RGBA individually (cells may use different set palettes)
        rgba = [(0, 0, 0, 0)] * (W * H)
        for k, (pw, ph, img, fid) in enumerate(pick):
            pal = None if a.gray else set_palette(rom, ptrs, fid)
            ox, oy = (k % cols) * cell_w + 2, (k // cols) * cell_h + 2
            for y in range(ph):
                for x in range(pw):
                    v = img[y * pw + x]
                    rgba[(oy + y) * W + ox + x] = pal[v] if pal else (v * 17, v * 17, v * 17, 0 if v == 0 else 255)
        flat = list(range(len(rgba)))
        write_png(os.path.join(a.out, "_sheet_widest.png"), W, H, flat, 2, rgba)
    print(f"table entries: {n_entries}, unique records: {n_uniq}, extracted: {done}, skipped: {skipped}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
