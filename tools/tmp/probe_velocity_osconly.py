import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
sr=44100
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category/Bass Drum Patches/AC BD Back.mtdrum'))
base['mix']=0
base['eqGain']=0
plugin=load_plugin(str(FONIC_VST3))
def mono(z):
 z=np.asarray(z);z=np.stack([z,z]) if z.ndim==1 else z
 return np.mean(z,0)
def bp(x,lo,hi):
 n=len(x);X=np.fft.rfft(x);fr=np.fft.rfftfreq(n,1/sr);m=(fr>=lo)&(fr<hi)
 return 10*np.log10(np.sum(abs(X[m])**2)/(n*n)+1e-18)
print('osc-only velocity')
print('vel lowD rmsD lowO lowC rmsO rmsC')
with MicrotonicVST2() as orig:
 for vel in [30,50,70,90,110,127]:
  orig.set_patch(base);xo=mono(orig.render(seconds=1.2,velocity=vel,warmup=.1))[63:]
  xc=mono(render_fonic(base,1.2,vel,warmup=.1,plugin=plugin));n=min(len(xo),len(xc));xo=xo[:n];xc=xc[:n]
  loO,loC=bp(xo,20,80),bp(xc,20,80);ro=20*np.log10(np.sqrt(np.mean(xo**2)));rc=20*np.log10(np.sqrt(np.mean(xc**2)))
  print(vel,round(loC-loO,2),round(rc-ro,2),round(loO,1),round(loC,1),round(ro,1),round(rc,1))
