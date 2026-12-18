# Does the original normalize biquad noise power? Compare measured RMS with exact RBJ white-noise power.
import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from ab_compare import MicrotonicVST2,parse_patch,map_params
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Effect Patches/AC FX Raw.mtdrum'))
base.update({'mix':1,'noiseStereo':0,'distort':0,'level':0,'velNoise':0,'eqGain':0,'pan':0,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':10000,'oscDecay':10,'pitchModAmt':0})
def power(mode,fr,q,fs=44100):
 w=2*np.pi*fr/fs;alpha=np.sin(w)/(2*q);cw=np.cos(w);a0=1+alpha
 if mode==1:b=np.array([alpha/a0,0,-alpha/a0])
 elif mode==0:
  b0=(1-cw)/2/a0;b=np.array([b0,2*b0,b0])
 else:
  b0=(1+cw)/2/a0;b=np.array([b0,-2*b0,b0])
 a1=-2*cw/a0;a2=(1-alpha)/a0
 # denominator autocorrelation method same as C++
 den=(1-a2)*((1+a2)**2-a1*a1)
 r0=(1+a2)/max(den,1e-12);r1=-a1/(1+a2)*r0;r2=-a1*r1-a2*r0
 return (b[0]**2+b[1]**2+b[2]**2)*r0+2*(b[0]*b[1]+b[1]*b[2])*r1+2*b[0]*b[2]*r2
rows=[]
for mode in [0,1,2]:
 for q in [.3,.707,3,20]:
  vals=[]
  for fr in [500,3000,10000]:
   p=copy.deepcopy(base);p.update({'noiseFiltMode':mode,'noiseFiltFreq':fr,'noiseQ':q})
   with MicrotonicVST2() as o:o.set_patch(p);z=o.render(seconds=1.2,warmup=.2)
   x=np.mean(z,0);x=x[int(.4*44100):int(.9*44100)]
   rms=np.sqrt(np.mean(x*x)); pw=power(mode,fr,q)
   vals.append((fr,rms,pw,rms/np.sqrt(pw),rms*np.sqrt(pw)))
  rows.append((mode,q,vals))
print('mode q | fr rms sqrtpower unnormalizedRatio=rms/sqrtpow normalizedRatio=rms*sqrtpow')
for mode,q,vals in rows:
 print(mode,q,' '.join(f'{fr}:{r:.4f}/{np.sqrt(pw):.3f}/{ur:.3f}/{nr:.4f}' for fr,r,pw,ur,nr in vals))
print('variation ratios: if unnorm model correct ur constant; if norm model correct nr constant')
for idx,name in [(3,'unnorm'),(4,'norm')]:
 arr=[]
 for mode,q,vals in rows:
  xs=[v[idx] for v in vals]
  arr += [x/np.mean(xs) for x in xs]
 print(name,'mean rel deviation',np.mean(np.abs(np.array(arr)-1)),'max',np.max(np.abs(np.array(arr)-1)))
