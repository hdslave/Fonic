import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Effect Patches/AC FX Raw.mtdrum'))
base.update({'mix':1,'noiseFiltMode':0,'noiseFiltFreq':19000,'noiseQ':.1,'noiseStereo':0,'distort':0,'level':0,'velNoise':0,'eqGain':0,'pan':0,'noiseEnvShape':2,'noiseDecay':500})
def one(p,w,orig):
 if orig:
  with MicrotonicVST2() as o:o.set_patch(p);z=o.render(seconds=.16,warmup=w)
  return np.mean(z,0)[62:]
 x=render_fonic(p,.16,127,warmup=w);x=np.asarray(x,dtype=np.float32);x=np.stack([x,x]) if x.ndim==1 else x;return np.mean(x,0)
for atk in [20,30,44,50,75,100]:
 p=copy.deepcopy(base);p['noiseAttack']=atk
 print('\natk',atk)
 for tag,orig in [('o',1),('c',0)]:
  arr=[]
  for w in [.03,.05,.07]:
   x=one(p,w,orig);arr.append([np.mean(x[int(ms*44.1):int((ms+1)*44.1)]**2) for ms in range(130)])
  pp=20*np.log10(np.sqrt(np.mean(arr,0))+1e-8)
  # broad peaks above neighbors in 3ms window
  peaks=[]
  for i in range(2,min(120,len(pp)-2)):
   if pp[i]==max(pp[max(0,i-2):i+3]) and pp[i]>-35 and (not peaks or i-peaks[-1]>4):peaks.append(i)
  print(tag,'profile',' '.join(f'{pp[i]:+.0f}' for i in range(0,80,5)),'peaks',peaks[:10])
