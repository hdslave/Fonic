import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Snare Drum Patches/AC SD Driver1.mtdrum'))
base.update({'mix':1,'noiseFiltMode':0,'noiseFiltFreq':19000,'noiseQ':.707,'noiseDecay':1000,'noiseAttack':0,'distort':0,'level':0,'velNoise':0,'pan':0,'noiseStereo':0,'eqFreq':1002.37})
def rms(x,n=8820):return 20*np.log10(np.sqrt(np.mean(np.mean(x,axis=0)[:n]**2))+1e-12)
def pair(p):
 with MicrotonicVST2() as o:o.set_patch(p);a=o.render(seconds=.25)
 b=render_fonic(p,.25,127);b=np.asarray(b,dtype=np.float32);b=np.stack([b,b]) if b.ndim==1 else b
 return rms(a),rms(b)
for fq in [126,1002,6000]:
 print('freq',fq)
 for gain in [-10,-20,-28,-40]:
  vals=[]
  for g in [0,gain]:
   p=copy.deepcopy(base);p['eqFreq']=fq;p['eqGain']=g;vals.append(pair(p))
  print(gain,'origDelta',round(vals[1][0]-vals[0][0],2),'cloneDelta',round(vals[1][1]-vals[0][1],2),'diff',round((vals[1][0]-vals[0][0])-(vals[1][1]-vals[0][1]),2))
