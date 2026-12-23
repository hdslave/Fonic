import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
sr=44100
plugin=load_plugin(str(FONIC_VST3))
def mono(z):
 z=np.asarray(z);z=np.stack([z,z]) if z.ndim==1 else z
 return np.mean(z,0)
def bp(x,lo,hi):
 n=len(x);X=np.fft.rfft(x);fr=np.fft.rfftfreq(n,1/sr);m=(fr>=lo)&(fr<hi)
 return 10*np.log10(np.sum(abs(X[m])**2)/(n*n)+1e-18)
def render(p,orig):
 if orig:
  with MicrotonicVST2() as o:o.set_patch(p);z=o.render(seconds=1.4,warmup=.1)
  return mono(z)[63:]
 return mono(render_fonic(p,1.4,127,warmup=.1,plugin=plugin))
print('patch variant d20-40 d40-80 d80-160 rmsD')
for patch in ['SC BD March','RD HKick1','SC BD Turbine']:
 base=map_params(parse_patch(rf'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\{patch}.mtdrum'))
 variants=[]
 variants.append(('full',copy.deepcopy(base)))
 p=copy.deepcopy(base);p['mix']=0;variants.append(('osc',p))
 p=copy.deepcopy(base);p['mix']=1;variants.append(('noise',p))
 p=copy.deepcopy(base);p['distort']=0;variants.append(('nodist',p))
 p=copy.deepcopy(base);p['eqGain']=0;variants.append(('eq0',p))
 for label,p in variants:
  xo=render(p,1);xc=render(p,0);n=min(len(xo),len(xc));xo=xo[:n];xc=xc[:n]
  ds=[bp(xc,a,b)-bp(xo,a,b) for a,b in [(20,40),(40,80),(80,160)]]
  rd=20*np.log10(np.sqrt(np.mean(xc**2))/np.sqrt(np.mean(xo**2)))
  print(patch,label,*[round(x,2) for x in ds],round(rd,2))
