import sys,copy,pickle
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
from scipy.signal import welch
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Bass Drum Patches/AC BD Back.mtdrum'))
def patch(mode,freq,q):
 p=copy.deepcopy(base);p.update({'mix':1.0,'noiseFiltMode':float(mode),'noiseFiltFreq':float(freq),'noiseQ':float(q),'noiseDecay':8000.0,'noiseAttack':0.0,'eqGain':0.0,'level':0.0,'velNoise':0.0,'pan':0.0,'noiseStereo':0.0,'distort':0.0});return p
def spec(x):
 f,P=welch(x[4096:44100*2],44100,nperseg=16384,noverlap=8192);return f,P
def ro(p,w):
 with MicrotonicVST2() as o:
  o.set_patch(p);return spec(np.mean(o.render(seconds=2,warmup=w),axis=0))
def rc(p,w):return spec(np.mean(np.asarray(render_fonic(p,2,127,warmup=w),dtype=np.float32),axis=0))
settings=[(0,19000,.1),(0,19000,.707),(0,8000,.707),(0,2000,.707),(0,447,.707),(0,2000,5),(1,19000,.1),(1,2000,.707),(1,447,.707),(1,2000,5),(2,19000,.1),(2,2000,.707),(2,447,.707),(2,2000,5)]
out={}
for s in settings:
 print('setting',s,flush=True)
 p=patch(*s); oo=[];cc=[]
 for w in [.03,.17,.41]:
  f,po=ro(p,w);oo.append(po)
  fc,pc=rc(p,w);cc.append(pc)
 out[s]={'f':f,'orig':np.mean(oo,axis=0),'clone':np.mean(cc,axis=0)}
pickle.dump(out,open('analysis/noise_spectra.pkl','wb'))
print('saved analysis/noise_spectra.pkl')
