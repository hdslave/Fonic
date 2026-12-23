# Compare oscillator-only harmonic/aliasing spectra at low and high frequencies.
import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from scipy.signal import welch
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Effect Patches/AC FX Raw.mtdrum'))
base.update({'mix':0,'noiseStereo':0,'distort':0,'level':0,'velOsc':0,'eqGain':0,'pan':0,'oscAttack':0,'oscDecay':10000,'pitchModAmt':0})
plugin=load_plugin(str(FONIC_VST3))
def peaks(x,fr):
 f,ps=welch(x,44100,nperseg=32768,noverlap=16384)
 # report strongest bins excluding DC and exact harmonic series up to nyquist, plus harmonic power ratios
 idx=np.argsort(ps)[::-1]
 out=[]
 used=[]
 for j in idx:
  if f[j]<30 or len(out)>=8:break
  if any(abs(f[j]-u)<25 for u in used):continue
  used.append(f[j]);out.append((round(f[j],1),round(10*np.log10(ps[j]+1e-30),1)))
 harm=[]
 for n in range(1,8):
  ff=fr*n
  if ff>=22050:break
  # account exact bin nearest
  j=np.argmin(abs(f-ff));harm.append(round(10*np.log10(ps[j]+1e-30),1))
 return out,harm
for wave in [0,1,2]:
 for fr in [1000,5000,10000,15000]:
  p=copy.deepcopy(base);p.update({'oscWave':wave,'oscFreq':fr})
  rows=[]
  for orig in [1,0]:
   if orig:
    with MicrotonicVST2() as o:o.set_patch(p);z=o.render(seconds=.8,warmup=.2)
   else:z=render_fonic(p,.8,127,warmup=.2,plugin=plugin)
   z=np.asarray(z,dtype=np.float32);z=np.stack([z,z]) if z.ndim==1 else z
   x=np.mean(z,0)[int(.2*44100):int(.7*44100)]
   rows.append(peaks(x,fr))
  print('wave',wave,'fr',fr,'orig peaks',rows[0][0],'clone',rows[1][0],'harm',rows[0][1],rows[1][1])
