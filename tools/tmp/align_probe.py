import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\AC BD Back.mtdrum'))
base.update({'mix':0.0,'eqGain':0.0,'velOsc':0.0})
def render(mod):
 p=copy.deepcopy(base);p['pitchModAmt']=mod
 with MicrotonicVST2() as o:
  o.set_patch(p);a=np.mean(o.render(seconds=.3),axis=0)
 b=np.mean(np.asarray(render_fonic(p,.3,127),dtype=np.float32),axis=0)
 return a,b
for mod in [0.0,base['pitchModAmt']]:
 a,b=render(mod)
 # test integer shifts: positive shift means drop that many original leading samples
 print('\nmod',mod)
 for shift in range(55,72):
  aa=a[shift:shift+5000];bb=b[:5000]
  c=np.corrcoef(aa,bb)[0,1]
  print(shift,round(c,5),end=' ')
 print()
# exact first samples compare for nomod after best shift
a,b=render(0)
for shift in [60,61,62,63,64,65]:
 print('shift',shift,'first pairs')
 print([(round(a[shift+i],5),round(b[i],5)) for i in range(8)])
