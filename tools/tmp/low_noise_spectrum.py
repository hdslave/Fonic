import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
from scipy.signal import welch
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Bass Drum Patches/AC BD Back.mtdrum'))
base.update({'mix':1,'distort':0,'level':0,'velNoise':0,'eqGain':0,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':1000,'noiseStereo':0,'pan':0,'noiseFiltMode':0,'noiseFiltFreq':447.744,'noiseQ':.707})
ps=[]
for orig in [1,0]:
 arr=[]
 for w in [.03,.05,.07,.1,.13,.17,.21,.25]:
  if orig:
   with MicrotonicVST2() as o:o.set_patch(base);z=o.render(seconds=.8,warmup=w);x=np.mean(z,0)[62:]
  else:
   z=render_fonic(base,.8,127,warmup=w);z=np.asarray(z,dtype=np.float32);z=np.stack([z,z]) if z.ndim==1 else z;x=np.mean(z,0)
  f,P=welch(x,44100,nperseg=32768);arr.append(P)
 ps.append(np.mean(arr,0))
P,Q=ps
print('ratio integrated orig/clon dB')
edges=[10,20,30,40,60,80,120,160,240,320,480,640,960,1280,2560,5120,10240,20480]
for lo,hi in zip(edges[:-1],edges[1:]):
 m=(f>=lo)&(f<hi);print(lo,hi,round(10*np.log10(np.sum(P[m])/np.sum(Q[m])),2))
print('rms ratio db',20*np.log10(np.sqrt(np.sum(P))/np.sqrt(np.sum(Q))))
