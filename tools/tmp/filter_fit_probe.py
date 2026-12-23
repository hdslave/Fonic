import sys,copy
sys.path.insert(0,'tools')
from ab_compare import MicrotonicVST2,render_fonic,parse_patch,map_params
import numpy as np
from scipy.signal import welch
from scipy.optimize import least_squares
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\AC BD Back.mtdrum'))
def patch(mode,freq,q):
 p=copy.deepcopy(base)
 p.update({'mix':1.0,'noiseFiltMode':float(mode),'noiseFiltFreq':float(freq),'noiseQ':float(q),'noiseDecay':8000.0,'eqGain':0.0,'level':0.0,'velNoise':0.0,'pan':0.0,'noiseStereo':0.0})
 return p
def render_orig(p):
 with MicrotonicVST2() as o:
  o.set_patch(p);return np.mean(o.render(seconds=4),axis=0)
def render_clone(p):return np.mean(np.asarray(render_fonic(p,4,127),dtype=np.float32),axis=0)
def spectrum(x,sr=44100):
 f,P=welch(x[2048:],sr,nperseg=8192,noverlap=4096)
 return f,P

def rbj(mode,freq,q,f,sr=44100):
 w0=2*np.pi*freq/sr;alpha=np.sin(w0)/(2*q);cw=np.cos(w0);a0=1+alpha
 if mode==1: b0,b1,b2=alpha/a0,0,-alpha/a0
 elif mode==2:
  b0=((1+cw)*.5)/a0;b1=-(1+cw)/a0;b2=b0
 else:
  b0=((1-cw)*.5)/a0;b1=(1-cw)/a0;b2=b0
 a1=(-2*cw)/a0;a2=(1-alpha)/a0
 w=2*np.pi*f/sr;z=np.exp(-1j*w)
 return np.abs((b0+b1*z+b2*z*z)/(1+a1*z+a2*z*z))**2

def power_ar(mode,freq,q,sr=44100):
 # integrate rbj power analytically by numerical fine grid here
 ff=np.linspace(1,sr/2,200000)
 return np.mean(rbj(mode,freq,q,ff,sr))
for mode,mname in [(0,'LP'),(1,'BP')]:
 freq=447.;q=.707
 p=patch(mode,freq,q)
 fo,Po=spectrum(render_orig(p));fc,Pc=spectrum(render_clone(p))
 mask=(fo>25)&(fo<18000)
 # aggregate ratios in third octave bins
 rows=[]
 for c in np.exp(np.linspace(np.log(30),np.log(16000),40)):
  m=mask&(fo>c/1.06)&(fo<c*1.06)
  if np.any(m):rows.append((c,10*np.log10(np.sum(Po[m])/np.sum(Pc[m]))))
 print('\n',mname,'observed ratio dB orig-clone')
 print(' '.join(f'{int(c)}:{v:+.1f}' for c,v in rows))
 centers=np.array([r[0] for r in rows]);obs=np.array([r[1] for r in rows])
 # fit fscale qscale gain to ratio using clone rbj as baseline but both normalized
 def model(x):
  fs,qs,g=x
  H=rbj(mode,freq*fs,q*qs,centers)
  # normalization constant irrelevant, absorbed in g
  return 10*np.log10(H)-10*np.log10(rbj(mode,freq,q,centers))+g
 def resid(x):return model(x)-obs
 r=least_squares(resid,[1,1,0],bounds=[[.5,.1,-10],[2,10,10]])
 print('fit fscale qscale gain',r.x,'rmse',np.sqrt(np.mean(r.fun**2)))
 print('model',' '.join(f'{int(c)}:{v:+.1f}' for c,v in zip(centers,model(r.x))))
