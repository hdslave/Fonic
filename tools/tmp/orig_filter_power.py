import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,parse_patch,map_params
import numpy as np
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Bass Drum Patches/AC BD Back.mtdrum'))
def patch(mode,freq,q):
 p=copy.deepcopy(base);p.update({'mix':1.0,'noiseFiltMode':float(mode),'noiseFiltFreq':float(freq),'noiseQ':float(q),'noiseDecay':8000.0,'noiseAttack':0.0,'eqGain':0.0,'level':0.0,'velNoise':0.0,'pan':0.0,'noiseStereo':0.0,'distort':0.0});return p
def rms_orig(p,w):
 with MicrotonicVST2() as o:
  o.set_patch(p);x=np.mean(o.render(seconds=2,warmup=w),axis=0)
 x=x[4096:44100]
 return np.mean(x*x)
rows=[]
for mode,mname in [(0,'LP'),(1,'BP'),(2,'HP')]:
 for freq,q in [(19000,.1),(8000,.707),(2000,.707),(447,.707),(2000,5),(447,5)]:
  p=patch(mode,freq,q); vals=[rms_orig(p,w) for w in [.03,.17,.41]]
  power=np.mean(vals);rows.append((mname,freq,q,power))
  print(mname,freq,q,'db',10*np.log10(power))
print('\nrelative same mode wide/2000 ref')
for mode,mname in [(0,'LP'),(1,'BP'),(2,'HP')]:
 rs=[r for r in rows if r[0]==mname];ref=rs[1][3] if mname=='LP' else rs[1][3]
 for r in rs: print(mname,r[1],r[2],'rel db',round(10*np.log10(r[3]/ref),2))
