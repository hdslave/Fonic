import sys, copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2, render_fonic, analyze, parse_patch, map_params
import numpy as np

def pair(p, dur=1.0, vel=127):
    with MicrotonicVST2() as o:
        o.set_patch(p)
        a=o.render(seconds=dur,velocity=vel)
    b=np.asarray(render_fonic(p,dur,vel),dtype=np.float32)
    if b.ndim==1: b=np.stack([b,b])
    return analyze(a),analyze(b),a,b

base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\AC BD Back.mtdrum'))
probes={
 'base':{},
 'osc_only':{'mix':0.0},
 'noise_only':{'mix':1.0},
 'osc_noeq':{'mix':0.0,'eqGain':0.0},
 'osc_nomod':{'mix':0.0,'pitchModAmt':0.0},
 'osc_noeq_nomod':{'mix':0.0,'eqGain':0.0,'pitchModAmt':0.0},
 'noise_noeq':{'mix':1.0,'eqGain':0.0},
}
for name,chg in probes.items():
 p=copy.deepcopy(base); p.update(chg)
 a,b,ra,rb=pair(p)
 print(name,'peak',round(a['peak_db'],2),round(b['peak_db'],2),'rms',round(a['rms_db'],2),round(b['rms_db'],2),'bands', [round(x-y,1) for x,y in zip(b['bands'],a['bands'])])
 print('  profile delta',[round(x-y,1) for x,y in zip(b['profile'],a['profile'])])
