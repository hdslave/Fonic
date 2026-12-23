import sys
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category/Bass Drum Patches/AC BD Back.mtdrum'))
plugin=load_plugin(str(FONIC_VST3))
def mono(z):
 z=np.asarray(z);z=np.stack([z,z]) if z.ndim==1 else z
 return np.mean(z,0)
def bp(x,sr,lo,hi):
 n=len(x);X=np.fft.rfft(x);fr=np.fft.rfftfreq(n,1/sr);m=(fr>=lo)&(fr<hi)
 return 10*np.log10(np.sum(abs(X[m])**2)/(n*n)+1e-18)
print('sr lowD rmsD peakD')
for sr in [44100,48000,96000]:
 with MicrotonicVST2(sample_rate=float(sr)) as orig:
  orig.set_patch(base);xo=mono(orig.render(seconds=1.2,warmup=.1))[63:]
 xc=mono(render_fonic(base,1.2,127,sample_rate=float(sr),warmup=.1,plugin=plugin));n=min(len(xo),len(xc));xo=xo[:n];xc=xc[:n]
 ld=bp(xc,sr,20,80)-bp(xo,sr,20,80);rd=20*np.log10(np.sqrt(np.mean(xc**2))/np.sqrt(np.mean(xo**2)));pd=20*np.log10(np.max(abs(xc))/np.max(abs(xo)))
 print(sr,round(ld,2),round(rd,2),round(pd,2))
