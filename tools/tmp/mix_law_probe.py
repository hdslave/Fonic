import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\AC BD Back.mtdrum'))
base.update({'oscWave':0,'oscFreq':100,'oscAttack':0,'oscDecay':10000,'pitchModAmt':0,'noiseFiltMode':2,'noiseFiltFreq':20,'noiseQ':.1,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':10000,'noiseStereo':0,'distort':0,'eqGain':0,'level':0,'velOsc':0,'velNoise':0,'velMod':0,'pan':0})
ms=[0,.1,.25,.5,.75,.9,1]
R={}
for typ in ['o','c']:
 rr=[]
 for m in ms:
  p=copy.deepcopy(base);p['mix']=m
  if typ=='o':
   with MicrotonicVST2() as q:q.set_patch(p);z=q.render(seconds=.5);x=np.mean(z,0)[64:]
  else:
   z=render_fonic(p,.5,127);z=np.asarray(z,dtype=np.float32);z=np.stack([z,z]) if z.ndim==1 else z;x=np.mean(z,0)
  rr.append(np.mean(x*x))
 R[typ]=np.array(rr)
print('raw power ratios clone/orig',[(m,round(R['c'][i]/R['o'][i],3)) for i,m in enumerate(ms)])
print('power table orig',R['o'],'clone',R['c'])
# normalize endpoints to compare law
for typ in ['o','c']:
 p=R[typ]
 # endpoint-power normalized total; if sources equal and both endpoint gains 1, curve shape
 print(typ,'norm by endpoint max',np.round(p/max(p[0],p[-1]),3),'norm endpointsum',np.round((p-p.min())/(p[0]+p[-1]),3))
# derive excess ratio assuming endpoints exact source powers and linear gain power interpolation baseline
for typ in ['o','c']:
 p=R[typ];base=(1-np.array(ms))*p[0]+np.array(ms)*p[-1]
 print(typ,'measured/bilinear power',np.round(p/base,3))
