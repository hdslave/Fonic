import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params,analyze
import numpy as np

def pair(p,dur=1):
 with MicrotonicVST2() as o:o.set_patch(p);a=o.render(seconds=dur);a=np.pad(a[:,64:],((0,0),(0,64)),mode='constant')
 b=render_fonic(p,dur,127);b=np.asarray(b,dtype=np.float32);b=np.stack([b,b]) if b.ndim==1 else b
 return np.mean(a,0),np.mean(b,0)
def report(label,p):
 a,b=pair(p)
 print('\n',label)
 print('peak o/c',20*np.log10(np.max(np.abs(a))),20*np.log10(np.max(np.abs(b))),'rms',20*np.log10(np.sqrt(np.mean(a*a))),20*np.log10(np.sqrt(np.mean(b*b))))
 for lo,hi in [(0,1),(1,2),(2,5),(5,10),(10,20),(20,50),(50,100),(100,200),(200,400),(400,800)]:
  s=slice(int(lo*44.1),int(hi*44.1));ra=np.sqrt(np.mean(a[s]**2));rb=np.sqrt(np.mean(b[s]**2));print(lo,hi,round(20*np.log10(rb/ra),2),end=' ')
 print()
 print('first20 o',np.round(a[:20],4));print('first20 c',np.round(b[:20],4))
path=r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Snare Drum Patches\AC SD Driver1.mtdrum'
base=map_params(parse_patch(path))
for label,mods in [('full',{}),('noeq',{'eqGain':0}),('osc',{'mix':0,'eqGain':0}),('noise',{'mix':1,'eqGain':0}),('osc+eq',{'mix':0}),('noise+eq',{'mix':1})]:
 p=copy.deepcopy(base);p.update(mods);report(label,p)
