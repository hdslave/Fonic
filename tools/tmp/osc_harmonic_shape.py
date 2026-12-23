# Estimate original/clone oscillator harmonic amplitude correction vs absolute harmonic frequency.
import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from pedalboard import load_plugin
from ab_compare import MicrotonicVST2,parse_patch,map_params,render_fonic,FONIC_VST3
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Effect Patches/AC FX Raw.mtdrum'))
base.update({'mix':0,'noiseStereo':0,'distort':0,'level':0,'velOsc':0,'eqGain':0,'pan':0,'oscAttack':0,'oscDecay':10000,'pitchModAmt':0,'noiseDecay':10})
plugin=load_plugin(str(FONIC_VST3))
def render(p,orig):
 if orig:
  with MicrotonicVST2() as o:o.set_patch(p);z=o.render(seconds=.9,warmup=.1)
 else:z=render_fonic(p,.9,127,warmup=.1,plugin=plugin)
 z=np.asarray(z,dtype=np.float32);z=np.stack([z,z]) if z.ndim==1 else z
 return np.mean(z,0)
def estimate(x,fapprox):
 sr=44100;x=x[int(.25*sr):int(.75*sr)].astype(np.float64);n=len(x);t=np.arange(n)/sr
 # FFT quadratic fundamental estimate near expected
 X=np.fft.rfft(x*np.hanning(n));fr=np.fft.rfftfreq(n,1/sr)
 lo=max(1,np.argmin(abs(fr-fapprox*.8)));hi=np.argmin(abs(fr-fapprox*1.2))
 j=lo+np.argmax(np.abs(X[lo:hi+1]));
 if 0<j<len(X)-1:
  ym,y0,yp=np.abs(X[j-1]),np.abs(X[j]),np.abs(X[j+1]);d=.5*(ym-yp)/(ym-2*y0+yp) if ym-2*y0+yp else 0
 else:d=0
 f0=fr[j]+d*(fr[1]-fr[0])
 # simultaneous least-squares sin/cos fit at harmonics, short enough that tiny freq error is tolerable
 vals=[]
 for h in range(1,20):
  ff=f0*h
  if ff>21500:break
  c=np.exp(-2j*np.pi*ff*t)
  amp=2*abs(np.dot(x,c))/n
  vals.append((h,ff,amp))
 return f0,vals
for wave,wname in [(1,'tri'),(2,'saw')]:
 print('\n',wname)
 allrows={0:[],1:[]}
 for f0 in [300,500,1000,2000,3000,5000,8000,12000]:
  p=copy.deepcopy(base);p.update({'oscWave':wave,'oscFreq':f0})
  for orig in [1,0]:
   x=render(p,orig);fest,vals=estimate(x,f0)
   if not vals:continue
   a0=vals[0][2]
   for h,ff,a in vals[1:]:
    ideal=h if wname=='saw' else h*h
    if wname=='tri' and h%2==0:continue
    corr=20*np.log10((a*ideal/max(a0,1e-12))+1e-9)
    allrows[orig].append((ff,corr,f0,h))
   print('f',f0,'orig' if orig else 'clone','fund',round(fest,2),'relcorr',[(round(ff),round(20*np.log10((a*(h if wname=='saw' else h*h)/max(a0,1e-12))+1e-9),1)) for h,ff,a in vals[1:8] if not(wname=='tri' and h%2==0)])
 # median correction in 1kHz absolute-frequency bins
 for orig in [1,0]:
  print('MEDIAN', 'orig' if orig else 'clone')
  for lo in range(1000,21000,2000):
   xs=[c for ff,c,_,_ in allrows[orig] if lo<=ff<lo+2000]
   if xs:print(lo//1000,'k',round(float(np.median(xs)),1),'n',len(xs))
