import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from scipy.signal import welch,hilbert
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
sr=44100
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Pitched Patches\SC Bass Katalys.mtdrum'))
base.update({'mix':1,'distort':0,'eqGain':0,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':10000,'oscDecay':10,'velNoise':0,'pan':0,'level':0,'noiseStereo':0,'noiseFiltMode':1,'noiseFiltFreq':65.406394})
plugin=load_plugin(str(FONIC_VST3))
def mono(z):
 z=np.asarray(z);z=np.stack([z,z]) if z.ndim==1 else z
 return np.mean(z,0)
print('q tag peakHz peakDb bw3db bw10db ac50ms ac200ms ac500ms rms0-1 rms1-3')
for q in [100,300,1000,1678.80432189]:
 p=copy.deepcopy(base);p['noiseQ']=q
 with MicrotonicVST2() as o:o.set_patch(p);xo=mono(o.render(seconds=7,warmup=.1))[63:]
 xc=mono(render_fonic(p,7,127,warmup=.1,plugin=plugin))
 for tag,x in [('orig',xo),('clone',xc)]:
  # Welch with long segments for narrowband resolution
  xx=x[int(.2*sr):int(6.5*sr)]
  f,P=welch(xx,sr,nperseg=262144,noverlap=131072)
  m=(f>55)&(f<76);ff=f[m];pp=P[m];ix=np.argmax(pp);pk=ff[ix];pdb=10*np.log10(pp[ix])
  def bw(dd):
   thresh=pp[ix]*10**(-dd/10);inds=np.flatnonzero(pp>=thresh)
   return ff[inds[-1]]-ff[inds[0]] if len(inds) else 0
  # amplitude autocorrelation of hilbert envelope over 1-6 sec, normalized
  seg=x[int(1*sr):int(6*sr)].astype(float)
  env=abs(hilbert(seg));env=(env-np.mean(env))/max(np.std(env),1e-12)
  ac=[]
  for ms in [50,200,500]:
   lag=int(ms*sr/1000);ac.append(float(np.mean(env[:-lag]*env[lag:])/len(env)*len(env)/(len(env)-lag)))
  r1=np.sqrt(np.mean(x[:sr]**2));r2=np.sqrt(np.mean(x[sr:3*sr]**2))
  print(q,tag,round(pk,3),round(pdb,1),round(bw(3),3),round(bw(10),3),*[round(z,3) for z in ac],round(20*np.log10(r1+1e-12),1),round(20*np.log10(r2+1e-12),1))
