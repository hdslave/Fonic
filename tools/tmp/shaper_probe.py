import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\AC BD Back.mtdrum'))
base.update({'oscWave':0,'oscFreq':100,'oscAttack':0,'oscDecay':10000,'pitchModAmt':0,'mix':0,'noiseDecay':10,'noiseAttack':0,'noiseStereo':0,'distort':0,'eqGain':0,'level':0,'velOsc':0,'velNoise':0,'velMod':0,'pan':0})
def rend(p,dur=.2):
 with MicrotonicVST2() as o:o.set_patch(p);a=o.render(seconds=dur);ao=np.mean(a,0)[64:]
 b=render_fonic(p,dur,127);b=np.asarray(b,dtype=np.float32);b=np.stack([b,b]) if b.ndim==1 else b;bo=np.mean(b,0)
 n=min(len(ao),len(bo));return ao[:n],bo[:n]
x0o,x0c=rend(base)
# find small integer phase correction by xcorr first cycle (should zero)
def shiftcorr(a,b):
 best=(0,0)
 for sh in range(-5,6):
  if sh>=0:aa=a[sh:sh+800];bb=b[:800]
  else:aa=a[:800];bb=b[-sh:-sh+800]
  c=np.corrcoef(aa,bb)[0,1]
  if c>best[0]:best=(c,sh)
 return best
print('undistorted corr/shift',shiftcorr(x0o,x0c),'rms',np.sqrt(np.mean(x0o**2)),np.sqrt(np.mean(x0c**2)))
for amt in [.1,.25,.5,.75,1.0]:
 p=copy.deepcopy(base);p['distort']=amt
 yo,yc=rend(p)
 # compare distorted outputs directly normalized by rms over first .15 sec
 n=int(.15*44100);yo=yo[:n];yc=yc[:n]
 scale=np.sum(yo*yc)/np.sum(yc*yc);err=yc*scale-yo
 print('amt',amt,'rms o/c',np.sqrt(np.mean(yo**2)),np.sqrt(np.mean(yc**2)),'scale c->o',scale,'relerr',np.sqrt(np.mean(err**2))/np.sqrt(np.mean(yo**2)))
 # harmonic magnitudes at 100Hz multiples in first 4096 samples
 seg=slice(0,4096);w=np.hanning(4096)
 for tag,y in [('o',yo),('c',yc)]:
  Y=np.fft.rfft(y[seg]*w);fr=np.fft.rfftfreq(4096,1/44100)
  hs=[]
  for h in range(1,8):hs.append(20*np.log10(abs(Y[np.argmin(abs(fr-100*h))])+1e-12))
  print(tag,'harmdb',np.round(hs,1))
