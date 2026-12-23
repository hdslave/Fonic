import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\AC BD Back.mtdrum'))
base.update({'mix':1.0,'noiseFiltMode':0.0,'noiseFiltFreq':19000.0,'noiseQ':0.1,'noiseDecay':5000.0,'eqGain':0.0,'level':0.0,'velNoise':0.0,'pan':0.0,'noiseStereo':0.0})
def ro():
 with MicrotonicVST2() as o:
  o.set_patch(base);return np.mean(o.render(seconds=2),axis=0)
def rc():return np.mean(np.asarray(render_fonic(base,2,127),dtype=np.float32),axis=0)
for lab,x in [('orig',ro()),('clone',rc())]:
 x=x[2048:]
 x=x/np.sqrt(np.mean(x*x))
 print(lab,'std',np.std(x),'mean',np.mean(x),'skew',np.mean(x**3),'kurt',np.mean(x**4)-3,'max',np.max(np.abs(x)))
 ac=np.correlate(x,x,'full')[len(x)-1:len(x)+20]/len(x)
 print('acf',np.round(ac/ac[0],4))
 hist,_=np.histogram(x,bins=np.linspace(-4,4,33),density=True)
 print('hist',np.round(hist/np.max(hist),2))
