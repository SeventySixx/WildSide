# Run every converted level headless for 240 frames; reports crashes. Run from the repo root: python -I -u -B tools/run_all_levels.py (takes minutes; use run_in_background). Needs scratch/ to exist.
import os,glob,subprocess
env=dict(os.environ,SDL_VIDEODRIVER='dummy'); exe=os.path.abspath('build/local-win/wildside.exe'); bad=[]
levels=sorted(glob.glob('assets_generated/wsl/level_*.wsl'))
for f in levels:
    try:
        r=subprocess.run([exe,'--level',f,'--frames','240','--dump','scratch/all.ppm'],env=env,capture_output=True,text=True,timeout=60)
        if r.returncode: bad.append((f,r.returncode,r.stderr[-200:]))
    except subprocess.TimeoutExpired: bad.append((f,'timeout'))
print(len(levels),'levels, failures:',len(bad),bad[:5])
