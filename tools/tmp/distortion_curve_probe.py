import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from ab_compare import MicrotonicVST2,parse_patch,map_params
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Bass Drum Patches/AC BD Raw.mtdrum'))
base.update({'oscWave':0,'oscFreq':100,'oscAttack':0,'oscDecay':10000,'pitchModAmt':0,'pitchModShape':0,
 'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':10,'mix':0,'distort':0,'eqGain':0,'level':0,'pan':0,
 'velOsc':2,'velNoise':0,'velMod':0})
def render(p,vel):
 with MicrotonicVST2() as o:o.set_patch(p);z=o.render(note=36,velocity=vel,seconds=.12,warmup=.1)
 return np.mean(z,0)[63:]
for amt in [.2,.4,.6,.8,1.0]:
 xs=[];ys=[]
 for vel in [32,48,64,80,96,112,127]:
  p=copy.deepcopy(base);p['distort']=0;x0=render(p,vel)
  p=copy.deepcopy(base);p['distort']=amt;y=render(p,vel)
  n=min(len(x0),len(y),4800);xs.append(x0[:n]);ys.append(y[:n])
 x=np.concatenate(xs);y=np.concatenate(ys)
 print('\namt',amt,'ranges x',x.min(),x.max(),'y',y.min(),y.max(),'corr',np.corrcoef(x,y)[0,1])
 # bin median and central width
 bins=np.linspace(-.32,.32,33)
 inds=np.digitize(x,bins)-1
 print('xcenter medianY meanY q05 q95 count')
 for i in range(1,len(bins)-1):
  m=inds==i
  if np.sum(m)>20:
   print(f'{(bins[i]+bins[i+1])/2:+.4f} {np.median(y[m]):+.4f} {np.mean(y[m]):+.4f} {np.quantile(y[m],.05):+.4f} {np.quantile(y[m],.95):+.4f} {np.sum(m)}')
