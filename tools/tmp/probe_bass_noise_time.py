import sys
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
sr=44100
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\SC BD March.mtdrum'))
base['mix']=1;base['distort']=0;base['eqGain']=0
plugin=load_plugin(str(FONIC_VST3))
def mono(z):
 z=np.asarray(z);z=np.stack([z,z]) if z.ndim==1 else z
 return np.mean(z,0)
with MicrotonicVST2() as orig:
 orig.set_patch(base);xo=mono(orig.render(seconds=1.2,warmup=.1))[63:]
xc=mono(render_fonic(base,1.2,127,warmup=.1,plugin=plugin));n=min(len(xo),len(xc));xo=xo[:n];xc=xc[:n]
print('ms O C D window-rms')
for ms in [0,5,10,20,30,50,75,100,150,200,300,400,600,800]:
 a=int(ms*sr/1000);b=a+int(5*sr/1000) if ms<100 else a+int(20*sr/1000)
 ro=np.sqrt(np.mean(xo[a:b]**2));rc=np.sqrt(np.mean(xc[a:b]**2))
 print(ms,round(20*np.log10(ro+1e-9),1),round(20*np.log10(rc+1e-9),1),round(20*np.log10(rc/max(ro,1e-9)),1))
