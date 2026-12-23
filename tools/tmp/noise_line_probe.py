import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
from scipy.signal import welch
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Bass Drum Patches/AC BD Back.mtdrum'))
base.update({'mix':1,'distort':0,'level':0,'velNoise':0,'eqGain':0,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':9000,'noiseStereo':0,'pan':0,'noiseFiltMode':2,'noiseFiltFreq':20,'noiseQ':.1})
with MicrotonicVST2() as o:o.set_patch(base);a=o.render(seconds=5,warmup=.1)
b=render_fonic(base,5,127,warmup=.1);b=np.asarray(b,dtype=np.float32);b=np.stack([b,b]) if b.ndim==1 else b
for tag,z in [('orig',np.mean(a,0)[62:]),('clon',np.mean(b,0))]:
 f,P=welch(z,44100,nperseg=262144,noverlap=131072)
 ix=np.argsort(P[(f<500)])[:0]
 inds=np.argsort(P[(f>=5)&(f<500)])[-20:][::-1];freqs=f[(f>=5)&(f<500)][inds]
 print(tag,'top',[(round(freqs[i],2),round(10*np.log10(P[(f>=5)&(f<500)][inds[i]]),1)) for i in range(15)])
 print('sel',[(q,round(10*np.log10(np.max(P[(f>q-2)&(f<q+2)])),1)) for q in [21.5,43.1,86.1,129.2,172.2,215.3,258.4,301.4,344.5]])
