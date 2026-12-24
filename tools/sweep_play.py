#!/usr/bin/env python3
"""Plays a few fixed scripts on every level, on the original and on the engine, and prints the first frame where the
player's position differs by more than 2 px.

sweep_play.py ROM [LEVEL ...]   (levels in hex; 1..69 by default). About two minutes for all. Needs the converted assets
and the built game. Run with `python -I -B` from the repository root.
"""
import os
import struct
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from compare_play import CONSOLE, SETTLE, TRACE, signed
from emu import Emu

# one emulator for many levels and scripts
m=Emu(sys.argv[1]); m.boot(); first=m.save(); m.warp(2); m.warp(0x31); start=m.save()
SCRIPTS=["wait 10; right 90; wait 30","wait 10; left 60; wait 30","wait 10; right+run 40; right+jump 25; right 30; wait 20","wait 10; jump 30; wait 20; down 20; down+right 30; wait 20"]
def run(level,script):
    m.load(start if level else first)
    if level: m.warp(level)
    m.run(SETTLE); age=(m.since_start if level else 320)+SETTLE; helmet=m.u16(m.HELMET)
    theirs=[]
    for part in script.split(';'):
        names,count=part.split()
        held='+'.join(filter(None,(CONSOLE.get(n,n) for n in names.split('+'))))
        for _ in range(int(count)):
            m.run(1,held); p=m.player()
            if not p or not m.u16(m.HEALTH): break
            theirs.append((m.u16(p+0x1A),m.u16(p+0x1E)-m.top_margin(),signed(m.u32(p+0x26)),signed(m.u32(p+0x2A)),m.u16(m.HEALTH)))
    r=subprocess.run([TRACE,'assets_generated/wsl/level_%02x.wsl'%level,str(age),'wait 1; '+script,str(helmet)],capture_output=True,text=True,timeout=60)
    ours=[(int(w[1]),int(w[2]),float(w[3]),float(w[4]),int(w[5])) for w in map(str.split,r.stdout.split('\n')) if w]
    d_=open('assets_generated/wsl/level_%02x.wsl'%level,'rb').read(); k=d_.find(b'INFO'); bottom=struct.unpack_from('<H',d_,k+10)[0]*16
    for i,(a,b) in enumerate(zip(theirs,ours)):
        if max(a[1],b[1])>=bottom: break
        if max(abs(a[0]-b[0]),abs(a[1]-b[1]))>int(__import__("os").environ.get("TOL","2")): return i,a,b
    return None
if __name__=='__main__':
    for level in (range(1,106) if len(sys.argv)<3 else [int(x,16) for x in sys.argv[2:]]):
        out=[]
        for n,s in enumerate(SCRIPTS):
            try: d=run(level,s)
            except RuntimeError as e: out.append('s%d %s'%(n,e)); continue
            if d: out.append('s%d f%d o=%d,%d,%.2f,%.2f,%d e=%d,%d,%.2f,%.2f,%d'%((n,d[0])+d[1]+d[2]))
        print('%02x'%level,' | '.join(out) or 'ok',flush=True)
