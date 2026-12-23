import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\AC BD Back.mtdrum'))
for name,ch in [('osc_nomod_noeq',{'mix':0.0,'pitchModAmt':0.0,'eqGain':0.0}),('osc_nomod',{'mix':0.0,'pitchModAmt':0.0}),('osc_mod_noeq',{'mix':0.0,'eqGain':0.0}),('osc_only',{'mix':0.0}),('base',{})]:
 p=copy.deepcopy(base);p.update(ch)
 with MicrotonicVST2() as o:
  o.set_patch(p); a=np.mean(o.render(seconds=.3),axis=0)
 b=np.mean(np.asarray(render_fonic(p,.3,127),dtype=np.float32),axis=0)
 print('\n',name)
 for lab,x in [('orig',a),('clone',b)]:
  nz=np.flatnonzero(np.abs(x)>1e-6); first=nz[0] if len(nz) else -1
  print(lab,'first',first,'peakidx',np.argmax(np.abs(x)),'peak',max(np.abs(x)),'first20nz',np.round(x[first:first+20],4).tolist())
 print('peaks first 30ms orig',[(i,round(a[i],4)) for i in np.argsort(np.abs(a[:1323]))[-5:][::-1]])
 print('peaks first 30ms clone',[(i,round(b[i],4)) for i in np.argsort(np.abs(b[:1323]))[-5:][::-1]])
