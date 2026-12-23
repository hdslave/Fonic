import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
sr=44100
plugin=load_plugin(str(FONIC_VST3))
def mono(z):
 z=np.asarray(z);z=np.stack([z,z]) if z.ndim==1 else z
 return np.mean(z,0)
def bp(x,lo,hi):
 n=len(x);X=np.fft.rfft(x);fr=np.fft.rfftfreq(n,1/sr);m=(fr>=lo)&(fr<hi)
 return 10*np.log10(np.sum(abs(X[m])**2)/(n*n)+1e-18)
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\SC BD March.mtdrum'))
base['mix']=1;base['distort']=0;base['eqGain']=0
print('warm noise-only d20-40 d40-80 d80-160 rmsD')
rows=[]
for warm in [.1,.13,.17,.23,.29,.37]:
 with MicrotonicVST2() as orig:
  orig.set_patch(base);xo=mono(orig.render(seconds=1.4,warmup=warm))[63:]
 xc=mono(render_fonic(base,1.4,127,warmup=warm,plugin=plugin));n=min(len(xo),len(xc));xo=xo[:n];xc=xc[:n]
 ds=[bp(xc,a,b)-bp(xo,a,b) for a,b in [(20,40),(40,80),(80,160)]];rd=20*np.log10(np.sqrt(np.mean(xc**2))/np.sqrt(np.mean(xo**2)))
 rows.append(ds+[rd]);print(warm,*[round(x,2) for x in rows[-1]])
print('means',np.mean(rows,axis=0).round(2).tolist(),'mins',np.min(rows,axis=0).round(2).tolist(),'maxs',np.max(rows,axis=0).round(2).tolist())
