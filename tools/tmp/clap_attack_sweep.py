import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,parse_patch,map_params
import numpy as np
from scipy.signal import find_peaks
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Effect Patches/AC FX Raw.mtdrum'))
base.update({'mix':1,'noiseFiltMode':0,'noiseFiltFreq':19000,'noiseQ':.1,'noiseStereo':0,'distort':0,'level':0,'velNoise':0,'eqGain':0,'pan':0,'noiseAttack':0,'noiseDecay':10000})
def rend(p,d=.35):
 with MicrotonicVST2() as o:o.set_patch(p);z=o.render(seconds=d);return np.mean(z,0)[63:]
refp=copy.deepcopy(base);refp['noiseEnvShape']=0
ref=rend(refp)
def env(atk):
 p=copy.deepcopy(base);p['noiseEnvShape']=2;p['noiseAttack']=atk
 y=rend(p);n=min(len(y),len(ref),int(330*44.1));out=[]
 for i in range(int(n/44.1)):
  a=int(i*44.1);b=int((i+1)*44.1);out.append(10*np.log10((np.mean(y[a:b]**2)+1e-14)/(np.mean(ref[a:b]**2)+1e-14)))
 return np.array(out)
for atk in [5,10,15,20,25,30,35,40,44,50,60,70,75,80,90,100,110,120,130,150,175,200,250,300]:
 e=env(atk);e=e-np.max(e)
 # peaks in expected attack region +3ms, prominence 4dB, spacing 3ms
 peaks,_=find_peaks(e[:min(len(e),int(atk+5))],prominence=3,distance=3)
 # add endpoint if final peak rounded there
 print(atk,'peaks',peaks.tolist(),'n',len(peaks),'spacings',np.diff(peaks).tolist(),'env_at_end',round(e[min(int(atk),len(e)-1)],1) if len(e) else None)
