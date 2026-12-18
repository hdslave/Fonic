import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,parse_patch,map_params
import numpy as np
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\AC BD Back.mtdrum'))
base.update({'mix':1,'noiseFiltMode':0,'noiseFiltFreq':20000,'noiseQ':.707,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':10000,'oscDecay':10,'distort':0,'eqGain':0,'level':0,'velNoise':0,'pan':0,'noiseStereo':0})
def r(w):
 with MicrotonicVST2() as o:
  o.set_patch(base);return np.mean(o.render(seconds=.4,warmup=w),axis=0)[63:]
xs=[r(w) for w in [.1,.13,.2,.37]]
print('warm waveform correlations first 20/200/2000 samples')
for i in range(1,len(xs)):
 for n in [20,200,2000]:
  a=xs[0][:n];b=xs[i][:n]
  print(i,n,round(float(np.corrcoef(a,b)[0,1]),4),'maxdiff',float(np.max(np.abs(a-b))))
print('first10',np.round(xs[0][:10],6));print('warm2first10',np.round(xs[1][:10],6))
