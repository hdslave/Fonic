import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params,db
import numpy as np
from scipy.signal import hilbert
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\AC BD Back.mtdrum'))
base.update({'mix':0.0,'eqGain':0.0,'velOsc':0.0,'noiseDecay':10.0})
def ro():
 with MicrotonicVST2() as o:
  o.set_patch(base);x=np.mean(o.render(seconds=.4),axis=0)
 return x[64:] # compensate measured latency
def rc():return np.mean(np.asarray(render_fonic(base,.4,127),dtype=np.float32),axis=0)
a=ro();b=rc()
# trim same
n=min(len(a),len(b));a=a[:n];b=b[:n]
for lab,x in [('orig',a),('clone',b)]:
 z=hilbert(x);env=np.abs(z);phase=np.unwrap(np.angle(z));inst=np.diff(phase)*44100/(2*np.pi)
 print('\n',lab)
 print('time env freq')
 for ms in [1,2,3,5,8,10,15,20,30,50,100,200,300]:
  i=int(ms*44.1)
  print(ms,round(db(env[i]),2),round(inst[i],2))
print('\nwavecorr windows')
for lo,hi in [(0,5),(5,10),(10,25),(25,50),(50,100),(100,200)]:
 aa=a[int(lo*44.1):int(hi*44.1)];bb=b[int(lo*44.1):int(hi*44.1)]
 print(lo,hi,'corr',round(np.corrcoef(aa,bb)[0,1],3),'rmsdelta',round(db(np.sqrt(np.mean(bb*bb)))-db(np.sqrt(np.mean(aa*aa))),2))
