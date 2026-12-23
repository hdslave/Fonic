import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
from scipy.signal import welch
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Percussion Patches\JN MetalGuiro.mtdrum'))
base.update({'mix':1,'distort':0,'level':0,'velNoise':0,'eqGain':0,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':10000,'noiseStereo':0,'pan':0,'noiseFiltMode':1,'noiseFiltFreq':3000,'noiseQ':1000})
def get(orig):
 p=base
 if orig:
  with MicrotonicVST2() as o:o.set_patch(p);z=o.render(seconds=3);x=np.mean(z,0)[64:]
 else:
  z=render_fonic(p,3,127);z=np.asarray(z,dtype=np.float32);z=np.stack([z,z]) if z.ndim==1 else z;x=np.mean(z,0)
 f,P=welch(x,44100,nperseg=32768);return f,P,x
for q in [100,1000]:
 base['noiseQ']=q;fo,Po,xo=get(1);fc,Pc,xc=get(0)
 print('\nq',q,'rms',np.sqrt(np.mean(xo*xo)),np.sqrt(np.mean(xc*xc)))
 for tag,f,P in [('o',fo,Po),('c',fc,Pc)]:
  i=np.argmax(P);pk=f[i];print(tag,'peak',pk,'peakpsd',10*np.log10(P[i]))
  for db in [-3,-10,-20]:
   th=P[i]*10**(db/10);inds=np.flatnonzero(P>=th);print(' width',db,f[inds[-1]]-f[inds[0]],f[inds[0]],f[inds[-1]])
 # ratios at offsets
 ii=np.argmax(Po)
 print('ratio offsets')
 for off in [-30,-10,-3,-1,0,1,3,10,30]:
  fr=3000+off;io=np.argmin(abs(fo-fr));ic=np.argmin(abs(fc-fr));print(off,round(10*np.log10(Po[io]/Pc[ic]),2),end=' ')
 print()
