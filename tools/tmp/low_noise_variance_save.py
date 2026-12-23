import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
from scipy.signal import welch
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Bass Drum Patches/AC BD Back.mtdrum'))
base.update({'mix':1,'distort':0,'level':0,'velNoise':0,'eqGain':0,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':1000,'noiseStereo':0,'pan':0,'noiseFiltMode':0,'noiseFiltFreq':447.744,'noiseQ':.707})
def get(w,orig):
 if orig:
  with MicrotonicVST2() as o:o.set_patch(base);z=o.render(seconds=.8,warmup=w);x=np.mean(z,0)[62:]
 else:
  z=render_fonic(base,.8,127,warmup=w);z=np.asarray(z,dtype=np.float32);z=np.stack([z,z]) if z.ndim==1 else z;x=np.mean(z,0)
 f,P=welch(x,44100,nperseg=32768);return f,P
ws=[.03,.05,.07,.1,.13,.17,.21,.25]
arrs=[]
for orig in [1,0]:
 arr=[]
 for w in ws:arr.append(get(w,orig)[1])
 arrs.append(arr)
f,_=get(.1,1)
bands=[(20,40),(40,60),(60,80),(80,120),(120,160),(160,240),(240,320),(320,480)]
for lo,hi in bands:
 m=(f>=lo)&(f<hi);ds=[]
 for i in range(len(ws)):ds.append(10*np.log10(np.sum(arrs[0][i][m])/np.sum(arrs[1][i][m])))
 print(lo,hi,'ratios',np.round(ds,1),'mean',round(np.mean(ds),2),'sd',round(np.std(ds),2))
np.savez('analysis/low_noise_spectra.npz',f=f,orig=np.array(arrs[0]),clon=np.array(arrs[1]))
