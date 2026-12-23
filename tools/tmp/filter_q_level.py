import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
from scipy.signal import welch
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge\Microtonic Drum Patches\By Category\Percussion Patches\JN MetalGuiro.mtdrum'))
base.update({'mix':1,'distort':0,'level':0,'velNoise':0,'eqGain':0,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':1000,'noiseStereo':0,'pan':0,'noiseFiltMode':1,'noiseFiltFreq':3000})
for q in [.1,.3,.7,1,3,10,30,100,300,1000,3000,10000]:
 p=copy.deepcopy(base);p['noiseQ']=q
 with MicrotonicVST2() as o:o.set_patch(p);a=o.render(seconds=1.5)
 b=render_fonic(p,1.5,127);b=np.asarray(b,dtype=np.float32);b=np.stack([b,b]) if b.ndim==1 else b
 xa=np.mean(a,0)[64:];xb=np.mean(b,0)
 ra=np.sqrt(np.mean(xa*xa));rb=np.sqrt(np.mean(xb*xb))
 fa,Pa=welch(xa,44100,nperseg=8192);fb,Pb=welch(xb,44100,nperseg=8192)
 ia=np.argmax(Pa);ib=np.argmax(Pb)
 print(q,'rms_o',round(20*np.log10(ra),2),'rms_c',round(20*np.log10(rb),2),'diff oc-c',round(20*np.log10(ra/rb),2),'peakfreq',round(fa[ia],1),round(fb[ib],1),'peakdiff',round(10*np.log10(Pa[ia]/Pb[ib]),2))
