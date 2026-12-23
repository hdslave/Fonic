import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params,db
import numpy as np
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\AC BD Back.mtdrum'))
base.update({'mix':1.0,'eqGain':0.0,'velNoise':0.0})
def ro():
 with MicrotonicVST2() as o:
  o.set_patch(base);return np.mean(o.render(seconds=.5),axis=0)
def rc():return np.mean(np.asarray(render_fonic(base,.5,127),dtype=np.float32),axis=0)
a=ro();b=ro();c=rc();d=rc()
for lab,x,y in [('orig1/2',a,b),('clone1/2',c,d),('orig/clone',a,c)]:
 n=min(len(x),len(y));x=x[:n];y=y[:n]
 print(lab,'corr',np.corrcoef(x,y)[0,1],'rms',db(np.sqrt(np.mean(x*x))),db(np.sqrt(np.mean(y*y))))
 print('env', [round(db(np.sqrt(np.mean(x[int(lo*44.1):int(hi*44.1)]**2)))-db(np.sqrt(np.mean(y[int(lo*44.1):int(hi*44.1)]**2))),2) for lo,hi in [(0,5),(5,10),(10,25),(25,50),(50,100),(100,200),(200,400)]])
