import sys,glob,numpy as np
from pathlib import Path
sys.path.insert(0,'tools')
from batch_compare import compare_one
from pedalboard import load_plugin
from ab_compare import FONIC_VST3
pl=load_plugin(str(FONIC_VST3))
fs=sorted(Path(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches').glob('*.mtdrum'))
rows=[]
for f in fs:
    r=compare_one(f,pl,velocity=100);rows.append(r)
rows.sort(key=lambda r:-max(abs(r['peak_delta']),abs(r['rms_delta'])))
for r in rows[:12]:print(r['patch'],round(r['peak_delta'],2),round(r['rms_delta'],2),[round(x,1) for x in r['profile_delta'][:6]],'velMod',round(r['params']['velMod'],2),'velOsc',round(r['params']['velOsc'],2))
print(len(rows),'mean abs',np.mean([abs(r['peak_delta']) for r in rows]),np.mean([abs(r['rms_delta']) for r in rows]))
