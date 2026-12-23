import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params,analyze
import numpy as np
root=r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category'
paths={
'RD ChunkyHat':root+r'\Hi-hats And Cymbal Patches\RD ChunkyHat.mtdrum',
'PO32 11R crash':root+r'\Hi-hats And Cymbal Patches\PO32 11R (crash).mtdrum',
'AC Tom Moody':root+r'\Tom Patches\AC Tom Moody.mtdrum',
'AC SD Back':root+r'\Snare Drum Patches\AC SD Back.mtdrum'}
def render_pair(p,dur=1):
 with MicrotonicVST2() as o:
  o.set_patch(p);ref=o.render(seconds=dur)
 cl=np.asarray(render_fonic(p,dur,127),dtype=np.float32);cl=np.stack([cl,cl]) if cl.ndim==1 else cl
 ref=np.pad(ref[:,64:],((0,0),(0,64)))
 a,b=analyze(ref),analyze(cl)
 return b['peak_db']-a['peak_db'],b['rms_db']-a['rms_db'],np.array(b['profile'])-np.array(a['profile']),np.array(b['bands'])-np.array(a['bands'])
for name,path in paths.items():
 try:base=map_params(parse_patch(path))
 except FileNotFoundError:continue
 base['mix']=0.0
 print('\n'+name)
 variants=[('patch',{}),('nomod',{'pitchModAmt':0}),('noeq',{'eqGain':0}),('clean',{'pitchModAmt':0,'eqGain':0,'distort':0,'level':0})]
 for tag,ov in variants:
  p=copy.deepcopy(base);p.update(ov)
  pk,rms,prof,bands=render_pair(p)
  print(f'{tag:6} pk{pk:+.2f} rms{rms:+.2f} prof', ' '.join(f'{x:+.1f}' for x in prof[:5]),'bands',' '.join(f'{x:+.1f}' for x in bands))
