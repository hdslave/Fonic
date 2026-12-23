import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
from scipy.signal import welch
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Snare Drum Patches/AC SD Driver1.mtdrum'))
base.update({'mix':1,'distort':0,'level':0,'velNoise':0,'eqGain':0,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':1000,'noiseStereo':0,'pan':0})
def rp(p,d=.8):
 with MicrotonicVST2() as o:o.set_patch(p);a=o.render(seconds=d)
 b=render_fonic(p,d,127);b=np.asarray(b,dtype=np.float32);b=np.stack([b,b]) if b.ndim==1 else b
 return np.mean(a,0)[62:],np.mean(b,0)
for mode,fq,q in [(0,1415.89,.707),(0,448,.707),(0,7500,.707),(1,1415,.707),(2,1415,5.36)]:
 p=copy.deepcopy(base);p.update({'noiseFiltMode':mode,'noiseFiltFreq':fq,'noiseQ':q})
 a,b=rp(p)
 f,P=welch(a,44100,nperseg=16384);f2,Q=welch(b,44100,nperseg=16384)
 print('\nmode',mode,'fq',fq,'q',q,'ratio dB orig-clone')
 print([(int(x),round(10*np.log10(P[np.argmin(abs(f-x))]/Q[np.argmin(abs(f2-x))]),2)) for x in [30,50,80,120,200,320,500,800,1200,1600,2400,4000,8000,16000]])
