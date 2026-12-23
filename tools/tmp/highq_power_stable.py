# averaged stationary high-Q BP noise power, reusing plugin instances and varying warmup/noise state
import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Effect Patches/AC FX Raw.mtdrum'))
base.update({'mix':1,'noiseStereo':0,'distort':0,'level':0,'velNoise':0,'eqGain':0,'pan':0,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':10000,'oscDecay':10,'pitchModAmt':0,'noiseFiltMode':1})
plugin=load_plugin(str(FONIC_VST3))
print('fr q origPower clonePower ratioDb powers averaged over noise states')
with MicrotonicVST2() as orig:
 for fr in [1000,3000,10000]:
  for q in [20,100,300,1000,3000]:
   vals=[]
   for isorig in [1,0]:
    powers=[]
    for warm in ([.15,.45,.8] if isorig else [.15,.45]):
     p=copy.deepcopy(base);p.update({'noiseFiltFreq':fr,'noiseQ':q})
     if isorig:
      orig.set_patch(p);z=orig.render(seconds=4,warmup=warm)
     else:z=render_fonic(p,4,127,warmup=warm,plugin=plugin)
     z=np.asarray(z,dtype=np.float32);z=np.stack([z,z]) if z.ndim==1 else z
     x=np.mean(z,0)[44100:]
     powers.append(np.mean(x*x))
    vals.append(float(np.mean(powers)))
   print(fr,q,f'{vals[0]:.6f}',f'{vals[1]:.6f}',round(10*np.log10(vals[0]/vals[1]),2))
