import sys,json
from pathlib import Path
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
sr=44100
root=Path(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category')
files=[]
for cat in ['Bass Drum Patches','Pitched Patches']:files.extend(sorted((root/cat).glob('*.mtdrum')))
def mono(z):
 z=np.asarray(z);z=np.stack([z,z]) if z.ndim==1 else z
 return np.mean(z,0)
def bp(x,lo,hi):
 n=len(x);X=np.fft.rfft(x);fr=np.fft.rfftfreq(n,1/sr);m=(fr>=lo)&(fr<hi)
 return 10*np.log10(np.sum(abs(X[m])**2)/(n*n)+1e-18)
plugin=load_plugin(str(FONIC_VST3));rows=[]
for idx,f in enumerate(files):
 p=map_params(parse_patch(str(f)));dur=max(1.2,min(3.0,(p['oscAttack']+p['oscDecay']+p['noiseAttack']+p['noiseDecay'])/2000+.5))
 with MicrotonicVST2() as orig:
  orig.set_patch(p);xo=mono(orig.render(seconds=dur,warmup=.1))[63:]
 xc=mono(render_fonic(p,dur,127,warmup=.1,plugin=plugin));n=min(len(xo),len(xc));xo=xo[:n];xc=xc[:n]
 ds=[]
 for lo,hi in [(20,40),(40,80),(80,160)]:ds.append(bp(xc,lo,hi)-bp(xo,lo,hi))
 rd=20*np.log10(np.sqrt(np.mean(xc**2))/np.sqrt(np.mean(xo**2)))
 rows.append({'patch':f.parent.name+'/'+f.stem,'d20_40':ds[0],'d40_80':ds[1],'d80_160':ds[2],'rms':rd,'params':p})
 print(idx+1,len(files),rows[-1]['patch'],*[round(x,1) for x in ds],round(rd,1),flush=True)
Path('analysis/lowend_all_bass.json').write_text(json.dumps(rows,indent=2))
print('\nworst 40-80 deficits')
for r in sorted(rows,key=lambda x:x['d40_80'])[:15]:print(r['patch'],round(r['d20_40'],1),round(r['d40_80'],1),round(r['d80_160'],1),round(r['rms'],1),'osc',round(r['params']['oscFreq'],1),'wave',r['params']['oscWave'],'eq',round(r['params']['eqFreq'],1),round(r['params']['eqGain'],1),'dist',r['params']['distort'],'mix',round(r['params']['mix'],2))
print('\nworst 80-160 deficits')
for r in sorted(rows,key=lambda x:x['d80_160'])[:12]:print(r['patch'],round(r['d20_40'],1),round(r['d40_80'],1),round(r['d80_160'],1),round(r['rms'],1))
print('\nmeans',np.mean([r['d20_40'] for r in rows]),np.mean([r['d40_80'] for r in rows]),np.mean([r['d80_160'] for r in rows]))
