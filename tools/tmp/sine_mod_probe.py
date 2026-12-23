import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
from scipy.signal import hilbert
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Bass Drum Patches/AC BD Back.mtdrum'))
base.update({'mix':0.0,'oscWave':0.0,'oscFreq':500.0,'oscAttack':0.0,'oscDecay':5000.0,'pitchModShape':1.0,'pitchModAmt':6.0,'distort':0.0,'eqGain':0.0,'level':0.0,'velMod':0.0,'velOsc':0.0,'pan':0.0})
def inst(x):
 x=np.mean(x,axis=0);z=hilbert(x);return np.diff(np.unwrap(np.angle(z)))*44100/(2*np.pi)
for rate in [1,10,100,500,1000,2000]:
 p=copy.deepcopy(base);p['pitchModRate']=rate
 with MicrotonicVST2() as o:o.set_patch(p);a=o.render(seconds=.3)
 b=render_fonic(p,.3,127);b=np.asarray(b,dtype=np.float32);b=np.stack([b,b]) if b.ndim==1 else b
 fa,fb=inst(a)[62:],inst(b)
 print('\nrate',rate)
 print('orig',np.round(np.median(fa[:200].reshape(-1,20),axis=1),1))
 print('clon',np.round(np.median(fb[:200].reshape(-1,20),axis=1),1))
