import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
sr=44100
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge\Microtonic Drum Patches/By Category/Effect Patches/AC FX Raw.mtdrum'))
base.update({'oscWave':0,'mix':0,'noiseStereo':0,'distort':0,'level':0,'velOsc':0,'eqGain':0,'pan':0,'oscAttack':0,'oscDecay':10000,'pitchModAmt':0,'noiseDecay':10})
freqs=[100,500,1000,2000,3000,4000,5000,6000,7000,8000,9000,10000,11000,12000,13000,14000,15000,16000,17000,18000,19000,20000]
def sine_amp(x,f):
 x=np.asarray(x)[int(.25*sr):int(.75*sr)].astype(float)
 return np.sqrt(2.0*np.mean(x*x))
def render_clone(p):
 z=render_fonic(p,.8,127,warmup=.1,plugin=plugin)
 z=np.asarray(z);z=np.stack([z,z]) if z.ndim==1 else z
 return np.mean(z,0)
plugin=load_plugin(str(FONIC_VST3))
print('freq orig_amp clone_amp orig_rel100 clone_rel100 orig/clone_db')
rows=[]
with MicrotonicVST2() as orig:
 for f in freqs:
  p=copy.deepcopy(base);p['oscFreq']=f
  orig.set_patch(p);zo=orig.render(seconds=.8,warmup=.1)
  xo=np.mean(np.asarray(zo),axis=0)[63:]
  xc=render_clone(p)
  rows.append((f,sine_amp(xo,f),sine_amp(xc,f)))
ro=rows[0][1];rc=rows[0][2]
for f,a,c in rows:
 print(f,round(a,6),round(c,6),round(20*np.log10(a/ro),2),round(20*np.log10(c/rc),2),round(20*np.log10(a/max(c,1e-9)),2))
