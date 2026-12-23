exec(open('tools/tmp/probe_pitch_trajectory.py').read().split('with MicrotonicVST2() as orig:')[0])
# reused imports/base definitions from probe_pitch_trajectory, then sweep selected patches
from ab_compare import MicrotonicVST2
for patch in ['SC BD March','RD HKick1','SC BD Turbine','AC BD Back']:
 base=map_params(parse_patch(rf'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\{patch}.mtdrum'))
 base.update({'mix':0,'eqGain':0,'velOsc':0,'distort':0,'level':0,'pan':0,'noiseDecay':10})
 with MicrotonicVST2() as orig:
  orig.set_patch(base);xo=mono(orig.render(seconds=.8,warmup=.1))[63:]
 xc=mono(render_fonic(base,.8,127,warmup=.1,plugin=plugin))
 fo,fc=instfreq(xo),instfreq(xc)
 print('\n',patch,'ms O/C Hz')
 for ms in [0,20,50,100,200,300,400,600]:
  i=int(ms*sr/1000)+20
  a=float(np.median(fo[i:i+100]));b=float(np.median(fc[i:i+100]));print(ms,round(a,2),round(b,2),round(b/a,3) if a else 0)
