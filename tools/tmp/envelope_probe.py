import sys, copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2, render_fonic, parse_patch, map_params, db
import numpy as np

def pair(p, dur=1.0):
    with MicrotonicVST2() as o:
        o.set_patch(p); a=o.render(seconds=dur)
    b=np.asarray(render_fonic(p,dur,127),dtype=np.float32)
    if b.ndim==1: b=np.stack([b,b])
    return np.mean(a,axis=0),np.mean(b,axis=0)
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\AC BD Back.mtdrum'))
for name,chg in [('noise_noeq',{'mix':1.0,'eqGain':0.0}),('osc_noeq_nomod',{'mix':0.0,'eqGain':0.0,'pitchModAmt':0.0}),('base',{})]:
 p=copy.deepcopy(base); p.update(chg)
 a,b=pair(p)
 print('\n',name)
 for ms in [1,2,5,10,20,30,50,100,200,400,800]:
  n=int(44100*ms/1000)
  def erms(x):
   if len(x)<2:return -999
   return db(np.sqrt(np.mean(x*x)))
  print(ms,'ms orig/clone/delta',round(erms(a[:n]),2),round(erms(b[:n]),2),round(erms(b[:n])-erms(a[:n]),2))
 print('tail rms windows')
 for lo,hi in [(0,5),(5,10),(10,25),(25,50),(50,100),(100,200),(200,400),(400,800)]:
  aa=a[int(lo*44.1):int(hi*44.1)];bb=b[int(lo*44.1):int(hi*44.1)]
  print(lo,hi,round(db(np.sqrt(np.mean(aa*aa))),2),round(db(np.sqrt(np.mean(bb*bb))),2),round(db(np.sqrt(np.mean(bb*bb)))-db(np.sqrt(np.mean(aa*aa))),2))
