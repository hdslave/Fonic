import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,parse_patch,map_params
import numpy as np
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Bass Drum Patches/AC BD Back.mtdrum'))
base.update({'mix':1,'noiseFiltMode':2,'noiseFiltFreq':20,'noiseQ':.1,'noiseDecay':1000,'noiseAttack':0,'distort':0,'eqGain':0,'level':0,'velNoise':0,'pan':0,'noiseStereo':0})
with MicrotonicVST2() as o:o.set_patch(base);a=o.render(seconds=.2)
x=np.mean(a,0)[62:2062];x=(x-np.mean(x))/np.std(x)
def ansi(seed,n):
 out=np.empty(n);s=seed
 for i in range(n):s=(s*1103515245+12345)&0xffffffff;out[i]=((s&0x7fffffff)/2147483647)*2-1
 return out
def nr(seed,n):
 out=np.empty(n);s=seed
 for i in range(n):s=(s*1664525+1013904223)&0xffffffff;out[i]=(s>>9)/4194304-1
 return out
for name,fn,seeds in [('ansi',ansi,[123456789,1,22222]),('nr',nr,[0x12345678,22222,123456789,1])]:
 for seed in seeds:
  y=fn(seed,8000);best=(0,0)
  for lag in range(0,5000):
   z=y[lag:lag+2000];z=(z-np.mean(z))/np.std(z);c=np.mean(x*z)
   if abs(c)>abs(best[0]):best=(c,lag)
  print(name,seed,'bestcorr',best)
print('orig first20 normalized raw',x[:20])
