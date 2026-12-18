# Compare original noise-filter spectral shape against RBJ and Chamberlin SVF candidates.
import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from scipy.signal import welch
from ab_compare import MicrotonicVST2,parse_patch,map_params
base=map_params(parse_patch(r'C:\Program Files/Sonic Charge/Microtonic Drum Patches/By Category/Effect Patches/AC FX Raw.mtdrum'))
base.update({'mix':1,'noiseStereo':0,'distort':0,'level':0,'velNoise':0,'eqGain':0,'pan':0,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':10000,'oscDecay':10,'pitchModAmt':0,'noiseFiltMode':1})
def origmeas(fr,q):
 p=copy.deepcopy(base);p.update({'noiseFiltFreq':fr,'noiseQ':q})
 with MicrotonicVST2() as o:o.set_patch(p);z=o.render(seconds=2,warmup=.2)
 x=np.mean(z,0)[int(.4*44100):]
 f,ps=welch(x,44100,nperseg=16384,noverlap=8192)
 return f,ps
def rbj(fr,q,mode=1,fs=44100):
 w=2*np.pi*fr/fs;alpha=np.sin(w)/(2*q);cw=np.cos(w);a0=1+alpha
 if mode==1:b=np.array([alpha/a0,0,-alpha/a0])
 elif mode==0:
  b0=(1-cw)/2/a0;b=np.array([b0,2*b0,b0])
 else:
  b0=(1+cw)/2/a0;b=np.array([b0,-2*b0,b0])
 a=np.array([1,-2*cw/a0,(1-alpha)/a0]);return b,a
def svf(fr,q,mode=1,fs=44100,kind='sin',n=200000):
 # time simulate classical chamberlin; normalization irrelevant
 if kind=='sin':ff=2*np.sin(np.pi*fr/fs)
 elif kind=='tan':ff=2*np.tan(np.pi*fr/fs)
 else:ff=2*np.pi*fr/fs
 ff=min(ff,1.999);d=1/q
 rng=np.random.default_rng(1);x=rng.uniform(-1,1,n).astype(np.float64)
 l=0.;bb=0.;out=np.empty(n)
 for i,v in enumerate(x):
  l += ff*bb
  h = v-l-d*bb
  bb += ff*h
  out[i]=(bb if mode==1 else l if mode==0 else h)
 out=out[2000:]
 f,ps=welch(out,44100,nperseg=16384,noverlap=8192)
 return f,ps
def freqz(b,a,f):
 w=2*np.pi*f/44100;z=np.exp(-1j*w)
 return abs((b[0]+b[1]*z+b[2]*z*z)/(1+a[1]*z+a[2]*z*z))**2
for fr,q in [(500,.707),(3000,.707),(10000,.707),(3000,20),(3000,200),(10000,200)]:
 f,po=origmeas(fr,q)
 mask=(f>30)&(f<20000)
 # normalize all at peak bin nearest fr
 ref=np.argmin(abs(f-fr))
 print('\n',fr,q,'peakf',f[np.argmax(po)])
 vals=[]
 b,a=rbj(fr,q);pc=freqz(b,a,f)
 for name,ps in [('rbj',pc)]+[(k,svf(fr,q,kind=k)[1]) for k in ['sin','tan','lin']]:
  # align ps len/grid same because welch same; rbj exact same grid
  diff=10*np.log10(ps/np.max(ps))-10*np.log10(po/np.max(po))
  # ignore very low power bins / exact center region noise? report mean abs and errors at ratios
  err=np.mean(np.abs(diff[mask&(po/np.max(po)>1e-5)]))
  print(name,'mae',round(err,2),'diff@f/2,f,f*2',*[round(diff[np.argmin(abs(f-x))],2) for x in [fr/2,fr,fr*2] if fr*2<20000])
