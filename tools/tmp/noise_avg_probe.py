import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
from scipy.signal import welch
base0=map_params(parse_patch(r'C:\Program Files/Sonic Charge\Microtonic Drum Patches/By Category/Bass Drum Patches/AC BD Back.mtdrum'))
def patch(mode=0,freq=19000,q=.1):
 p=copy.deepcopy(base0)
 p.update({'mix':1.0,'noiseFiltMode':float(mode),'noiseFiltFreq':float(freq),'noiseQ':float(q),'noiseDecay':8000.0,'eqGain':0.0,'level':0.0,'velNoise':0.0,'pan':0.0,'noiseStereo':0.0})
 return p
def spec_orig(p,w):
 with MicrotonicVST2() as o:
  o.set_patch(p);x=np.mean(o.render(seconds=3,warmup=w),axis=0)
 f,P=welch(x[2048:],44100,nperseg=16384,noverlap=8192);return f,P
def spec_clone(p,w):
 x=np.mean(np.asarray(render_fonic(p,3,127,warmup=w),dtype=np.float32),axis=0)
 f,P=welch(x[2048:],44100,nperseg=16384,noverlap=8192);return f,P
def avg(specfn,p):
 warmups=[.03,.11,.23,.41,.67]
 f,P=specfn(p,warmups[0]);ps=[P]
 for w in warmups[1:]:ps.append(specfn(p,w)[1])
 return f,np.mean(ps,axis=0)
for mode,f0,q,name in [(0,19000,.1,'wide'),(0,447,.707,'LP447'),(1,447,.707,'BP447')]:
 p=patch(mode,f0,q)
 f,po=avg(spec_orig,p);fc,pc=avg(spec_clone,p)
 print('\n',name)
 rows=[]
 for c in np.exp(np.linspace(np.log(30),np.log(16000),35)):
  m=(f>c/1.06)&(f<c*1.06)
  rows.append((c,10*np.log10(np.sum(po[m])/np.sum(pc[m]))))
 print(' '.join(f'{int(c)}:{v:+.1f}' for c,v in rows))
