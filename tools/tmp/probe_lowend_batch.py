import sys
from pathlib import Path
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
sr=44100
root=Path(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category')
files=[]
for d in sorted(root.iterdir()):
 if d.is_dir():files.extend(sorted(d.glob('*.mtdrum'))[:6])
def mono(z):
 z=np.asarray(z);z=np.stack([z,z]) if z.ndim==1 else z
 return np.mean(z,0)
def bp_power(x,lo,hi):
 # FFT brickwall analysis only; enough for relative low-end energy.
 n=len(x);X=np.fft.rfft(x);fr=np.fft.rfftfreq(n,1/sr);m=(fr>=lo)&(fr<hi)
 # parseval-normalized band power, independent-ish of duration
 return 10*np.log10(np.sum(abs(X[m])**2)/(n*n)+1e-18)
plugin=load_plugin(str(FONIC_VST3))
rows=[]
print('patch d20-80 d80-160 rmsD')
for f in files:
 p=map_params(parse_patch(str(f)))
 dur=max(1.2,min(5.0,(p['oscAttack']+p['oscDecay']+p['noiseAttack']+p['noiseDecay'])/2000+.5))
 with MicrotonicVST2() as orig:
  orig.set_patch(p);xo=mono(orig.render(seconds=dur,warmup=.1))[63:]
 xc=mono(render_fonic(p,dur,127,warmup=.1,plugin=plugin))
 n=min(len(xo),len(xc));xo=xo[:n];xc=xc[:n]
 vals=[]
 for lo,hi in [(20,80),(80,160)]:
  vals.append(bp_power(xc,lo,hi)-bp_power(xo,lo,hi))
 rd=20*np.log10(np.sqrt(np.mean(xc**2))/np.sqrt(np.mean(xo**2)))
 rows.append((f.parent.name+'/'+f.stem,*vals,rd,p))
 print(rows[-1][0],round(vals[0],1),round(vals[1],1),round(rd,1))
print('\nmeans',np.mean([r[1] for r in rows]),np.mean([r[2] for r in rows]),np.mean([r[3] for r in rows]))
print('worst low deficit')
for r in sorted(rows,key=lambda x:x[1])[:10]:print(r[0],round(r[1],1),round(r[2],1),round(r[3],1),'osc',round(r[4]['oscFreq'],1),'wave',r[4]['oscWave'],'eq',round(r[4]['eqFreq'],1),round(r[4]['eqGain'],1),'mix',r[4]['mix'])
print('low excess')
for r in sorted(rows,key=lambda x:x[1],reverse=True)[:8]:print(r[0],round(r[1],1),round(r[2],1),round(r[3],1))
