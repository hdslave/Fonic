# Average noise-envelope power for original Mod mode over several independent noise states.
import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from ab_compare import MicrotonicVST2,parse_patch,map_params
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Effect Patches/AC FX Raw.mtdrum'))
base.update({'mix':1,'noiseStereo':0,'distort':0,'level':0,'velNoise':0,'eqGain':0,'pan':0,'noiseEnvShape':2,'noiseFiltMode':0,'noiseFiltFreq':20000,'noiseQ':.1,'oscDecay':10,'pitchModAmt':0})
def one(p,warm):
 with MicrotonicVST2() as o:o.set_patch(p);z=o.render(seconds=.7,warmup=warm)
 return np.mean(z,0)
for atk,dec in [(0,300),(50,300),(100,1000),(200,1000),(100,100)]:
 p=copy.deepcopy(base);p.update({'noiseAttack':atk,'noiseDecay':dec})
 powers=[]
 for warm in [.11,.23,.37,.53,.71]:powers.append(one(p,warm)**2)
 pw=np.mean(powers,0)
 # 2ms nonoverlap rms power dB normalized to max, print every 5ms to 260ms
 w=88;vals=[]
 for start in range(0,int(300*44.1),w):
  x=pw[start:start+w];vals.append(10*np.log10(np.mean(x)+1e-12))
 mx=max(vals);print('\natk',atk,'dec',dec,'rel power dB per 2ms')
 print(' '.join(f'{i*2}:{round(v-mx,1)}' for i,v in enumerate(vals[:130]) if i%2==0))
