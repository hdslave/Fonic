import sys,copy
sys.path.insert(0,'tools')
import numpy as np
from scipy.signal import welch
from scipy.optimize import least_squares
from ab_compare import MicrotonicVST2,parse_patch,map_params
sr=44100
base=map_params(parse_patch(r'C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\AC BD Back.mtdrum'))
base.update({'mix':1,'distort':0,'eqGain':0,'noiseEnvShape':0,'noiseAttack':0,'noiseDecay':10000,'oscDecay':10,'velNoise':0,'pan':0,'level':0,'noiseStereo':0,'noiseFiltMode':0,'pitchModAmt':0})

def rbj_lp_mag2(fr,f0,q):
 w0=2*np.pi*f0/sr;alpha=np.sin(w0)/(2*q);cw=np.cos(w0);a0=1+alpha
 b0=(1-cw)/2/a0;b1=(1-cw)/a0;b2=b0;a1=-2*cw/a0;a2=(1-alpha)/a0
 z=np.exp(-2j*np.pi*fr/sr)
 H=(b0+b1*z+b2*z*z)/(1+a1*z+a2*z*z)
 return np.abs(H)**2

def exact_power(f0,q):
 # same denominator autocorrelation power normalization as clone
 w0=2*np.pi*f0/sr;alpha=np.sin(w0)/(2*q);cw=np.cos(w0);a0=1+alpha
 b0=(1-cw)/2/a0;b1=(1-cw)/a0;b2=b0;a1=-2*cw/a0;a2=(1-alpha)/a0
 r0den=(1-a2)*((1+a2)**2-a1*a1);r0=(1+a2)/r0den;r1=-a1/(1+a2)*r0;r2=-a1*r1-a2*r0
 power=(b0*b0+b1*b1+b2*b2)*r0+2*(b0*b1+b1*b2)*r1+2*b0*b2*r2
 return 1/power

def render(f0,q,w):
 p=copy.deepcopy(base);p.update({'noiseFiltFreq':f0,'noiseQ':q})
 with MicrotonicVST2() as o:o.set_patch(p);z=o.render(seconds=4.5,warmup=w)
 z=np.asarray(z,dtype=np.float32);z=np.mean(z,0)[63+int(.5*sr):63+int(4.3*sr)]
 return z

def measure(f0,q):
 ps=[]
 for w in [.11,.17,.23,.31,.41]:
  x=render(f0,q,w);f,P=welch(x,sr,nperseg=16384,noverlap=8192,scaling='density');ps.append(P)
 return f,np.mean(ps,0)

def fit(f,P,f0,q):
 # fit in a range where LP response shapes the spectrum; gain absorbs input/output scaling
 hi=min(1000,max(250,f0*5));m=(f>=15)&(f<=hi);ff=f[m];yy=np.log10(P[m])
 def rr(v):
  lf,lq,lg=v;fe=np.exp(lf);qe=np.exp(lq);g=np.exp(lg)
  model=g*rbj_lp_mag2(ff,fe,qe)*exact_power(fe,qe)
  return np.log10(model+1e-30)-yy
 r=least_squares(rr,[np.log(f0),np.log(q),0],bounds=([np.log(f0*.7),np.log(max(.05,q*.2)),-20],[np.log(f0*1.4),np.log(q*5),20]),max_nfev=20000)
 return np.exp(r.x[0]),np.exp(r.x[1]),np.exp(r.x[2]),np.sqrt(np.mean(r.fun*r.fun)),hi
print('f nominalq fitf fitq qratio gain err fitHi')
for f0,q in [(60.288,3.0866),(86.404,1.7467),(86.404,1.93196),(100,1),(100,3),(100,10),(447.744,.7071)]:
 f,P=measure(f0,q);res=fit(f,P,f0,q)
 print(f0,q,*[round(x,4) for x in res[:4]],'errhi',round(res[4],4),res[4])
