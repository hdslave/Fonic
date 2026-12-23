import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Effect Patches/AC FX Raw.mtdrum'))
base.update({'mix':1,'noiseFiltMode':0,'noiseFiltFreq':19000,'noiseQ':.1,'noiseStereo':0,'distort':0,'level':0,'velNoise':0,'eqGain':0,'pan':0,'noiseAttack':0,'noiseDecay':500})
def rend(p,orig,d=.2):
 if orig:
  with MicrotonicVST2() as o:o.set_patch(p);z=o.render(seconds=d);return np.mean(z,0)[63:]
 z=render_fonic(p,d,127);z=np.asarray(z,dtype=np.float32);z=np.stack([z,z]) if z.ndim==1 else z;return np.mean(z,0)
def envratio(atk,orig):
 p=copy.deepcopy(base);p['noiseEnvShape']=2;p['noiseAttack']=atk;p['noiseDecay']=10000
 r=copy.deepcopy(base);r['noiseEnvShape']=0;r['noiseAttack']=0;r['noiseDecay']=10000
 y=rend(p,orig);x=rend(r,orig)
 n=min(len(x),len(y),int(150*44.1))
 # rms ratio in 1ms windows
 out=[]
 for i in range(int(n/44.1)):
  a=int(i*44.1);b=int((i+1)*44.1)
  out.append(10*np.log10((np.mean(y[a:b]**2)+1e-14)/(np.mean(x[a:b]**2)+1e-14)))
 return np.array(out)
for atk in [0,10,20,30,44,50,75,100,200]:
 print('\natk',atk)
 for typ,orig in [('o',1),('c',0)]:
  e=envratio(atk,orig);e=e-np.max(e)
  # local maxima, allowing first peak, print envelope every5ms
  peaks=[]
  for i in range(1,min(len(e)-1,120)):
   if e[i]>=e[i-1] and e[i]>=e[i+1] and e[i]>-20 and (not peaks or i-peaks[-1]>3):peaks.append(i)
  print(typ,'env5',' '.join(f'{e[i]:+.0f}' for i in range(0,min(120,len(e)),5)),'peaks',peaks[:15])
