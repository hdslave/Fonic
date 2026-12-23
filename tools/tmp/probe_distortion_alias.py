import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
sr=44100
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Effect Patches/AC FX Raw.mtdrum'))
base.update({'oscWave':0,'oscFreq':8000,'oscAttack':0,'oscDecay':2000,'pitchModAmt':0,'mix':0,'noiseStereo':0,'noiseDecay':10,'eqGain':0,'level':0,'pan':0,'velOsc':0,'velNoise':0})
plugin=load_plugin(str(FONIC_VST3))

def peaks(x,n=12):
 x=np.asarray(x);x=x[int(.05*sr):int(.5*sr)]
 win=np.hanning(len(x));X=np.abs(np.fft.rfft(x*win));f=np.fft.rfftfreq(len(x),1/sr)
 # local maxima above floor
 ix=[]
 for i in range(2,len(X)-2):
  if X[i]>X[i-1] and X[i]>=X[i+1]:ix.append(i)
 ix=sorted(ix,key=lambda i:X[i],reverse=True)[:n]
 return sorted([(round(f[i],1),round(20*np.log10(X[i]/np.max(X)),1)) for i in ix],key=lambda z:z[0])
print('freq amount orig peaks / clone peaks, dB relative strongest')
with MicrotonicVST2() as orig:
 for fr in [4000,8000,12000]:
  for amt in [0,.2,.5,1.0]:
   p=copy.deepcopy(base);p.update({'oscFreq':fr,'distort':amt})
   orig.set_patch(p);zo=orig.render(seconds=.7,warmup=.1)
   zc=render_fonic(p,.7,127,warmup=.1,plugin=plugin)
   a=peaks(np.mean(np.asarray(zo),axis=0)[63:]);b=peaks(np.mean(np.asarray(zc),axis=0))
   print(fr,amt,'O',a,'C',b)
