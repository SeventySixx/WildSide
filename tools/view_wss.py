# view_wss.py FILE ACTION_COUNT ACTION...: strip of the first frame of each listed action of a .wss file (x4, white line = origin);
# writes scratch/wss.png. Player files have 6 actions, helmet files 14 (docs/public/FORMAT.md).
import struct,sys,zlib
d=open(sys.argv[1],'rb').read(); p=8
pal=[tuple(d[p+3*i:p+3*i+3]) for i in range(16)]; p+=48
n=struct.unpack_from('<H',d,p)[0]; p+=2
frames=[]
for _ in range(n):
    l,t,w,h=struct.unpack_from('<hhHH',d,p); p+=8
    frames.append((l,t,w,h,d[p:p+w*h])); p+=w*h
acts=[]
nact=int(sys.argv[2])
for _ in range(nact):
    c=struct.unpack_from('<H',d,p)[0]; p+=2
    acts.append(struct.unpack_from('<%dH'%c,d,p)); p+=2*c
want=[int(a) for a in sys.argv[3:]]
S=4; cells=[]
for a in want:
    f=frames[acts[a][0]]; cells.append(f)
W=sum(f[2]*S+8 for f in cells); H=max(f[3] for f in cells)*S
img=[[(255,0,255)]*W for _ in range(H)]
x0=0
for f in cells:
    l,t,w,h,px=f
    for y in range(h):
        for x in range(w):
            v=px[y*w+x]
            if v:
                for dy in range(S):
                    for dx in range(S): img[y*S+dy][x0+x*S+dx]=pal[v]
    # origin marker: column at -l
    ox=x0+(-l)*S
    for y in range(H): 
        if 0<=ox<W: img[y][ox]=(255,255,255)
    x0+=w*S+8
rows=b''.join(b'\0'+bytes(c for px in r for c in px) for r in img)
def ch(t,b): return struct.pack('>I',len(b))+t+b+struct.pack('>I',zlib.crc32(t+b))
open('scratch/wss.png','wb').write(b'\x89PNG\r\n\x1a\n'+ch(b'IHDR',struct.pack('>IIBBBBB',W,H,8,2,0,0,0))+ch(b'IDAT',zlib.compress(rows))+ch(b'IEND',b''))
