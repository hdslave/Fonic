import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Bass Drum Patches/AC BD Back.mtdrum'))
base.update({'mix':0.0,'oscFreq':200.0,'pitchModAmt':0.0,'oscAttack':0.0,'oscDecay':5000.0,'noiseDecay':10.0,'eqGain':0.0,'level':0.0,'distort':0.0,'velOsc':0.0,'pan':0.0})
def ro(w):
 p=copy.deepcopy(base);p['oscWave']=w
 with MicrotonicVST2() as o:
  o.set_patch(p);return np.mean(o.render(seconds=.5),axis=0)
def rc(w):
 p=copy.deepcopy(base);p['oscWave']=w
 return np.mean(np.asarray(render_fonic(p,.5,127),dtype=np.float32),axis=0)
for w,n in [(0,'sine'),(1,'tri'),(2,'saw')]:
 print('\n',n)
 for lab,fn in [('orig',ro),('clone',rc)]:
  x=fn(w);seg=x[10000:15000];rms=20*np.log10(np.sqrt(np.mean(seg*seg)));peak=np.max(np.abs(seg));
  # harmonics over 10 cycles at 200Hz =2205 samples, use 5 cycles? fft resolution20hz with 2205
  nn=2205;y=seg[:nn]*np.hanning(nn);F=np.fft.rfft(y);fr=np.fft.rfftfreq(nn,1/44100);ii=[np.argmin(abs(fr-200*k)) for k in range(1,16)];a=np.abs(F[ii]);a=a/a[0]
  print(lab,'rms',round(rms,2),'peak',round(peak,4),'crest',round(peak/(10**(rms/20)),3),'harm',np.round(20*np.log10(np.maximum(a,1e-8)),1))
