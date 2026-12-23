import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
sr=44100
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Effect Patches/AC FX Raw.mtdrum'))
base.update({'oscWave':0,'oscFreq':4000,'oscAttack':0,'oscDecay':2000,'pitchModAmt':0,'noiseFiltMode':1,'noiseFiltFreq':8000,'noiseQ':100,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':2000,'noiseStereo':0,'mix':.5,'eqGain':0,'level':0,'pan':0,'velOsc':0,'velNoise':0})
plugin=load_plugin(str(FONIC_VST3))
def spectrum(x):
 x=x[int(.1*sr):int(.6*sr)].astype(float);X=np.abs(np.fft.rfft(x*np.hanning(len(x))));f=np.fft.rfftfreq(len(x),1/sr)
 out=[]
 for fr in [1000,2000,3000,4000,5000,6000,7000,8000,9000,10000,11000,12000,14000,16000,20000]:
  m=(f>fr-100)&(f<fr+100);i=np.argmax(X[m]);ii=np.flatnonzero(m)[i];out.append((fr,round(20*np.log10(X[ii]/np.max(X)+1e-12),1)))
 return out
with MicrotonicVST2() as orig:
 for amt in [0,.2,.5,1.0]:
  p=copy.deepcopy(base);p['distort']=amt
  orig.set_patch(p);zo=orig.render(seconds=.8,warmup=.1)
  zc=render_fonic(p,.8,127,warmup=.1,plugin=plugin)
  print('amt',amt,'O',spectrum(np.mean(np.asarray(zo),axis=0)[63:]))
  print('amt',amt,'C',spectrum(np.mean(np.asarray(zc),axis=0)))
