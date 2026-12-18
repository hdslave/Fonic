# targeted fine sweep; reuses logic but compact
import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,parse_patch,map_params
import numpy as np
from scipy.signal import find_peaks
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Effect Patches/AC FX Raw.mtdrum'))
base.update({'mix':1,'noiseFiltMode':0,'noiseFiltFreq':19000,'noiseQ':.1,'noiseStereo':0,'distort':0,'level':0,'velNoise':0,'eqGain':0,'pan':0,'noiseAttack':0,'noiseDecay':10000})
def rend(p,d):
 with MicrotonicVST2() as o:o.set_patch(p);z=o.render(seconds=d);return np.mean(z,0)[63:]
refp=copy.deepcopy(base);refp['noiseEnvShape']=0;ref=rend(refp,.35)
def peaks_for(atk):
 p=copy.deepcopy(base);p['noiseEnvShape']=2;p['noiseAttack']=atk
 y=rend(p,(atk+30)/1000);n=min(len(y),len(ref));out=[]
 for i in range(int(n/44.1)):
  a=int(i*44.1);b=int((i+1)*44.1);out.append(10*np.log10((np.mean(y[a:b]**2)+1e-14)/(np.mean(ref[a:b]**2)+1e-14)))
 e=np.array(out);e=e-np.max(e)
 peaks,_=find_peaks(e[:min(len(e),int(atk+4))],prominence=2.5,distance=max(2,int(atk/12)))
 if len(peaks)>=2:
  spacing=np.median(np.diff(peaks))
 elif len(peaks)==1:spacing=peaks[0]
 else:return 0,peaks,e
 return int(round(atk/max(spacing,1))),peaks,e
for lo,hi in [(8,22),(58,72),(108,122),(172,205),(205,255)]:
 print('\nrange',lo,hi)
 for atk in range(lo,hi+1,2):
  n,pk,e=peaks_for(atk)
  # endpoint means one more trigger
  print(atk,n+1 if n else '?',pk.tolist())
