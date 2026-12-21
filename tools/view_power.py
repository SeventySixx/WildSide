# view_power.py LEVEL HELMET FRAME...: headless renders of a converted level with the special button pressed every AS (default 40) frames;
# writes scratch/view.png. Run from the repo root after convert_levels.py and a build.
import struct, subprocess, os, sys, zlib, shutil, glob
lv, helmet = int(sys.argv[1],0), sys.argv[2]
frames = [int(a) for a in sys.argv[3:]]
os.makedirs('scratch/foe', exist_ok=True)
for f in glob.glob('assets_generated/wsl/*.wss'): shutil.copy(f,'scratch/foe')
shutil.copy('assets_generated/wsl/level_%02x.wsl'%lv,'scratch/foe/')
name='scratch/foe/level_%02x.wsl'%lv
env=dict(os.environ,SDL_VIDEODRIVER='dummy')
shots=[]
for n in frames:
    subprocess.run([os.path.abspath('build/local-win/wildside.exe'),'--level',name,'--helmet',helmet,'--auto-special',os.environ.get('AS','40'),'--frames',str(n),'--dump','scratch/foe/v.ppm'],env=env,capture_output=True,text=True,timeout=60)
    b=open('scratch/foe/v.ppm','rb').read().split(b'\n',3); w,h=map(int,b[1].split()); shots.append(b[3])
rows=b''.join(b'\0'+b''.join(s[y*w*3:(y+1)*w*3]+b'\xff'*12 for s in shots) for y in range(h))
def ch(t,b): return struct.pack('>I',len(b))+t+b+struct.pack('>I',zlib.crc32(t+b))
open('scratch/view.png','wb').write(b'\x89PNG\r\n\x1a\n'+ch(b'IHDR',struct.pack('>IIBBBBB',(w+4)*len(shots),h,8,2,0,0,0))+ch(b'IDAT',zlib.compress(rows))+ch(b'IEND',b''))
