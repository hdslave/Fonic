import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Snare Drum Patches\AC SD Back.mtdrum'))
base.update({'oscWave':0,'oscFreq':126.1915,'oscAttack':0,'oscDecay':10000,'pitchModAmt':0,'mix':0,'noiseDecay':10,'noiseAttack':0,'noiseStereo':0,'distort':0,'eqFreq':126.1915,'level':0,'velOsc':0,'velNoise':0,'velMod':0,'pan':0})
def rend(p,orig,dur=.45):
 if orig:
  with MicrotonicVST2() as o:o.set_patch(p);z=o.render(seconds=dur);return np.mean(z,0)[64:]
 z=render_fonic(p,dur,127);z=np.asarray(z,dtype=np.float32);z=np.stack([z,z]) if z.ndim==1 else z;return np.mean(z,0)
def resp(orig,fr,gain):
 p0=copy.deepcopy(base);p0['oscFreq']=fr;p0['eqGain']=0
 p1=copy.deepcopy(base);p1['oscFreq']=fr;p1['eqGain']=gain
 # skip first 30ms transient, use fixed common length
 x0=rend(p0,orig);x1=rend(p1,orig);sl=slice(int(.1*44100),int(.35*44100))
 return 20*np.log10(np.sqrt(np.mean(x1[sl]**2))/np.sqrt(np.mean(x0[sl]**2)))
frs=[20,40,63,80,100,126.1915,160,200,250,315,400,630,1000]
for gain in [30,-28]:
 print('\ngain',gain)
 for fr in frs:
  ro=resp(True,fr,gain);rc=resp(False,fr,gain)
  print(fr,round(ro,2),round(rc,2),'diff',round(ro-rc,2))
