# Does the original noise generator advance during silence? Compare identical hits after different gaps.
exec(open('tools/tmp/retrigger_noise_probe.py').read().split('p=map_params')[0])
from ab_compare import parse_patch,map_params
p=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Bass Drum Patches/AC BD Back.mtdrum'))
p.update({'mix':1,'distort':0,'level':0,'velNoise':0,'eqGain':0,'noiseStereo':0,'pan':0,'noiseFiltMode':2,'noiseFiltFreq':20,'noiseQ':.1,'noiseDecay':80,'noiseAttack':0})
print('gap rms1 rms2 corr2with0.2 firstsamples')
baseb=None
for gap in [.2,.5,1.0,3.0]:
 with MicrotonicVST2() as o:x,second=render_two(o,p,gap=gap,seconds=gap+1.0,warmup=.05)
 m=np.mean(x,0);s1=62;s2=second+62
 a=m[s1:s1+1500];b=m[s2:s2+1500]
 if baseb is None:baseb=b
 corr=np.corrcoef(baseb,b)[0,1]
 print(gap,round(np.sqrt(np.mean(a*a)),6),round(np.sqrt(np.mean(b*b)),6),round(corr,6),np.round(b[:8],5))
