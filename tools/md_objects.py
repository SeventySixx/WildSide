#!/usr/bin/env python3
"""Decoder for the bit-packed level object lists (routine at ROM 0x132A6, see docs/public/RESEARCH.md).

A list starts with the byte 0x40, then 4 bits = width of X, 4 bits = width of Y, then groups:
    1 bit flag, 5 bits type (31 = end of list)
    records: X (all ones = end of group), Y, fields depending on the type
All values are MSB first. X and Y are block coordinates (16 px).
"""

END_TYPE = 31


class BitReader:
    def __init__(self, data, start):
        self.data = data
        self.pos = start * 8

    def read(self, n):
        value = 0
        for _ in range(n):
            byte = self.pos >> 3
            if byte >= len(self.data):
                raise ValueError("object list runs past the end of the data")
            value = (value << 1) | ((self.data[byte] >> (7 - (self.pos & 7))) & 1)
            self.pos += 1
        return value


def _fields(r, kind):
    """Extra fields of one record, in stream order. "plus one" counts are returned as the real value."""
    if kind == 11:
        return []
    if kind == 1:
        count = r.read(4) + 1
        out = [count, r.read(1)]
        for _ in range(count):
            flag = r.read(1)
            out.append(r.read(4) | (0x8000 if flag else 0))
        return out
    if kind == 3:
        return [r.read(3) + 1, r.read(1), r.read(8), r.read(3), r.read(8), r.read(8)]
    if kind == 4:
        return [r.read(16) + 1, r.read(9)]
    if kind in (10, 12, 16):
        count = r.read(4) + 1
        return [count, r.read(1)] + [r.read(3 if kind == 16 else 4) for _ in range(count)]
    if kind in (0, 2, 5, 6, 7, 8, 9, 13, 14, 15):
        return [r.read(4) + 1, r.read(1)]
    raise ValueError(f"unknown object type {kind}")


def decode(data, start):
    """Returns (list of dict(type, flag, x, y, fields), offset one past the last consumed byte)."""
    if start >= len(data) or data[start] != 0x40:
        raise ValueError("not a packed object list")
    r = BitReader(data, start + 1)
    x_bits, y_bits = r.read(4), r.read(4)
    if not x_bits or not y_bits:
        raise ValueError("zero coordinate width")
    objects = []
    while True:
        flag, kind = r.read(1), r.read(5)
        if kind == END_TYPE:
            return objects, (r.pos + 7) // 8
        while True:
            x = r.read(x_bits)
            if x == (1 << x_bits) - 1:
                break
            y = r.read(y_bits)
            objects.append(dict(type=kind, flag=flag, x=x, y=y, fields=_fields(r, kind)))
