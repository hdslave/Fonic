import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
from scipy.signal import butter,filtfilt
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Snare Drum Patches/AC SD Back.mtdrum'))
base.update({'mix':1,'distort':0,'level':0,'velNoise':0,'eqGain':0,'noiseStereo':1,'noiseFiltMode':0,'noiseFiltFreq':19000,'noiseQ':.707,'noiseDecay':1000,'noiseAttack':0})
def rp(p):
 with MicrotonicVST2() as o:o.set_patch(p);a=o.render(seconds=.8)
 b=render_fonic(p,.8,127);b=np.asarray(b,dtype=np.float32);b=np.stack([b,b]) if b.ndim==1 else b
 return a,b
def corrs(x):
 out=[]
 for lo,hi in [(20,80),(80,160),(160,500),(500,2000),(2000,6000),(6000,16000)]:
  bb,aa=butter(4,[lo/22050,hi/22050],btype='band')
  L=filtfilt(bb,aa,x[0]);R=filtfilt(bb,aa,x[1])
  out.append(np.corrcoef(L,R)[0,1])
 return out
a,b=rp(base)
print('orig',np.round(corrs(a),3))
print('clon',np.round(corrs(b),3))
print('rms L/R orig',np.sqrt(np.mean(a[0]**2)),np.sqrt(np.mean(a[1]**2)),'clone',np.sqrt(np.mean(b[0]**2)),np.sqrt(np.mean(b[1]**2)))
