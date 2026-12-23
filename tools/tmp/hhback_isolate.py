import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
path=r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Hi-hats And Cymbal Patches/AC HH Back.mtdrum'
base=map_params(parse_patch(path))
# neutralize velocity sensitivity so differences are not dynamic; full condition retains it
def ro(p,w):
 with MicrotonicVST2() as o:
  o.set_patch(p);return np.mean(o.render(seconds=.8,warmup=w),axis=0)
def rc(p,w):return np.mean(np.asarray(render_fonic(p,.8,127,warmup=w),dtype=np.float32),axis=0)
def dbv(x):return 20*np.log10(np.sqrt(np.mean(x*x))+1e-12)
conds=[]
for name,chg in [
 ('full',{}),
 ('no-eq',{'eqGain':0.0}),
 ('level0',{'level':0.0}),
 ('no-eq-level0',{'eqGain':0.0,'level':0.0}),
 ('hp-q707-noeqlevel0',{'eqGain':0.0,'level':0.0,'noiseQ':0.707}),
 ('lp-q01-noeqlevel0',{'eqGain':0.0,'level':0.0,'noiseFiltMode':0.0}),
 ('noevel-noeq-level0',{'eqGain':0.0,'level':0.0,'velNoise':0.0})]:
 p=copy.deepcopy(base);p.update(chg);conds.append((name,p))
for name,p in conds:
 oo=[];cc=[]
 for w in [.03,.17]:
  oo.append(dbv(ro(p,w)));cc.append(dbv(rc(p,w)))
 print(name,'orig',oo,'clone',cc,'delta',np.mean(cc)-np.mean(oo))
