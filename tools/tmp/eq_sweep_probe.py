import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params,FONIC_VST3
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\AC BD Raw.mtdrum'))
base.update({'oscWave':0,'oscAttack':0,'oscDecay':10000,'pitchModAmt':0,'mix':0,'distort':0,'level':0,'pan':0,'velOsc':0,'velNoise':0,'velMod':0,'noiseDecay':10,'eqFreq':126.19148102,'eqGain':30.37890434})
def rend(p,orig,plugin):
 if orig:
  with MicrotonicVST2() as o:o.set_patch(p);z=o.render(note=36,seconds=.5,warmup=.05)
  return np.mean(z,0)
 x=render_fonic(p,.5,127,warmup=.05,plugin=plugin);x=np.asarray(x,dtype=np.float32);x=np.stack([x,x]) if x.ndim==1 else x
 return np.mean(x,0)
def amp(x,fr):
 x=x[int(.15*44100):int(.45*44100)]
 n=len(x);t=np.arange(n)/44100
 c=np.exp(-2j*np.pi*fr*t)
 return np.sqrt(2*np.mean(x*x))
plugin=load_plugin(str(FONIC_VST3))
print('freq origresp cloneresp diff')
for fr in [20,30,40,60,80,100,126,160,200,250,315,400,500,630,800,1000,1600,3000,6000]:
 vals=[]
 for orig in [1,0]:
  aa=[]
  for gain in [0,30.37890434]:
   p=copy.deepcopy(base);p['oscFreq']=fr;p['eqGain']=gain
   x=rend(p,orig,plugin);aa.append(amp(x,fr))
  vals.append(20*np.log10(aa[1]/max(aa[0],1e-12)))
 print(fr,round(vals[0],2),round(vals[1],2),round(vals[0]-vals[1],2))
