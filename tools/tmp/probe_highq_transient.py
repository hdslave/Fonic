import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Percussion Patches/JN MetalGuiro.mtdrum'))
base.update({'mix':1,'distort':0,'eqGain':0,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':10000,'oscDecay':10,'velNoise':0,'pan':0,'level':0,'noiseStereo':0})
plugin=load_plugin(str(FONIC_VST3))
print('patch highq noise-only exponential: window RMS dB original/clone/delta')
with MicrotonicVST2() as orig:
 orig.set_patch(base);zo=orig.render(seconds=1.2,warmup=.1)
 zc=render_fonic(base,1.2,127,warmup=.1,plugin=plugin)
 zo=np.mean(np.asarray(zo),axis=0)[63:];zc=np.mean(np.asarray(zc),axis=0)
 print('ms O C D')
 for ms in [0,1,2,3,5,8,10,15,20,30,50,80,100,150,200,300,500,800]:
  a=int(ms*44.1);b=int((ms+5)*44.1)
  ro=np.sqrt(np.mean(zo[a:b]**2));rc=np.sqrt(np.mean(zc[a:b]**2))
  print(ms,round(20*np.log10(ro+1e-9),1),round(20*np.log10(rc+1e-9),1),round(20*np.log10(rc/max(ro,1e-9)),1))
