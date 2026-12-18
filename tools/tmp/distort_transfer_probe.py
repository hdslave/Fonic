import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2
import numpy as np
base={
'oscWave':0,'oscFreq':100.0,'pitchModShape':0,'pitchModAmt':0.0,'pitchModRate':10.0,'oscAttack':0.0,'oscDecay':5000.0,
'noiseFiltMode':0.0,'noiseFiltFreq':20000.0,'noiseQ':0.707,'noiseEnvShape':0.0,'noiseAttack':0.0,'noiseDecay':10.0,'noiseStereo':False,
'mix':0.0,'distort':0.0,'eqFreq':632.46,'eqGain':0.0,'level':0.0,'pan':0.0,'velOsc':0.0,'velNoise':0.0,'velMod':0.0}
# enough keys for harness
def render(d):
 p=copy.deepcopy(base);p['distort']=d
 with MicrotonicVST2() as o:
  o.set_patch(p);return np.mean(o.render(seconds=.5),axis=0)
x0=render(0)[10000:15000]
print('x range',x0.min(),x0.max())
for d in [.05,.1,.18,.25,.4,.5,1]:
 y=render(d)[10000:15000]
 # bin y by x, report median at amplitude fractions
 bins=np.linspace(-.225,.225,31);ii=np.digitize(x0,bins)-1
 pts=[]
 for target in [-.2,-.15,-.1,-.05,0,.05,.1,.15,.2]:
  bi=np.argmin(abs((bins[:-1]+bins[1:])/2-target));sel=ii==bi
  pts.append(np.median(y[sel]) if np.any(sel) else np.nan)
 print('d',d,'ys',' '.join(f'{v:+.4f}' for v in pts),'minmax',y.min(),y.max(),'mean',y.mean())
