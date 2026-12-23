"""Sega's "Enigma" name table compression (the routine at 0x134CA of the game)."""


def decompress(data, start, base=0, max_words=4096):
    """The words of the stream at `start`, each with `base` added. Raises ValueError on a runaway stream."""
    inline_bits, flag_mask = data[start], data[start + 1]
    incrementing = (int.from_bytes(data[start + 2:start + 4], "big") + base) & 0xFFFF
    common = (int.from_bytes(data[start + 4:start + 6], "big") + base) & 0xFFFF
    position = (start + 6) * 8

    def bits(n):
        nonlocal position
        if position + n > len(data) * 8:
            raise ValueError("stream runs past the data")
        value = 0
        for _ in range(n):
            value = value << 1 | (data[position >> 3] >> (7 - (position & 7)) & 1)
            position += 1
        return value

    def inline():
        flags = 0
        for k, flag in enumerate((0x8000, 0x4000, 0x2000, 0x1000, 0x0800)):
            if flag_mask & (0x10 >> k) and bits(1):
                flags |= flag
        return (bits(inline_bits) + base + flags) & 0xFFFF

    out = []
    while True:
        if len(out) > max_words:
            raise ValueError("stream too long")
        if bits(1) == 0:
            same = bits(1)
            for _ in range(bits(4) + 1):
                out.append(common if same else incrementing)
                if not same:
                    incrementing = (incrementing + 1) & 0xFFFF
            continue
        mode, count = bits(2), bits(4)
        if mode == 3:
            if count == 15:
                return out
            out += [inline() for _ in range(count + 1)]
            continue
        value = inline()
        for _ in range(count + 1):
            out.append(value)
            value = (value + (0, 1, -1)[mode]) & 0xFFFF
