import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
from scipy.signal import hilbert,welch
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Bass Drum Patches/AC BD Back.mtdrum'))
base.update({'mix':0.0,'oscWave':0.0,'oscFreq':500.0,'oscAttack':0.0,'oscDecay':5000.0,'pitchModShape':2.0,'pitchModAmt':6.0,'distort':0.0,'eqGain':0.0,'level':0.0,'velMod':0.0,'velOsc':0.0,'pan':0.0})
def instfreq(x):
 x=np.mean(x,axis=0)
 z=hilbert(x)
 ph=np.unwrap(np.angle(z))
 f=np.diff(ph)*44100/(2*np.pi)
 return f
def stats(f):
 # skip first/last 10ms, downweight envelope irrelevant
 f=f[441:-441]
 semi=12*np.log2(np.maximum(f,1)/500.0)
 # modulation spectrum of semitone deviation
 ff,P=welch(semi-np.mean(semi),44100,nperseg=8192)
 # summarize low/mid/high modulation power as rms contributions
 bands=[]
 for lo,hi in [(0,50),(50,500),(500,5000),(5000,20000)]:
  bands.append(np.sqrt(np.trapz(P[(ff>=lo)&(ff<hi)],ff[(ff>=lo)&(ff<hi)])))
 return np.mean(semi),np.std(semi),bands
print('rate who mean stdev modrms bands 0-50/50-500/500-5k/5k-20k')
with MicrotonicVST2() as o:
 for rate in [0,10,100,1000,5000,20000]:
  p=copy.deepcopy(base);p['pitchModRate']=rate
  o.set_patch(p);ref=o.render(seconds=.6)
  cl=render_fonic(p,.6,127);cl=np.asarray(cl,dtype=np.float32);cl=np.stack([cl,cl]) if cl.ndim==1 else cl
  for tag,x in [('orig',ref),('clon',cl)]:
   m,s,b=stats(instfreq(x))
   print(f'{rate:5} {tag} {m:+.3f} {s:.3f} '+ ' '.join(f'{v:.3f}' for v in b))
