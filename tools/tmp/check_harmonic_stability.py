import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
sr=44100
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge\Microtonic Drum Patches/By Category/Effect Patches/AC FX Raw.mtdrum'))
base.update({'oscWave':2,'mix':0,'noiseStereo':0,'distort':0,'level':0,'velOsc':0,'eqGain':0,'pan':0,'oscAttack':0,'oscDecay':10000,'pitchModAmt':0,'noiseDecay':10})
plugin=load_plugin(str(FONIC_VST3))
def estimate_f(x,fapprox):
 n=len(x);X=np.fft.rfft(x*np.hanning(n));fr=np.fft.rfftfreq(n,1/sr)
 lo=np.argmin(abs(fr-fapprox*.9));hi=np.argmin(abs(fr-fapprox*1.1));j=lo+np.argmax(abs(X[lo:hi+1]));return fr[j]
def amps(x,f0,start=.3,dur=.1):
 x=x[int(start*sr):int((start+dur)*sr)].astype(float);t=np.arange(len(x))/sr
 out=[]
 for h in range(1,8):
  ff=f0*h
  if ff>21500:break
  out.append(2*abs(np.dot(x,np.exp(-2j*np.pi*ff*t)))/len(x))
 return out
with MicrotonicVST2() as orig:
 for f0 in [2000,3000,5000]:
  p=copy.deepcopy(base);p['oscFreq']=f0
  rows=[]
  for which in [1,0]:
   if which:orig.set_patch(p);z=orig.render(seconds=.9,warmup=.1);x=np.mean(np.asarray(z),axis=0)[63:]
   else:
    z=render_fonic(p,.9,127,warmup=.1,plugin=plugin);z=np.asarray(z);x=np.mean(np.stack([z,z]) if z.ndim==1 else z,axis=0)
   # estimate f from long steady section crudely, then use exact requested if within .1% (orig); otherwise estimate
   fest=estimate_f(x[int(.3*sr):int(.8*sr)],f0)
   rows.append((which,fest,x))
  print('\nfreq',f0)
  for which,fest,x in rows:
   print(' orig' if which else ' clone','fest',fest)
   for st in [.25,.35,.45,.55]:
    aa=amps(x,fest,st,.1)
    print(st,[round(20*np.log10((a*h/aa[0])+1e-12),1) for h,a in enumerate(aa,1)][1:])
