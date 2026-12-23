import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
from scipy.signal import hilbert
path=r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Percussion Patches/DS Tom Blizzard.mtdrum'
p=map_params(parse_patch(path));p.update({'mix':0.0,'eqGain':0,'distort':0,'level':0,'velOsc':0,'velNoise':0,'velMod':0})
print({k:p[k] for k in ['oscWave','oscFreq','oscDecay','pitchModShape','pitchModRate','pitchModAmt']})
def pair(p):
 with MicrotonicVST2() as o:
  o.set_patch(p);a=o.render(seconds=.5)
 b=render_fonic(p,.5,127);b=np.asarray(b,dtype=np.float32);b=np.stack([b,b]) if b.ndim==1 else b
 return a,b
def inst(x):
 x=np.mean(x,0);z=hilbert(x);return np.diff(np.unwrap(np.angle(z)))*44100/(2*np.pi)
a,b=pair(p);fa,fb=inst(a),inst(b)
print('time ms: orig/clone Hz')
for ms in [1,2,3,5,8,10,15,20,30,50,75,100,150,200,300,400]:
 i=int(ms*44.1);print(ms,round(float(np.median(fa[max(0,i-20):i+20])),2),round(float(np.median(fb[max(0,i-20):i+20])),2))
# amplitude envelopes in windows
for tag,x in [('orig',a),('clon',b)]:
 m=np.mean(x,0);print(tag,'rms win',[(ms,round(20*np.log10(np.sqrt(np.mean(m[int(ms*44.1):int((ms+5)*44.1)]**2))+1e-9),1)) for ms in [0,5,10,20,50,100]])
