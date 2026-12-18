# Does the original resonant noise-filter state freeze or keep ringing through silence?
exec(open('tools/tmp/retrigger_noise_probe.py').read().split('p=map_params')[0])
from ab_compare import parse_patch,map_params
p=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Pitched Patches/SC Bass Katalys.mtdrum'))
p.update({'mix':1,'distort':0,'level':0,'velNoise':0,'eqGain':0,'noiseStereo':0,'pan':0,'noiseEnvShape':1,'noiseAttack':0,'noiseDecay':100,'oscDecay':10})
print('gap corr2with.5 rms2 firstsamples')
base=None
for gap in [.5,1.0,3.0]:
 with MicrotonicVST2() as o:x,second=render_two(o,p,gap=gap,seconds=gap+1.0,warmup=.05)
 m=np.mean(x,0);b=m[second+62:second+62+2500]
 if base is None:base=b
 print(gap,round(np.corrcoef(base,b)[0,1],6),round(np.sqrt(np.mean(b*b)),6),np.round(b[:10],5))
