import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
from scipy.signal import welch
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Bass Drum Patches/AC BD Back.mtdrum'))
base.update({'mix':1.0,'noiseFiltMode':0.0,'noiseFiltFreq':19000.0,'noiseQ':0.707,'noiseDecay':5000.0,'noiseAttack':0.0,'distort':0.0,'level':0.0,'velNoise':0.0,'pan':0.0,'noiseStereo':0.0,'eqFreq':1000.0})
cent=np.array([50,100,200,400,700,1000,1500,2000,4000,8000,16000])
def spec_orig(g,w):
 p=copy.deepcopy(base);p['eqGain']=g
 with MicrotonicVST2() as o:
  o.set_patch(p);x=np.mean(o.render(seconds=1.5,warmup=w),axis=0)
 f,P=welch(x[2048:],44100,nperseg=8192);return f,P
def spec_clone(g,w):
 p=copy.deepcopy(base);p['eqGain']=g
 x=np.mean(np.asarray(render_fonic(p,1.5,127,warmup=w),dtype=np.float32),axis=0)
 f,P=welch(x[2048:],44100,nperseg=8192);return f,P
def bands(f,P):return np.array([np.sum(P[(f>c/1.1)&(f<c*1.1)]) for c in cent])
for who,fn in [('orig',spec_orig),('clone',spec_clone)]:
 responses={}
 for g in [0,-10,-20,-28,-40,10,20,40]:
  ps=[]
  for w in [.03,.17]:ps.append(fn(g,w)[1])
  f,P=fn(g,.03);responses[g]=bands(f,np.mean(ps,axis=0))
 print('\n',who)
 for g in [-10,-20,-28,-40,10,20,40]:print(g,' '.join(f'{int(c)}:{v:+.1f}' for c,v in zip(cent,10*np.log10(responses[g]/responses[0]))))
