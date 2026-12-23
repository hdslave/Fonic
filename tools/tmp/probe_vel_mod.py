import sys,numpy as np
sys.path.insert(0,'tools')
from ab_compare import *
from scipy.signal import hilbert
root=r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Bass Drum Patches/'
base=map_params(parse_patch(root+'DS BD Acid.mtdrum'))
base.update(distort=0,eqGain=0,mix=0,level=0,velOsc=0,velNoise=0,oscFreq=100,oscDecay=1000,oscAttack=0,pitchModShape=0,pitchModAmt=36,pitchModRate=400)
def semis(x,sr=44100):
    ph=np.unwrap(np.angle(hilbert(x)));f=np.diff(ph)*sr/2/np.pi
    t=int(.004*sr);w=f[t-40:t+40].mean();return 12*np.log2(max(w,1)/100)
for vm in [0.0,0.5,0.875,1.0,1.5,2.0]:
    p=dict(base,velMod=vm);row=[]
    for src in ['o','c']:
        res=[]
        for v in [127,100,64,32]:
            if src=='o':
                with MicrotonicVST2() as o: o.set_patch(p);x=o.render(note=36,velocity=v,seconds=.3).mean(0)
            else: x=render_fonic(p,.3,v).mean(0)
            res.append(semis(x))
        row.append(res)
    print(vm,'orig',np.round(row[0],1),'clone',np.round(row[1],1))
