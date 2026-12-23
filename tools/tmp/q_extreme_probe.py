import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Bass Drum Patches/AC BD Back.mtdrum'))
base.update({'mix':1.0,'noiseFiltMode':1.0,'noiseFiltFreq':750.0,'noiseDecay':1000.0,'noiseAttack':0.0,'distort':0.0,'level':0.0,'eqGain':0.0,'velNoise':0.0,'pan':0.0,'noiseStereo':0.0,'noiseEnvShape':0.0})
qs=[.1,.5,.707,1,2,5,10,20,50,100,237,500,1000,2377,5000]
def db(x):return 20*np.log10(np.sqrt(np.mean(np.mean(x,axis=0)[441:4410]**2))+1e-12)
print('q orig clone diff')
with MicrotonicVST2() as o:
 for q in qs:
  p=copy.deepcopy(base);p['noiseQ']=q
  o.set_patch(p);ref=o.render(seconds=.25)
  cl=render_fonic(p,.25,127);cl=np.asarray(cl,dtype=np.float32);cl=np.stack([cl,cl]) if cl.ndim==1 else cl
  a,b=db(ref),db(cl)
  print(f'{q:g} {a:.2f} {b:.2f} {a-b:+.2f}')
