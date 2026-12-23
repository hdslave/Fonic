import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Snare Drum Patches\AC SD Driver1.mtdrum'))
base.update({'mix':1,'noiseFiltMode':2,'noiseFiltFreq':20,'noiseQ':.1,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':1000,'noiseStereo':0,'distort':0,'eqFreq':1002.3744,'level':0,'velNoise':0,'pan':0})
def rend(p,orig,dur=.4):
 if orig:
  with MicrotonicVST2() as o:o.set_patch(p);z=o.render(seconds=dur);return np.mean(z,0)[64:]
 z=render_fonic(p,dur,127);z=np.asarray(z,dtype=np.float32);z=np.stack([z,z]) if z.ndim==1 else z;return np.mean(z,0)
def identify(orig,gain,N=28,ns=8000):
 p0=copy.deepcopy(base);p0['eqGain']=0
 p1=copy.deepcopy(base);p1['eqGain']=gain
 x=rend(p0,orig)[:ns+N];y=rend(p1,orig)[:ns+N]
 # least squares FIR convolution, zero initial state
 X=np.column_stack([x[i:i+ns] for i in range(N)]) # wrong orientation? columns lag i rows time shifted
 # rows y time n uses x[n-k], construct correctly
 X=np.zeros((ns,N))
 for n in range(ns):
  for k in range(min(N,n+1)):X[n,k]=x[n-k]
 h=np.linalg.lstsq(X,y[:ns],rcond=None)[0]
 return h,x,y
for gain in [-27.8772,30.3789]:
 print('\ngain',gain)
 for typ in ['orig','clone']:
  h,x,y=identify(typ=='orig',gain)
  print(typ,'h first20',np.round(h[:20],4),'hsum',np.sum(h),'tail',np.sum(np.abs(h[20:])))
