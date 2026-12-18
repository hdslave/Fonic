import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,parse_patch,map_params
import numpy as np
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\AC BD Back.mtdrum'))
base.update({'mix':0,'oscWave':0,'oscFreq':1000,'oscAttack':0,'oscDecay':10000,'pitchModAmt':0,'noiseDecay':10,'distort':0,'eqGain':0,'level':0,'velOsc':0,'pan':0})
def r(w):
 with MicrotonicVST2() as o:
  o.set_patch(base);return np.mean(o.render(seconds=.05,warmup=w),axis=0)[63:]
ws=[0,.0116099773,.0232199546,.1,.13,.2,.37,.5]
xs=[r(w) for w in ws]
print('warm bestlag corr first10')
for w,x in zip(ws,xs):
 best=[]
 for lag in range(-6,7):
  if lag>=0:a=xs[3][lag:lag+400];b=x[:400]
  else:a=xs[3][:400];b=x[-lag:-lag+400]
  best.append((float(np.corrcoef(a,b)[0,1]),lag))
 print(w,sorted(best,reverse=True)[:2],np.round(x[:10],5))
