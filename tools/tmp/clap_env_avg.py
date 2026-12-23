import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Effect Patches/AC FX Raw.mtdrum'))
base.update({'mix':1,'noiseFiltMode':0,'noiseFiltFreq':19000,'noiseQ':.1,'noiseStereo':0,'distort':0,'level':0,'velNoise':0,'eqGain':0,'pan':0,'noiseEnvShape':2})
def one(p,w,orig):
 if orig:
  with MicrotonicVST2() as o:o.set_patch(p);a=o.render(seconds=.35,warmup=w)
  return np.mean(a,0)[62:]
 x=render_fonic(p,.35,127,warmup=w);x=np.asarray(x,dtype=np.float32);x=np.stack([x,x]) if x.ndim==1 else x
 return np.mean(x,0)
def prof(x):
 return np.array([np.mean(x[int(ms*44.1):int((ms+2)*44.1)]**2) for ms in range(0,200,2)])
for atk in [20,44,50,100]:
 p=copy.deepcopy(base);p['noiseAttack']=atk;p['noiseDecay']=100
 ps=[]
 for orig in [1,0]:
  arr=[]
  for w in [.03,.04,.05,.06,.07,.09,.11,.13,.15,.17]:
   arr.append(prof(one(p,w,orig)))
  ps.append(np.mean(arr,0))
 pa,pb=[20*np.log10(np.sqrt(x)+1e-8) for x in ps]
 print('\natk',atk)
 print('orig',' '.join(f'{pa[i]:+.0f}' for i in range(0,60,5)))
 print('clon',' '.join(f'{pb[i]:+.0f}' for i in range(0,60,5)))
 print('diff',' '.join(f'{pb[i]-pa[i]:+.0f}' for i in range(0,60,5)))
