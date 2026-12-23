import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params,analyze
import numpy as np
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Bass Drum Patches/AC BD Back.mtdrum'))
base.update({'mix':0.0,'oscWave':0,'oscFreq':100.0,'modAmt':0.0,'oscAttack':0.0,'oscDecay':5000.0,'noiseDecay':10.0,'eqGain':0.0,'level':0.0,'velOsc':0.0,'velNoise':0.0,'pan':0.0})
def ro(d):
 p=copy.deepcopy(base);p['distort']=d
 with MicrotonicVST2() as o:
  o.set_patch(p);return np.mean(o.render(seconds=.5),axis=0)
def rc(d):
 p=copy.deepcopy(base);p['distort']=d
 return np.mean(np.asarray(render_fonic(p,.5,127),dtype=np.float32),axis=0)
for d in [0,.1,.18,.25,.5,1]:
 print('\ndist',d)
 for lab,fn in [('orig',ro),('clone',rc)]:
  x=fn(d);seg=x[10000:15000]
  print(lab,'rms',20*np.log10(np.sqrt(np.mean(seg*seg))),'minmax',seg.min(),seg.max(),'peak',np.max(np.abs(seg)),'crest',np.max(np.abs(seg))/np.sqrt(np.mean(seg*seg)))
  # dominant harmonic levels relative fundamental from fft of exact-ish 10 cycles (4410 samples)
  n=4410;y=seg[:n]*np.hanning(n);F=np.fft.rfft(y);fr=np.fft.rfftfreq(n,1/44100)
  inds=[np.argmin(abs(fr-100*k)) for k in range(1,16)]
  amp=np.abs(F[inds]);amp=amp/amp[0]
  print('harm',np.round(20*np.log10(np.maximum(amp,1e-9)),1))
