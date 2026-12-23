import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Bass Drum Patches/AC BD Back.mtdrum'))
base.update({'noiseFiltMode':0.0,'noiseFiltFreq':19000.0,'noiseQ':0.707,'noiseDecay':1000.0,'noiseAttack':0.0,'distort':0.0,'level':0.0,'velNoise':0.0,'velOsc':0.0,'pan':0.0,'noiseStereo':0.0,'oscDecay':1000.0,'oscAttack':0.0,'pitchModAmt':0.0})
def rmsdb(x,n=8820):return 20*np.log10(np.sqrt(np.mean(np.mean(x,axis=0)[:n]**2))+1e-12)
def pair(p):
 with MicrotonicVST2() as o:
  o.set_patch(p);a=o.render(seconds=.25)
 b=render_fonic(p,.25,127);b=np.asarray(b,dtype=np.float32);b=np.stack([b,b]) if b.ndim==1 else b
 return rmsdb(a),rmsdb(b)
for mix,tag in [(0,'osc'),(1,'noise')]:
 print('\n',tag)
 for fq in [80,126,1000,6000]:
  for gain in [10,20,30,40]:
   vals=[]
   for g in [0,gain]:
    p=copy.deepcopy(base);p.update({'mix':mix,'eqFreq':fq,'eqGain':g,'oscWave':0,'oscFreq':300})
    vals.append(pair(p))
   print(f'f{fq} g{gain}: origDelta{vals[1][0]-vals[0][0]:+.2f} cloneDelta{vals[1][1]-vals[0][1]:+.2f} diff{(vals[1][0]-vals[0][0])-(vals[1][1]-vals[0][1]):+.2f} absdiff0 {vals[0][0]-vals[0][1]:+.2f}')
