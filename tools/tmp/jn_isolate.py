import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,render_fonic,analyze,parse_patch,map_params,FONIC_VST3
path=r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Percussion Patches\JN MetalGuiro.mtdrum'
base=map_params(parse_patch(path));dur=2.0
plugin=load_plugin(str(FONIC_VST3))
def comp(p,tag):
 with MicrotonicVST2() as o:o.set_patch(p);ref=o.render(seconds=dur)
 cl=np.asarray(render_fonic(p,dur,127,plugin=plugin),dtype=np.float32)
 if cl.ndim==1:cl=np.stack([cl,cl])
 ref=np.pad(ref[:,64:],((0,0),(0,64)),mode='constant')
 a=analyze(ref);b=analyze(cl)
 print(tag,'peak',f'{b["peak_db"]-a["peak_db"]:+.2f}','rms',f'{b["rms_db"]-a["rms_db"]:+.2f}','prof',' '.join(f'{x:+.1f}' for x in [y-z for y,z in zip(b['profile'],a['profile'])]),'bands',' '.join(f'{x:+.1f}' for x in [y-z for y,z in zip(b['bands'],a['bands'])]))
comp(base,'full')
for name,chg in [
 ('noeq',{'eqGain':0}),('nodist',{'distort':0}),('noeqdist',{'eqGain':0,'distort':0}),
 ('mono',{'noiseStereo':0}),('q100',{'noiseQ':100}),('q20',{'noiseQ':20}),('exp',{'noiseEnvShape':0,'noiseAttack':0}),
 ('noiseonly',{'mix':1,'eqGain':0,'distort':0}),('osconly',{'mix':0,'eqGain':0,'distort':0}),
 ('noosc',{'oscDecay':10}),('noNoise',{'noiseDecay':10}),
 ('nodist_noise',{'distort':0,'mix':1}),('noeq_noise',{'eqGain':0,'mix':1})]:
 p=copy.deepcopy(base);p.update(chg);comp(p,name)
