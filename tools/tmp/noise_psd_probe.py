import sys,copy,math
sys.path.insert(0,'tools')
import numpy as np
from scipy.signal import welch
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params,FONIC_VST3
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Effect Patches/AC FX Raw.mtdrum'))
base.update({'mix':1,'noiseStereo':0,'distort':0,'level':0,'velNoise':0,'eqGain':0,'pan':0,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':10000,
 'oscWave':0,'oscFreq':20,'oscDecay':10,'pitchModAmt':0,'velOsc':0,'velMod':0})
def render(p,orig,plugin):
 if orig:
  with MicrotonicVST2() as o:o.set_patch(p);z=o.render(seconds=.8,warmup=.2)
  return np.mean(z,0)
 x=render_fonic(p,.8,127,warmup=.2,plugin=plugin);x=np.asarray(x,dtype=np.float32);x=np.stack([x,x]) if x.ndim==1 else x
 return np.mean(x,0)
def meas(x):
 x=x[int(.25*44100):int(.75*44100)]
 f,ps=welch(x,44100,nperseg=4096,noverlap=2048)
 return np.sqrt(np.mean(x*x)),f,ps
plugin=load_plugin(str(FONIC_VST3))
print('mode freq q rmsdiff peakratio peakf_o peakf_c centerdiff lowdiff highdiff')
for mode in [0,1,2]:
 for q in [.707,3,20,200,2000]:
  for fr in [100,500,1000,3000,10000]:
   p=copy.deepcopy(base);p.update({'noiseFiltMode':mode,'noiseFiltFreq':fr,'noiseQ':q})
   ro,fo,po=meas(render(p,1,plugin));rc,fc,pc=meas(render(p,0,plugin))
   # power ratio around expected center +-10%
   mask=(fo>fr*.9)&(fo<fr*1.1)
   cr=10*np.log10(np.mean(po[mask])/max(np.mean(pc[mask]),1e-30))
   po_peak=fo[np.argmax(po)];pc_peak=fc[np.argmax(pc)]
   pk=10*np.log10(np.max(po)/max(np.max(pc),1e-30))
   low=10*np.log10(np.mean(po[(fo>50)&(fo<200)])/max(np.mean(pc[(fo>50)&(fo<200)]),1e-30))
   high=10*np.log10(np.mean(po[(fo>8000)&(fo<16000)])/max(np.mean(pc[(fo>8000)&(fo<16000)]),1e-30))
   rd=20*np.log10(ro/max(rc,1e-20))
   print(mode,fr,q,f'{rd:+.2f}',f'{pk:+.2f}',round(po_peak,1),round(pc_peak,1),f'{cr:+.2f}',f'{low:+.2f}',f'{high:+.2f}')
