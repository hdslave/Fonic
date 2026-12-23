import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
sr=44100
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Effect Patches/AC FX Raw.mtdrum'))
base.update({'oscWave':0,'oscFreq':500,'oscAttack':0,'oscDecay':10000,'pitchModAmt':0,'noiseFiltMode':0,'noiseFiltFreq':12000,'noiseQ':.1,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':10000,'noiseStereo':0,'eqGain':0,'distort':0,'level':0,'pan':0,'velOsc':0,'velNoise':0})
plugin=load_plugin(str(FONIC_VST3))
def measure(z):
 z=np.asarray(z,dtype=np.float32)
 if z.ndim>1:x=np.mean(z,axis=0)
 else:x=z
 x=x[44100:int(44100*1.5)].astype(np.float64)
 # least squares osc fundamental at 500 Hz
 t=np.arange(len(x))/sr;c=np.exp(-2j*np.pi*500*t);oscamp=2*abs(np.dot(x,c))/len(x)
 # noise spectral power above 2k after removing mean
 X=np.fft.rfft(x*np.hanning(len(x)));fr=np.fft.rfftfreq(len(x),1/sr)
 mask=(fr>2000)&(fr<15000)
 noise=np.sum(np.abs(X[mask])**2)
 return oscamp,noise
print('mix origOsc cloneOsc ratio origNoise cloneNoise powerRatioDb')
with MicrotonicVST2() as orig:
 for mix in [0,.05,.1,.1867,.25,.3031,.4,.5,.7,1.0]:
  p=copy.deepcopy(base);p['mix']=mix
  orig.set_patch(p);zo=orig.render(seconds=2,warmup=.1)
  zc=render_fonic(p,2,127,warmup=.1,plugin=plugin)
  ao,no=measure(np.mean(np.asarray(zo),axis=0)[63:]);ac,nc=measure(zc)
  print(mix,f'{ao:.5g}',f'{ac:.5g}',round(ac/max(ao,1e-12),3),f'{no:.5g}',f'{nc:.5g}',round(10*np.log10(max(nc,1e-30)/max(no,1e-30)),2))
