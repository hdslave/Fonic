import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
sr=44100
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Effect Patches/AC FX Raw.mtdrum'))
base.update({'mix':1,'noiseStereo':0,'distort':0,'level':0,'velNoise':0,'eqGain':0,'pan':0,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':10000,'oscDecay':10,'pitchModAmt':0,'noiseFiltMode':1})
plugin=load_plugin(str(FONIC_VST3))
def mono(z):
 z=np.asarray(z);z=np.stack([z,z]) if z.ndim==1 else z
 return np.mean(z,0)
print('freq q d01 d13 d35 orig13 clone13')
for fr in [65.406394,100,300,500,1000,3000]:
 for q in [1,3,10,30,100,300,1000,3000]:
  p=copy.deepcopy(base);p.update({'noiseFiltFreq':fr,'noiseQ':q})
  with MicrotonicVST2() as o:o.set_patch(p);xo=mono(o.render(seconds=6,warmup=.1))[63:]
  xc=mono(render_fonic(p,6,127,warmup=.1,plugin=plugin));n=min(len(xo),len(xc));xo=xo[:n];xc=xc[:n]
  def r(x,a,b):return 20*np.log10(np.sqrt(np.mean(x[int(a*sr):int(b*sr)]**2))+1e-12)
  vals=[]
  for a,b in [(0,1),(1,3),(3,5)]:vals.append(r(xc,a,b)-r(xo,a,b))
  print(fr,q,*[round(x,2) for x in vals],round(r(xo,1,3),2),round(r(xc,1,3),2))
