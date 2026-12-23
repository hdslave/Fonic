import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from scipy.signal import welch
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params,FONIC_VST3
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Effect Patches/AC FX Raw.mtdrum'))
base.update({'mix':1,'noiseStereo':0,'distort':0,'level':0,'velNoise':0,'eqGain':0,'pan':0,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':10000,'oscDecay':10,'pitchModAmt':0})
def render(p,orig,plugin,secs=4):
 if orig:
  with MicrotonicVST2() as o:o.set_patch(p);z=o.render(seconds=secs,warmup=.2)
  return np.mean(z,0)
 x=render_fonic(p,secs,127,warmup=.2,plugin=plugin);x=np.asarray(x,dtype=np.float32);x=np.stack([x,x]) if x.ndim==1 else x
 return np.mean(x,0)
def bw(x,fr):
 x=x[int(1*44100):]
 f,p=welch(x,44100,nperseg=32768,noverlap=16384)
 i=np.argmax(p);pf=f[i];pk=p[i]
 # closest around peak where power half
 lo=i;hi=i
 while lo>0 and p[lo]>pk/2:lo-=1
 while hi<len(p)-1 and p[hi]>pk/2:hi+=1
 # linear interpolate
 def interp(j,target,up):
  if up and j+1<len(p) and p[j+1]!=p[j]:return f[j]+(target-p[j])*(f[j+1]-f[j])/(p[j+1]-p[j])
  if not up and j>0 and p[j]!=p[j-1]:return f[j]+(target-p[j])*(f[j]-f[j-1])/(p[j]-p[j-1])
  return f[j]
 flo=interp(lo,pk/2,1);fhi=interp(hi,pk/2,0)
 return pf,fhi-flo,pk
plugin=load_plugin(str(FONIC_VST3))
print('mode fr q | orig pf bw qeff | clone pf bw qeff | bwratio')
for mode in [1,0,2]:
 for fr,q in [(1000,20),(1000,200),(1000,2000),(3000,20),(3000,200),(3000,2000),(10000,2000)]:
  p=copy.deepcopy(base);p.update({'noiseFiltMode':mode,'noiseFiltFreq':fr,'noiseQ':q})
  vals=[]
  for orig in [1,0]:
   x=render(p,orig,plugin);pf,width,pk=bw(x,fr);vals.append((pf,width,fr/max(width,1e-9)))
  (of,ob,oq),(cf,cb,cq)=vals
  print(mode,fr,q,round(of,2),round(ob,2),round(oq,1),round(cf,2),round(cb,2),round(cq,1),round(ob/cb,3))
