import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
from scipy.signal import welch
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Snare Drum Patches/AC SD Driver1.mtdrum'))
base.update({'mix':1,'distort':0,'level':0,'velNoise':0,'eqGain':0,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':1000,'noiseStereo':0,'pan':0,'noiseFiltMode':0,'noiseFiltFreq':19000,'noiseQ':.1})
with MicrotonicVST2() as o:o.set_patch(base);a=o.render(seconds=1.5)
b=render_fonic(base,1.5,127);b=np.asarray(b,dtype=np.float32);b=np.stack([b,b]) if b.ndim==1 else b
x=np.mean(a,0)[62:];y=np.mean(b,0)
f,P=welch(x,44100,nperseg=32768);f2,Q=welch(y,44100,nperseg=32768)
# integrate mean power in 1/6 octave geometric bands
cent=20*2**(np.arange(0,60)/6)
print('center ratioDb orig-clone')
for c in cent:
 lo=c/2**(1/12);hi=c*2**(1/12)
 if hi>20000:break
 mask=(f>=lo)&(f<hi);mask2=(f2>=lo)&(f2<hi)
 if np.sum(mask)<2:continue
 r=10*np.log10(np.mean(P[mask])/np.mean(Q[mask2]))
 print(f'{c:.0f}:{r:+.2f}',end=' ')
print()
# cumulative low/high ratios
for lo,hi in [(20,80),(80,160),(160,500),(500,2000),(2000,6000),(6000,20000)]:
 mask=(f>=lo)&(f<hi);print(lo,hi,10*np.log10(np.sum(P[mask])/np.sum(Q[mask])))
