import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params,analyze
import numpy as np
root=r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category'
paths={
'AC SD Back':root+r'\Snare Drum Patches\AC SD Back.mtdrum',
'RD ChunkyHat':root+r'\Hi-hats And Cymbal Patches\RD ChunkyHat.mtdrum',
'AC Perc Dito':root+r'\Percussion Patches\AC Perc Dito.mtdrum',
'AC FX Raw':root+r'\Effect Patches\AC FX Raw.mtdrum',
'AC HH Raw':root+r'\Hi-hats And Cymbal Patches\AC HH Raw.mtdrum'}
def ro(p,dur):
 with MicrotonicVST2() as o:
  o.set_patch(p);return o.render(seconds=dur)
def comp(p,dur):
 a=np.asarray(render_fonic(p,dur,127),dtype=np.float32)
 return a if a.ndim>1 else np.stack([a,a])
for name,path in paths.items():
 base=map_params(parse_patch(path));dur=1.0
 print('\n',name)
 for mix in [0,.5,1]:
  p=copy.deepcopy(base);p['mix']=float(mix)
  ref=ro(p,dur);cl=comp(p,dur);ref=np.pad(ref[:,64:],((0,0),(0,64)))
  a=analyze(ref);b=analyze(cl)
  print('mix',mix,'pk',round(b['peak_db']-a['peak_db'],2),'rms',round(b['rms_db']-a['rms_db'],2),'bands','/'.join(f'{x:+.1f}' for x in np.array(b['bands'])-np.array(a['bands'])),'prof','/'.join(f'{x:+.1f}' for x in (np.array(b['profile'])-np.array(a['profile']))[:5]))
