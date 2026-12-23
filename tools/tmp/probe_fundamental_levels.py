import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
sr=44100
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge\Microtonic Drum Patches/By Category/Effect Patches/AC FX Raw.mtdrum'))
base.update({'mix':0,'noiseStereo':0,'distort':0,'level':0,'velOsc':0,'eqGain':0,'pan':0,'oscAttack':0,'oscDecay':10000,'pitchModAmt':0,'noiseDecay':10})
plugin=load_plugin(str(FONIC_VST3))
def render(p,orig):
 if orig:
  with MicrotonicVST2() as o:o.set_patch(p);z=o.render(seconds=.8,warmup=.1)
  return np.mean(np.asarray(z),axis=0)[63:]
 z=render_fonic(p,.8,127,warmup=.1,plugin=plugin);z=np.asarray(z);z=np.stack([z,z]) if z.ndim==1 else z
 return np.mean(z,axis=0)
def fundamp(x,fapprox):
 x=x[int(.3*sr):int(.6*sr)].astype(float);n=len(x)
 X=np.fft.rfft(x*np.hanning(n));fr=np.fft.rfftfreq(n,1/sr)
 lo=max(1,np.argmin(abs(fr-fapprox*.8)));hi=np.argmin(abs(fr-fapprox*1.2))
 j=lo+np.argmax(abs(X[lo:hi+1]))
 if 0<j<len(X)-1:
  ym,y0,yp=abs(X[j-1]),abs(X[j]),abs(X[j+1]);den=ym-2*y0+yp
  d=.5*(ym-yp)/den if den else 0
 else:d=0
 f=fr[j]+d*(fr[1]-fr[0])
 t=np.arange(n)/sr
 return 2*abs(np.dot(x,np.exp(-2j*np.pi*f*t)))/n
print('wave freq orig/clone fundamental dB')
with MicrotonicVST2() as orig:
 for wave,wn in [(0,'sine'),(1,'tri'),(2,'saw')]:
  vals=[]
  for f in [300,1000,3000,5000,8000,12000,16000,20000]:
   p=copy.deepcopy(base);p.update({'oscWave':wave,'oscFreq':f})
   orig.set_patch(p);xo=render(p,1);xc=render(p,0)
   vals.append((f,round(20*np.log10(fundamp(xo,f)/max(fundamp(xc,f),1e-12)),2)))
  print(wn,vals)
