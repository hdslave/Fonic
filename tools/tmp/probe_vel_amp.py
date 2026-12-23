import sys,numpy as np
sys.path.insert(0,'tools')
from ab_compare import *
root=r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Bass Drum Patches/'
base=map_params(parse_patch(root+'DS BD Acid.mtdrum'))
base.update(distort=0,eqGain=0,level=0,velMod=0,pitchModAmt=0,oscFreq=200,oscDecay=1000,oscAttack=0,noiseFiltMode=0,noiseFiltFreq=20000,noiseQ=.707,noiseEnvShape=0,noiseDecay=1000)
def rms(x):return np.sqrt(np.mean(x[2000:12000]**2))
for which,mix in [('osc',0.0),('noise',1.0)]:
  for vs in [0.0,0.5,1.0,2.0]:
    p=dict(base,mix=mix,velOsc=vs if which=='osc' else 0,velNoise=vs if which=='noise' else 0)
    r=[];c=[]
    for v in [127,100,64,32]:
        with MicrotonicVST2() as o:o.set_patch(p);r.append(rms(o.render(note=36,velocity=v,seconds=.4).mean(0)))
        c.append(rms(render_fonic(p,.4,v).mean(0)))
    r=20*np.log10(np.array(r)/r[0]);c=20*np.log10(np.array(c)/c[0])
    print(which,vs,'orig dB',np.round(r,1),'clone',np.round(c,1))
