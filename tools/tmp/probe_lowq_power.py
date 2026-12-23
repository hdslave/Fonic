import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Effect Patches/AC FX Raw.mtdrum'))
base.update({'mix':1,'noiseStereo':0,'distort':0,'level':0,'velNoise':0,'eqGain':0,'pan':0,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':10000,'oscDecay':10,'pitchModAmt':0})
plugin=load_plugin(str(FONIC_VST3))
print('mode fr q origPower clonePower ratioDb')
with MicrotonicVST2() as orig:
 for mode in [0,1,2]:
  for fr in [1000,3000,10000,15000]:
   for q in [.1,.2,.5,.7071,2,20]:
    vals=[]
    for isorig in [1,0]:
     p=copy.deepcopy(base);p.update({'noiseFiltMode':mode,'noiseFiltFreq':fr,'noiseQ':q})
     powers=[]
     for warm in ([.13,.31,.52] if isorig else [.13]):
      if isorig:orig.set_patch(p);z=orig.render(seconds=3,warmup=warm)
      else:z=render_fonic(p,3,127,warmup=warm,plugin=plugin)
      z=np.asarray(z,dtype=np.float32)
      if z.ndim>1:z=np.mean(z,axis=0)
      powers.append(np.mean(z[44100:]**2))
     vals.append(float(np.mean(powers)))
    print(mode,fr,q,f'{vals[0]:.6f}',f'{vals[1]:.6f}',round(10*np.log10(vals[0]/max(vals[1],1e-30)),2))
