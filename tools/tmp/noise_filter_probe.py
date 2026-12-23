import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params,db
import numpy as np
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\AC BD Back.mtdrum'))
def patch(mode,freq,q):
 p=copy.deepcopy(base)
 p.update({'mix':1.0,'noiseFiltMode':float(mode),'noiseFiltFreq':float(freq),'noiseQ':float(q),'noiseDecay':5000.0,'eqGain':0.0,'level':0.0,'velNoise':0.0,'pan':0.0,'noiseStereo':0.0})
 return p
def render_orig(p):
 with MicrotonicVST2() as o:
  o.set_patch(p);return np.mean(o.render(seconds=2),axis=0)
def render_clone(p):return np.mean(np.asarray(render_fonic(p,2,127),dtype=np.float32),axis=0)
def bands(x,sr=44100):
 x=x[1024:];n=min(len(x),2**17);x=x[:n]*np.hanning(n)
 X=np.abs(np.fft.rfft(x))**2;f=np.fft.rfftfreq(n,1/sr)
 out=[]
 for c in [30,60,125,250,500,1000,2000,4000,8000,16000]:
  m=(f>=c/1.12)&(f<=c*1.12);out.append((c,10*np.log10(np.sum(X[m])+1e-30)))
 return out
for mode,mname in [(0,'LP'),(1,'BP'),(2,'HP')]:
 for freq,q in [(447,.707),(447,5),(2000,.707),(2000,5)]:
  p=patch(mode,freq,q)
  ro=bands(render_orig(p));rc=bands(render_clone(p))
  print('\n',mname,freq,q,'freq orig clone delta')
  for (f,a),(ff,b) in zip(ro,rc):print(f,round(a,1),round(b,1),round(b-a,1))
