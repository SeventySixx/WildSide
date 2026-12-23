#!/usr/bin/env python3
"""Linear Z80 disassembler for reading a sound program taken from the user's ROM.

usage: z80dis.py <file> <rom offset of the program, hex> <from> <to>   (Z80 addresses, hex)
The program is assumed to be loaded at Z80 address 0. Output is derived from the ROM: keep it out of git.
"""
import sys

R = ["b", "c", "d", "e", "h", "l", "(hl)", "a"]
RP = ["bc", "de", "hl", "sp"]
RP2 = ["bc", "de", "hl", "af"]
CC = ["nz", "z", "nc", "c", "po", "pe", "p", "m"]
ALU = ["add a,", "adc a,", "sub ", "sbc a,", "and ", "xor ", "or ", "cp "]
ROT = ["rlc", "rrc", "rl", "rr", "sla", "sra", "sll", "srl"]
ACC = ["rlca", "rrca", "rla", "rra", "daa", "cpl", "scf", "ccf"]
BLOCK = {0xA0: "ldi", 0xB0: "ldir", 0xA8: "ldd", 0xB8: "lddr", 0xA1: "cpi", 0xB1: "cpir", 0xA9: "cpd", 0xB9: "cpdr"}


def decode(mem, pc):
    """Returns (text, next address)."""
    at = pc

    def byte():
        nonlocal at
        v = mem[at] if at < len(mem) else 0
        at += 1
        return v

    def word():
        low = byte()
        return f"0x{low | byte() << 8:04x}"

    def relative():
        d = byte()
        return f"0x{at + d - 256 * (d > 127):04x}"

    index = None
    op = byte()
    while op in (0xDD, 0xFD):
        index = "ix" if op == 0xDD else "iy"
        op = byte()

    def reg(n, memory_form=False):
        if index is None:
            return R[n]
        if n == 6:
            d = byte()
            return f"({index}{'-' if d > 127 else '+'}0x{256 - d if d > 127 else d:02x})"
        return R[n] if memory_form else {4: index + "h", 5: index + "l"}.get(n, R[n])

    def pair(table, p):
        return index if index and table[p] == "hl" else table[p]

    x, y, z = op >> 6, (op >> 3) & 7, op & 7
    p, q = y >> 1, y & 1
    if op == 0xCB:
        operand = reg(6) if index else None
        sub = byte()
        sx, sy, sz = sub >> 6, (sub >> 3) & 7, sub & 7
        operand = operand or R[sz]
        text = f"{ROT[sy]} {operand}" if sx == 0 else f"{['', 'bit', 'res', 'set'][sx]} {sy},{operand}"
    elif op == 0xED:
        sub = byte()
        sx, sy, sz = sub >> 6, (sub >> 3) & 7, sub & 7
        if sub in BLOCK:
            text = BLOCK[sub]
        elif sx == 1 and sz == 2:
            text = f"{'adc' if sy & 1 else 'sbc'} hl,{RP[sy >> 1]}"
        elif sx == 1 and sz == 3:
            a = word()
            text = f"ld {RP[sy >> 1]},({a})" if sy & 1 else f"ld ({a}),{RP[sy >> 1]}"
        elif sx == 1 and sz == 4:
            text = "neg"
        elif sx == 1 and sz == 6:
            text = f"im {[0, 0, 1, 2][sy & 3]}"
        elif sx == 1 and sz == 7:
            text = ["ld i,a", "ld r,a", "ld a,i", "ld a,r", "rrd", "rld", "nop", "nop"][sy]
        elif sx == 1 and sz == 5:
            text = "retn"
        else:
            text = f"db 0xed,0x{sub:02x}"
    elif x == 1:
        if op == 0x76:
            text = "halt"
        else:
            memory = y == 6 or z == 6
            left = reg(y, memory)
            text = f"ld {left},{reg(z, memory)}"
    elif x == 2:
        text = ALU[y] + reg(z)
    elif x == 0:
        if z == 0:
            text = ["nop", "ex af,af'"][y] if y < 2 else f"djnz {relative()}" if y == 2 else \
                f"jr {relative()}" if y == 3 else f"jr {CC[y - 4]},{relative()}"
        elif z == 1:
            text = f"add {pair(RP, 2)},{pair(RP, p)}" if q else f"ld {pair(RP, p)},{word()}"
        elif z == 2:
            if p < 2:
                text = f"ld a,({RP[p]})" if q else f"ld ({RP[p]}),a"
            else:
                a, name = word(), pair(RP, 2) if p == 2 else "a"
                text = f"ld {name},({a})" if q else f"ld ({a}),{name}"
        elif z == 3:
            text = f"{'dec' if q else 'inc'} {pair(RP, p)}"
        elif z in (4, 5):
            text = f"{'inc' if z == 4 else 'dec'} {reg(y)}"
        elif z == 6:
            target = reg(y)
            text = f"ld {target},0x{byte():02x}"
        else:
            text = ACC[y]
    else:
        if z == 0:
            text = f"ret {CC[y]}"
        elif z == 1:
            text = ["ret", "exx", f"jp ({pair(RP, 2)})", f"ld sp,{pair(RP, 2)}"][p] if q else f"pop {pair(RP2, p)}"
        elif z == 2:
            text = f"jp {CC[y]},{word()}"
        elif z == 3:
            if y == 0:
                text = f"jp {word()}"
            elif y in (2, 3):
                port = byte()
                text = f"out (0x{port:02x}),a" if y == 2 else f"in a,(0x{port:02x})"
            else:
                text = {4: f"ex (sp),{pair(RP, 2)}", 5: "ex de,hl", 6: "di", 7: "ei"}[y]
        elif z == 4:
            text = f"call {CC[y]},{word()}"
        elif z == 5:
            text = f"call {word()}" if q else f"push {pair(RP2, p)}"
        elif z == 6:
            text = f"{ALU[y]}0x{byte():02x}"
        else:
            text = f"rst 0x{y * 8:02x}"
    return text, at


def main():
    path, base, first, last = sys.argv[1], *(int(v, 16) for v in sys.argv[2:5])
    with open(path, "rb") as f:
        f.seek(base)
        mem = f.read(0x2000)
    pc = first
    while pc < last:
        text, nxt = decode(mem, pc)
        print(f"{pc:04x}  {text}")
        pc = nxt


if __name__ == "__main__":
    main()
