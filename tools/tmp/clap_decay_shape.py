import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,parse_patch,map_params
import numpy as np
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Effect Patches/AC FX Raw.mtdrum'))
base.update({'mix':1,'noiseFiltMode':0,'noiseFiltFreq':19000,'noiseQ':.1,'noiseStereo':0,'distort':0,'level':0,'velNoise':0,'eqGain':0,'pan':0,'noiseAttack':100,'noiseDecay':10000})
def rend(p,d=.15):
 with MicrotonicVST2() as o:o.set_patch(p);z=o.render(seconds=d);return np.mean(z,0)[63:]
refp=copy.deepcopy(base);refp['noiseEnvShape']=0;refp['noiseAttack']=0;ref=rend(refp)
p=copy.deepcopy(base);p['noiseEnvShape']=2;y=rend(p)
# use .5ms rms bins, output first two bursts
vals=[]
for i in range(120):
 a=int(i*22.05);b=int((i+1)*22.05);vals.append(10*np.log10((np.mean(y[a:b]**2)+1e-14)/(np.mean(ref[a:b]**2)+1e-14)))
print('half-ms db first60ms')
for ms in range(0,60):
 print(f'{ms}:{vals[ms*2]:+.1f}/{vals[ms*2+1]:+.1f}',end=' ')
 if ms%5==4:print()
