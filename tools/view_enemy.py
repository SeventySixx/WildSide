# view.py LEVEL KIND [n frames frames...] : renders frames with the player near the first enemy of KIND
import struct, subprocess, os, sys, zlib, shutil, glob
lv, kind, dx, dy = int(sys.argv[1],0), int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4])
frames = [int(a) for a in sys.argv[5:]]
os.makedirs('scratch/foe', exist_ok=True)
for f in glob.glob('assets_generated/wsl/*.wss'): shutil.copy(f,'scratch/foe')
d=bytearray(open('assets_generated/wsl/level_%02x.wsl'%lv,'rb').read()); p=8
W=H=0
while p<len(d):
    n=struct.unpack_from('<I',d,p+4)[0]; t=bytes(d[p:p+4])
    if t==b'INFO': info=p+8
    if t==b'SPWN':
        sp=[struct.unpack_from('<BBhh',d,p+10+7*i) for i in range(struct.unpack_from('<H',d,p+8)[0])]
    p+=8+n
e=[s for s in sp if s[0]==kind]
print('spawns of kind',len(e),e[:3])
struct.pack_into('<hh',d,info+4,e[int(os.environ.get('I','0'))][2]+dx,e[int(os.environ.get('I','0'))][3]+dy)
name='scratch/foe/level_%02x.wsl'%lv
open(name,'wb').write(d)
env=dict(os.environ,SDL_VIDEODRIVER='dummy')
shots=[]
for n in frames:
    out=subprocess.run([os.path.abspath('build/local-win/wildside.exe'),'--level',name,'--frames',str(n),'--dump','scratch/foe/v.ppm'],env=env,capture_output=True,text=True,timeout=60)
    if out.returncode: sys.exit(out.stderr.strip() or 'wildside failed')
    b=open('scratch/foe/v.ppm','rb').read().split(b'\n',3); w,h=map(int,b[1].split()); shots.append(b[3])
rows=b''.join(b'\0'+b''.join(s[y*w*3:(y+1)*w*3]+b'\xff'*12 for s in shots) for y in range(h))
def ch(t,b): return struct.pack('>I',len(b))+t+b+struct.pack('>I',zlib.crc32(t+b))
open('scratch/view.png','wb').write(b'\x89PNG\r\n\x1a\n'+ch(b'IHDR',struct.pack('>IIBBBBB',(w+4)*len(shots),h,8,2,0,0,0))+ch(b'IDAT',zlib.compress(rows))+ch(b'IEND',b''))
