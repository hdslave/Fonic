import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Bass Drum Patches/AC BD Back.mtdrum'))
base.update({'mix':1.0,'noiseEnvShape':0.0,'noiseAttack':0.0,'noiseDecay':5000.0,'eqGain':0.0,'level':0.0,'velNoise':0.0,'distort':0.0,'pan':0.0,'noiseStereo':0.0})
def rms_orig(p):
 with MicrotonicVST2() as o:
  o.set_patch(p);x=np.mean(o.render(seconds=.8),axis=0)
 return np.mean(x[2048:].astype(float)**2)
def rms_clone(p):
 x=np.mean(np.asarray(render_fonic(p,.8,127),dtype=np.float32),axis=0)
 return np.mean(x[2048:].astype(float)**2)
qs=[.1,.2,.5,.707,1,2,5,20]
for mode,mname,fs in [(0,'LP',[447,9463]),(1,'BP',[447,2000]),(2,'HP',[447,9463])]:
 for freq in fs:
  orow=[];crow=[]
  for q in qs:
   p=copy.deepcopy(base);p.update({'noiseFiltMode':float(mode),'noiseFiltFreq':float(freq),'noiseQ':float(q)})
   orow.append(rms_orig(p));crow.append(rms_clone(p))
  print(mname,freq,'orig db rel q707',' '.join(f'{q}:{10*np.log10(v/orow[3]):+.1f}' for q,v in zip(qs,orow)))
  print(mname,freq,'clone db rel q707',' '.join(f'{q}:{10*np.log10(v/crow[3]):+.1f}' for q,v in zip(qs,crow)))
  print(mname,freq,'o-c db',' '.join(f'{q}:{10*np.log10(o/c):+.1f}' for q,o,c in zip(qs,orow,crow)))
