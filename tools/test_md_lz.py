#!/usr/bin/env python3
"""Tests md_lz with hand-made streams (no ROM data). Usage: python tools/test_md_lz.py"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from md_lz import decompress  # noqa: E402


def stream(bits, data):
    """bits is a string of 0/1 (spaces ignored), padded with zeros to whole bytes."""
    bits = bits.replace(" ", "")
    bits += "0" * (-len(bits) % 8)
    control = bytes(int(bits[i:i + 8], 2) for i in range(0, len(bits), 8))
    return struct.pack(">H", len(control)) + control + bytes(data)


def check(bits, data, expected):
    packed = stream(bits, data)
    out, end = decompress(packed, 0)
    assert out == expected, (bits, out, expected)
    assert end == len(packed), (bits, end, len(packed))


END_BITS = "01 000 11"
END_DATA = [0, 0]  # offset low byte, length 0


def main():
    check("1 1 " + END_BITS, [65, 66] + END_DATA, b"AB")
    check("1 1 00 0 " + END_BITS, [65, 66, 2] + END_DATA, b"ABAB")  # short, length 2
    check("1 00 1 " + END_BITS, [65, 1] + END_DATA, b"AAAA")  # short, length 3, overlapping
    check("1 01 000 00 " + END_BITS, [65, 1] + END_DATA, b"A" * 4)  # long, length 3
    check("1 01 000 01 " + END_BITS, [65, 1] + END_DATA, b"A" * 5)  # long, length 4
    check("1 01 000 10 " + END_BITS, [65, 1] + END_DATA, b"A" * 6)  # long, length 5
    check("1 01 000 11 " + END_BITS, [65, 1, 20] + END_DATA, b"A" * 21)  # long, explicit length
    check("1 01 000 11 1 " + END_BITS, [65, 1, 1, 66] + END_DATA, b"AB")  # flush marker: no output
    # offset high bits: 256 literals then one more, copied from 257 bytes back
    literals = [i & 0xFF for i in range(257)]
    check("1" * 257 + " 01 001 00 " + END_BITS, literals + [1] + END_DATA, bytes(literals + literals[:3]))
    try:
        decompress(stream("00 0", [5]), 0)
    except ValueError:
        pass
    else:
        raise AssertionError("copy before start of output was accepted")
    print("md_lz: all tests passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
