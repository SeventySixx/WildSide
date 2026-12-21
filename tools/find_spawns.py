# find_spawns.py TYPE : lists the levels with spawns of an enemy type: (level hex, count, first three (type, packed hits+pace, x, y)).
import struct,glob,sys
k=int(sys.argv[1]); o=[]
for f in sorted(glob.glob('assets_generated/wsl/level_*.wsl')):
    d=open(f,'rb').read(); i=d.find(b'SPWN'); n=struct.unpack_from('<H',d,i+8)[0]
    t=[x for x in (struct.unpack_from('<BBhh',d,i+10+6*j) for j in range(n)) if x[0]==k]
    if t: o.append((f[-6:-4],len(t),t[:3]))
for x in o[:5]: print(x)
