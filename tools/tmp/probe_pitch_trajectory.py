import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from scipy.signal import hilbert
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
sr=44100
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category/Bass Drum Patches/AC BD Back.mtdrum'))
base.update({'mix':0,'eqGain':0,'velOsc':0,'distort':0,'level':0,'pan':0,'noiseDecay':10})
plugin=load_plugin(str(FONIC_VST3))
def mono(z):
 z=np.asarray(z);z=np.stack([z,z]) if z.ndim==1 else z
 return np.mean(z,0)
def instfreq(x):
 a=hilbert(x.astype(float));ph=np.unwrap(np.angle(a));return np.diff(ph)*sr/(2*np.pi)
with MicrotonicVST2() as orig:
 orig.set_patch(base);xo=mono(orig.render(seconds=.8,warmup=.1))[63:]
xc=mono(render_fonic(base,.8,127,warmup=.1,plugin=plugin))
fo,fc=instfreq(xo),instfreq(xc)
print('ms origHz cloneHz ratio')
for ms in [0,10,20,30,50,75,100,150,200,300,500,700]:
 i=int(ms*sr/1000)+20
 print(ms,round(float(np.median(fo[i:i+100])),2),round(float(np.median(fc[i:i+100])),2),round(float(np.median(fc[i:i+100])/np.median(fo[i:i+100])),3))
