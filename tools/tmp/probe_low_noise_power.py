import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
sr=44100
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category/Bass Drum Patches/AC BD Back.mtdrum'))
base.update({'mix':1,'distort':0,'eqGain':0,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':10000,'oscDecay':10,'velNoise':0,'pan':0,'level':0,'noiseStereo':0,'noiseFiltMode':0})
plugin=load_plugin(str(FONIC_VST3))
def mono(z):
 z=np.asarray(z);z=np.stack([z,z]) if z.ndim==1 else z
 return np.mean(z,0)
def bp(x,lo,hi):
 x=x[int(.6*sr):int(1.6*sr)];n=len(x);X=np.fft.rfft(x);fr=np.fft.rfftfreq(n,1/sr);m=(fr>=lo)&(fr<hi)
 return 10*np.log10(np.sum(abs(X[m])**2)/(n*n)+1e-18)
print('freq q bandD rmsD n')
for f,q in [(60.3,3.09),(86.4,1.75),(100,1),(100,10),(500,3)]:
 ds=[];rs=[]
 for warm in [.1,.13,.17,.23,.29]:
  p=copy.deepcopy(base);p.update({'noiseFiltFreq':f,'noiseQ':q})
  with MicrotonicVST2() as orig:
   orig.set_patch(p);xo=mono(orig.render(seconds=1.8,warmup=warm))[63:]
  xc=mono(render_fonic(p,1.8,127,warmup=warm,plugin=plugin));n=min(len(xo),len(xc));xo=xo[:n];xc=xc[:n]
  # compare broadband low-pass output below 200 and total stationary rms
  ds.append(bp(xc,10,200)-bp(xo,10,200))
  a=xo[int(.6*sr):int(1.6*sr)];b=xc[int(.6*sr):int(1.6*sr)]
  rs.append(20*np.log10(np.sqrt(np.mean(b*b))/np.sqrt(np.mean(a*a))))
 print(f,q,round(float(np.mean(ds)),2),round(float(np.mean(rs)),2),len(ds),'spread',round(max(ds)-min(ds),2))
