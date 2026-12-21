#!/usr/bin/env python3
"""Decompressor for the LZ format used by the original game (routine at ROM 0x13684, see docs/public/RESEARCH.md).

Layout: uint16 n (big-endian), then n bytes of control bits (read MSB first), then the byte stream.
  1            literal byte
  0 0 b        short copy: offset = 1 byte; length 3 if b else 2
  0 1 hhh ...  long copy: offset = hhh:byte (11 bits), then
      0 0      length 3
      0 1      length 4
      1 0      length 5
      1 1      length = next byte: 0 = end of data, 1..5 = window flush marker (no output), else the length
"""

MAX_OUTPUT = 0x20000  # sanity bound: VRAM is 64 KiB and work RAM is 64 KiB


def decompress(data, start, max_output=MAX_OUTPUT):
    """Returns (output bytes, offset one past the last consumed input byte). Raises ValueError on bad input."""
    if start + 2 > len(data):
        raise ValueError("truncated header")
    bit_pos = start + 2
    bit_end = bit_pos + ((data[start] << 8) | data[start + 1])
    src = bit_end
    out = bytearray()
    current, left = 0, 0

    def bit():
        nonlocal current, left, bit_pos
        if not left:
            if bit_pos >= bit_end:
                raise ValueError("control stream overrun")
            current, left, bit_pos = data[bit_pos], 8, bit_pos + 1
        left -= 1
        return (current >> left) & 1

    def byte():
        nonlocal src
        if src >= len(data):
            raise ValueError("byte stream overrun")
        src += 1
        return data[src - 1]

    while True:
        if len(out) > max_output:
            raise ValueError("output too large")
        if bit():
            out.append(byte())
            continue
        if not bit():
            offset = byte()
            length = 3 if bit() else 2
        else:
            high = (bit() << 2) | (bit() << 1) | bit()
            offset = (high << 8) | byte()
            if not bit():
                length = 4 if bit() else 3
            elif not bit():
                length = 5
            else:
                length = byte()
                if length == 0:
                    return bytes(out), src
                if length < 6:
                    continue
        if not 0 < offset <= len(out):
            raise ValueError("copy before start of output")
        for _ in range(length):
            out.append(out[-offset])
