import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
from scipy.signal import welch
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Bass Drum Patches/AC BD Back.mtdrum'))
base.update({'mix':1.0,'noiseFiltMode':0.0,'noiseFiltFreq':19000.0,'noiseQ':0.707,'noiseDecay':5000.0,'noiseAttack':0.0,'distort':0.0,'level':0.0,'velNoise':0.0,'pan':0.0,'noiseStereo':0.0,'eqFreq':80.0,'eqGain':22.5})
cent=np.array([20,30,40,50,63,80,100,126,160,200,320,640,1000,2000,8000])
def spec_orig(g):
 p=copy.deepcopy(base);p['eqGain']=g
 with MicrotonicVST2() as o:
  o.set_patch(p);x=np.mean(o.render(seconds=1.5),axis=0)
 f,P=welch(x[2048:],44100,nperseg=16384);return f,P
def spec_clone(g):
 p=copy.deepcopy(base);p['eqGain']=g
 x=np.mean(np.asarray(render_fonic(p,1.5,127),dtype=np.float32),axis=0)
 f,P=welch(x[2048:],44100,nperseg=16384);return f,P
def bands(f,P):return np.array([np.sum(P[(f>c/1.07)&(f<c*1.07)]) for c in cent])
for who,fn in [('orig',spec_orig),('clone',spec_clone)]:
 f,p0=fn(0);f,p1=fn(22.5);r=10*np.log10(bands(f,p1)/bands(f,p0))
 print(who,' '.join(f'{int(c)}:{v:+.1f}' for c,v in zip(cent,r)))
