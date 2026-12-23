import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Effect Patches/AC FX Raw.mtdrum'))
base.update({'mix':1,'noiseFiltMode':0,'noiseFiltFreq':19000,'noiseQ':.1,'noiseStereo':0,'distort':0,'level':0,'velNoise':0,'eqGain':0,'pan':0,'noiseEnvShape':2})
def rp(p,d=1):
 with MicrotonicVST2() as o:o.set_patch(p);a=o.render(seconds=d)
 b=render_fonic(p,d,127);b=np.asarray(b,dtype=np.float32);b=np.stack([b,b]) if b.ndim==1 else b
 return np.mean(a,0)[62:],np.mean(b,0)
def envprof(x):
 # rms in 5ms frames, normalize peak, print selected ms
 out=[]
 for ms in range(0,300,5):
  seg=x[int(ms*44.1):int((ms+5)*44.1)]
  out.append(20*np.log10(np.sqrt(np.mean(seg**2))+1e-8))
 return np.array(out)
for atk,dcy in [(44,95),(0,100),(20,100),(50,100),(100,100),(100,500)]:
 p=copy.deepcopy(base);p['noiseAttack']=atk;p['noiseDecay']=dcy
 a,b=rp(p);pa,pb=envprof(a),envprof(b)
 # align peak profiles, print deltas every 10ms
 print('\natk',atk,'dcy',dcy,'rms',round(20*np.log10(np.sqrt(np.mean(b*b))/np.sqrt(np.mean(a*a))),2))
 print('orig', ' '.join(f'{pa[i]:+.0f}' for i in range(0,40,2)))
 print('clon', ' '.join(f'{pb[i]:+.0f}' for i in range(0,40,2)))
 print('diff', ' '.join(f'{pb[i]-pa[i]:+.0f}' for i in range(0,40,2)))
