exec(open('tools/tmp/probe_pitch_trajectory.py').read().split('with MicrotonicVST2() as orig:')[0])
from ab_compare import MicrotonicVST2
def zfreq(x,start,end):
 a=int(start*sr);b=int(end*sr);seg=x[a:b]
 # positive-going crossings, linearly interpolated
 ix=np.flatnonzero((seg[:-1]<0)&(seg[1:]>=0))
 if len(ix)<2:return float('nan')
 frac=seg[ix]/(seg[ix]-seg[ix+1]);times=(ix+frac)/sr
 return (len(times)-1)/(times[-1]-times[0])
with MicrotonicVST2() as orig:
 patch='RD HKick1'
 base=map_params(parse_patch(rf'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\{patch}.mtdrum'))
 base.update({'mix':0,'eqGain':0,'velOsc':0,'distort':0,'level':0,'pan':0,'noiseDecay':10})
 orig.set_patch(base);xo=mono(orig.render(seconds=.8,warmup=.1))[63:]
xc=mono(render_fonic(base,.8,127,warmup=.1,plugin=plugin))
print('window O/C zero-cross Hz')
for a,b in [(0,.02),(.02,.05),(.05,.1),(.1,.2),(.2,.3),(.3,.4),(.4,.6)]:
 print(a,b,round(zfreq(xo,a,b),2),round(zfreq(xc,a,b),2))
