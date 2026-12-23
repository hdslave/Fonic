import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Bass Drum Patches/AC BD Back.mtdrum'))
base.update({'mix':1.0,'noiseEnvShape':0.0,'noiseAttack':0.0,'noiseDecay':5000.0,'eqGain':0.0,'level':0.0,'velNoise':0.0,'distort':0.0,'pan':0.0,'noiseStereo':0.0,'noiseQ':0.1})
def ro(p):
 with MicrotonicVST2() as o:
  o.set_patch(p);x=np.mean(o.render(seconds=.8),axis=0)
 return np.mean(x[2048:].astype(float)**2)
def rc(p):
 x=np.mean(np.asarray(render_fonic(p,.8,127),dtype=np.float32),axis=0);return np.mean(x[2048:].astype(float)**2)
for mode,n in [(0,'LP'),(1,'BP'),(2,'HP')]:
 print(n)
 for freq in [447,1000,2000,3000,4000,6000,9463]:
  p=copy.deepcopy(base);p.update({'noiseFiltMode':float(mode),'noiseFiltFreq':float(freq)})
  print(freq,'o-c db',round(10*np.log10(ro(p)/rc(p)),2))
