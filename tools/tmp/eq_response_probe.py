import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
from scipy.signal import welch
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Snare Drum Patches\AC SD Back.mtdrum'))
base.update({'mix':1,'noiseFiltMode':2,'noiseFiltFreq':20,'noiseQ':.1,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':1000,'noiseStereo':0,'distort':0,'eqFreq':126.1915,'level':0,'velNoise':0,'pan':0})
def rend(p,orig):
 if orig:
  with MicrotonicVST2() as o:o.set_patch(p);z=o.render(seconds=1);return np.mean(z,0)[64:]
 z=render_fonic(p,1,127);z=np.asarray(z,dtype=np.float32);z=np.stack([z,z]) if z.ndim==1 else z;return np.mean(z,0)
def spectra(orig,gain):
 p0=copy.deepcopy(base);p0['eqGain']=0
 p1=copy.deepcopy(base);p1['eqGain']=gain
 x0=rend(p0,orig);x1=rend(p1,orig)
 f,P0=welch(x0,44100,nperseg=16384);f,P1=welch(x1,44100,nperseg=16384)
 return f,10*np.log10(P1/P0)
for gain in [30,-28]:
 print('\ngain',gain)
 fo,ro=spectra(True,gain);fc,rc=spectra(False,gain)
 # print response at multiples around center and bandwidth points
 for fr in [20,40,63,80,100,126,160,200,250,315,400,500,630,800,1000,1600,3000,6000]:
  io=np.argmin(abs(fo-fr));ic=np.argmin(abs(fc-fr));print(fr,round(ro[io],2),round(rc[ic],2),'diff',round(ro[io]-rc[ic],2))
 # find half peak width linearly in db around target peak
 for tag,f,r in [('o',fo,ro),('c',fc,rc)]:
  i=np.argmin(abs(f-126.1915));pk=r[i];target=pk/2 if gain>0 else pk/2
  inds=np.flatnonzero((r>=target) if gain>0 else (r<=target))
  print(tag,'centerresp',pk,'target',target,'width',f[inds[-1]]-f[inds[0]] if len(inds) else None,'edges',(f[inds[0]],f[inds[-1]]) if len(inds) else None)
