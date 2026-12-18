# accurate long-attack peak detection with fixed 10ms minimum spacing
import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,parse_patch,map_params
import numpy as np
from scipy.signal import find_peaks
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Effect Patches/AC FX Raw.mtdrum'))
base.update({'mix':1,'noiseFiltMode':0,'noiseFiltFreq':19000,'noiseQ':.1,'noiseStereo':0,'distort':0,'level':0,'velNoise':0,'eqGain':0,'pan':0,'noiseAttack':0,'noiseDecay':10000})
def rend(p,d):
 with MicrotonicVST2() as o:o.set_patch(p);z=o.render(seconds=d);return np.mean(z,0)[63:]
refp=copy.deepcopy(base);refp['noiseEnvShape']=0;ref=rend(refp,2.1)
def measure(atk):
 p=copy.deepcopy(base);p['noiseEnvShape']=2;p['noiseAttack']=atk
 y=rend(p,(atk+80)/1000);n=min(len(y),len(ref));out=[]
 for i in range(int(n/44.1)):
  a=int(i*44.1);b=int((i+1)*44.1);out.append(10*np.log10((np.mean(y[a:b]**2)+1e-14)/(np.mean(ref[a:b]**2)+1e-14)))
 e=np.array(out);e=e-np.max(e)
 peaks,_=find_peaks(e[:min(len(e),int(atk+5))],prominence=3,distance=10)
 return peaks,e
for atk in [241,250,300,400,500,638,800,1000,1250,1583]:
 pk,e=measure(atk)
 # infer spacing median excluding weird noise peaks close to end; print all
 print(atk,'peaks',pk.tolist(),'diff',np.diff(pk).tolist(),'count_est',round(atk/np.median(np.diff(pk)),2) if len(pk)>1 else '?')
