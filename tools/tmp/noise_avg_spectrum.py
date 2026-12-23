import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
from scipy.signal import welch
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Snare Drum Patches/AC SD Driver1.mtdrum'))
base.update({'mix':1,'distort':0,'level':0,'velNoise':0,'eqGain':0,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':1000,'noiseStereo':0,'pan':0,'noiseFiltMode':2,'noiseFiltFreq':20,'noiseQ':.1})
ps=[]
for orig in [1,0]:
 arr=[]
 for w in [.03,.05,.07,.1,.13,.17,.21,.25]:
  if orig:
   with MicrotonicVST2() as o:o.set_patch(base);z=o.render(seconds=.8,warmup=w);x=np.mean(z,0)[62:]
  else:
   z=render_fonic(base,.8,127,warmup=w);z=np.asarray(z,dtype=np.float32);z=np.stack([z,z]) if z.ndim==1 else z;x=np.mean(z,0)
  f,P=welch(x,44100,nperseg=16384);arr.append(P)
 ps.append(np.mean(arr,0))
P,Q=ps;print('ratio integrated')
for lo,hi in [(20,40),(40,80),(80,160),(160,320),(320,640),(640,1280),(1280,2560),(2560,5120),(5120,10240),(10240,20480)]:
 m=(f>=lo)&(f<hi);print(lo,hi,round(10*np.log10(np.sum(P[m])/np.sum(Q[m])),2))
print('total',20*np.log10(np.sqrt(np.sum(P))/np.sqrt(np.sum(Q))))
