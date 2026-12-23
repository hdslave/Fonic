import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
sr=44100
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge\Microtonic Drum Patches/By Category/Bass Drum Patches/AC BD Back.mtdrum'))
plugin=load_plugin(str(FONIC_VST3))
def render(p,orig,dur=1.4):
 if orig:
  with MicrotonicVST2() as o:o.set_patch(p);z=o.render(seconds=dur,warmup=.1)
  return np.mean(np.asarray(z),axis=0)[63:]
 z=render_fonic(p,dur,127,warmup=.1,plugin=plugin);z=np.asarray(z);z=np.stack([z,z]) if z.ndim==1 else z
 return np.mean(z,axis=0)
def bands(x):
 x=x[:int(1.2*sr)];n=len(x);X=np.fft.rfft(x*np.hanning(n));fr=np.fft.rfftfreq(n,1/sr);p=abs(X)**2
 out=[]
 for lo,hi in [(10,20),(20,40),(40,80),(80,160),(160,500),(500,2000)]:
  m=(fr>=lo)&(fr<hi);out.append(10*np.log10(np.sum(p[m])+1e-18))
 return out
def row(label,p):
 with MicrotonicVST2() as orig:
  orig.set_patch(p);xo=render(p,1)
 xc=render(p,0)
 bo,bc=bands(xo),bands(xc)
 print(label,'O', [round(x,1) for x in bo],'C',[round(x,1) for x in bc],'D',[round(c-o,1) for o,c in zip(bo,bc)], 'rmsD',round(20*np.log10(np.sqrt(np.mean(xc**2))/np.sqrt(np.mean(xo**2))),2))
variants=[]
variants.append(('full',copy.deepcopy(base)))
p=copy.deepcopy(base);p['mix']=0;variants.append(('osc-only',p))
p=copy.deepcopy(base);p['mix']=1;variants.append(('noise-only',p))
p=copy.deepcopy(base);p['eqGain']=0;variants.append(('eq0',p))
p=copy.deepcopy(base);p['mix']=0;p['eqGain']=0;variants.append(('osc-eq0',p))
p=copy.deepcopy(base);p['mix']=0;p['eqGain']=0;p['pitchModAmt']=0;variants.append(('osc-nopitch',p))
print('bands 10-20 20-40 40-80 80-160 160-500 500-2k absolute dB')
for a,b in variants:row(a,b)
