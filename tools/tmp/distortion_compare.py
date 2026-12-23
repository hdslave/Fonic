# Compare original vs clone instantaneous distortion transfer at patch-relevant amounts.
import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Bass Drum Patches/AC BD Raw.mtdrum'))
base.update({'oscWave':0,'oscFreq':100,'oscAttack':0,'oscDecay':10000,'pitchModAmt':0,'pitchModShape':0,
 'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':10,'mix':0,'eqGain':0,'level':0,'pan':0,'velOsc':2,'velNoise':0,'velMod':0})
plugin=load_plugin(str(FONIC_VST3))
def render(p,vel,orig):
 if orig:
  with MicrotonicVST2() as o:o.set_patch(p);z=o.render(note=36,velocity=vel,seconds=.12,warmup=.1)
  return np.mean(z,0)[63:]
 z=render_fonic(p,.12,vel,warmup=.1,plugin=plugin);z=np.asarray(z,dtype=np.float32);z=np.stack([z,z]) if z.ndim==1 else z
 return np.mean(z,0)
def curve(amt,orig):
 xs=[];ys=[]
 for vel in [32,48,64,80,96,112,127]:
  p=copy.deepcopy(base);p['distort']=0;x0=render(p,vel,orig)
  p=copy.deepcopy(base);p['distort']=amt;y=render(p,vel,orig)
  n=min(len(x0),len(y),4800);xs.append(x0[:n]);ys.append(y[:n])
 x=np.concatenate(xs);y=np.concatenate(ys)
 bins=np.linspace(-.32,.32,33);inds=np.digitize(x,bins)-1;out={}
 for i in range(1,len(bins)-1):
  m=inds==i
  if np.sum(m)>20:out[round((bins[i]+bins[i+1])/2,3)]=float(np.median(y[m]))
 return out
for amt in [.2,.464954,.8]:
 cs=[curve(amt,o) for o in [1,0]]
 print('\namt',amt)
 print('x orig clone diff')
 for x in sorted(cs[0]):
  if x in cs[1]:print(f'{x:+.3f} {cs[0][x]:+.4f} {cs[1][x]:+.4f} {cs[1][x]-cs[0][x]:+.4f}')
