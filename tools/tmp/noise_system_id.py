import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from scipy.signal import csd
from ab_compare import MicrotonicVST2,parse_patch,map_params
sr=44100
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\AC BD Back.mtdrum'))
base.update({'mix':1,'distort':0,'eqGain':0,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':10000,'oscDecay':10,'velNoise':0,'pan':0,'level':0,'noiseStereo':0,'pitchModAmt':0})

def render_orig(p,warm=.1,seconds=3.0):
 with MicrotonicVST2() as o:
  o.set_patch(p)
  z=o.render(seconds=seconds,warmup=warm)
 z=np.asarray(z,dtype=np.float32)
 if z.ndim>1:z=np.mean(z,0)
 return z[63:]

def env_correct(x,decay_ms=10000):
 # attack zero: first exponential output is 1, then multiplied by coef each sample
 n=len(x);dec=max(1,int(np.ceil(decay_ms*.001*sr)));coef=np.power(.001,1.0/dec)
 return x/(coef**np.arange(n))

def rbj(mode,f0,q):
 w0=2*np.pi*f0/sr;alpha=np.sin(w0)/(2*q);cw=np.cos(w0);a0=1+alpha
 if mode==1:b=np.array([alpha,0,-alpha])
 elif mode==2:b=np.array([(1+cw)/2,-(1+cw),(1+cw)/2])
 else:b=np.array([(1-cw)/2,(1-cw),(1-cw)/2])
 a=np.array([a0,-2*cw,1-alpha])/a0
 return b/a[0],a

def measure(mode,f0,q):
 pr=copy.deepcopy(base);pr.update({'noiseFiltMode':0,'noiseFiltFreq':20000,'noiseQ':.707})
 pt=copy.deepcopy(base);pt.update({'noiseFiltMode':mode,'noiseFiltFreq':f0,'noiseQ':q})
 xr=env_correct(render_orig(pr));yr=env_correct(render_orig(pt))
 n=min(len(xr),len(yr),int(2.5*sr));x=xr[:n];y=yr[:n]
 nper=8192
 fr,Pxx=csd(x,x,sr,nperseg=nper,noverlap=nper//2)
 fr,Pxy=csd(x,y,sr,nperseg=nper,noverlap=nper//2)
 H=Pxy/Pxx
 return fr,H,x,y

def fit_biquad(fr,H,lo,hi):
 m=(fr>=lo)&(fr<=hi)
 z=np.exp(-2j*np.pi*fr[m]/sr);h=H[m]
 # b0 + b1 z + b2 z^2 - h a1 z - h a2 z^2 = h
 A=np.column_stack([np.ones(len(z)),z,z*z,-h*z,-h*z*z])
 # split real/complex for a real linear least squares solve
 Ar=np.vstack([A.real,A.imag]);br=np.r_[h.real,h.imag]
 coef, *_=np.linalg.lstsq(Ar,br,rcond=None)
 return coef

def freqresp(coef,fr):
 b0,b1,b2,a1,a2=coef;z=np.exp(-2j*np.pi*fr/sr)
 return (b0+b1*z+b2*z*z)/(1+a1*z+a2*z*z)

def summarize(coef):
 b=coef[:3];a=np.r_[1,coef[3:]]
 zeros=np.roots(b);poles=np.roots(a)
 pr=np.abs(poles);ang=np.abs(np.angle(poles))
 # continuous-ish resonant frequency from pole angle; Q approximation from radius/pole angle
 ff=ang[0]*sr/(2*np.pi) if len(poles) else 0
 qq=np.sqrt(np.maximum(ang[0],1e-12)/np.maximum(-np.log(max(pr[0],1e-12)),1e-12))
 return zeros,poles,ff,qq

print('mode f q | fit b0 b1 b2 a1 a2 | zeros | polefreq/q | fiterrdb')
for mode,mname,hi in [(0,'LP',300),(1,'BP',500),(2,'HP',500)]:
 for f0,q in [(60.3,3.09),(86.4,1.75),(100,10)]:
  fr,H,x,y=measure(mode,f0,q)
  lo=15 if mode!=2 else 20
  coef=fit_biquad(fr,H,lo,hi)
  Hf=freqresp(coef,fr);m=(fr>=lo)&(fr<=hi)
  err=20*np.log10(np.maximum(np.abs(H[m]),1e-12)/np.maximum(np.abs(Hf[m]),1e-12))
  phaseerr=np.angle(H[m]/Hf[m])*180/np.pi
  z,p,ff,qq=summarize(coef)
  br,ar=rbj(mode,f0,q)
  print(mname,f0,q,'coef',np.round(coef,8).tolist(),'zeros',np.round(z,5).tolist(),'pfq',round(ff,3),round(qq,3),'errdb',round(float(np.sqrt(np.mean(err**2))),3),'phdeg',round(float(np.sqrt(np.mean(phaseerr**2))),2))
  print(' rbjcoef',np.round(np.r_[br,ar[1:]],8).tolist(),'rbjzeros',np.round(np.roots(br),5).tolist(),'rbjpoles',np.round(np.roots(ar),5).tolist())
  # response ratios at a few frequencies against ideal RBJ numerator/denominator shape
  zexp=np.exp(-2j*np.pi*fr/sr);Hr=(br[0]+br[1]*zexp+br[2]*zexp*zexp)/(1+ar[1]*zexp+ar[2]*zexp*zexp)
  for ff2 in [20,40,60,80,100,160,300]:
   i=np.argmin(abs(fr-ff2))
   if fr[i]<hi*1.5: print('  ratio@',round(fr[i],1),round(20*np.log10(abs(H[i]/Hr[i])+1e-9),2),'db phase',round(np.angle(H[i]/Hr[i])*180/np.pi,1))
